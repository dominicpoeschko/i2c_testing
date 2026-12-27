#pragma once
#include "ApplicationConfig.hpp"
//

#include "Fonts.hpp"
#include "Pages.hpp"
#include "Parts.hpp"
#include "Readings.hpp"
#include "gfx/Display.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <string_view>

// -- the panels and the LCD: what main.cpp's loop draws -------------------------------------------
//
// The overview and the pages of the four parts with more to show than two rows (picked by
// PartView in main.cpp) on the 128 x 32, the whole bench on the 0.96" panel, the parts of
// 2026-09-14 on the black one, the VEML6030 on the 64 x 48, and the LCD. Each takes the App it
// draws from as a template parameter, so nothing here needs main.cpp but what it is handed.

// -- the 128 x 32 panel: the pages main.cpp draws itself ------------------------------------
//
// Pages.hpp has the page list (the overview, then one per device), the header and row
// helpers and the generic device page; these four parts have more to show than two rows of
// a reading, so their pages are here. WidePager in main.cpp turns the pages, and its PartView picks these.

/// The MCP23017: the sixteen inputs as a word and as a bar of sixteen cells, a filled cell
/// being a pin that reads high. Nothing is wired to them, so with the pull-ups on the bar
/// is solid until a wire goes to ground -- which is the whole demonstration.
template<typename C,
         typename AppT>
void drawPortsPage(C&    s,
                   AppT& app) {
    auto const on = gfx::Mono::lit();
    Pages::drawHeader(s, app.expander);

    Fonts::SmallLine one{};
    one.push(Fonts::small("in 0x"));
    Pages::pushHex(one, app.expander.valid() ? app.expander.latest().port : 0xFFFFU, 4);
    one.push(Fonts::small("  chg "));
    one.pushInt(static_cast<int>(app.expanderWatch.changes()));
    Pages::drawRow(s, 1, one);

    // Sixteen cells of seven pixels on an eight pixel pitch: 128 across, exactly.
    auto const pins = app.expander.valid() ? app.expander.latest().port : std::uint16_t{0};
    for(int bit = 0; bit < 16; ++bit) {
        auto const x  = bit * 8;
        auto const hi = ((pins >> static_cast<unsigned>(bit)) & 1U) != 0;
        if(hi && app.expander.valid()) {
            s.fillRect(x, Pages::rowY[2], 7, 9, on);
        } else {
            s.rect(x, Pages::rowY[2], 7, 9, on);
        }
    }
}

/// The CAT24C512: what the log book in its last page says, and how the read-backs are
/// going. `verify` is the one line that says the part actually stores what it is given.
template<typename C,
         typename AppT>
void drawMemoryPage(C&    s,
                    AppT& app) {
    Pages::drawHeader(s, app.eeprom);

    Fonts::SmallLine one{};
    one.push(Fonts::small("boot "));
    one.pushInt(static_cast<int>(app.eepromBook.boots()));
    one.push(Fonts::small("  page 0x"));
    Pages::pushHex(one, eepromLogPage, 4);
    Pages::drawRow(s, 1, one);

    Fonts::SmallLine two{};
    two.push(app.eepromBook.verified() ? Fonts::small("verify ok") : Fonts::small("verify --"));
    two.push(Fonts::small(" rd "));
    two.pushInt(static_cast<int>(app.eepromBook.reads()));
    two.push(Fonts::small(" bad "));
    two.pushInt(static_cast<int>(app.eepromBook.mismatches()));
    Pages::drawRow(s, 2, two);
}

/// The PCA9956B: what the LED driver is being told, and what it says back. MODE2's ERROR
/// flag is the part reporting an open or shorted segment, which is worth a line of its own
/// on a display made of twenty-four of them.
template<typename C,
         typename AppT>
