#pragma once
// The RP2350's second core as a logic analyser on two I2C pins -- for a bench without a scope.
// Core 1 spins on SIO's GPIO_IN (RP2350 data sheet 3.1.11 "List of registers": SIO_BASE
// 0xd0000000 (Table 15), GPIO_IN at offset 0x004 (Table 19), the input value of GPIO0..31; in the
// Non-secure SIO, Secure-only GPIOs read as zero) and writes every change of SDA or SCL into a
// ring: its cycle count since the last change, and the two levels. Core 0 freezes it when
// something went wrong, and logs the last edges as `TAP|` lines that wiretap_decode.py (next to
// this file) turns back into I2C: starts, stops, bytes, acknowledges -- and a start or stop in the
// middle of a byte.
//
// Core 1 runs nothing else: no Startup list, no interrupts, no log, core 0's vector table. The
// loop is in RAM, so no flash cache miss moves its timing; one turn is a handful of cycles.
// Only one Tap can own core 1: instantiate it once per firmware, and not next to a SecondaryCore.
//
//     using Tap = WireTap::Tap<2, 3>;              // SDA GPIO2, SCL GPIO3
//     Tap::start();                                // once, after Startup
//     ... Tap::freeze(); Tap::dump<Clock>(1500, HW::ClockSpeed, idle); Tap::resume();
//
// Include it after the firmware's board header and log setup (HWConfig.hpp or the like): the chip
// package's headers come first there, and dump()'s log lines need uc_log's clock
// and backend. README.md next to this file has the porting recipe and how to read a capture.
#include "kvasir/Util/BusAddress.hpp"

#include <array>
#include <chip/rp_common/Multicore.hpp>
#include <chrono>
#include <cortex_common/Debug.hpp>
#include <cstddef>
#include <cstdint>
#include <kvasir/Io/Types.hpp>
#include <kvasir/Register/Register.hpp>
#include <kvasir/Util/attributes.hpp>
#include <peripherals/SIO.hpp>
#include <uc_log/uc_log.hpp>

#if !defined(KVASIR_CHIP_RP2350)
    #error \
      "WireTap needs the RP2350: it times edges with core 1's DWT cycle counter, which the RP2040's M0+ has not"
#endif

namespace WireTap {

/// `SdaGpio`, `SclGpio`: GPIO numbers 0..31. `Entries`: edges kept (a power of two, 4 bytes each).
/// `StackWords`: core 1's stack (the loop needs only a few words).
template<unsigned    SdaGpio,
         unsigned    SclGpio,
         std::size_t Entries    = 16384,
         std::size_t StackWords = 512>
struct Tap {
    static_assert(SdaGpio < 32 && SclGpio < 32,
                  "GPIO_IN holds GPIO0..31 only");
    static_assert(SdaGpio != SclGpio,
                  "SDA and SCL must be two pins");
    static_assert(Entries >= 6 && (Entries & (Entries - 1)) == 0,
                  "Entries must be a power of two");
    static_assert(StackWords >= 64,
                  "core 1 needs a stack");

    static constexpr std::uint32_t SdaBit = 1U << SdaGpio;
    static constexpr std::uint32_t SclBit = 1U << SclGpio;

    // An entry: bits 31..2 the clk_sys cycles since the edge before (saturating), bit 1 SCL, bit 0 SDA.
    static inline std::array<std::uint32_t, Entries> ring{};
    // Shared between the cores, read and written only with the __atomic builtins (relaxed): those
    // are always inline loads and stores. std::atomic's load() is an out-of-line libc++ function
    // in the sanitize build, in flash - a call the RAM loop must not make (check_ram_funcs refused
    // tlvprobe_sanitize for it from 2026-09-24 on).
    static inline std::uint32_t                         head{};    // entries written, ever
    static inline std::uint32_t                         turns{};   // moves on in silence (liveness)
    static inline bool                                  frozen_{};
    static inline std::array<std::uint32_t, StackWords> stack{};

    // The two levels as bit 1 SCL, bit 0 SDA. Adjacent pins with SDA lower (the i2c_testing
    // Feather: GPIO2/3) take one shift, as the loop always did.
    static constexpr std::uint32_t levels(std::uint32_t in) {
        if constexpr(SclGpio == SdaGpio + 1) {
            return (in & (SdaBit | SclBit)) >> SdaGpio;
        } else {
            return ((in >> SdaGpio) & 1U) | (((in >> SclGpio) & 1U) << 1U);
        }
    }

