#pragma once
// The suites image's half of the HWTEST macros (hwtest/Report.hpp): every verdict the run writes is also counted
// here, keyed by (segment, chip, check), for the Kvasir::Test test of that check (suites/Suites.hpp). Included before
// any hwtest header, so Report.hpp takes this HWTEST_DETAIL_RECORD instead of its empty one.
#include <string_view>

namespace HwTestSuites {
/// One verdict of the run: 'P', 'F' or 'S'.
void record(std::string_view segment,
            std::string_view chip,
            std::string_view check,
            char             verdict);
}   // namespace HwTestSuites

#define HWTEST_DETAIL_RECORD(subject, check, verdict)                                           \
    ::HwTestSuites::record((subject).segment, (subject).chip, std::string_view{check}, verdict)
