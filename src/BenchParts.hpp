#pragma once
// The bench's parts, as doc/bench-wiring.md wires them: a name for every part (a type, which
// costs nothing until a part list uses it), the part list of this build (src/benches/), and
// the catalogue the bus scan names what it finds from.
#include "Platform.hpp"
///

#include <kvasir/Devices/I2C/Adapters/MonoPanel.hpp>
#include <kvasir/Devices/I2C/Bus.hpp>
#include <kvasir/Devices/I2C/BusScan.hpp>
#include <kvasir/Devices/I2C/Catalogue.hpp>
#include <kvasir/Devices/I2C/chips/All.hpp>
#include <string_view>
#include <type_traits>
#include <utility>

// -- the bench, as doc/bench-wiring.md wires it ---------------------------------------------
//
// One bus and one TCA9548A. A part whose address nothing else on the bench uses sits on the
// bus itself; every other part is behind one channel of the switch, so two parts at one
// address are never on the wire together. The Bus checks that at compile time -- it compares
// (address, gate), and a gate's channel is part of its type -- but it cannot check the other
// rule the wiring keeps: an open channel is electrically part of the bus, so nothing behind
// the switch may share an address with anything in front of it, and a part that answers at
// more than one address (the PCA9956B's All Call 0x70 and SUBADR1 0x77) is only seen at one.

// Nothing but the switch is in front of the switch (doc/bench-wiring.md, since 2026-09-20): the
// wire there is the test bed, where a part under test is plugged in with the whole bench still
// running behind the switch. The six parts that used to sit there -- the port expander (register
// pairs written as one 16-bit word), the BH1750, the 64 x 48 OLED, the memory (two address
// bytes, no cyclic traffic at all: it only answers what main.cpp asks it for), the RV-8803 clock
// and the SAM-M8Q GNSS module -- moved as one chain to the end of channel 0, behind the HTU21D-F.
// Their addresses are used nowhere else on the bench, so they clash with nothing there.
//
// The receiver is a byte stream, not a register chip: GnssWatch (Parts.hpp) assembles its UBX
// frames, and RtcSync sets the clock from them. It must not be heard by the TLV493D of channel
// 6 (section 8: it ends its clock stretch and puts out its first data bit at the same moment,
// a START to a part that sees SCL first, and the 0x0000 that follows is a general call, on which
// the TLV493D resets and comes back at 0x1F). Behind channel 0 it cannot be; while it sat in
// front it needed Kvasir::I2C::MuxFrontGate for that, which a part on the test bed that
// behaves like it still can have.
/// A part's own bus clock with I2C_TESTING_MIXED_CLOCKS (`-DI2C_TESTING_MIXED_CLOCKS=ON`): the bus
/// then runs each part at its own rate and switches between transfers (I2CConfig::perDeviceClock).
/// Seven parts on five channels get one, from 100 to 400 kHz, the rest the bus's 400 kHz. Without
/// the option it is just the config, and the image is what it was before the feature existed.
#if I2C_TESTING_MIXED_CLOCKS
template<std::uint32_t Hz, typename Config = Kvasir::Engine::DefaultConfig>
using Clk = Kvasir::Engine::AtClock<Hz, Config>;
#else
template<std::uint32_t, typename Config = Kvasir::Engine::DefaultConfig>
using Clk = Config;
#endif

// Channel 0, light.
using Veml6030  = OnChannel<Chips::Veml6030<>, 0, HW::Veml6030Config>;
using Tsl2591   = OnChannel<Chips::Tsl2591<>, 0>;
using Apds9960  = OnChannel<Chips::Apds9960<>, 0>;
using Ltr507    = OnChannel<Chips::Ltr507<>, 0>;
using Ltr390    = OnChannel<Chips::Ltr390<>, 0>;
using Htu21d    = OnChannel<Chips::Htu21d, 0>;
using Expander  = OnChannel<Chips::Mcp23017, 0, HW::Mcp23017Config>;
using Bh1750    = OnChannel<Chips::Bh1750, 0, HW::Bh1750Config>;
using OledSmall = OnChannel<Chips::Ssd1315<HW::OledSmallConfig>, 0>;
using Eeprom    = OnChannel<Chips::At24c512, 0, HW::EepromConfig>;
using Rtc       = OnChannel<Chips::Rv8803<>, 0>;
using Gnss      = OnChannel<Chips::SamM8q<128, 100, HW::GnssTiming>, 0, Clk<400'000>>;