void drawLedPage(C&    s,
                 AppT& app) {
    Pages::drawHeader(s, app.sevenSeg);

    Fonts::SmallLine one{};
    one.push(Fonts::small("7seg 3 digits "));
    one.pushInt(Kvasir::Units::value(app.segDisplay.current()));
    one.push(Fonts::small("mA"));
    Pages::drawRow(s, 1, one);

    Fonts::SmallLine two{};
    if(app.sevenSeg.valid()) {
        two.push(app.sevenSeg.template latest<HW::Pca9956b::Status>().error()
                   ? Fonts::small("LED FAULT")
                   : Fonts::small("segments ok"));
        if(app.sevenSeg.template latest<HW::Pca9956b::Status>().overTemperature()) {
            two.push(Fonts::small(" HOT"));
        }
    } else {
        two.push(Fonts::small("no status"));
    }
    two.push(Fonts::small(" upd "));
    two.pushInt(static_cast<int>(app.segDisplay.updates()));
    Pages::drawRow(s, 2, two);
}

/// The whole bus on three rows: how many parts are up in all, then per segment -- `U` in
/// front of the switch, `0:`..`7:` its channels. A cell per part does not fit 128 x 32 any
/// more; the 0.96" panel has one (drawBig).
template<typename C,
         typename AppT>
void drawOverviewPage(C&    s,
                      AppT& app) {
    auto const on     = gfx::Mono::lit();
    auto const counts = app.bus.counts();

    Fonts::SmallLine head{};
    head.push(Fonts::small("UP "));
    head.pushInt(static_cast<int>(counts.answeringAll));
    head.push(Fonts::small("/"));
    head.pushInt(static_cast<int>(Sensors::parts));
    head.push(Fonts::small("  err "));
    head.pushInt(static_cast<int>(app.bus.errors()));
    gfx::Text::draw(s, {0, Pages::rowY[0]}, head, on, gfx::Anchor::topLeft());

    // "U4 0:1 1:0 2:6 3:0" over "4:0 5:0 6:2 7:0".
    for(std::size_t row = 0; row < 2; ++row) {
        Fonts::SmallLine line{};
        auto const       first = row == 0 ? std::size_t{0} : std::size_t{5};
        auto const       last  = row == 0 ? std::size_t{5} : Sensors::segments;
        for(auto seg = first; seg < last; ++seg) {
            if(seg != first) { line.push(Fonts::small(" ")); }
            if(seg == 0) {
                line.push(Fonts::small("U"));
            } else {
                line.pushInt(static_cast<int>(seg - 1));
                line.push(Fonts::small(":"));
            }
            line.pushInt(static_cast<int>(counts.answering[seg]));
        }
        Pages::drawRow(s, 1 + row, line);
    }
}

/// The 0.96" panel: every part on the bus, a row per segment -- in front of the switch on
/// top, then channels 0..7 -- and a cell per part in the Bus's order, filled while it is up.
/// The row order and the cell order are doc/bench-wiring.md's table, so a hollow cell is a
/// board to go and look at. The count of parts up stands on the right.
template<typename C,
         typename AppT>
void drawBig(C&    s,
             AppT& app) {
    auto const on  = gfx::Mono::lit();
    auto const off = gfx::Mono::unlit();
    s.clear(off);

    // Nine rows of seven pixels fill the 64 exactly. The cells have the left-hand 91 px -- the
    // right-hand 36 are the numbers' -- on the pitch the fullest row needs: 13 px up to seven
    // cells, 7 px for the twelve of channel 0.
    static constexpr int pitch = [] {
        std::array<int, Sensors::segments> count{};
        int                                most = 1;
        for(std::size_t i = 0; i < Sensors::count; ++i) {
            auto const n = ++count[Sensors::segmentOf(i)];
            most         = std::max(most, n);
        }
        auto const pitchHere = 91 / most;
        return pitchHere > 13 ? 13 : pitchHere;
    }();
    static_assert(pitch >= 4, "a row of the overview has more parts than it has room for cells");
    std::array<int, Sensors::segments> cells{};
    std::size_t                        up = 0;
    app.bus.forEach([&](auto const& d) {
        using D = std::remove_cvref_t<decltype(d)>;
        if(!Sensors::isPart<D>()) { return; }   // the general call has no cell
        auto const seg = Sensors::segmentOf<D>();
        auto const x   = cells[seg]++ * pitch;
        auto const y   = static_cast<int>(seg) * 7;
        if(d.answering()) {
            s.fillRect(x, y, pitch - 2, 6, on);
            ++up;
        } else {
            s.rect(x, y, pitch - 2, 6, on);
        }
    });

    Fonts::BigLine big{};
    big.pushInt(static_cast<int>(up));
    gfx::Text::draw(s, {C::width - 1, 0}, big, on, gfx::Anchor::topRight());

    Fonts::SmallLine of{};
    of.push(Fonts::small("of "));
    of.pushInt(static_cast<int>(Sensors::parts));
    gfx::Text::draw(s, {C::width - 1, 24}, of, on, gfx::Anchor::topRight());

    Fonts::SmallLine errors{};
    errors.push(Fonts::small("e "));
    errors.pushInt(static_cast<int>(app.bus.errors()));
    gfx::Text::draw(s, {C::width - 1, C::height - 1}, errors, on, gfx::Anchor::bottomRight());
}

