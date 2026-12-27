#pragma once
#include "ApplicationConfig.hpp"
//

#include "Fonts.hpp"
#include "Pages.hpp"
#include "Readings.hpp"
#include "gfx/Display.hpp"

#include <array>
#include <bit>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <kvasir/Devices/Samples.hpp>
#include <string_view>
#include <type_traits>

// -- what each part says: two rows of its page, and its line in the readings log -------------
//
// One place per kind of part. A part whose sample has a shape others share -- a temperature
// and a humidity, a bus voltage and a current, three accelerations -- is drawn and logged by
// that shape, found from the quantity types of its sample; a part with something of its own to
// say has a ChipView<Chip> below, its rows and its log line side by side. Pages.hpp draws the
// header above the rows, main.cpp gives the handful of parts with a whole page of their own a
// PartView, and App::run() walks the Bus for the log -- so a part added to ApplicationConfig.hpp
// has a page and a line by itself, and the chains of every chip by name are gone.
//
// Rows are drawn only for a valid() part (one that is not says why instead: ready below), and a
// line is logged only for a valid() part behind the switch: the parts in front of it are
// main.cpp's own lines, every StatsPeriod rather than every HealthEvery.
//
// [[maybe_unused]] on what only a log line reads: in the variants built without logging the
// UC_LOG macros drop their arguments.

namespace Views {

using Kvasir::Units::in;
using Pages::drawRow;
using Pages::pushHex;
using Pages::rowY;
using Readings::celsius;
namespace mpu   = Readings::mpu;
namespace si    = Readings::si;
namespace Units = Kvasir::Units;

/// The name a part goes by in the readings log, where the chip's own would not say which part
/// it is: the SHT4x on channel 2 is the SHT41 and the one on channel 3 the SHT45.
template<typename D>
inline constexpr std::string_view partName = D::Chip::name;

template<>
inline constexpr std::string_view partName<Apds9960> = "APDS9960";
template<>
inline constexpr std::string_view partName<Ltr507> = "LTR-507";
template<>
inline constexpr std::string_view partName<Sht41> = "SHT41";
template<>
inline constexpr std::string_view partName<Sht45> = "SHT45";
template<>
inline constexpr std::string_view partName<Sht31> = "SHT31";
template<>
inline constexpr std::string_view partName<Slider> = "SLIDER";
template<>
inline constexpr std::string_view partName<Rotary> = "ROTARY";
template<>
inline constexpr std::string_view partName<Vibra> = "VIBRA SENSE 2";
template<>
inline constexpr std::string_view partName<Soil> = "SOIL MOISTURE";

/// What a chip says that no shape does. Any of, as static member templates:
///
///     template<typename C, typename D> static void rows(C& s, D const& d);   // rows 1 and 2
///     template<typename AppT, typename D>
///     static void log(AppT& app, D const& d, unsigned channel, std::string_view name);
///
/// and `Unlogged` (main.cpp logs it itself) or `DrawsUnread` (rows even without a reading).
template<typename Chip>
struct ChipView {};

/// Why there is no reading to show, on row 1, and false; true when there is one. valid() is
/// answering, with every cyclic read group delivered since the bring-up -- a part whose reading
/// is on demand only (the memory, the switch) is valid as soon as it answers.
template<typename C,
         typename D>
bool ready(C&       s,
           D const& d) {
    if(d.valid()) { return true; }
    Fonts::SmallLine line{};
    line.push(d.absent()       ? Fonts::small("not answering")
              : !d.answering() ? Fonts::small("bringing up")
                               : Fonts::small("no sample yet"));
    drawRow(s, 1, line);
    return false;
}

/// Three numbers and a unit on one row.
template<typename C>
void triple(C&                   s,
            std::size_t          row,
            Fonts::SmallText     prefix,
            std::array<float,
                       3> const& v,
            int                  decimals,
            Fonts::SmallText     unit) {
    Fonts::SmallLine line{};
    line.push(prefix);
    for(std::size_t i = 0; i < 3; ++i) {
        if(i != 0) { line.push(Fonts::small(" ")); }
        line.pushFixed(v[i], decimals);
    }
    line.push(unit);
    drawRow(s, row, line);
}

// -- the shapes several parts share ----------------------------------------------------------

/// The shapes are the library's (kvasir_devices Samples.hpp), which match a sample by the
/// quantities it carries converting to the canonical units; what is added here is only what the
/// pages draw beside them.
namespace Detail {
    /// A temperature and a relative humidity: HTU21D, SHT3x, SHT4x, SHTC3, AHT20.
    template<typename S>
    concept Climate = Kvasir::Samples::Climate<S>;

    /// A temperature alone: TMP117, TMP119, MCP9808.
    template<typename S>
    concept Thermo = Kvasir::Samples::Thermometer<S>;

    /// Bus voltage, current and power: INA219, INA228, INA237.
    template<typename S>
    concept Power = Kvasir::Samples::PowerMonitor<S>;

    /// Three accelerations and a temperature: IIS2DULPX, LSM303AGR's accelerometer.
    template<typename S>
    concept Accel = Kvasir::Samples::Accelerometer<S> && Kvasir::Samples::Thermometer<S>;

    /// Three accelerations, three rates and a temperature: LSM6DSO, MPU-6050.
    template<typename S>
    concept Imu = Kvasir::Samples::Imu<S> && Kvasir::Samples::Thermometer<S>;

    /// A magnetic field in three axes and a temperature: TMAG5273 (the TLV493D and the LSM303AGR's
    /// magnetometer have views of their own).
    template<typename S>
    concept Magnet = Kvasir::Samples::Magnetometer<S> && Kvasir::Samples::Thermometer<S>;

    /// Four channel voltages: ADS1015, ADS1115, ADS1219.
    template<typename S>
    concept Adc4 = Kvasir::Samples::Adc<S>;

    /// A wiper: MCP4018, DS3502.
    template<typename S>
    concept Wiper = Kvasir::Samples::Wiper<S>;

    template<typename Chip>
    concept Oled = requires {
        typename Chip::Page;
        Chip::width;
        Chip::height;
    };

    template<typename V, typename C, typename D>
    concept HasRows = requires(C& s, D const& d) { V::rows(s, d); };

