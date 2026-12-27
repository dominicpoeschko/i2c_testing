#pragma once

#include "Report.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <kvasir/Devices/I2C/Concepts.hpp>
#include <kvasir/Devices/Quantities.hpp>
#include <kvasir/Devices/Samples.hpp>
#include <type_traits>
#include <utility>

namespace HwTest {

/// What a part's readings must be on a bench, by the shape of its Sample (kvasir_devices
/// Samples.hpp) -- so one check covers every thermometer, every accelerometer, every INA. A wrong
/// scale factor, a wrong sign extension or swapped bytes do not survive these:
///
/// - `ambient`   a thermometer reads 10..45 degC (a die temperature of a motion part: 10..60);
/// - `agree-t`   and the dedicated ones are within 2 K of their median (2026-09-18: ten parts within 1 K): a dozen parts by five
///               vendors, each the others' reference;
/// - `humidity`  5..95 %RH, `agree-rh` within 8 %RH of the median;
/// - `pressure`  85..108 kPa;
/// - `gravity`   |a| is 1 g within a tenth, at rest;
/// - `rest`      no rate above 10 dps, at rest;
/// - `field`     |B| is 5..1000 uT: the earth's 25..65 uT, more beside the AS5600's magnet;
/// - `lux`       0..200 klx;
/// - `distance`  0..4 m;
/// - `power`     the power the part reports is its bus voltage times its current (5 % + 1 mW):
///               three registers and three scale factors that have to fit together.
///
/// Only a part that is `valid()` is judged; one that is not has failed `link` or `rate` already.
template<typename BusT>
class Shapes {
    static constexpr std::size_t count = BusT::count;