// -- the parts added on 2026-09-14: the black 0.96" panel, the LCD, the DHT20 ---------------

/// The black 0.96" panel (channel 1): the MPU-6050 (mg, deg/s), the DHT20, the Vibra Sense 2's
/// code and level, and under them the vibration trace -- one column per frame, the swing of the
/// codes in that frame, the newest on the right: 12.8 s of it at ten frames a second.
template<typename C,
         typename AppT>
void drawNew(C&    s,
             AppT& app) {
    auto const on  = gfx::Mono::lit();
    auto const off = gfx::Mono::unlit();
    s.clear(off);

    auto const&      mpu = app.bus.template get<Mpu6050>();
    Fonts::SmallLine acc{};
    Fonts::SmallLine gyr{};
    if(mpu.valid()) {
        auto const& m = mpu.latest();
        acc.push(Fonts::small("acc"));
        gyr.push(Fonts::small("gyr"));
        for(std::size_t i = 0; i < 3; ++i) {
            acc.push(Fonts::small(" "));
            acc.pushInt(static_cast<int>(
              Kvasir::Units::in(m.accel[i], Readings::si::milli<Readings::si::standard_gravity>)));
            gyr.push(Fonts::small(" "));
            gyr.pushFixed(Kvasir::Units::in(m.gyro[i], Readings::si::degree / Readings::si::second),
                          1);
        }
    } else {
        acc.push(Fonts::small("MPU6050 --"));
    }
    gfx::Text::draw(s, {0, 0}, acc, on, gfx::Anchor::topLeft());
    gfx::Text::draw(s, {0, 11}, gyr, on, gfx::Anchor::topLeft());

    auto const&      dht = app.bus.template get<Dht20>();
    Fonts::SmallLine climate{};
    climate.push(Fonts::small("DHT "));
    if(dht.valid()) {
        auto const& m = dht.template latest<Chips::Dht20::Measurement>();
        climate.pushFixed(Readings::celsius(m.temperature), 1);
        climate.push(Fonts::small("C "));
        climate.pushFixed(Kvasir::Units::in(m.humidity, Readings::mpu::percent), 1);
        climate.push(Fonts::small("%"));
        if(!Readings::dht20Calibrated(dht)) { climate.push(Fonts::small(" cal?")); }
    } else {
        climate.push(Fonts::small("--"));
    }
    gfx::Text::draw(s, {0, 22}, climate, on, gfx::Anchor::topLeft());

    Fonts::SmallLine vib{};
    vib.push(Fonts::small("vib "));
    if(app.vibra.valid()) {
        auto const code = app.vibra.latest().code;
        vib.pushInt(code);
        vib.push(Fonts::small("  level "));
        vib.pushInt(static_cast<int>(HW::VibraSense2::level(code)));
    } else {
        vib.push(Fonts::small("--"));
    }
    gfx::Text::draw(s, {0, 33}, vib, on, gfx::Anchor::topLeft());

    // The trace: 18 px for 360 codes of swing (20 codes a pixel), clipped; a baseline under it.
    constexpr int traceHeight = 18;
    s.hLine(0, C::height - 1, C::width, on);
    for(int x = 0; x < C::width; ++x) {
        auto const h
          = std::min(traceHeight,
                     static_cast<int>(app.vibraWatch.column(static_cast<std::size_t>(x))) / 20);
        if(h > 0) { s.vLine(x, C::height - 1 - h, h, on); }
    }
}

/// One row of an LCD being put together: the characters, padded by Text::of.
template<typename Chip>
struct LcdRow {
    std::array<char, Chip::columnCount> chars{};
    std::size_t                         n{};