    template<typename V, typename AppT, typename D>
    concept HasLog = requires(AppT& app, D const& d, unsigned ch, std::string_view name) {
        V::log(app, d, ch, name);
    };
}   // namespace Detail

template<typename C,
         typename D>
void shapeRows(C&       s,
               D const& d) {
    using S       = std::remove_cvref_t<decltype(d.latest())>;
    auto const& m = d.latest();
    if constexpr(Detail::Imu<S>) {
        triple(s,
               1,
               Fonts::small("a "),
               {in(m.accel[0], si::milli<si::standard_gravity>),
                in(m.accel[1], si::milli<si::standard_gravity>),
                in(m.accel[2], si::milli<si::standard_gravity>)},
               0,
               Fonts::small(" mg"));
        triple(s,
               2,
               Fonts::small("g "),
               {in(m.gyro[0], si::degree / si::second),
                in(m.gyro[1], si::degree / si::second),
                in(m.gyro[2], si::degree / si::second)},
               0,
               Fonts::small(" dps"));
    } else if constexpr(Detail::Accel<S>) {
        Fonts::SmallLine one{};
        one.pushFixed(in(m.x, si::milli<si::standard_gravity>), 0);
        one.push(Fonts::small(" "));
        one.pushFixed(in(m.y, si::milli<si::standard_gravity>), 0);
        one.push(Fonts::small(" "));
        one.pushFixed(in(m.z, si::milli<si::standard_gravity>), 0);
        one.push(Fonts::small(" mg"));
        drawRow(s, 1, one);
        Fonts::SmallLine two{};
        two.pushFixed(celsius(m.temperature), 1);
        two.push(Fonts::small(" C"));
        drawRow(s, 2, two);
    } else if constexpr(Detail::Magnet<S>) {
        triple(s,
               1,
               Fonts::small(""),
               {in(m.x, si::micro<si::tesla>),
                in(m.y, si::micro<si::tesla>),
                in(m.z, si::micro<si::tesla>)},
               1,
               Fonts::small(" uT"));
        Fonts::SmallLine two{};
        two.pushFixed(celsius(m.temperature), 1);
        two.push(Fonts::small("C"));
        if constexpr(requires { m.angle; }) {
            two.push(Fonts::small(" "));
            two.pushFixed(in(m.angle, si::degree), 1);
            two.push(Fonts::small("deg"));
        }
        if constexpr(requires { m.magnitude; }) {
            two.push(Fonts::small(" "));
            two.pushFixed(in(m.magnitude, si::micro<si::tesla>), 0);
            two.push(Fonts::small("uT"));
        }
        drawRow(s, 2, two);
    } else if constexpr(Detail::Climate<S>) {
        Fonts::SmallLine one{};
        one.pushFixed(celsius(m.temperature), 2);
        one.push(Fonts::small(" C"));
        drawRow(s, 1, one);
        Fonts::SmallLine two{};
        two.pushFixed(in(m.humidity, mpu::percent), 1);
        two.push(Fonts::small(" %RH"));
        drawRow(s, 2, two);
    } else if constexpr(Detail::Power<S>) {
        Fonts::SmallLine one{};
        one.pushFixed(in(m.busVoltage, si::volt), 3);
        one.push(Fonts::small(" V  "));
        one.pushFixed(in(m.current, si::milli<si::ampere>), 2);
        one.push(Fonts::small(" mA"));
        drawRow(s, 1, one);
        Fonts::SmallLine two{};
        two.pushFixed(in(m.power, si::milli<si::watt>), 2);
        two.push(Fonts::small(" mW"));
        if constexpr(requires { m.dieTemperature; }) {
            two.push(Fonts::small("  "));
            two.pushFixed(celsius(m.dieTemperature), 1);
            two.push(Fonts::small(" C"));
        }
        if constexpr(requires { m.overflow; }) {
            if(m.overflow) { two.push(Fonts::small("  OVERFLOW")); }
        }
        drawRow(s, 2, two);
    } else if constexpr(Detail::Adc4<S>) {
        // A 24-bit part is worth a second decimal.
        int const decimals = sizeof(m.code[0]) > sizeof(std::int16_t) ? 2 : 1;
        for(std::size_t row = 0; row < 2; ++row) {
            Fonts::SmallLine line{};
            line.pushFixed(in(m.voltage(2 * row), si::milli<si::volt>), decimals);
            line.push(Fonts::small("  "));
            line.pushFixed(in(m.voltage(2 * row + 1), si::milli<si::volt>), decimals);
            line.push(Fonts::small(" mV"));
            drawRow(s, 1 + row, line);
        }
    } else if constexpr(Detail::Wiper<S>) {
        Fonts::SmallLine one{};
        one.push(Fonts::small("tap "));
        one.pushInt(m.tap);
        drawRow(s, 1, one);
        Fonts::SmallLine two{};
        two.push(Fonts::small("~"));
        two.pushInt(static_cast<int>(in(m.resistance(), si::ohm)));
        two.push(Fonts::small(" ohm"));
        drawRow(s, 2, two);
    } else if constexpr(Detail::Thermo<S>) {
        Fonts::SmallLine one{};
        one.pushFixed(celsius(m.temperature), 3);
        one.push(Fonts::small(" C"));
        drawRow(s, 1, one);
    } else {
        Fonts::SmallLine one{};
        one.push(Fonts::small("samples "));
        one.pushInt(static_cast<int>(d.samples()));
        one.push(Fonts::small(" err "));
        one.pushInt(static_cast<int>(d.errors()));
        drawRow(s, 1, one);
    }
}

template<typename D>
void shapeLog([[maybe_unused]] D const&         d,
              [[maybe_unused]] unsigned         ch,
              [[maybe_unused]] std::string_view name) {
    using S                        = std::remove_cvref_t<decltype(d.latest())>;
    [[maybe_unused]] auto const& s = d.latest();
    if constexpr(Detail::Imu<S>) {
        UC_LOG_I("CH{} {}: accel {:.0f} {:.0f} {:.0f} mg, gyro {:.1f} {:.1f} {:.1f} dps, {:.2f} C",
                 ch,
                 name,
                 in(s.accel[0], si::milli<si::standard_gravity>),
                 in(s.accel[1], si::milli<si::standard_gravity>),
                 in(s.accel[2], si::milli<si::standard_gravity>),
                 in(s.gyro[0], si::degree / si::second),
                 in(s.gyro[1], si::degree / si::second),
                 in(s.gyro[2], si::degree / si::second),
                 celsius(s.temperature));
    } else if constexpr(Detail::Accel<S>) {
        UC_LOG_I("CH{} {}: {:.0f} {:.0f} {:.0f} mg, {:.1f} C",
                 ch,
                 name,
                 in(s.x, si::milli<si::standard_gravity>),
                 in(s.y, si::milli<si::standard_gravity>),
                 in(s.z, si::milli<si::standard_gravity>),
                 celsius(s.temperature));
    } else if constexpr(Detail::Magnet<S> && requires { s.angle; s.magnitude; }) {
        UC_LOG_I(
          "CH{} {}: {:.1f} {:.1f} {:.1f} uT, {:.2f} C, angle {:.2f} deg, magnitude {:.1f} uT",
          ch,
          name,
          in(s.x, si::micro<si::tesla>),
          in(s.y, si::micro<si::tesla>),
          in(s.z, si::micro<si::tesla>),
          celsius(s.temperature),
          in(s.angle, si::degree),
          in(s.magnitude, si::micro<si::tesla>));
    } else if constexpr(Detail::Magnet<S>) {
        UC_LOG_I("CH{} {}: {:.1f} {:.1f} {:.1f} uT, {:.2f} C",
                 ch,
                 name,
                 in(s.x, si::micro<si::tesla>),
                 in(s.y, si::micro<si::tesla>),
                 in(s.z, si::micro<si::tesla>),
                 celsius(s.temperature));
    } else if constexpr(Detail::Climate<S>) {
        UC_LOG_I("CH{} {}: {:.2f} C, {:.1f} %RH",
                 ch,
                 name,
                 celsius(s.temperature),
                 in(s.humidity, mpu::percent));
    } else if constexpr(Detail::Power<S> && requires { s.dieTemperature; }) {
        UC_LOG_I("CH{} {}: {:.3f} V, {:.2f} mA, {:.2f} mW, die {:.1f} C",
                 ch,
                 name,
                 in(s.busVoltage, si::volt),
                 in(s.current, si::milli<si::ampere>),
                 in(s.power, si::milli<si::watt>),
                 celsius(s.dieTemperature));
    } else if constexpr(Detail::Power<S>) {
        UC_LOG_I("CH{} {}: {:.3f} V, {:.2f} mA, {:.2f} mW{}",
                 ch,
                 name,
                 in(s.busVoltage, si::volt),
                 in(s.current, si::milli<si::ampere>),
                 in(s.power, si::milli<si::watt>),
                 std::string_view{s.overflow ? ", OVERFLOW" : ""});
    } else if constexpr(Detail::Adc4<S>) {
        if constexpr(sizeof(s.code[0]) > sizeof(std::int16_t)) {   // a 24-bit part: two decimals
            UC_LOG_I("CH{} {}: {:.2f} | {:.2f} | {:.2f} | {:.2f} mV",
                     ch,
                     name,
                     in(s.voltage(0), si::milli<si::volt>),
                     in(s.voltage(1), si::milli<si::volt>),
                     in(s.voltage(2), si::milli<si::volt>),
                     in(s.voltage(3), si::milli<si::volt>));
        } else {
            UC_LOG_I("CH{} {}: {:.1f} | {:.1f} | {:.1f} | {:.1f} mV",
                     ch,
                     name,
                     in(s.voltage(0), si::milli<si::volt>),
                     in(s.voltage(1), si::milli<si::volt>),
                     in(s.voltage(2), si::milli<si::volt>),
                     in(s.voltage(3), si::milli<si::volt>));
        }
    } else if constexpr(Detail::Wiper<S>) {
        UC_LOG_I("CH{} {}: tap {} (~{:.0f} ohm)", ch, name, s.tap, in(s.resistance(), si::ohm));
    } else if constexpr(Detail::Thermo<S>) {
        UC_LOG_I("CH{} {}: {:.3f} C", ch, name, celsius(s.temperature));
    }
}

// -- light ------------------------------------------------------------------------------------

template<>
struct ChipView<Chips::Veml6030<>> {
    static constexpr bool unlogged = true;   // main.cpp's line, beside the BH1750

