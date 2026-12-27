#pragma once
// The bench as it is wired (doc/bench-wiring.md): addresses, straps and settings of the parts.
// Nothing here depends on the board; HWConfig.hpp includes it after the chip headers.

#include <array>
#include <chrono>
#include <cstdint>
#include <kvasir/Devices/Engine/DeviceConfig.hpp>
#include <kvasir/Devices/I2C/chips/Hd44780Pcf8574.hpp>
#include <kvasir/Devices/I2C/chips/Nau7802.hpp>
#include <kvasir/Devices/I2C/chips/Pca9956b.hpp>
#include <kvasir/Devices/I2C/chips/Ssd1306.hpp>
#include <kvasir/Devices/Quantities.hpp>

namespace HW {
/// TI TCA9548A 8-channel I2C switch on Soldered's breakout, jumper A0 closed: 0x71. Not the
/// part's 0x70, because an open channel is electrically part of the bus the switch sits on:
/// the SHTC3 behind channel 2 is fixed at 0x70, and the PCA9956B behind channel 7 answers
/// there too (All Call). doc/bench-wiring.md has the whole address map.
struct MuxConfig {
    static constexpr std::uint8_t address = 0x71;
};

/// ST IIS2DULPX on Soldered's breakout: SA0 is tied high and there is no jumper for it, so
/// 0x19 rather than the description's 0x18.
struct Iis2dulpxConfig {
    static constexpr std::uint8_t address = 0x19;
};

/// ST LSM6DSO on Soldered's breakout, JP5 open: 0x6B rather than the
/// description's 0x6A (SA0 low).
struct Lsm6dsoConfig {
    static constexpr std::uint8_t address = 0x6B;
};

/// The 0.91" 128 x 32 module ("HMD0.91a" on the glass). SSD1306 or its SSD1315 clone;
/// SA0 low, so 0x3C.
struct OledWideConfig : Kvasir::I2C::Chips::Ssd1306Detail::PanelDefaults {
    static constexpr int          width        = 128;
    static constexpr int          height       = 32;
    static constexpr std::uint8_t address      = 0x3C;
    static constexpr int          columnOffset = 0;
    static constexpr auto         flipX        = Kvasir::I2C::Chips::Ssd1306Detail::Mirror::none;
    static constexpr auto         flipY        = Kvasir::I2C::Chips::Ssd1306Detail::Mirror::none;
};

/// Soldered easyC rotary encoder, 0x30 (the default, like the slider on channel 3). The board
/// is the knob: turning it pushes the board about, and on this bench that has cost it its cable
/// contact for moments at a time (2026-09-14: it and the Vibra Sense 2 behind it NAKed together,
/// in the same instant, while the other three parts on the channel went on answering). With the
/// engine's defaults three NAKs parked it and the probe backoff (1 s doubling to 30 s) then kept
/// it out for minutes, so the knob seemed dead long after the contact was back. Here a glitch
/// has to last ten reads -- 200 ms at the description's 20 ms period -- to park it, and a
/// parked knob is probed every second.
struct RotaryConfig {
    static constexpr std::uint8_t address          = 0x30;
    static constexpr std::uint8_t absentAfterNaks  = 10;
    static constexpr auto         probeInterval    = std::chrono::seconds{1};
    static constexpr auto         probeIntervalMax = std::chrono::seconds{1};
};

/// ROHM BH1750FVI on the STEMMA QT chain. Found at 0x23 (ADDR low) by the scan, 2026-09-04.
struct Bh1750Config {
    static constexpr std::uint8_t address = 0x23;
};

/// Vishay VEML6030. Found at 0x48 -- ADDR pulled high on this breakout -- by the scan,
/// 2026-09-04. Gain 1/8 and 100 ms (the driver's defaults): 0.46 lx/count, range ~30 klx.
struct Veml6030Config {
    static constexpr std::uint8_t address = 0x48;
};

/// onsemi CAT24C512: 512 kbit (65536 bytes) of EEPROM with a 128-byte page, A2..A0 low, so
/// 0x50. Added to the chain 2026-09-09. main.cpp keeps a log book in the last page
/// (0xFF80): a signature, a boot counter and a pattern, written once per boot and read
/// back, which is the only way to know a memory works.
struct EepromConfig {
    static constexpr std::uint8_t address = 0x50;
};

/// Microchip MCP23017 16-bit port expander, A2..A0 low, so 0x20. Added to the chain
/// 2026-09-09. Nothing is wired to its pins here, so all sixteen are left as inputs (the
/// part's reset state) with the internal pull-ups on: a floating input then reads 1 and a
/// pin pulled to ground reads 0, which is a probe wire and a working demonstration.
struct Mcp23017Config {
    static constexpr std::uint8_t address = 0x20;
};

/// NXP PCA9956B 24-channel constant-current LED driver, strapped to 0x3F, with the 2.2 k
/// external resistor and the three-digit 7-segment display of jbc_solder_station_hw hanging
/// off it: eight channels a digit, seven segments and a decimal point. Added to the chain
/// 2026-09-09. Both numbers are the board's, not the part's defaults -- the address is
/// strapped over a wide range and the current per segment is set against Rext.
///
/// It answers at **three** addresses, which is why the scan finds two devices that nothing
/// here drives: 0x3F is the strapped one, 0x70 is the LED All Call address (ALLCALLADR
/// defaults to 0xE0) and 0x77 is subaddress 1 (SUBADR1 defaults to 0xEE, and unlike
/// SUBADR2/3 it is enabled at power-up). Both are the same part answering, not a TCA9548A
/// and not a BME280 -- the catalogue can only go by the address, so it offers those names.
/// Data sheet rev 1.2, sections 7.1.2 and 7.1.3.
///
/// The diagnostics variant: MODE2's ERROR flag has been set on this bench since bring-up
/// (2026-09-14), and the EFLAGn registers it reads beside it say which outputs it is about.
using Pca9956b = Kvasir::I2C::Chips::Pca9956bDiagnostics<0x3F, Kvasir::Units::ohm(2200)>;

/// The RV-8803's aging offset in steps of 0.238 ppm (OFFSET, 2Ch): 0, the clock is not calibrated
/// yet (doc/bench-wiring.md section 4). Written at every bring-up and not left to the part: its
/// registers live on the board's backup supply, and after the stray traffic of 2026-09-19 it
/// held 28 -- 6.7 ppm nobody had measured.
inline constexpr std::int8_t rtcOffsetSteps = 0;

/// What the 7-segment display and the two character LCDs may draw, which on this bench is little:
/// the whole of it hangs on the Feather's 3.3 V regulator and USB 5 V, and the two LCDs flickered
/// on it (2026-09-19).
///
/// `SegmentCurrent` and `SegmentPwm` are the PCA9956B's IREF (against the board's 2.2 k) and
/// PWM for every lit segment: 1 mA at 96/256 is about 0.4 mA on average, a thirteenth of the
/// 5 mA at full PWM the JBC board runs the same glass at -- dim, and readable indoors.
/// `LcdBacklight` goes into every byte the LCD drivers send (the PCF8574's P3 is the backlight
/// transistor, Hd44780Pcf8574.hpp). It was off for an evening (2026-09-19) and is on again: this
/// is the one line to change.
inline constexpr Kvasir::Units::MilliAmp segmentCurrent = Kvasir::Units::milliAmp(1);
inline constexpr std::uint8_t            segmentPwm     = 96;
inline constexpr auto lcdBacklight = Kvasir::I2C::Chips::Hd44780Detail::Backlight::on;

/// The ~15 x 15 mm module (PCB "NFP1315-09A": an SSD1315). Its back prints two 8-bit
/// addresses with a solder jumper; **as delivered it answered at 0x3C like the 128 x 32 one**
/// (2026-09-04: both showed the same frame, the scan saw nothing at 0x3D); the jumper was
/// moved and it is 0x3D now.
///
/// Geometry measured 2026-09-04: a numbered ruler over the whole 128 x 64 RAM showed the
/// row lines 0..40 and only the top of the "48" label (48 rows) and the column labels up
/// to 80 but not 96 (last column 95); a photo of a frame drawn 96 wide then showed the
/// left side cut off and a 4:3 active area. So: the standard 0.66" **64 x 48** panel, its
/// 64 segments on RAM columns 32..95.
struct OledSmallConfig : Kvasir::I2C::Chips::Ssd1306Detail::PanelDefaults {
    static constexpr int          width        = 64;
    static constexpr int          height       = 48;
    static constexpr std::uint8_t address      = 0x3D;
    static constexpr int          columnOffset = 32;
    static constexpr std::uint8_t comPins      = 0x12;
    static constexpr auto         flipX        = Kvasir::I2C::Chips::Ssd1306Detail::Mirror::none;
    static constexpr auto         flipY        = Kvasir::I2C::Chips::Ssd1306Detail::Mirror::none;
};

/// SparkFun TMAG5273 3D Hall-effect board (SEN-23880) on channel 7. SparkFun's documents
/// disagree on its address -- the hookup guide says 0x35 (the A version), the library 0x22 (the
/// B version) -- and the part's factory address is its version letter (A 0x35, B 0x22, C 0x78,
/// D 0x44; chips/Tmag5273.hpp). 0x22 until the boot scan has said otherwise: if the scan names
/// the part at another address, this is the line to change, or the Device looks where nothing
/// answers and stays absent. (A C version at 0x78 would not show in the scan at all: 0x78..0x7F
/// are reserved and never probed.)
struct Tmag5273Config : Kvasir::Engine::At<0x22> {};

/// The SAM-M8Q shares channel 0 with three parts that take its acknowledge for a START and the
/// byte behind it for an address (TSL2591, APDS-9960, LTR-507ALS; kvasir_devices
/// chips/SamM8q.hpp `NavPvtRate`, doc/bench-wiring.md section 8): the short UBX-CFG-MSG ends in
/// 0x51, "0x28, read", the TSL2591's second address -- one stuck SDA in every boot until
/// 2026-09-19. The six-port form of the frame holds no such byte; ApplicationConfig.hpp checks
/// all three bring-up frames against all three parts.
struct GnssTiming {
    static constexpr bool messageRatePerPort = true;
};

/// How often the TMAG5273 is read. Its description reads at the conversion time of 32x
/// averaging over three axes, 4 ms: 250 reads a second, each a turn at the switch that the rest
/// of channel 7 and the fast parts on channel 6 would wait behind. A bench magnetometer next to
/// the LSM303AGR's does not need more than 20.
constexpr auto tmag5273Period = std::chrono::milliseconds{50};

/// Nuvoton NAU7802 on the SparkFun Qwiic Scale (SEN-15242), 0x2A, channel 5: the LDO at 3.3 V
/// as AVDD and reference, gain 128 on channel 1, and 10 conversions a second rather than the
/// description's 80 -- nothing weighs anything on this bench yet, and every read is a turn at
/// the switch. PGA_CAP_EN stays on (the description's default): the board carries the capacitor
/// across channel 2's inputs.
using Nau7802 = Kvasir::I2C::Chips::Nau7802<Kvasir::I2C::Chips::Nau7802Detail::Ldo::v3p3,
                                            Kvasir::I2C::Chips::Nau7802Detail::Gain::x128,
                                            Kvasir::I2C::Chips::Nau7802Detail::Rate::sps10>;

/// The SparkFun Qwiic Soil Moisture Sensor (SEN-30480): the raw counts of its plate that read as
/// 0 % and 100 % (Cy8cmbr3102::Sample::moisture). **Not measured yet** -- placeholders, to be
/// replaced by the plate's raw count in dry air (or dry soil) and in water (or saturated soil),
/// read off its page or its log line on this bench. A capacitive plate reads more counts wet
/// than dry, so Wet is the larger.
struct SoilMoisture {
    static constexpr std::uint16_t dry = 1000;
    static constexpr std::uint16_t wet = 3000;
};

/// MikroE Vibra Sense 2 Click (MIKROE-4355): a TE LDT0-028K piezo film, an MCP6282 front end
/// and an MCP3221A5 at 0x4D. Its VCC SEL jumper must be on **3V3** here: it powers the ADC,
/// whose reference is its supply, and the click's I2C pull-ups, which must not go to 5 V on a
/// 3.3 V bus.
struct VibraSense2 {
    static constexpr Kvasir::Units::MilliVolt supply = Kvasir::Units::milliVolt(3300);

    /// MikroE's vibrasense2_vibration_level(): the highest code of levels 0..5 ("no vibration",
    /// "marginal", "slight", "enhanced", "moderate", "high"); above the last is 6, "severe".
    /// Their thresholds, not a calibration: the film at rest reads ~470 on their board.
    static constexpr std::array<std::uint16_t, 6> levelTop{468, 472, 725, 1450, 2175, 3625};

    [[nodiscard]] static constexpr unsigned level(std::uint16_t code) {
        unsigned n = 0;
        while(n < levelTop.size() && code > levelTop[n]) { ++n; }
        return n;
    }
};

}   // namespace HW
