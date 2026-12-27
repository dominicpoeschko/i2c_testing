// The hardware test (doc/hwtest.md): the bench of ApplicationConfig.hpp, run once and judged.
//
// Where main.cpp shows what the parts say, this says whether the drivers are right about them:
// every part gets the engine's own verdicts (Generic.hpp), and a part with a test of its own is
// held against its data sheet through a second way to the silicon (RawAccess.hpp). One line per
// check goes out over the log, scripts/hwtest.py reads them back and turns them into an exit code.
//
//     just hwtest            # build, flash, wait for HWTEST|DONE, print the table
//
// The run: the boot scan alone on the bus, then the drivers for BringUp, then the soak with the
// chip tests one after another inside it, then the totals. After that the loop keeps the bus
// alive and says DONE again every few seconds, for a printer that attached late.
#include "ApplicationConfig.hpp"
//
#include "hwtest/RawAccess.hpp"
#include "hwtest/Report.hpp"
#include "hwtest/Runner.hpp"
#include "hwtest/Shapes.hpp"
#include "hwtest/tests/Behaviour.hpp"
#include "hwtest/tests/Clocks.hpp"
#include "hwtest/tests/Heater.hpp"
#include "hwtest/tests/Interactive.hpp"
#include "hwtest/tests/Lcd.hpp"
#include "hwtest/tests/Loopback.hpp"
#include "hwtest/tests/Pilot.hpp"
#include "hwtest/tests/Registers.hpp"
#include "hwtest/tests/SelfTest.hpp"
#include "hwtest/tests/Tlv493d.hpp"
#include "hwtest/tests/WriteBack.hpp"

#include <kvasir/StartUp/StartUp.hpp>

#ifdef HWTEST_WIRETAP
    #include "WireTap.hpp"
// i2c1 on the Feather (wiretap/README.md)
using BenchTap = WireTap::TapOn<HW::Pin::sda, HW::Pin::scl>;
#endif

#include <array>
#include <chrono>
#include <cmake_git_version/version.hpp>
#include <cstdint>
#include <kvasir/Devices/I2C/Adapters/Watch.hpp>
#include <tuple>
#include <type_traits>
#include <utility>

using namespace std::chrono_literals;

