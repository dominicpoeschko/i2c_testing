#pragma once

#include "../Report.hpp"
#include "Pilot.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <kvasir/Devices/Engine/RegisterCheck.hpp>
#include <span>
#include <string_view>

namespace HwTest {

/// What a chip description says its data sheet says about its registers (kvasir_devices
/// RegisterCheck.hpp): `Identity`, which the engine has checked already before it called the part
/// identified, and `AfterBringUp`, what a finished bring-up must have left behind. Either may be
/// missing.
template<typename Chip>
constexpr std::size_t identityCount() {
    if constexpr(requires { Chip::identity.size(); }) {
        return Chip::identity.size();
    } else {
        return 0;
    }
}

template<typename Chip>
constexpr std::size_t afterBringUpCount() {
    if constexpr(requires { Chip::afterBringUp.size(); }) {
        return Chip::afterBringUp.size();
    } else {
        return 0;
    }
}

template<typename Chip>
constexpr auto registersOf() {
    std::array<Kvasir::Engine::RegisterCheck, identityCount<Chip>() + afterBringUpCount<Chip>()>
      all{};
    if constexpr(identityCount<Chip>() != 0) { std::ranges::copy(Chip::identity, all.begin()); }
    if constexpr(afterBringUpCount<Chip>() != 0) {
        std::ranges::copy(Chip::afterBringUp,
                          all.begin() + static_cast<std::ptrdiff_t>(identityCount<Chip>()));
    }
    return all;
}

template<typename Chip>
constexpr bool hasRegisters = !registersOf<Chip>().empty();

/// No checks of the test's own. (A list is a type with `Checks`, not a value: a RegisterCheck
/// holds a string_view, which no template takes by value.)
struct NoExtraRegisters {
    static constexpr std::array<Kvasir::Engine::RegisterCheck, 0> checks{};
};

/// The description's checks and then `Extra::Checks`.
template<typename Chip,
         typename Extra>
constexpr auto registersWith() {
    constexpr auto own = registersOf<Chip>();
    std::array<Kvasir::Engine::RegisterCheck, own.size() + Extra::checks.size()> all{};
    [[maybe_unused]] std::size_t                                                 at = 0;
    for(auto const& c : own) { all[at++] = c; }
    for(auto const& c : Extra::checks) { all[at++] = c; }
    return all;
}

/// Every register the description is held to, one raw read each, past the driver: the identity a
/// second time -- the engine's read is the one the driver lives by, this one is the test's own --
/// and the configuration, which only the part itself can confirm.
///
/// For register-style parts only: a raw read moves the part's register pointer, which is
/// harmless beside a driver that sets it before every read of its own and not otherwise.
///
/// `Extra`: checks the test brings along, for a part whose description names none -- written
/// where the test is instantiated, with the data sheet's line, like the descriptions' own. A
/// read that is not answered is tried again, Attempts in all: a part that sleeps between its
/// driver's reads (CY8CMBR3102) NAKs the one that wakes it.
template<typename D, typename Raw, typename Extra = NoExtraRegisters>
class RegistersTest {
    static constexpr auto         registers = registersWith<typename D::Chip, Extra>();
    static constexpr std::uint8_t attempts  = 3;

public:
    template<typename Ctx>
    bool step(Ctx& ctx) {
        using P               = Place<typename Ctx::Bus, D>;
        auto const&   d       = ctx.bus.template get<D>();
        Subject const subject = P::subject();
        if constexpr(registers.size() == 0) {
            return true;   // a description that names no register: nothing to read
        }
        if(index_ == 0 && !raw_.started && !d.answering()) {
            HWTEST_SKIP(ctx.report, subject, "registers", "{}", d.link());
            return true;
        }
        auto const& check = registers[index_];
        bool        ok    = false;
        if(!raw_.run(
             ctx.raw,
             [&] {
                 std::array<std::uint8_t, 2> tx{static_cast<std::uint8_t>(check.reg >> 8U),
                                                static_cast<std::uint8_t>(check.reg & 0xFFU)};
                 auto const                  all = std::span<std::uint8_t const>{tx};
                 return ctx.raw.transfer(P::segment,
                                         P::address,
                                         check.regBytes == 2 ? all : all.subspan(1),
                                         check.width);
             },
             ok))
        {
            return false;
        }
        if(!ok && ++attempt_ < attempts) {
            raw_ = {};
            return false;
        }
        attempt_ = 0;
        std::array<std::uint8_t, 4> bytes{};
        for(std::size_t i = 0; i < check.width; ++i) { bytes[i] = ctx.raw.u8(i); }
        auto const value = check.value(bytes.data());
        HWTEST_CHECK(ctx.report,
                     subject,
                     check.name,
                     ok && check.matches(value),
                     "register {:#06x} reads {:#x} ({}), the data sheet says {:#x} under {:#x}",
                     check.reg,
                     value,
                     ok ? std::string_view{"answered"} : std::string_view{"not answered"},
                     check.expect,
                     check.mask);
        raw_ = {};
        return ++index_ >= registers.size();
    }

private:
    std::size_t  index_{0};
    std::uint8_t attempt_{0};
    RawStep<Raw> raw_{};
};

}   // namespace HwTest
