#pragma once
// The image's config header: what the libraries look up by uc_log::Tag::User - the log sink and the log clock, both
// complete. uc_log/uc_log.hpp includes it first (UC_LOG_CONFIG_HEADER: CMakeLists.txt names one config header per
// board target, CONFIG_HEADER), so every TU that logs sees the same specialisations before any log line. Never
// include uc_log/uc_log.hpp here, directly or through another header (that is a named #error).
// The combo (Combo.hpp, board feather): both cores log.
#include "../boards/Feather.hpp"
//
#include "chip/rp_common/DebuggerPresent.hpp"

#include <chip/rp_common/Sio.hpp>
#include <chip/rp_common/WaitBounds.hpp>   // Register::CpuHzCeiling<Tag::User>: the loss policy's CPU ceiling
#include <uc_log/LogClock.hpp>
#include <uc_log/RttLog.hpp>

namespace uc_log {
static constexpr auto RttBufferSize = 16384;

// One RTT up buffer per (core, context), 0/1 core 0's thread and ISRs, 2/3 core 1's - one producer per ring, no lock
// on the log path. A record from an ISR is written with interrupts masked, so the USB, I2C and resus interrupts of
// core 0 share its ISR ring.
template<>
struct ComBackend<uc_log::Tag::User>
  : public uc_log::RttLog<
      Kvasir::Chip::DebuggerPresent,
      uc_log::RingLayout<uc_log::TwoCores<Kvasir::Sio::CpuId>>,
      uc_log::Rings<RttBufferSize>,
      uc_log::IsrPolicy::MaskedRecord,
      uc_log::LossPolicy::Counted<Kvasir::Register::CpuHzCeiling<Kvasir::Tag::User>::value>> {
};   // a dropped record is counted and announced (plans/zephyr_ideas/05)
}   // namespace uc_log

#include "RpSystick.hpp"

namespace HW {
// Core 1's SysTick: its own counter (SysTick is per core, banked at one address), given core 0's
// epoch at launch by Kvasir::Multicore::ClockSync (Combo.hpp's core 1 list). Both count clk_sys,
// so they never drift apart.
struct Core1SystickConfig : SystickClockConfig {
    static constexpr bool synchronised = true;
};

using Core1SystickClock = Kvasir::Systick::SystickClockBase<Core1SystickConfig>;

/// The log's clock when both cores log: each core reads its own SysTick - core 0 the bench's
/// SystickClock, core 1 its synchronised one - so the two cores' lines share one time line.
struct CoreSystickClock {
    using duration   = SystickClock::duration;
    using rep        = duration::rep;
    using period     = duration::period;
    using time_point = std::chrono::time_point<CoreSystickClock, duration>;

    static constexpr bool is_steady = true;

    static time_point now() {
        return time_point{Kvasir::Sio::cpuId() == 0 ? SystickClock::now().time_since_epoch()
                                                    : Core1SystickClock::now().time_since_epoch()};
    }
};
}   // namespace HW

namespace uc_log {
template<>
struct LogClock<uc_log::Tag::User> : public HW::CoreSystickClock {};
}   // namespace uc_log
