#pragma once

#include "BusHealth.hpp"
#include "Generic.hpp"
#include "RawAccess.hpp"
#include "Report.hpp"
#include "Shapes.hpp"
#include "tests/Pilot.hpp"

#include <array>
#include <chrono>
#include <cmake_git_version/version.hpp>
#include <cstddef>
#include <cstdint>
#include <kvasir/Devices/I2C/BusScan.hpp>
#include <kvasir/Port/Extends.hpp>
#include <tuple>
#include <utility>

namespace HwTest {

/// How long the drivers get to bring every part up before anybody is judged. The slowest
/// bring-ups on the bench are a second or two; a part parked by three NAKs is probed at 1, 2, 4 s.
constexpr auto bringUp = std::chrono::seconds{10};
/// How long the rates and error counters are watched at least. The chip tests run inside it:
/// their transactions are traffic like any other, and a driver has to keep its rate beside them.
constexpr auto          soak           = std::chrono::seconds{30};
constexpr auto          doneEvery      = std::chrono::seconds{5};
constexpr auto          doneBurstEvery = std::chrono::milliseconds{20};
constexpr std::uint32_t doneBurst      = 200;

/// What a firmware owes its parts on top of the engine, for a Runner that has nothing to add.
struct NoHooks {
    template<typename BusT>
    void start(BusT&) {}

    template<typename BusT,
             typename TimePoint>
    void turn(BusT&,
              TimePoint) {}
};

/// One run of the hardware test over a Bus (doc/hwtest.md): the boot scan alone on the wire, the
/// drivers for BringUp, then the soak with the chip tests of `Tests` one after another inside it,
/// then the totals -- and after that the bus kept alive and DONE said again every few seconds.
/// The bench's firmware (main.cpp) and the single-chip guest (guest.cpp) are both this, over
/// their own Bus and their own list of tests.
///
/// `After` is a second list of tests, run one after another once the soak has been judged: the
/// ones that break something on purpose (a part sent to its other address), whose errors and
/// bring-ups must not count against the part.
///
/// `Hooks` is what the application does beside the engine: `start(bus)` once before the scan,
/// `turn(bus, now)` every loop turn once the drivers run. `Startup` is the image's Startup: the loop is a
/// hand loop, so it runs the chip's entries itself (`runChipEntries<Hook::MainLoop>()`).
template<typename BusT,
         typename MuxT,
         typename Policy,
         typename Catalogue,
         typename Tests,
         typename I2c,
         typename StackProtector,
         typename Startup,
         Mode RunMode,
         typename Hooks = NoHooks,
         typename After = std::tuple<>>
struct Runner {
    using Clock   = typename BusT::ClockT;
    using Scan    = Kvasir::I2C::BusScan<BusT, Catalogue>;
    using Raw     = RawAccess<BusT, MuxT, Policy>;
    using Context = HwTest::Context<BusT, Raw>;

    BusT           bus{};
    Scan           scan{bus};
    Raw            raw{bus};
    Report         report{};
    Generic<BusT>  generic{};
    BusHealth<I2c> busHealth{};
    Shapes<BusT>   shapes{};
    Tests          tests{};
    After          after{};
    Hooks          hooks{};

    Runner() = default;

    Runner(Runner const&)            = delete;
    Runner& operator=(Runner const&) = delete;

    /// Test `index`, one step. True when it is done, or when there is no such test.
    bool stepTest(std::size_t index,
                  Context&    ctx) {
        return stepIn(tests, index, ctx);
    }

    /// `U firmware sanitizer`: the run made no undefined-behaviour report (Kvasir_SDK ubsan.hpp
    /// counts them; the log line of one is easily lost among 400 verdicts). Only a build with the
    /// sanitizers in it can say so -- `just hwtest auto --variant hwtest_sanitize`.
    void judgeSanitizer() {
        constexpr Subject subject{"U", "firmware"};
#ifdef __has_feature
    #if __has_feature(undefined_behavior_sanitizer)
        HWTEST_CHECK(report,
                     subject,
                     "sanitizer",
                     Kvasir::Ubsan::ubsanReports.count == 0,
                     "{} report(s), the last from {:#010x}",
                     Kvasir::Ubsan::ubsanReports.count,
                     Kvasir::Ubsan::ubsanReports.lastReturnAddress);
        return;
    #endif
#endif
        HWTEST_SKIP(report, subject, "sanitizer", "not a sanitize build");
    }

    /// The same for the `After` list.
    bool stepAfter(std::size_t index,
                   Context&    ctx) {
        return stepIn(after, index, ctx);
    }

