#pragma once
// PlatformExtras.hpp for the RP2040 / RP2350: the NeoPixel (PIO + DMA), the boot record in
// the chip's flash, the clk_sys resus and the frequency counter.
#include <chip/rp_common/ClockOutput.hpp>
#include <chip/rp_common/FlashRegion.hpp>
#include <chip/rp_common/pio/ws2812.hpp>
#include <chip/rp_common/watchdog.hpp>
#include <chrono>
#include <kvasir/Health/Health.hpp>
#include <kvasir/Runtime/AnnouncedReset.hpp>
#include <kvasir/Runtime/CellStore.hpp>
#include <kvasir/StartUp/RamVectorTable.hpp>
#include <kvasir/StartUp/StartUp.hpp>
#include <string_view>

// The NeoPixel: one WS2812 (the Feather's, on GPIO21), fed by DMA channel 0 from PIO0 state machine 0. The
// driver polls Dma::ready()-style completion from turn().
struct Dma0Config {
    static constexpr auto channels          = Kvasir::DMA::Channels<Kvasir::DMA::DMAChannel::ch0>{};
    static constexpr auto interruptInstance = 0;
    static constexpr auto callbackFunctionSize = 8;
    static constexpr auto isrPriority          = 3;   // below resus, level with I2C
};

using Dma0 = Kvasir::DMA::DmaBase<Dma0Config>;

// The boot record: a counter in the chip's own flash, next to the CAT24C512's log book on
// the I2C bus. Every boot reads it, adds one and appends it as a 256-byte cell to a
// Kvasir::Flash::CellStore (one page program, interrupts masked for a fraction of a ms; a
// sector erase every 16th boot, never the sector with the newest count): a reset during the
// write costs that one boot's count, never the count. The number in the log is also a test of
// the flash write path: the XIP mode the chip layer sets up has to come back intact afterwards.
// Its own two sectors, the 4th and 3rd to last of the flash chip (HW::Board::flashBytes), clear
// of test_examples' 15_flash_eeprom (the last two and the 5th to last) and 107_flash_cells (the last two), so they do
// not reset each other's count when the board switches firmware.
struct BootRecord {
    std::size_t boots{0};

    bool operator==(BootRecord const&) const = default;
};

using BootRecordRegion
  = Kvasir::Flash::Region<HW::Board::flashBytes - 4U * Kvasir::Flash::sectorSize, 2>;

using BootRecordStore = Kvasir::Flash::CellStore<BootRecordRegion, BootRecord>;

struct NeoPixelConfig {
    static constexpr auto clockSpeed  = HW::clockSpeedValue;
    static constexpr auto pioInstance = 0;
    static constexpr auto smInstance  = 0;
};

/// The board's pin, or GPIO0 where it has no such LED: the type is then never used.
using NeoPixelPin = Kvasir::Io::PinLocation<0, HW::hasNeoPixel ? HW::Board::neoPixelPin : 0>;
using Ws2812      = Kvasir::Pio::
  WS2812<Clock, NeoPixelPin, Dma0, Dma0::Channel::ch0, Dma0::Priority::low, NeoPixelConfig>;

// The clk_sys resus: a dead system PLL becomes a millisecond on the 12 MHz crystal and a
// log line instead of a hang. The handler needs the vector table in RAM.
struct ResusConfig {
    static constexpr auto timeout     = 255;
    static constexpr auto isrPriority = 1;
};

using RamVectors = Kvasir::Startup::RamVectorTable<>;
using Resus      = Kvasir::Clocks::Resus<HW::ClockSettings, Clock, ResusConfig>;
using Fc         = Kvasir::Clocks::FrequencyCounter<HW::crystalSpeed>;

#if I2C_TESTING_ISR_LOG_STRESS
    #include "chip/rp_common/Timer.hpp"

namespace IsrLogStress {
struct TimerClockConfig {
    static constexpr unsigned instance    = 0;
    static constexpr auto     tickClockHz = HW::crystalSpeed;   // clk_ref is the crystal
};

using TimerClock = Kvasir::Timer::TimerClockBase<TimerClockConfig>;
inline void onLow();
inline void onHigh();
using Low  = Kvasir::Timer::Alarm<TimerClock, 1, &onLow, 3>;
using High = Kvasir::Timer::Alarm<TimerClock, 0, &onHigh, 1>;
}   // namespace IsrLogStress
#endif