namespace {

#if HWTEST_MODE == 2
constexpr auto runMode = HwTest::Mode::interactive;
#elif HWTEST_MODE == 1
constexpr auto runMode = HwTest::Mode::loopback;
#else
constexpr auto runMode = HwTest::Mode::automatic;
#endif

using Scan    = Kvasir::I2C::BusScan<Sensors, Catalogue>;
using Raw     = HwTest::RawAccess<Sensors, Mux, SwitchSharing>;
using Context = HwTest::Context<Sensors, Raw>;

/// The motion parts one range up and back, through the driver's write group. The register values
/// are the data sheets': LSM6DSO CTRL1_XL = ODR 104 Hz (0100b) | FS_XL, where FS_XL 01b is 16 g --
/// not the next range up, which is what makes it the code to test (lsm6dso.md:2822..2827: 00 2 g,
/// 01 16 g, 10 4 g, 11 8 g); MPU-6050 ACCEL_CONFIG AFS_SEL 1 (bit 3) is 4 g, 8192 LSB/g
/// (MPU6050_RegMap.md, register 28).
using Lsm6dsoRange
  = HwTest::RangeTest<Lsm6dso, Chips::Lsm6dso::AccelConfig, std::uint8_t{0x40}, std::uint8_t{0x44}>;
using Mpu6050Range
  = HwTest::RangeTest<Mpu6050, Chips::Mpu6050::AccelConfig, std::uint8_t{0x00}, std::uint8_t{0x08}>;

/// LSM303AGR CTRL_REG4_A FS and IIS2DULPX CTRL5 FS[1:0]: 00 2 g, 01 4 g, 10 8 g, 11 16 g
/// (LSM303AGR.md:523..532, IIS2DULPX.md:1762, :1814). 8 g on both: two steps, so a table that is
/// off by one entry does not pass by luck.
using Lsm303Range    = HwTest::RangeTest<Lsm303Accel,
                                         Lsm303Accel::Chip::Range,
                                         Lsm303Accel::Chip::Range::initial,
                                         Chips::Lsm303agrDetail::AccelRange::g8>;
using Iis2dulpxRange = HwTest::RangeTest<Iis2dulpx,
                                         Iis2dulpx::Chip::Config,
                                         Iis2dulpx::Chip::Config::initial,
                                         static_cast<std::uint8_t>(
                                           (Iis2dulpx::Chip::Config::initial & 0xFCU) | 0x02U)>;

/// The light sensors at another gain and back. LTR390 ALS_UVS_GAIN 000b is gain range 1 (the bench
/// runs the default, 3: LTR390.md:440..441); TSL2591 AGAIN is CONFIG 5:4, 01 medium (25x, the
/// bench's) and 10 high (428x) (TSL2591.md:181, :395..398) -- high and not low, which counts once
/// per 4 lx; at 428x over 100 ms the converter's 37888 counts full scale (TSL2591.md:402) is
/// some 350 lx, so not above 200 lx; VEML6030 ALS_GAIN is ALS_CONF
/// 12:11, 10b 1/8 (the bench's) and 11b 1/4 (VEML6030.md:355), so bit 11 switches between them.
using Ltr390Gain
  = HwTest::GainTest<Ltr390, Ltr390::Chip::GainSetting, Chips::Ltr390Detail::Gain::x1>;
using Tsl2591Gain = HwTest::GainTest<Tsl2591,
                                     Tsl2591::Chip::Configuration,
                                     static_cast<std::uint8_t>(
                                       (Tsl2591::Chip::Configuration::initial & ~0x30U) | 0x20U),
                                     200>;
using Veml6030Gain
  = HwTest::GainTest<Veml6030,
                     Veml6030::Chip::Config,
                     static_cast<std::uint16_t>(Veml6030::Chip::Config::initial ^ 0x0800U)>;

/// OPT4048 RANGE (configuration 13:10): Ch automatic, which the bench runs; 3 is the fixed 18 klux
/// full scale (OPT4048.md:1314). The result carries its exponent, so the lux must not care.
using Opt4048Gain = HwTest::GainTest<Opt4048,
                                     Opt4048::Chip::Config,
                                     static_cast<std::uint16_t>(
                                       (Opt4048::Chip::Config::initial & ~0x3C00U) | (3U << 10U))>;

/// Register checks for parts whose descriptions name none (tests/Registers.hpp `Extra`), held
/// to the same rule: from the data sheet, with the line.
///
/// NAU7802 (NAU7802.md): REG0x1F 3:0 "Chip Revision ID 1 1 1 1" (:1222..1227); PU_CTRL 0x00 after
/// a bring-up is PUR (3, read only: power up ready), PUA (2) and PUD (1) set and RR (0) clear
/// (:962..); REG0x15 5:4 REG_CHPS 11 "turned off", which the application note's step 4b asks
/// for (:1126..).
struct Nau7802Registers {
    // [[maybe_unused]]: a part list without the part has no test that reads them
    [[maybe_unused]] static constexpr std::array checks{
      Kvasir::Engine::RegisterCheck{   "revision", 0x1F, 1, true, 0x0F, 0x0F},
      Kvasir::Engine::RegisterCheck{    "pu-ctrl", 0x00, 1, true, 0x0F, 0x0E},
      Kvasir::Engine::RegisterCheck{"chopper-off", 0x15, 1, true, 0x30, 0x30},
    };
};

/// CY8CMBR3102: FAMILY_ID 0x8F is 0x9A, DEVICE_ID 0x90 (16 bit, little endian) 2561. The Registers
/// TRM is not in ~/datasheeds (CY8CMBR3102.md:161 only points to it): these are Cypress's own
/// host API, ~/datasheeds/drivers/CY8CMBR3102/.../API/CY8CMBR3xxx_Registers.h:185..186 and
/// CY8CMBR3xxx_Device.h:78, :96, and SparkFun's library agrees (sfDevCY8CMBR3.h:50..51).
struct SoilRegisters {
    // [[maybe_unused]]: a part list without the part has no test that reads them
    [[maybe_unused]] static constexpr std::array checks{
      Kvasir::Engine::RegisterCheck{"family-id", 0x8F, 1,  true,   0xFF, 0x9A},
      Kvasir::Engine::RegisterCheck{"device-id", 0x90, 2, false, 0xFFFF, 2561},
    };
};

/// RV-8803 (RV8803.md register table :419..420, :468): Control 0Fh bit 0 RESET clear -- the clock
/// is not held stopped -- and Offset 2Ch 5:0 at HW::RtcOffsetSteps, which the bench writes at every
/// start since the day the part's backup supply had kept a 28 there (bench-wiring.md section 8).
struct RtcRegisters {
    // [[maybe_unused]]: a part list without the part has no test that reads them
    [[maybe_unused]] static constexpr std::array checks{
      Kvasir::Engine::RegisterCheck{"not-stopped",0x0F, 1,                  true, 0x01,         0x00                                      },
      Kvasir::Engine::RegisterCheck{     "offset",
                                    0x2C, 1,
                                    true, 0x3F,
                                    static_cast<std::uint8_t>(HW::rtcOffsetSteps) & 0x3FU},
    };
};

/// The chip tests, run in this order, one at a time: they share the one RawAccess. The heaters
/// first: what they warmed has the rest of the run to cool before the thermometers are compared.
/// A chip test and the parts it needs: it runs where the part list (src/benches/) has them all.
template<typename Test, typename... Needs>
struct On {
    using type                 = Test;
    static constexpr bool here = onBench<Needs...>;
};

/// The tests of a list whose parts are on this bench, as the tuple the Runner walks.
template<typename... Ons>
using Select = decltype(std::tuple_cat(
  std::declval<std::conditional_t<Ons::here, std::tuple<typename Ons::type>, std::tuple<>>>()...));

using Tests = Select<
  On<HwTest::Sht3xHeaterTest<Sht31>, Sht31>,
  On<HwTest::Sht4xHeatedTest<Sht41>, Sht41>,
  On<HwTest::Sht4xHeatedTest<Sht45>, Sht45>,
  On<HwTest::Htu21dHeaterTest<Htu21d, Raw>, Htu21d>,
  On<HwTest::Tmp117Test<Tmp117, Raw>, Tmp117>,
  On<HwTest::Lsm6dsoTest<Lsm6dso, Raw>, Lsm6dso>,
  On<HwTest::EepromTest<Eeprom, Raw>, Eeprom>,
  On<HwTest::Tlv493dTest<Tlv493d, Raw>, Tlv493d>,
  On<HwTest::RegistersTest<Tmp119, Raw>, Tmp119>,
  On<HwTest::RegistersTest<Mcp9808, Raw>, Mcp9808>,
  On<HwTest::RegistersTest<Dps310, Raw>, Dps310>,
  On<HwTest::RegistersTest<Mpu6050, Raw>, Mpu6050>,
  On<HwTest::RegistersTest<Iis2dulpx, Raw>, Iis2dulpx>,
  On<HwTest::RegistersTest<Lsm303Accel, Raw>, Lsm303Accel>,
  On<HwTest::RegistersTest<Lsm303Mag, Raw>, Lsm303Mag>,
  On<HwTest::RegistersTest<Ina228, Raw>, Ina228>,
  On<HwTest::RegistersTest<Ina237, Raw>, Ina237>,
  On<HwTest::RegistersTest<Ina3221, Raw>, Ina3221>,
  On<HwTest::RegistersTest<Tsl2591, Raw>, Tsl2591>,
  On<HwTest::RegistersTest<Apds9960, Raw>, Apds9960>,
  On<HwTest::RegistersTest<Ltr390, Raw>, Ltr390>,
  On<HwTest::RegistersTest<Ltr507, Raw>, Ltr507>,
  On<HwTest::RegistersTest<As7341, Raw>, As7341>,
  On<HwTest::RegistersTest<Opt4048, Raw>, Opt4048>,
  On<HwTest::RegistersTest<Vl53l1x, Raw>, Vl53l1x>,
  On<HwTest::RegistersTest<Veml6030, Raw>, Veml6030>,
  On<HwTest::RegistersTest<Expander, Raw>, Expander>,
  On<HwTest::RegistersTest<Ina219, Raw>, Ina219>,
  On<HwTest::RegistersTest<Ads1115, Raw>, Ads1115>,
  On<HwTest::RegistersTest<Ads1015, Raw>, Ads1015>,
  On<HwTest::RegistersTest<Mpr121, Raw>, Mpr121>,
  On<HwTest::WriteBackTest<Ds3502, Raw, Chips::Ds3502<>::Wiper, HwTest::Ds3502ReadBack>, Ds3502>,
  On<HwTest::WriteBackTest<Mcp4018, Raw, Chips::Mcp4018<>::Tap, HwTest::Mcp4018ReadBack>, Mcp4018>,
  On<HwTest::WriteBackTest<Mcp47a1, Raw, Chips::Mcp47a1<>::Level, HwTest::Mcp47a1ReadBack>,
     Mcp47a1>,
  On<Lsm6dsoRange, Lsm6dso>,
  On<Mpu6050Range, Mpu6050>,
  On<HwTest::ExpanderTest<Expander>, Expander>,
  On<HwTest::ThermAlertTest<Tmp117>, Tmp117>,
  On<HwTest::ThermAlertTest<Tmp119>, Tmp119>,
  On<HwTest::Mcp9808AlertTest<Mcp9808>, Mcp9808>,
  On<Lsm303Range, Lsm303Accel>,
  On<Iis2dulpxRange, Iis2dulpx>,
  On<Ltr390Gain, Ltr390>,
  On<Tsl2591Gain, Tsl2591>,
  On<Veml6030Gain, Veml6030>,
  On<HwTest::RegisterSelfTest<Lsm303Accel, Raw, HwTest::Lsm303agrSelfTest>, Lsm303Accel>,
  On<HwTest::Mpu6050SelfTest<Mpu6050, Raw>, Mpu6050>,
  On<HwTest::Mpu6050GyroSelfTest<Mpu6050, Raw>, Mpu6050>,
  On<HwTest::Iis2dulpxSelfTest<Iis2dulpx, Raw, true>, Iis2dulpx>,
  On<HwTest::Iis2dulpxSelfTest<Iis2dulpx, Raw, false>, Iis2dulpx>,
  On<Opt4048Gain, Opt4048>,
  On<HwTest::As5600Test<As5600, Raw>, As5600>,
  On<HwTest::RegistersTest<SevenSeg, Raw>, SevenSeg>,
  On<HwTest::Pca9956bTest<SevenSeg, Raw>, SevenSeg>,
  On<HwTest::LcdTest<Lcd, Raw>, Lcd>,
  On<HwTest::LcdTest<Lcd1602, Raw>, Lcd1602>,
  On<HwTest::RegistersTest<Tmag5273, Raw>, Tmag5273>,
  On<HwTest::RegistersTest<Scale, Raw, Nau7802Registers>, Scale>,
  On<HwTest::RegistersTest<Soil, Raw, SoilRegisters>, Soil>,
  On<HwTest::RegistersTest<Rtc, Raw, RtcRegisters>, Rtc>,
  On<HwTest::UbxStreamTest<Gnss>, Gnss>,
  On<HwTest::RtcTicksTest<Rtc>, Rtc>,
  // loopback mode: the wires of Wiring.hpp
  On<HwTest::CodeToVoltLoop<Mcp47a1,
                            Chips::Mcp47a1<>::Level,
                            64,
                            Ads1115,
                            HwTest::Wiring::dacToAds1115Input,
                            std::array<std::uint8_t, 3>{8, 20, 36}>,
     Mcp47a1,
     Ads1115>,
  On<HwTest::CodeToVoltLoop<Ds3502,
                            Chips::Ds3502<>::Wiper,
                            127,
                            Ads1015,
                            HwTest::Wiring::ds3502ToAds1015Input,
                            std::array<std::uint8_t, 3>{16, 40, 70}>,
     Ds3502,
     Ads1015>,
  On<HwTest::CodeToVoltLoop<Mcp4018,
                            Chips::Mcp4018<>::Tap,
                            127,
                            Ads1115,
                            HwTest::Wiring::mcp4018ToAds1115Input,
                            std::array<std::uint8_t, 3>{16, 40, 70}>,
     Mcp4018,
     Ads1115>,
  On<HwTest::ExpanderLoop<Expander, HwTest::Wiring::expanderFrom, HwTest::Wiring::expanderTo>,
     Expander>,
  // interactive mode: somebody at the bench
  On<HwTest::ReactionTest<Mpr121, HwTest::TouchPad<Mpr121>>, Mpr121>,
  On<HwTest::ReactionTest<Bh1750, HwTest::CoverLight<Bh1750>>, Bh1750>,
  On<HwTest::ReactionTest<Veml6030, HwTest::CoverLight<Veml6030>>, Veml6030>,
  On<HwTest::ReactionTest<Tsl2591, HwTest::CoverLight<Tsl2591>>, Tsl2591>,
  On<HwTest::ReactionTest<Ltr390, HwTest::CoverLight<Ltr390>>, Ltr390>,
  On<HwTest::ReactionTest<Opt4048, HwTest::CoverLight<Opt4048>>, Opt4048>,
  On<HwTest::ReactionTest<Vl53l1x, HwTest::HandOverRange<Vl53l1x>>, Vl53l1x>,
  On<HwTest::ReactionTest<Rotary, HwTest::TurnKnob<Rotary>>, Rotary>,
  On<HwTest::ReactionTest<Slider, HwTest::MoveSlider<Slider>>, Slider>,
  On<HwTest::ReactionTest<Lsm6dso, HwTest::TurnOver<Lsm6dso>>, Lsm6dso>,
  On<HwTest::ReactionTest<Mpu6050, HwTest::TurnOver<Mpu6050>>, Mpu6050>,
  On<HwTest::ReadDisplayTest<Lcd, Mpr121>, Lcd, Mpr121>,
  On<HwTest::ReadDisplayTest<Lcd1602, Mpr121>, Lcd1602, Mpr121>>;

/// What this bench's parts are owed on top of the engine, as in main.cpp.
template<typename Bus>
struct BenchHooksOf {
    static constexpr bool hasTlv = BenchDetail::in<Tlv493d, Bus> && BenchDetail::in<ResetCh6, Bus>;