    // Time is core 1's own cycle counter, DWT_CYCCNT: one count per clk_sys cycle, so 5 ns at
    // 200 MHz, whatever the loop is doing (a loop count runs slow while edges are being stored).
    // Each M33 has its own DWT on its private peripheral bus (RP2350 data sheet 2.2.7 / Table 16,
    // "PPB ... accessible to processor load/store only"). Addresses and bits from the Armv8-M ARM
    // (DDI0553B.y): DEMCR 0xE000EDFC bit 24 TRCENA (D1.2.37), DWT_CTRL 0xE0001000 bit 0 CYCCNTENA
    // (D1.2.58), DWT_CYCCNT 0xE0001004 (D1.2.59). A counter that does not count shows as `cycle
    // counter dead?` in the dump.
    // No sanitizer in here: instrumented, a stored edge costs 350 ns, SCL's fall and the data change
    // behind it land in one sample, and the decoder reads nonsense. (The checks also call a handler
    // that logs -- from a core that has no log set up.)
    [[KVASIR_RAM_FUNC_ATTRIBUTES]] [[noreturn]] [[clang::no_sanitize("undefined")]] static void
    core1Loop() {
        KVASIR_RAM_FUNC_MARK();
        // the core package's DWT helpers and the register layer's field read: all always inlined
        Kvasir::Core::Debug::enableCycleCounter();
        using Kvasir::Core::Debug::cycleCount;
        using GpioIn = Kvasir::Peripheral::SIO::Registers<
          0>::GPIO_IN;   // no lambda: gcc -Og leaves one in flash

        // both pins in one load: GPIO_IN's one field (gpio_in), its two bits
        std::uint32_t last   = std::uint32_t{apply(read(GpioIn::gpio_in))} & (SdaBit | SclBit);
        std::uint32_t lastAt = cycleCount();
        std::uint32_t n      = 0;
        std::uint32_t idle   = 0;
        auto* const   out    = ring.data();   // not operator[]: hardened, it is a call into flash
        while(true) {
            std::uint32_t const now
              = std::uint32_t{apply(read(GpioIn::gpio_in))} & (SdaBit | SclBit);
            if(now != last) {
                std::uint32_t const at = cycleCount();
                last                   = now;
                if(!__atomic_load_n(&frozen_, __ATOMIC_RELAXED)) {
                    std::uint32_t dt = at - lastAt;
                    if(dt > 0x3FFFFFFFU || idle != 0) { dt = 0x3FFFFFFFU; }   // a long silence
                    out[n & (Entries - 1)] = (dt << 2U) | levels(now);
                    ++n;
                    __atomic_store_n(&head, n, __ATOMIC_RELAXED);
                }
                lastAt = at;
                idle   = 0;
            } else if((cycleCount() - lastAt) > 0x04000000U) {
                // A third of a second of silence at 200 MHz: move the reference on before the
                // counter wraps, and remember that the next gap is "long", not a number.
                lastAt = cycleCount();
                ++idle;
                __atomic_store_n(&turns, lastAt, __ATOMIC_RELAXED);
            }
        }
    }

    /// Core 1 into the loop. False if it did not take the handshake.
    static bool start() {
        auto const vtor
          = Kvasir::Register::readWhole(Kvasir::Peripheral::SCB::Registers<>::VTOR::FULLREGISTER);
        auto const sp = Kvasir::busAddress(stack.data() + stack.size());
        Kvasir::Multicore::resetCore1();
        return Kvasir::Multicore::launchCore1(Kvasir::busAddress(&core1Loop), sp, vtor);
    }

    static void freeze() { __atomic_store_n(&frozen_, true, __ATOMIC_RELAXED); }

    static void resume() { __atomic_store_n(&frozen_, false, __ATOMIC_RELAXED); }

    static bool frozen() { return __atomic_load_n(&frozen_, __ATOMIC_RELAXED); }

    /// Edges recorded since start(), ever (the ring keeps the last `Entries`).
    static std::uint32_t edges() { return __atomic_load_n(&head, __ATOMIC_RELAXED); }

    /// The last `count` edges, oldest first, six to a line, one line per `pace` (RTT drops lines
    /// that come faster). `idle` is called between lines, so the caller's bus keeps its handler.
    /// `cyclesPerSecond` is clk_sys (the decoder's time base). Freeze first.
    template<typename Clock,
             typename Idle,
             typename Pace = std::chrono::milliseconds>
    static void dump(std::size_t   count,
                     std::uint32_t cyclesPerSecond,
                     Idle&&        idle,
                     Pace          pace = std::chrono::milliseconds{1}) {
        auto const n = __atomic_load_n(&head, __ATOMIC_RELAXED);
        if(count > Entries) { count = Entries; }
        if(count > n) { count = n; }
        count -= count % 6;
        UC_LOG_I("TAP| begin {} edges, {} turns/s", count, cyclesPerSecond);
        if(__atomic_load_n(&turns, __ATOMIC_RELAXED) == 0 && n < 2) {
            UC_LOG_W("TAP| cycle counter dead?");
        }
        for(std::size_t i = 0; i < count; i += 6) {
            auto const at
              = [&](std::size_t k) { return ring[(n - count + i + k) & (Entries - 1)]; };
            UC_LOG_I("TAP| {:08x} {:08x} {:08x} {:08x} {:08x} {:08x}",
                     at(0),
                     at(1),
                     at(2),
                     at(3),
                     at(4),
                     at(5));
            auto const until = Clock::now() + pace;
            while(Clock::now() < until) { idle(); }
        }
        UC_LOG_I("TAP| end");
    }
};

/// The same, from the board's pin locations: `WireTap::TapOn<HW::Pin::sda, HW::Pin::scl>`.
template<typename SdaPin,
         typename SclPin,
         std::size_t Entries    = 16384,
         std::size_t StackWords = 512>
using TapOn = Tap<static_cast<unsigned>(Kvasir::Io::pinNumber(SdaPin{})),
                  static_cast<unsigned>(Kvasir::Io::pinNumber(SclPin{})),
                  Entries,
                  StackWords>;

}   // namespace WireTap