    /// Test `index` of a list, one step; true for an index the list does not have.
    template<typename List>
    static bool stepIn([[maybe_unused]] List&    list,
                       std::size_t               index,
                       [[maybe_unused]] Context& ctx) {
        return [&]<std::size_t... I>(std::index_sequence<I...>) {
            return index >= sizeof...(I) || ((I == index && std::get<I>(list).step(ctx)) || ...);
        }(std::make_index_sequence<std::tuple_size_v<List>>{});
    }

    template<
      bool
        ReturnWhenDone>   // run() and runToDone() (below: the log lines here keep their line numbers)
    void runLoop() {
        UC_LOG_I("HWTEST|START|{}|mode={}|parts={}",
                 CMakeGitVersion::fullVersion,
                 name(RunMode),
                 BusT::parts);

        scan.start(Scan::Owned::probe);
        hooks.start(bus);

        enum class Phase : std::uint8_t { scanning, bringUp, soak, afterTests, done };
        Phase         phase     = Phase::scanning;
        auto          since     = Clock::now();
        auto          nextDone  = since;
        std::size_t   test      = 0;
        std::uint32_t doneLines = 0;
        Context       ctx{bus, raw, report, RunMode};

        while(true) {
            auto const now = Clock::now();
            I2c::turn();
            scan.turn();

            switch(phase) {
            case Phase::scanning:
                // The scan alone, as in main.cpp: only the switch runs, which the scan claims.
                bus.template turnOf<MuxT>();   // the Bus's set, not a set of its own
                if(scan.scanned()) {
                    phase = Phase::bringUp;
                    since = now;
                }
                break;
            case Phase::bringUp:
                bus.turn();
                if(now - since >= bringUp) {
                    // A part list that drives a subset of what is wired says so
                    // (BenchParts.hpp `PartialBench`): the rest of the bench answers the boot
                    // scan, and those answers are not this firmware's to explain.
                    constexpr bool partial = [] {
                        if constexpr(requires { Hooks::partialBench; }) {
                            return Hooks::partialBench;
                        } else {
                            return false;
                        }
                    }();
                    if constexpr(requires { Hooks::knownOthers; }) {
                        busHealth.begin(scan, Hooks::knownOthers, partial, report);
                    } else {
                        busHealth.begin(scan, std::array<KnownOther, 0>{}, partial, report);
                    }
                    generic.begin(bus, scan, report);
                    phase = Phase::soak;
                    since = now;
                }
                break;
            case Phase::soak:
                bus.turn();
                if(test < std::tuple_size_v<Tests> && stepTest(test, ctx)) { ++test; }
                if(now - since >= soak && test >= std::tuple_size_v<Tests>) {
                    auto const soakHere
                      = std::chrono::duration_cast<std::chrono::milliseconds>(now - since);
                    busHealth.end(soakHere, report);
                    judgeSanitizer();
                    generic.end(bus, soakHere, report);
                    shapes.judge(bus, report);
                    phase = Phase::afterTests;
                    test  = 0;
                }
                break;
            case Phase::afterTests:
                bus.turn();
                if(test < std::tuple_size_v<After> && stepAfter(test, ctx)) { ++test; }
                if(test >= std::tuple_size_v<After>) {
                    phase    = Phase::done;
                    nextDone = now;
                }
                break;
            case Phase::done:
                bus.turn();
                if(now >= nextDone) {
                    // The host's log printer writes its file in ~8 KB bursts, and a finished run
                    // is quiet: the first DONE lines come fast, to push the verdicts before them
                    // out of the printer and into the file scripts/hwtest.py is reading.
                    nextDone = now + (doneLines < doneBurst ? doneBurstEvery : doneEvery);
                    ++doneLines;
                    UC_LOG_I("HWTEST|DONE|pass={} fail={} skip={}|mode={}",
                             report.pass,
                             report.fail,
                             report.skip,
                             name(RunMode));
                }
                break;
            }
            if(phase != Phase::scanning) { hooks.turn(bus, now); }
            StackProtector::turn();
            Startup::template runChipEntries<
              Kvasir::Hook::MainLoop>();   // RP: the degraded boot's switch-up
            if constexpr(ReturnWhenDone) {
                if(phase == Phase::done) { return; }
            }
        }
    }

    // Below the loop, so that adding them moved none of its log lines (their line numbers are in the catalog).

    /// The run, then the bus kept alive and DONE said again every few seconds.
    [[noreturn,
      gnu::always_inline]] void
    run() {
        runLoop<false>();
        __builtin_unreachable();
    }

    /// The run up to its verdicts, without the DONE lines: for a caller that judges them itself (the Kvasir::Test
    /// image, suites/Suites.hpp). The bus is not turned after it returns.
    void runToDone() { runLoop<true>(); }
};

}   // namespace HwTest
