#pragma once
// The 128 x 32 panel's pages, the knob that turns them and what the three digits show beside
// them: main.cpp's, in a header so that what a part list leaves out is simply never
// instantiated. Everything takes the app it draws from as a template parameter.
#include "ApplicationConfig.hpp"
//

#include "Fonts.hpp"
#include "Overview.hpp"
#include "Pages.hpp"
#include "Parts.hpp"
#include "Readings.hpp"
#include "Views.hpp"

#include <chrono>
#include <cstdint>
#include <kvasir/Util/Rollover.hpp>
#include <string_view>
#include <type_traits>

/// Which page the wide panel shows -- Pages.hpp: the overview, then one per device in the
/// Bus's order -- and who chose it. The easyC rotary on channel 4 steps through them and a
/// click goes home to the overview; while the knob has been touched within ManualHold the page
/// stands, and after that silence the pages cycle by themselves again, AutoPeriod each, on from
/// wherever the knob left them.
///
/// The encoder's count is the board's own, read every 20 ms (SolderedRotary::Motion), one
/// detent one count, so a fast turn that lands two counts in one sample moves two pages. The
/// first sample after the part comes up only sets the reference: a board plugged in late, or
/// back from being parked, must not jump the page by its whole count.
class WidePager {
public:
    static constexpr auto autoPeriod
      = std::chrono::seconds{3};   ///< a page stands this long while cycling
    static constexpr auto manualHold
      = std::chrono::seconds{15};   ///< the knob's silence before cycling resumes
    static constexpr std::size_t count = Pages::count<Sensors>();

    template<typename A>
    void turn(A&                app,
              Clock::time_point now) {
        if constexpr(A::template has<Rotary>) { knob(app.bus.template get<Rotary>(), now); }
        if(now >= holdUntil_ && now >= nextAuto_) {
            page_     = wrap(static_cast<int>(page_) + 1);
            nextAuto_ = now + autoPeriod;
        }
    }

    [[nodiscard]] std::size_t page() const { return page_; }

    /// The knob chose the page and is still holding it.
    [[nodiscard]] bool manual(Clock::time_point now) const { return now < holdUntil_; }

    /// Samples in which the count had moved.
    [[nodiscard]] std::uint32_t turns() const { return turns_; }

    [[nodiscard]] std::uint32_t clicks() const { return clicks_; }

private:
    std::uint32_t turns_{};
    std::uint32_t clicks_{};

    void knob(Rotary&           rotary,
              Clock::time_point now) {
        if(!rotary.answering()) {
            primed_ = false;
        } else if(rotary.fresh()) {
            auto const& m = rotary.latest();
            if(m.count != lastCount_ || m.event != Rotary::Chip::Event::idle) {
                UC_LOG_D("knob: count {}, event {}", m.count, m.event);
            }
            if(primed_) {
                // on the unsigned images: m.count - lastCount_ on two int32 is UB at the wrap
                using Wrapping   = Kvasir::Rollover<std::uint32_t>;
                auto const delta = Wrapping{static_cast<std::uint32_t>(m.count)}
                                 - Wrapping{static_cast<std::uint32_t>(lastCount_)};
                if(delta != 0) {
                    ++turns_;
                    select(wrap(static_cast<int>(page_) + delta), now);
                }
            }
            primed_    = true;
            lastCount_ = m.count;
            if(m.event == Rotary::Chip::Event::click) {
                ++clicks_;
                select(Pages::overview, now);
            }
        }
    }

    static constexpr std::size_t wrap(int p) {
        auto const n = static_cast<int>(count);
        return static_cast<std::size_t>(((p % n) + n) % n);
    }

    void select(std::size_t       page,
                Clock::time_point now) {
        UC_LOG_I("wide page {} by the knob", page);
        page_      = page;
        holdUntil_ = now + manualHold;
        nextAuto_  = holdUntil_;
    }

    std::size_t       page_{Pages::overview};
    std::int32_t      lastCount_{};
    bool              primed_{};
    Clock::time_point holdUntil_;
    Clock::time_point nextAuto_;
};