    constexpr void push(std::string_view text) {
        for(auto const c : text) {
            if(n < chars.size()) { chars[n++] = c; }
        }
    }

    constexpr void pushInt(int v) {
        if(v < 0) {
            push("-");
            v = -v;
        }
        std::array<char, 10> digits{};
        std::size_t          k = 0;
        do {
            digits[k++] = static_cast<char>('0' + v % 10);
            v /= 10;
        } while(v != 0 && k < digits.size());
        while(k > 0) { push(std::string_view{&digits[--k], 1}); }
    }

    /// A value to one decimal: 23.456 -> "23.5".
    void pushTenths(float v) {
        auto tenths = static_cast<int>(std::lround(v * 10.0F));
        if(tenths < 0) {
            push("-");
            tenths = -tenths;
        }
        pushInt(tenths / 10);
        push(".");
        pushInt(tenths % 10);
    }

    [[nodiscard]] constexpr typename Chip::Text text() const {
        return Chip::Text::of(std::string_view{chars.data(), n}, HW::lcdBacklight);
    }
};

/// The 20 x 4 LCD (channel 7): the bus at a glance, readable across the bench -- parts up of
/// all and the errors, parts up per segment as the 128 x 32's overview page has them, and the
/// DHT20 with the highest vibration level since the last update. Twice a second; set() sends a
/// row only when its text changed, which matters: a row is 84 port bytes. The satellites the
/// SAM-M8Q's last solution used (2026-09-16) take the five cells the third row had left.
///
///     UP 55/55  err 3
///     U7 0:6 1:6 2:7 3:7
///     4:5 5:6 6:6 7:6 sv12
///     24.3C 45.1%  vib L0
static_assert(std::equality_comparable<Chips::Lcd2004::Line::Value>,
              "set() skips an unchanged LCD row only when rows compare");

class LcdPage {
public:
    static constexpr auto period = std::chrono::milliseconds{500};

    template<typename AppT>
    void turn(AppT& app,
              auto  now) {
        if(now < next_) { return; }
        next_ = now + period;

        auto const                            counts = app.bus.counts();
        std::array<LcdRow<Chips::Lcd2004>, 4> rows{};

        rows[0].push("UP ");
        rows[0].pushInt(static_cast<int>(counts.answeringAll));
        rows[0].push("/");
        rows[0].pushInt(static_cast<int>(Sensors::parts));
        rows[0].push("  err ");
        rows[0].pushInt(static_cast<int>(app.bus.errors()));

        for(std::size_t seg = 0; seg < Sensors::segments; ++seg) {
            auto& row = rows[seg < 4 ? 1 : 2];
            if(seg != 0 && seg != 4) { row.push(" "); }
            if(seg == 0) {
                row.push("U");
            } else {
                row.pushInt(static_cast<int>(seg - 1));
                row.push(":");
            }
            row.pushInt(static_cast<int>(counts.answering[seg]));
        }
        rows[2].push(" sv");
        if(app.gnssWatch.hasPvt()) {
            rows[2].pushInt(static_cast<int>(app.gnssWatch.pvt().numSv));
        } else {
            rows[2].push("--");
        }

        auto const& dht = app.bus.template get<Dht20>();
        if(dht.valid()) {
            auto const& m = dht.template latest<Chips::Dht20::Measurement>();
            rows[3].pushTenths(Readings::celsius(m.temperature));
            rows[3].push("C ");
            rows[3].pushTenths(Kvasir::Units::in(m.humidity, Readings::mpu::percent));
            rows[3].push("%");
        } else {
            rows[3].push("--.-C --.-%");
        }
        auto const swing = app.vibraWatch.takePageSwing();
        rows[3].push("  vib ");
        if(app.vibra.valid() && !swing.empty()) {
            rows[3].push("L");
            rows[3].pushInt(static_cast<int>(HW::VibraSense2::level(swing.high)));
        } else {
            rows[3].push("--");
        }

        auto& lcd = app.bus.template get<Lcd>();
        // The bring-up's own bytes have the backlight on (the driver's default); this says what
        // the bench wants, and is written once -- and again after a bring-up, as every state is.
        lcd.template set<Chips::Lcd2004::Control>(
          Chips::Lcd2004::Control::Value{Chips::Lcd2004::Control::on.mode, HW::lcdBacklight});
        for(std::size_t i = 0; i < rows.size(); ++i) {
            auto const text = rows[i].text();
            lcd.template set<Chips::Lcd2004::Line>(i, text);
        }
    }

private:
    decltype(Clock::now()) next_;
};

