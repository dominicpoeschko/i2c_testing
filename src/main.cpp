#include "ApplicationConfig.hpp"

#include <kvasir/Devices/I2C/Adapters/Stats.hpp>
#include <kvasir/Devices/I2C/Adapters/Watch.hpp>
#include <kvasir/Runtime/BootLog.hpp>
//

#include "Fonts.hpp"
#include "Overview.hpp"
#include "Pages.hpp"

#include <kvasir/StartUp/StartUp.hpp>

#ifdef I2C_TESTING_WIRETAP
    #include "WireTap.hpp"
// i2c1 on the Feather (wiretap/README.md)
using BenchTap = WireTap::TapOn<HW::Pin::sda, HW::Pin::scl>;
#endif
#include "Parts.hpp"
#include "Readings.hpp"
#include "Views.hpp"
#include "WidePages.hpp"
#if I2C_TESTING_ISR_LOG_STRESS
    #include "IsrLogStress.hpp"
#endif
#include "gfx/Display.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cmake_git_version/version.hpp>
#include <cmath>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <utility>

using namespace std::chrono_literals;

namespace {
// The two OLEDs, as panels that hold their device by reference: the frame is drawn straight
// into the Page write group, so there is no second copy of it anywhere, and neither the
// device nor the Bus that owns it has to be a global for a MonoFrame to reach it.
//
// One Bus owns everything on the wire, in front of the TCA9548A and behind it
// (ApplicationConfig.hpp, doc/bench-wiring.md): it checks at compile time that no two parts
// on one segment answer at the same address and that the queue is deep enough for them,
// reports what fraction of the bus their periodic traffic wants, and gives one turn() and
// one health walk instead of one of each per chip. A part that is not plugged in yet is
// parked after three NAKs and probed every 1..30 s, so the firmware can list the whole bench
// while it is still being wired.
//
// The two parts added to the chain on 2026-09-09 -- a memory and a port expander -- both had
// a description in kvasir_devices already (chips/At24cxx.hpp, chips/Mcp23017.hpp), so what
// is new here is the wiring, the log lines
// and the pages below; the only change the library needed was the `At24c512` alias -- the
// 512 kbit part is the same description with a 128-byte page -- and `Bus::forEach`, which
// the overview page walks.
using WideDisplay  = Kvasir::I2C::MonoPanelRef<OledWide>;
using SmallDisplay = Kvasir::I2C::MonoPanelRef<OledSmall>;
using BigDisplay   = Kvasir::I2C::MonoPanelRef<OledBig>;
using BlackDisplay = Kvasir::I2C::MonoPanelRef<OledBlack>;
static_assert(gfx::MonoPanel<WideDisplay>);
static_assert(gfx::MonoPanel<SmallDisplay>);
static_assert(gfx::MonoPanel<BigDisplay>);
static_assert(gfx::MonoPanel<BlackDisplay>);

/// A panel's frame where the panel is on the bench (BenchDetail::Maybe), built from the bus.
template<typename Panel, typename Display, typename Bus>
using Frame
  = BenchDetail::Maybe<BenchDetail::in<Panel, Bus>, gfx::MonoFrame<Display, gfx::MonoCrispTraits>>;

template<typename Panel,
         typename Bus>
[[nodiscard]] auto panelOf(Bus& bus) {
    if constexpr(BenchDetail::in<Panel, Bus>) {
        return Kvasir::I2C::monoPanel<Panel>(bus);
    } else {
        return BenchDetail::Absent{};
    }
}

constexpr auto framePeriod = 100ms;
constexpr auto ledPeriod   = 500ms;
constexpr auto pixelPeriod = 40ms;
constexpr auto statsPeriod = 2s;
constexpr auto rescanEvery = 30s;
constexpr auto healthEvery
  = 30s;   ///< one line per part: fifty of them every StatsPeriod would bury the log

// -- what the two bus lines are actually doing, electrically ------------------------------

/// A few microseconds for a pad to settle before it is read back.
void settleUs(int us) {
    auto const until = Clock::now() + std::chrono::microseconds{us};
    while(Clock::now() < until) {}
}

/// One line, taken over and asked three questions in order:
///
///   idle    -- pin released, so the bus pull-ups decide. This must read 1. A 0 *before any
///              transaction has gone out* is the wiring: nothing the firmware did can have
///              caused it, and no protocol difference between I2C and SMBus can either.
///   driven  -- pin pushed high. A device holding the line does it with an open-drain
///              pull-down, which the RP2350's push-pull output beats, so it reads 1. A
///              short to ground does not, and reads 0.
///   pulled  -- pin pushed low, as the control. This must read 0; if it does not, the
///              measurement itself is not to be trusted (or the line is tied to VCC).
///
/// The line is released again afterwards and the I2C function put back, exactly as the bus
/// recovery does when it has finished clocking.
template<typename Pin>
void probeLine([[maybe_unused]] std::string_view name,
               Pin                               pin) {
    apply(makeInput(pin));
    settleUs(20);
    bool const idle = get<0>(apply(read(pin))) != 0;

    apply(makeOutputInitHigh(pin));
    settleUs(20);
    bool const driven = get<0>(apply(read(pin))) != 0;

    apply(clear(pin));
    settleUs(20);
    bool const pulled = get<0>(apply(read(pin))) != 0;

    apply(set(pin));
    apply(makeInput(pin));

    // [[maybe_unused]]: in the variants built without logging the UC_LOG macros drop
    // their arguments, so this is genuinely unreferenced there (as Bus.hpp's logOne_ is).
    [[maybe_unused]] auto const verdict = [&]() -> std::string_view {
        if(pulled) { return "CANNOT BE PULLED LOW -- tied to VCC, or the pad is gone"; }
        if(idle) { return "free"; }
        if(driven) { return "HELD LOW by a device -- an open-drain pull-down, beaten when driven"; }
        return "SHORTED TO GROUND -- still low while driven high";
    }();
    UC_LOG_W("bus probe {}: idle {}, driven-high reads {}, driven-low reads {} -- {}",
             name,
             std::string_view{idle ? "high" : "LOW"},
             std::string_view{driven ? "high" : "LOW"},
             std::string_view{pulled ? "high" : "low"},
             verdict);
}

/// Both lines, then the I2C function restored.
void probeBusLines([[maybe_unused]] std::string_view when) {
    UC_LOG_W("bus probe ({}): taking SDA and SCL over", when);
    probeLine("SDA", HW::Pin::sda{});
    probeLine("SCL", HW::Pin::scl{});
    apply(I2c1::base::initStepPinConfig);
    I2c1::reset();
}

// -- the bus scan: which board answers behind which channel of the switch -----------------

/// The scan walks the switch closed, then each of its channels (Kvasir::I2C::BusScan). At boot,
/// before the drivers start, it probes every address and says which part answers where: the
/// lines to hold against the table in doc/bench-wiring.md. The rescans after that claim the
/// switch like any part, leave the parts' own addresses alone and ask the parts instead.
///
/// The switch keeps its channel across a reset of the RP2350 (a flash resets the chip, not the
/// board: on 2026-09-14 a boot scan showed channel 5's boards as if they sat in front of the
/// switch); the switch device's own Initial closes it before the scan claims it closed.
using Scan = Kvasir::I2C::BusScan<Sensors, Catalogue>;

/// The bench as one object, on main()'s stack. It owns the devices on the bus and the pieces
/// of state that sit on top of them; `main()` is `App app{}; app.run();`.
///
/// Nothing here needs static storage: a Device keeps all of its state in members, and the
/// completion callback captures `this` when a transfer is submitted, so there is nothing for
/// the bus or an interrupt to look up by name.
///
/// It is a template over the Bus so that everything it does with a *named* part stands behind
/// `if constexpr(has<Part>)` and is not even looked at where the part list (src/benches/) leaves
/// the part out: the whole bench, the ItsyBitsy's seven parts and anything between are this
/// one file.
template<typename Bus>
struct BenchApp {
    template<typename... Ds>
    static constexpr bool has = (BenchDetail::in<Ds, Bus> && ...);
    template<typename D>
    using Ref = BenchDetail::Ref<D, Bus>;
    template<typename T, typename... Ds>
    using Maybe = BenchDetail::Maybe<has<Ds...>, T>;

