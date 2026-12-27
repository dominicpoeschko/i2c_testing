// A probe for the TLV493D-A1B6 on i2c1 (bench of 2026-09-19: on channel 6 the part came up at
// 0x5E, gave four samples, stopped answering and was then found at 0x1F, and SDA was stuck low
// every few seconds). No Device engine here: every transaction is one request, waited for, so the
// log says what the part did and after what.
//
//     kvasir_bench.py flash i2c_testing/build tlvprobe_sanitize     # printer: log_tlvprobe_sanitize
//
// With a switch at 0x71 it opens channel 6 alone, so the part has its neighbours on the wire;
// without one the part is alone on the wire. Then, as `TLV|` lines:
//   1. the wire at rest, and which of the part's two addresses answers (user manual 5.2: the
//      address is read from SDA at every power-up and every general reset, 0x5E high, 0x1F low);
//   2. the ten registers, and the configuration built from the factory bytes (the driver's own
//      Chips::Tlv493d::configuration), written once;
//   3. a readout of seven bytes every 50 ms as the driver's Field group does, in phases of 10 s:
//      readouts only / with the driver's Configure every 500 ms / with a read of one neighbour
//      after each readout, 1 ms later and then straight after it (inside the conversion the
//      readout started) -- one phase per neighbour; then with the switch going to channel 7 and
//      back around each readout, as the bench firmware's gates do. Each phase ends in a `verdict`
//      line (its last number also counts switch writes that were not acknowledged).
// A readout that is not acknowledged logs the wire's levels and probes both addresses; a part
// found at the other address is configured there and the run goes on, counted as a move.
#include "ApplicationConfig.hpp"
//
#include <array>
#include <atomic>
#include <chrono>
#include <cmake_git_version/version.hpp>
#include <cstddef>
#include <cstdint>
#include <kvasir/StartUp/StartUp.hpp>
#include <span>
#include <string_view>