/// What a page is about, for the log: the overview, or the chip's name.
template<typename A>
std::string_view pageName(A const&    app,
                          std::size_t page) {
    if(page == Pages::overview) { return "overview"; }
    std::string_view name{"?"};
    app.bus.visit(page - 1,
                  [&](auto const& d) { name = std::remove_cvref_t<decltype(d)>::Chip::name; });
    return name;
}

/// The parts with more to show than two rows of a reading: a page of their own on the wide panel
/// (Overview.hpp), and the number the three digits show while that page is up -- the headline of
/// the page, so the glass and the LEDs say the same thing and one can be read across the room
/// while the other is read up close. Every other part gets the header and Views::rows, and its
/// address on the digits, which is what a glance at the LEDs needs when the glass says "absent".
template<typename D>
struct PartView {};

template<>
struct PartView<Bh1750> {
    template<typename C,
             typename A>
    static void page(C&            s,
                     std::uint32_t frame,
                     A&            app) {
        drawLightPage<C>(s, frame, app);
    }

    /// Lux, which needs all three digits and no point; past 999 the dashes are honest.
    template<typename A>
    static SegDigitsValue digits(A& app) {
        return app.bh1750.valid()
               ? SevenSegment::number<3>(Readings::wholeLux(app.bh1750.latest().lux()))
               : SevenSegment::dashes<3>();
    }
};

template<>
struct PartView<Expander> {
    template<typename C,
             typename A>
    static void page(C&                             s,
                     [[maybe_unused]] std::uint32_t frame,
                     A&                             app) {
        drawPortsPage<C>(s, app);
    }

    /// The low byte of the port word, as hex over the two right-hand digits: a probe wire on
    /// the expander is then read straight off the LEDs.
    template<typename A>
    static SegDigitsValue digits(A& app) {
        if(!app.expander.valid()) { return SevenSegment::dashes<3>(); }
        return SevenSegment::hex<3>(app.expander.latest().port & 0xFFU, 2);
    }
};

template<>
struct PartView<Eeprom> {
    template<typename C,
             typename A>
    static void page(C&                             s,
                     [[maybe_unused]] std::uint32_t frame,
                     A&                             app) {
        drawMemoryPage<C>(s, app);
    }

    template<typename A>
    static SegDigitsValue digits(A& app) {
        return SevenSegment::number<3>(static_cast<std::int32_t>(app.eepromBook.boots()));
    }
};

template<>
struct PartView<SevenSeg> {
    template<typename C,
             typename A>
    static void page(C&                             s,
                     [[maybe_unused]] std::uint32_t frame,
                     A&                             app) {
        drawLedPage<C>(s, app);
    }

    /// The part's own MODE2 register, as two hex digits: its ERROR and OVERTEMP flags read
    /// straight off the glass it drives. Anything the *display* counts would feed back --
    /// showing it changes it, which changes what is shown.
    template<typename A>
    static SegDigitsValue digits(A& app) {
        if(!app.sevenSeg.valid()) { return SevenSegment::dashes<3>(); }
        return SevenSegment::hex<3>(app.sevenSeg.template latest<HW::Pca9956b::Status>().mode2, 2);
    }
};

/// A latitude or longitude to five decimals, about a metre: `-47.07123`. From the quantity's
/// integer microdegrees, since a float holds only seven digits of `-115.438123`.
inline void pushDegrees(Fonts::SmallLine&          line,
                        Kvasir::Units::MicroDegree angle) {
    auto const micro = Kvasir::Units::value(angle);
    auto const whole
      = static_cast<std::uint32_t>(micro < 0 ? -(micro / 1'000'000) : micro / 1'000'000);
    auto const frac
      = static_cast<std::uint32_t>(micro < 0 ? -(micro % 1'000'000) : micro % 1'000'000);
    if(micro < 0) { line.push(Fonts::small("-")); }
    line.pushInt(static_cast<int>(whole));
    line.push(Fonts::small("."));
    Pages::pushDecimal(line, frac / 10U, 5);
}

