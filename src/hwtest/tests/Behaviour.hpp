#pragma once

#include "../Report.hpp"
#include "Pilot.hpp"

#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <kvasir/Devices/Quantities.hpp>

/// Tests that make a part do something and watch it through the driver alone: what is written
/// goes through a write group, what comes back through a read group. Both directions of the
/// description are on trial at once, and the part itself is the loop between them.
namespace HwTest {

/// MCP23017 (MCP23017.md): every pin as an input with its pull-up reads 1 when nothing is wired
/// to it; a pin made an output reads back what the output latch holds (GPIO reads the pin, 3.5.10
/// "GPIO: reading from this register reads the port"). Two complementary patterns, so every pin is
/// seen both ways, A and B not swapped, no bit shifted.
///
/// A pin that reads 0 with its pull-up on has something pulling it to ground -- a probe wire, as
/// HWConfig.hpp invites -- and is left an input: driving it high would be a short.
template<typename D>
class ExpanderTest {
    using Chip  = typename D::Chip;
    using Pins  = typename Chip::Pins;
    using Clock = typename D::ClockT;

    static constexpr auto          settle = std::chrono::milliseconds{200};   // four Pins periods
    static constexpr std::uint16_t a      = 0xA55A;
    static constexpr std::uint16_t b      = 0x5AA5;

public:
    template<typename Ctx>
    bool step(Ctx& ctx) {
        using P               = Place<typename Ctx::Bus, D>;
        auto&         d       = ctx.bus.template get<D>();
        Subject const subject = P::subject();
        if(step_ != 0 && (d.pending() || Clock::now() - since_ < settle)) { return false; }
        switch(step_) {
        case 0:
            if(!d.answering()) {
                HWTEST_SKIP(ctx.report, subject, "pins", "{}", d.link());
                return true;
            }
            static_cast<void>(d.template set<typename Chip::Direction>(0xFFFF));
            static_cast<void>(d.template set<typename Chip::PullUp>(0xFFFF));
            break;
        case 1:
            free_ = d.template latest<Pins>().port;
            HWTEST_CHECK(
              ctx.report,
              subject,
              "pull-ups",
              free_ != 0,
              "inputs with pull-ups read {:#06x} (a 0 is a pin wired to ground, left alone below)",
              free_);
            static_cast<void>(d.template set<typename Chip::Output>(a));
            static_cast<void>(
              d.template set<typename Chip::Direction>(static_cast<std::uint16_t>(~free_)));
            break;
        case 2:
            first_ = d.template latest<Pins>().port;
            static_cast<void>(d.template set<typename Chip::Output>(b));
            break;
        case 3:
            {
                auto const second = d.template latest<Pins>().port;
                HWTEST_CHECK(
                  ctx.report,
                  subject,
                  "outputs",
                  (first_ & free_) == (a & free_) && (second & free_) == (b & free_),
                  "driven {:#06x} read {:#06x}, driven {:#06x} read {:#06x}, over pins {:#06x}",
                  a,
                  first_,
                  b,
                  second,
                  free_);
            }
            static_cast<void>(d.template set<typename Chip::Direction>(0xFFFF));
            static_cast<void>(d.template set<typename Chip::Output>(0x0000));
            break;
        case 4:
            HWTEST_CHECK(ctx.report,
                         subject,
                         "released",
                         d.template latest<Pins>().port == free_,
                         "inputs again: {:#06x}",
                         d.template latest<Pins>().port);
            step_ = 5;
            return true;
        default: return true;
        }
        since_ = Clock::now();
        ++step_;
        return false;
    }

private:
    std::uint8_t               step_{0};
    std::uint16_t              free_{};
    std::uint16_t              first_{};
    typename Clock::time_point since_{};
};

/// TMP117 / TMP119 alert mode (TMP117.md:645..658): at the end of a conversion the result is held
/// against the limits, HIGH_Alert set when it is above the high limit and LOW_Alert when below the
/// low one. The limits are moved across the bench's temperature -- through the driver's Limits
/// group, in its own units -- and the flags must follow in the driver's samples; then the reset
/// limits are put back (192 degC and -256 degC, 6000h and 8000h, 7.6.4/7.6.5) and the flags go.
/// This proves the limit encoding, the register order (high at 02h, low at 03h) and the flag bits.
template<typename D>
class ThermAlertTest {
    using Chip   = typename D::Chip;
    using G      = typename Chip::Temperature;
    using Limits = typename Chip::Limits;
    using Clock  = typename D::ClockT;

