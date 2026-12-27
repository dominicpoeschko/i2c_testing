#pragma once

#include "../Report.hpp"
#include "../Wiring.hpp"
#include "Pilot.hpp"

#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <kvasir/Devices/Quantities.hpp>

/// The loopback mode (`just hwtest loopback`): two drivers held against each other through a wire
/// of Wiring.hpp -- what one writes, the other has to measure, in volts. Nothing of this runs in
/// auto mode; a loop that Wiring.hpp does not declare is a SKIP.
namespace HwTest {

/// A part that turns a code into a fraction of the supply (a DAC, a potentiometer wired as a
/// divider) into an ADC input: for each code, `Supply * code / FullScale` within 3 % and 25 mV.
/// `FullScale` is the data sheet's: 64 for the MCP47A1 (MCP47A1.md:11, wiper code 00h..40h), 127
/// for the DS3502 and the MCP4018 (seven bits, 128 taps). The codes stay under the ADC's range.
template<typename Src, typename W, unsigned FullScale, typename Adc, int Input, std::array Codes>
class CodeToVoltLoop {
    using Clock = typename Adc::ClockT;

    /// A few sweeps of the ADC (100 ms each) after the write.
    static constexpr auto settle = std::chrono::milliseconds{600};

public:
    template<typename Ctx>
    bool step(Ctx& ctx) {
        if(ctx.mode < Mode::loopback) { return true; }
        using P               = Place<typename Ctx::Bus, Src>;
        Subject const subject = P::subject();
        if constexpr(Input < 0) {
            HWTEST_SKIP(ctx.report, subject, "loop-adc", "not wired (Wiring.hpp)");
            return true;
        } else {
            auto& src = ctx.bus.template get<Src>();
            auto& adc = ctx.bus.template get<Adc>();
            if(!started_) {
                if(!adc.valid() || src.absent()) {
                    HWTEST_SKIP(ctx.report, subject, "loop-adc", "{} / {}", src.link(), adc.link());
                    return true;
                }
                started_ = true;
                static_cast<void>(src.template set<W>(Codes[index_]));
                since_ = Clock::now();
                return false;
            }
            if(src.template pending<W>() || Clock::now() - since_ < settle) { return false; }
            auto const volt
              = Kvasir::Units::in(adc.latest().voltage(Input), Kvasir::Units::si::volt);
            auto const wanted = Wiring::supplyVolt * static_cast<float>(Codes[index_])
                              / static_cast<float>(FullScale);
            worst_            = std::max(worst_, std::abs(volt - wanted) - 0.03F * wanted);
            UC_LOG_I("loop {} -> {} input {}: code {} is {:.3f} V, measured {:.3f} V",
                     Src::Chip::name,
                     Adc::Chip::name,
                     Input,
                     Codes[index_],
                     wanted,
                     volt);
            if(++index_ < Codes.size()) {
                static_cast<void>(src.template set<W>(Codes[index_]));
                since_ = Clock::now();
                return false;
            }
            HWTEST_CHECK(
              ctx.report,
              subject,
              "loop-adc",
              worst_ <= 0.025F,
              "{} codes into {} input {}: the worst is {:.3f} V past 3 %, 0.025 V allowed",
              Codes.size(),
              Adc::Chip::name,
              Input,
              worst_);
            return true;
        }
    }

private:
    bool                       started_{false};
    std::size_t                index_{0};
    float                      worst_{-1.0F};
    typename Clock::time_point since_{};
};

/// MCP23017: one pin driven, another reading it, both ways up. The driven pin's neighbours stay
/// inputs with pull-ups, so a wire to the wrong pin reads 1 whatever is driven.
template<typename D, int From, int To>
class ExpanderLoop {
    using Chip  = typename D::Chip;
    using Clock = typename D::ClockT;

public:
    template<typename Ctx>
    bool step(Ctx& ctx) {
        if(ctx.mode < Mode::loopback) { return true; }
        using P               = Place<typename Ctx::Bus, D>;
        Subject const subject = P::subject();
        if constexpr(From < 0 || To < 0) {
            HWTEST_SKIP(ctx.report, subject, "loop-pin", "not wired (Wiring.hpp)");
            return true;
        } else {
            auto&                   d    = ctx.bus.template get<D>();
            constexpr std::uint16_t from = std::uint16_t{1} << From;
            constexpr std::uint16_t to   = std::uint16_t{1} << To;
            if(step_ != 0
               && (d.pending() || Clock::now() - since_ < std::chrono::milliseconds{200}))
            {
                return false;
            }
            switch(step_) {
            case 0:
                if(!d.valid()) {
                    HWTEST_SKIP(ctx.report, subject, "loop-pin", "{}", d.link());
                    return true;
                }
                static_cast<void>(d.template set<typename Chip::PullUp>(0xFFFF));
                static_cast<void>(d.template set<typename Chip::Output>(0x0000));
                static_cast<void>(
                  d.template set<typename Chip::Direction>(static_cast<std::uint16_t>(~from)));
                break;
            case 1:
                low_ = (d.latest().port & to) == 0;
                static_cast<void>(d.template set<typename Chip::Output>(from));
                break;
            case 2:
                HWTEST_CHECK(ctx.report,
                             subject,
                             "loop-pin",
                             low_ && (d.latest().port & to) != 0,
                             "pin {} driven low then high, pin {} read low {} then high {}",
                             From,
                             To,
                             low_,
                             (d.latest().port & to) != 0);
                static_cast<void>(d.template set<typename Chip::Direction>(0xFFFF));
                static_cast<void>(d.template set<typename Chip::Output>(0x0000));
                break;
            default: return true;
            }
            since_ = Clock::now();
            ++step_;
            return false;
        }
    }

private:
    std::uint8_t               step_{0};
    bool                       low_{false};
    typename Clock::time_point since_{};
};

}   // namespace HwTest
