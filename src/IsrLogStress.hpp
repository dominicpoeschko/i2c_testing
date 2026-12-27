#pragma once

// Two interrupts of different priorities logging hard at the same time: the bench test for
// uc_log's ISR record guard (Kvasir_SDK, uc_log/CortexM.hpp). Compiled in with
// -DI2C_TESTING_ISR_LOG_STRESS=ON (CMakeLists.txt) and left out otherwise.
//
// Two TIMER0 alarms re-arm themselves from their own handlers: `Low` at NVIC priority 3 logs
// two lines every 4 ms, `High` at priority 1 one line every 2.7 ms. The periods are coprime
// enough that High lands inside Low's handler a few times a second -- and, without the guard,
// inside one of Low's records, which the host then cannot decode. Every line carries the
// handler's own count, so the log on the host can be checked for lines missing or out of
// order, and the printer's stderr for "corrupted data removed". High counts how often it found
// Low's handler active (`nested`), which is what proves the two really did overlap; the main
// loop reports the counts every StatsPeriod.
//
// SysTick (priority 0) keeps ticking above both, so the clock's reading is exercised from
// nested handlers as well.

#include "ApplicationConfig.hpp"   // the alarms and their clock: Startup needs them too

#include <atomic>
#include <chrono>
#include <cstdint>

namespace IsrLogStress {

using namespace std::chrono_literals;

static constexpr auto LowPeriod  = 4000us;
static constexpr auto HighPeriod = 2700us;

inline std::atomic<std::uint32_t> lowFired{};
inline std::atomic<std::uint32_t> highFired{};
inline std::atomic<std::uint32_t> nested{};   ///< High handlers that found Low's active
inline std::atomic<bool>          inLow{};

inline void onLow() {
    inLow.store(true, std::memory_order_relaxed);
    auto const n = lowFired.fetch_add(1, std::memory_order_relaxed) + 1;
    UC_LOG_I("low a {} {} {} {}", n, n * 3U, n ^ 0x5A5AU, std::uint8_t(n));
    UC_LOG_I("low b {} {}", n, n * 7U);
    inLow.store(false, std::memory_order_relaxed);
    Low::armIn(LowPeriod);
}

inline void onHigh() {
    if(inLow.load(std::memory_order_relaxed)) { nested.fetch_add(1, std::memory_order_relaxed); }
    auto const n = highFired.fetch_add(1, std::memory_order_relaxed) + 1;
    UC_LOG_I("high {} {}", n, n * 5U);
    High::armIn(HighPeriod);
}

/// Arm both; from then on they keep themselves going.
inline void start() {
    Low::armIn(LowPeriod);
    High::armIn(HighPeriod);
}

inline void report() {
    UC_LOG_I("isr log stress: low {} high {} nested {}",
             lowFired.load(std::memory_order_relaxed),
             highFired.load(std::memory_order_relaxed),
             nested.load(std::memory_order_relaxed));
}

}   // namespace IsrLogStress