namespace Platform {
using NeoPixel = std::conditional_t<HW::hasNeoPixel, Ws2812, NoNeoPixel>;

/// One more boot in the chip's flash: read, add one, append. Before the bus starts, because the
/// write masks interrupts (a page program; a sector erase every 16th boot, tens of ms).
[[nodiscard]] inline std::optional<std::size_t> countBoot() {
    BootRecord record{};
    (void)BootRecordStore::load(record);   // nothing yet: boot 1
    ++record.boots;
    [[maybe_unused]] auto const t0 = Clock::now();   // read by the log line only
    auto const                  w  = BootRecordStore::store(record);
    if(!w) {
        UC_LOG_E("flash boot record at {:#010x}: boot {} not stored ({})",
                 Kvasir::Flash::xipBase + BootRecordRegion::start,
                 record.boots,
                 static_cast<unsigned>(w.error()));
        return std::nullopt;
    }
    UC_LOG_I(
      "flash boot record at {:#010x}: this is boot {} (sequence {}, sector {} cell {}, written in "
      "{}{})",
      Kvasir::Flash::xipBase + BootRecordRegion::start,
      record.boots,
      w->sequence,
      w->block,
      w->cell,
      std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - t0),
      std::string_view{w->erased ? ", a sector erased first" : ""});
    return record.boots;
}

/// A reboot through the bootrom (picotool, the combo's USB reset interface) leaves the watchdog
/// enabled, and nothing here feeds it: measured on the Feather (2026-09-23), WATCHDOG CTRL read
/// 0x40000000 - ENABLE set - and the combo was reset with REASON timer a minute later. CTRL at
/// WATCHDOG_BASE 0x400d8000, ENABLE bit 30 (RP2350 data sheet 12.9, Table 1359).
[[nodiscard]] inline bool watchdogArmed() {
    using Ctrl = Kvasir::Peripheral::WATCHDOG::Registers<>::CTRL;
    return get<0>(apply(read(Ctrl::enable))) != 0;
}

/// For a main without the supervisor (matrix): the bench main holds it off through Health instead.
inline void disarmWatchdog() {
    using Ctrl = Kvasir::Peripheral::WATCHDOG::Registers<>::CTRL;
    if(watchdogArmed()) {
        apply(clear(Ctrl::enable));
        UC_LOG_W("watchdog found enabled (a reboot through the bootrom leaves it so): disarmed");
    }
}

// The health-gated watchdog of the bench main (kvasir/Health/Health.hpp; Health::Service<> in the list services it). Two checks, both
// about things a turning main loop does not prove by itself:
//   stats  the loop's periodic work still comes round (the statistics block, every StatsPeriod = 2 s)
//   i2c    the bus driver moves: it takes requests for the wire, or it counts a fault (a timeout, a stuck
//          line, a recovery). A board with nothing on the bus - the Pico's header has no pull-ups - reports
//          stuck lines for ever and is healthy; a driver that neither takes nor reports is wedged.
// Wide windows: this is a bench that provokes bus faults on purpose, and the first adoption. The main loop
// itself is the watchdog's own business: no turn for 4 s and it bites, with no starvation record.
struct StatsHealth {
    static constexpr std::string_view name        = "stats";
    static constexpr auto             maxInterval = std::chrono::seconds{6};
};

// Set by the bus check's second rung, served by main's loop (the device set is main's): bus.restart(), then
// I2c1::reset().
inline bool volatile busRestartRequested = false;

#ifdef USE_UC_LOG
// A bench hook for the ladder below (log variants only; release has none): `kvasir_bench.py poke <build> <target>
// busSilence N` keeps the bus check silent although the bus works - N = 1 until rung 1 has run, 2 until rung 2 has
// run, 3 for good (the policy then: a starvation record and the watchdog). The rungs still do their real work.
inline std::uint32_t volatile busSilence = 0;
#endif

// A silent bus driver gets two local rungs before the watchdog (Health.hpp, onStarved): the nine clocks and a forced
// STOP, which the driver's turn() runs; then every part's re-bring-up and a reset of the I2C block. Each rung gets
// 3 s to bring the driver back; the watchdog is fed meanwhile.
struct BusHealth {
    static constexpr std::string_view name        = "i2c";
    static constexpr auto             maxInterval = std::chrono::seconds{10};
    static constexpr auto graceAfterBoot   = std::chrono::seconds{10};   // the boot scan runs alone
    static constexpr auto recoveryAttempts = 2;
    static constexpr auto recoveryWindow   = std::chrono::seconds{3};

    static Kvasir::Health::Recovery onStarved(Kvasir::Health::Attempt a) {
#ifdef USE_UC_LOG
        if(busSilence == a.n + 1U) {
            busSilence = 0;
        }   // the bench hook: this rung "cures" the silence
#endif
        if(a.n == 0) {
            I2c1::requestRecovery();
        } else {
            busRestartRequested = true;
        }
        return Kvasir::Health::Recovery::started;
    }
};

struct HealthChecks {
    using Extends
      = brigand::list<Kvasir::Health::Check<StatsHealth>, Kvasir::Health::Check<BusHealth>>;
};

inline void statsAlive() { Kvasir::Health::checkIn<StatsHealth>(); }

inline void busAlive() { Kvasir::Health::checkIn<BusHealth>(); }

