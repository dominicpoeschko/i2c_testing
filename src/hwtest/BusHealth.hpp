#pragma once

#include "Report.hpp"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace HwTest {

/// An answer in the boot scan that is in order though no part of the Bus owns it.
struct KnownOther {
    std::size_t  segment{};   ///< as the Bus numbers them: 0 in front, 1 + n behind channel n
    std::uint8_t address{};
};

/// What no part's counters show: the line itself (doc/bench-wiring.md section 8). A part that
/// holds SDA costs whoever talks next an error, not itself, and a board in the wrong channel is
/// "absent" where it belongs -- on 2026-09-19 every part passed its own checks between two
/// recoveries of a bus that locked for minutes. Subject `U i2c`:
///
/// - `scan`        every switch was there, no probe ended in a bus fault, and nothing answered
///                 that no part of the Bus owns on that segment (a board in the wrong channel, a
///                 TLV493D that came up at 0x1F)
/// - `boot`        from reset to the end of the bring-up window: no timeout, no stuck SDA, no
///                 recovery sequence
/// - `soak`        the same over the soak, with every driver and the chip tests running
/// - `forced-stop` the recovery never had to push SDA high (LineRecovery's last resort: a
///                 slave that holds SDA through nine clocks and a STOP)
///
/// The spurious interrupts are told in `soak`'s detail and not judged: their cause is open.
template<typename I2c>
class BusHealth {
    struct Faults {
        std::uint32_t timeouts{};
        std::uint32_t sdaLowAfterAbort{};
        std::uint32_t idleStuck{};
        std::uint32_t recoveries{};
        std::uint32_t drained{};
        std::uint32_t waitsExhausted{};
        std::uint32_t spuriousIsr{};
        std::uint32_t forcedStops{};

        static Faults read() {
            return {.timeouts         = I2c::timeouts(),
                    .sdaLowAfterAbort = I2c::sdaLowAfterAbort(),
                    .idleStuck        = I2c::Recovery::idleStuck(),
                    .recoveries       = I2c::Recovery::recoveries(),
                    .drained          = I2c::drainedRequests(),
                    .waitsExhausted   = I2c::disableWaitsExhausted(),
                    .spuriousIsr      = I2c::spuriousIsr(),
                    .forcedStops      = I2c::Recovery::forcedStops()};
        }

        [[nodiscard]] Faults since(Faults const& then) const {
            return {.timeouts         = timeouts - then.timeouts,
                    .sdaLowAfterAbort = sdaLowAfterAbort - then.sdaLowAfterAbort,
                    .idleStuck        = idleStuck - then.idleStuck,
                    .recoveries       = recoveries - then.recoveries,
                    .drained          = drained - then.drained,
                    .waitsExhausted   = waitsExhausted - then.waitsExhausted,
                    .spuriousIsr      = spuriousIsr - then.spuriousIsr,
                    .forcedStops      = forcedStops - then.forcedStops};
        }

        [[nodiscard]] bool clean() const {
            return timeouts == 0 && sdaLowAfterAbort == 0 && idleStuck == 0 && recoveries == 0
                && drained == 0 && waitsExhausted == 0;
        }
    };

    static constexpr Subject subject{"U", "i2c"};

public:
    /// At the end of the bring-up window. `known`: the answers that are in order though no part
    /// of the Bus owns them -- a part's second address (KnownOther); each may be there or not.
    /// `partial`: this build drives a subset of what is wired (BenchParts.hpp `PartialBench`),
    /// so answers it does not own are the rest of the bench and not a fault -- they are still
    /// counted, and the bus faults and missing switches are still judged.
    template<typename Scan,
             typename Known>
    void begin(Scan const&  scan,
               Known const& known,
               bool         partial,
               Report&      report) {
        std::size_t explained = 0;
        for(auto const& k : known) {
            if(scan.found(k.segment, k.address)) { ++explained; }
        }
        auto const strangers = scan.others() > explained ? scan.others() - explained : 0;
        HWTEST_CHECK(report,
                     subject,
                     "scan",
                     (partial || strangers == 0) && scan.faults() == 0
                       && scan.missingSwitches() == 0,
                     "{} answer(s) no part of the Bus owns there{} ({} more are a part's known "
                     "second address), {} bus fault(s) or lost probe(s), missing switches {:#x}",
                     strangers,
                     std::string_view{partial ? ", which this part list does not claim" : ""},
                     explained,
                     scan.faults(),
                     scan.missingSwitches());
        atSoak_ = Faults::read();
        HWTEST_CHECK(report,
                     subject,
                     "boot",
                     atSoak_.clean(),
                     "{} timeout(s), {} SDA low after an abort, {} SDA stuck while idle, {} "
                     "recovery sequence(s), {} request(s) drained",
                     atSoak_.timeouts,
                     atSoak_.sdaLowAfterAbort,
                     atSoak_.idleStuck,
                     atSoak_.recoveries,
                     atSoak_.drained);
    }

    /// At the end of the soak.
    void end(std::chrono::milliseconds soakArg,
             Report&                   report) {
        auto const now = Faults::read();
        auto const f   = now.since(atSoak_);
        HWTEST_CHECK(report,
                     subject,
                     "soak",
                     f.clean(),
                     "{} timeout(s), {} SDA low after an abort, {} SDA stuck while idle, {} "
                     "recovery sequence(s), {} spurious interrupt(s) in {}",
                     f.timeouts,
                     f.sdaLowAfterAbort,
                     f.idleStuck,
                     f.recoveries,
                     f.spuriousIsr,
                     soakArg);
        HWTEST_CHECK(report,
                     subject,
                     "forced-stop",
                     now.forcedStops == 0,
                     "{} since reset",
                     now.forcedStops);
    }

private:
    Faults atSoak_{};
};

}   // namespace HwTest