    struct Reading {
        float value{};
        bool  used{false};
    };

public:
    void judge(BusT&   bus,
               Report& report) {
        namespace S     = Kvasir::Samples;
        namespace Units = Kvasir::Units;
        namespace si    = Units::si;
        namespace mpu   = Units::mpu;

        std::array<Reading, count> temperature{};
        std::array<Reading, count> humidity{};

        std::size_t index = 0;
        bus.forEach([&](auto const& d) {
            using D      = std::remove_cvref_t<decltype(d)>;
            auto const i = index++;
            if constexpr(!Kvasir::I2C::Broadcast<typename D::Chip> && D::hasPrimaryRead) {
                if(!d.valid()) { return; }
                using Sample = std::remove_cvref_t<decltype(d.latest())>;
                Subject const subject{BusT::segmentName(BusT::segmentOf(i)), D::Chip::name};
                auto const&   m = d.latest();

                constexpr bool motion
                  = S::Accelerometer<Sample> || S::Imu<Sample> || S::Magnetometer<Sample>;
                if constexpr(S::Thermometer<Sample>) {
                    auto const t = Units::celsius(m.temperature);
                    if constexpr(motion) {
                        HWTEST_CHECK(report,
                                     subject,
                                     "ambient",
                                     t > 10.0F && t < 60.0F,
                                     "die {:.2f} C",
                                     t);
                    } else {
                        HWTEST_CHECK(report,
                                     subject,
                                     "ambient",
                                     t > 10.0F && t < 45.0F,
                                     "{:.2f} C",
                                     t);
                        temperature[i] = {t, true};
                    }
                }
                if constexpr(S::Climate<Sample>) {
                    auto const rh = Units::in(m.humidity, mpu::percent);
                    HWTEST_CHECK(report,
                                 subject,
                                 "humidity",
                                 rh > 5.0F && rh < 95.0F,
                                 "{:.1f} %RH",
                                 rh);
                    humidity[i] = {rh, true};
                }
                if constexpr(S::Barometer<Sample>) {
                    auto const p = Units::in(m.pressure, si::hecto<si::pascal>);
                    HWTEST_CHECK(report,
                                 subject,
                                 "pressure",
                                 p > 850.0F && p < 1080.0F,
                                 "{:.1f} hPa",
                                 p);
                }
                if constexpr(S::Imu<Sample>) {
                    gravity_(report,
                             subject,
                             Units::in(m.accel[0], si::milli<si::standard_gravity>),
                             Units::in(m.accel[1], si::milli<si::standard_gravity>),
                             Units::in(m.accel[2], si::milli<si::standard_gravity>));
                    auto const x = Units::in(m.gyro[0], si::degree / si::second);
                    auto const y = Units::in(m.gyro[1], si::degree / si::second);
                    auto const z = Units::in(m.gyro[2], si::degree / si::second);
                    HWTEST_CHECK(report,
                                 subject,
                                 "rest",
                                 std::abs(x) < 10.0F && std::abs(y) < 10.0F && std::abs(z) < 10.0F,
                                 "{:.1f} {:.1f} {:.1f} dps",
                                 x,
                                 y,
                                 z);
                }
                if constexpr(S::Accelerometer<Sample>) {
                    gravity_(report,
                             subject,
                             Units::in(m.x, si::milli<si::standard_gravity>),
                             Units::in(m.y, si::milli<si::standard_gravity>),
                             Units::in(m.z, si::milli<si::standard_gravity>));
                }
                if constexpr(S::Magnetometer<Sample>) {
                    auto const x = Units::in(m.x, si::micro<si::tesla>);
                    auto const y = Units::in(m.y, si::micro<si::tesla>);
                    auto const z = Units::in(m.z, si::micro<si::tesla>);
                    auto const b = std::sqrt(x * x + y * y + z * z);
                    HWTEST_CHECK(report,
                                 subject,
                                 "field",
                                 b > 5.0F && b < 1000.0F,
                                 "|B| {:.1f} uT ({:.1f} {:.1f} {:.1f})",
                                 b,
                                 x,
                                 y,
                                 z);
                }
                if constexpr(S::LightMeter<Sample>) {
                    auto const lx = Units::in(m.lux(), si::lux);
                    HWTEST_CHECK(report,
                                 subject,
                                 "lux",
                                 lx >= 0.0F && lx < 200'000.0F,
                                 "{:.1f} lx",
                                 lx);
                }
                if constexpr(S::RangeFinder<Sample>) {
                    auto const mm = Units::in(m.distance, si::milli<si::metre>);
                    HWTEST_CHECK(report,
                                 subject,
                                 "distance",
                                 mm >= 0.0F && mm <= 4000.0F,
                                 "{:.0f} mm",
                                 mm);
                }
                if constexpr(S::PowerMonitor<Sample>) {
                    auto const v    = Units::in(m.busVoltage, si::volt);
                    auto const a    = Units::in(m.current, si::ampere);
                    auto const w    = Units::in(m.power, si::watt);
                    auto const want = std::abs(v * a);
                    HWTEST_CHECK(report,
                                 subject,
                                 "power",
                                 v > -0.1F && v < 40.0F
                                   && std::abs(std::abs(w) - want) <= 0.05F * want + 0.001F,
                                 "{:.3f} V x {:.4f} A = {:.4f} W, the part says {:.4f} W",
                                 v,
                                 a,
                                 want,
                                 w);
                }
            }
        });

        agree_<BusT>(bus, report, temperature, "agree-t", 2.0F);
        agree_<BusT>(bus, report, humidity, "agree-rh", 8.0F);
    }

private:
    static void gravity_(Report&        report,
                         Subject const& subject,
                         float          x,
                         float          y,
                         float          z) {
        auto const g = std::sqrt(x * x + y * y + z * z);
        HWTEST_CHECK(report,
                     subject,
                     "gravity",
                     g > 900.0F && g < 1100.0F,
                     "|a| {:.0f} mg ({:.0f} {:.0f} {:.0f})",
                     g,
                     x,
                     y,
                     z);
    }

    /// Every used reading against the median of them all. Two readings or fewer have no median
    /// worth the name.
    template<typename B>
    static void agree_(B&                       bus,
                       Report&                  report,
                       std::array<Reading,
                                  count> const& readings,
                       std::string_view         check,
                       float                    tolerance) {
        std::array<float, count> sorted{};
        std::size_t              n = 0;
        for(auto const& r : readings) {
            if(r.used) { sorted[n++] = r.value; }
        }
        if(n < 3) { return; }
        // By hand: the freestanding libc++ this links against has no std::sort for float.
        for(std::size_t a = 1; a < n; ++a) {
            for(std::size_t b = a; b > 0 && sorted[b - 1] > sorted[b]; --b) {
                std::swap(sorted[b - 1], sorted[b]);
            }
        }
        auto const median = (sorted[(n - 1) / 2] + sorted[n / 2]) / 2.0F;

        std::size_t index = 0;
        bus.forEach([&](auto const& d) {
            using D      = std::remove_cvref_t<decltype(d)>;
            auto const i = index++;
            if(!readings[i].used) { return; }
            Subject const subject{B::segmentName(B::segmentOf(i)), D::Chip::name};
            HWTEST_CHECK(report,
                         subject,
                         check,
                         std::abs(readings[i].value - median) <= tolerance,
                         "{:.2f}, the median of {} parts is {:.2f}, within {:.1f}",
                         readings[i].value,
                         n,
                         median,
                         tolerance);
        });
    }
};

}   // namespace HwTest