    template<typename C,
             typename D>
    static void rows(C&       s,
                     D const& d) {
        auto const&      m = d.latest();
        Fonts::SmallLine one{};
        one.push(Fonts::small("lux "));
        one.pushFixed(in(m.lux(), si::lux), 0);
        one.push(Fonts::small("  white "));
        one.pushFixed(in(m.whiteLux(), si::lux), 0);
        drawRow(s, 1, one);
        Fonts::SmallLine two{};
        two.push(Fonts::small("raw "));
        two.pushInt(m.als);
        two.push(Fonts::small(" / "));
        two.pushInt(m.white);
        if(m.saturated()) { two.push(Fonts::small("  SAT")); }
        drawRow(s, 2, two);
    }
};

template<>
struct ChipView<Chips::Tsl2591<>> {
    template<typename C,
             typename D>
    static void rows(C&       s,
                     D const& d) {
        auto const&      m = d.latest();
        Fonts::SmallLine one{};
        one.push(Fonts::small("lux "));
        one.pushFixed(in(m.lux(), si::lux), 1);
        if(m.saturated()) { one.push(Fonts::small("  SATURATED")); }
        drawRow(s, 1, one);
        Fonts::SmallLine two{};
        two.push(Fonts::small("full "));
        two.pushInt(m.full);
        two.push(Fonts::small("  ir "));
        two.pushInt(m.infrared);
        drawRow(s, 2, two);
    }

    template<typename AppT,
             typename D>
    static void log([[maybe_unused]] AppT&            app,
                    [[maybe_unused]] D const&         d,
                    [[maybe_unused]] unsigned         ch,
                    [[maybe_unused]] std::string_view name) {
        [[maybe_unused]] auto const& s = d.latest();
        UC_LOG_I("CH{} {}: {:.1f} (full {}, IR {}{})",
                 ch,
                 name,
                 in(s.lux(), si::lux),
                 s.full,
                 s.infrared,
                 std::string_view{s.saturated() ? ", SATURATED" : ""});
    }
};

template<>
struct ChipView<Chips::Apds9960<>> {
    template<typename C,
             typename D>
    static void rows(C&       s,
                     D const& d) {
        auto const&      m = d.latest();
        Fonts::SmallLine one{};
        one.push(Fonts::small("C "));
        one.pushInt(m.clear);
        one.push(Fonts::small(" prox "));
        one.pushInt(m.proximity);
        if(m.saturated()) { one.push(Fonts::small(" SAT")); }
        drawRow(s, 1, one);
        Fonts::SmallLine two{};
        two.push(Fonts::small("R "));
        two.pushInt(m.red);
        two.push(Fonts::small(" G "));
        two.pushInt(m.green);
        two.push(Fonts::small(" B "));
        two.pushInt(m.blue);
        drawRow(s, 2, two);
    }