/// The SAM-M8Q: what GnssWatch (Parts.hpp) made of its stream -- the fix type (UBX-NAV-PVT's
/// fixType as its number: 0 none, 2 2D, 3 3D, 5 time only), the satellites in the solution and
/// the horizontal accuracy, then the position. Before the first NAV-PVT, the frames so far.
template<>
struct PartView<Gnss> {
    template<typename C,
             typename A>
    static void page(C&                             s,
                     [[maybe_unused]] std::uint32_t frame,
                     A&                             app) {
        Pages::drawHeader(s, app.gnss);
        if(!Views::ready(s, app.gnss)) { return; }
        auto const&      w = app.gnssWatch;
        Fonts::SmallLine one{};
        Fonts::SmallLine two{};
        if(!w.hasPvt()) {
            one.push(Fonts::small("frames "));
            one.pushInt(static_cast<int>(w.ubx().frames));
            one.push(Fonts::small(" bad "));
            one.pushInt(static_cast<int>(w.ubx().bad()));
            two.push(Fonts::small("no NAV-PVT yet"));
        } else {
            one.push(Fonts::small("fix "));
            one.pushInt(static_cast<int>(w.pvt().fixType));
            one.push(Fonts::small(" sv "));
            one.pushInt(w.pvt().numSv);
            one.push(Fonts::small(" h "));
            if(auto const h = Kvasir::Units::in(w.pvt().hAcc, Readings::si::metre); h < 1000.0F) {
                one.pushFixed(h, 1);
                one.push(Fonts::small("m"));
            } else {
                one.push(Fonts::small("--"));
            }
            if(w.pvt().fixType == Kvasir::Gnss::Ublox::FixType::noFix || w.pvt().invalidLlh) {
                two.push(Fonts::small("no position"));
            } else {
                pushDegrees(two, w.pvt().lat);
                two.push(Fonts::small(" "));
                pushDegrees(two, w.pvt().lon);
            }
        }
        Pages::drawRow(s, 1, one);
        Pages::drawRow(s, 2, two);
    }

    /// The satellites in the solution.
    template<typename A>
    static SegDigitsValue digits(A& app) {
        return app.gnssWatch.hasPvt()
               ? SevenSegment::number<3>(static_cast<std::int32_t>(app.gnssWatch.pvt().numSv))
               : SevenSegment::dashes<3>();
    }
};

/// One device's page: its PartView's page, or the header and the reading.
template<typename C,
         typename D,
         typename A>
void drawDevicePage(C&            s,
                    std::uint32_t frame,
                    D const&      d,
                    A&            app) {
    if constexpr(requires { PartView<D>::template page<C>(s, frame, app); }) {
        PartView<D>::template page<C>(s, frame, app);
    } else {
        Pages::drawHeader(s, d);
        Views::rows(s, d);
    }
}

/// The wide panel: the page WidePager chose.
template<typename C,
         typename A>
void drawWide(C&            s,
              std::uint32_t frame,
              std::size_t   page,
              A&            app) {
    auto const on  = gfx::Mono::lit();
    auto const off = gfx::Mono::unlit();
    s.clear(off);

    if(page == Pages::overview) {
        drawOverviewPage<C>(s, app);
    } else {
        app.bus.visit(page - 1, [&](auto const& d) { drawDevicePage(s, frame, d, app); });
    }

    // Liveness on a page whose numbers may all stand still: a dot in the corner, on every
    // other frame.
    if((frame & 1U) != 0) { s.fillRect(C::width - 2, C::height - 2, 2, 2, on); }
}

/// What the three digits show for the page the wide panel is on (PartView above).
template<typename A>
SegDigitsValue segFor(std::size_t page,
                      A&          app) {
    if(page == Pages::overview) {
        return SevenSegment::number<3>(static_cast<std::int32_t>(app.bus.counts().answeringAll));
    }

    SegDigitsValue digits = SevenSegment::dashes<3>();
    app.bus.visit(page - 1, [&](auto const& d) {
        using D = std::remove_cvref_t<decltype(d)>;
        if constexpr(requires { PartView<D>::digits(app); }) {
            digits = PartView<D>::digits(app);
        } else {
            digits = SevenSegment::hex<3>(D::address, 2);
        }
    });
    return digits;
}
