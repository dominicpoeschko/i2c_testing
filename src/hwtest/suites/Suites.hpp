#pragma once
// The hardware test as Kvasir::Test suites (Kvasir_SDK kvasir/Test; doc/hwtest.md "As Kvasir::Test suites"): the run
// of src/hwtest/main.cpp, unchanged, and one test per HWTEST check it writes - so kvasir_test.py judges the bench like
// any test image (JUnit, exit codes, ctest) instead of scripts/hwtest.py reading the log.
//
// This is the end of src/hwtest/main.cpp when HWTEST_SUITES is defined (targets hwtest_suites_<part>_<variant>): the
// file's types (App, the bench's tests and hooks) and its Start<Startup>, with this main instead of its own. Its
// HWTEST verdicts are counted through suites/Record.hpp, which CMake force-includes before every header.
//
// The run is asynchronous (the scan, the bring-up, the soak with the chip tests stepped inside it, then the judgements:
// hwtest/Runner.hpp), so the first test that needs it runs it to its verdicts (Bench.Run, or any other when a filter
// left Bench.Run out). Every HWTEST verdict is also counted here (suites/Record.hpp); each test of
// suites/Checks.hpp then reads its check's count: PASS -> pass, a FAIL -> fail (the HWTEST|...|FAIL line before it has
// the detail), only SKIPs -> skip, none -> fail "not produced" (a part that did not answer, a check that went away).
// Bench.Unlisted fails for a check the table does not know: rerun scripts/hwtest_suites.py on a fresh hwtest log.
//
// 456 checks do not fit one image's run state (Kvasir::Test::maxTests 256): the image comes in parts of whole
// segments, HWTEST_SUITES_PART (hwtest_suites_0_* = segments U, 0..2, hwtest_suites_1_* = 3..7), each running the
// whole bench. Automatic mode only (HWTEST_MODE 0): the checks of the loopback and interactive modes are not in the
// table.
#include <array>
#include <cstddef>
#include <cstdint>
#include <kvasir/Test/Runner.hpp>
#include <kvasir/Test/Test.hpp>
#include <string_view>

namespace HwTestSuites {
void judge(Kvasir::Test::Context& c,
           std::size_t            index);
}   // namespace HwTestSuites

// One test of the generated list: its check's verdicts, judged
#define HWTEST_SUITES_CHECK(Suite, Name, index)                                   \
    KVASIR_TEST(Suite, Name) { ::HwTestSuites::judge(kvasirTestContext, index); }

#include "hwtest/suites/Checks.hpp"   // the table

namespace HwTestSuites {
// The run's state: one translation unit (src/hwtest/main.cpp) includes this, so static.
struct Counts {
    std::uint16_t pass;
    std::uint16_t fail;
    std::uint16_t skip;
};

static std::array<Counts, checks.size()> counts{};

// verdicts of checks the table does not know: how many, and the first few by name
inline constexpr std::size_t        keptUnknown = 16;
static std::array<Key, keptUnknown> unknown{};
static std::uint32_t                unknownCount{};
static std::uint32_t                recorded{};
static bool                         ran{};

/// The run, made at its first use and kept after its verdicts: the driver's completions of requests still in flight
/// land in it.
static App& app() {
    [[KVASIR_NO_DESTROY]] static App a{};
    return a;
}

static void ensureRun() {
    if(ran) { return; }
    ran = true;
    app().runToDone();
}

void record(std::string_view segment,
            std::string_view chip,
            std::string_view check,
            char             verdict) {
    ++recorded;
    for(std::size_t i = 0; i != checks.size(); ++i) {
        auto const& k = checks[i];
        if(k.segment == segment && k.chip == chip && k.check == check) {
            auto& n = counts[i];
            if(verdict == 'P') {
                ++n.pass;
            } else if(verdict == 'F') {
                ++n.fail;
            } else {
                ++n.skip;
            }
            return;
        }
    }
    if(unknownCount < keptUnknown) { unknown[unknownCount] = Key{segment, chip, check}; }
    ++unknownCount;
}

void judge(Kvasir::Test::Context& c,
           std::size_t            index) {
    ensureRun();
    auto const& k = checks[index];
    auto const& n = counts[index];
    if(n.pass + n.fail + n.skip == 0) {
        c.fail();
        UC_LOG_E("TEST|EXPECT|{}|not produced: the run wrote no HWTEST|{}|{}|{} line",
                 c.index(),
                 k.segment,
                 k.chip,
                 k.check);
    } else if(n.fail != 0) {
        c.fail();
        UC_LOG_E(
          "TEST|EXPECT|{}|{} FAIL verdict(s) of {}: its HWTEST|{}|{}|{}|FAIL line has the detail",
          c.index(),
          n.fail,
          n.pass + n.fail + n.skip,
          k.segment,
          k.chip,
          k.check);
    } else if(n.pass == 0) {
        c.skip();
        UC_LOG_W("TEST|SKIPPED|{}|SKIP on this bench: its HWTEST|{}|{}|{}|SKIP line has the reason",
                 c.index(),
                 k.segment,
                 k.chip,
                 k.check);
    }
}
}   // namespace HwTestSuites

// The run itself: every verdict the run wrote was counted here, as many as its report says.
KVASIR_TEST(Bench,
            Run) {
    HwTestSuites::ensureRun();
    auto const& r = HwTestSuites::app().report;
    KVASIR_EXPECT_EQ(HwTestSuites::recorded, r.pass + r.fail + r.skip);
}

// Every verdict of the run has its test in the table (suites/Checks.hpp).
KVASIR_TEST(Bench,
            Unlisted) {
    HwTestSuites::ensureRun();
    for(std::size_t i = 0; i != HwTestSuites::unknown.size() && i < HwTestSuites::unknownCount; ++i)
    {
        auto const& k = HwTestSuites::unknown[i];
        UC_LOG_W("HWTEST suites: no test for the check {}|{}|{} (rerun scripts/hwtest_suites.py)",
                 k.segment,
                 k.chip,
                 k.check);
    }
    KVASIR_EXPECT_EQ(HwTestSuites::unknownCount, 0U);
}

#define HWTEST_SUITES_TESTS   // the generated file's second half: this part's tests and HwTestSuitesPart
#include "hwtest/suites/Checks.hpp"   // the tests
static_assert(HWTEST_SUITES_PART < HwTestSuites::imageParts,
              "HWTEST_SUITES_PART: no such part in suites/Checks.hpp");

namespace HwTestSuites {
struct TestConfig : Kvasir::Test::DefaultConfig {
    using Clock = ::Clock;
    // no Startup here: the idle runner turns no MainLoop hook - the bench's Health service would arm its watchdog,
    // whose `stats` check only the bench main beats
};
}   // namespace HwTestSuites

int main() { Kvasir::Test::Runner<HwTestSuites::TestConfig, HwTestSuitesPart>::run(); }