/// The 16 x 2 LCD (channel 2), next to the parts it shows: the SHT41's temperature and humidity
/// with the parts up on the channel, then the DPS310's pressure and how far apart the channel's
/// six thermometers read -- the spread is what says whether they agree. Once a second; set()
/// sends a row only when its text changed.
///
///     23.4C 45.2% 7/7
///     1013.2hPa d0.5C
class ClimateLcd {
public:
    static constexpr auto period = std::chrono::milliseconds{1000};

    template<typename AppT>
    void turn(AppT& app,
              auto  now) {
        if(now < next_) { return; }
        next_ = now + period;

        std::array<LcdRow<Chips::Lcd1602>, 2> rows{};

        auto const& sht = app.bus.template get<Sht41>();
        if(sht.valid()) {
            rows[0].pushTenths(Readings::celsius(sht.latest().temperature));
            rows[0].push("C ");
            rows[0].pushTenths(Kvasir::Units::in(sht.latest().humidity, Readings::mpu::percent));
            rows[0].push("% ");
        } else {
            rows[0].push("--.-C --.-% ");
        }
        auto const seg    = segmentOf<Lcd1602>;
        auto const counts = app.bus.counts();
        rows[0].pushInt(static_cast<int>(counts.answering[seg]));
        rows[0].push("/");
        rows[0].pushInt(static_cast<int>(counts.parts[seg]));

        auto const& dps = app.bus.template get<Dps310>();
        if(dps.valid()) {
            rows[1].pushTenths(
              Kvasir::Units::in(dps.latest().pressure, Readings::si::hecto<Readings::si::pascal>));
        } else {
            rows[1].push("----.-");
        }
        rows[1].push("hPa d");

        float       lo      = 0.0F;
        float       hi      = 0.0F;
        std::size_t reading = 0;
        auto const  take    = [&](auto const& d) {
            if(!d.valid()) { return; }
            auto const t = Readings::celsius(d.latest().temperature);
            lo           = reading == 0 ? t : std::min(lo, t);
            hi           = reading == 0 ? t : std::max(hi, t);
            ++reading;
        };
        take(sht);
        take(app.bus.template get<Shtc3>());
        take(app.bus.template get<Aht20>());
        take(dps);
        take(app.bus.template get<Mcp9808>());
        take(app.bus.template get<Tmp117>());
        if(reading >= 2) {
            rows[1].pushTenths(hi - lo);
            rows[1].push("C");
        } else {
            rows[1].push("--");
        }

        auto& lcd = app.bus.template get<Lcd1602>();
        lcd.template set<Chips::Lcd1602::Control>(
          Chips::Lcd1602::Control::Value{Chips::Lcd1602::Control::on.mode, HW::lcdBacklight});
        for(std::size_t i = 0; i < rows.size(); ++i) {
            lcd.template set<Chips::Lcd1602::Line>(i, rows[i].text());
        }
    }

private:
    decltype(Clock::now()) next_;
};

/// The light sensors, as the panel showed them before the chain grew: the BH1750 large,
/// the VEML6030's ALS and WHITE channels under it, dashes until a sensor has delivered.
/// A block walking along the top edge shows frames are still arriving.
template<typename C,
         typename AppT>