    // The TLV493D-A1B6 can stop converting and go on answering (user manual 5.6), and the way out
    // is a general call on its channel. Without it the test would judge the part's hang-up, not
    // the driver.
    BenchDetail::Maybe<hasTlv, Kvasir::I2C::StallWatch<Tlv493d, Chips::Tlv493d::Field>> tlvStall{
      1s,
      10s};
    // And, as in main.cpp, the way back from its other address: two seconds without an answer,
    // then a general call 0xFF on channel 6. Tlv493dHealTest sends it there on purpose.
    BenchDetail::Maybe<hasTlv, Kvasir::I2C::AbsentWatch<Tlv493d>> tlvLost{2s, 10s};

    // Answers in the boot scan that are no part of the Bus and no stranger either. The PCA9956B's
    // LED All Call address E0h and its Sub Call address EEh (PCA9956B.md 7.1.2, 7.1.3: All Call is
    // enabled at power-up) on channel 7, until its driver has switched them off -- so after a
    // power cycle, not after a flash. The TSL2591 on channel 0 answers at 0x28 beside its 0x29:
    // seen in every scan of this bench since 2026-09-14 (doc/bench-wiring.md section 5), not in
    // its data sheet, which names 0x29 only (TSL2591.md:86). A part that is not on this build's
    // list has no segment (SegmentOf: one past the last), so its line matches nothing.
    /// This build drives a subset of what is wired (BenchParts.hpp): the rest of the bench
    /// answers in the boot scan and is not this firmware's business.
    static constexpr bool partialBench = ::partialBench;

