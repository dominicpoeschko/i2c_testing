#pragma once

#include "../Report.hpp"

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <kvasir/Devices/I2C/Device.hpp>
#include <type_traits>

/// The first three chip tests, one of each kind the rest will be: a register sensor held against
/// its data sheet (TMP117), a motion sensor made to move by its own self-test (LSM6DSO), and a
/// memory written and read back by two ways (CAT24C512).
///
/// A test is a small state machine: `step(ctx)` once per loop turn, true when it has said
/// everything it has to say. The numbers a test holds the part against are from the data sheet,
/// cited where they stand -- never copied out of the chip description, which is what is on trial.
namespace HwTest {

/// What a test works with.
template<typename BusT, typename RawT>
struct Context {
    using Bus = BusT;
    using Raw = RawT;

    Bus&    bus;
    Raw&    raw;
    Report& report;
    Mode    mode;
};

/// Who a test of device D talks about, and where D is.
template<typename Bus, typename D>
struct Place {
    static constexpr std::size_t  segment = Bus::template segmentOf<D>();
    static constexpr std::uint8_t address = static_cast<std::uint8_t>(D::address & 0x7FU);

    [[nodiscard]] static constexpr Subject subject() {
        return {Bus::segmentName(segment), D::Chip::name};
    }
};

/// One raw transaction, started on the first call and polled on the next ones.
template<typename Raw>
struct RawStep {
    bool started{false};

