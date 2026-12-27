#pragma once

#include "../Report.hpp"
#include "Pilot.hpp"

#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <span>

namespace HwTest {

/// Where a one-byte setting can be read back raw. `Register` false is a part with no register
/// pointer: a bare one-byte read (MCP4018).
struct ReadBackSpec {
    bool         hasRegister;
    std::uint8_t reg;
    std::uint8_t mask;
};

/// DS3502: the Wiper Register WR at 00h, seven bits (DS3502.md:214..220). Written with MODE 1
/// (CR 80h), which the description sets at bring-up, a write reaches WR alone and not the IVR.
struct Ds3502ReadBack {
    static constexpr ReadBackSpec                spec{true, 0x00, 0x7F};
    static constexpr std::array<std::uint8_t, 2> values{21, 100};
};

/// MCP4018: seven bits, 128 steps (MCP4018.md:11..13); the part has one register and no pointer.
struct Mcp4018ReadBack {
    static constexpr ReadBackSpec                spec{false, 0x00, 0x7F};
    static constexpr std::array<std::uint8_t, 2> values{21, 100};
};

/// MCP47A1: wiper code 00h..40h at register 00h, read by SMBus read byte (MCP47A1.md:11, :23, :81).
struct Mcp47a1ReadBack {
    static constexpr ReadBackSpec                spec{true, 0x00, 0x7F};
    static constexpr std::array<std::uint8_t, 2> values{11, 53};
};

/// A one-byte setting written through the driver's write group W and read back past the driver,
/// for two values (one alone could be what the part held anyway); if the description has a read
/// group with a `tap`, the driver's own read-back is held against it too. The part is left at
/// the value it was found with.
template<typename D, typename Raw, typename W, typename Oracle>
class WriteBackTest {
    using Clock = typename D::ClockT;

public:
    template<typename Ctx>
    bool step(Ctx& ctx) {
        using P               = Place<typename Ctx::Bus, D>;
        auto&         d       = ctx.bus.template get<D>();
        Subject const subject = P::subject();
        bool          ok      = false;
        switch(step_) {
        case 0:   // as found
            if(d.absent()) {
                HWTEST_SKIP(ctx.report, subject, "write-back", "{}", d.link());
                return true;
            }
            if(!read_<P>(ctx, ok)) { return false; }
            if(!ok) {
                HWTEST_CHECK(ctx.report,
                             subject,
                             "write-back",
                             false,
                             "the part did not answer a read");
                return true;
            }
            found_ = static_cast<std::uint8_t>(ctx.raw.u8(0) & Oracle::spec.mask);
            static_cast<void>(d.template set<W>(Oracle::values[index_]));
            step_ = 1;
            return false;
        case 1:
            if(d.template pending<W>()) { return false; }
            since_ = Clock::now();
            step_  = 2;
            return false;
        case 2:
            if(!read_<P>(ctx, ok)) { return false; }
            {
                auto const got = static_cast<std::uint8_t>(ctx.raw.u8(0) & Oracle::spec.mask);
                HWTEST_CHECK(ctx.report,
                             subject,
                             index_ == 0 ? std::string_view{"write-back-a"}
                                         : std::string_view{"write-back-b"},
                             ok && got == Oracle::values[index_],
                             "{} written through the driver, {} read back past it (was {})",
                             Oracle::values[index_],
                             got,
                             found_);
            }
            step_ = 3;
            return false;
        case 3:   // the driver's own cyclic read of the same thing, if it has one
            if constexpr(requires { d.latest().tap; }) {
                if(Clock::now() - since_ < std::chrono::milliseconds{1500}) { return false; }
                if(index_ == 1) {
                    HWTEST_CHECK(ctx.report,
                                 subject,
                                 "read-driver",
                                 d.latest().tap == Oracle::values[index_],
                                 "the driver reads tap {}, {} was written",
                                 d.latest().tap,
                                 Oracle::values[index_]);
                }
            }
            if(++index_ < Oracle::values.size()) {
                static_cast<void>(d.template set<W>(Oracle::values[index_]));
                step_ = 1;
                return false;
            }
            static_cast<void>(d.template set<W>(found_));
            step_ = 4;
            return false;
        case 4:
            if(d.template pending<W>()) { return false; }
            step_ = 5;
            return true;
        default: return true;
        }
    }

private:
    template<typename P,
             typename Ctx>
    bool read_(Ctx&  ctx,
               bool& ok) {
        return raw_.run(
          ctx.raw,
          [&] {
              std::array<std::uint8_t, 1> const tx{Oracle::spec.reg};
              auto const                        all = std::span<std::uint8_t const>{tx};
              return ctx.raw.transfer(P::segment,
                                      P::address,
                                      Oracle::spec.hasRegister ? all : all.first(0),
                                      1);
          },
          ok);
    }

