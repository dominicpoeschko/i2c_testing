#pragma once

#include "../Report.hpp"
#include "Pilot.hpp"

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>

namespace HwTest {

/// Infineon TLV493D-A1B6: data sheet and user manual (datasheeds/i2c/TLV493D.md,
/// TLV493D-A1B6-UserManual.md). The part has no register pointer -- every read starts at 0x00 --
/// so the test's own reads cannot disturb the driver's, only start one more conversion.
///
/// What the ten bytes must say for a frame to be one (user manual 7.2.1.1): CH (0x03 bits 1:0) 00
/// -- the conversion finished (the manual asks for PD, 0x05 bit 4, too; this part does not set it); T (0x05 bit 6) 0 -- not in test mode; FF (0x05
/// bit 5) 1 -- the fuses loaded with good parity; and FRM (0x03 bits 3:2) stepping from one
/// readout to the next, which is what stops when the ADC hangs up (user manual 5.6).
///
/// This is the test that tells a part that does not convert from a driver that rejects good
/// frames: the same bytes the driver sees, judged by the manual's rules beside the driver's counts.
template<typename D, typename Raw>
class Tlv493dTest {
    using G     = typename D::Chip::Field;
    using Clock = typename D::ClockT;

    static constexpr std::size_t readouts = 4;
    static constexpr auto        between  = std::chrono::milliseconds{20};

public:
    template<typename Ctx>
    bool step(Ctx& ctx) {
        using P               = Place<typename Ctx::Bus, D>;
        auto const&   d       = ctx.bus.template get<D>();
        Subject const subject = P::subject();
        bool          ok      = false;
        switch(step_) {
        case 0:
            if(d.absent()) {
                HWTEST_SKIP(ctx.report, subject, "frames", "{}", d.link());
                return true;
            }
            samples_  = d.template samples<G>();
            rejected_ = d.template rejected<G>();
            step_     = 1;
            return false;
        case 1:
            if(Clock::now() - last_ < between) { return false; }
            if(!raw_.run(
                 ctx.raw,
                 [&] { return ctx.raw.transfer(P::segment, P::address, {}, 10); },
                 ok))
            {
                return false;
            }
            last_ = Clock::now();
            if(!ok) {
                HWTEST_CHECK(ctx.report,
                             subject,
                             "frames",
                             false,
                             "readout {} was not answered",
                             count_);
                return true;
            }
            {
                auto const b3   = ctx.raw.u8(3);
                auto const b5   = ctx.raw.u8(5);
                frames_[count_] = static_cast<std::uint8_t>((b3 >> 2U) & 0x03U);
                converted_ += (b3 & 0x03U) == 0 ? 1U : 0U;
                powerDown_ += (b5 & 0x10U) != 0 ? 1U : 0U;
                fuses_ += (b5 & 0x20U) != 0 ? 1U : 0U;
                testMode_ += (b5 & 0x40U) != 0 ? 1U : 0U;
                UC_LOG_I(
                  "TLV493D readout {}: {:#04x} {:#04x} {:#04x} {:#04x} {:#04x} {:#04x} {:#04x} | "
                  "{:#04x} {:#04x} {:#04x}",
                  count_,
                  ctx.raw.u8(0),
                  ctx.raw.u8(1),
                  ctx.raw.u8(2),
                  b3,
                  ctx.raw.u8(4),
                  b5,
                  ctx.raw.u8(6),
                  ctx.raw.u8(7),
                  ctx.raw.u8(8),
                  ctx.raw.u8(9));
            }
            if(++count_ < readouts) { return false; }
            {
                std::size_t stepped = 0;
                for(std::size_t i = 1; i < readouts; ++i) {
                    stepped += frames_[i] != frames_[i - 1] ? 1U : 0U;
                }
                HWTEST_CHECK(ctx.report,
                             subject,
                             "fuses",
                             fuses_ == readouts && testMode_ == 0,
                             "FF set in {} and T in {} of {} readouts",
                             fuses_,
                             testMode_,
                             readouts);
                // CH 00 in most (a readout that lands in a conversion is read again by the
                // driver too) and FRM moving. The driver's own readouts fall between these and
                // each starts a conversion, so FRM need not step by one. PD is logged, not judged:
                // this part never sets it in master-controlled mode (doc/hwtest-findings.md).
                HWTEST_CHECK(
                  ctx.report,
                  subject,
                  "converting",
                  converted_ + 1 >= readouts && stepped >= 1,
                  "{} of {} readouts with CH 00 (PD set in {}), FRM {} {} {} {} changed {} times",
                  converted_,
                  readouts,
                  powerDown_,
                  frames_[0],
                  frames_[1],
                  frames_[2],
                  frames_[3],
                  stepped);
                HWTEST_CHECK(ctx.report,
                             subject,
                             "driver",
                             d.template samples<G>() > samples_,
                             "meanwhile the driver took {} sample(s) and rejected {}",
                             d.template samples<G>() - samples_,
                             d.template rejected<G>() - rejected_);
            }
            step_ = 2;
            return false;
        case 2:   // the mode the driver left the part in, read back where the part shows it
            if(!raw_.run(
                 ctx.raw,
                 [&] { return ctx.raw.transfer(P::segment, P::address, {}, 10); },
                 ok))
            {
                return false;
            }
            // 0x07 mirrors MOD1 and 0x09 MOD2 (seen on the bench: 00 00 20 after a general reset,
            // 83 00 60 once configured). Master-controlled mode is FAST and LOW with INT off here
            // (user manual 5.5); LP and PT set, temperature on. The factory bits are the part's.
            HWTEST_CHECK(
              ctx.report,
              subject,
              "config",
              ok && (ctx.raw.u8(7) & 0x07U) == 0x03U && (ctx.raw.u8(9) & 0xE0U) == 0x60U,
              "0x07 {:#04x} 0x08 {:#04x} 0x09 {:#04x}: FAST LOW, INT off, LP PT, temperature on",
              ctx.raw.u8(7),
              ctx.raw.u8(8),
              ctx.raw.u8(9));
            step_ = 3;
            return true;
        default: return true;
        }
    }

private:
    std::uint8_t                       step_{0};
    RawStep<Raw>                       raw_{};
    std::size_t                        count_{};
    std::array<std::uint8_t, readouts> frames_{};
    std::uint32_t                      converted_{};
    std::uint32_t                      powerDown_{};
    std::uint32_t                      fuses_{};
    std::uint32_t                      testMode_{};
    std::uint32_t                      samples_{};
    std::uint32_t                      rejected_{};
    typename Clock::time_point         last_{};
};

/// The application's way back for a TLV493D that has gone to its other address (main.cpp's and
/// the test firmware's `AbsentWatch`: two seconds without an answer, then a general call 0xFF
/// on its channel), tried on purpose. The part re-reads its address pin -- SDA -- at every
/// general reset (user manual 5.2, 5.7.1): a general call whose data byte is 0x00 leaves it at
/// 0x1F, which is what a bus recovery's clocks with SDA low do to it by accident
/// (doc/bench-wiring.md section 8).
///
/// - `moved`   after the general call 0x00 the part answers at 0x1F (else there is nothing to
///             heal and the next check is skipped)
/// - `healed`  within Within the driver has the part answering at its address again, with a new
///             sample
///
/// The test costs the part a bring-up and a few errors: it runs behind the soak's verdicts
/// (Runner's `After` list), not inside the soak.
template<typename D, typename Raw>
class Tlv493dHealTest {
    using G     = typename D::Chip::Field;
    using Clock = typename D::ClockT;