// No frame the receiver's bring-up writes may hold the address byte of a channel-0 part that
// takes the receiver's acknowledge for a START (HW::GnssTiming): such a part answers in the
// middle of the frame, and one addressed for reading holds SDA behind it. Found by
// src/probe/ch6.cpp engine 31, which is also how to test a new neighbour.
namespace GnssLint {
template<typename... Ds>
constexpr bool gnssFramesSpare() {
    for(auto const a : {static_cast<std::uint8_t>(Ds::address & 0x7FU)...,
                        std::uint8_t{0x28} /* the TSL2591 answers there too */})
    {
        auto const write = static_cast<std::uint8_t>(static_cast<unsigned>(a) << 1U);
        if(Gnss::Chip::bringUpWrites(write)
           || Gnss::Chip::bringUpWrites(static_cast<std::uint8_t>(write | 1U)))
        {
            return false;
        }
    }
    return true;
}
}   // namespace GnssLint

static_assert(GnssLint::gnssFramesSpare<Tsl2591,
                                        Apds9960,
                                        Ltr507>(),
              "a UBX frame of the SAM-M8Q's bring-up holds the address byte of a channel-0 part "
              "that takes the receiver's acknowledge for a START");

// Channel 1, light and distance.
using As7341  = OnChannel<Chips::As7341<>, 1>;
using Vl53l1x = OnChannel<Chips::Vl53l1x, 1>;
using Opt4048 = OnChannel<Chips::Opt4048<>, 1>;
using Tmp119  = OnChannel<Chips::Tmp119, 1>;
using Ina3221 = OnChannel<Chips::Ina3221<>, 1>;
// The second 0.96" 128 x 64 (black PCB, "0x78" -- 0x3C -- printed on its back): not in front of
// the switch and not on channel 5 or 7, which have a 0x3C panel each. It shows the parts added
// on 2026-09-14 (drawNew in main.cpp).
using OledBlack = OnChannel<Chips::Ssd1306<>, 1>;

// Channel 2, climate.
using Sht41   = OnChannel<Chips::Sht4x, 2, Clk<200'000>>;
using Shtc3   = OnChannel<Chips::Shtc3, 2>;
using Aht20   = OnChannel<Chips::Aht20, 2>;
using Dps310  = OnChannel<Chips::Dps310<>, 2>;
using Mcp9808 = OnChannel<Chips::Mcp9808, 2>;
using Tmp117  = OnChannel<Chips::Tmp117, 2, Clk<250'000>>;
// Added 2026-09-16: a 16 x 2 character LCD on a Funduino LCM1602 backpack (NXP PCF8574T, 0x27 --
// the LCD 2004's address, but that one is on channel 7). Like the 2004 it runs on 5 V and must
// not pull this 3.3 V channel up to it (doc/bench-wiring.md, section 2). It shows this channel's
// parts (ClimateLcd in Overview.hpp).
using Lcd1602 = OnChannel<Chips::Lcd1602, 2>;

// Channels 3, 4 and 5, analog. One board of each kind is on the bench, and the DAC sits next
// to the ADS1115 on channel 3, so a loopback is one wire.
using Mcp47a1 = OnChannel<Chips::Mcp47a1<>, 3>;
using Ads1115 = OnChannel<Chips::Ads1115<>, 3, Clk<350'000>>;
using Mcp4018 = OnChannel<Chips::Mcp4018<>, 3>;
using Ina219  = OnChannel<Chips::Ina219<>, 3, Clk<300'000>>;
using Slider  = OnChannel<Chips::SolderedSlider<>, 3>;
using Sht45   = OnChannel<Chips::Sht4x, 3>;
// Added 2026-09-14: an MPU-6050 (GY-521, AD0 open: 0x68), an address used nowhere else on the
// bench. First on channel 7; moved here on 2026-09-15, where it has the channel's header to itself.
using Mpu6050 = OnChannel<Chips::Mpu6050, 3>;

using Ads1015 = OnChannel<Chips::Ads1015<>, 4>;
using Ina228  = OnChannel<Chips::Ina228<>, 4>;
using Rotary
  = OnChannel<Chips::SolderedRotary<>, 4, HW::RotaryConfig>;   // it picks the wide panel's page
using Ds3502 = OnChannel<Chips::Ds3502<>, 4>;
using Vibra  = OnChannel<Chips::Mcp3221<>, 4>;   // MikroE Vibra Sense 2 Click, 0x4D

using Ads1219 = OnChannel<Chips::Ads1219<>, 5>;
using Sht31   = OnChannel<Chips::Sht3x, 5>;
using OledBig = OnChannel<Chips::Ssd1306<>, 5>;   // the 0.96" 128 x 64, at 0x3C
using Dht20   = OnChannel<Chips::Dht20, 5>;       // 0x38, like the AHT20 on channel 2
// Added 2026-09-16: the Qwiic Scale's NAU7802 (0x2A) and the capacitive soil moisture sensor
// (CY8CMBR3102, 0x37). Their addresses are free everywhere, so channel 5 is where the analog
// parts are and where the 0.96" panel's row had room.
using Scale = OnChannel<HW::Nau7802, 5>;
using Soil  = OnChannel<Chips::SparkFunSoilMoisture, 5>;

