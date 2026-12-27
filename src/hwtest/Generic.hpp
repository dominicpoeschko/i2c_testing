#pragma once

#include "Report.hpp"

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <kvasir/Devices/I2C/Concepts.hpp>
#include <string_view>
#include <type_traits>

namespace HwTest {

/// The checks every part of the Bus gets, whatever it is, from what the engine already counts:
///
/// - `scan`       the boot scan found something at the part's address on the part's segment, or
///                the part is one that NAKs the scan's bare read and answers its driver;
/// - `link`       the driver got through its bring-up and the part acknowledged;
/// - `identified` the description's setup() accepted what the part said about itself;
/// - `rate`       over the soak, the samples the description's Periods ask for arrived (0.8 of
///                them, the bench's own threshold in BusStats); a part read with a counted
///                read (a GNSS stream) sets its own pace and owes a chunk every other second;
/// - `errors`     over the soak, no transaction failed, no new bring-up, and no more than one
///                frame in a hundred (and one) rejected.
///
/// A part that is not on the bench is one SKIP, not five FAILs: the run is over the bench as it
/// is wired (doc/hwtest-expected.txt is what turns a missing part into a failure, on the host).
template<typename BusT>
class Generic {
public:
    // The sanitize build spends its time in the instrumented engine, not on the wire: with 56
    // parts its loop turn is too long for the 10 ms parts of channel 6 (IIS2DULPX: 74 of 100
    // a second on 2026-09-19, 100 % in release_log the same hour). There the rate says that
    // the part keeps being read, not that the bus carries the load -- release_log says that.
#if defined(__has_feature) && __has_feature(undefined_behavior_sanitizer)
    static constexpr double minRate = 0.6;
#else
    static constexpr double minRate = 0.8;
#endif
    /// Samples a second asked of a part whose read is counted (see end()).
    static constexpr double streamRate = 0.5;

    /// At the end of the bring-up window: who is there, and the counters the soak starts from.
    template<typename Scan>
    void begin(BusT&       bus,
               Scan const& scan,
               Report&     report) {
        std::size_t index = 0;
        bus.forEach([&](auto const& d) {
            using D      = std::remove_cvref_t<decltype(d)>;
            auto const i = index++;
            if(Kvasir::I2C::Broadcast<typename D::Chip>) { return; }
            auto const    segment = BusT::segmentOf(i);
            Subject const subject{BusT::segmentName(segment), D::Chip::name};
            auto const    found = scan.found(segment, D::address & 0x7FU);
            present_[i]         = found || !d.absent();
            if(!present_[i]) {
                HWTEST_SKIP(report,
                            subject,
                            "present",
                            "nothing at {:#04x}, {}",
                            D::address,
                            d.link());
                return;
            }
            // Some parts NAK the scan's bare read of an address (an SHT4x with no measurement to
            // give, an HTU21D) and answer their driver: the scan missing one is only a failure
            // when the driver cannot reach it either. end() says which of the two it was.
            found_[i]    = found;
            samples_[i]  = d.samples();
            errors_[i]   = d.errors();
            rejected_[i] = d.rejected();
            bringUps_[i] = d.bringUps();
        });
    }