    std::uint8_t               step_{0};
    std::size_t                index_{0};
    std::uint8_t               found_{};
    RawStep<Raw>               raw_{};
    typename Clock::time_point since_{};
};

/// A motion part's full scale changed through the driver's own write group, at rest: gravity is
/// what it was. The raw counts halve and the driver's scale factor doubles -- if either half of
/// that is wrong in the description, |a| is off by a factor of two. `Wider` is the group's value
/// for the next range up, `Normal` the one the bench runs with; both are register values from the
/// data sheet, cited where the test is instantiated.
template<typename D, typename W, auto Normal, auto Wider>
class RangeTest {
    using G     = typename D::PrimaryRead;
    using Clock = typename D::ClockT;

    static constexpr std::uint32_t averaged = 16;

public:
    template<typename Ctx>
    bool step(Ctx& ctx) {
        using P               = Place<typename Ctx::Bus, D>;
        auto&         d       = ctx.bus.template get<D>();
        Subject const subject = P::subject();
        switch(step_) {
        case 0:
            if(!d.valid()) {
                HWTEST_SKIP(ctx.report, subject, "range", "{}", d.link());
                return true;
            }
            begin_(d);
            step_ = 1;
            return false;
        case 1:
            if(!average_(d)) { return false; }
            normal_ = magnitude_();
            static_cast<void>(d.template set<W>(Wider));
            step_ = 2;
            return false;
        case 2:
            if(d.template pending<W>()) { return false; }
            since_ = Clock::now();
            step_  = 3;
            return false;
        case 3:   // the first samples after the change may still be the old range's
            if(Clock::now() - since_ < std::chrono::milliseconds{300}) { return false; }
            begin_(d);
            step_ = 4;
            return false;
        case 4:
            if(!average_(d)) { return false; }
            {
                auto const wider = magnitude_();
                HWTEST_CHECK(ctx.report,
                             subject,
                             "range",
                             wider > 900 && wider < 1100 && std::abs(wider - normal_) <= 40,
                             "|a| {} mg at the bench's range, {} mg one range up",
                             normal_,
                             wider);
            }
            static_cast<void>(d.template set<W>(Normal));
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
    void begin_(D const& d) {
        sum_   = {};
        count_ = 0;
        static_cast<void>(d.template fresh<G>(seen_));
    }

    bool average_(D const& d) {
        if(d.template fresh<G>(seen_)) {
            auto const& m = d.template latest<G>();
            if constexpr(requires { m.accel[0]; }) {
                for(std::size_t i = 0; i < 3; ++i) { sum_[i] += Kvasir::Units::value(m.accel[i]); }
            } else {
                sum_[0] += Kvasir::Units::value(m.x);
                sum_[1] += Kvasir::Units::value(m.y);
                sum_[2] += Kvasir::Units::value(m.z);
            }
            ++count_;
        }
        return count_ >= averaged;
    }

    /// In mg, from the sums in the sample's own micro-g.
    [[nodiscard]] std::int32_t magnitude_() const {
        double square = 0;
        for(auto const s : sum_) {
            auto const mg = static_cast<double>(s) / count_ / 1000.0;
            square += mg * mg;
        }
        return static_cast<std::int32_t>(std::sqrt(square));
    }

    std::uint8_t                step_{0};
    std::uint32_t               seen_{};
    std::uint32_t               count_{};
    std::array<std::int64_t, 3> sum_{};
    std::int32_t                normal_{};
    typename Clock::time_point  since_{};
};

}   // namespace HwTest