// Channel 6, motion.
using Lsm6dso   = OnChannel<Chips::Lsm6dso, 6, Clk<150'000, HW::Lsm6dsoConfig>>;
using Iis2dulpx = OnChannel<Chips::Iis2dulpx<>, 6, HW::Iis2dulpxConfig>;
using As5600    = OnChannel<Chips::As5600, 6>;
using Tlv493d   = OnChannel<Chips::Tlv493d, 6, Clk<100'000>>;
using Mpr121    = OnChannel<Chips::Mpr121<>, 6>;   // the Gator
using Ina237    = OnChannel<Chips::Ina237<>, 6>;

/// Not a board: the general call on channel 6, which is how a TLV493D that has stopped
/// converting is reset without cutting its power (TlvWatch in main.cpp). Only the parts on
/// channel 6 hear it.
using ResetCh6 = OnChannel<Chips::GeneralCall, 6>;

// Channel 7, motion and the two bench displays that had to move behind the switch: the
// 128 x 32 OLED (0x3C, like the 0.96" one) and the LED driver behind the three-digit
// 7-segment display, the same part and the same glass as jbc_solder_station_hw. The driver's
// address is a template parameter (it is strapped over a wide range, so there is no default
// to fall back on), which is why it names the chip through HW:: rather than taking a Config.
using Lsm303Accel = OnChannel<Chips::Lsm303agrAccel<>, 7>;
using Lsm303Mag   = OnChannel<Chips::Lsm303agrMag<>, 7>;
// Added 2026-09-16: a TMAG5273 3D Hall sensor next to the LSM303AGR's magnetometer, so the two
// can be held against each other. Its address depends on the part's version (HWConfig.hpp);
// all four it can have are free on this channel.
using Tmag5273 = OnChannel<Chips::Tmag5273<>, 7, HW::Tmag5273Config>;
using OledWide = OnChannel<Chips::Ssd1315<HW::OledWideConfig>, 7>;
using SevenSeg = OnChannel<HW::Pca9956b, 7>;
// Added 2026-09-14: a 20 x 4 character LCD on a PCF8574T backpack (0x27, an address used nowhere
// else on the bench). It runs on 5 V and must not pull this 3.3 V channel up to it
// (doc/bench-wiring.md, section 2).
using Lcd = OnChannel<Chips::Lcd2004, 7>;

/// A part list: the devices of one bench, the switch first. src/benches/<name>.hpp is one
/// `using Sensors = Bench<...>;` and nothing else -- take a line out and the part is gone from
/// the firmware (its page, its log lines, its checks in the hardware test, its flash and RAM);
/// CMakeLists.txt picks the file (-DI2C_TESTING_BENCH=, default: the board's name).
template<typename... Ds>
using Bench = Kvasir::I2C::Bus<I2c1, Clock, Ds...>;

#ifndef I2C_TESTING_BENCH_HEADER
    #error                                                                                       \
      "I2C_TESTING_BENCH_HEADER is not defined: CMakeLists.txt sets it from -DI2C_TESTING_BENCH"
#endif
#include I2C_TESTING_BENCH_HEADER

/// Every part list declares `inline constexpr bool partialBench` beside its `Sensors`: false
/// for a list that is the whole bench, true for one that drives a subset of what is wired.
/// (Not defaulted on purpose -- a new list that leaves it out does not compile, which is a
/// better error than a hardware test that reads forty strangers as a fault.)
///
/// The part list's name, for the log: what `starting the bus` says scripts/smoke.py goes by.
inline constexpr std::string_view benchName{I2C_TESTING_BENCH_NAME};

namespace BenchDetail {
template<typename D, typename B>
inline constexpr bool in = false;
template<typename D, typename I, typename C, typename... Ds>
inline constexpr bool in<D, Kvasir::I2C::Bus<I, C, Ds...>> = (std::is_same_v<D, Ds> || ...);

/// A member that only exists where its parts are on the bench: a `T` there (it *is* one, so
/// the code that uses it reads the same), and elsewhere an empty object that takes whatever
/// the T would have been constructed from.
template<bool Here, typename T>
struct Maybe : T {
    using T::T;
};

template<typename T>
struct Maybe<false, T> {
    template<typename... Args>
        requires(!(sizeof...(Args) == 1
                   && (std::is_same_v<std::remove_cvref_t<Args>,
                                      Maybe>
                       && ...)))
    constexpr explicit(false) Maybe(Args&&...) {}
};

/// What a named reference to a part refers to where the part is not on the bench.
struct Absent {};

template<typename D, typename Bus>
using Ref = std::conditional_t<in<D, Bus>, D&, Absent>;

/// `bus.get<D>()`, or an Absent.
template<typename D,
         typename Bus>
[[nodiscard]] constexpr Ref<D,
                            Bus>
part(Bus& bus) {
    if constexpr(in<D, Bus>) {
        return bus.template get<D>();
    } else {
        return Absent{};
    }
}

/// The segment a part is on, or one past the last where it is not on the bench.
template<typename D,
         typename Bus>
[[nodiscard]] constexpr std::size_t segmentOf() {
    if constexpr(in<D, Bus>) {
        return Bus::template segmentOf<D>();
    } else {
        return Bus::segments;
    }
}
}   // namespace BenchDetail

