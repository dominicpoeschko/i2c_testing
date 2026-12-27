// The engine feature matrix (kvasir_work plans/engine_minimal/PLAN.md, doc/engine-matrix.md): a
// subset of the bench, one part per engine feature, run for ~25 s and judged by its own lines,
// with the cycles the engine takes measured on the core's own counter. Built once per
// combination of the port's engine features (CMake I2C_TESTING_MATRIX_MASKS, target
// matrix_m<mask>_<variant>); scripts/matrix.py flashes and judges each one.
//
//     MATRIX|<check>|PASS|<detail>          one per check of a feature that is on
//     MATRIX|<check>|SKIP|feature off       one per check of a feature that is off
//     MATRIX|cpu|<what>|calls=.. min=.. mean=.. max=.. total=.. window=..   cycles
//     MATRIX|xip|hit=.. acc=..              XIP cache hits / accesses over the cycle window
//     MATRIX|DONE|pass=.. fail=.. skip=..|off=<mask>
//
// The parts, all from the Feather's bench (doc/bench-wiring.md):
//   TMP117   ch2 0x48  a plain cyclic read; later run at 2000 ms by period<G>()
//   INA219   ch3 0x40  write groups at bring-up
//   CAT24C512 ch0 0x50 on-demand reads: request<G>() / answer<G>()
//   IIS2DULPX ch6 0x19 a timestamped group: takeGaps<G>()
//   a TMP117 at ch7 0x4B, where nothing answers: presence (parked, `absent`)
//   MCP9808  ch2 0x18  behind Config::enabled(), switched off and on: switchable
// before the bench headers: the Startup list (PlatformExtrasRp.hpp) gets IsrProfiling for i2c1
#define I2C_TESTING_ISR_PROFILING 1
#include "ApplicationConfig.hpp"
//
#include "Parts.hpp"
#include "matrix/Features.hpp"

#include <atomic>
#include <chrono>
#include <cmake_git_version/version.hpp>
#include <cortex_common/Debug.hpp>
#include <cstdint>
#include <kvasir/Register/Register.hpp>
#include <kvasir/StartUp/IsrProfiler.hpp>
#include <kvasir/StartUp/StartUp.hpp>
#include <limits>
#include <peripherals/XIP_CTRL.hpp>
#include <string_view>
#include <type_traits>

namespace {

using Matrix::Feature;
using Matrix::on;
using namespace std::chrono_literals;

// -- the port and the parts ----------------------------------------------------------------
//
// The matrix's own port: i2c1 with the engine features of this combination (EngineFeatures.hpp).
// Every part, the switch included, is on it, under the bench's names for them.
using MI2c = Kvasir::Engine::WithFeatures<I2c1,
                                          Kvasir::Engine::EngineFeatures{
                                            .switchable    = on(Feature::switchable),
                                            .presence      = on(Feature::presence),
                                            .inFlightNet   = on(Feature::inFlightNet),
                                            .timestamps    = on(Feature::timestamps),
                                            .stats         = on(Feature::stats),
                                            .runtimePeriod = on(Feature::runtimePeriod),
                                            .faultBackoff  = on(Feature::faultBackoff),
                                            .rest          = on(Feature::rest)}>;
using MMux = Kvasir::I2C::Device<MI2c, Clock, Chips::Tca9548a, HW::MuxConfig>;

template<typename C, std::uint8_t Channel, typename Config = Kvasir::Engine::DefaultConfig>
using MOn = Kvasir::I2C::Device<MI2c,
                                Clock,
                                C,
                                Config,
                                Kvasir::NoReset,
                                Kvasir::I2C::MuxGate<MMux, Channel, SwitchSharing>>;

using Tmp117    = MOn<::Tmp117::Chip, 2, ::Tmp117::ConfigT>;
using Ina219    = MOn<::Ina219::Chip, 3, ::Ina219::ConfigT>;
using Eeprom    = MOn<::Eeprom::Chip, 0, ::Eeprom::ConfigT>;
using Iis2dulpx = MOn<::Iis2dulpx::Chip, 6, ::Iis2dulpx::ConfigT>;

/// A TMP117 where nothing on the bench answers (0x4B is free on every channel, doc/bench-wiring.md
/// section 2): the engine has to park it and keep the others running.
struct MissingConfig : Kvasir::Engine::DefaultConfig {
    static constexpr std::uint8_t address = 0x4B;
};

using Missing = MOn<Chips::Tmp117, 7, MissingConfig>;

/// The MCP9808, taken offline and back by the firmware as a module that is not fitted would be.
inline bool                       switchedOn = true;
inline std::atomic<std::uint32_t> switchedGeneration{0};

// the one writer steps it after the change (release: the engine's acquire load sees switchedOn's new value)
inline void stepSwitchedGeneration() {
    switchedGeneration.store(switchedGeneration.load(std::memory_order_relaxed) + 1,
                             std::memory_order_release);
}

struct SwitchedConfig : Kvasir::Engine::DefaultConfig {
    static bool enabled() { return switchedOn; }