    Bus bus{};

    // Named references into the bus, so the drawing and logging below reads as it did.
    Mux&          mux      = bus.template get<Mux>();
    Ref<Bh1750>   bh1750   = BenchDetail::part<Bh1750>(bus);
    Ref<Veml6030> veml     = BenchDetail::part<Veml6030>(bus);
    Ref<Eeprom>   eeprom   = BenchDetail::part<Eeprom>(bus);
    Ref<Expander> expander = BenchDetail::part<Expander>(bus);
    Ref<SevenSeg> sevenSeg = BenchDetail::part<SevenSeg>(bus);
    Ref<Vibra>    vibra    = BenchDetail::part<Vibra>(bus);
    Ref<Rtc>      rtc      = BenchDetail::part<Rtc>(bus);
    Ref<Gnss>     gnss     = BenchDetail::part<Gnss>(bus);

    // What the parts that are not simply read from need on top of the engine.
    std::optional<std::size_t>     flashBoots;   ///< the chip-flash boot record, where there is one
    Maybe<EepromLogBook, Eeprom>   eepromBook{eeprom};
    Maybe<ExpanderWatch, Expander> expanderWatch{expander};
    Maybe<SevenSegDisplay, SevenSeg> segDisplay{sevenSeg,
                                                HW::segmentCurrent,
                                                HW::segmentPwm,
                                                clearErrorsAfter};
    Maybe<VibraWatch, Vibra>         vibraWatch{vibra};
    Maybe<GnssWatch, Gnss>           gnssWatch{gnss};
    Maybe<RtcSync, Rtc, Gnss>        rtcSync{};
    Maybe<SoilWatch, Soil>           soilWatch{};
    Maybe<ScaleWatch, Scale>         scaleWatch{};

    /// The Bus binds every part behind the switch to it and to its own arbiter for it, and a
    /// gate keeps pointers to both, so an App is never copied.
    BenchApp() = default;

    BenchApp(BenchApp const&)            = delete;
    BenchApp& operator=(BenchApp const&) = delete;

    [[noreturn]] void run();
};

using App = BenchApp<Sensors>;

// The App lives on main()'s stack rather than in .bss, so its size is a stack budget now.
// 15600 bytes when it was first written, with the whole bench of doc/bench-wiring.md on the bus:
// the panels' page RAM (128 x 4, 64 x 6 and 128 x 8 bytes of frame, plus the buffer each page
// is staged into), the memory's 128-byte page in both directions, and fifty-odd devices' engine
// state. The boards of 2026-09-14 add a second 128 x 8, the LCD's four rows of 21 bytes and
// the vibration trace; the LCD 1602 of 2026-09-16 two rows of 17, and the Qwiic boards of the same
// day the receiver's chunk and command buffers, the soil sensor's 128-byte configuration block
// twice (Provision, SetAddress) and the UBX framer. The linker hands the stack whatever RAM is left over
// (Kvasir_SDK/linker/common.ld), which on this board is hundreds of kilobytes, so this is a
// tripwire for an accidental growth rather than a real ceiling.
static_assert(sizeof(App) < HW::Board::appBytes,
              "the bench grew by a lot -- check what was added and the linker's stack size "
              "before raising this");

/// One WS2812 pixel in wire order: the part takes green first, then red, then blue, MSB
/// first, and the PIO program shifts the bytes out in memory order.
struct Grb {
    std::array<std::uint8_t, 3> data{};

    constexpr Grb() = default;

