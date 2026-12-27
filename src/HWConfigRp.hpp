#pragma once

// HWConfig.hpp for the RP2040 / RP2350 boards: included by it, after the board header. The log sink and clock are in
// the board target's config header (config/kvasir_config_<board>.hpp, CMakeLists.txt), read by uc_log.hpp before
// anything else; every other header in any order.
#include <chip/chip.hpp>
#include <chip/rp_common/I2CQueued.hpp>
#include <kvasir/Runtime/FaultHandler.hpp>
#include <type_traits>
#include <uc_log/uc_log.hpp>

namespace HW {
static constexpr auto crystalSpeed = Board::crystalHz;

using ComBackend = uc_log::ComBackend<uc_log::Tag::User>;

// The clock tree (chip/rp_common/clock_config.hpp): Provides (every driver's clock checked against it), the clock
// init, and what the chip's Clocks::DegradedBoot and a Clocks::Resus need of it - with the two numbers spelled once.
using ClockSettings = Kvasir::DefaultClockSettings::Settings<clockSpeedValue, crystalSpeed>;

/// A user LED on a GPIO (Board::ledPin), which the main loop blinks. The Pico 2 W has none: its LED is the radio's.
inline constexpr bool hasLed = Board::ledPin >= 0;

namespace Pin {
    /// The board's LED, or GPIO0 where it has none: the type is then never used.
    using led = Kvasir::Io::PinLocation<0, hasLed ? Board::ledPin : 0>;
    using sda = Kvasir::Io::PinLocation<0, Board::sdaPin>;
    using scl = Kvasir::Io::PinLocation<0, Board::sclPin>;
}   // namespace Pin

namespace Detail {
    struct LedPinConfig {
        static constexpr auto initStepPinConfig = list(makeOutput(HW::Pin::led{}));
    };

    struct NoLedPinConfig {};   // no pin of its own: Startup skips a phase an entry does not name
}   // namespace Detail

// SDA/SCL are configured by the I2C driver, the NeoPixel pin by the PIO driver, each through its own
// initStepPinConfig; the LED here, where the board has one.
struct PinConfig : std::conditional_t<hasLed, Detail::LedPinConfig, Detail::NoLedPinConfig> {
    static constexpr auto powerClockEnable
      = list(clear(Kvasir::Peripheral::RESETS::Registers<>::RESET::io_bank0),
             clear(Kvasir::Peripheral::RESETS::Registers<>::RESET::pads_bank0));
};

struct I2c1Config {
    static constexpr auto clockSpeed = clockSpeedValue;

    // The board names the instance and its pins (GPIO2/3 are I2C1, the Pico 2 W's GPIO20/21 I2C0); the
    // driver static_asserts that the pins serve it. 400 kHz: every part on this bus, in front of the
    // switch or behind it, is a fast-mode device by its data sheet -- except the two ATtiny-based
    // Soldered boards (slider, encoder), whose firmware's limit is not documented.
    static constexpr auto instance       = Board::i2cInstance;
    static constexpr auto sdaPinLocation = Pin::sda{};
    static constexpr auto sclPinLocation = Pin::scl{};
#ifdef I2C_TESTING_I2C_HZ   // the probes (src/probe) try other clocks; the bench firmware does not set it
    static constexpr auto baudRate = I2C_TESTING_I2C_HZ;
#else
    static constexpr auto baudRate = 400'000;
#endif
    static constexpr auto isrPriority = 3;
    // the bench reports how much traffic each status period carried (I2c1::transfers(): the bus's counters,
    // queueFeatures.counters, off by default) and the bus health counters
    static constexpr Kvasir::Bus::QueueFeatures queueFeatures{.counters = true};
#if I2C_TESTING_PER_DEVICE_CLOCK
    // Each part at its own clock (BenchParts.hpp `Clk` with I2C_TESTING_MIXED_CLOCKS, a guest's
    // Chip::I2cMaxClock in hwguest/hwall), switched between transfers; the slowest is 100 kHz
    // (DS1307), which the idle watchdog scales its threshold with.
    static constexpr bool perDeviceClock = true;
    static constexpr auto minBaudRate    = 100'000;
#endif
};

/// The driver of this chip family; Platform.hpp gives it the clock and the queue depth.
template<typename Clock, std::size_t QueueDepth, std::size_t CallbackSize>
using I2cDriver = Kvasir::I2C::I2CBehaviorQueued<I2c1Config, Clock, QueueDepth, CallbackSize>;

// 48 KiB reserve: the bench (App) lives on main()'s stack, and the static stack bound (<variant>_stack.txt) is ~33 KB
// release .. ~39 KB sanitize on the Feather - above the 16 KiB default, a fault would overwrite the live frames it
// records (STACK_BOUND_CHECK). The stack is the rest of RAM (64k at least, CMakeLists.txt), so it costs no RAM.
using FaultHandler = Kvasir::Fault::HandlerFor<Kvasir::Fault::Options{.reserveBytes = 49152}>;

// What the chip family brings beyond the bus (Platform.hpp builds them where they exist).
inline constexpr bool hasNeoPixel   = Board::neoPixelPin >= 0;   ///< PIO + DMA
inline constexpr bool hasBootRecord = true;   ///< a counter in the chip's flash, CRC by DMA
inline constexpr bool hasResus      = true;   ///< clk_sys resus and the frequency counter
}   // namespace HW
