#pragma once
// Raspberry Pi Pico 2 W (RP2350A + CYW43439 radio). -DI2C_TESTING_BOARD=pico2w, chip_rp2350.
// The bench's cable on GP20 (SDA, pin 26) / GP21 (SCL, pin 27), 3V3(OUT) pin 36, GND pin 23 or 38
// (Pico 2 W datasheet, Figure 2): I2C0, not the Feather's I2C1 - GPIO20/21 are I2C0 SDA/SCL as function F3 (RP2350
// datasheet 1.2, Table 3), and the driver static_asserts that the pins serve the instance named below. No pull-ups on
// the board: the switch's breakout brings them.
//
// GPIO23 (radio power), GPIO24 (radio data/IRQ), GPIO25 (radio CS) and GPIO29 (radio clock / VSYS sense) belong to the
// radio (Pico 2 W datasheet 2.1), and the board's LED is the radio's WL_GPIO0: so no LED here, and nothing in this
// image touches those pins. GPIO23 stays as the pad comes out of reset, pulled down (PADS_BANK0 GPIOx PDE reset 1,
// RP2350 datasheet Table 885 and the GPIO23 table): the radio is not powered.
#include <chip/rp_common/PinConfig.hpp>

// Kvasir::Chip::part: from the chip package (chip_rp2350, KVASIR_RP2350_MPU=RP2350A, the default)

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace HW::Board {
static constexpr std::string_view name{"pico2w"};
/// The Feather's clock, so that the bench's loop and its thresholds (smoke, hwtest's sanitize `rate`) match.
static constexpr auto clockHz = 200'000'000;
/// The ABM8-272-T3 of Pico 2 W datasheet 1, at the 12 MHz of the RP2350 reference design (RP2350 datasheet, PLL).
static constexpr auto crystalHz = 12'000'000;
/// "RP2350 microcontroller with 4 MB of flash memory" (Pico 2 W datasheet 1); the boot record sits in its 4th and 3rd
/// to last sectors (PlatformExtrasRp.hpp).
static constexpr std::uint32_t flashBytes = 4U * 1024U * 1024U;

static constexpr int              ledPin = -1;   ///< none on a GPIO: the board's LED is the radio's
static constexpr int              i2cInstance = 0;
static constexpr int              sdaPin      = 20;
static constexpr int              sclPin      = 21;
static constexpr std::string_view i2cWhere{"i2c0 on GP20 (SDA, pin 26) / GP21 (SCL, pin 27)"};
static constexpr int              neoPixelPin = -1;
/// Slots of the I2C driver's queue, 40 bytes each: one per device of the part list
/// (src/benches/) and one for the bus scan's probe.
static constexpr std::size_t i2cQueueDepth = 64;
/// The tripwire for main.cpp's App, which lives on main()'s stack (CMakeLists.txt sizes it).
static constexpr std::size_t appBytes = 32768;
}   // namespace HW::Board
