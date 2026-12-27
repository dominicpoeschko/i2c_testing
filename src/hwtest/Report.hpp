#pragma once

#include <cstdint>
#include <string_view>

/// The verdict lines of the hardware test (doc/hwtest.md). One line per check, in a shape
/// scripts/hwtest.py reads back out of the .rttlog:
///
///     HWTEST|<segment>|<chip>|<check>|PASS|<detail>
///     HWTEST|<segment>|<chip>|<check>|FAIL|<detail>
///     HWTEST|<segment>|<chip>|<check>|SKIP|<detail>
///     HWTEST|DONE|pass=.. fail=.. skip=..|mode=..
///
/// The detail is free text for a person; the script only keys on the first five fields. A FAIL
/// goes out as an error, so it stands out in the printer's own view of the log too.
namespace HwTest {

/// How much the run may ask of the bench (CMake: HWTEST_MODE). Each mode runs what the one
/// before it runs.
enum class Mode : std::uint8_t {
    automatic,     ///< nothing but the bus: no wire added, nobody at the bench
    loopback,      ///< plus the checks that need the wires of doc/hwtest-wiring.md
    interactive,   ///< plus the checks that ask somebody to do something
};

[[nodiscard]] constexpr std::string_view name(Mode m) {
    switch(m) {
    case Mode::automatic:   return "auto";
    case Mode::loopback:    return "loopback";
    case Mode::interactive: return "interactive";
    }
    return "?";
}

struct Report {
    std::uint32_t pass{};
    std::uint32_t fail{};
    std::uint32_t skip{};
};

/// Where a check is: the segment's name (Bus::segmentName) and the chip's.
struct Subject {
    std::string_view segment;
    std::string_view chip;
};

}   // namespace HwTest

// The format string has to be a literal at the call site (uc_log keeps it out of the image),
// hence macros: `fmt` is the detail's format, the arguments after it are the detail's.
//
// HWTEST_DETAIL_RECORD(subject, check, verdict): what an image does with a verdict besides its line - nothing here;
// the Kvasir::Test image (suites/Suites.hpp, suites/Record.hpp) defines it before this header and keeps each verdict
// for its tests. verdict is 'P', 'F' or 'S'.
#ifndef HWTEST_DETAIL_RECORD
    #define HWTEST_DETAIL_RECORD(subject, check, verdict) static_cast<void>(0)
#endif
#define HWTEST_CHECK(report, subject, check, ok, fmt, ...)                \
    do {                                                                  \
        if(ok) {                                                          \
            ++(report).pass;                                              \
            HWTEST_DETAIL_RECORD(subject, check, 'P');                    \
            UC_LOG_I("HWTEST|{}|{}|{}|PASS|" fmt,                         \
                     (subject).segment,                                   \
                     (subject).chip,                                      \
                     std::string_view{check} __VA_OPT__(, ) __VA_ARGS__); \
        } else {                                                          \
            ++(report).fail;                                              \
            HWTEST_DETAIL_RECORD(subject, check, 'F');                    \
            UC_LOG_E("HWTEST|{}|{}|{}|FAIL|" fmt,                         \
                     (subject).segment,                                   \
                     (subject).chip,                                      \
                     std::string_view{check} __VA_OPT__(, ) __VA_ARGS__); \
        }                                                                 \
    } while(false)

#define HWTEST_SKIP(report, subject, check, fmt, ...)                 \
    do {                                                              \
        ++(report).skip;                                              \
        HWTEST_DETAIL_RECORD(subject, check, 'S');                    \
        UC_LOG_W("HWTEST|{}|{}|{}|SKIP|" fmt,                         \
                 (subject).segment,                                   \
                 (subject).chip,                                      \
                 std::string_view{check} __VA_OPT__(, ) __VA_ARGS__); \
    } while(false)
