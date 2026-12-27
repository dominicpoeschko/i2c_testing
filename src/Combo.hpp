#pragma once
// The combo (I2C_TESTING_COMBO, target combo_<variant>, the Feather only): the bench firmware with
// two more things running beside the bus, so one image puts I2C, USB and logging from both cores
// under load at the same time.
//
//  - USB: usb_playground's tty stress device (CDC-ACM, the picotool reset interface, WinUSB, a
//    HID echo, the TestControl requests), driven by `usbstress tty --board feather <suite>`. Its
//    loop turn (StressApp::turn) runs once per turn of the bench's loop; its interrupt is core 0's.
//  - Core 1: a worker on its own SysTick, synchronised to core 0's at launch (the log clock reads
//    each core's own), that logs a numbered beat every 5 ms from its thread and a numbered tick
//    every 3 ms from a TIMER1 alarm on core 1, reads the snapshot core 0 publishes every turn
//    through a Seqlock and checks its checksum, and burns the rest of its time on a CRC whose
//    result it knows. scripts/combo_check.py reads the numbers back out of the log: a gap is a
//    lost line, a torn snapshot or a wrong CRC a broken core.
//
// Core 1 is launched from BenchApp::run() after the boot record's flash write (the SDK's rule:
// flash writes need core 1 parked), not from the Startup list.
#include "UsbStressProtocol.hpp"

#include <array>
#include <atomic>
#include <chip/rp_common/SerialNumber.hpp>
#include <chip/rp_common/Timer.hpp>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <kvasir/Atomic/Seqlock.hpp>
#include <kvasir/Multicore/ClockSync.hpp>
#include <kvasir/Runtime/FaultHandler.hpp>
#include <kvasir/StartUp/SecondaryCore.hpp>
#include <kvasir/Util/Trace.hpp>
#include <peripherals/USB.hpp>
#include <string_view>

// What usb_playground's stress device asks of a board (its HWConfigRp.hpp gives the same).
namespace HW {
inline constexpr std::uint16_t maxMessage = UsbStress::defaultMaxMessage;

inline auto serialNumberString() { return Kvasir::serialNumberString(); }

inline bool usbSuspended() {
    return get<0>(apply(read(Kvasir::Peripheral::USB::Registers<0>::SIE_STATUS::suspended))) != 0;
}
}   // namespace HW

// From the usb_playground checkout's root (CMakeLists.txt): its src/ has an HWConfig.hpp of its own.
#include "src/CpuMeter.hpp"
#include "src/HidEcho.hpp"
#include "src/StressApp.hpp"
#include "src/TestControl.hpp"
#include "src/UsbStack.hpp"

namespace Combo {
using namespace std::chrono_literals;

// The reset interface reboots from inside the USB interrupt; the pause lets its log line reach
// the printer first (usb_playground's tty_main.cpp does the same).
struct LetLogDrain {
    void operator()() const {
        Runtime::Guard::
          plannedReset();   // a reboot a host asked for: the boot guard does not count it
        for(std::uint32_t i = 0; i < 20'000'000U; ++i) { asm volatile("nop"); }
    }
};

template<typename C, typename Cfg, typename D, std::size_t I, std::size_t E>
using ResetInterface = Stack::ResetInterface<C, Cfg, D, I, E, LetLogDrain>;

struct UsbConfig {
    static constexpr auto manufacturerString = "Kvasir usb_playground";
    // usbstress finds its device by this string: "usb_playground <main> <board>".
    static constexpr auto        productString      = "usb_playground tty feather";
    static constexpr auto        serialNumberString = []() { return HW::serialNumberString(); };
    static constexpr auto        productVersionBcd  = 0x0100;
    static constexpr auto        vendorId           = UsbStress::vendorId;
    static constexpr auto        productId          = UsbStress::ttyProductId;
    static constexpr std::size_t sendBufferSize     = HW::maxMessage;
    static constexpr std::size_t recvBufferSize     = HW::maxMessage;
};

// The mixins in order: CDC-ACM 0, the reset interface 1, WinUSB 2, HID 3 (as usb_playground's tty).
using Usb        = Stack::CdcAcmDevice<Clock,
                                       UsbConfig,
                                       ResetInterface,
                                       Kvasir::USB::WinUsb::Mixin,
                                       HidEcho::Mixin,
                                       TestControl::Mixin>;
using HidPoll    = HidEcho::Poll<Usb::Function<3>>;
using MeteredUsb = CpuMeter::Device<Usb, Stack::Backend<Clock, UsbConfig>::template Isr>;
using UsbApp     = StressApp<Usb, Usb::Function<0>, void, void, false, HidPoll>;

// ---- core 0 -> core 1 ---------------------------------------------------------------------------

/// What core 0 publishes every turn of its loop. `check` folds the other fields, so a snapshot
/// that a publish tore apart shows as a wrong check, not as plausible numbers.
struct Snapshot {
    std::uint32_t seq{};
    std::uint32_t turns{};
    std::uint32_t partsUp{};
    std::uint32_t busErrors{};
    std::uint32_t usbTurns{};
    std::uint32_t check{};
};

[[nodiscard]] constexpr std::uint32_t checkOf(Snapshot const& s) {
    std::uint32_t h = 0x811C'9DC5U;
    for(std::uint32_t const v : {s.seq, s.turns, s.partsUp, s.busErrors, s.usbTurns}) {
        h = (h ^ v) * 0x0100'0193U;
    }
    return h;
}

inline Kvasir::Atomic::Seqlock<Snapshot> snapshot{};

/// Core 0's side: one publish per turn.
inline void publish(std::uint32_t turns,
                    std::uint32_t partsUp,
                    std::uint32_t busErrors) {
    static std::uint32_t seq = 0;
    Snapshot             s{.seq       = ++seq,
                           .turns     = turns,
                           .partsUp   = partsUp,
                           .busErrors = busErrors,
                           .usbTurns  = UsbApp::turns};
    s.check = checkOf(s);
    snapshot.publish(s);
}

// ---- core 1 --------------------------------------------------------------------------------------

[[noreturn]] void core1Main();
void              core1Tick();

// TIMER1 for core 1's alarm: an alarm's clock has to be in the same core's list (Timer.hpp).
struct Timer1Config {
    static constexpr unsigned instance    = 1;
    static constexpr auto     tickClockHz = HW::crystalSpeed;
};

using Timer1    = Kvasir::Timer::TimerClockBase<Timer1Config>;
using Core1Tick = Kvasir::Timer::Alarm<Timer1, 0, &core1Tick, 2>;

inline constexpr auto BeatPeriod = 5ms;
inline constexpr auto TickPeriod = 3ms;

/// Core 1 resets or relaunches with the Seqlock possibly mid-publish on neither side (core 0
/// writes it), but its own counters start again: primaryPrepare runs on core 0 before a launch.
struct Core1State {
    static inline std::atomic<std::uint32_t> ticks{};