    /// Raw counts: the description gives the colour channels no lux.
    template<typename AppT,
             typename D>
    static void log([[maybe_unused]] AppT&            app,
                    [[maybe_unused]] D const&         d,
                    [[maybe_unused]] unsigned         ch,
                    [[maybe_unused]] std::string_view name) {
        [[maybe_unused]] auto const& s = d.latest();
        UC_LOG_I("CH{} {}: C {} R {} G {} B {}, prox {}{}",
                 ch,
                 name,
                 s.clear,
                 s.red,
                 s.green,
                 s.blue,
                 s.proximity,
                 std::string_view{s.saturated() ? ", SATURATED" : ""});
    }
};

template<>
struct ChipView<Chips::Ltr507<>> {
    template<typename C,
             typename D>
    static void rows(C&       s,
                     D const& d) {
        auto const&      m = d.latest();
        Fonts::SmallLine one{};
        one.push(Fonts::small("raw "));
        one.pushInt(static_cast<int>(m.light));
        one.push(Fonts::small("  gain "));
        one.pushInt(m.gainRange());
        drawRow(s, 1, one);
        Fonts::SmallLine two{};
        two.push(Fonts::small("prox "));
        two.pushInt(m.proximity);
        if(!m.proximityValid()) {
            two.push(Fonts::small(" (overflow)"));
        } else if(!m.proximityNew()) {
            two.push(Fonts::small(" (stale)"));
        }
        drawRow(s, 2, two);
    }

    /// Raw counts, since the description gives the light reading no lux.
    template<typename AppT,
             typename D>
    static void log([[maybe_unused]] AppT&            app,
                    [[maybe_unused]] D const&         d,
                    [[maybe_unused]] unsigned         ch,
                    [[maybe_unused]] std::string_view name) {
        [[maybe_unused]] auto const& s = d.latest();
        UC_LOG_I("CH{} {}: light {} (raw, gain range {}), prox {}{}",
                 ch,
                 name,
                 s.light,
                 s.gainRange(),
                 s.proximity,
                 std::string_view{!s.proximityValid() ? " (overflow)"
                                  : s.proximityNew()  ? ""
                                                      : " (stale)"});
    }
};

template<>
struct ChipView<Chips::Ltr390<>> {
    template<typename C,
             typename D>
    static void rows(C&       s,
                     D const& d) {
        auto const&      m = d.latest();
        Fonts::SmallLine one{};
        one.push(Fonts::small("lux "));
        one.pushFixed(in(m.lux(), si::lux), 1);
        drawRow(s, 1, one);
        Fonts::SmallLine two{};
        two.push(Fonts::small("UV index "));
        two.pushFixed(Kvasir::Units::in(m.uvi(), Kvasir::Units::uvIndex), 2);
        drawRow(s, 2, two);
    }

    template<typename AppT,
             typename D>
    static void log([[maybe_unused]] AppT&            app,
                    [[maybe_unused]] D const&         d,
                    [[maybe_unused]] unsigned         ch,
                    [[maybe_unused]] std::string_view name) {
        [[maybe_unused]] auto const& s = d.latest();
        UC_LOG_I("CH{} {}: {:.1f} lx, UV index {:.2f}",
                 ch,
                 name,
                 in(s.lux(), si::lux),
                 Kvasir::Units::in(s.uvi(), Kvasir::Units::uvIndex));
    }
};

template<>
struct ChipView<Chips::As7341<>> {
    template<typename C,
             typename D>
    static void rows(C&       s,
                     D const& d) {
        auto const&      m = d.latest();
        Fonts::SmallLine one{};
        one.push(Fonts::small("V"));
        one.pushInt(m.violet());
        one.push(Fonts::small(" B"));
        one.pushInt(m.blue());
        one.push(Fonts::small(" G"));
        one.pushInt(m.green());
        one.push(Fonts::small(" R"));
        one.pushInt(m.red());
        drawRow(s, 1, one);
        Fonts::SmallLine two{};
        two.push(Fonts::small("clear "));
        two.pushInt(m.clear);
        two.push(Fonts::small("  NIR "));
        two.pushInt(m.nir);
        drawRow(s, 2, two);
    }

    template<typename AppT,
             typename D>
    static void log([[maybe_unused]] AppT&            app,
                    [[maybe_unused]] D const&         d,
                    [[maybe_unused]] unsigned         ch,
                    [[maybe_unused]] std::string_view name) {
        [[maybe_unused]] auto const& s = d.latest();
        UC_LOG_I("CH{} {}: violet {} blue {} green {} red {}, clear {} NIR {} (raw)",
                 ch,
                 name,
                 s.violet(),
                 s.blue(),
                 s.green(),
                 s.red(),
                 s.clear,
                 s.nir);
    }
};

template<>
struct ChipView<Chips::Opt4048<>> {
    template<typename C,
             typename D>
    static void rows(C&       s,
                     D const& d) {
        auto const&      m = d.latest();
        Fonts::SmallLine one{};
        one.push(Fonts::small("lux "));
        one.pushFixed(in(m.lux(), si::lux), 1);
        drawRow(s, 1, one);
        Fonts::SmallLine two{};
        two.push(Fonts::small("X "));
        two.pushInt(static_cast<int>(m.x()));
        two.push(Fonts::small(" Y "));
        two.pushInt(static_cast<int>(m.y()));
        two.push(Fonts::small(" Z "));
        two.pushInt(static_cast<int>(m.z()));
        drawRow(s, 2, two);
    }

    template<typename AppT,
             typename D>
    static void log([[maybe_unused]] AppT&            app,
                    [[maybe_unused]] D const&         d,
                    [[maybe_unused]] unsigned         ch,
                    [[maybe_unused]] std::string_view name) {
        [[maybe_unused]] auto const& s = d.latest();
        UC_LOG_I("CH{} {}: {:.1f} lx (X {} Y {} Z {})",
                 ch,
                 name,
                 in(s.lux(), si::lux),
                 s.x(),
                 s.y(),
                 s.z());
    }
};

// -- distance and climate -----------------------------------------------------------------------

template<>
struct ChipView<Chips::Vl53l1x> {
    template<typename C,
             typename D>
    static void rows(C&       s,
                     D const& d) {
        auto const&      m = d.latest();
        Fonts::SmallLine one{};
        one.pushInt(m.distance.numerical_value_in(si::milli<si::metre>));
        one.push(Fonts::small(" mm  "));
        one.push(m.valid() ? Fonts::small("ok") : Fonts::small("no range"));
        drawRow(s, 1, one);
        Fonts::SmallLine two{};
        two.push(Fonts::small("st "));
        two.pushInt(m.status);
        two.push(Fonts::small(" sig "));
        two.pushInt(static_cast<int>(in(m.signalRate, si::kilo<si::hertz>)));
        two.push(Fonts::small(" kcps"));
        drawRow(s, 2, two);
    }