    /// True when it is over; `ok` says how. `start` submits it (a Raw::read/write/transfer call).
    template<typename Start>
    bool run(Raw&    raw,
             Start&& start,
             bool&   ok) {
        if(!started) {
            started = start();
            return false;
        }
        auto const outcome = raw.poll();
        if(outcome == Raw::Outcome::waiting) { return false; }
        started = false;
        ok      = outcome == Raw::Outcome::ok;
        return true;
    }
};

// -- TMP117 -----------------------------------------------------------------------------------

/// TI TMP117, SNOSD82D (datasheeds/i2c/TMP117.md).
struct Tmp117Oracle {
    static constexpr std::uint8_t  deviceIdReg  = 0x0F;     // 7.6.11, TMP117.md:1292
    static constexpr std::uint16_t deviceIdMask = 0x0FFF;   // DID[11:0]; 15:12 is the revision
    static constexpr std::uint16_t deviceId     = 0x0117;   // "[reset = 0117h]"
    static constexpr std::uint8_t  configReg    = 0x01;
    /// MOD[11:10] continuous, CONV[9:7] 100b and AVG[6:5] 01b: the 1 s cycle with 8 averages of
    /// the reset configuration 0220h, which is what the description says it writes. The flags
    /// above them and the read-only bit 0 are the part's.
    static constexpr std::uint16_t configMask     = 0x0FE0;
    static constexpr std::uint16_t config         = 0x0220;
    static constexpr std::uint8_t  resultReg      = 0x00;
    static constexpr std::int32_t  microDegPerLsb = 7812;   // 7.8125 m degC, 7.3.3 (TMP117.md:552)
};

template<typename D, typename Raw>
class Tmp117Test {
public:
    template<typename Ctx>
    bool step(Ctx& ctx) {
        using P               = Place<typename Ctx::Bus, D>;
        using O               = Tmp117Oracle;
        using G               = typename D::Chip::Temperature;
        auto const&   d       = ctx.bus.template get<D>();
        Subject const subject = P::subject();
        bool          ok      = false;
        switch(step_) {
        case 0:
            if(!d.answering()) {
                HWTEST_SKIP(ctx.report, subject, "oracle", "{}", d.link());
                return true;
            }
            step_ = 1;
            return false;
        case 1:
            if(!raw_.run(
                 ctx.raw,
                 [&] { return ctx.raw.read(P::segment, P::address, O::deviceIdReg, 2); },
                 ok))
            {
                return false;
            }
            HWTEST_CHECK(ctx.report,
                         subject,
                         "id-raw",
                         ok && (ctx.raw.be16(0) & O::deviceIdMask) == O::deviceId,
                         "DEVICE_ID {:#06x}, the data sheet says {:#06x} under {:#06x}",
                         ctx.raw.be16(0),
                         O::deviceId,
                         O::deviceIdMask);
            HWTEST_CHECK(ctx.report,
                         subject,
                         "id-driver",
                         ok && d.state().deviceId == ctx.raw.be16(0),
                         "the driver read {:#06x}",
                         d.state().deviceId);
            step_ = 2;
            return false;
        case 2:
            if(!raw_.run(
                 ctx.raw,
                 [&] { return ctx.raw.read(P::segment, P::address, O::configReg, 2); },
                 ok))
            {
                return false;
            }
            HWTEST_CHECK(
              ctx.report,
              subject,
              "config",
              ok && (ctx.raw.be16(0) & O::configMask) == O::config,
              "configuration {:#06x}; continuous, 1 s, 8 averages is {:#06x} under {:#06x}",
              ctx.raw.be16(0),
              O::config,
              O::configMask);
            step_ = 3;
            return false;
        case 3:
            if(!raw_.run(
                 ctx.raw,
                 [&] { return ctx.raw.read(P::segment, P::address, O::resultReg, 2); },
                 ok))
            {
                return false;
            }
            {
                // The data sheet's arithmetic on the register, against the driver's sample. The
                // two are up to a conversion apart, and the part's own noise is a few LSB.
                auto const sheet
                  = static_cast<std::int32_t>(ctx.raw.s16be(0)) * O::microDegPerLsb / 1000;
                auto const driver = static_cast<std::int32_t>(
                  Kvasir::Units::value(d.template latest<G>().temperature));
                HWTEST_CHECK(ctx.report,
                             subject,
                             "decode",
                             ok && d.template valid<G>() && std::abs(sheet - driver) <= 100,
                             "register {:#06x} is {} m degC by the data sheet, the driver says {}",
                             ctx.raw.be16(0),
                             sheet,
                             driver);
                HWTEST_CHECK(ctx.report,
                             subject,
                             "plausible",
                             driver > 10'000 && driver < 45'000,
                             "{} m degC on a bench",
                             driver);
            }
            step_ = 4;
            return true;
        default: return true;
        }
    }

private:
    std::uint8_t step_{0};
    RawStep<Raw> raw_{};
};

// -- LSM6DSO ----------------------------------------------------------------------------------

/// ST LSM6DSO, DS12140 (datasheeds/i2c/lsm6dso.md).
struct Lsm6dsoOracle {
    static constexpr std::uint8_t whoAmIReg = 0x0F;
    static constexpr std::uint8_t whoAmI    = 0x6C;   // "fixed at 6Ch", lsm6dso.md:2768
    static constexpr std::uint8_t ctrl1Reg  = 0x10;   // CTRL1_XL, CTRL2_G, CTRL3_C follow
    static constexpr std::uint8_t ctrl1Xl = 0x40;   // ODR_XL 0100b: 104 Hz (:2809); FS_XL 00b: 2 g
    static constexpr std::uint8_t ctrl2G = 0x40;   // ODR_G 0100b: 104 Hz (:2861); FS_G 00b: 250 dps
    static constexpr std::uint8_t ctrl3C = 0x44;   // BDU | IF_INC, 9.14 (:2880)
    static constexpr std::uint8_t outXlReg     = 0x28;   // OUTX_L_A, six bytes
    static constexpr std::int32_t microGPerLsb = 61;     // 0.061 mg/LSB at 2 g (:1156)
    /// CTRL5_C (:2931): ST_G in 3:2, ST_XL in 1:0, 01b the positive sign for both (tables 56, 57).
    static constexpr std::uint8_t ctrl5Reg         = 0x14;
    static constexpr std::uint8_t selfTestPositive = 0x05;
    /// The self-test output change, table 3 (:1201..1203): 50..1700 mg, and 20..80 dps at 250 dps.
    static constexpr std::int32_t selfTestMinMilliG = 50;
    static constexpr std::int32_t selfTestMaxMilliG = 1700;
    static constexpr std::int32_t selfTestMinDps    = 20;
    static constexpr std::int32_t selfTestMaxDps    = 80;
};

template<typename D, typename Raw>
class Lsm6dsoTest {
    using G     = typename D::Chip::Motion;
    using Clock = typename D::ClockT;