    static constexpr std::atomic<std::uint32_t> const* enabledGeneration = &switchedGeneration;
};

// Without the switchable feature the MCP9808 is a plain device, so that every image drives the same
// parts and a feature's cost is the feature's alone (the first run of 2026-09-30 dropped it instead).
using Switched
  = MOn<Chips::Mcp9808,
        2,
        std::conditional_t<on(Feature::switchable), SwitchedConfig, Kvasir::Engine::DefaultConfig>>;

template<typename... Ds>
using MatrixBus
  = Kvasir::I2C::Bus<MI2c, Clock, MMux, Tmp117, Ina219, Eeprom, Iis2dulpx, Missing, Ds...>;

using Parts = MatrixBus<Switched>;

using Temperature = Chips::Tmp117::Temperature;
using Motion      = Iis2dulpx::Chip::Motion;

// -- the verdict lines ----------------------------------------------------------------------

struct Report {
    std::uint32_t pass{};
    std::uint32_t fail{};
    std::uint32_t skip{};
};

// The format string has to be a literal at the call site (uc_log keeps it out of the image).
#define MATRIX_CHECK(report, check, ok, fmt, ...)                                                \
    do {                                                                                         \
        if(ok) {                                                                                 \
            ++(report).pass;                                                                     \
            UC_LOG_I("MATRIX|{}|PASS|" fmt, std::string_view{check} __VA_OPT__(, ) __VA_ARGS__); \
        } else {                                                                                 \
            ++(report).fail;                                                                     \
            UC_LOG_E("MATRIX|{}|FAIL|" fmt, std::string_view{check} __VA_OPT__(, ) __VA_ARGS__); \
        }                                                                                        \
    } while(false)

#define MATRIX_SKIP(report, check)                                       \
    do {                                                                 \
        ++(report).skip;                                                 \
        UC_LOG_I("MATRIX|{}|SKIP|feature off", std::string_view{check}); \
    } while(false)

// -- the cycle counter ----------------------------------------------------------------------
//
// Armv8-M ARM DDI0553B.y: DEMCR 0xE000EDFC, TRCENA bit 24 (D1.2.37); DWT_CTRL 0xE0001000,
// CYCCNTENA bit 0 (D1.2.58); DWT_CYCCNT 0xE0001004 (D1.2.59). The Cortex-M33 has it (TRM 100230
// r1p0, Table C3-1). One count per clk_sys cycle.
// The core package's helper (cortex_common/Debug.hpp) through the generated DWT registers. Started once, by the
// IsrProfiling entry in the Startup list (PlatformExtrasRp.hpp); never written: every window is a difference of two
// reads.
namespace Dwt {
    [[nodiscard]] inline std::uint32_t now() { return Kvasir::Core::Debug::cycleCount(); }
}   // namespace Dwt

// -- the XIP cache's counters ------------------------------------------------------------------
//
// RP2350 datasheet 4.4 (XIP_CTRL_BASE 0x400c8000), Tables 452/453: CTR_HIT (0x0c) counts accesses
// served from the cache, CTR_ACC (0x10) every XIP access, uncached ones included; both 32-bit,
// saturating, any write clears them. At ~10^8 accesses a second they would saturate within the
// window, so they are taken and cleared every XipEvery and added up here. The code runs from flash
// through this cache: a placement that misses more costs cycles the engine's code did not change.
namespace Xip {
    using Regs = Kvasir::Peripheral::XIP_CTRL::Registers<>;

    struct Counts {
        std::uint64_t hits{};
        std::uint64_t accesses{};

        void take() {
            hits += Kvasir::Register::readWhole(Regs::CTR_HIT::FULLREGISTER);
            accesses += Kvasir::Register::readWhole(Regs::CTR_ACC::FULLREGISTER);
            clear();
        }