    template<typename AppT,
             typename D>
    static void log([[maybe_unused]] AppT&            app,
                    [[maybe_unused]] D const&         d,
                    [[maybe_unused]] unsigned         ch,
                    [[maybe_unused]] std::string_view name) {
        [[maybe_unused]] auto const& s = d.latest();
        UC_LOG_I("CH{} {}: {} mm, range status {} ({}), signal {} kcps",
                 ch,
                 name,
                 s.distance.numerical_value_in(si::milli<si::metre>),
                 s.status,
                 std::string_view{s.valid() ? "ok" : "no valid range"},
                 static_cast<int>(in(s.signalRate, si::kilo<si::hertz>)));
    }
};

/// Two read groups (the measurement and the on-demand restore), so no shape can name its sample.
template<>
struct ChipView<Chips::Dht20> {
    template<typename C,
             typename D>
    static void rows(C&       s,
                     D const& d) {
        auto const&      m = d.template latest<Chips::Dht20::Measurement>();
        Fonts::SmallLine one{};
        one.pushFixed(celsius(m.temperature), 2);
        one.push(Fonts::small(" C  "));
        one.pushFixed(in(m.humidity, mpu::percent), 1);
        one.push(Fonts::small(" %RH"));
        drawRow(s, 1, one);
        Fonts::SmallLine two{};
        two.push(Readings::dht20Calibrated(d) ? Fonts::small("calibrated")
                                              : Fonts::small("NOT CALIBRATED"));
        drawRow(s, 2, two);
    }

    template<typename AppT,
             typename D>
    static void log([[maybe_unused]] AppT&            app,
                    [[maybe_unused]] D const&         d,
                    [[maybe_unused]] unsigned         ch,
                    [[maybe_unused]] std::string_view name) {
        [[maybe_unused]] auto const& s = d.template latest<Chips::Dht20::Measurement>();
        UC_LOG_I("CH{} {}: {:.2f} C, {:.1f} %RH{}",
                 ch,
                 name,
                 celsius(s.temperature),
                 in(s.humidity, mpu::percent),
                 std::string_view{Readings::dht20Calibrated(d) ? "" : " (NOT CALIBRATED)"});
    }
};

template<>
struct ChipView<Chips::Dps310<>> {
    template<typename C,
             typename D>
    static void rows(C&       s,
                     D const& d) {
        auto const&      m = d.latest();
        Fonts::SmallLine one{};
        one.pushFixed(in(m.pressure, si::hecto<si::pascal>), 2);
        one.push(Fonts::small(" hPa"));
        drawRow(s, 1, one);
        Fonts::SmallLine two{};
        two.pushFixed(celsius(m.temperature), 2);
        two.push(Fonts::small(" C"));
        drawRow(s, 2, two);
    }

    template<typename AppT,
             typename D>
    static void log([[maybe_unused]] AppT&            app,
                    [[maybe_unused]] D const&         d,
                    [[maybe_unused]] unsigned         ch,
                    [[maybe_unused]] std::string_view name) {
        [[maybe_unused]] auto const& s = d.latest();
        UC_LOG_I("CH{} {}: {:.2f} hPa, {:.2f} C",
                 ch,
                 name,
                 in(s.pressure, si::hecto<si::pascal>),
                 celsius(s.temperature));
    }
};

// -- analog ------------------------------------------------------------------------------------

/// Write-only: the level last written is the one number a DAC has, and before anything was
/// written the part is at its power-up mid-scale, which the shadow does not know.
template<>
struct ChipView<Chips::Mcp47a1<>> {
    template<typename C,
             typename D>
    static void rows(C&       s,
                     D const& d) {
        using Level = typename D::Chip::Level;
        Fonts::SmallLine one{};
        if(d.template writes<Level>() == 0) {
            one.push(Fonts::small("unwritten, mid-scale"));
        } else {
            one.push(Fonts::small("level "));
            one.pushInt(d.template value<Level>());
            one.push(Fonts::small(" of "));
            one.pushInt(D::Chip::steps - 1);
        }
        drawRow(s, 1, one);
        Fonts::SmallLine two{};
        two.push(Fonts::small("writes "));
        two.pushInt(static_cast<int>(d.template writes<Level>()));
        drawRow(s, 2, two);
    }

    template<typename AppT,
             typename D>
    static void log([[maybe_unused]] AppT&            app,
                    [[maybe_unused]] D const&         d,
                    [[maybe_unused]] unsigned         ch,
                    [[maybe_unused]] std::string_view name) {
        using Level = typename D::Chip::Level;
        if(d.template writes<Level>() == 0) {
            UC_LOG_I("CH{} {}: nothing written, at its power-up mid-scale", ch, name);
        } else {
            UC_LOG_I("CH{} {}: level {} of {}, {} write(s)",
                     ch,
                     name,
                     d.template value<Level>(),
                     D::Chip::steps - 1,
                     d.template writes<Level>());
        }
    }
};

template<>
struct ChipView<Chips::Ina3221<>> {
    template<typename C,
             typename D>
    static void rows(C&       s,
                     D const& d) {
        auto const& m = d.latest();
        triple(s,
               1,
               Fonts::small(""),
               {in(m.busVoltage[0], si::volt),
                in(m.busVoltage[1], si::volt),
                in(m.busVoltage[2], si::volt)},
               3,
               Fonts::small(" V"));
        triple(s,
               2,
               Fonts::small(""),
               {in(m.current[0], si::milli<si::ampere>),
                in(m.current[1], si::milli<si::ampere>),
                in(m.current[2], si::milli<si::ampere>)},
               1,
               Fonts::small(" mA"));
    }

    template<typename AppT,
             typename D>
    static void log([[maybe_unused]] AppT&            app,
                    [[maybe_unused]] D const&         d,
                    [[maybe_unused]] unsigned         ch,
                    [[maybe_unused]] std::string_view name) {
        [[maybe_unused]] auto const& s = d.latest();
        UC_LOG_I("CH{} {}: {:.3f} V {:.2f} mA | {:.3f} V {:.2f} mA | {:.3f} V {:.2f} mA",
                 ch,
                 name,
                 in(s.busVoltage[0], si::volt),
                 in(s.current[0], si::milli<si::ampere>),
                 in(s.busVoltage[1], si::volt),
                 in(s.current[1], si::milli<si::ampere>),
                 in(s.busVoltage[2], si::volt),
                 in(s.current[2], si::milli<si::ampere>));
    }
};

template<>
struct ChipView<Chips::SolderedSlider<>> {
    template<typename C,
             typename D>
    static void rows(C&       s,
                     D const& d) {
        auto const&      m = d.latest();
        Fonts::SmallLine one{};
        one.pushInt(static_cast<int>(Kvasir::Units::value(m.percent())));
        one.push(Fonts::small(" %"));
        drawRow(s, 1, one);
        Fonts::SmallLine two{};
        two.push(Fonts::small("raw "));
        two.pushInt(m.raw);
        two.push(Fonts::small(" of "));
        two.pushInt(D::Chip::fullScale);
        drawRow(s, 2, two);
    }