    static constexpr std::uint32_t averaged = 16;
    static constexpr auto          settle   = std::chrono::milliseconds{200};

public:
    template<typename Ctx>
    bool step(Ctx& ctx) {
        using P               = Place<typename Ctx::Bus, D>;
        using O               = Lsm6dsoOracle;
        auto const&   d       = ctx.bus.template get<D>();
        Subject const subject = P::subject();
        bool          ok      = false;
        switch(step_) {
        case 0:
            if(!d.answering()) {
                HWTEST_SKIP(ctx.report, subject, "oracle", "{}", d.link());
                return true;
            }
            step_ = 1;
            return false;
        case 1:
            if(!raw_.run(
                 ctx.raw,
                 [&] { return ctx.raw.read(P::segment, P::address, O::whoAmIReg, 1); },
                 ok))
            {
                return false;
            }
            HWTEST_CHECK(ctx.report,
                         subject,
                         "id-raw",
                         ok && ctx.raw.u8(0) == O::whoAmI,
                         "WHO_AM_I {:#04x}, expected {:#04x}",
                         ctx.raw.u8(0),
                         O::whoAmI);
            HWTEST_CHECK(ctx.report,
                         subject,
                         "id-driver",
                         ok && d.state().deviceId == ctx.raw.u8(0),
                         "the driver read {:#04x}",
                         d.state().deviceId);
            step_ = 2;
            return false;
        case 2:
            if(!raw_.run(
                 ctx.raw,
                 [&] { return ctx.raw.read(P::segment, P::address, O::ctrl1Reg, 3); },
                 ok))
            {
                return false;
            }
            HWTEST_CHECK(
              ctx.report,
              subject,
              "config",
              ok && ctx.raw.u8(0) == O::ctrl1Xl && ctx.raw.u8(1) == O::ctrl2G
                && ctx.raw.u8(2) == O::ctrl3C,
              "CTRL1_XL {:#04x} CTRL2_G {:#04x} CTRL3_C {:#04x}, expected {:#04x} {:#04x} {:#04x}",
              ctx.raw.u8(0),
              ctx.raw.u8(1),
              ctx.raw.u8(2),
              O::ctrl1Xl,
              O::ctrl2G,
              O::ctrl3C);
            step_ = 3;
            return false;
        case 3:
            if(!raw_.run(
                 ctx.raw,
                 [&] { return ctx.raw.read(P::segment, P::address, O::outXlReg, 6); },
                 ok))
            {
                return false;
            }
            {
                // A sample apart on a part at rest: the noise, tens of micro-g times a few.
                auto const&  sample = d.template latest<G>();
                std::int32_t worst  = 0;
                std::int64_t square = 0;
                for(std::size_t i = 0; i < 3; ++i) {
                    auto const sheet
                      = static_cast<std::int32_t>(ctx.raw.s16le(2 * i)) * O::microGPerLsb;
                    auto const driver
                      = static_cast<std::int32_t>(Kvasir::Units::value(sample.accel[i]));
                    worst = std::max(worst, std::abs(sheet - driver));
                    square += static_cast<std::int64_t>(driver / 1000) * (driver / 1000);
                }
                HWTEST_CHECK(ctx.report,
                             subject,
                             "decode",
                             ok && d.template valid<G>() && worst <= 30'000,
                             "the driver and the data sheet's 0.061 mg/LSB are {} ug apart at most",
                             worst);
                // 1 g, give or take a tenth: 0.81 .. 1.21 g squared, in mg.
                HWTEST_CHECK(ctx.report,
                             subject,
                             "gravity",
                             square > 810'000 && square < 1'210'000,
                             "|a|^2 is {} mg^2 at rest",
                             square);
            }
            sum_   = {};
            count_ = 0;
            static_cast<void>(d.template fresh<G>(seen_));
            step_ = 4;
            return false;
        case 4:   // the accelerometer at rest, through the driver
            if(!average_(d)) { return false; }
            rest_ = mean_();
            step_ = 5;
            return false;
        case 5:
            if(!raw_.run(
                 ctx.raw,
                 [&] {
                     return ctx.raw.write(P::segment, P::address, O::ctrl5Reg, O::selfTestPositive);
                 },
                 ok))
            {
                return false;
            }
            if(!ok) {
                HWTEST_CHECK(ctx.report, subject, "self-test", false, "CTRL5_C was not written");
                return true;
            }
            since_ = Clock::now();
            step_  = 6;
            return false;
        case 6:
            if(Clock::now() - since_ < settle) { return false; }
            sum_   = {};
            count_ = 0;
            static_cast<void>(d.template fresh<G>(seen_));
            step_ = 7;
            return false;
        case 7:   // and with the self-test's force on the proof mass
            if(!average_(d)) { return false; }
            forced_ = mean_();
            step_   = 8;
            return false;
        case 8:
            if(!raw_.run(
                 ctx.raw,
                 [&] { return ctx.raw.write(P::segment, P::address, O::ctrl5Reg, 0x00); },
                 ok))
            {
                return false;
            }
            {
                bool                        inside = ok;
                bool                        turned = ok;
                std::array<std::int32_t, 6> moved{};
                for(std::size_t i = 0; i < 3; ++i) {
                    moved[i]     = std::abs(forced_[i] - rest_[i]) / 1000;   // ug -> mg
                    inside       = inside && moved[i] >= O::selfTestMinMilliG
                                && moved[i] <= O::selfTestMaxMilliG;
                    moved[3 + i] = std::abs(forced_[3 + i] - rest_[3 + i]) / 1000;   // mdps -> dps
                    turned       = turned && moved[3 + i] >= O::selfTestMinDps
                                && moved[3 + i] <= O::selfTestMaxDps;
                }
                HWTEST_CHECK(ctx.report,
                             subject,
                             "self-test-gyro",
                             turned,
                             "the driver's reading moved {} {} {} dps, the window is {}..{} dps",
                             moved[3],
                             moved[4],
                             moved[5],
                             O::selfTestMinDps,
                             O::selfTestMaxDps);
                HWTEST_CHECK(ctx.report,
                             subject,
                             "self-test",
                             inside,
                             "the driver's reading moved {} {} {} mg, the window is {}..{} mg",
                             moved[0],
                             moved[1],
                             moved[2],
                             O::selfTestMinMilliG,
                             O::selfTestMaxMilliG);
            }
            step_ = 9;
            return true;
        default: return true;
        }
    }

private:
    bool average_(D const& d) {
        if(d.template fresh<G>(seen_)) {
            auto const& sample = d.template latest<G>();
            for(std::size_t i = 0; i < 3; ++i) {
                sum_[i] += static_cast<std::int64_t>(Kvasir::Units::value(sample.accel[i]));
                sum_[3 + i] += static_cast<std::int64_t>(Kvasir::Units::value(sample.gyro[i]));
            }
            ++count_;
        }
        return count_ >= averaged;
    }