    static constexpr std::uint8_t otherAddress = 0x1F;
    static constexpr auto         settle       = std::chrono::milliseconds{100};
    static constexpr auto         within       = std::chrono::seconds{15};

public:
    template<typename Ctx>
    bool step(Ctx& ctx) {
        using P               = Place<typename Ctx::Bus, D>;
        auto const&   d       = ctx.bus.template get<D>();
        Subject const subject = P::subject();
        bool          ok      = false;
        auto const    now     = Clock::now();
        switch(step_) {
        case 0:
            if(!d.answering()) {
                HWTEST_SKIP(ctx.report, subject, "moved", "{}", d.link());
                return true;
            }
            step_ = 1;
            return false;
        case 1:   // the general call, data 0x00: SDA is low when the part looks at it
            if(!raw_.run(
                 ctx.raw,
                 [&] {
                     std::array<std::uint8_t, 1> const zero{0x00};
                     return ctx.raw.transfer(P::segment, 0x00, zero, 0);
                 },
                 ok))
            {
                return false;
            }
            since_ = now;
            step_  = 2;
            return false;
        case 2:
            if(now - since_ < settle) { return false; }
            if(!raw_.run(
                 ctx.raw,
                 [&] { return ctx.raw.transfer(P::segment, otherAddress, {}, 1); },
                 ok))
            {
                return false;
            }
            HWTEST_CHECK(ctx.report,
                         subject,
                         "moved",
                         ok,
                         "after a general call 0x00 the part {} at {:#04x}",
                         ok ? std::string_view{"answers"} : std::string_view{"does not answer"},
                         otherAddress);
            if(!ok) {
                HWTEST_SKIP(ctx.report, subject, "healed", "the part did not move");
                return true;
            }
            seen_ = d.template samples<G>();
            step_ = 3;
            return false;
        default:
            {
                bool const back = d.answering() && d.template samples<G>() != seen_;
                if(!back && now - since_ < within) { return false; }
                HWTEST_CHECK(ctx.report,
                             subject,
                             "healed",
                             back,
                             "{} at {:#04x} with a new sample {} after the general call (up to {} "
                             "in order)",
                             d.link(),
                             P::address,
                             std::chrono::duration_cast<std::chrono::milliseconds>(now - since_),
                             within);
            }
            return true;
        }
    }

private:
    std::uint8_t               step_{0};
    RawStep<Raw>               raw_{};
    std::uint32_t              seen_{};
    typename Clock::time_point since_{};
};

}   // namespace HwTest