    template<typename AppT,
             typename D>
    static void log([[maybe_unused]] AppT&            app,
                    [[maybe_unused]] D const&         d,
                    [[maybe_unused]] unsigned         ch,
                    [[maybe_unused]] std::string_view name) {
        [[maybe_unused]] auto const& s = d.latest();
        UC_LOG_I("CH{} {}: {} % (raw {})", ch, name, Kvasir::Units::value(s.percent()), s.raw);
    }
};

/// The knob that picks the wide panel's pages: its count, and what it does, for whoever is at it.
template<>
struct ChipView<Chips::SolderedRotary<>> {
    template<typename C,
             typename D>
    static void rows(C&       s,
                     D const& d) {
        auto const&      m = d.latest();
        Fonts::SmallLine one{};
        one.push(Fonts::small("count "));
        one.pushInt(m.count);
        drawRow(s, 1, one);
        Fonts::SmallLine two{};
        two.push(Fonts::small("turn=page  click=home").fits(C::width));
        drawRow(s, 2, two);
    }

    template<typename AppT,
             typename D>
    static void log([[maybe_unused]] AppT&            app,
                    [[maybe_unused]] D const&         d,
                    [[maybe_unused]] unsigned         ch,
                    [[maybe_unused]] std::string_view name) {
        [[maybe_unused]] auto const& s = d.latest();
        UC_LOG_I("CH{} {}: count {}, last event {}", ch, name, s.count, s.event);
    }
};

/// The Vibra Sense 2: one code says little, so the level is MikroE's scale of it, and the log
/// line has the lowest and highest code since the last one, which VibraWatch (Parts.hpp) sees
/// every sample of.
template<>
struct ChipView<Chips::Mcp3221<>> {
    template<typename C,
             typename D>
    static void rows(C&       s,
                     D const& d) {
        auto const       code = d.latest().code;
        Fonts::SmallLine one{};
        one.push(Fonts::small("code "));
        one.pushInt(code);
        one.push(Fonts::small("  "));
        one.pushInt(
          d.latest().voltage(HW::VibraSense2::supply).numerical_value_in(si::milli<si::volt>));
        one.push(Fonts::small(" mV"));
        drawRow(s, 1, one);
        Fonts::SmallLine two{};
        two.push(Fonts::small("level "));
        two.pushInt(static_cast<int>(HW::VibraSense2::level(code)));
        two.push(Fonts::small(" of 6"));
        drawRow(s, 2, two);
    }

    template<typename AppT,
             typename D>
    static void log([[maybe_unused]] AppT&            app,
                    [[maybe_unused]] D const&         d,
                    [[maybe_unused]] unsigned         ch,
                    [[maybe_unused]] std::string_view name) {
        [[maybe_unused]] auto const code  = d.latest().code;
        [[maybe_unused]] auto const swing = app.vibraWatch.takeLogSwing();
        UC_LOG_I("CH{} {}: {} ({} mV, level {}), {} .. {} since the last line",
                 ch,
                 name,
                 code,
                 Kvasir::Units::value(d.latest().voltage(HW::VibraSense2::supply)),
                 HW::VibraSense2::level(code),
                 swing.low,
                 swing.high);
    }
};

/// The Qwiic Scale's NAU7802: the code and the input it stands for, then the gain, rate and
/// channel CTRL1 and CTRL2 hold -- the chip State a Settings write keeps, so the page follows a
/// modify<Settings>() from the next conversion on.
template<>
struct ChipView<HW::Nau7802> {
    template<typename C,
             typename D>
    static void rows(C&       s,
                     D const& d) {
        auto const&      m = d.latest();
        Fonts::SmallLine one{};
        one.push(Fonts::small("code "));
        one.pushInt(m.code);
        drawRow(s, 1, one);
        auto const&      cfg = d.state().config;
        Fonts::SmallLine two{};
        two.pushInt(static_cast<int>(Kvasir::Units::value(m.voltage())));
        two.push(Fonts::small("uV x"));
        two.pushInt(static_cast<int>(Chips::Nau7802Detail::gainFactor(cfg.gain)));
        two.push(Fonts::small(" "));
        two.pushInt(Chips::Nau7802Detail::sps(cfg.rate));
        two.push(Fonts::small("sps"));
        drawRow(s, 2, two);
    }

    template<typename AppT,
             typename D>
    static void log([[maybe_unused]] AppT&            app,
                    [[maybe_unused]] D const&         d,
                    [[maybe_unused]] unsigned         ch,
                    [[maybe_unused]] std::string_view name) {
        [[maybe_unused]] auto const& m   = d.latest();
        [[maybe_unused]] auto const& cfg = d.state().config;
        UC_LOG_I("CH{} {}: code {}, {:.3f} mV (gain x{}, {} SPS, input {}, {} rejected)",
                 ch,
                 name,
                 m.code,
                 in(m.voltage(), si::milli<si::volt>),
                 Chips::Nau7802Detail::gainFactor(cfg.gain),
                 Chips::Nau7802Detail::sps(cfg.rate),
                 cfg.channel,
                 d.template rejected<typename D::Chip::Conversion>());
    }
};

/// The soil moisture sensor: the raw count and the baseline the part tracks, then the moisture
/// between HW::SoilMoisture's dry and wet counts (not measured yet) and the plate's capacitance.
/// `NOT CFG` is a part that does not hold this firmware's configuration, at its bring-up or as
/// Stored read it back after a provisioning (SoilWatch, Parts.hpp).
template<>
struct ChipView<Chips::SparkFunSoilMoisture> {
    template<typename C,
             typename D>
    static void rows(C&       s,
                     D const& d) {
        auto const&      m = d.latest();
        Fonts::SmallLine one{};
        one.push(Fonts::small("raw "));
        one.pushInt(m.raw);
        one.push(Fonts::small(" base "));
        one.pushInt(m.baseline);
        drawRow(s, 1, one);
        Fonts::SmallLine two{};
        two.pushInt(static_cast<int>(
          Kvasir::Units::value(m.moisture(HW::SoilMoisture::dry, HW::SoilMoisture::wet))));
        two.push(Fonts::small(" % "));
        two.pushInt(static_cast<int>(Kvasir::Units::value(m.capacitance)));
        two.push(Fonts::small(" pF"));
        using Stored = typename Chips::SparkFunSoilMoisture::Stored;
        bool const savedSince
          = d.template samples<Stored>() > 0 && d.template latest<Stored>().configured;
        if(!d.state().configured && !savedSince) { two.push(Fonts::small(" NOT CFG")); }
        drawRow(s, 2, two);
    }