    /// Accelerometer x y z in ug, then gyroscope x y z in mdps.
    [[nodiscard]] std::array<std::int32_t,
                             6>
    mean_() const {
        std::array<std::int32_t, 6> mean{};
        for(std::size_t i = 0; i < 6; ++i) {
            mean[i] = static_cast<std::int32_t>(sum_[i] / count_);
        }
        return mean;
    }

    std::uint8_t                step_{0};
    RawStep<Raw>                raw_{};
    std::uint32_t               seen_{};
    std::uint32_t               count_{};
    std::array<std::int64_t, 6> sum_{};
    std::array<std::int32_t, 6> rest_{};
    std::array<std::int32_t, 6> forced_{};
    typename Clock::time_point  since_{};
};

// -- CAT24C512 (At24cxx) ----------------------------------------------------------------------

/// A page written through the driver, read back through the driver and then by the test's own
/// transaction, which does not share the driver's address arithmetic; then a write that would
/// cross the page's end, which must neither run on into the next page nor wrap to the start of
/// its own (onsemi CAT24C512: "the internal address counter ... wraps around to the beginning of
/// the page"); then the page as it was. Three page writes a run, of a million.
///
/// `ScratchPage` is the test's: the last page but one. The last page is the bench's log book
/// (HW::EepromConfig).
template<typename D, typename Raw>
class EepromTest {
    using Chip  = typename D::Chip;
    using Read  = typename Chip::ReadPage;
    using Write = typename Chip::WritePage;
    using Page  = typename Chip::PageData;

