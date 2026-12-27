#pragma once
// The RP boards' SysTick clock, for the config headers in this directory: the log clock of the single-core images and
// core 0's half of the combo's. Needs the board header (HW::Board) first. Never include uc_log/uc_log.hpp here.
#include <core/Systick.hpp>

namespace HW {
static constexpr auto clockSpeedValue = Board::clockHz;

struct SystickClockConfig {
    static constexpr auto clockBase = Kvasir::Systick::useProcessorClock;

    static constexpr auto clockSpeed     = clockSpeedValue;
    static constexpr auto minOverrunTime = std::chrono::years(15);
};

using SystickClock = Kvasir::Systick::SystickClockBase<SystickClockConfig>;
}   // namespace HW
