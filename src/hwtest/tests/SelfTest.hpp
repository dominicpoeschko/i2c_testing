#pragma once

#include "../Report.hpp"
#include "Pilot.hpp"

#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>

/// The accelerometers' built-in self-tests: an electrostatic force on the proof mass that the data
/// sheet puts a window on. The force is switched on past the driver or through its write group;
/// what it does is read through the driver, at rest. So the driver's scale is held against a
/// stimulus of known size -- the one thing a bench with nobody at it cannot otherwise provide.
namespace HwTest {

/// The mean of an accelerometer's axes over a number of fresh samples, in micro-g, whichever of
/// the two Sample shapes it has (x y z, or accel[3]).
template<typename D>
class AccelAverage {
    using G = typename D::PrimaryRead;

public:
    void begin(D const& d) {
        sum_   = {};
        count_ = 0;
        static_cast<void>(d.template fresh<G>(seen_));
    }

    /// True once `wanted` samples are in.
    bool add(D const&      d,
             std::uint32_t wanted) {
        if(d.template fresh<G>(seen_)) {
            auto const& m = d.template latest<G>();
            if constexpr(requires { m.accel[0]; }) {
                for(std::size_t i = 0; i < 3; ++i) { sum_[i] += Kvasir::Units::value(m.accel[i]); }
            } else {
                sum_[0] += Kvasir::Units::value(m.x);
                sum_[1] += Kvasir::Units::value(m.y);
                sum_[2] += Kvasir::Units::value(m.z);
            }
            ++count_;
        }
        return count_ >= wanted;
    }

    [[nodiscard]] std::array<std::int32_t,
                             3>
    mean() const {
        std::array<std::int32_t, 3> m{};
        for(std::size_t i = 0; i < 3; ++i) { m[i] = static_cast<std::int32_t>(sum_[i] / count_); }
        return m;
    }

private:
    std::uint32_t               seen_{};
    std::uint32_t               count_{};
    std::array<std::int64_t, 3> sum_{};
};

/// A self-test that is one register value, written past the driver and taken back: `Spec` has
/// `Reg`, `On`, `Off` and the window `MinMilliG`..`MaxMilliG` for every axis.
template<typename D, typename Raw, typename Spec>
class RegisterSelfTest {
    using Clock = typename D::ClockT;