    static constexpr std::size_t   pageBytes = sizeof(Page{}.data);
    static constexpr std::uint16_t scratchPage
      = static_cast<std::uint16_t>(0x10000U - 2U * pageBytes);
    static constexpr std::uint16_t nextPage = static_cast<std::uint16_t>(scratchPage + pageBytes);
    static constexpr std::size_t   tail
      = 4;   ///< bytes before the page's end the crossing write starts at
    static constexpr std::size_t rawBytes = std::min<std::size_t>(pageBytes, Raw::maxReceive);

    [[nodiscard]] static constexpr std::uint8_t pattern(std::size_t i) {
        return static_cast<std::uint8_t>(0xA5U ^ (i * 7U));
    }

public:
    template<typename Ctx>
    bool step(Ctx& ctx) {
        using P               = Place<typename Ctx::Bus, D>;
        auto&         d       = ctx.bus.template get<D>();
        Subject const subject = P::subject();
        bool          ok      = false;
        switch(step_) {
        case 0:
            if(d.absent()) {
                HWTEST_SKIP(ctx.report, subject, "memory", "{}", d.link());
                return true;
            }
            ticket_ = d.template request<Read>({.address = scratchPage});
            step_   = 1;
            return false;
        case 1:   // the page as it is
            if(!answered_(ctx, d, subject, "read")) { return failed_; }
            original_ = d.template latest<Read>().data;
            {
                Page page{.address = scratchPage};
                for(std::size_t i = 0; i < pageBytes; ++i) { page.data[i] = pattern(i); }
                static_cast<void>(d.template set<Write>(page));
            }
            step_ = 2;
            return false;
        case 2:
            if(d.template pending<Write>()) { return false; }
            ticket_ = d.template request<Read>({.address = scratchPage});
            step_   = 3;
            return false;
        case 3:   // the pattern, by the driver
            if(!answered_(ctx, d, subject, "read-back")) { return failed_; }
            {
                auto const& data  = d.template latest<Read>().data;
                std::size_t wrong = pageBytes;
                for(std::size_t i = pageBytes; i-- > 0;) {
                    if(data[i] != pattern(i)) { wrong = i; }
                }
                HWTEST_CHECK(ctx.report,
                             subject,
                             "write-read",
                             wrong == pageBytes,
                             "page {:#06x}, first wrong byte {} of {}",
                             scratchPage,
                             wrong,
                             pageBytes);
            }
            step_ = 4;
            return false;
        case 4:   // and by the test's own transaction
            if(!raw_.run(
                 ctx.raw,
                 [&] {
                     std::array<std::uint8_t, 2> const tx{
                       static_cast<std::uint8_t>(scratchPage >> 8U),
                       static_cast<std::uint8_t>(scratchPage & 0xFFU)};
                     return ctx.raw.transfer(P::segment, P::address, tx, rawBytes);
                 },
                 ok))
            {
                return false;
            }
            {
                std::size_t wrong = rawBytes;
                for(std::size_t i = rawBytes; i-- > 0;) {
                    if(ctx.raw.u8(i) != pattern(i)) { wrong = i; }
                }
                HWTEST_CHECK(ctx.report,
                             subject,
                             "write-raw",
                             ok && wrong == rawBytes,
                             "the first {} bytes read past the driver, first wrong byte {}",
                             rawBytes,
                             wrong);
            }
            ticket_ = d.template request<Read>({.address = nextPage});
            step_   = 5;
            return false;
        case 5:   // the next page, before the crossing write
            if(!answered_(ctx, d, subject, "read-next")) { return failed_; }
            next_ = d.template latest<Read>().data;
            {
                Page page{.address = static_cast<std::uint16_t>(nextPage - tail)};
                page.length = static_cast<std::uint8_t>(2 * tail);
                for(std::size_t i = 0; i < 2 * tail; ++i) { page.data[i] = 0x3C; }
                static_cast<void>(d.template set<Write>(page));
            }
            step_ = 6;
            return false;
        case 6:
            if(d.template pending<Write>()) { return false; }
            ticket_ = d.template request<Read>({.address = scratchPage});
            step_   = 7;
            return false;
        case 7:   // the tail took it, the head of the page did not
            if(!answered_(ctx, d, subject, "read-crossed")) { return failed_; }
            {
                auto const& data     = d.template latest<Read>().data;
                bool        tailHere = true;
                bool        wrapped  = false;
                for(std::size_t i = 0; i < tail; ++i) {
                    tailHere = tailHere && data[pageBytes - tail + i] == 0x3C;
                    wrapped  = wrapped || data[i] != pattern(i);
                }
                HWTEST_CHECK(
                  ctx.report,
                  subject,
                  "page-end",
                  tailHere && !wrapped,
                  "a write of {} bytes {} before the page's end: tail written {}, wrapped {}",
                  2 * tail,
                  tail,
                  tailHere,
                  wrapped);
            }
            ticket_ = d.template request<Read>({.address = nextPage});
            step_   = 8;
            return false;
        case 8:   // nor did the next page
            if(!answered_(ctx, d, subject, "read-next")) { return failed_; }
            HWTEST_CHECK(ctx.report,
                         subject,
                         "page-next",
                         d.template latest<Read>().data == next_,
                         "page {:#06x} after a write that ran up to it",
                         nextPage);
            {
                Page page{.address = scratchPage};
                page.data = original_;
                static_cast<void>(d.template set<Write>(page));
            }
            step_ = 9;
            return false;
        case 9:
            if(d.template pending<Write>()) { return false; }
            ticket_ = d.template request<Read>({.address = scratchPage});
            step_   = 10;
            return false;
        case 10:
            if(!answered_(ctx, d, subject, "read-restored")) { return failed_; }
            HWTEST_CHECK(ctx.report,
                         subject,
                         "restored",
                         d.template latest<Read>().data == original_,
                         "page {:#06x} as it was found",
                         scratchPage);
            step_ = 11;
            return true;
        default: return true;
        }
    }

private:
    /// The read behind ticket_ is over. False while it is not; when it went wrong that is the
    /// test's end, said once, and step() returns `failed_` (true).
    template<typename Ctx>
    bool answered_(Ctx&             ctx,
                   D const&         d,
                   Subject const&   subject,
                   std::string_view what) {
        auto const answer = d.template answer<Read>(ticket_);
        if(answer == Kvasir::Engine::Answer::pending) {
            failed_ = false;
            return false;
        }
        if(answer != Kvasir::Engine::Answer::ok) {
            HWTEST_CHECK(ctx.report, subject, what, false, "the read ended {}", answer);
            failed_ = true;
            step_   = 11;
            return false;
        }
        return true;
    }

    std::uint8_t                        step_{0};
    bool                                failed_{false};
    RawStep<Raw>                        raw_{};
    Kvasir::Engine::Ticket              ticket_{};
    std::array<std::uint8_t, pageBytes> original_{};
    std::array<std::uint8_t, pageBytes> next_{};
};

}   // namespace HwTest