    template<typename AppT,
             typename D>
    static void log([[maybe_unused]] AppT&            app,
                    [[maybe_unused]] D const&         d,
                    [[maybe_unused]] unsigned         ch,
                    [[maybe_unused]] std::string_view name) {
        [[maybe_unused]] auto const& m = d.latest();
        UC_LOG_I(
          "CH{} {}: {} % (raw {} between dry {} and wet {}), baseline {}, difference {}, "
          "{} pF{}",
          ch,
          name,
          Kvasir::Units::value(m.moisture(HW::SoilMoisture::dry, HW::SoilMoisture::wet)),
          m.raw,
          HW::SoilMoisture::dry,
          HW::SoilMoisture::wet,
          m.baseline,
          m.difference,
          Kvasir::Units::value(m.capacitance),
          std::string_view{d.state().configured ? "" : ", NOT CONFIGURED"});
    }
};

// -- time -----------------------------------------------------------------------------------------

/// The RV-8803: the date and the time of day it keeps (UTC, as RtcSync in Parts.hpp sets it),
/// and whether that time is one that was set -- V2F clear -- or what a power-on left. In front
/// of the switch, so its log line is main.cpp's.
template<>
struct ChipView<Chips::Rv8803<>> {
    template<typename C,
             typename D>
    static void rows(C&       s,
                     D const& d) {
        auto const&      t   = d.latest();
        auto const       hms = t.hms();
        Fonts::SmallLine one{};
        Pages::pushDecimal(one, static_cast<std::uint32_t>(static_cast<int>(t.date.year())), 4);
        one.push(Fonts::small("-"));
        Pages::pushDecimal(one, static_cast<unsigned>(t.date.month()), 2);
        one.push(Fonts::small("-"));
        Pages::pushDecimal(one, static_cast<unsigned>(t.date.day()), 2);
        one.push(Fonts::small(" "));
        Pages::pushDecimal(one, static_cast<std::uint32_t>(hms.hours().count()), 2);
        one.push(Fonts::small(":"));
        Pages::pushDecimal(one, static_cast<std::uint32_t>(hms.minutes().count()), 2);
        one.push(Fonts::small(":"));
        Pages::pushDecimal(one, static_cast<std::uint32_t>(hms.seconds().count()), 2);
        drawRow(s, 1, one);
        Fonts::SmallLine two{};
        two.push(t.valid ? Fonts::small("valid") : Fonts::small("NOT VALID"));
        two.push(t.compensated ? Fonts::small(" comp") : Fonts::small(" V1F"));
        two.push(Fonts::small(" off "));
        two.pushInt(d.state().offset);
        drawRow(s, 2, two);
    }
};

// -- motion ------------------------------------------------------------------------------------

template<>
struct ChipView<Chips::Lsm303agrMag<>> {
    template<typename C,
             typename D>
    static void rows(C&       s,
                     D const& d) {
        auto const& m = d.latest();
        triple(s,
               1,
               Fonts::small(""),
               {in(m.x, si::micro<si::tesla>),
                in(m.y, si::micro<si::tesla>),
                in(m.z, si::micro<si::tesla>)},
               1,
               Fonts::small(" uT"));
    }

    template<typename AppT,
             typename D>
    static void log([[maybe_unused]] AppT&            app,
                    [[maybe_unused]] D const&         d,
                    [[maybe_unused]] unsigned         ch,
                    [[maybe_unused]] std::string_view name) {
        [[maybe_unused]] auto const& s = d.latest();
        UC_LOG_I("CH{} {}: {:.1f} {:.1f} {:.1f} uT",
                 ch,
                 name,
                 in(s.x, si::micro<si::tesla>),
                 in(s.y, si::micro<si::tesla>),
                 in(s.z, si::micro<si::tesla>));
    }
};

template<>
struct ChipView<Chips::As5600> {
    template<typename C,
             typename D>
    static void rows(C&       s,
                     D const& d) {
        auto const&      a = d.template latest<Chips::As5600::Angle>();
        Fonts::SmallLine one{};
        one.pushFixed(in(a.angle, si::degree), 2);
        one.push(Fonts::small(" deg  agc "));
        one.pushInt(d.template latest<Chips::As5600::Gain>().agc);
        drawRow(s, 1, one);
        Fonts::SmallLine two{};
        two.push(Fonts::small("magnet "));
        two.push(!a.magnet     ? Fonts::small("NOT DETECTED")
                 : a.tooWeak   ? Fonts::small("too weak")
                 : a.tooStrong ? Fonts::small("too strong")
                               : Fonts::small("ok"));
        drawRow(s, 2, two);
    }

    template<typename AppT,
             typename D>
    static void log([[maybe_unused]] AppT&            app,
                    [[maybe_unused]] D const&         d,
                    [[maybe_unused]] unsigned         ch,
                    [[maybe_unused]] std::string_view name) {
        [[maybe_unused]] auto const& s = d.template latest<Chips::As5600::Angle>();
        UC_LOG_I("CH{} {}: {:.2f} deg, AGC {}, magnet {}",
                 ch,
                 name,
                 in(s.angle, si::degree),
                 d.template latest<Chips::As5600::Gain>().agc,
                 std::string_view{!s.magnet     ? "NOT DETECTED"
                                  : s.tooWeak   ? "too weak"
                                  : s.tooStrong ? "too strong"
                                                : "ok"});
    }
};

/// The frame counter and the readouts that brought nothing new: a part that stopped converting
/// shows as the one standing still and the other climbing.
template<>
struct ChipView<Chips::Tlv493d> {
    template<typename C,
             typename D>
    static void rows(C&       s,
                     D const& d) {
        auto const& m = d.template latest<Chips::Tlv493d::Field>();
        triple(s,
               1,
               Fonts::small(""),
               {in(m.x, si::micro<si::tesla>),
                in(m.y, si::micro<si::tesla>),
                in(m.z, si::micro<si::tesla>)},
               0,
               Fonts::small(" uT"));
        Fonts::SmallLine two{};
        two.pushFixed(celsius(m.temperature), 1);
        two.push(Fonts::small("C fr"));
        two.pushInt(m.frame);
        two.push(Fonts::small(" same "));
        two.pushInt(static_cast<int>(d.template unchanged<Chips::Tlv493d::Field>()));
        drawRow(s, 2, two);
    }