    static constexpr std::array knownOthers{
      HwTest::KnownOther{ segmentOf<Tsl2591>, 0x28},
      HwTest::KnownOther{segmentOf<SevenSeg>, 0x70},
      HwTest::KnownOther{segmentOf<SevenSeg>, 0x77},
    };

#ifdef HWTEST_WIRETAP
    bool              tapFrozen{};
    bool              tapDumped{};
    Clock::time_point tapDumpAt{};
#endif

    void start(Bus& bus) {
#ifdef HWTEST_WIRETAP
        static_cast<void>(BenchTap::start());
#endif
        // A write-only part with no Initial sends nothing by itself, and would never be seen to
        // answer: mid-scale is where the DAC powers up.
        if constexpr(BenchDetail::in<Mcp47a1, Bus>) {
            bus.template get<Mcp47a1>().template set<Chips::Mcp47a1<>::Level>(32);
        }
        // As in main.cpp: the TMAG5273 at the bench's rate, not 250 reads a second that every
        // other part of channel 7 -- and the chip tests' raw reads -- wait behind.
        if constexpr(BenchDetail::in<Tmag5273, Bus>) {
            bus.template get<Tmag5273>().template period<Tmag5273::Chip::Field>(HW::tmag5273Period);
        }
        // As in main.cpp: the RV-8803's offset is the bench's, whatever the part had kept.
        if constexpr(BenchDetail::in<Rtc, Bus>) {
            static_cast<void>(
              bus.template get<Rtc>().template set<Chips::Rv8803<>::Offset>(HW::rtcOffsetSteps));
        }
    }