    /// Two conversions of the 1 s cycle and the driver's 1 s period on top.
    static constexpr auto settle = std::chrono::milliseconds{3500};

public:
    template<typename Ctx>
    bool step(Ctx& ctx) {
        using P               = Place<typename Ctx::Bus, D>;
        namespace Units       = Kvasir::Units;
        auto&         d       = ctx.bus.template get<D>();
        Subject const subject = P::subject();
        if(step_ != 0 && (d.pending() || Clock::now() - since_ < settle)) { return false; }
        switch(step_) {
        case 0:
            if(!d.valid()) {
                HWTEST_SKIP(ctx.report, subject, "alerts", "{}", d.link());
                return true;
            }
            static_cast<void>(
              d.template set<Limits>(0, Units::milliDegC(5'000)));   // high, below the bench
            break;
        case 1:
            {
                auto const& m = d.template latest<G>();
                HWTEST_CHECK(ctx.report,
                             subject,
                             "high-alert",
                             m.highAlert && !m.lowAlert,
                             "high limit 5 degC at {} m degC: HIGH {} LOW {}",
                             Units::value(m.temperature),
                             m.highAlert,
                             m.lowAlert);
            }
            static_cast<void>(d.template set<Limits>(0, Units::milliDegC(192'000)));
            static_cast<void>(
              d.template set<Limits>(1, Units::milliDegC(60'000)));   // low, above the bench
            break;
        case 2:
            {
                auto const& m = d.template latest<G>();
                HWTEST_CHECK(ctx.report,
                             subject,
                             "low-alert",
                             m.lowAlert && !m.highAlert,
                             "low limit 60 degC at {} m degC: HIGH {} LOW {}",
                             Units::value(m.temperature),
                             m.highAlert,
                             m.lowAlert);
            }
            static_cast<void>(d.template set<Limits>(1, Units::milliDegC(-256'000)));
            break;
        case 3:
            {
                auto const& m = d.template latest<G>();
                HWTEST_CHECK(ctx.report,
                             subject,
                             "no-alert",
                             !m.lowAlert && !m.highAlert,
                             "reset limits: HIGH {} LOW {}",
                             m.highAlert,
                             m.lowAlert);
            }
            step_ = 4;
            return true;
        default: return true;
        }
        since_ = Clock::now();
        ++step_;
        return false;
    }

private:
    std::uint8_t               step_{0};
    typename Clock::time_point since_{};
};

/// MCP9808 (MCP9808.md 5.1.2, 5.1.3): bits 15, 14 and 13 of the temperature register say whether
/// the reading is at or above T_CRIT, above T_UPPER and below T_LOWER. The part powers up with all
/// three limits at 0 degC, so on a bench "critical" and "upper" are set before anything is written.
/// Each limit is moved to the other side of the bench's temperature through the driver's Limits
/// group (centi-degrees in, 0.25 degC at bits 12..2 out) and its flag must change sides; then the
/// power-up 0 degC is put back. One limit at a time: a flag that follows the wrong register shows.
template<typename D>
class Mcp9808AlertTest {
    using Chip   = typename D::Chip;
    using G      = typename D::PrimaryRead;
    using Limits = typename Chip::Limits;
    using Clock  = typename D::ClockT;

    static constexpr auto settle = std::chrono::milliseconds{1500};

public:
    template<typename Ctx>
    bool step(Ctx& ctx) {
        using P               = Place<typename Ctx::Bus, D>;
        namespace Units       = Kvasir::Units;
        auto&         d       = ctx.bus.template get<D>();
        Subject const subject = P::subject();
        if(step_ != 0 && (d.pending() || Clock::now() - since_ < settle)) { return false; }
        auto const& m    = d.template latest<G>();
        auto const  high = Units::centiDegC(6000);
        auto const  zero = Units::centiDegC(0);
        switch(step_) {
        case 0:
            if(!d.valid()) {
                HWTEST_SKIP(ctx.report, subject, "alerts", "{}", d.link());
                return true;
            }
            static_cast<void>(d.template set<Limits>(0, zero));
            static_cast<void>(d.template set<Limits>(1, zero));
            static_cast<void>(d.template set<Limits>(2, zero));
            break;
        case 1:
            HWTEST_CHECK(ctx.report,
                         subject,
                         "limits-at-zero",
                         m.aboveCritical && m.aboveUpper && !m.belowLower,
                         "all limits 0 degC: critical {} upper {} lower {}",
                         m.aboveCritical,
                         m.aboveUpper,
                         m.belowLower);
            static_cast<void>(d.template set<Limits>(0, high));
            break;
        case 2:
            HWTEST_CHECK(ctx.report,
                         subject,
                         "upper",
                         m.aboveCritical && !m.aboveUpper && !m.belowLower,
                         "upper limit 60 degC: critical {} upper {} lower {}",
                         m.aboveCritical,
                         m.aboveUpper,
                         m.belowLower);
            static_cast<void>(d.template set<Limits>(0, zero));
            static_cast<void>(d.template set<Limits>(1, high));
            break;
        case 3:
            HWTEST_CHECK(ctx.report,
                         subject,
                         "lower",
                         m.aboveCritical && m.aboveUpper && m.belowLower,
                         "lower limit 60 degC: critical {} upper {} lower {}",
                         m.aboveCritical,
                         m.aboveUpper,
                         m.belowLower);
            static_cast<void>(d.template set<Limits>(1, zero));
            static_cast<void>(d.template set<Limits>(2, high));
            break;
        case 4:
            HWTEST_CHECK(ctx.report,
                         subject,
                         "critical",
                         !m.aboveCritical && m.aboveUpper && !m.belowLower,
                         "critical limit 60 degC: critical {} upper {} lower {}",
                         m.aboveCritical,
                         m.aboveUpper,
                         m.belowLower);
            static_cast<void>(d.template set<Limits>(2, zero));
            break;
        case 5:  step_ = 6; return true;
        default: return true;
        }
        since_ = Clock::now();
        ++step_;
        return false;
    }

private:
    std::uint8_t               step_{0};
    typename Clock::time_point since_{};
};

/// A light sensor's gain changed through the driver's own write group, under the same light: the
/// illuminance is what it was. The counts change by the gain's ratio and the driver's lux
/// arithmetic has to take exactly that ratio back out -- a wrong gain table shows as a factor.
/// `W::Initial` is the gain the bench runs with, `Other` the group's value for another one (from
/// the data sheet, cited where the test is instantiated). The room's light is not a reference, so
/// it is measured at the bench's gain before and after: the two must agree within 8 % (else the
/// test starts over), and the other gain is held against their mean, within 15 %.
///
/// `MaxLux` (0: none): above it the test is a SKIP, for an `Other` that is a higher gain and runs
/// into the converter's full scale in bright light. A lower gain is no way round that in a room:
/// the TSL2591 at 1x over 100 ms counts once per 4 lx (CPL = 100 x 1 / 408), and 20 lx read
/// "25.0 lx, ratio 1.21" -- the quantisation, not the gain table (2026-09-19).
template<typename D, typename W, auto Other, unsigned MaxLux = 0>
class GainTest {
    using G     = typename D::PrimaryRead;
    using Clock = typename D::ClockT;

    static constexpr std::uint32_t averaged = 5;
    static constexpr auto          settle   = std::chrono::milliseconds{2000};

public:
    template<typename Ctx>
    bool step(Ctx& ctx) {
        using P               = Place<typename Ctx::Bus, D>;
        auto&         d       = ctx.bus.template get<D>();
        Subject const subject = P::subject();
        switch(step_) {
        case 0:
            if(!d.valid()) {
                HWTEST_SKIP(ctx.report, subject, "gain", "{}", d.link());
                return true;
            }
            begin_(d);
            step_ = 1;
            return false;
        case 1:
            if(!average_(d)) { return false; }
            normal_ = sum_ / static_cast<float>(count_);
            static_cast<void>(d.template set<W>(Other));
            since_ = Clock::now();
            step_  = 2;
            return false;
        case 2:   // the conversions under way when the gain changed are the old gain's
            if(d.template pending<W>() || Clock::now() - since_ < settle) { return false; }
            begin_(d);
            step_ = 3;
            return false;
        case 3:
            if(!average_(d)) { return false; }
            other_ = sum_ / static_cast<float>(count_);
            static_cast<void>(d.template set<W>(W::initial));
            since_ = Clock::now();
            step_  = 4;
            return false;
        case 4:
            if(d.template pending<W>() || Clock::now() - since_ < settle) { return false; }
            begin_(d);
            step_ = 5;
            return false;
        case 5:   // at the bench's gain again: was the light the same before and after?
            if(!average_(d)) { return false; }
            {
                auto const again  = sum_ / static_cast<float>(count_);
                auto const normal = (normal_ + again) / 2.0F;
                auto const drift  = normal > 1.0F ? std::abs(again - normal_) / normal : 1.0F;
                if(MaxLux != 0 && normal > static_cast<float>(MaxLux)) {
                    HWTEST_SKIP(ctx.report,
                                subject,
                                "gain",
                                "{:.1f} lx is too bright for the other gain (over {} lx)",
                                normal,
                                MaxLux);
                } else if(normal < 5.0F) {
                    HWTEST_SKIP(ctx.report,
                                subject,
                                "gain",
                                "{:.1f} lx is too dark to compare gains",
                                normal);
                } else if(drift > 0.08F) {
                    // The room's light moved under the test (a cloud, a screen): that says
                    // nothing about the part. Again, a few times, then leave it.
                    if(++attempts_ < 4) {
                        begin_(d);
                        step_ = 1;
                        return false;
                    }
                    HWTEST_SKIP(ctx.report,
                                subject,
                                "gain",
                                "the light is not steady: {:.1f} lx before, {:.1f} lx after",
                                normal_,
                                again);
                } else {
                    auto const ratio = other_ / normal;
                    HWTEST_CHECK(
                      ctx.report,
                      subject,
                      "gain",
                      ratio > 0.85F && ratio < 1.15F,
                      "{:.1f} lx at the bench's gain (before and after, {:.0f} % apart), {:.1f} lx "
                      "at the other: ratio {:.2f}",
                      normal,
                      drift * 100.0F,
                      other_,
                      ratio);
                }
            }
            step_ = 6;
            return true;
        default: return true;
        }
    }

private:
    void begin_(D const& d) {
        sum_   = 0.0F;
        count_ = 0;
        static_cast<void>(d.template fresh<G>(seen_));
    }

    bool average_(D const& d) {
        if(d.template fresh<G>(seen_)) {
            sum_ += Kvasir::Units::in(d.template latest<G>().lux(), Kvasir::Units::si::lux);
            ++count_;
        }
        return count_ >= averaged;
    }

    std::uint8_t               step_{0};
    std::uint32_t              seen_{};
    std::uint32_t              count_{};
    float                      sum_{};
    float                      normal_{};
    float                      other_{};
    std::uint8_t               attempts_{0};
    typename Clock::time_point since_{};
};

/// AS5600 (AS5600.md:581): RAW ANGLE, twelve bits at 0x0C/0x0D, 4096 counts a turn. Read past the
/// driver and held against the driver's sample: the same count (the magnet is at rest, a few
/// counts of noise), and the angle the driver makes of it the data sheet's 360 degrees / 4096.
/// Without a magnet in front of it the count is noise, and there is nothing to compare.
template<typename D, typename Raw>
class As5600Test {
public:
    template<typename Ctx>
    bool step(Ctx& ctx) {
        using P               = Place<typename Ctx::Bus, D>;
        auto const&   d       = ctx.bus.template get<D>();
        Subject const subject = P::subject();
        bool          ok      = false;
        using G               = typename D::Chip::Angle;
        if(!raw_.started && !d.template valid<G>()) {
            HWTEST_SKIP(ctx.report, subject, "angle", "{}", d.link());
            return true;
        }
        if(!raw_.run(ctx.raw, [&] { return ctx.raw.read(P::segment, P::address, 0x0C, 2); }, ok)) {
            return false;
        }
        auto const& m = d.template latest<G>();
        if(!m.magnet) {
            HWTEST_SKIP(ctx.report,
                        subject,
                        "angle",
                        "no magnet detected (weak {}, strong {})",
                        m.tooWeak,
                        m.tooStrong);
            return true;
        }
        auto const count = static_cast<std::int32_t>(ctx.raw.be16(0) & 0x0FFFU);
        auto       apart = std::abs(count - static_cast<std::int32_t>(m.raw));
        apart            = apart > 2048 ? 4096 - apart : apart;   // across the turn's end
        auto const sheet = static_cast<float>(m.raw) * 360.0F / 4096.0F;
        auto const drv   = Kvasir::Units::in(m.angle, Kvasir::Units::si::degree);
        HWTEST_CHECK(ctx.report,
                     subject,
                     "angle",
                     ok && apart <= 8 && std::abs(sheet - drv) <= 0.02F,
                     "RAW ANGLE {} past the driver, {} by it; {:.2f} deg by the data sheet, {:.2f} "
                     "by the driver",
                     count,
                     m.raw,
                     sheet,
                     drv);
        return true;
    }

private:
    RawStep<Raw> raw_{};
};

/// PCA9956B (PCA9956B.md:619..638): the 24 PWM registers 0Ah..21h written as one block through the
/// driver's Pwm group (auto-increment over the brightness registers) and read back the same way
/// past it, every channel its own value, so a shifted or truncated block shows. Then dark again.
/// The display flickers for a moment.
template<typename D, typename Raw>
class Pca9956bTest {
    using Chip = typename D::Chip;
    using W    = typename Chip::Pwm;

public:
    template<typename Ctx>
    bool step(Ctx& ctx) {
        using P               = Place<typename Ctx::Bus, D>;
        auto&         d       = ctx.bus.template get<D>();
        Subject const subject = P::subject();
        bool          ok      = false;
        switch(step_) {
        case 0:
            if(!d.answering()) {
                HWTEST_SKIP(ctx.report, subject, "pwm-block", "{}", d.link());
                return true;
            }
            {
                typename W::Value v{};
                for(std::size_t i = 0; i < v.size(); ++i) {
                    v[i] = static_cast<std::uint8_t>(3 + 2 * i);
                }
                static_cast<void>(d.template set<W>(v));
            }
            step_ = 1;
            return false;
        case 1:
            if(d.template pending<W>()) { return false; }
            if(!raw_.run(
                 ctx.raw,
                 [&] { return ctx.raw.read(P::segment, P::address, 0x8A, 24); },
                 ok))
            {
                return false;
            }
            {
                std::size_t wrong = 24;
                for(std::size_t i = 24; i-- > 0;) {
                    if(ctx.raw.u8(i) != static_cast<std::uint8_t>(3 + 2 * i)) { wrong = i; }
                }
                HWTEST_CHECK(ctx.report,
                             subject,
                             "pwm-block",
                             ok && wrong == 24,
                             "24 brightness registers written through the driver, first wrong one "
                             "read back: {}",
                             wrong);
            }
            static_cast<void>(d.template set<W>(typename W::Value{}));
            step_ = 2;
            return false;
        case 2:
            if(d.template pending<W>()) { return false; }
            step_ = 3;
            return true;
        default: return true;
        }
    }

private:
    std::uint8_t step_{0};
    RawStep<Raw> raw_{};
};

}   // namespace HwTest