    constexpr Grb(std::uint8_t r,
                  std::uint8_t g,
                  std::uint8_t b)
      : data{g,
             r,
             b} {}
};

/// HSV to RGB, h in degrees, s and v in 0..1.
Grb hsvToRgb(float h,
             float s,
             float v) {
    h                    = std::fmod(h, 360.0f);
    auto const c         = v * s;
    auto const hs        = h / 60.0f;
    auto const x         = c * (1.0f - std::fabs(std::fmod(hs, 2.0f) - 1.0f));
    auto const m         = v - c;
    auto const [r, g, b] = [&]() -> std::array<float, 3> {
        if(hs < 1.0f) { return {c, x, 0.0f}; }
        if(hs < 2.0f) { return {x, c, 0.0f}; }
        if(hs < 3.0f) { return {0.0f, c, x}; }
        if(hs < 4.0f) { return {0.0f, x, c}; }
        if(hs < 5.0f) { return {x, 0.0f, c}; }
        return {c, 0.0f, x};
    }();
    return Grb{static_cast<std::uint8_t>((r + m) * 255.0f),
               static_cast<std::uint8_t>((g + m) * 255.0f),
               static_cast<std::uint8_t>((b + m) * 255.0f)};
}

/// The NeoPixel shows the light level: brightness follows the BH1750 on a log scale
/// (1 lx dim, 1000 lx and above full, where "full" is a quarter of what the part can do,
/// which is plenty on a desk), the hue walks slowly round the wheel so a stuck frame is
/// visible as a stuck colour. Dashes on the panel, i.e. no reading yet, show as dim white.
template<typename A>
Grb pixelFor(std::uint32_t tick,
             A&            app) {
    auto const hue = static_cast<float>(tick % 900U) * 0.4f;   // 360 degrees in 36 s
    if constexpr(A::template has<Bh1750>) {
        if(!app.bh1750.valid()) { return Grb{8, 8, 8}; }
        auto const lux
          = std::max(Kvasir::Units::in(app.bh1750.latest().lux(), Kvasir::Units::si::lux), 1.0f);
        auto const v = std::clamp(std::log10(lux) / 3.0f, 0.05f, 1.0f) * 0.25f;
        return hsvToRgb(hue, 1.0f, v);
    } else {
        return hsvToRgb(hue, 1.0f, 0.1f);
    }
}

/// The segments the stats lines name (Sensors::segmentName: "U", then "0".."7"): 0 in front of
/// the switch, 1 + n behind its channel n; this bench has the one switch, so nine.
static_assert(Sensors::segments == 9,
              "main.cpp's `bus:` line names nine segments");

// -- throughput and errors, per part and per segment ---------------------------------------

/// The rate a part is asked for now, where the firmware asks for something other than its
/// description's Period (which BusRates' nominal is, by design: 100 % is a ceiling):
///
///  - the TMAG5273, read every HW::Tmag5273Period instead of at its 4 ms conversion time;
///  - the SAM-M8Q, whose Stream group is polled every 50 ms but counts a sample only for a poll
///    that found bytes waiting -- about one a second once the receiver sends UBX only -- so its
///    rate is the receiver's, and whatever it is, it is what was asked for.
///
/// Without this the two would be a `rate` line every report and hold the upstream segment and
/// channel 7 far below the 100 % doc/bench-wiring.md section 7 measures against.
template<typename D>
double askedFor(D const&                                    d,
                Kvasir::I2C::BusRates<Sensors>::Part const& p) {
    if constexpr(std::is_same_v<D, Tmag5273>) {
        auto const ms = d.template period<Tmag5273::Chip::Field>().count();
        return ms > 0 ? std::min(p.nominal, 1000.0 / static_cast<double>(ms)) : 0.0;
    } else if constexpr(std::is_same_v<D, Gnss>) {
        return std::min(p.nominal, p.rate);
    } else {
        return p.nominal;
    }
}

/// Throughput and errors as deltas between two reports (Kvasir::I2C::BusRates, SwitchStats):
/// a line per segment, a line per part below 80 % of the rate it is asked for (askedFor) or with
/// an error in the interval, and the switch's share per channel. The first call only takes the
/// baseline.
class BusStats {
public:
    void report(App const&        app,
                Clock::time_point now) {
        auto const seconds = std::chrono::duration<double>(now - last_).count();
        last_              = now;
        bool const primed  = rates_.update(app.bus, std::chrono::duration<double>{seconds});
        static_cast<void>(switches_.update(app.bus.arbiter<0>()));

        // What askedFor() takes off a segment's nominal, for the parts BusRates counted in it.
        std::array<double, Sensors::segments> slower{};
        app.bus.forEach([&](auto const& d) {
            using D           = std::remove_cvref_t<decltype(d)>;
            auto const& p     = rates_.template part<D>();
            auto const  asked = askedFor(d, p);
            if(!primed || !p.answering) { return; }
            if(Sensors::isPart<D>() && !p.writing) {
                slower[Sensors::segmentOf<D>()] += p.nominal - asked;
            }
            if(p.errors != 0 || (asked > 0.0 && p.rate < 0.8 * asked)) {
                UC_LOG_I("rate {} {} at {:#04x}: {:.1f}/s of {:.1f}/s nominal, {} error(s)",
                         Sensors::segmentName(Sensors::segmentOf<D>()),
                         D::Chip::name,
                         D::address,
                         p.rate,
                         asked,
                         p.errors);
            }
        });
        if(!primed) { return; }

        for(std::size_t ch = 0; ch < 8; ++ch) {
            auto const& c = switches_.channel(ch);
            if(c.grants == 0 && c.waits == 0) { continue; }
            UC_LOG_I(
              "switch CH{}: held {:.1f} % of {:.0f} s in {} grant(s); waits behind "
              "CH0..7: {} {} {} {} {} {} {} {}",
              ch,
              100.0 * static_cast<double>(c.held.count()) / (seconds * 1e6),
              seconds,
              c.grants,
              c.waitedBehind[0],
              c.waitedBehind[1],
              c.waitedBehind[2],
              c.waitedBehind[3],
              c.waitedBehind[4],
              c.waitedBehind[5],
              c.waitedBehind[6],
              c.waitedBehind[7]);
        }
        for(std::size_t seg = 0; seg < Sensors::segments; ++seg) {
            auto const& g       = rates_.segment(seg);
            auto const  nominal = g.nominal - slower[seg];
            if(g.parts == 0) { continue; }
            UC_LOG_I(
              "rate {}: {} part(s), {:.1f}/s of {:.1f}/s nominal ({:.0f} %), {} error(s) "
              "in {:.0f} s",
              Sensors::segmentName(seg),
              g.parts,
              g.rate,
              nominal,
              nominal > 0.0 ? 100.0 * g.rate / nominal : 100.0,
              g.errors,
              seconds);
        }
    }

private:
    Kvasir::I2C::BusRates<Sensors>                   rates_{};
    Kvasir::I2C::SwitchStats<Sensors::SwitchArbiter> switches_{};
    Clock::time_point                                last_;
};

/// The longest each part of a loop turn took since the last stats line, so a slow turn can be
/// pinned on what made it slow.
struct TurnPhases {
    enum Phase : std::size_t { io, devices, render, pixel, stats, stack, count };

    std::array<std::uint32_t, count> longestUs{};
    Clock::time_point                mark;

    void begin(Clock::time_point now) { mark = now; }