    /// At the end of the soak, `soak` after begin().
    void end(BusT&                     bus,
             std::chrono::milliseconds soakArg,
             Report&                   report) {
        std::size_t index = 0;
        bus.forEach([&](auto const& d) {
            using D      = std::remove_cvref_t<decltype(d)>;
            auto const i = index++;
            if(Kvasir::I2C::Broadcast<typename D::Chip> || !present_[i]) { return; }
            Subject const subject{BusT::segmentName(BusT::segmentOf(i)), D::Chip::name};

            // Judged at the end, not the start: a part with no Init and no cyclic read (a memory)
            // says nothing until its test asks it something, and is `starting` until then.
            HWTEST_CHECK(report,
                         subject,
                         "scan",
                         found_[i] || d.answering(),
                         "{:#04x} {}",
                         D::address,
                         found_[i] ? std::string_view{"answered the scan"}
                                   : std::string_view{"NAKs a bare read, answers the driver"});
            HWTEST_CHECK(report,
                         subject,
                         "link",
                         d.answering(),
                         "{} after {} bring-up(s)",
                         d.link(),
                         d.bringUps());
            HWTEST_CHECK(report,
                         subject,
                         "identified",
                         d.identified(),
                         "{} bring-up(s) said not this chip",
                         d.unidentified());

            // A counted read (a GNSS receiver's stream) is polled at its Period and has a sample
            // only when the part had bytes to give: the part sets the pace, not the description.
            // What is asked of it is that it goes on talking -- a chunk every other second.
            constexpr bool stream = [] {
                if constexpr(requires { D::PrimaryRead::steps; }) {
                    for(auto const& step : D::PrimaryRead::steps) {
                        if(step.counted) { return true; }
                    }
                }
                return false;
            }();
            double const nominal
              = (stream ? streamRate / minRate : BusT::template nominalSamplesPerSecond<D>())
              + askedRateChange<stream>(d);
            auto const got = d.samples() - samples_[i];
            if(nominal > 0.0) {
                auto const seconds = static_cast<double>(soakArg.count()) / 1000.0;
                auto const wanted  = static_cast<std::uint32_t>(nominal * seconds * minRate);
                HWTEST_CHECK(report,
                             subject,
                             "rate",
                             got >= wanted,
                             "{} sample(s) in {}, at least {} wanted",
                             got,
                             soakArg,
                             wanted);
            }
            auto const errors   = d.errors() - errors_[i];
            auto const rejected = d.rejected() - rejected_[i];
            auto const again    = static_cast<std::uint16_t>(d.bringUps() - bringUps_[i]);
            // A rejected frame is the description doing its work -- a CRC that does not fit
            // because the read landed in the part's update of its registers (OPT4048: one in
            // 1300 reads, 2026-09-18). A few are in order; many are a part or a description that
            // is wrong. A failed transaction or a new bring-up is never in order.
            auto const allowed = 1U + got / 100U;
            HWTEST_CHECK(report,
                         subject,
                         "errors",
                         errors == 0 && rejected <= allowed && again == 0,
                         "{} error(s), {} rejected (up to {} in order), {} new bring-up(s) in {}",
                         errors,
                         rejected,
                         allowed,
                         again,
                         soakArg);
        });
    }

    [[nodiscard]] bool present(std::size_t index) const { return present_[index]; }

private:
    /// A period the firmware set at run time (period<G>(ms): the bench reads its TMAG5273 every
    /// 50 ms, not at the 4 ms its description could) is what was asked for: the samples per
    /// second it asks for less the description's, 0 where nothing was changed.
    template<bool Stream,
             typename Dev>
    static double askedRateChange([[maybe_unused]] Dev const& d) {
        using D = std::remove_cvref_t<Dev>;
        if constexpr(requires { D::PrimaryRead::period; }) {
            using G                = typename D::PrimaryRead;
            constexpr auto byDescr = Kvasir::Engine::periodOf<G>();
            if constexpr(!Stream && byDescr > std::chrono::milliseconds::zero()) {
                auto const asked = d.template period<G>();
                if(asked != byDescr && asked > std::chrono::milliseconds::zero()) {
                    return (1.0 / std::chrono::duration<double>{asked}.count())
                         - (1.0 / std::chrono::duration<double>{byDescr}.count());
                }
            }
        }
        return 0.0;
    }

    std::array<bool, BusT::count>          present_{};
    std::array<bool, BusT::count>          found_{};
    std::array<std::uint32_t, BusT::count> samples_{};
    std::array<std::uint32_t, BusT::count> errors_{};
    std::array<std::uint32_t, BusT::count> rejected_{};
    std::array<std::uint16_t, BusT::count> bringUps_{};
};

}   // namespace HwTest