        static void clear() {
            Kvasir::Register::writeWhole(Regs::CTR_HIT::FULLREGISTER, 0U);
            Kvasir::Register::writeWhole(Regs::CTR_ACC::FULLREGISTER, 0U);
        }
    };
}   // namespace Xip

// MATRIX_TEXT_PAD=<bytes> (CMake I2C_TESTING_MATRIX_LAYOUTS `pad<n>`): that many bytes of code
// space ahead of the program's own, so every function moves by it while its instructions stay
// the same - the same code at another address, for the XIP cache's share of the cycles. The
// section is 256-aligned, so the linker script's SORT_BY_ALIGNMENT(.text*) puts it first, and
// retained ("R"), so --gc-sections keeps it although nothing refers to it. `pad0` has the
// section with no bytes: the reference the other pads are compared with.
#ifdef MATRIX_TEXT_PAD
    #define MATRIX_STR2(x) #x
    #define MATRIX_STR(x)  MATRIX_STR2(x)
asm(".section .text.matrix_pad,\"axR\",%progbits\n"
    ".balign 256\n"
    ".global matrix_text_pad\n"
    "matrix_text_pad:\n"
    ".space " MATRIX_STR(MATRIX_TEXT_PAD) "\n"
    ".previous\n");
#endif

/// Cycles per call of one handler: the cheapest call is a turn with nothing to do, the dearest
/// one a completion with its decode, and total over the window's cycles the share of the core.
struct Cycles {
    std::uint32_t calls{};
    std::uint32_t min{std::numeric_limits<std::uint32_t>::max()};
    std::uint32_t max{};
    std::uint64_t total{};