namespace {

using Chip   = Chips::Tlv493d;
using Result = I2c1::Result;

struct Transfer {
    std::atomic<bool>   done{false};
    std::atomic<Result> result{Result::failed};
};

/// One request, waited for. The spans stay valid: the caller waits here.
Result transfer(std::uint8_t               address,
                std::span<std::byte const> tx,
                std::span<std::byte>       rx) {
    static Transfer t;
    t.done.store(false, std::memory_order_relaxed);
    I2c1::Request req{};
    req.address     = address;
    req.sendData    = tx;
    req.receiveData = rx;
    req.callback    = [](Result r) {
        t.result.store(r, std::memory_order_relaxed);
        t.done.store(true, std::memory_order_release);
    };
    while(!I2c1::submit(req)) { I2c1::turn(); }
    while(!t.done.load(std::memory_order_acquire)) { I2c1::turn(); }
    return t.result.load(std::memory_order_relaxed);
}

void wait(std::chrono::microseconds d) {
    auto const until = Clock::now() + d;
    while(Clock::now() < until) { I2c1::turn(); }
}

std::string_view name(Result r) {
    return r == Result::ok ? "ok" : r == Result::nack ? "NAK" : "FAILED";
}

std::string_view level(bool high) { return high ? "high" : "LOW"; }

void logWire(std::string_view when) {
    UC_LOG_I(
      "TLV| wire {}: SDA {}, SCL {}; i2c{} since boot: {} timeout(s), {} stuck while idle, "
      "{} recovery sequence(s)",
      when,
      level(I2c1::Recovery::sdaIsHigh()),
      level(I2c1::Recovery::sclIsHigh()),
      HW::Board::i2cInstance,
      I2c1::timeouts(),
      I2c1::Recovery::idleStuck(),
      I2c1::Recovery::recoveries());
}

/// Which of the two addresses acknowledges a one-byte read; 0 for neither.
std::uint8_t findPart() {
    std::uint8_t found = 0;
    for(auto const address : Chip::addresses) {
        std::array<std::byte, 1> rx{};
        auto const               r = transfer(static_cast<std::uint8_t>(address), {}, rx);
        UC_LOG_I("TLV| probe {:#04x}: {}", static_cast<std::uint8_t>(address), name(r));
        if(r == Result::ok && found == 0) { found = static_cast<std::uint8_t>(address); }
        wait(Chip::conversionGap);
    }
    return found;
}

/// The driver's Configure run: ten registers read, the configuration built from the factory
/// bytes, written. False if either transaction was not acknowledged.
bool configure(std::uint8_t address,
               bool         verbose) {
    std::array<std::byte, 10> reg{};
    auto const                rr = transfer(address, {}, reg);
    wait(Chip::conversionGap);
    if(rr != Result::ok) {
        UC_LOG_W("TLV| configure: the read of 10 registers at {:#04x}: {}", address, name(rr));
        return false;
    }
    auto const               u = [&](std::size_t i) { return static_cast<std::uint8_t>(reg[i]); };
    auto const               c = Chip::configuration(u(7), u(8), u(9));
    std::array<std::byte, 4> tx{};
    for(std::size_t i = 0; i < c.size(); ++i) { tx[i] = static_cast<std::byte>(c[i]); }
    auto const wr = transfer(address, tx, {});
    wait(Chip::conversionGap);
    if(verbose || wr != Result::ok) {
        UC_LOG_I(
          "TLV| registers {:#04x} {:#04x} {:#04x} {:#04x} {:#04x} {:#04x} {:#04x}, factory "
          "{:#04x} {:#04x} {:#04x}",
          u(0),
          u(1),
          u(2),
          u(3),
          u(4),
          u(5),
          u(6),
          u(7),
          u(8),
          u(9));
        UC_LOG_I("TLV| configuration {:#04x} {:#04x} {:#04x} {:#04x} written to {:#04x}: {}",
                 c[0],
                 c[1],
                 c[2],
                 c[3],
                 address,
                 name(wr));
    }
    return wr == Result::ok;
}

constexpr std::uint8_t muxAddress = 0x71;   // doc/bench-wiring.md: A0 closed

/// One channel of the switch alone, without a word in the log.
Result selectChannel(unsigned channel) {
    std::array<std::byte, 1> const mask{static_cast<std::byte>(1U << channel)};
    return transfer(muxAddress, mask, {});
}

/// The switch, if there is one: channel 6 alone. Without a switch the part is on the wire itself.
void selectChannel6() {
    auto const r = selectChannel(6);
    UC_LOG_I("TLV| switch at {:#04x}, channel 6 alone: {} ({})",
             muxAddress,
             name(r),
             std::string_view{r == Result::ok ? "the part and its neighbours behind it"
                                              : "no switch: the part alone on the wire"});
}

/// Traffic to another board of channel 6, as its driver makes it: one register pointer byte, a
/// repeated start, eight bytes read. Reads only; what comes back does not matter here.
///
/// The addresses and the names are two tables on purpose: the names are only ever logged, and a
/// build without logging must not carry them. As members of one struct they did - the array is
/// indexed at run time for the address, so all of it stayed in the image (five names in
/// tlvprobe_release, 2026-09-20).
constexpr std::array<std::uint8_t, 5> neighbours{0x6B,
                                                 0x19,
                                                 0x36,
                                                 0x5A,
                                                 0x40};   // bench-wiring.md, CH6
[[maybe_unused]] constexpr std::array<std::string_view, neighbours.size()>
  neighbourNames{"LSM6DSO", "IIS2DULPX", "AS5600", "MPR121", "INA237"};

enum class Traffic : std::uint8_t {
    none,
    configure,      ///< the driver's Configure every 500 ms
    afterGap,       ///< a neighbour read 1 ms after each readout: outside the conversion it started
    inConversion,   ///< a neighbour read straight after each readout: inside that conversion
    switching,   ///< the switch to channel 7 and back to 6 around each readout, as the bench firmware does
    switchingBusy,   ///< the same, with a read of the LSM303AGR (0x19, channel 7) while channel 6 is cut off
    switchingInConversion,   ///< the switch away from channel 6 straight after the readout
};

struct Phase {
    Traffic     traffic;
    std::size_t neighbour;   // index into Neighbours
};

constexpr auto phaseTime   = std::chrono::seconds{10};
constexpr auto readoutTime = std::chrono::milliseconds{50};   // the driver's Field period

constexpr auto phases = [] {
    std::array<Phase, 5 + 2 * neighbours.size()> p{};
    p[0] = {Traffic::none, 0};
    p[1] = {Traffic::configure, 0};
    for(std::size_t i = 0; i < neighbours.size(); ++i) {
        p[2 + i]                     = {Traffic::afterGap, i};
        p[2 + neighbours.size() + i] = {Traffic::inConversion, i};
    }
    p[2 + 2 * neighbours.size()] = {Traffic::switching, 0};
    p[3 + 2 * neighbours.size()] = {Traffic::switchingBusy, 0};
    p[4 + 2 * neighbours.size()] = {Traffic::switchingInConversion, 0};
    return p;
}();

std::string_view name(Traffic t) {
    switch(t) {
    case Traffic::none:         return "readouts only";
    case Traffic::configure:    return "readouts and the driver's configuration every 500 ms";
    case Traffic::afterGap:     return "a neighbour read 1 ms after each readout";
    case Traffic::inConversion: return "a neighbour read straight after each readout";
    case Traffic::switching:    return "the switch to channel 7 and back around each readout";
    case Traffic::switchingBusy:
        return "the switch to channel 7, a read there, and back around each readout";
    case Traffic::switchingInConversion:
        return "the switch to channel 7 straight after each readout, back before the next";
    }
    return "?";
}

constexpr bool isSwitching(Traffic t) {
    return t == Traffic::switching || t == Traffic::switchingBusy
        || t == Traffic::switchingInConversion;
}

struct Verdict {
    std::uint32_t readouts{};
    std::uint32_t lost{};    // readouts not acknowledged
    std::uint32_t moves{};   // the part found at its other address afterwards
    std::uint32_t stalled{};
    std::uint32_t neighbourNaks{};
    std::uint32_t resets{};   // general calls sent because the frame counter stood still
};

/// The cure for the A1B6's hung ADC (user manual 5.6 and 5.7.1): a general call. 0xFF keeps SDA
/// high while the part reads its address again, so it comes back at 0x5E (Infineon's
/// Tlv493d::resetSensor; Chips::GeneralCall has the same).
void generalReset() {
    std::array<std::byte, 1> const ones{std::byte{0xFF}};
    auto const                     r = transfer(0x00, ones, {});
    UC_LOG_W("TLV| general call 0xFF: {}", name(r));
    wait(Chip::startupDelay);
}

/// So many readouts in a row with the same frame counter: the ADC hangs.
constexpr int stalledLimit = 20;

[[noreturn]] void run() {
    UC_LOG_D("{}", CMakeGitVersion::fullVersion);
    UC_LOG_I("TLV| probe for a TLV493D on {} at {} Hz",
             HW::Board::i2cWhere,
             HW::I2c1Config::baudRate);
    wait(Chip::startupDelay);
    logWire("at boot");

    std::uint8_t                       address = 0;
    std::uint32_t                      samples{};
    std::uint32_t                      cycle{};
    std::array<Verdict, phases.size()> verdicts{};

    while(true) {
        ++cycle;
        for(std::size_t p = 0; p < phases.size(); ++p) {
            auto const& phase   = phases[p];
            auto&       verdict = verdicts[p];
            auto const  other   = neighbours[phase.neighbour];

            while(address == 0) {
                selectChannel6();
                address = findPart();
                if(address == 0) {
                    logWire("with no part answering");
                    wait(std::chrono::seconds{1});
                } else if(!configure(address, true)) {
                    address = 0;
                    wait(std::chrono::seconds{1});
                }
            }
            bool const withNeighbour
              = phase.traffic == Traffic::afterGap || phase.traffic == Traffic::inConversion;
            UC_LOG_I("TLV| phase {} of {}: {}{}{}; part at {:#04x}",
                     p + 1,
                     phases.size(),
                     name(phase.traffic),
                     std::string_view{withNeighbour ? ", neighbour " : ""},
                     withNeighbour ? neighbourNames[phase.neighbour] : std::string_view{},
                     address);

            auto const phaseEnd      = Clock::now() + phaseTime;
            auto       nextReadout   = Clock::now();
            auto       nextConfigure = Clock::now() + std::chrono::milliseconds{500};
            int        lastFrame     = -1;
            int        stalledInARow = 0;

            while(Clock::now() < phaseEnd) {
                I2c1::turn();
                auto const now = Clock::now();

                if(phase.traffic == Traffic::configure && now >= nextConfigure) {
                    nextConfigure = now + std::chrono::milliseconds{500};
                    if(!configure(address, false)) { logWire("after the configuration failed"); }
                }

                if(now < nextReadout) { continue; }
                nextReadout         = now + readoutTime;
                bool const switches = isSwitching(phase.traffic);
                if(switches) {
                    if(selectChannel(6) != Result::ok) { ++verdict.neighbourNaks; }
                }
                std::array<std::byte, 7> rx{};
                auto const               r = transfer(address, {}, rx);
                if(switches) {
                    if(phase.traffic != Traffic::switchingInConversion) {
                        wait(Chip::conversionGap);
                    }
                    if(selectChannel(7) != Result::ok) { ++verdict.neighbourNaks; }
                    if(phase.traffic == Traffic::switchingBusy) {
                        std::array<std::byte, 1> const pointer{std::byte{0x00}};
                        std::array<std::byte, 8>       data{};
                        if(transfer(0x19, pointer, data) != Result::ok) { ++verdict.neighbourNaks; }
                    }
                }

                if(withNeighbour) {
                    if(phase.traffic == Traffic::afterGap) { wait(Chip::conversionGap); }
                    std::array<std::byte, 1> const pointer{std::byte{0x00}};
                    std::array<std::byte, 8>       data{};
                    if(transfer(other, pointer, data) != Result::ok) { ++verdict.neighbourNaks; }
                }
                wait(Chip::conversionGap);

                if(r == Result::ok) {
                    ++samples;
                    ++verdict.readouts;
                    auto const frame = (static_cast<unsigned>(rx[3]) >> 2U) & 0x3U;
                    if(static_cast<int>(frame) == lastFrame) {
                        ++verdict.stalled;
                        ++stalledInARow;
                    } else {
                        stalledInARow = 0;
                    }
                    lastFrame = static_cast<int>(frame);
                    if(stalledInARow >= stalledLimit) {
                        ++verdict.resets;
                        UC_LOG_W(
                          "TLV| phase {}: the frame counter stood at {} for {} readouts -- the "
                          "ADC hangs (user manual 5.6)",
                          p + 1,
                          frame,
                          stalledInARow);
                        if(switches) { selectChannel6(); }
                        generalReset();
                        address = findPart();
                        if(address == 0 || !configure(address, true)) {
                            address = 0;
                            break;
                        }
                        stalledInARow = 0;
                        lastFrame     = -1;
                    }
                    continue;
                }

                ++verdict.lost;
                UC_LOG_W("TLV| phase {}: readout at {:#04x} after {} good one(s): {}",
                         p + 1,
                         address,
                         samples,
                         name(r));
                logWire("after that readout");
                if(switches) { selectChannel6(); }
                auto const found = findPart();
                if(found != 0 && found != address) {
                    ++verdict.moves;
                    UC_LOG_E(
                      "TLV| phase {}: the part MOVED from {:#04x} to {:#04x}: it was reset "
                      "and read its address again",
                      p + 1,
                      address,
                      found);
                }
                address = found;
                if(address == 0 || !configure(address, true)) {
                    address = 0;
                    break;   // the next phase finds it again
                }
                lastFrame = -1;
            }

            UC_LOG_I(
              "TLV| verdict, cycle {}, phase {} ({}{}{}): {} readout(s), {} lost, {} move(s), "
              "{} stalled frame(s), {} general reset(s), {} neighbour read(s) not acknowledged",
              cycle,
              p + 1,
              name(phase.traffic),
              std::string_view{withNeighbour ? ", " : ""},
              withNeighbour ? neighbourNames[phase.neighbour] : std::string_view{},
              verdict.readouts,
              verdict.lost,
              verdict.moves,
              verdict.stalled,
              verdict.resets,
              verdict.neighbourNaks);
            logWire("at the end of the phase");
            if(isSwitching(phase.traffic)) { selectChannel6(); }
        }
    }
}

}   // namespace

int main() { run(); }

template struct Kvasir::Startup::Start<Startup>;