    void end(Phase phase) {
        auto const now = Clock::now();
        auto const us  = static_cast<std::uint32_t>(
          std::chrono::duration_cast<std::chrono::microseconds>(now - mark).count());
        longestUs[phase] = std::max(longestUs[phase], us);
        mark             = now;
    }
};

template<typename Bus>
void BenchApp<Bus>::run() {
    // "Reset cause: ..." and what the run before this one ended in came from Boot::Report<ParsedLine> before main
    // (Platform.hpp's Runtime in the Startup list): smoke.py begins a boot at that line
    // The health-gated watchdog (PlatformExtrasRp.hpp) was held off before main by Kvasir::Health::Service<>'s
    // runtimeInit: one that already counts - the run before left it armed, or a reboot through the bootrom did -
    // waits for the supervisor's first turn, which arms it (the boot below, the flash record and the wiring scan's
    // start, is longer than its timeout allows); the same runtimeInit named the check the run before starved.
    UC_LOG_D("{}", CMakeGitVersion::fullVersion);
#if I2C_TESTING_ISR_LOG_STRESS
    IsrLogStress::start();
#endif
    UC_LOG_I("board {}: {} at {} Hz",
             HW::Board::name,
             HW::Board::i2cWhere,
             HW::I2c1Config::baudRate);
    // I2C_TESTING_MIXED_CLOCKS: the parts that run at a clock of their own (BenchParts.hpp).
    if constexpr(I2c1::perDeviceClock) {
        bus.forEach([](auto const& d) {
            using D = std::remove_cvref_t<decltype(d)>;
            if constexpr(D::OwnClockHz != 0) {
                UC_LOG_I("i2c{}: {} at {:#04x} clocked at {} Hz",
                         HW::Board::i2cInstance,
                         D::Chip::name,
                         D::address,
                         D::BusHz);
            }
        });
    }
    Platform::logClocks();

    // The boot record in the chip's flash, where the board has one. Before the bus starts,
    // because the write masks interrupts for a few milliseconds.
    flashBoots = Platform::countBoot();
#if I2C_TESTING_COMBO
    // After the flash write, which needs core 1 parked; the USB device is up since Startup.
    Combo::launchCore1();
    Combo::UsbApp::begin();
#endif

    // Before the scan, before anything: what the wire looks like with no traffic on it.
    // A line already low at this point was pulled down by the hardware.
    probeBusLines("at boot, before any traffic");

    // The boot scan probes every address of every segment before the drivers start; the
    // periodic rescans after it leave the parts' addresses alone (Scan above).
    Scan scan{bus};
    scan.start(Scan::Owned::probe);

    // The expander's sixteen pins stay inputs (the driver's Initial for Direction, and the
    // part's reset state) with the internal pull-ups on, so a floating pin reads 1 and a
    // wire to ground reads 0. Set before the device is up: a write group set by the
    // application is what goes out after the bring-up, in place of its Initial, and is put
    // back by itself if the part is ever reset under us.
    if constexpr(has<Expander>) { expander.template set<Chips::Mcp23017::PullUp>(0xFFFF); }

    // The DAC is write-only and its description has no Initial, so without a write nothing
    // would ever go to it and it would count as answering whether it is plugged in or not.
    // Mid-scale is where the part powers up, so this changes nothing on its output.
    if constexpr(has<Mcp47a1>) {
        bus.template get<Mcp47a1>().template set<Chips::Mcp47a1<>::Level>(32);
    }

    // The DS3502 has only ever read tap 0 on this bench, which could be its IVR as well as a
    // read path that does not work. A volatile write of mid-scale, read back by the Position
    // group a period later, tells the two apart in the readings line. Volatile: bring-up has
    // put MODE at 0x80, so this does not touch the IVR.
    if constexpr(has<Ds3502>) {
        bus.template get<Ds3502>().template set<Chips::Ds3502<>::Wiper>(64);
    }

    // The TMAG5273 at a bench rate rather than its conversion time (HW::Tmag5273Period says why).
    // A period set here stands through the part's bring-ups.
    if constexpr(has<Tmag5273>) {
        bus.template get<Tmag5273>().template period<Tmag5273::Chip::Field>(HW::tmag5273Period);
    }

    // Crisp traits: coverage thresholded, not dithered. On glass the dithered edges of a
    // 10 px face read as speckle (seen 2026-09-04); a hard threshold is what small text on
    // a one-bit panel wants.
    Frame<OledWide, WideDisplay, Bus>   wideFrame{panelOf<OledWide>(bus)};
    Frame<OledSmall, SmallDisplay, Bus> smallFrame{panelOf<OledSmall>(bus)};
    Frame<OledBig, BigDisplay, Bus>     bigFrame{panelOf<OledBig>(bus)};
    Frame<OledBlack, BlackDisplay, Bus> blackFrame{panelOf<OledBlack>(bus)};

    // Two pixel buffers: the DMA reads one while the next is computed. The driver holds
    // no pixel memory; the span handed to send() must stay put until ready() again.
    std::array<Grb, 2> pixelBuffers{};
    std::size_t        pixelIndex = 0;
    std::uint32_t      pixelTick  = 0;

    auto const                     start              = Clock::now();
    auto                           nextFrame          = start;
    auto                           nextSmallFrame     = start + framePeriod / 4;
    auto                           nextBigFrame       = start + 2 * framePeriod / 4;
    auto                           nextBlackFrame     = start + 3 * framePeriod / 4;
    [[maybe_unused]] std::uint32_t renderWideUs       = 0;
    std::uint32_t                  renderSmallUs      = 0;
    std::uint32_t                  renderFrames       = 0;
    std::array<std::uint32_t, 4>   lastPages          = {};   // page writes per panel, last line
    auto                           nextLed            = start;
    auto                           nextPixel          = start;
    auto                           nextStats          = start + statsPeriod;
    auto                           nextHealth         = start + statsPeriod;
    auto                           nextScan           = start + rescanEvery;
    bool                           ledState           = false;
    std::uint32_t                  lastResuscitations = 0;
    auto                           nextProbe          = start;
    bool                           sdaSeenHigh        = false;   // since the last stats line
    bool                           sclSeenHigh        = false;
    auto                           lastRecoveries     = I2c1::Recovery::recoveries();
    auto                           lastResusLogged    = I2c1::resuscitations();
    BusStats                       busStats{};
    Maybe<Dht20Watch, Dht20>       dht20Watch{};
    Maybe<LcdPage, Lcd>            lcdPage{};
    Maybe<ClimateLcd, Lcd1602>     climateLcd{};
    WidePager                      pager{};
    auto                           lastTurn      = start;
    std::uint32_t                  longestTurnUs = 0;   // since the last stats line
#if I2C_TESTING_COMBO
    std::uint32_t comboPartsUp   = 0;   // what core 1 is told, from the last stats line
    std::uint32_t comboBusErrors = 0;
#endif
    std::uint32_t          turns = 0;   // since the last stats line
    TurnPhases             phases{};
    Platform::DriverFaults lastFaults{};
    // The TLV493D-A1B6 can stop converting and go on answering with its last frame: on this bench
    // it returned one and the same frame through three firmware flashes (2026-09-14) -- a flash
    // resets the RP2350, not the part, and the part has no reset pin. Short of cutting its power,
    // Infineon's way out is a general call, sent on channel 6 once the part has been answering for
    // 1 s without a new frame -- twenty readouts, each of which should have stepped the frame
    // counter; after a bring-up its first frame comes within ~0.55 s (one rejected Configure run,
    // then the next) -- and its Configure group has it measuring again within half a second. At
    // most once per 10 s, so a part that will not come back is not reset in a loop.
    if constexpr(has<Rtc>) {
        static_cast<void>(rtc.template set<Chips::Rv8803<>::Offset>(HW::rtcOffsetSteps));
    }
    Maybe<Kvasir::I2C::StallWatch<Tlv493d, Chips::Tlv493d::Field>, Tlv493d, ResetCh6> tlvStall{1s,
                                                                                               10s};
    // And it can be there without being at its address: a general call re-reads its address pin,
    // and a bus recovery's clocks with SDA low are one to it, so after a recovery on channel 6 it
    // sits at 0x1F (seen all through 2026-09-19). The same general call, with SDA high, brings it
    // back to 0x5E; asked for after 2 s of silence, at most every 10 s. A part that is really
    // gone costs one unanswered byte on channel 6 every 10 s.
    Maybe<Kvasir::I2C::AbsentWatch<Tlv493d>, Tlv493d, ResetCh6> tlvLost{2s, 10s};
#ifdef I2C_TESTING_WIRETAP
    static constexpr std::uint32_t TapDumps = 5;
    std::uint32_t                  tapDumps{};
    std::uint32_t                  tapLostSeen{};
    std::uint32_t                  tapStuckSeen{};
    bool                           tapQualityShown = false;
    UC_LOG_I("wire tap on core 1: {}", BenchTap::start());
#endif
    bool started = false;   // the drivers wait for the wiring scan to finish

    while(true) {
        auto const now = Clock::now();

        // How long a turn of this loop can take: every device is only asked to move on once
        // per turn, so a slow turn is latency for the fast ones, and the bus driver's timeout
        // is checked no more often than this either.
        longestTurnUs = std::max(
          longestTurnUs,
          static_cast<std::uint32_t>(
            std::chrono::duration_cast<std::chrono::microseconds>(now - lastTurn).count()));
        lastTurn = now;
        ++turns;
        phases.begin(now);

        // every Startup entry's per-turn work, in list order: the stack check, the bus, the NeoPixel where the board
        // has one, then the health supervisor's turn after the bus check's beat (Platform::BusProgress,
        // Kvasir::Health::Service<>; their Extends, Port/Extends.hpp)
        Startup::run<Kvasir::Hook::MainLoop>();
        scan.turn();
        // the bus check's second rung (PlatformExtrasRp.hpp BusHealth::onStarved): every part forgets and starts
        // over, then the block is reset - in this order, so late callbacks of the old requests are dropped
        if(Platform::busRestartRequested) {
            Platform::busRestartRequested = false;
            UC_LOG_W("health: bus check rung 2: restarting every part and the I2C block");
            bus.restart();
            I2c1::reset();
        }
#if I2C_TESTING_COMBO
        Combo::UsbApp::turn();
        Combo::publish(turns, comboPartsUp, comboBusErrors);   // counted at the stats line
#endif
        phases.end(TurnPhases::io);

        // A line counts as held low only if no turn of the loop between two stats lines saw
        // it high. SDA is low for whole bytes of an ordinary transfer -- a black OLED page is
        // milliseconds of zeros -- so one look at the moment of the stats line says nothing.
        sdaSeenHigh = sdaSeenHigh || I2c1::Recovery::sdaIsHigh();
        sclSeenHigh = sclSeenHigh || I2c1::Recovery::sclIsHigh();

        // The boot scan runs alone, before the drivers, so that its lines are the bus as found
        // and not the bus with every driver's bring-up interleaved. Until the drivers start the
        // switch is the only part that runs: the scan claims it for every segment. After that
        // the drivers keep running through the rescans, which take their turn at the switch.
        if(!started) { bus.template turnOf<Mux>(); }   // the set's engine, not the table's
        if(!started && scan.scanned()) {
            started = true;
            UC_LOG_I("starting the bus: {} parts of the list {}", Bus::parts, benchName);
            if constexpr(has<OledWide, OledSmall, OledBig, OledBlack, Lcd, Lcd1602>) {
                UC_LOG_I(
                  "OLEDs {}x{} (channel 7), {}x{} (column offset {}), {}x{} (channel 5), {}x{} "
                  "(channel 1); LCDs {}x{} (channel 7), {}x{} (channel 2)",
                  WideDisplay::width,
                  WideDisplay::height,
                  SmallDisplay::width,
                  SmallDisplay::height,
                  HW::OledSmallConfig::columnOffset,
                  BigDisplay::width,
                  BigDisplay::height,
                  BlackDisplay::width,
                  BlackDisplay::height,
                  Chips::Lcd2004::columnCount,
                  Chips::Lcd2004::lineCount,
                  Chips::Lcd1602::columnCount,
                  Chips::Lcd1602::lineCount);
            }
        }

        if(started) {
            bus.turn();
            if constexpr(has<Tlv493d, ResetCh6>) {
                auto const& tlv = bus.template get<Tlv493d>();
                if(tlvStall.turn(tlv, now)) {
                    UC_LOG_W(
                      "TLV493D: answering, but no new frame for {} ({} unchanged readouts) -- "
                      "general call 0xFF on channel 6, reset #{}",
                      std::chrono::duration_cast<std::chrono::milliseconds>(tlvStall.stalled()),
                      tlv.template unchanged<Chips::Tlv493d::Field>(),
                      tlvStall.stalls());
                    bus.template get<ResetCh6>().template set<Chips::GeneralCall::Command>(0xFF);
                }
                if(tlvLost.turn(tlv, now)) {
                    UC_LOG_W(
                      "TLV493D: not answering at {:#04x} for 2 s -- general call 0xFF on "
                      "channel 6, in case it sits at its other address ({})",
                      Tlv493d::address,
                      tlvLost.count());
                    bus.template get<ResetCh6>().template set<Chips::GeneralCall::Command>(0xFF);
                }
            }
            if constexpr(has<Vibra>) { vibraWatch.turn(); }
            if constexpr(has<Dht20>) { dht20Watch.turn(bus.template get<Dht20>()); }
            if constexpr(has<Gnss>) { gnssWatch.turn(now); }
#ifdef I2C_TESTING_WIRETAP
            // cmake -DI2C_TESTING_WIRETAP=ON (release_log: the sanitize build's recorder is too
            // slow): core 1 records every edge of SDA and SCL, frozen at the first UBX frame
            // lost, and the wire as it was goes out as TAP| lines for wiretap/wiretap_decode.py
            // -- beside GnssWatch's dump of the bytes the controller made of it.
            if(!tapQualityShown && now.time_since_epoch() > 20s) {
                // Is the recorder fast enough in this build? 600 edges of whatever is going on.
                tapQualityShown = true;
                BenchTap::freeze();
                BenchTap::dump<Clock>(600, static_cast<std::uint32_t>(HW::clockSpeedValue), [&] {
                    I2c1::turn();
                    bus.turn();
                });
                BenchTap::resume();
            }
            // Or at an SDA stuck while idle: a held line has no edges, so the ring still ends
            // with what was on the wire before it. Re-armed after each dump, up to TapDumps
            // events a run (-DI2C_TESTING_WIRETAP_ON_STUCK_ONLY: only the stuck lines).
            {
                bool const lost  = gnssWatch.ubx().bad() != tapLostSeen;
                bool const stuck = I2c1::Recovery::idleStuck() != tapStuckSeen;
    #if defined(I2C_TESTING_WIRETAP_ON_STUCK_ONLY)
                bool const fire = stuck;
    #else
                bool const fire = lost || stuck;
    #endif
                tapLostSeen  = gnssWatch.ubx().bad();
                tapStuckSeen = I2c1::Recovery::idleStuck();
                if(fire && tapDumps < TapDumps) {
                    BenchTap::freeze();
                    ++tapDumps;
                    UC_LOG_I("wire tap frozen at {} #{}",
                             stuck ? std::string_view{"an SDA stuck while idle"}
                                   : std::string_view{"a UBX frame lost"},
                             tapDumps);
                    BenchTap::dump<Clock>(15600,
                                          static_cast<std::uint32_t>(HW::clockSpeedValue),
                                          [&] {
                                              I2c1::turn();
                                              bus.turn();
                                          });
                    BenchTap::resume();
                }
            }
#endif
            if constexpr(has<Rtc, Gnss>) { rtcSync.turn(rtc, gnssWatch, now); }
            if constexpr(has<Soil>) { soilWatch.turn(bus.template get<Soil>()); }
            if constexpr(has<Scale>) { scaleWatch.turn(bus.template get<Scale>()); }
            if constexpr(has<Lcd>) { lcdPage.turn(*this, now); }
            if constexpr(has<Lcd1602>) { climateLcd.turn(*this, now); }

            // What the parts that are not simply read from need on top of the engine: the
            // memory's read-write-verify walk, the expander's change log, and the digits,
            // which follow whichever page the wide panel is showing.
            if constexpr(has<Eeprom>) { eepromBook.turn(now); }
            if constexpr(has<Expander>) { expanderWatch.turn(); }
            pager.turn(*this, now);
            if constexpr(has<SevenSeg>) {
                segDisplay.setDigits(segFor(pager.page(), *this));
                segDisplay.update(now);
            }
            phases.end(TurnPhases::devices);
#if I2C_TESTING_COMBO
            Combo::UsbApp::turn();   // USB gets a turn after every phase, not one per loop turn
#endif

            // Nothing is drawn while a module is absent or still sending. The draw time of the
            // two bench panels is kept for the stats line: this board is where the library's
            // mono path (MonoCanvas, dithered edges) is measured.
            //
            // One panel per turn, a quarter of a frame apart: drawn in the same turn, three of
            // them made that turn ~6 ms, and a part behind the switch on a 10 ms period lost
            // samples to turns that long (2026-09-14).
            if(now >= nextFrame) {
                nextFrame = now + framePeriod;
                if constexpr(has<OledWide>) {
                    auto const t0 = Clock::now();
                    static_cast<void>(wideFrame.frame(
                      [&](auto& c) { drawWide(c, wideFrame.frames(), pager.page(), *this); }));
                    renderWideUs += static_cast<std::uint32_t>(
                      std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - t0)
                        .count());
                    ++renderFrames;
                }
            } else if(now >= nextSmallFrame) {
                nextSmallFrame = now + framePeriod;
                if constexpr(has<OledSmall, Veml6030>) {
                    auto const t0 = Clock::now();
                    static_cast<void>(
                      smallFrame.frame([&](auto& c) { drawSmall(c, smallFrame.frames(), *this); }));
                    renderSmallUs += static_cast<std::uint32_t>(
                      std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - t0)
                        .count());
                }
            } else if(now >= nextBigFrame) {
                nextBigFrame = now + framePeriod;
                if constexpr(has<OledBig>) {
                    static_cast<void>(bigFrame.frame([&](auto& c) { drawBig(c, *this); }));
                }
            } else if(now >= nextBlackFrame) {
                nextBlackFrame = now + framePeriod;
                if constexpr(has<Vibra>) { vibraWatch.closeFrame(); }
                if constexpr(has<OledBlack>) {
                    static_cast<void>(blackFrame.frame([&](auto& c) { drawNew(c, *this); }));
                }
            }
        }

