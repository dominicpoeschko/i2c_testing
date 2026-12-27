#pragma once
// HWConfig.hpp for the SAM D21: included by it, after the board header. The log sink and clock are in
// config/kvasir_config_itsybitsy.hpp (CMakeLists.txt), read by uc_log.hpp before anything else.
#include <chip/atsam_common/Sercom_I2CQueued.hpp>
#include <chip/chip.hpp>
#include <kvasir/Runtime/FaultHandler.hpp>
#include <uc_log/uc_log.hpp>

namespace HW {
using ComBackend = uc_log::ComBackend<uc_log::Tag::User>;

// 48 MHz out of the DFLL48M in OPEN LOOP on the factory's coarse value (chip/DFLL.hpp): the
// board has no crystal, and this firmware has no USB device whose start-of-frame the DFLL
// could lock to. The data sheet gives 45 / 47 / 49 MHz min / typ / max for that (DS40001882,
// 37.13.3, table 37-52 "DFLL48M Characteristics - Open Loop Mode", with COARSE CAL and FINE =
// 512) - so every time in the log and every period on the bus is up to -6 / +2 %
// off, and so is SCL: I2c1Config below asks for less than 400 kHz for that reason.
// Through chip_atsamd21's Tree (chip/ClockTree.hpp): generator 0 undivided (GENDIV.DIV 1,
// DS40001882 15.8.4: 0 and 1 both "not divided"), the flash wait states for 48 MHz at 2.7 V to
// 3.63 V (37.12 table 37-42, chip/ClockLimits.hpp): 1. The open loop can reach 49 MHz (table
// 37-52), for which the datasheet names no count; the Tree takes the 48 MHz one.
struct ClockSettings {
    using Tree = Kvasir::Clocks::Sam::Tree<{.cpu  = clockSpeedValue,
                                            .kind = Kvasir::Clocks::Sam::Source::dfllOpenLoop}>;
    static_assert(Tree::waitStates == 1,
                  "the expected wait states");

    static void coreClockInit() { Tree::coreClockInit(); }

    // The SERCOM's core clock is generator 0 undivided: the baud generator needs the 48 MHz
    // for 400 kHz (chip/atsam_common/Sercom_I2C.hpp `calcBaudConfig`; the 1.5 MHz the other
    // SAM firmwares give their 100 kHz buses cannot make it).
    static void peripheryClockInit() {
        using namespace Kvasir::GCLK;
        apply(PeripheralChannelController<0, Peripheral::sercom3_core>::enable());
    }

    // ... and says so as Startup resources (atsam_common Clocks.hpp): the main and the CPU's clock
    // (which SysTick claims) from the Tree, the I2C's core clock at the clockSpeed its config says.
    using Provides = brigand::append<
      Tree::Provides,
      brigand::list<Kvasir::Hal::Clk<Kvasir::Clocks::ClkSercomCore<3>, clockSpeedValue>>>;
};

static_assert(Board::i2cInstance == 3,
              "peripheryClockInit() clocks SERCOM3");

inline constexpr bool hasLed
  = true;   ///< the red LED (Board::ledPort/ledPin), blinked by the main loop

namespace Pin {
    using led = Kvasir::Io::PinLocation<Board::ledPort, Board::ledPin>;
    using sda = Kvasir::Io::PinLocation<Board::sdaPort, Board::sdaPin>;
    using scl = Kvasir::Io::PinLocation<Board::sclPort, Board::sclPin>;
}   // namespace Pin

struct PinConfig {
    static constexpr auto initStepPinConfig = list(makeOutput(HW::Pin::led{}));
};

struct I2c1Config {
    static constexpr auto clockSpeed = clockSpeedValue;

    static constexpr auto instance       = Board::i2cInstance;
    static constexpr auto sdaPinLocation = Pin::sda{};
    static constexpr auto sclPinLocation = Pin::scl{};
#ifdef I2C_TESTING_I2C_HZ
    static constexpr auto baudRate = I2C_TESTING_I2C_HZ;
#else
    // 384 kHz of a nominal 48 MHz is 392 kHz at the 49 MHz the open-loop DFLL may run at
    // (ClockSettings above): fast mode's 400 kHz is a maximum.
    static constexpr auto baudRate = 384'000;
#endif
    static constexpr auto isrPriority = 3;
    // the bench reports how much traffic each status period carried (I2c1::transfers(): the bus's counters,
    // queueFeatures.counters, off by default) and the bus health counters
    static constexpr Kvasir::Bus::QueueFeatures queueFeatures{.counters = true};
#if I2C_TESTING_PER_DEVICE_CLOCK
    // Each part at its own clock (BenchParts.hpp `Clk` with I2C_TESTING_MIXED_CLOCKS, a guest's
    // Chip::I2cMaxClock in hwguest/hwall; capped at baudRate), switched between transfers; the
    // slowest is 100 kHz (DS1307), which the idle watchdog scales its threshold with.
    static constexpr bool perDeviceClock = true;
    static constexpr auto minBaudRate    = 100'000;
#endif
};

template<typename Clock, std::size_t QueueDepth, std::size_t CallbackSize>
using I2cDriver
  = Kvasir::Sercom::I2C::I2CBehaviorQueued<I2c1Config, Clock, QueueDepth, CallbackSize>;

// 12 KiB reserve: the bench (App) lives on main()'s stack, and the static stack bound (<variant>_stack.txt) is ~9 KB
// release .. ~11.5 KB sanitize - over 4 KiB a fault would overwrite the live frames it records (STACK_BOUND_CHECK).
// The handler caps the reserve at half the stack it finds (FaultHandler.hpp): the linked stack is ~28 KB today; should
// it shrink towards CMakeLists.txt's 12 KB floor, the cap halves the reserve and the check fails the link.
using FaultHandler = Kvasir::Fault::HandlerFor<Kvasir::Fault::Options{.reserveBytes = 12288}>;

inline constexpr bool hasNeoPixel   = false;   // no PIO (the board's DotStar is not driven)
inline constexpr bool hasBootRecord = false;   // rp_common's flash store; nothing like it here yet
inline constexpr bool hasResus      = false;
}   // namespace HW
