#pragma once
#include "ApplicationConfig.hpp"
//

#include "Fonts.hpp"
#include "Readings.hpp"
#include "gfx/Display.hpp"

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <type_traits>

// -- the 128 x 32 panel's pages: one per part on the bus --------------------------------------
//
// Page 0 is the overview (drawOverviewPage in main.cpp); page 1 + k is device k of the Bus, in
// the Bus's order, so a part added to ApplicationConfig.hpp has a page by itself. A device page
// is three rows of the 10 px face: a header -- the segment, the name, the address, and one word
// for how the part is doing -- and two rows of its reading (Views::rows, Views.hpp), where the
// parts that share a shape share a layout. The parts with more to say (the BH1750, the expander,
// the memory, the LED driver) have pages of their own (Overview.hpp, picked by PartView in
// main.cpp) under the same header.
//
// The easyC rotary encoder picks the page and a click goes back to the overview (WidePager in
// main.cpp); once the knob has been still for a while the pages cycle by themselves again.

namespace Pages {

constexpr std::size_t overview = 0;

/// The overview and one page per device.
template<typename Bus>
constexpr std::size_t count() {
    return 1 + Bus::count;
}

/// Three rows of the 6 x 12 face fill the 32 px panel exactly: its cell is 12 rows, 10 of them
/// above the baseline and the top two of those blank for every glyph that has no accent, so a
/// row's descenders share those two rows with the next and nothing collides (host renders,
/// 2026-09-15).
constexpr std::array<int, 3> rowY{0, 10, 20};

/// The addresses, the port word and the raw registers only read as hex, and the face carries
/// the whole of printable ASCII (cmake/fonts.cmake), so this is a pushUnchecked over digits
/// the line's own face is asserted to have.
static_assert(Fonts::small.covers("0123456789abcdefx"));

inline void pushHex(Fonts::SmallLine& line,
                    std::uint32_t     value,
                    int               digits) {
    constexpr std::string_view hex{"0123456789abcdef"};
    std::array<char, 8>        tmp{};
    for(int i = 0; i < digits; ++i) {
        tmp[static_cast<std::size_t>(digits - 1 - i)]
          = hex[(value >> (4U * static_cast<unsigned>(i))) & 0xFU];
    }
    line.pushUnchecked(std::string_view{tmp.data(), static_cast<std::size_t>(digits)});
}

/// `value` in decimal with leading zeros to `digits` places (at most ten): the fields of a date
/// and a time of day, and the fraction of a degree, which pushInt would print short.
inline void pushDecimal(Fonts::SmallLine& line,
                        std::uint32_t     value,
                        int               digits) {
    std::array<char, 10> tmp{};
    for(int i = 0; i < digits; ++i) {
        tmp[static_cast<std::size_t>(digits - 1 - i)] = static_cast<char>('0' + value % 10U);
        value /= 10U;
    }
    line.pushUnchecked(std::string_view{tmp.data(), static_cast<std::size_t>(digits)});
}

/// A page's second and third rows.
template<typename C>
void drawRow(C&                      s,
             std::size_t             row,
             Fonts::SmallLine const& line) {
    gfx::Text::draw(s, {0, rowY[row]}, line, gfx::Mono::lit(), gfx::Anchor::topLeft());
}

/// The header row every device page carries: where the part is and what it is, its address
/// when that still leaves room for the state, and one word for how it is doing -- "absent" is
/// a device the base parked after three NAKs, "init" one that answers but has not finished its
/// bring-up. A long name with "absent" beside it ("7 LSM303AGR-M 0x1e absent") is wider than
/// the glass, and the name is the part that has to be read, so the address is what gives way.
template<typename C,
         typename D>
void drawHeader(C&       s,
                D const& dev) {
    static_assert(Fonts::small.covers(D::Chip::name), "a chip name the small face cannot draw");
    auto const on = gfx::Mono::lit();

    auto const state = dev.absent()    ? Fonts::small("absent")
                     : dev.answering() ? Fonts::small("up")
                                       : Fonts::small("init");

    char const       seg = Sensors::segmentName(Sensors::segmentOf<D>())[0];
    Fonts::SmallLine head{};
    head.pushUnchecked(std::string_view{&seg, 1});
    head.push(Fonts::small(" "));
    head.pushUnchecked(D::Chip::name);

    Fonts::SmallLine withAddress = head;
    withAddress.push(Fonts::small(" 0x"));
    pushHex(withAddress, D::address, 2);
    if(gfx::Text::width(withAddress) + gfx::Text::width(state) + 4 <= C::width) {
        head = withAddress;
    }

    gfx::Text::draw(s, {0, rowY[0]}, head, on, gfx::Anchor::topLeft());
    gfx::Text::draw(s, {C::width - 1, rowY[0]}, state, on, gfx::Anchor::topRight());
}

}   // namespace Pages