    static constexpr std::uint32_t averaged = 16;
    static constexpr auto          settle   = std::chrono::milliseconds{300};

public:
    template<typename Ctx>
    bool step(Ctx& ctx) {
        using P               = Place<typename Ctx::Bus, D>;
        auto const&   d       = ctx.bus.template get<D>();
        Subject const subject = P::subject();
        bool          ok      = false;
        switch(step_) {
        case 0:
            if(!d.valid()) {
                HWTEST_SKIP(ctx.report, subject, "self-test", "{}", d.link());
                return true;
            }
            average_.begin(d);
            step_ = 1;
            return false;
        case 1:
            if(!average_.add(d, averaged)) { return false; }
            rest_ = average_.mean();
            step_ = 2;
            return false;
        case 2:
            if(!raw_.run(
                 ctx.raw,
                 [&] { return ctx.raw.write(P::segment, P::address, Spec::reg, Spec::on); },
                 ok))
            {
                return false;
            }
            if(!ok) {
                HWTEST_CHECK(ctx.report,
                             subject,
                             "self-test",
                             false,
                             "register {:#04x} was not written",
                             Spec::reg);
                return true;
            }
            since_ = Clock::now();
            step_  = 3;
            return false;
        case 3:
            if(Clock::now() - since_ < settle) { return false; }
            average_.begin(d);
            step_ = 4;
            return false;
        case 4:
            if(!average_.add(d, averaged)) { return false; }
            forced_ = average_.mean();
            step_   = 5;
            return false;
        case 5:
            if(!raw_.run(
                 ctx.raw,
                 [&] { return ctx.raw.write(P::segment, P::address, Spec::reg, Spec::off); },
                 ok))
            {
                return false;
            }
            {
                bool                        inside = ok;
                std::array<std::int32_t, 3> moved{};
                for(std::size_t i = 0; i < 3; ++i) {
                    moved[i] = std::abs(forced_[i] - rest_[i]) / 1000;
                    inside   = inside && moved[i] >= Spec::minMilliG && moved[i] <= Spec::maxMilliG;
                }
                HWTEST_CHECK(ctx.report,
                             subject,
                             "self-test",
                             inside,
                             "the driver's reading moved {} {} {} mg, the window is {}..{} mg",
                             moved[0],
                             moved[1],
                             moved[2],
                             Spec::minMilliG,
                             Spec::maxMilliG);
            }
            step_ = 6;
            return true;
        default: return true;
        }
    }

private:
    std::uint8_t                step_{0};
    RawStep<Raw>                raw_{};
    AccelAverage<D>             average_{};
    std::array<std::int32_t, 3> rest_{};
    std::array<std::int32_t, 3> forced_{};
    typename Clock::time_point  since_{};
};

/// LSM303AGR accelerometer: CTRL_REG4_A (23h) ST[1:0] in bits 2:1, 01b "self test 0"
/// (LSM303AGR.md:1966..1970); the positive output change is 17..360 LSB at 3.9 mg/LSB, 2 g, normal
/// mode (:564, :584) -- 66..1404 mg, which the same force is in the high-resolution mode the
/// description runs. The rest of the register is what the description keeps there at 2 g: BDU and HR.
struct Lsm303agrSelfTest {
    static constexpr std::uint8_t reg       = 0x23;
    static constexpr std::uint8_t off       = 0x88;
    static constexpr std::uint8_t on        = 0x88 | 0x02;
    static constexpr std::int32_t minMilliG = 66;
    static constexpr std::int32_t maxMilliG = 1404;
};

/// MPU-6050 accelerometer (MPU6050_RegMap.md:347..385): with XA_ST, YA_ST, ZA_ST set in
/// ACCEL_CONFIG at 8 g, the self-test response is the output with the test on less the output with
/// it off, and it is held against the part's own factory trim, FT = 4096 * 0.34 *
/// (0.92 / 0.34)^((TEST - 1) / 30) LSB with the five-bit TEST code of each axis from registers
/// 0Dh..10h (:150..153). The change from FT must be within the product specification's limit:
/// -14 .. +14 % (MPU6050.md:424..425, for revision D parts of date code 1147 or later, :141).
///
/// Through the driver's AccelConfig group, both for the 8 g and for the self-test bits: the
/// description has to take the range out of a value that also carries them.
template<typename D, typename Raw>
class Mpu6050SelfTest {
    using W     = typename D::Chip::AccelConfig;
    using Clock = typename D::ClockT;

