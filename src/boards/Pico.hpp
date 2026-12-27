#pragma once
// Raspberry Pi Pico (RP2040). -DI2C_TESTING_BOARD=pico, chip_rp2040.
// The bus is on the same two GPIOs as the Feather's STEMMA QT - GP2/GP3 are I2C1 SDA/SCL on
// the RP2040 too (pins 4 and 5 of the board) - so the bench's cable needs SDA, SCL, 3V3 (pin
// 36) and GND and nothing in the firmware differs. The Pico has no pull-ups of its own: the
// switch's breakout brings them.
#include <chip/rp_common/PinConfig.hpp>

// Kvasir::Chip::part: from the chip package (chip_rp2040, KVASIR_CHIP_RP2040)

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace HW::Board {
static constexpr std::string_view name{"pico"};
static constexpr auto             clockHz    = 125'000'000;
static constexpr auto             crystalHz  = 12'000'000;
static constexpr std::uint32_t    flashBytes = 2U * 1024U * 1024U;

static constexpr int              ledPin      = 25;
static constexpr int              i2cInstance = 1;
static constexpr int              sdaPin      = 2;
static constexpr int              sclPin      = 3;
static constexpr std::string_view i2cWhere{"i2c1 on GP2 (SDA, pin 4) / GP3 (SCL, pin 5)"};
static constexpr int              neoPixelPin = -1;
/// Slots of the I2C driver's queue, 40 bytes each: one per device of the part list
/// (src/benches/) and one for the bus scan's probe.
static constexpr std::size_t i2cQueueDepth = 64;
/// The tripwire for main.cpp's App, which lives on main()'s stack (CMakeLists.txt sizes it).
static constexpr std::size_t appBytes = 32768;
}   // namespace HW::Board