    void turn(Bus&                               bus,
              [[maybe_unused]] Clock::time_point now) {
#ifdef HWTEST_WIRETAP
        // cmake -DHWTEST_WIRETAP=ON: core 1 records every edge of SDA and SCL from reset on
        // (wiretap/WireTap.hpp), frozen at the first stuck SDA and logged as TAP| lines 15 s later,
        // for wiretap/wiretap_decode.py. It costs the soak half a second: a diagnosis, not a run
        // to judge.
        if(!tapFrozen && I2c1::Recovery::idleStuck() != 0) {
            BenchTap::freeze();
            tapFrozen = true;
            tapDumpAt = now + 15s;
        }
        if(tapFrozen && !tapDumped && now >= tapDumpAt) {
            tapDumped = true;
            BenchTap::dump<Clock>(15600, static_cast<std::uint32_t>(HW::clockSpeedValue), [&] {
                I2c1::turn();
                bus.turn();
            });
        }
#endif
        if constexpr(hasTlv) {
            if(tlvStall.turn(bus.template get<Tlv493d>(), now)) {
                UC_LOG_W("TLV493D: no new frame for {}, general call on channel 6, reset #{}",
                         std::chrono::duration_cast<std::chrono::milliseconds>(tlvStall.stalled()),
                         tlvStall.stalls());
                bus.template get<ResetCh6>().template set<Chips::GeneralCall::Command>(0xFF);
            }
            if(tlvLost.turn(bus.template get<Tlv493d>(), now)) {
                UC_LOG_W(
                  "TLV493D: not answering at {:#04x} for 2 s, general call 0xFF on channel 6 ({})",
                  Tlv493d::address,
                  tlvLost.count());
                bus.template get<ResetCh6>().template set<Chips::GeneralCall::Command>(0xFF);
            }
        }
    }
};

using BenchHooks = BenchHooksOf<Sensors>;

/// Run behind the soak's verdicts: tests that break something on purpose.
using AfterTests = Select<On<HwTest::Tlv493dHealTest<Tlv493d, Raw>, Tlv493d, ResetCh6>>;

using App = HwTest::Runner<Sensors,
                           Mux,
                           SwitchSharing,
                           Catalogue,
                           Tests,
                           I2c1,
                           Runtime::StackProtector,
                           Startup,
                           runMode,
                           BenchHooks,
                           AfterTests>;

}   // namespace

#ifdef HWTEST_SUITES   // the Kvasir::Test image of the same run, one test per check: its main is there
    #include "hwtest/suites/Suites.hpp"
#else
int main() {
    App app{};
    app.run();
}
#endif

template struct Kvasir::Startup::Start<Startup>;