// The bus check's beat, a Startup entry listed after the bus driver and before Kvasir::Health::Service<> (main.cpp's
// loop runs the hook; the other mains do not, and never arm the watchdog): the bus driver moved if it took a request
// for the wire or counted a fault.
struct BusProgress {
    static Kvasir::Turn turn() {
        static std::uint32_t seenTransfers{};
        static DriverFaults  seenFaults{};
        std::uint32_t const  transfers = [] {
            if constexpr(I2c1::busFeatures.counters) {
                return I2c1::transfers();
            } else {
                return seenTransfers;
            }
        }();
        auto const faults = DriverFaults::read();
        if(transfers != seenTransfers || !(faults == seenFaults)) {
            seenTransfers = transfers;
            seenFaults    = faults;
#ifdef USE_UC_LOG
            if(busSilence == 0) { busAlive(); }
#else
            busAlive();
#endif
        }
        return Kvasir::Turn::idle();   // it only notices what the others did
    }

    using Extends = Kvasir::Startup::Extend<Kvasir::Hook::MainLoop, &BusProgress::turn>;
};

// Gated: only the supervisor feeds, arms and disarms it. pauseOnDebug stays on (the default): a panic's halt
// under the printer stays halted, and the watchdog never resets the chip with the probe attached unannounced.
struct WatchdogConfig {
    static constexpr auto clockSpeed  = HW::crystalSpeed;
    static constexpr auto overrunTime = std::chrono::seconds{4};
    static constexpr bool gatedFeed   = true;
};

using Watchdog = Kvasir::Watchdog<WatchdogConfig>;

inline void logClocks() {
    UC_LOG_I(
      "clocks: clk_sys {} kHz, clk_peri {} kHz, rosc {} kHz (frequency counter); resus armed, "
      "vector table in RAM: {}",
      Fc::measure(Kvasir::Clocks::Source::clkSys).khz,
      Fc::measure(Kvasir::Clocks::Source::clkPeri).khz,
      Fc::measure(Kvasir::Clocks::Source::rosc).khz,
      RamVectors::active());
}

inline void logClockFaults() {
    if(auto const r = Resus::report(); r.events != 0) {
        UC_LOG_W(
          "clk_sys resus: {} event(s), {} repair(s) failed; last found clk_sys at {} kHz, "
          "{} kHz after the repair",
          r.events,
          r.failed,
          r.khzBefore,
          r.khzAfter);
    }
}

// The Startup list, with the NeoPixel only where the board has one.
template<bool WithNeoPixel, typename... Extra>
struct StartupOf {
    using type
      = Kvasir::Startup::Startup<HW::ClockSettings,
                                 Clock,
                                 HW::ComBackend,
                                 Runtime,
                                 HW::PinConfig,
                                 RamVectors,
                                 Resus,
                                 I2c1,
                                 Dma0,
                                 HealthChecks,
                                 Extra...,
                                 BusProgress,
                                 Kvasir::Health::Service<>>;   // last: after the check it judges
};

template<typename... Extra>
struct StartupOf<true, Extra...> : StartupOf<false, Ws2812, Extra...> {};
}   // namespace Platform

// fed while an announced reset waits for the log printer (kvasir/Runtime/AnnouncedReset.hpp)
template<>
struct Kvasir::AnnouncedReset::WatchdogFor<Kvasir::Tag::User> {
    using type = ::Platform::Watchdog;
};

#if I2C_TESTING_COMBO
    #include "Combo.hpp"
#endif
#ifdef KVASIR_COVERAGE
    #include <kvasir/Util/Coverage.hpp>
#endif

// None of the I2C devices claims a pin of its own, so nothing from main() needs listing. The
// combo's core 1 is not listed: BenchApp::run() launches it after the boot record's flash write.
using Startup = Platform::StartupOf<
  HW::hasNeoPixel
#if I2C_TESTING_ISR_LOG_STRESS
  ,
  IsrLogStress::TimerClock,
  IsrLogStress::Low,
  IsrLogStress::High
#endif
#if I2C_TESTING_COMBO
  ,
  Combo::MeteredUsb
#endif
#ifdef KVASIR_COVERAGE
  ,
  Kvasir::Coverage   // the coverage variant's manifest (kvasir_bench.py coverage)
#endif
#ifdef I2C_TESTING_ISR_PROFILING
  ,
  Kvasir::Startup::IsrProfiling<   // the matrix main: i2c1's vector timed (IsrProfiler.hpp)
    Kvasir::Startup::ProfileIndicesPolicy<Kvasir::Interrupt::i2c1>>
#endif
  >::type;

namespace Platform {
// Kvasir::Health::Service<> in the list drives it from Hook::MainLoop: only the bench main (main.cpp) runs the hook,
// a main that does not never arms the watchdog
using Health = Kvasir::Health::Supervisor<::Startup, Watchdog, Clock>;
}   // namespace Platform

// Service<>'s supervisor (the late hook form, kvasir/Health/Supervisor.hpp): right after the alias
template<>
struct Kvasir::Health::SupervisorFor<Kvasir::Tag::User> {
    using type = ::Platform::Health;
};