    static constexpr std::uint32_t averaged     = 32;
    static constexpr auto          settle       = std::chrono::milliseconds{300};
    static constexpr std::uint8_t  eightG       = 0x10;          // AFS_SEL 2
    static constexpr std::uint8_t  selfTest8G   = 0xE0 | 0x10;   // XA_ST YA_ST ZA_ST
    static constexpr float         lsbPerMilliG = 4096.0F / 1000.0F;

public:
    template<typename Ctx>
    bool step(Ctx& ctx) {
        using P               = Place<typename Ctx::Bus, D>;
        auto&         d       = ctx.bus.template get<D>();
        Subject const subject = P::subject();
        bool          ok      = false;
        switch(step_) {
        case 0:
            if(!d.valid()) {
                HWTEST_SKIP(ctx.report, subject, "self-test", "{}", d.link());
                return true;
            }
            static_cast<void>(d.template set<W>(eightG));
            since_ = Clock::now();
            step_  = 1;
            return false;
        case 1:
        case 3:
            if(d.template pending<W>() || Clock::now() - since_ < settle) { return false; }
            average_.begin(d);
            ++step_;
            return false;
        case 2:
            if(!average_.add(d, averaged)) { return false; }
            rest_ = average_.mean();
            static_cast<void>(d.template set<W>(selfTest8G));
            since_ = Clock::now();
            step_  = 3;
            return false;
        case 4:
            if(!average_.add(d, averaged)) { return false; }
            forced_ = average_.mean();
            static_cast<void>(d.template set<W>(W::initial));
            step_ = 5;
            return false;
        case 5:
            if(!raw_.run(
                 ctx.raw,
                 [&] { return ctx.raw.read(P::segment, P::address, 0x0D, 4); },
                 ok))
            {
                return false;
            }
            {
                bool                 inside = ok;
                std::array<float, 3> percent{};
                for(std::size_t i = 0; i < 3; ++i) {
                    auto const high = static_cast<unsigned>(ctx.raw.u8(i)) >> 5U;
                    auto const low  = static_cast<unsigned>(ctx.raw.u8(3))
                                   >> (4U - 2U * static_cast<unsigned>(i));
                    auto const code = (high << 2U) | (low & 0x03U);
                    auto const trim
                      = code == 0
                        ? 0.0F
                        : 4096.0F * 0.34F
                            * std::pow(0.92F / 0.34F, static_cast<float>(code - 1) / 30.0F);
                    auto const response
                      = static_cast<float>(forced_[i] - rest_[i]) / 1000.0F * lsbPerMilliG;
                    percent[i] = trim > 0.0F ? (response - trim) / trim * 100.0F : 100.0F;
                    inside     = inside && std::abs(percent[i]) <= 14.0F;
                }
                HWTEST_CHECK(ctx.report,
                             subject,
                             "self-test",
                             inside,
                             "the response through the driver is {:.1f} {:.1f} {:.1f} % off the "
                             "factory trim, 14 % allowed",
                             percent[0],
                             percent[1],
                             percent[2]);
            }
            step_ = 6;
            return true;
        default: return true;
        }
    }

private:
    std::uint8_t                step_{0};
    RawStep<Raw>                raw_{};
    AccelAverage<D>             average_{};
    std::array<std::int32_t, 3> rest_{};
    std::array<std::int32_t, 3> forced_{};
    typename Clock::time_point  since_{};
};

/// MPU-6050 gyroscope (MPU6050_RegMap.md:307..343): XG_ST, YG_ST, ZG_ST in GYRO_CONFIG at
/// 250 dps (131 LSB per dps, :1347); the factory trim is FT = 25 * 131 * 1.046^(TEST - 1) LSB,
/// negative for Y, with the five-bit TEST code in bits 4:0 of registers 0Dh..0Fh. Within 14 % of
/// it (MPU6050.md:377..378, the same window as the accelerometer's). Through the
/// driver's GyroConfig group.
template<typename D, typename Raw>
class Mpu6050GyroSelfTest {
    using G     = typename D::PrimaryRead;
    using W     = typename D::Chip::GyroConfig;
    using Clock = typename D::ClockT;

    static constexpr std::uint32_t averaged = 32;
    static constexpr auto          settle   = std::chrono::milliseconds{300};
    static constexpr std::uint8_t  selfTest = 0xE0;   // XG_ST YG_ST ZG_ST, FS_SEL 0

public:
    template<typename Ctx>
    bool step(Ctx& ctx) {
        using P               = Place<typename Ctx::Bus, D>;
        auto&         d       = ctx.bus.template get<D>();
        Subject const subject = P::subject();
        bool          ok      = false;
        switch(step_) {
        case 0:
            if(!d.valid()) {
                HWTEST_SKIP(ctx.report, subject, "self-test-gyro", "{}", d.link());
                return true;
            }
            begin_(d);
            step_ = 1;
            return false;
        case 1:
            if(!add_(d)) { return false; }
            rest_ = mean_();
            static_cast<void>(d.template set<W>(selfTest));
            since_ = Clock::now();
            step_  = 2;
            return false;
        case 2:
            if(d.template pending<W>() || Clock::now() - since_ < settle) { return false; }
            begin_(d);
            step_ = 3;
            return false;
        case 3:
            if(!add_(d)) { return false; }
            forced_ = mean_();
            static_cast<void>(d.template set<W>(W::initial));
            step_ = 4;
            return false;
        case 4:
            if(!raw_.run(
                 ctx.raw,
                 [&] { return ctx.raw.read(P::segment, P::address, 0x0D, 3); },
                 ok))
            {
                return false;
            }
            {
                bool                 inside = ok;
                std::array<float, 3> percent{};
                for(std::size_t i = 0; i < 3; ++i) {
                    auto const code = static_cast<unsigned>(ctx.raw.u8(i) & 0x1FU);
                    auto trim = code == 0
                                ? 0.0F
                                : 25.0F * 131.0F * std::pow(1.046F, static_cast<float>(code - 1));
                    if(i == 1) { trim = -trim; }
                    // milli-dps to LSB at 131 LSB per dps
                    auto const response
                      = static_cast<float>(forced_[i] - rest_[i]) / 1000.0F * 131.0F;
                    percent[i] = trim != 0.0F ? (response - trim) / trim * 100.0F : 100.0F;
                    inside     = inside && std::abs(percent[i]) <= 14.0F;
                }
                HWTEST_CHECK(ctx.report,
                             subject,
                             "self-test-gyro",
                             inside,
                             "the response through the driver is {:.1f} {:.1f} {:.1f} % off the "
                             "factory trim, 14 % allowed",
                             percent[0],
                             percent[1],
                             percent[2]);
            }
            step_ = 5;
            return true;
        default: return true;
        }
    }

private:
    void begin_(D const& d) {
        sum_   = {};
        count_ = 0;
        static_cast<void>(d.template fresh<G>(seen_));
    }

