#pragma once

#include "../Report.hpp"
#include "Pilot.hpp"

#include <chrono>
#include <cstdint>
#include <kvasir/Devices/Gnss/Ubx.hpp>

namespace HwTest {

/// The u-blox receiver's stream, held against itself: every UBX frame carries a checksum, and
/// NAV-PVT comes once a second with its time of week in it. A stream that loses bytes -- the reads
/// the controller aborted on 2026-09-19, while a TLV493D answered into them
/// (doc/bench-wiring.md section 8) -- fails every checksum and still passes `rate` and `errors`.
///
/// - `stream`   over Window: frames arrived, not one with a bad checksum, too long, or abandoned
/// - `nav-pvt`  at least 0.8 of the NAV-PVTs a 1 Hz receiver owes, each one second after the one
///              before it by its own iTOW
///
/// Whether it has a fix is told in the detail and not judged: that is the antenna's place.
template<typename D>
class UbxStreamTest {
    using Clock                  = typename D::ClockT;
    static constexpr auto window = std::chrono::seconds{12};

public:
    template<typename Ctx>
    bool step(Ctx& ctx) {
        using P               = Place<typename Ctx::Bus, D>;
        auto const&   d       = ctx.bus.template get<D>();
        Subject const subject = P::subject();
        if(!started_) {
            if(!d.answering()) {
                HWTEST_SKIP(ctx.report, subject, "stream", "{}", d.link());
                return true;
            }
            started_ = true;
            since_   = Clock::now();
            static_cast<void>(d.template fresh<typename D::PrimaryRead>(seen_));
            return false;
        }
        if(d.template fresh<typename D::PrimaryRead>(seen_)) {
            ubx_.feed(d.latest().data(), [&](Kvasir::Gnss::UbxMessage const& m) {
                namespace U = Kvasir::Gnss::Ublox;
                if(!m.is(U::navPvtClass, U::navPvtId)) { return; }
                auto const pvt = U::decodeNavPvt(m.payload);
                if(navPvts_ != 0 && pvt.iTow - lastTow_ != std::chrono::seconds{1}) { ++gaps_; }
                lastTow_ = pvt.iTow;
                fix_     = static_cast<std::uint8_t>(pvt.fixType);
                numSv_   = pvt.numSv;
                ++navPvts_;
            });
        }
        if(Clock::now() - since_ < window) { return false; }

        HWTEST_CHECK(ctx.report,
                     subject,
                     "stream",
                     ubx_.frames != 0 && ubx_.bad() == 0,
                     "{} frame(s) in {}: {} bad checksum(s), {} too long, {} abandoned",
                     ubx_.frames,
                     window,
                     ubx_.badChecksum,
                     ubx_.oversize,
                     ubx_.abandoned);
        constexpr auto wanted = static_cast<std::uint32_t>(window.count() * 8 / 10);
        HWTEST_CHECK(ctx.report,
                     subject,
                     "nav-pvt",
                     navPvts_ >= wanted && gaps_ == 0,
                     "{} NAV-PVT in {} (at least {} wanted), {} not one second after the one "
                     "before; fix type {}, {} satellite(s)",
                     navPvts_,
                     window,
                     wanted,
                     gaps_,
                     fix_,
                     numSv_);
        return true;
    }

private:
    Kvasir::Gnss::Ubx<>        ubx_{};
    typename Clock::time_point since_{};
    std::chrono::milliseconds  lastTow_{};
    std::uint32_t              seen_{};
    std::uint32_t              navPvts_{};
    std::uint32_t              gaps_{};
    std::uint8_t               fix_{};
    std::uint8_t               numSv_{};
    bool                       started_{false};
};

/// The RV-8803 against the controller's clock: two samples Window apart must be Window apart by
/// the part's own hundredths too. A part whose registers hold no time at all (2026-09-19: hour
/// 0x3E kept by the backup supply) rejects every frame and never gets here with a sample -- that
/// is `errors`; this is the oscillator running and the BCD carried right.
///
/// - `ticks`  the part's time moved by the controller's, to Tolerance (a read is a millisecond
///            or two late; the 1 Hz read period is not in it, the hundredths are read)
///
/// A time that was never set (V2F) counts like any other: the part runs from 2000-01-01.
template<typename D>
class RtcTicksTest {
    using Clock                     = typename D::ClockT;
    static constexpr auto window    = std::chrono::seconds{10};
    static constexpr auto tolerance = std::chrono::milliseconds{150};
    static constexpr auto giveUp    = std::chrono::seconds{5};

public:
    template<typename Ctx>
    bool step(Ctx& ctx) {
        using P               = Place<typename Ctx::Bus, D>;
        using Ms              = std::chrono::milliseconds;
        auto const&   d       = ctx.bus.template get<D>();
        Subject const subject = P::subject();
        auto const    now     = Clock::now();
        switch(step_) {
        case 0:
            if(!d.answering()) {
                HWTEST_SKIP(ctx.report, subject, "ticks", "{}", d.link());
                return true;
            }
            static_cast<void>(d.template fresh<typename D::PrimaryRead>(seen_));
            since_ = now;
            step_  = 1;
            return false;
        case 1:
            if(d.template fresh<typename D::PrimaryRead>(seen_)) {
                first_   = std::chrono::duration_cast<Ms>(d.latest().time);
                firstAt_ = now;
                step_    = 2;
            } else if(now - since_ > giveUp) {
                HWTEST_CHECK(ctx.report, subject, "ticks", false, "no sample within {}", giveUp);
                return true;
            }
            return false;
        default:
            // Every sample is taken off, so that the one judged is one that came in this turn:
            // `now` is when it was read, not up to a read period later.
            if(bool const came = d.template fresh<typename D::PrimaryRead>(seen_);
               !came || now - firstAt_ < window)
            {
                if(now - firstAt_ > window + giveUp) {
                    HWTEST_CHECK(ctx.report,
                                 subject,
                                 "ticks",
                                 false,
                                 "no second sample within {}",
                                 window + giveUp);
                    return true;
                }
                return false;
            }
            {
                auto part = std::chrono::duration_cast<Ms>(d.latest().time) - first_;
                if(part < Ms::zero()) { part += std::chrono::hours{24}; }   // over midnight
                auto const ours = std::chrono::duration_cast<Ms>(now - firstAt_);
                auto const off  = part - ours;
                HWTEST_CHECK(ctx.report,
                             subject,
                             "ticks",
                             off > -tolerance && off < tolerance,
                             "the part counted {}, the controller {}: {} apart (up to {} in "
                             "order); time valid {}",
                             part,
                             ours,
                             off,
                             tolerance,
                             d.latest().valid);
            }
            return true;
        }
    }

private:
    typename Clock::time_point since_{};
    typename Clock::time_point firstAt_{};
    std::chrono::milliseconds  first_{};
    std::uint32_t              seen_{};
    std::uint8_t               step_{0};
};

}   // namespace HwTest