    void add(std::uint32_t c) {
        ++calls;
        min = c < min ? c : min;
        max = c > max ? c : max;
        total += c;
    }
};

#define MATRIX_CPU(what, c, window)                                             \
    UC_LOG_I("MATRIX|cpu|{}|calls={} min={} mean={} max={} total={} window={}", \
             std::string_view{what},                                            \
             (c).calls,                                                         \
             (c).calls == 0 ? 0U : (c).min,                                     \
             (c).calls == 0 ? std::uint64_t{0} : (c).total / (c).calls,         \
             (c).max,                                                           \
             (c).total,                                                         \
             (window))

/// Samples a part has delivered: its counter where the port keeps statistics, else its primary
/// group's sequence number, which steps with every new sample as well.
template<typename D>
[[nodiscard]] std::uint32_t delivered(D const& d) {
    if constexpr(on(Feature::stats)) {
        return d.samples();
    } else {
        return d.seq();
    }
}

// -- the I2C interrupt's cycles ---------------------------------------------------------------
//
// The engine's completion work runs in the interrupt (Pending::complete, a timestamp's clock read
// among it), which the loop's counters above never see. The SDK's profiler wraps i2c1's vector:
// DWT cycles from entry to the handler's return, its own bookkeeping after that (IsrProfiler.hpp). The entry
// Kvasir::Startup::IsrProfiling<ProfileIndicesPolicy<i2c1>> is in the Startup list (I2C_TESTING_ISR_PROFILING above).
using IsrStats = Kvasir::Startup::IsrProfileStats<decltype(Kvasir::Interrupt::i2c1)::value,
                                                  Kvasir::Startup::DwtTimeSource,
                                                  0>;   // core 0's record

// -- the run (a template, so a check of a feature that is off is never instantiated) --------------------------------------------------------------------------------

// The timeline, from the bus's first turn.
constexpr auto windowStart = 3s;   // bring-ups done, counters snapshot, cycle window opens
constexpr auto firstChecks
  = 13s;   // plain, writes, answers, gaps, presence; period and switch begin
constexpr auto switchBackAt = 16s;   // the MCP9808 enabled again
constexpr auto lastChecks   = 23s;   // period, switchable, stats, cycles; DONE

constexpr auto eepromAskEvery = 2s;
constexpr auto xipEvery       = 100ms;   // ~10^7 accesses between two takes: far from saturation

// Slower than the description's 1000 ms, not faster: the TMP117 converts once a second, so reads
// at 250 ms come back `unchanged` and are not samples (the first run, 2026-09-30).
constexpr auto slowPeriod = 2000ms;

template<typename P>
[[noreturn]] void run() {
    UC_LOG_D("{}", CMakeGitVersion::fullVersion);
    Platform::disarmWatchdog();
    UC_LOG_I("MATRIX|start|features off {:#x}|i2c1 at {} Hz, clk_sys {} Hz",
             Matrix::off,
             HW::I2c1Config::baudRate,
             static_cast<std::uint32_t>(HW::clockSpeedValue));
    Platform::
      logClocks();   // the cycle counter runs since boot: IsrProfiling's preEnableRuntimeInit started it

    P      bus{};
    Report report{};
    // The devices' RAM: the whole Bus lives here on the stack, so no symbol shows it.
    UC_LOG_I("MATRIX|ram|bus={}", static_cast<std::uint32_t>(sizeof(bus)));

    auto&       tmp     = bus.template get<Tmp117>();
    auto const& ina     = bus.template get<Ina219>();
    auto&       eeprom  = bus.template get<Eeprom>();
    auto&       accel   = bus.template get<Iis2dulpx>();
    auto const& missing = bus.template get<Missing>();

    Cycles      busCycles{};
    Cycles      driverCycles{};
    Xip::Counts xip{};
    auto        xipNext = Clock::now();

    auto const t0 = Clock::now();
    enum class Phase : std::uint8_t { warmup, window, periodAndSwitch, switchBack, done };
    Phase phase = Phase::warmup;

    std::uint32_t windowAt   = 0;
    std::uint32_t isrCallsAt = 0;   // the interrupt's counters at the window's start
    std::uint64_t isrTotalAt = 0;   // DWT at the window's start
    std::uint32_t tmpAt      = 0;   // TMP117 samples at the window's / the fast period's start
    std::uint32_t inaAt      = 0;
    std::uint32_t accelAt    = 0;

    Kvasir::Engine::Ticket eepromTicket{};
    bool                   eepromAsked = false;
    auto                   eepromNext  = t0;
    std::uint32_t          eepromAsks  = 0;
    std::uint32_t          eepromOk    = 0;

    bool sawOffline = false;
    bool sawBack    = false;

    while(true) {
        auto const a = Dwt::now();
        I2c1::turn();
        auto const b = Dwt::now();
        bus.turn();
        auto const c = Dwt::now();
        if(phase != Phase::warmup && phase != Phase::done) {
            driverCycles.add(b - a);
            busCycles.add(c - b);
        }

        auto const now = Clock::now();
        auto const t   = now - t0;
        if(phase != Phase::warmup && phase != Phase::done && now >= xipNext) {
            xipNext = now + xipEvery;
            xip.take();
        }

        switch(phase) {
        case Phase::warmup:
            if(t >= windowStart) {
                windowAt   = Dwt::now();
                isrCallsAt = IsrStats::callCount.load(std::memory_order_relaxed);
                isrTotalAt = IsrStats::totalDuration.load(std::memory_order_relaxed);
                tmpAt      = delivered(tmp);
                inaAt      = delivered(ina);
                accelAt    = delivered(accel);
                if constexpr(on(Feature::timestamps)) {
                    static_cast<void>(accel.template takeGaps<Motion>());   // the bring-up's gap
                }
                eepromNext = now;
                xipNext    = now + xipEvery;
                Xip::Counts::clear();
                phase = Phase::window;
            }
            break;

        case Phase::window:
            if constexpr(on(Feature::answers)) {
                if(eepromAsked) {
                    auto const how = eeprom.template answer<EepromRead>(eepromTicket);
                    if(how != Kvasir::Engine::Answer::pending) {
                        eepromAsked = false;
                        eepromOk += how == Kvasir::Engine::Answer::ok ? 1U : 0U;
                    }
                } else if(now >= eepromNext) {
                    eepromNext   = now + eepromAskEvery;
                    eepromTicket = eeprom.template request<EepromRead>({eepromLogPage});
                    eepromAsked  = true;
                    ++eepromAsks;
                }
            }
            if(t >= firstChecks) {
                auto const tmpN   = delivered(tmp) - tmpAt;
                auto const inaN   = delivered(ina) - inaAt;
                auto const accelN = delivered(accel) - accelAt;

                MATRIX_CHECK(report,
                             "plain",
                             tmp.answering() && tmpN >= 8,
                             "TMP117 {}, {} samples in 10 s at 1000 ms",
                             tmp.link(),
                             tmpN);
                MATRIX_CHECK(report,
                             "writes",
                             ina.answering() && ina.bringUps() >= 1 && inaN > 0,
                             "INA219 {}, {} bring-up(s), {} samples",
                             ina.link(),
                             ina.bringUps(),
                             inaN);
                if constexpr(on(Feature::answers)) {
                    MATRIX_CHECK(report,
                                 "answers",
                                 eepromAsks >= 4 && eepromOk + 1 >= eepromAsks,
                                 "CAT24C512 {} of {} page reads answered ok",
                                 eepromOk,
                                 eepromAsks);
                } else {
                    MATRIX_SKIP(report, "answers");
                }
                if constexpr(on(Feature::timestamps)) {
                    auto const gaps = accel.template takeGaps<Motion>();
                    MATRIX_CHECK(
                      report,
                      "timestamps",
                      accelN > 0 && gaps.longest > decltype(gaps.longest){}
                        && gaps.longest < 20 * Motion::period,
                      "IIS2DULPX {} samples, longest gap {} us, {} late",
                      accelN,
                      std::chrono::duration_cast<std::chrono::microseconds>(gaps.longest).count(),
                      gaps.late);
                } else {
                    MATRIX_SKIP(report, "timestamps");
                }
                if constexpr(on(Feature::presence)) {
                    MATRIX_CHECK(report,
                                 "presence",
                                 missing.absent() && delivered(missing) == 0,
                                 "TMP117 at ch7 0x4b {}, {} samples",
                                 missing.link(),
                                 delivered(missing));
                } else {
                    MATRIX_SKIP(report, "presence");
                }

                if constexpr(on(Feature::runtimePeriod)) {
                    tmp.template period<Temperature>(slowPeriod);
                }
                tmpAt = delivered(tmp);
                if constexpr(on(Feature::switchable)) {
                    switchedOn = false;
                    stepSwitchedGeneration();
                }
                phase = Phase::periodAndSwitch;
            }
            break;

        case Phase::periodAndSwitch:
            if constexpr(on(Feature::switchable)) {
                sawOffline = sawOffline || bus.template get<Switched>().offline();
                if(t >= switchBackAt) {
                    switchedOn = true;
                    stepSwitchedGeneration();
                    phase = Phase::switchBack;
                }
            } else {
                if(t >= switchBackAt) { phase = Phase::switchBack; }
            }
            break;

        case Phase::switchBack:
            if constexpr(on(Feature::switchable)) {
                sawBack = sawBack || bus.template get<Switched>().answering();
            }
            if(t >= lastChecks) {
                auto const window = Dwt::now() - windowAt;
                auto const tmpN   = delivered(tmp) - tmpAt;
                if constexpr(on(Feature::runtimePeriod)) {
                    // 10 s at 2000 ms: 5
                    MATRIX_CHECK(report,
                                 "period",
                                 tmpN >= 4 && tmpN <= 6
                                   && tmp.template period<Temperature>() == slowPeriod,
                                 "TMP117 {} samples in 10 s at {} ms",
                                 tmpN,
                                 tmp.template period<Temperature>().count());
                } else {
                    MATRIX_SKIP(report, "period");
                }
                if constexpr(on(Feature::switchable)) {
                    auto const& sw = bus.template get<Switched>();
                    MATRIX_CHECK(report,
                                 "switchable",
                                 sawOffline && sawBack,
                                 "MCP9808 offline while disabled: {}, answering again: {}, now {}",
                                 sawOffline,
                                 sawBack,
                                 sw.link());
                } else {
                    MATRIX_SKIP(report, "switchable");
                }
                if constexpr(on(Feature::stats)) {
                    auto const errs
                      = tmp.errors() + ina.errors() + eeprom.errors() + accel.errors();
                    MATRIX_CHECK(
                      report,
                      "stats",
                      errs <= 2,
                      "errors on the answering parts: {} (TMP117 {}, INA219 {}, CAT24C512 {}, "
                      "IIS2DULPX {})",
                      errs,
                      tmp.errors(),
                      ina.errors(),
                      eeprom.errors(),
                      accel.errors());
                } else {
                    MATRIX_SKIP(report, "stats");
                }
                MATRIX_CPU("bus.turn", busCycles, window);
                MATRIX_CPU("i2c1.turn", driverCycles, window);
                {
                    auto const snap = IsrStats::snapshot();   // min and max over the whole run
                    Cycles     isr{};
                    isr.calls = IsrStats::callCount.load(std::memory_order_relaxed) - isrCallsAt;
                    isr.total
                      = IsrStats::totalDuration.load(std::memory_order_relaxed) - isrTotalAt;
                    isr.min = snap.minDurationCycles;
                    isr.max = snap.maxDurationCycles;
                    MATRIX_CPU("i2c1.isr", isr, window);
                }
                xip.take();
                UC_LOG_I("MATRIX|xip|hit={} acc={}", xip.hits, xip.accesses);
                bus.logHealth();
                UC_LOG_I("MATRIX|DONE|pass={} fail={} skip={}|off={:#x}",
                         report.pass,
                         report.fail,
                         report.skip,
                         Matrix::off);
                phase = Phase::done;
            }
            break;

        case Phase::done: break;
        }
    }
}

}   // namespace

int main() { run<Parts>(); }

template struct Kvasir::Startup::Start<Startup>;
