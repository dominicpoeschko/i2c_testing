#pragma once

#include "../Report.hpp"
#include "Pilot.hpp"

#include <array>
#include <chrono>
#include <cstdint>
#include <kvasir/Devices/Quantities.hpp>

/// The humidity sensors' heaters: the one stimulus these parts can give themselves. The data
/// sheets call it a plausibility check -- the temperature reading rises and the humidity reading
/// falls -- and that is what is asked of the driver's samples here, in its own units. They run
/// first, so the parts are back at ambient when the thermometers are held against each other at
/// the end of the soak.
namespace HwTest {

struct Climate {
    float temperature{};   ///< degC
    float humidity{};      ///< %RH
};

template<typename Sample>
[[nodiscard]] Climate climateOf(Sample const& m) {
    return {Kvasir::Units::celsius(m.temperature),
            Kvasir::Units::in(m.humidity, Kvasir::Units::mpu::percent)};
}

/// A heater that is switched on, left on while the readings are watched, and switched off. `On`
/// and `Off` do the switching and return true once it is done; they are called every turn until
/// then. The rise asked for is the smallest any of the data sheets promises (HTU21D: +0.5 ..
/// 1.5 degC, HTU21D.md:118, :542; SHT3x: "a few degrees", SHT3x.md:609).
template<typename D>
class HeaterWatch {
    using G     = typename D::PrimaryRead;
    using Clock = typename D::ClockT;

    static constexpr auto  longest  = std::chrono::seconds{20};
    static constexpr float minRise  = 0.4F;
    static constexpr float minDrier = 0.3F;

public:
    /// True when the test is over. `on(d)` / `off(d)`: bool, true when the switch has been made.
    template<typename Ctx,
             typename On,
             typename Off>
    bool step(Ctx&           ctx,
              D&             d,
              Subject const& subject,
              On&&           on,
              Off&&          off) {
        switch(step_) {
        case 0:
            if(!d.valid()) {
                HWTEST_SKIP(ctx.report, subject, "heater", "{}", d.link());
                return true;
            }
            static_cast<void>(d.template fresh<G>(seen_));
            step_ = 1;
            return false;
        case 1:   // the next sample is the part at rest
            if(!d.template fresh<G>(seen_)) { return false; }
            rest_ = climateOf(d.template latest<G>());
            step_ = 2;
            return false;
        case 2:
            if(!on(d)) { return false; }
            since_ = Clock::now();
            step_  = 3;
            return false;
        case 3:
            {
                if(d.template fresh<G>(seen_)) {
                    auto const now = climateOf(d.template latest<G>());
                    if(now.temperature > warmest_.temperature || !any_) {
                        warmest_ = now;
                        any_     = true;
                    }
                }
                // Over early only when both are past twice what is asked: the air dries behind the
                // warming, and a run ended at +0.8 K stood at -0.3 %RH to the rounding -- PASS and
                // FAIL by turns at the same readings (2026-09-19).
                bool const pastTwice = any_
                                    && warmest_.temperature - rest_.temperature >= 2.0F * minRise
                                    && rest_.humidity - warmest_.humidity >= 2.0F * minDrier;
                if(!pastTwice && Clock::now() - since_ < longest) { return false; }
                step_ = 4;
                return false;
            }
        case 4:
            if(!off(d)) { return false; }
            HWTEST_CHECK(
              ctx.report,
              subject,
              "heater",
              warmest_.temperature - rest_.temperature >= minRise
                && rest_.humidity - warmest_.humidity >= minDrier,
              "{:.2f} C {:.1f} %RH at rest, {:.2f} C {:.1f} %RH heated within {}",
              rest_.temperature,
              rest_.humidity,
              warmest_.temperature,
              warmest_.humidity,
              std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - since_));
            step_ = 5;
            return true;
        default: return true;
        }
    }

private:
    std::uint8_t               step_{0};
    std::uint32_t              seen_{};
    bool                       any_{false};
    Climate                    rest_{};
    Climate                    warmest_{};
    typename Clock::time_point since_{};
};

/// SHT3x: the description's Heater write group (0x306D / 0x3066, SHT3x.md:628..629).
template<typename D>
class Sht3xHeaterTest {
    using W = typename D::Chip::Heater;

public:
    template<typename Ctx>
    bool step(Ctx& ctx) {
        using P = Place<typename Ctx::Bus, D>;
        auto& d = ctx.bus.template get<D>();
        return watch_.step(
          ctx,
          d,
          P::subject(),
          [&](D& dev) { return switch_(dev, W::Value::on); },
          [&](D& dev) { return switch_(dev, W::Value::off); });
    }

private:
    /// Set on the first call, done once it is on the wire.
    bool switch_(D&                dev,
                 typename W::Value value) {
        if(!asked_) {
            static_cast<void>(dev.template set<W>(value));
            asked_ = true;
            return false;
        }
        if(dev.template pending<W>()) { return false; }
        asked_ = false;
        return true;
    }

