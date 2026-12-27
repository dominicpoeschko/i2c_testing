#pragma once

#include "../Report.hpp"
#include "Pilot.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace HwTest {

/// An HD44780 behind a PCF8574 backpack (P0 RS, P1 R/W, P2 E, P3 backlight, P4..P7 D4..D7): a row
/// written through the driver's Line group, then the display's own memory read back past the
/// driver -- the one way a character LCD can say what it shows without anybody looking at it.
///
/// The read is the HD44780's (HD44780.md:254..260, and the 4-bit timing at :671): set the DDRAM
/// address (RS 0, R/W 0), then with RS 1 and R/W 1 every E pulse puts a nibble of the addressed
/// character on D7..D4, high nibble first, and the address counter steps by itself. The data pins
/// are written 1 first: a PCF8574 pin is an input only while it is high. The second row's
/// address is 40h on every geometry (:312).
///
/// Every port byte keeps the backlight on, as the driver's do. The driver has nothing cyclic, so
/// the test's transactions do not meet any of its own.
template<typename D, typename Raw>
class LcdTest {
    using Chip = typename D::Chip;
    using W    = typename Chip::Line;

    static constexpr std::string_view text   = "Kvasir42";
    static constexpr std::size_t      row    = 1;
    static constexpr std::uint8_t     rowAt  = 0x40;
    static constexpr std::uint8_t     rs     = 0x01;
    static constexpr std::uint8_t     rw     = 0x02;
    static constexpr std::uint8_t     e      = 0x04;
    static constexpr std::uint8_t     light  = 0x08;
    static constexpr std::uint8_t     inputs = 0xF0;

public:
    template<typename Ctx>
    bool step(Ctx& ctx) {
        using P               = Place<typename Ctx::Bus, D>;
        auto&         d       = ctx.bus.template get<D>();
        Subject const subject = P::subject();
        bool          ok      = false;
        switch(step_) {
        case 0:
            if(d.absent()) {
                HWTEST_SKIP(ctx.report, subject, "ddram", "{}", d.link());
                return true;
            }
            static_cast<void>(d.template set<W>(row, Chip::Text::of(text)));
            step_ = 1;
            return false;
        case 1:
            if(d.template pending<W>()) { return false; }
            step_ = 2;
            return false;
        case 2:   // the DDRAM address, as an instruction: two nibbles, E up and down for each
            if(!raw_.run(
                 ctx.raw,
                 [&] {
                     constexpr std::uint8_t            cmd = 0x80U | rowAt;
                     std::array<std::uint8_t, 4> const tx{
                       static_cast<std::uint8_t>((cmd & 0xF0U) | e | light),
                       static_cast<std::uint8_t>((cmd & 0xF0U) | light),
                       static_cast<std::uint8_t>(((cmd << 4U) & 0xF0U) | e | light),
                       static_cast<std::uint8_t>(((cmd << 4U) & 0xF0U) | light)};
                     return ctx.raw.transfer(P::segment, P::address, tx, 0);
                 },
                 ok))
            {
                return false;
            }
            failed_ = !ok;
            step_   = 3;
            return false;
        case 3:   // one nibble: E down with the pins released, E up, and the port read
            if(!raw_.run(
                 ctx.raw,
                 [&] {
                     std::array<std::uint8_t, 2> const tx{
                       static_cast<std::uint8_t>(inputs | rs | rw | light),
                       static_cast<std::uint8_t>(inputs | rs | rw | e | light)};
                     return ctx.raw.transfer(P::segment, P::address, tx, 1);
                 },
                 ok))
            {
                return false;
            }
            failed_ = failed_ || !ok;
            {
                auto const nibble = static_cast<std::uint8_t>(ctx.raw.u8(0) >> 4U);
                auto const at     = nibbles_ / 2;
                read_[at]
                  = static_cast<char>(nibbles_ % 2 == 0 ? nibble << 4U : read_[at] | nibble);
            }
            if(++nibbles_ < 2 * text.size()) { return false; }
            step_ = 4;
            return false;
        case 4:   // E down, and the port back to writing with nothing selected
            if(!raw_.run(
                 ctx.raw,
                 [&] {
                     std::array<std::uint8_t, 2> const tx{
                       static_cast<std::uint8_t>(inputs | rs | rw | light),
                       light};
                     return ctx.raw.transfer(P::segment, P::address, tx, 0);
                 },
                 ok))
            {
                return false;
            }
            {
                std::size_t wrong = text.size();
                for(std::size_t i = text.size(); i-- > 0;) {
                    if(read_[i] != text[i]) { wrong = i; }
                }
                HWTEST_CHECK(ctx.report,
                             subject,
                             "ddram",
                             !failed_ && wrong == text.size(),
                             "'{}' written to row {} through the driver, '{}' read out of the "
                             "display's memory",
                             text,
                             row,
                             std::string_view{read_.data(), text.size()});
            }
            static_cast<void>(d.template set<W>(row, Chip::Text::of("")));
            step_ = 5;
            return false;
        case 5:
            if(d.template pending<W>()) { return false; }
            step_ = 6;
            return true;
        default: return true;
        }
    }

private:
    std::uint8_t                  step_{0};
    bool                          failed_{false};
    std::size_t                   nibbles_{0};
    std::array<char, text.size()> read_{};
    RawStep<Raw>                  raw_{};
};

}   // namespace HwTest
