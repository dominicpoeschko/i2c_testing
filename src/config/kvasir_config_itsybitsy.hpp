#pragma once
// The image's config header: what the libraries look up by uc_log::Tag::User - the log sink and the log clock, both
// complete. uc_log/uc_log.hpp includes it first (UC_LOG_CONFIG_HEADER: CMakeLists.txt names one config header per
// board target, CONFIG_HEADER), so every TU that logs sees the same specialisations before any log line. Never
// include uc_log/uc_log.hpp here, directly or through another header (that is a named #error).
// Board itsybitsy (SAM D21).
#include "../boards/ItsyBitsy.hpp"
//
#include "chip/atsam_common/DebuggerPresent.hpp"

#include <kvasir/Log/SystickLogClock.hpp>
#include <uc_log/LogClock.hpp>
#include <uc_log/RttLog.hpp>

namespace uc_log {
// 32 KB of RAM in all: the RTT buffers are an eighth of what the RP boards give them, and the
// interrupts share one ring (MaskedRecord) instead of having one per priority level.
template<>
struct ComBackend<uc_log::Tag::User>
  : public uc_log::RttLog<Kvasir::Chip::DebuggerPresent,
                          uc_log::Rings<2048, 512>,
                          uc_log::IsrPolicy::MaskedRecord> {};
}   // namespace uc_log

namespace HW {
static constexpr auto clockSpeedValue = Board::clockHz;

using SystickClock = Kvasir::Log::SystickLogClock<clockSpeedValue>;
}   // namespace HW

namespace uc_log {
template<>
struct LogClock<uc_log::Tag::User> : public HW::SystickClock {};
}   // namespace uc_log