    static void primaryPrepare() { ticks.store(0, std::memory_order_relaxed); }
};

// Core 1's fault handler, on core 1's stack, with a reserve that fits inside CORE1_STACK_SIZE.
using Core1FaultHandler = Kvasir::Fault::HandlerFor<Kvasir::Fault::Options{.reserveBytes = 4096},
                                                    Kvasir::Startup::Core1StackTop>;

// Core 1's SysTick comes before ClockSync, which gives it core 0's epoch during launch().
using Core1 = Kvasir::Startup::SecondaryCore<
  &core1Main,
  Kvasir::Startup::LaunchTimeout<HW::SystickClock, 2000>,
  Core1FaultHandler,
  HW::Core1SystickClock,
  Kvasir::Multicore::ClockSync<HW::SystickClock, HW::Core1SystickClock>,
  Timer1,
  Core1Tick,
  Core1State>;

/// Core 1's ISR: one numbered line per alarm, into core 1's ISR ring (RTT buffer 3).
inline void core1Tick() {
    auto const n = Core1State::ticks.fetch_add(1, std::memory_order_relaxed) + 1;
    UC_LOG_D("core1 tick {}", n);
    Core1Tick::armIn(TickPeriod);
}

/// The CRC-32 (IEEE, reflected) of a fixed 1 KB pattern, by bit: work whose answer is known.
[[nodiscard]] inline std::uint32_t crcOfPattern() {
    std::uint32_t crc = 0xFFFF'FFFFU;
    for(std::uint32_t i = 0; i < 1024; ++i) {
        crc ^= static_cast<std::uint8_t>(i * 7U + (i >> 3));
        for(int b = 0; b < 8; ++b) { crc = (crc >> 1) ^ (0xEDB8'8320U & (0U - (crc & 1U))); }
    }
    return ~crc;
}

[[noreturn]] inline void core1Main() {
    UC_LOG_I("core1 up: beat every {}, tick every {}, stack {} B",
             BeatPeriod,
             TickPeriod,
             Core1::stackSize());
    std::uint32_t const expectedCrc = crcOfPattern();
    Core1Tick::armIn(TickPeriod);

    std::uint32_t beats   = 0;
    std::uint32_t crcRuns = 0;
    std::uint32_t crcBad  = 0;
    std::uint32_t reads   = 0;   // snapshots read whole
    std::uint32_t busy    = 0;   // tryRead gave up: a publish overlapped every attempt
    std::uint32_t torn    = 0;   // read whole, and the check did not fit
    std::uint32_t stale   = 0;   // the same snapshot as last time
    std::uint32_t lastSeq = 0;
    Snapshot      last{};

    auto nextBeat    = HW::CoreSystickClock::now() + BeatPeriod;
    auto nextSummary = HW::CoreSystickClock::now() + 2s;
    while(true) {
        if(crcOfPattern() != expectedCrc) { ++crcBad; }
        ++crcRuns;

        auto const now = HW::CoreSystickClock::now();
        if(now < nextBeat) { continue; }
        nextBeat += BeatPeriod;
        if(now > nextBeat) { nextBeat = now + BeatPeriod; }   // a halt: no burst of beats after it

        Snapshot s{};
        if(!snapshot.tryRead(s, 256)) {
            ++busy;
        } else {
            ++reads;
            if(s.check != checkOf(s)) {
                ++torn;
            } else {
                if(s.seq == lastSeq) { ++stale; }
                lastSeq = s.seq;
                last    = s;
            }
        }
        ++beats;
        UC_LOG_D("core1 beat {} snap {}", beats, last.seq);

        if(now >= nextSummary) {
            nextSummary += 2s;
            UC_LOG_I(
              "core1: {} beats, {} ticks, {} crc runs ({} wrong), snapshots {} read {} busy {} "
              "torn {} stale; core0 turns {}, parts up {}, bus errors {}, usb turns {}; stack "
              "high-water {} of {} B",
              beats,
              Core1State::ticks.load(std::memory_order_relaxed),
              crcRuns,
              crcBad,
              reads,
              busy,
              torn,
              stale,
              last.turns,
              last.partsUp,
              last.busErrors,
              last.usbTurns,
              Core1::stackHighWater(),
              Core1::stackSize());
        }
    }
}

/// Core 0, from BenchApp::run(), once the flash write is behind it.
inline void launchCore1() {
    bool const up = Core1::launch();
    UC_LOG_I("core1 launch: {}, SysTick synchronised: {}",
             std::string_view{up ? "running" : "FAILED"},
             Core1::synchronised());
}

}   // namespace Combo
