#pragma once
// Adafruit ItsyBitsy M0 Express (ATSAMD21G18A: 256 KB flash, 32 KB RAM, no crystal).
// -DI2C_TESTING_BOARD=itsybitsy, chip_atsamd21 with KVASIR_ATSAMD21_MPU=ATSAMD21G18A, J-Link
// "EDU". usb_playground/README.md "The SAM D21 board" has its bootloader protection story.
//
// The header pins marked SDA and SCL are PA22 and PA23 (Adafruit's ArduinoCore-samd,
// variants/itsybitsy_m0/variant.cpp: "SDA: SERCOM3/PAD[0]", "SCL: SERCOM3/PAD[1]"), which the
// data sheet's multiplexing table agrees with (DS40001882, table 7-1: PA22 SERCOM3/PAD[0],
// PA23 SERCOM3/PAD[1], function C) - and PAD[0] is SDA, PAD[1] SCL in I2C mode (28.4 "Signal
// Description"). The board has no I2C pull-ups: the switch's breakout brings them. D13, the red LED,
// is PA17; the DotStar (PA00 clock, PA01 data) is not driven.
#define I2C_TESTING_CHIP_SAM 1

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace HW::Board {
static constexpr std::string_view name{"itsybitsy"};
static constexpr auto             clockHz = 48'000'000;

static constexpr int              ledPort     = 0;   // PA17
static constexpr int              ledPin      = 17;
static constexpr int              i2cInstance = 3;   // SERCOM3
static constexpr int              sdaPort     = 0;   // PA22
static constexpr int              sdaPin      = 22;
static constexpr int              sclPort     = 0;   // PA23
static constexpr int              sclPin      = 23;
static constexpr std::string_view i2cWhere{"SERCOM3 on PA22 (SDA) / PA23 (SCL)"};
/// Slots of the I2C driver's queue, 40 bytes each: one per device of the part list
/// (src/benches/) and one for the bus scan's probe.
static constexpr std::size_t i2cQueueDepth = 16;
/// The tripwire for main.cpp's App, which lives on main()'s stack (CMakeLists.txt sizes it).
static constexpr std::size_t appBytes = 8192;
}   // namespace HW::Board
