#pragma once
// The platform every firmware of this repository stands on: the clock, the I2C driver, the
// switch and the gate of a part behind it, and the Startup list - with what only some boards
// have (HW::HasNeoPixel, HW::HasBootRecord, HW::HasResus) built only there. It knows no part
// but the switch: the bench's parts are BenchParts.hpp, and which of them are plugged in is
// the board's list in src/benches/.
#include "HWConfig.hpp"
///

#include <chrono>
#include <kvasir/Devices/I2C/Device.hpp>
#include <kvasir/Devices/I2C/Mux.hpp>
#include <kvasir/Devices/I2C/chips/Tca9548a.hpp>
#include <kvasir/Runtime/Standard.hpp>
#include <type_traits>

using Clock = HW::SystickClock;

// The runtime of every image here (kvasir/Runtime/Standard.hpp): the board's fault handler (the SAM's smaller stack
// reserve), the stack protector, a boot-loop guard, and the boot report as a "Reset cause: ..." line that smoke.py
// begins a boot at, then what the run before ended in.
struct RuntimeOptions {
    using FaultHandler = HW::FaultHandler;
#ifdef I2C_TESTING_REPORT_IN_MAIN   // the Kvasir::Test image (hwtest/suites): its runner reports the boot itself
    using Report = Kvasir::Boot::ReportInMain;
#else
    using Report = Kvasir::Boot::Report<Kvasir::Boot::ParsedLine>;
#endif
};

using Runtime = Kvasir::Runtime::Standard<Clock, RuntimeOptions>;

// The bus: queued, interrupt-driven, with bus recovery. The engine keeps at most one request
// per device in flight, so the queue needs as many slots as the Bus has devices (it
// static_asserts that) and one more for the scanner's probe; the board says how many it has
// the RAM for (40 bytes a slot). The callback size holds the engine's completion lambda: one
// pointer to the device's Pending.
using I2c1 = HW::I2cDriver<Clock, HW::Board::i2cQueueDepth, 16>;

namespace Chips = Kvasir::I2C::Chips;

/// With I2C_TESTING_READ_BACK_MS (`-DI2C_TESTING_READ_BACK_MS=1000`) every part's write groups that read back as
/// written are read back that often (EngineDefaults::readBackInterval): a part that lost its registers without dropping
/// off the bus is configured again, and a register a description gets wrong says so in a warning. 0, the default: the
/// Config as given, and every image is what it was without the option.
template<typename Config>
struct ReadBackAll : Config {
    static constexpr std::chrono::milliseconds readBackInterval{I2C_TESTING_READ_BACK_MS};
};

template<typename Config>
using WithReadBack
  = std::conditional_t<(I2C_TESTING_READ_BACK_MS > 0), ReadBackAll<Config>, Config>;

// The switch: ungated, in front of everything, at 0x71 (BenchWiring.hpp says why not 0x70).
using Mux = Kvasir::I2C::Device<I2c1, Clock, Chips::Tca9548a, WithReadBack<HW::MuxConfig>>;

/// How the parts behind the switch share it (Kvasir::I2C::ShareChannel, HoldChannel,
/// DrainChannel -- Mux.hpp says what each costs -- or a policy of your own). The gates below
/// and the Bus's arbiter for the switch both take it from here, so changing it is this one line.
using SwitchSharing = Kvasir::I2C::ShareChannel;

/// A part behind channel `Channel` of the switch. The Bus binds every device of this kind to
/// the switch and to its own arbiter for it when it is constructed.
template<typename C, std::uint8_t Channel, typename Config = Kvasir::Engine::DefaultConfig>
using OnChannel = Kvasir::I2C::Device<I2c1,
                                      Clock,
                                      C,
                                      WithReadBack<Config>,
                                      Kvasir::NoReset,
                                      Kvasir::I2C::MuxGate<Mux, Channel, SwitchSharing>>;

#include "PlatformExtras.hpp"