        phases.end(TurnPhases::render);
#if I2C_TESTING_COMBO
        Combo::UsbApp::turn();   // USB gets a turn after every phase, not one per loop turn
#endif

        if(now >= nextPixel && Platform::NeoPixel::ready()) {
            nextPixel                = now + pixelPeriod;
            pixelIndex               = (pixelIndex + 1) % pixelBuffers.size();
            pixelBuffers[pixelIndex] = pixelFor(pixelTick++, *this);
            static_cast<void>(
              Platform::NeoPixel::send(std::span<Grb>{&pixelBuffers[pixelIndex], 1}));
        }

        phases.end(TurnPhases::pixel);

        if constexpr(HW::hasLed) {   // the Pico 2 W's LED is the radio's: no pin to blink
            if(now >= nextLed) {
                nextLed  = now + ledPeriod;
                ledState = !ledState;
                if(ledState) {
                    apply(set(HW::Pin::led{}));
                } else {
                    apply(clear(HW::Pin::led{}));
                }
            }
        }

        if(now >= nextStats) {
            nextStats = now + statsPeriod;
            Platform::statsAlive();
            // The bus in one line every time, and one line per device -- what it is, where,
            // present, up, samples, errors, walked out of the Bus -- every HealthEvery.
            {
                [[maybe_unused]] auto const counts = bus.counts();   // for the log only
#if I2C_TESTING_COMBO
                comboPartsUp   = counts.answeringAll;
                comboBusErrors = bus.errors();
#endif
                UC_LOG_I(
                  "bus: {} of {} parts up, {} errors; up per segment U {} | 0 {} | 1 {} | "
                  "2 {} | 3 {} | 4 {} | 5 {} | 6 {} | 7 {}; longest loop turn {} us",
                  counts.answeringAll,
                  Sensors::parts,
                  bus.errors(),
                  counts.answering[0],
                  counts.answering[1],
                  counts.answering[2],
                  counts.answering[3],
                  counts.answering[4],
                  counts.answering[5],
                  counts.answering[6],
                  counts.answering[7],
                  counts.answering[8],
                  longestTurnUs);
                longestTurnUs = 0;
#if I2C_TESTING_ISR_LOG_STRESS
                IsrLogStress::report();
#endif
                // Where a slow turn goes, and what the I2C interrupt waited: a request's wait
                // for its first interrupt, and the longest gap between two of one request's.
                [[maybe_unused]] auto const latency = I2c1::takeLatency();
                // The mean turn is what a part behind the switch pays per step of its script
                // (a claim, then the completion seen a turn later); the longest is the worst.
                UC_LOG_I(
                  "loop: {} turns, mean {} us | longest io {} us, devices {} us, render {} us, "
                  "pixel {} us, stats {} us, stack {} us | i2c{} waited {} us for a first "
                  "interrupt, {} us between two",
                  turns,
                  static_cast<std::uint32_t>(
                    std::chrono::duration_cast<std::chrono::microseconds>(statsPeriod).count())
                    / std::max(turns, std::uint32_t{1}),
                  phases.longestUs[TurnPhases::io],
                  phases.longestUs[TurnPhases::devices],
                  phases.longestUs[TurnPhases::render],
                  phases.longestUs[TurnPhases::pixel],
                  phases.longestUs[TurnPhases::stats],
                  phases.longestUs[TurnPhases::stack],
                  HW::Board::i2cInstance,
                  latency.firstIsrUs,
                  latency.isrGapUs);
                phases.longestUs = {};
                turns            = 0;
                if constexpr(I2c1::perDeviceClock) {
                    UC_LOG_I("i2c{}: {} clock switch(es) since boot",
                             HW::Board::i2cInstance,
                             I2c1::clockSwitches());
                }
                if constexpr(I2c1::busFeatures.counters) {
                    static std::uint32_t lastTransfers{};
                    auto const           transfers = I2c1::transfers();
                    UC_LOG_I("i2c{}: {} transfer(s) since boot, {} in the last {} s",
                             HW::Board::i2cInstance,
                             transfers,
                             transfers - lastTransfers,
                             std::chrono::duration_cast<std::chrono::seconds>(statsPeriod).count());
                    lastTransfers = transfers;
                }
            }
            if(now >= nextHealth) {
                nextHealth = now + healthEvery;
                bus.logHealth();
                busStats.report(*this, now);
                if constexpr(has<Iis2dulpx>) {
                    auto const gaps = bus.template get<Iis2dulpx>()
                                        .template takeGaps<Chips::Iis2dulpx<>::Motion>();
                    UC_LOG_I(
                      "IIS2DULPX: longest gap between samples {}, {} gap(s) of two periods or more",
                      gaps.longest,
                      gaps.late);
                }
                bus.forEach([this](auto const& d) { Views::log(*this, d); });

                // The two boards of 2026-09-16 in front of the switch, which Views::log leaves to
                // main.cpp: every HealthEvery like the parts behind it rather than every
                // StatsPeriod, since neither changes much within a minute.
                if constexpr(has<Rtc, Gnss>) {
                    if(rtc.valid()) {
                        [[maybe_unused]] auto const& t   = rtc.latest();
                        [[maybe_unused]] auto const  hms = t.hms();
                        UC_LOG_I(
                          "RV-8803: {}-{:02}-{:02} {:02}:{:02}:{:02}.{:02} UTC, time {}, "
                          "compensation {}, offset {} step(s); {} set(s) from GNSS",
                          static_cast<int>(t.date.year()),
                          static_cast<unsigned>(t.date.month()),
                          static_cast<unsigned>(t.date.day()),
                          hms.hours().count(),
                          hms.minutes().count(),
                          hms.seconds().count(),
                          hms.subseconds().count(),
                          std::string_view{t.valid ? "valid" : "NOT VALID (V2F)"},
                          std::string_view{t.compensated ? "running" : "interrupted (V1F)"},
                          rtc.state().offset,
                          rtcSync.sets());
                        if(rtcSync.compared()) {
                            UC_LOG_I("RV-8803: GNSS UTC minus the clock {}", rtcSync.drift());
                        }
                    }
                }
                if constexpr(has<Gnss>) {
                    if(gnssWatch.hasPvt()) {
                        [[maybe_unused]] auto const& p = gnssWatch.pvt();
                        // Degrees from the integer microdegrees, as a double: a float has seven digits.
                        UC_LOG_I(
                          "SAM-M8Q: fix {}{}, {} satellite(s), {:.6f} {:.6f}, hAcc {:.1f} m, "
                          "{:.1f} m above sea level; {} frame(s), {} NAV-PVT, {} bad checksum(s), "
                          "{} oversize, CFG ACK {} NAK {}",
                          p.fixType,
                          std::string_view{p.fixOk ? "" : " (not OK)"},
                          p.numSv,
                          static_cast<double>(Kvasir::Units::value(p.lat)) / 1e6,
                          static_cast<double>(Kvasir::Units::value(p.lon)) / 1e6,
                          Kvasir::Units::in(p.hAcc, Kvasir::Units::si::metre),
                          Kvasir::Units::in(p.hMsl, Kvasir::Units::si::metre),
                          gnssWatch.ubx().frames,
                          gnssWatch.navPvts(),
                          gnssWatch.ubx().badChecksum,
                          gnssWatch.ubx().oversize,
                          gnssWatch.acks(),
                          gnssWatch.naks());
                    } else if(gnss.answering()) {
                        UC_LOG_I(
                          "SAM-M8Q: no NAV-PVT yet; {} frame(s), {} bad checksum(s), {} "
                          "oversize, CFG ACK {} NAK {}",
                          gnssWatch.ubx().frames,
                          gnssWatch.ubx().badChecksum,
                          gnssWatch.ubx().oversize,
                          gnssWatch.acks(),
                          gnssWatch.naks());
                    }
                }
            }
            // The readings themselves, which are the chip's own business and not the bus's.
            if constexpr(has<Bh1750, Veml6030>) {
                UC_LOG_I(
                  "BH1750: {:.1f} lx (raw {}) | VEML6030: {:.1f} lx, white {:.1f} lx "
                  "(raw {}/{}{})",
                  Kvasir::Units::in(bh1750.latest().lux(), Kvasir::Units::si::lux),
                  bh1750.latest().raw,
                  Kvasir::Units::in(veml.latest().lux(), Kvasir::Units::si::lux),
                  Kvasir::Units::in(veml.latest().whiteLux(), Kvasir::Units::si::lux),
                  veml.latest().als,
                  veml.latest().white,
                  std::string_view{veml.latest().saturated() ? ", SATURATED" : ""});
            }
            // The three parts added on 2026-09-09, each with the reading that says whether
            // it is doing its job rather than merely acknowledging its address.
            if constexpr(has<Expander>) {
                if(expander.valid()) {
                    UC_LOG_I("MCP23017: pins {:#06x}, {} change(s) since reset",
                             expander.latest().port,
                             expanderWatch.changes());
                }
            }
            if(flashBoots) { UC_LOG_I("flash boot record: boot {}", *flashBoots); }
            Platform::logClockFaults();
            if constexpr(has<Eeprom>) {
                UC_LOG_I("CAT24C512: boot {}, book {}, verify {}, {} read-back(s), {} bad",
                         eepromBook.boots(),
                         std::string_view{eepromBook.hadBook() ? "found" : "new"},
                         std::string_view{eepromBook.verified() ? "ok" : "pending"},
                         eepromBook.reads(),
                         eepromBook.mismatches());
            }
            if constexpr(has<SevenSeg>) {
                if(sevenSeg.valid()) {
                    UC_LOG_I(
                      "PCA9956B: mode2 {:#04x}{}{}, {} LEDOUT write(s)",
                      sevenSeg.template latest<HW::Pca9956b::Status>().mode2,
                      std::string_view{sevenSeg.template latest<HW::Pca9956b::Status>().error()
                                         ? ", LED ERROR"
                                         : ""},
                      std::string_view{
                        sevenSeg.template latest<HW::Pca9956b::Status>().overTemperature()
                          ? ", OVERTEMP"
                          : ""},
                      segDisplay.updates());
                    // Which outputs the flag is about, as masks: bit n is LEDn, and digit d is
                    // LED 8d..8d+7 -- seven segments, then the decimal point.
                    if(auto const& e = sevenSeg.template latest<HW::Pca9956b::Errors>();
                       e.open() != 0 || e.shorted() != 0)
                    {
                        UC_LOG_W("PCA9956B: open outputs {:#08x}, shorted outputs {:#08x}",
                                 e.open(),
                                 e.shorted());
                    }
                }
            }
            // The two facts that tell a wedged wire from a wedged driver: whether the bus
            // is in its recovery sequence, and whether something on the chain is holding
            // SDA down. Logged only when one of them says something is wrong, so on a
            // healthy bus this line never appears at all.
            // A dead bus has no traffic to disturb, so this is the moment to take the
            // lines over and measure them. Rate-limited: it is disruptive on a live bus,
            // and the condition can stand for minutes.
            if(I2c1::resuscitations() != lastResuscitations && now >= nextProbe) {
                lastResuscitations = I2c1::resuscitations();
                nextProbe          = now + 15s;
                probeBusLines("bus dead");
            }

            // Logged only when something is actually wrong: a line no turn of the loop saw high
            // for a whole StatsPeriod, the recovery sequence running, a run of failures, or a
            // recovery or resuscitation since the last line. The old test -- one look at the
            // lines, and the counters being non-zero at all -- caught ordinary transfers
            // several times a minute on a bus of 28 parts (2026-09-14), and once anything had
            // been recovered it repeated every two seconds for good.
            {
                auto const recoveries = I2c1::Recovery::recoveries();
                auto const resus      = I2c1::resuscitations();
                if(!sdaSeenHigh || !sclSeenHigh || I2c1::isRecovering()
                   || I2c1::consecutiveFailures() != 0 || recoveries != lastRecoveries
                   || resus != lastResusLogged)
                {
                    UC_LOG_W(
                      "i2c{}: SDA {}, SCL {}, recovering {}, {} recovery attempt(s), "
                      "{} fail(s) in a row, {} resuscitation(s)",
                      HW::Board::i2cInstance,
                      std::string_view{sdaSeenHigh ? "high" : "HELD LOW"},
                      std::string_view{sclSeenHigh ? "high" : "HELD LOW"},
                      I2c1::isRecovering(),
                      recoveries,
                      I2c1::consecutiveFailures(),
                      resus);
                    lastRecoveries  = recoveries;
                    lastResusLogged = resus;
                }
                sdaSeenHigh = false;
                sclSeenHigh = false;
            }
            // The driver's fault counters, whenever one has moved: numbers that neither the
            // fault log's rate limiter nor a full RTT buffer can drop. With a new timeout among
            // them, what the block looked like when the last one happened (the driver's line).
            if(auto const faults = Platform::DriverFaults::read(); faults != lastFaults) {
                UC_LOG_W(
                  "i2c{} faults since boot: {} timeout(s), {} SDA low after an abort, {} SDA "
                  "stuck while idle, {} recovery sequence(s), {} request(s) drained, {} "
                  "disable wait(s) run out, {} spurious interrupt(s)",
                  HW::Board::i2cInstance,
                  faults.timeouts,
                  faults.sdaLowAfterAbort,
                  faults.idleStuck,
                  faults.recoveries,
                  faults.drained,
                  faults.waitsExhausted,
                  faults.spuriousIsr);
                if(faults.timeouts != lastFaults.timeouts) { I2c1::logLastTimeout(); }
                lastFaults = faults;
            }
            if constexpr(has<OledWide, OledSmall, OledBig, OledBlack>) {
                if(renderFrames > 0) {
                    UC_LOG_I("oled render: wide {} us, small {} us per frame ({} frames)",
                             renderWideUs / renderFrames,
                             renderSmallUs / renderFrames,
                             renderFrames);
                    renderWideUs = renderSmallUs = renderFrames = 0;
                }
                // The pages each panel put on the wire since the last line. Only a page whose bytes
                // changed goes out (MonoPanel.hpp), so this is the displays' real share of the bus,
                // which the frame counts below do not say.
                {
                    std::array<std::uint32_t, 4> const pages{
                      bus.template get<OledWide>().template writes<OledWide::Chip::Page>(),
                      bus.template get<OledSmall>().template writes<OledSmall::Chip::Page>(),
                      bus.template get<OledBig>().template writes<OledBig::Chip::Page>(),
                      bus.template get<OledBlack>().template writes<OledBlack::Chip::Page>()};
                    UC_LOG_I("oled pages sent: wide {} | small {} | big {} | black {}",
                             pages[0] - lastPages[0],
                             pages[1] - lastPages[1],
                             pages[2] - lastPages[2],
                             pages[3] - lastPages[3]);
                    lastPages = pages;
                }
            }
            if constexpr(has<OledWide, OledSmall, OledBig, OledBlack>) {
                // present/errors for both panels are in the bus's own lines above; what is left
                // is what the bus cannot know -- how many frames each renderer has drawn.
                UC_LOG_I(
                  "oled frames: wide {} | small {} | 0.96\" {} | black {} | scans {} | wide page "
                  "{} of "
                  "{} "
                  "({}){}, knob turns {} clicks {}",
                  wideFrame.frames(),
                  smallFrame.frames(),
                  bigFrame.frames(),
                  blackFrame.frames(),
                  scan.scans(),
                  pager.page(),
                  WidePager::count,
                  pageName(*this, pager.page()),
                  std::string_view{pager.manual(now) ? ", held by the knob" : ""},
                  pager.turns(),
                  pager.clicks());
            } else {
                UC_LOG_I("scans {} | page {} of {} ({})",
                         scan.scans(),
                         pager.page(),
                         WidePager::count,
                         pageName(*this, pager.page()));
            }
        }

        phases.end(TurnPhases::stats);
#if I2C_TESTING_COMBO
        Combo::UsbApp::turn();   // USB gets a turn after every phase, not one per loop turn
#endif

        if(now >= nextScan) {
            nextScan = now + rescanEvery;
            scan.start();
        }

        phases.end(TurnPhases::stack);   // the stack check itself runs in the MainLoop hook
    }
}
}   // namespace

int main() {
    // The whole bench on the stack: every device on the bus, three pieces of state over them and the
    // two frames. Nothing in the engine has to find any of it by name.
    App app{};
    app.run();
}

template struct Kvasir::Startup::Start<Startup>;
