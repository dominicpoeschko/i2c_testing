#pragma once
#include <kvasir/StartUp/StartUp.hpp>

// PlatformExtras.hpp for the SAM D21: the bus and nothing else.
namespace Platform {
using NeoPixel = NoNeoPixel;

/// No boot record: the flash store the RP boards use is rp_common's.
[[nodiscard]] inline std::optional<std::size_t> countBoot() { return std::nullopt; }

inline void logClocks() {
    UC_LOG_I(
      "clocks: {} Hz nominal from the DFLL48M in open loop, 45..49 MHz by the data sheet "
      "(HWConfigSam.hpp): this log's times and the bus clock are off by as much",
      HW::clockSpeedValue);
}

inline void logClockFaults() {}

inline void disarmWatchdog() {}   // the SAM's is off after a reset and nothing here turns it on

[[nodiscard]] inline bool watchdogArmed() { return false; }

// No gated watchdog driver for the SAM D21 yet: the bench runs unsupervised here (no Platform::Health).
inline void statsAlive() {}

inline void busAlive() {}

inline bool volatile busRestartRequested = false;   // no supervisor, no recovery rung sets it
}   // namespace Platform

// None of the I2C devices claims a pin of its own, so nothing from main() needs listing.
using Startup = Kvasir::Startup::
  Startup<HW::ClockSettings, Clock, HW::ComBackend, Runtime, HW::PinConfig, I2c1>;
