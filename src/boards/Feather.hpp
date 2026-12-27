#pragma once
// Adafruit Feather RP2350 with HSTX (learn.adafruit.com/adafruit-feather-rp2350/pinouts), the
// board the bench was built on. -DI2C_TESTING_BOARD=feather, chip_rp2350, J-Link "Base Black".
#include <chip/rp_common/PinConfig.hpp>

// Kvasir::Chip::part: from the chip package (chip_rp2350, KVASIR_RP2350_MPU=RP2350A, the default)

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace HW::Board {
static constexpr std::string_view name{"feather"};
static constexpr auto             clockHz   = 200'000'000;
static constexpr auto             crystalHz = 12'000'000;
/// The flash chip, for the boot record's sector (Platform.hpp): the linker's region is 4 MB.
static constexpr std::uint32_t flashBytes = 4U * 1024U * 1024U;

static constexpr int ledPin = 7;   ///< the red LED "#7"
/// The STEMMA QT connector is I2C1 on GPIO2 (SDA) and GPIO3 (SCL). No power-enable pin: the
/// connector sits on the 3V3 rail.
static constexpr int              i2cInstance = 1;
static constexpr int              sdaPin      = 2;
static constexpr int              sclPin      = 3;
static constexpr std::string_view i2cWhere{"i2c1 on GPIO2 (SDA) / GPIO3 (SCL), the STEMMA QT"};
static constexpr int              neoPixelPin = 21;   ///< a WS2812-class RGB LED; -1: none
/// Slots of the I2C driver's queue, 40 bytes each: one per device of the part list
/// (src/benches/) and one for the bus scan's probe.
static constexpr std::size_t i2cQueueDepth = 64;
/// The tripwire for main.cpp's App, which lives on main()'s stack (CMakeLists.txt sizes it).
static constexpr std::size_t appBytes = 32768;
}   // namespace HW::Board