    HeaterWatch<D> watch_{};
    bool           asked_{false};
};

/// HTU21D: the heater is bit 2 of the user register (HTU21D.md, user register; read 0xE7, write
/// 0xE6), whose reserved bits have to be written back as they were read -- so it is a
/// read-modify-write, which the test does itself. The part is command-style, and the test's
/// transactions must not fall into a measurement: they go out right after a sample has arrived,
/// when the driver has most of its period to itself.
template<typename D, typename Raw>
class Htu21dHeaterTest {
    using G = typename D::PrimaryRead;

public:
    template<typename Ctx>
    bool step(Ctx& ctx) {
        using P = Place<typename Ctx::Bus, D>;
        auto& d = ctx.bus.template get<D>();
        return watch_.step(
          ctx,
          d,
          P::subject(),
          [&](D& dev) { return on_<P>(ctx, dev); },
          [&](D& dev) { return write_<P>(ctx, dev, user_); });
    }

private:
    /// Wait for a sample, then the transaction. True when it has been answered.
    template<typename P,
             typename Ctx,
             typename Start>
    bool afterSample_(Ctx&    ctx,
                      D&      dev,
                      Start&& start,
                      bool&   ok) {
        if(!raw_.started && !dev.template fresh<G>(seen_)) { return false; }
        return raw_.run(ctx.raw, start, ok);
    }

    template<typename P,
             typename Ctx>
    bool on_(Ctx& ctx,
             D&   dev) {
        bool ok = false;
        if(!haveUser_) {
            if(!afterSample_<P>(
                 ctx,
                 dev,
                 [&] {
                     std::array<std::uint8_t, 1> const tx{0xE7};
                     return ctx.raw.transfer(P::segment, P::address, tx, 1);
                 },
                 ok))
            {
                return false;
            }
            user_     = ctx.raw.u8(0);
            haveUser_ = true;
            return false;
        }
        return write_<P>(ctx, dev, static_cast<std::uint8_t>(user_ | 0x04U));
    }

    template<typename P,
             typename Ctx>
    bool write_(Ctx&         ctx,
                D&           dev,
                std::uint8_t value) {
        bool ok = false;
        return afterSample_<P>(
          ctx,
          dev,
          [&] {
              std::array<std::uint8_t, 2> const tx{0xE6, value};
              return ctx.raw.transfer(P::segment, P::address, tx, 0);
          },
          ok);
    }

    HeaterWatch<D> watch_{};
    RawStep<Raw>   raw_{};
    std::uint32_t  seen_{};
    std::uint8_t   user_{};
    bool           haveUser_{false};
};

/// SHT4x: no heater to leave on -- a command heats for 0.1 s and measures at the end of it
/// (SHT4x.md:503, the description's on-demand `Heated` group). One heated measurement against the
/// sample before it. Only a rise is asked for: the data sheet puts no number on it, and the two on
/// the bench differ widely (2026-09-18: the SHT45 +14 K, the SHT41 +0.5 K, both repeatable). The
/// humidity is reported and not judged -- 0.1 s is too short for it to follow; it read a little
/// *higher* on the SHT45.
template<typename D>
class Sht4xHeatedTest {
    using Chip   = typename D::Chip;
    using Heated = typename Chip::Heated;

public:
    template<typename Ctx>
    bool step(Ctx& ctx) {
        using P               = Place<typename Ctx::Bus, D>;
        auto&         d       = ctx.bus.template get<D>();
        Subject const subject = P::subject();
        if(!ticket_) {
            if(!d.valid()) {
                HWTEST_SKIP(ctx.report, subject, "heater", "{}", d.link());
                return true;
            }
            rest_   = climateOf(d.latest());
            ticket_ = d.template request<Heated>();
            return false;
        }
        auto const answer = d.template answer<Heated>(ticket_);
        if(answer == Kvasir::Engine::Answer::pending) { return false; }
        auto const heated = climateOf(d.template latest<Heated>());
        HWTEST_CHECK(
          ctx.report,
          subject,
          "heater",
          answer == Kvasir::Engine::Answer::ok && heated.temperature - rest_.temperature >= 0.3F,
          "{:.2f} C {:.1f} %RH at rest, {:.2f} C {:.1f} %RH at the end of 0.1 s at 110 mW ({})",
          rest_.temperature,
          rest_.humidity,
          heated.temperature,
          heated.humidity,
          answer);
        return true;
    }

private:
    Kvasir::Engine::Ticket ticket_{};
    Climate                rest_{};
};

}   // namespace HwTest