/// Where a named part is on this bench -- `Sensors::channelOf<D>()` and `segmentOf<D>()` for
/// code that is compiled whether the part is on the list or not (the watchers of Parts.hpp);
/// where it is not: no channel (0xFF) and one past the last segment.
template<typename D>
inline constexpr std::uint8_t channelOf = [] {
    if constexpr(BenchDetail::in<D, Sensors>) {
        return Sensors::template channelOf<D>();
    } else {
        return std::uint8_t{0xFF};
    }
}();
template<typename D>
inline constexpr std::size_t segmentOf = BenchDetail::segmentOf<D, Sensors>();

/// Whether every one of these parts is on this build's bench. What main.cpp, Overview.hpp and
/// the hardware test do with a named part stands behind `if constexpr(OnBench<Part>)`.
template<typename... Ds>
inline constexpr bool onBench = (BenchDetail::in<Ds, Sensors> && ...);

#ifndef I2C_TESTING_I2C_HZ   // a probe at another clock (src/probe) does not run this Bus
static_assert(Sensors::busLoad() < 0.5,
              "the periodic traffic wants more than half the bus; raise a Period or the clock");
#endif

// Every chip description there is, so the bus scan can name what it finds.
using Catalogue = Kvasir::I2C::Catalogue<Chips::Ssd1315<>,
                                         Chips::Adxl345,
                                         Chips::Ads1015<>,
                                         Chips::Ads1115<>,
                                         Chips::Ads1219<>,
                                         Chips::Aled7709<>,
                                         Chips::Aht20,
                                         Chips::Dht20,
                                         Chips::Apds9960<>,
                                         Chips::As5600,
                                         Chips::As7341<>,
                                         Chips::At24c32,
                                         Chips::Bh1750,
                                         Chips::Bme280,
                                         Chips::Bmp180<>,
                                         Chips::Dps310<>,
                                         Chips::Ds1307,
                                         Chips::Ds3502<>,
                                         Chips::Emc2101,
                                         Chips::Hdc1080,
                                         Chips::Hmc5883l,
                                         Chips::Htu21d,
                                         Chips::Iis2dulpx<>,
                                         Chips::Ina219<>,
                                         Chips::Ina226<>,
                                         Chips::Ina228<>,
                                         Chips::Ina237<>,
                                         Chips::Ina3221<>,
                                         Chips::Lcd1602,
                                         Chips::Lcd2004,
                                         Chips::Lis3dh,
                                         Chips::Lsm303agrAccel<>,
                                         Chips::Lsm303agrMag<>,
                                         Chips::Lsm6ds3,
                                         Chips::Lsm6dso,
                                         Chips::Ltr390<>,
                                         Chips::Ltr507<>,
                                         Chips::Mcp23017,
                                         Chips::Mcp3221<>,
                                         Chips::Mcp3421,
                                         Chips::Mcp4018<>,
                                         Chips::Mcp4725<>,
                                         Chips::Mcp47a1<>,
                                         Chips::Mcp9808,
                                         Chips::Mlx90614<>,
                                         Chips::Mpr121<>,
                                         Chips::Mpu6050,
                                         Chips::Nau7802<>,
                                         Chips::Opt4048<>,
                                         Chips::Pca9685<>,
                                         HW::Pca9956b,
                                         Chips::Pcf8574,
                                         Chips::Pcf8575,
                                         Chips::Rv8803<>,
                                         Chips::SamM8q<>,
                                         Chips::Scd4x,
                                         Chips::Sgp40,
                                         Chips::Sht3x,
                                         Chips::Sht4x,
                                         Chips::Shtc3,
                                         Chips::SolderedSlider<>,
                                         Chips::SolderedRotary<>,
                                         Chips::SparkFunSoilMoisture,
                                         Chips::Tca9548a,
                                         Chips::Tcs34725,
                                         Chips::Tlv493d,
                                         Chips::Tmag5273<>,
                                         Chips::Tmp102,
                                         Chips::Tmp117,
                                         Chips::Lm75,
                                         Chips::Tsl2561,
                                         Chips::Tsl2591<>,
                                         Chips::Vcnl4040,
                                         Chips::Veml6030<>,
                                         Chips::Veml7700<>,
                                         Chips::Vl53l1x>;