    template<typename AppT,
             typename D>
    static void log([[maybe_unused]] AppT&            app,
                    [[maybe_unused]] D const&         d,
                    [[maybe_unused]] unsigned         ch,
                    [[maybe_unused]] std::string_view name) {
        [[maybe_unused]] auto const& s = d.template latest<Chips::Tlv493d::Field>();
        UC_LOG_I("CH{} {}: {:.0f} {:.0f} {:.0f} uT, {:.1f} C, frame {}, {} unchanged readout(s)",
                 ch,
                 name,
                 in(s.x, si::micro<si::tesla>),
                 in(s.y, si::micro<si::tesla>),
                 in(s.z, si::micro<si::tesla>),
                 celsius(s.temperature),
                 s.frame,
                 d.template unchanged<Chips::Tlv493d::Field>());
    }
};

/// The twelve electrodes as a word and as a bar of cells, a filled cell being a touched one, as
/// the ports page draws the expander's pins. The filtered-data group has no period, so it is not
/// part of valid() and not logged.
template<>
struct ChipView<Chips::Mpr121<>> {
    template<typename C,
             typename D>
    static void rows(C&       s,
                     D const& d) {
        auto const&      m = d.template latest<typename D::Chip::Touch>();
        Fonts::SmallLine one{};
        one.push(Fonts::small("touch 0x"));
        pushHex(one, m.touched, 3);
        if(m.overCurrent) { one.push(Fonts::small(" OVER CURR")); }
        drawRow(s, 1, one);
        for(int e = 0; e < 12; ++e) {
            auto const x = e * 10;
            if(m.electrode(static_cast<std::size_t>(e))) {
                s.fillRect(x, rowY[2], 8, 9, gfx::Mono::lit());
            } else {
                s.rect(x, rowY[2], 8, 9, gfx::Mono::lit());
            }
        }
    }

    template<typename AppT,
             typename D>
    static void log([[maybe_unused]] AppT&            app,
                    [[maybe_unused]] D const&         d,
                    [[maybe_unused]] unsigned         ch,
                    [[maybe_unused]] std::string_view name) {
        [[maybe_unused]] auto const& s = d.template latest<typename D::Chip::Touch>();
        UC_LOG_I("CH{} {}: touched {:#06x}{}",
                 ch,
                 name,
                 s.touched,
                 std::string_view{s.overCurrent ? ", OVER CURRENT" : ""});
    }
};

// -- the parts with nothing to read: what they were told ---------------------------------------

template<>
struct ChipView<Chips::Tca9548a> {
    template<typename C,
             typename D>
    static void rows(C&       s,
                     D const& d) {
        auto const       open = d.template value<Chips::Tca9548a::Channels>();
        Fonts::SmallLine one{};
        one.push(Fonts::small("open 0x"));
        pushHex(one, open, 2);
        if(open != 0) {
            one.push(Fonts::small("  ch "));
            one.pushInt(std::countr_zero(open));
        } else {
            one.push(Fonts::small("  none"));
        }
        drawRow(s, 1, one);
        Fonts::SmallLine two{};
        two.push(Fonts::small("selects "));
        two.pushInt(static_cast<int>(d.template writes<Chips::Tca9548a::Channels>()));
        drawRow(s, 2, two);
    }
};

/// Not a board: the reset for a TLV493D that stopped converting (main.cpp), which says so
/// whether or not it has ever been sent.
template<>
struct ChipView<Chips::GeneralCall> {
    static constexpr bool drawsUnread = true;

    template<typename C,
             typename D>
    static void rows(C&       s,
                     D const& d) {
        Fonts::SmallLine one{};
        one.push(Fonts::small("TLV493D reset, ch "));
        one.pushInt(std::countr_zero(D::GateT::mask));
        drawRow(s, 1, one);
        Fonts::SmallLine two{};
        two.push(Fonts::small("sent "));
        two.pushInt(static_cast<int>(d.template writes<Chips::GeneralCall::Command>()));
        drawRow(s, 2, two);
    }
};

/// Both character LCDs: the 20 x 4 on channel 7 and the 16 x 2 on channel 2.
template<std::size_t Columns, std::size_t Lines>
struct ChipView<Chips::Hd44780Pcf8574<Columns, Lines>> {
    template<typename C,
             typename D>
    static void rows(C&       s,
                     D const& d) {
        Fonts::SmallLine one{};
        one.pushInt(static_cast<int>(D::Chip::columnCount));
        one.push(Fonts::small(" x "));
        one.pushInt(static_cast<int>(D::Chip::lineCount));
        one.push(Fonts::small(" characters"));
        drawRow(s, 1, one);
        Fonts::SmallLine two{};
        two.push(Fonts::small("line writes "));
        two.pushInt(static_cast<int>(d.template writes<typename D::Chip::Line>()));
        drawRow(s, 2, two);
    }
};

// -- the two calls the rest of the firmware makes ---------------------------------------------

/// The reading of device `d` on rows 1 and 2 of its page -- short, as a page a glance can take in
/// (the face is monospace, 21 cells a row), so a part with more to say (the AS7341's eight
/// bands, the INA3221's three channels) shows what tells whether it is working and leaves the
/// rest to its log line. A part that is not valid() says why on row 1 instead.
template<typename C,
         typename D>
void rows(C&       s,
          D const& d) {
    using Chip = typename D::Chip;
    using V    = ChipView<Chip>;
    if constexpr(requires { V::drawsUnread; }) {
        V::rows(s, d);
    } else {
        if(!ready(s, d)) { return; }
        if constexpr(Detail::HasRows<V, C, D>) {
            V::rows(s, d);
        } else if constexpr(Detail::Oled<Chip>) {
            // An OLED: its size, and how many pages of frame have gone to it.
            Fonts::SmallLine one{};
            one.pushInt(Chip::width);
            one.push(Fonts::small(" x "));
            one.pushInt(Chip::height);
            one.push(Fonts::small(" px"));
            drawRow(s, 1, one);
            Fonts::SmallLine two{};
            two.push(Fonts::small("page writes "));
            two.pushInt(static_cast<int>(d.template writes<typename Chip::Page>()));
            drawRow(s, 2, two);
        } else if constexpr(requires { d.latest(); }) {
            shapeRows(s, d);
        } else {
            Fonts::SmallLine one{};
            one.push(Fonts::small("samples "));
            one.pushInt(static_cast<int>(d.samples()));
            one.push(Fonts::small(" err "));
            one.pushInt(static_cast<int>(d.errors()));
            drawRow(s, 1, one);
        }
    }
}

/// Device `d`'s line in the readings log, when it is a valid() part behind the switch with
/// something to say; nothing otherwise. Called for every device of the Bus in its order, so the
/// lines come in the order ApplicationConfig.hpp lists the parts.
template<typename AppT,
         typename D>
void log([[maybe_unused]] AppT&    app,
         [[maybe_unused]] D const& d) {
    using V = ChipView<typename D::Chip>;
    if constexpr(D::GateT::gated
                 && !Kvasir::I2C::gateInFront<typename D::GateT> && !requires { V::unlogged; })
    {
        if(!d.valid()) { return; }
        auto const ch   = static_cast<unsigned>(Sensors::channelOf<D>());
        auto const name = partName<D>;
        if constexpr(Detail::HasLog<V, AppT, D>) {
            V::log(app, d, ch, name);
        } else if constexpr(requires { d.latest(); }) {
            shapeLog(d, ch, name);
        }
    }
}

}   // namespace Views
