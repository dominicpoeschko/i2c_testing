#pragma once
// Included by Platform.hpp: what the chip family brings beyond the bus, and the Startup list.
// Both families offer the same names in namespace Platform, so no main asks which one it is:
//
//   Platform::NeoPixel        turn() / ready() / send(): the WS2812 driver, or one that is
//                             never ready where the board has no such LED
//   Platform::countBoot()     one more boot in the chip's own flash: the count, or nothing
//   Platform::logClocks()     what the clock tree measures of itself, as a log line
//   Platform::logClockFaults()  a line when the clock had to be repaired (clk_sys resus)
//   Platform::Health          the health-gated watchdog's supervisor (kvasir/Health/Health.hpp), RP only: the
//                             Startup list drives it (Kvasir::Health::Service<> after Platform::BusProgress,
//                             the bus check's beat; its runtimeInit holds the watchdog off and reports the
//                             run before's starvation). The SAM bench runs unsupervised
//   Platform::DriverFaults    the bus driver's fault counters as one comparable value
//   Platform::statsAlive() / busAlive()   the two health checks' check-ins
//   Platform::watchdogArmed() whether a watchdog is already counting at boot
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace Platform {
/// Where a board has no NeoPixel: never ready, so nothing is ever sent.
struct NoNeoPixel {
    static void turn() {}

    [[nodiscard]] static bool ready() { return false; }

    template<typename Pixels>
    [[nodiscard]] static bool send(Pixels) {
        return false;
    }
};

/// The bus driver's own fault counters, as one value that can be compared with the last one reported (main.cpp's
/// stats line, PlatformExtrasRp.hpp's bus check).
struct DriverFaults {
    std::uint32_t timeouts{};
    std::uint32_t sdaLowAfterAbort{};
    std::uint32_t idleStuck{};
    std::uint32_t recoveries{};
    std::uint32_t drained{};
    std::uint32_t waitsExhausted{};
    std::uint32_t spuriousIsr{};

    bool operator==(DriverFaults const&) const = default;

    static DriverFaults read() {
        return {.timeouts         = I2c1::timeouts(),
                .sdaLowAfterAbort = I2c1::sdaLowAfterAbort(),
                .idleStuck        = I2c1::Recovery::idleStuck(),
                .recoveries       = I2c1::Recovery::recoveries(),
                .drained          = I2c1::drainedRequests(),
                .waitsExhausted   = I2c1::disableWaitsExhausted(),
                .spuriousIsr      = I2c1::spuriousIsr()};
    }
};
}   // namespace Platform

#ifdef I2C_TESTING_CHIP_SAM
    #include "PlatformExtrasSam.hpp"
#else
    #include "PlatformExtrasRp.hpp"
#endif
