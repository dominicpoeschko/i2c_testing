#pragma once

#include "../Report.hpp"
#include "Pilot.hpp"

#include <chrono>
#include <cmath>
#include <cstdint>
#include <kvasir/Devices/Quantities.hpp>
#include <string_view>

/// The interactive mode (`just hwtest interactive`): somebody at the bench does what a line asks
/// and the part has to notice, through its driver. No answer is typed: the reaction *is* the
/// answer, and where a person has to judge something a sensor cannot see -- text on a display --
/// they say yes by touching the MPR121. No reaction within `Patience` is a FAIL.
///
///     HWTEST|ASK|<segment>|<chip>|<what to do>
///
/// The line is repeated in a burst: the host's log printer writes its file in ~8 KB blocks, and a
/// prompt that sits in that buffer is no prompt. scripts/hwtest.py shows each one once.
namespace HwTest {

constexpr auto          patience = std::chrono::seconds{25};
constexpr std::uint32_t askBurst = 140;
constexpr auto          askEvery = std::chrono::milliseconds{5};

/// Ask, then watch. `Probe` has `static float value(D const&)` -- the number that has to move --
/// and `static bool reacted(float rest, float now)`.
template<typename D, typename Probe>
class ReactionTest {
    using Clock = typename D::ClockT;

public:
    template<typename Ctx>
    bool step(Ctx& ctx) {
        if(ctx.mode < Mode::interactive) { return true; }
        using P               = Place<typename Ctx::Bus, D>;
        auto const&   d       = ctx.bus.template get<D>();
        Subject const subject = P::subject();
        switch(step_) {
        case 0:
            if(!Probe::ready(d)) {
                HWTEST_SKIP(ctx.report, subject, Probe::check, "{}", d.link());
                return true;
            }
            rest_  = Probe::value(d);
            since_ = Clock::now();
            step_  = 1;
            return false;
        case 1:
            if(Clock::now() - since_ < askEvery) { return false; }
            since_ = Clock::now();
            UC_LOG_W("HWTEST|ASK|{}|{}|{}", subject.segment, subject.chip, Probe::ask);
            if(++asked_ < askBurst) { return false; }
            step_ = 2;
            return false;
        case 2:
            {
                auto const now     = Probe::value(d);
                auto const reacted = Probe::reacted(rest_, now);
                if(!reacted && Clock::now() - since_ < patience) { return false; }
                HWTEST_CHECK(ctx.report,
                             subject,
                             Probe::check,
                             reacted,
                             "{:.1f} at rest, {:.1f} after: {}",
                             rest_,
                             now,
                             Probe::ask);
            }
            step_ = 3;
            return true;
        default: return true;
        }
    }

private:
    std::uint8_t               step_{0};
    std::uint32_t              asked_{0};
    float                      rest_{};
    typename Clock::time_point since_{};
};

/// A light sensor covered by a hand: under four tenths of what it read.
template<typename D>
struct CoverLight {
    static constexpr std::string_view check = "covered";
    static constexpr std::string_view ask   = "cover this light sensor with a finger";

    static bool ready(D const& d) { return d.valid() && value(d) > 10.0F; }

    static float value(D const& d) {
        return Kvasir::Units::in(d.latest().lux(), Kvasir::Units::si::lux);
    }

    static bool reacted(float rest,
                        float now) {
        return now < 0.4F * rest;
    }
};

/// The time-of-flight sensor with a hand a few centimetres over it.
template<typename D>
struct HandOverRange {
    static constexpr std::string_view check = "near";
    static constexpr std::string_view ask   = "hold a hand 3 cm over the VL53L1X";

    static bool ready(D const& d) { return d.valid(); }

    static float value(D const& d) {
        return Kvasir::Units::in(d.latest().distance,
                                 Kvasir::Units::si::milli<Kvasir::Units::si::metre>);
    }

    static bool reacted(float,
                        float now) {
        return now < 60.0F;
    }
};

/// Any electrode of the MPR121 touched.
template<typename D>
struct TouchPad {
    static constexpr std::string_view check = "touched";
    static constexpr std::string_view ask   = "touch any pad of the MPR121";

    static bool ready(D const& d) { return d.template valid<typename D::Chip::Touch>(); }

    static float value(D const& d) {
        return static_cast<float>(d.template latest<typename D::Chip::Touch>().touched);
    }

    static bool reacted(float,
                        float now) {
        return now != 0.0F;
    }
};

/// The rotary encoder turned, the slider moved.
template<typename D>
struct TurnKnob {
    static constexpr std::string_view check = "turned";
    static constexpr std::string_view ask   = "turn the rotary encoder";

