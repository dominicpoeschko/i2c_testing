#pragma once
// The log of the RP boards' single-core images (feather, pico, pico2w): an RTT backend with a ring per logging ISR level
// and the SysTick clock. Needs the board header (HW::Board) first. Never include uc_log/uc_log.hpp here.
#include "chip/rp_common/DebuggerPresent.hpp"

// The core header for Kvasir::Nvic::ActiveIsrPriority needs the chip variant of the board header.
#include <core/SystemControl.hpp>
#include <uc_log/LogClock.hpp>
#include <uc_log/RttLog.hpp>

namespace uc_log {
static constexpr auto rttBufferSize = 16384;

// The ISR log rings (uc_log/IsrPolicy.hpp): SysTick at level 0 never logs, the interrupts at
// levels 1 and 3 do, and each of those gets its own ring. Startup checks the list against it.
using IsrRings = uc_log::IsrPolicy::
  PerLevel<Kvasir::Nvic::ActiveIsrPriority, uc_log::Levels<1, 3>, uc_log::SilentLevels<0>>;

template<>
struct ComBackend<uc_log::Tag::User>
  : public uc_log::RttLog<Kvasir::Chip::DebuggerPresent, uc_log::Rings<rttBufferSize>, IsrRings> {};
}   // namespace uc_log

#include "RpSystick.hpp"

namespace uc_log {
template<>
struct LogClock<uc_log::Tag::User> : public HW::SystickClock {};
}   // namespace uc_log