void drawLightPage(C&            s,
                   std::uint32_t frame,
                   AppT&         app) {
    auto const on = gfx::Mono::lit();

    Fonts::BigLine big{};
    if(app.bh1750.valid()) {
        big.pushInt(Readings::wholeLux(app.bh1750.latest().lux()));
    } else {
        big.push(Fonts::big("----"));
    }
    // The 20 px face has no slack above its digits (drawn at y = -2 the tops were cut,
    // 2026-09-04), so the box starts at row 0 and the unit label hangs on its baseline.
    gfx::Text::draw(s, {0, 0}, big, on, gfx::Anchor::topLeft());
    gfx::Text::draw(s,
                    {70, gfx::Text::baseline(Fonts::big)},
                    Fonts::small("lx BH1750"),
                    on,
                    gfx::Anchor{gfx::Align::left, gfx::VAlign::baseline});

    Fonts::SmallLine line{};
    line.push(Fonts::small("VEML "));
    if(app.veml.valid()) {
        line.pushInt(Readings::wholeLux(app.veml.latest().lux()));
        line.push(Fonts::small(" lx  W "));
        line.pushInt(Readings::wholeLux(app.veml.latest().whiteLux()));
    } else {
        line.push(Fonts::small("---- lx  W ----"));
    }
    gfx::Text::draw(s, {0, C::height - 1}, line, on, gfx::Anchor::bottomLeft());

    // Liveness: a block walking along the top edge, right of the big digits.
    auto const x = 70 + static_cast<int>(frame % static_cast<std::uint32_t>(C::width - 73));
    s.fillRect(x, 0, 3, 2, on);
}

/// Set to true to measure an unknown panel: with OledSmallConfig at the whole 128 x 64 RAM
/// and offset 0, drawSmallRuler() below replaces the small panel's content.
constexpr bool smallRuler = false;

/// A ruler over the controller's whole RAM, alternating every two seconds between columns
/// (a vertical line every 8, numbered every 16, labels on two staggered rows) and rows (a
/// horizontal line every 8, each numbered, labels in three staggered columns). Whatever
/// numbers are visible on the glass are the panel's column range and row count; a wrong
/// ComPins shows as every other row missing or the row order interleaved. This is how the
/// 96 x 48 was measured on 2026-09-04.
template<typename C>
[[maybe_unused]] void drawSmallRuler(C&            s,
                                     std::uint32_t frame) {
    auto const on  = gfx::Mono::lit();
    auto const off = gfx::Mono::unlit();
    s.clear(off);

    Fonts::SmallLine label{};
    auto const       tag = [&](int x, int y, int value) {
        label.clear();
        label.pushInt(value);
        auto const w = gfx::Text::width(label);
        s.fillRect(x - 1, y - 6, w + 2, 12, off);
        gfx::Text::draw(s, {x, y}, label, on, gfx::Anchor::left());
    };

    bool const columns = (frame / 20U) % 2U == 0;
    if(columns) {
        for(int x = 0; x < C::Width; x += 8) { s.vLine(x, 0, C::Height, on); }
        for(int i = 0; i * 16 < C::Width; ++i) { tag(i * 16 + 2, (i % 2 == 0) ? 12 : 30, i * 16); }
        for(int i = 0; i * 16 < C::Width; i += 2) { tag(i * 16 + 2, 52, i * 16); }
    } else {
        for(int y = 0; y < C::Height; y += 8) { s.hLine(0, y, C::Width, on); }
        for(int i = 0; i * 8 < C::Height; ++i) {
            tag(30 + (i % 3) * 26, i * 8, i * 8);
            tag(96 + (i % 2) * 16, i * 8, i * 8);
        }
    }
}

/// The small panel: the VEML6030 reading large, its name under it, a border on the canvas
/// edge as the standing geometry check (a wrong size shows as a missing or doubled side),
/// a dot in the corner that blinks once per frame.
template<typename C,
         typename AppT>
void drawSmall(C&            s,
               std::uint32_t frame,
               AppT&         app) {
    if constexpr(smallRuler) {
        drawSmallRuler(s, frame);
        return;
    }
    auto const on  = gfx::Mono::lit();
    auto const off = gfx::Mono::unlit();
    s.clear(off);
    s.rect(0, 0, C::width, C::height, on);

    Fonts::BigLine big{};
    if(app.veml.valid()) {
        big.pushInt(Readings::wholeLux(app.veml.latest().lux()));
    } else {
        big.push(Fonts::big("----"));
    }
    gfx::Text::draw(s, {C::width / 2, 4}, big, on, gfx::Anchor::top());
    // 64 columns: "VEML6030 lx" does not fit at 10 px; fits() makes an overflow a compile error.
    gfx::Text::draw(s,
                    {C::width / 2, 30},
                    Fonts::small("VEML lx").fits(C::width - 4),
                    on,
                    gfx::Anchor::top());

    if((frame & 1U) != 0) { s.fillRect(3, 3, 2, 2, on); }
}