    static bool ready(D const& d) { return d.valid(); }

    static float value(D const& d) { return static_cast<float>(d.latest().count); }

    static bool reacted(float rest,
                        float now) {
        return now != rest;
    }
};

template<typename D>
struct MoveSlider {
    static constexpr std::string_view check = "moved";
    static constexpr std::string_view ask   = "move the slider a good way";

    static bool ready(D const& d) { return d.valid(); }

    static float value(D const& d) {
        return Kvasir::Units::in(d.latest().percent(), Kvasir::Units::mpu::percent);
    }

    static bool reacted(float rest,
                        float now) {
        return std::abs(now - rest) > 15.0F;
    }
};

/// A motion part turned over: gravity leaves the axis it was on. The value is the largest axis, in
/// mg, signed.
template<typename D>
struct TurnOver {
    static constexpr std::string_view check = "turned-over";
    static constexpr std::string_view ask   = "turn this motion board onto another side";

    static bool ready(D const& d) { return d.valid(); }

    static float value(D const& d) {
        namespace U   = Kvasir::Units;
        auto const& m = d.latest();
        float       x{};
        float       y{};
        float       z{};
        if constexpr(requires { m.accel[0]; }) {
            x = U::in(m.accel[0], U::si::milli<U::si::standard_gravity>);
            y = U::in(m.accel[1], U::si::milli<U::si::standard_gravity>);
            z = U::in(m.accel[2], U::si::milli<U::si::standard_gravity>);
        } else {
            x = U::in(m.x, U::si::milli<U::si::standard_gravity>);
            y = U::in(m.y, U::si::milli<U::si::standard_gravity>);
            z = U::in(m.z, U::si::milli<U::si::standard_gravity>);
        }
        // which axis carries gravity, and which way: 1..3, signed
        auto const ax = std::abs(x);
        auto const ay = std::abs(y);
        auto const az = std::abs(z);
        if(ax >= ay && ax >= az) { return x > 0 ? 1.0F : -1.0F; }
        if(ay >= az) { return y > 0 ? 2.0F : -2.0F; }
        return z > 0 ? 3.0F : -3.0F;
    }

    static bool reacted(float rest,
                        float now) {
        return now != rest;
    }
};

/// A character LCD: a row written through the driver, and a person who reads it says so on the
/// MPR121. `Lcd` is the display, `Pad` the MPR121.
template<typename Lcd, typename Pad>
class ReadDisplayTest {
    using Clock = typename Lcd::ClockT;
    using W     = typename Lcd::Chip::Line;
    using Touch = typename Pad::Chip::Touch;

    static constexpr std::string_view ask
      = "if this LCD's first row reads 'HWTEST touch pad', touch the MPR121";

public:
    template<typename Ctx>
    bool step(Ctx& ctx) {
        if(ctx.mode < Mode::interactive) { return true; }
        using P               = Place<typename Ctx::Bus, Lcd>;
        auto&         lcd     = ctx.bus.template get<Lcd>();
        auto const&   pad     = ctx.bus.template get<Pad>();
        Subject const subject = P::subject();
        switch(step_) {
        case 0:
            if(lcd.absent() || !pad.template valid<Touch>()) {
                HWTEST_SKIP(ctx.report, subject, "read", "{} / {}", lcd.link(), pad.link());
                return true;
            }
            static_cast<void>(lcd.template set<W>(0, Lcd::Chip::Text::of("HWTEST touch pad")));
            since_ = Clock::now();
            step_  = 1;
            return false;
        case 1:   // not while a finger is still on it from the test before
            if(pad.template latest<Touch>().any() && Clock::now() - since_ < patience) {
                return false;
            }
            step_ = 2;
            return false;
        case 2:
            if(Clock::now() - since_ < askEvery) { return false; }
            since_ = Clock::now();
            UC_LOG_W("HWTEST|ASK|{}|{}|{}", subject.segment, subject.chip, ask);
            if(++asked_ < askBurst) { return false; }
            step_ = 3;
            return false;
        case 3:
            {
                auto const touched = pad.template latest<Touch>().any();
                if(!touched && Clock::now() - since_ < patience) { return false; }
                HWTEST_CHECK(ctx.report,
                             subject,
                             "read",
                             touched,
                             "somebody read the row and said so: {}",
                             touched);
            }
            static_cast<void>(lcd.template set<W>(0, Lcd::Chip::Text::of("")));
            step_ = 4;
            return true;
        default: return true;
        }
    }

private:
    std::uint8_t               step_{0};
    std::uint32_t              asked_{0};
    typename Clock::time_point since_{};
};

}   // namespace HwTest