    bool add_(D const& d) {
        if(d.template fresh<G>(seen_)) {
            auto const& m = d.template latest<G>();
            for(std::size_t i = 0; i < 3; ++i) { sum_[i] += Kvasir::Units::value(m.gyro[i]); }
            ++count_;
        }
        return count_ >= averaged;
    }

    [[nodiscard]] std::array<std::int32_t,
                             3>
    mean_() const {
        std::array<std::int32_t, 3> m{};
        for(std::size_t i = 0; i < 3; ++i) { m[i] = static_cast<std::int32_t>(sum_[i] / count_); }
        return m;
    }

    std::uint8_t                step_{0};
    RawStep<Raw>                raw_{};
    std::uint32_t               seen_{};
    std::uint32_t               count_{};
    std::array<std::int64_t, 3> sum_{};
    std::array<std::int32_t, 3> rest_{};
    std::array<std::int32_t, 3> forced_{};
    typename Clock::time_point  since_{};
};

/// ST IIS2DULPX. The data sheet leaves the procedure to application note AN6059 (IIS2DULPX.md:639),
/// and this is its section 10, step for step (AN6059_IIS2DULPX.md:2673..2709 the positive test,
/// :2717..2753 the negative one, which differs in step 4's signs alone): power-down, the FIFO on
/// and accelerometer-only, the sign bits, ST[1:0] = 10b, 200 Hz at 8 g and 100 ms, the FIFO
/// filling for 25 ms, five samples tagged as accelerometer data (:2153..2165: 00010b or 11111b with
/// XL_ONLY_FIFO set) averaged into OUT1; the same again with ST[1:0] = 01b into OUT2; the
/// deviation is 2 * |OUT2 - OUT1| at 0.244 mg/LSB, and the data sheet's window for it is 50..700 mg
/// on X and Y and 200..1200 mg on Z (IIS2DULPX.md:237..239). ST's own implementation of the note
/// is in ~/datasheeds/drivers/IIS2DULPX (iis2dulpx_self_test.c); it waits 50 ms where Rev 2 of the
/// note says 100.
///
/// This one does not go through the driver -- the procedure owns the part while it runs, FIFO and
/// all, and the driver's samples in that second mean nothing. What it says about the driver is
/// what comes after: every register the procedure touched is put back, CTRL5 to the driver's own
/// value, and the generic and shape checks at the end of the run see the part measuring again.
template<typename D, typename Raw, bool Positive = true>
class Iis2dulpxSelfTest {
    using Clock = typename D::ClockT;

    static constexpr std::uint8_t ctrl3 = 0x12, ctrl4 = 0x13, ctrl5 = 0x14, fifoCtrl = 0x15;
    static constexpr std::uint8_t fifoWtm = 0x16, wakeUpDur = 0x1D, selfTest = 0x32, fifoOut = 0x40;
    static constexpr std::uint8_t powerDown8g = 0x02;   // ODR 0000b, BW 00b, FS 10b
    static constexpr std::uint8_t run200Hz8g  = 0x92;   // ODR 1001b: 200 Hz low power

    enum class Kind : std::uint8_t { save, write, writeSaved, wait, samples, done };

    struct Op {
        Kind         kind;
        std::uint8_t reg;     ///< save/write/writeSaved: the register; samples: 0 OUT1, 1 OUT2
        std::uint8_t value;   ///< write: the value; writeSaved: OR mask; wait: ms
        std::uint8_t clear;   ///< writeSaved: AND-NOT mask
        std::uint8_t slot;    ///< save/writeSaved: which saved byte
    };

    static constexpr std::array script{
      Op{      Kind::save,     ctrl3,                        0,                      0, 0},
      Op{      Kind::save,     ctrl4,                        0,                      0, 1},
      Op{      Kind::save,   fifoWtm,                        0,                      0, 2},
      Op{      Kind::save, wakeUpDur,                        0,                      0, 3},
      Op{     Kind::write,     ctrl5,              powerDown8g,                      0, 0}, // 1
      Op{      Kind::wait,         0,                       10,                      0, 0},
      Op{Kind::writeSaved,     ctrl4,                     0x08,                      0, 1}, // 2  FIFO_EN
      Op{Kind::writeSaved,   fifoWtm,                     0x80,                      0, 2}, // 3  XL_ONLY_FIFO
      // 4  the signs: X and Y set and Z clear for the positive test, the other way for the negative
      Op{Kind::writeSaved,     ctrl3,   Positive ? 0x03 : 0x00, Positive ? 0x00 : 0x03, 0},
      Op{Kind::writeSaved, wakeUpDur,   Positive ? 0x00 : 0x10, Positive ? 0x10 : 0x00, 3},
      Op{     Kind::write,  fifoCtrl,                     0x00,                      0, 0}, // 5  bypass: the FIFO empty
      Op{     Kind::write,  selfTest,                     0x20,                      0, 0}, // 6  ST[1:0] = 10b
      Op{     Kind::write,     ctrl5,               run200Hz8g,                      0, 0}, // 7
      Op{      Kind::wait,         0,                      100,                      0, 0},
      Op{     Kind::write,  fifoCtrl,                     0x01,                      0, 0}, // 8  FIFO mode
      Op{      Kind::wait,         0,                       40,                      0, 0}, //    five samples are 25 ms
      Op{   Kind::samples,         0,                        0,                      0, 0}, // 9  OUT1
      Op{     Kind::write,     ctrl5,              powerDown8g,                      0, 0}, // 10
      Op{      Kind::wait,         0,                       10,                      0, 0},
      Op{     Kind::write,  fifoCtrl,                     0x00,                      0, 0}, // 11
      Op{     Kind::write,  selfTest,                     0x10,                      0, 0}, // 12 ST[1:0] = 01b
      Op{     Kind::write,     ctrl5,               run200Hz8g,                      0, 0}, // 13
      Op{      Kind::wait,         0,                      100,                      0, 0},
      Op{     Kind::write,  fifoCtrl,                     0x01,                      0, 0}, // 14
      Op{      Kind::wait,         0,                       40,                      0, 0},
      Op{   Kind::samples,         1,                        0,                      0, 0}, // 15 OUT2
      Op{     Kind::write,  selfTest,                     0x00,                      0, 0}, // 16
      Op{     Kind::write,     ctrl5,              powerDown8g,                      0, 0}, // 17
      Op{      Kind::wait,         0,                       10,                      0, 0},
      // and the part as the driver left it
      Op{     Kind::write,  fifoCtrl,                     0x00,                      0, 0},
      Op{Kind::writeSaved,   fifoWtm,                        0,                      0, 2},
      Op{Kind::writeSaved,     ctrl4,                        0,                      0, 1},
      Op{Kind::writeSaved,     ctrl3,                        0,                      0, 0},
      Op{Kind::writeSaved, wakeUpDur,                        0,                      0, 3},
      Op{     Kind::write,     ctrl5, D::Chip::Config::initial,                      0, 0},
      Op{      Kind::done,         0,                        0,                      0, 0},
    };

public:
    template<typename Ctx>
    bool step(Ctx& ctx) {
        using P               = Place<typename Ctx::Bus, D>;
        auto const&   d       = ctx.bus.template get<D>();
        Subject const subject = P::subject();
        if(at_ == 0 && !raw_.started && !d.valid()) {
            HWTEST_SKIP(ctx.report, subject, "self-test", "{}", d.link());
            return true;
        }
        auto const& op = script[at_];
        bool        ok = false;
        switch(op.kind) {
        case Kind::save:
            if(!raw_.run(
                 ctx.raw,
                 [&] { return ctx.raw.read(P::segment, P::address, op.reg, 1); },
                 ok))
            {
                return false;
            }
            saved_[op.slot] = ctx.raw.u8(0);
            break;
        case Kind::write:
            if(!raw_.run(
                 ctx.raw,
                 [&] { return ctx.raw.write(P::segment, P::address, op.reg, op.value); },
                 ok))
            {
                return false;
            }
            break;
        case Kind::writeSaved:
            if(!raw_.run(
                 ctx.raw,
                 [&] {
                     auto const v = static_cast<std::uint8_t>(
                       (saved_[op.slot] | op.value) & static_cast<std::uint8_t>(~op.clear));
                     return ctx.raw.write(P::segment, P::address, op.reg, v);
                 },
                 ok))
            {
                return false;
            }
            break;
        case Kind::wait:
            if(!waiting_) {
                waiting_ = true;
                since_   = Clock::now();
            }
            if(Clock::now() - since_ < std::chrono::milliseconds{op.value}) { return false; }
            waiting_ = false;
            ok       = true;
            break;
        case Kind::samples:   // tag, then X Y Z, sixteen bits each, low byte first
            if(!raw_.run(
                 ctx.raw,
                 [&] { return ctx.raw.read(P::segment, P::address, fifoOut, 7); },
                 ok))
            {
                return false;
            }
            {
                // only a word tagged as accelerometer data counts; an empty FIFO reads tag 0
                auto const tag = static_cast<std::uint8_t>(ctx.raw.u8(0) >> 3U);
                if(ok && (tag == 0x02 || tag == 0x1F)) {
                    for(std::size_t i = 0; i < 3; ++i) {
                        out_[op.reg][i] += ctx.raw.s16le(1 + 2 * i);
                    }
                    ++taken_;
                }
                if(ok && taken_ < 5 && ++reads_ < 40) { return false; }
                ok     = ok && taken_ == 5;
                taken_ = 0;
                reads_ = 0;
            }
            break;
        case Kind::done:
            {
                std::array<std::int32_t, 3> moved{};
                for(std::size_t i = 0; i < 3; ++i) {
                    // 2 * |OUT2 - OUT1|, the sums being five samples each, 0.244 mg an LSB
                    moved[i] = static_cast<std::int32_t>(
                      2.0F * static_cast<float>(std::abs(out_[1][i] - out_[0][i])) / 5.0F * 0.244F);
                }
                HWTEST_CHECK(
                  ctx.report,
                  subject,
                  Positive ? std::string_view{"self-test"} : std::string_view{"self-test-negative"},
                  !failed_ && moved[0] >= 50 && moved[0] <= 700 && moved[1] >= 50 && moved[1] <= 700
                    && moved[2] >= 200 && moved[2] <= 1200,
                  "the deviation is {} {} {} mg; the windows are 50..700, 50..700 and 200..1200 mg",
                  moved[0],
                  moved[1],
                  moved[2]);
            }
            return true;
        }
        failed_ = failed_ || !ok;
        ++at_;
        return false;
    }

private:
    std::size_t                                at_{0};
    bool                                       failed_{false};
    bool                                       waiting_{false};
    std::uint8_t                               taken_{0};
    std::uint8_t                               reads_{0};
    std::array<std::uint8_t, 4>                saved_{};
    std::array<std::array<std::int32_t, 3>, 2> out_{};
    RawStep<Raw>                               raw_{};
    typename Clock::time_point                 since_{};
};

}   // namespace HwTest
