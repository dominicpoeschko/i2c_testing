// Compile only (target hwall_release_log, `just hwtest-compile-all`): the whole hardware test --
// Runner, generic and shape checks, and the register oracle where there is one -- instantiated for
// every chip description of kvasir_devices as a guest. Nobody owns all of these parts; what this
// keeps true is that the day one is plugged in, `just hwtest-chip` builds. A description that
// stops fitting the test (a Sample the shapes cannot read, a Device API it lacks) fails here.
//
// The list is the library's: kvasir_devices chips/Every.hpp. A new chip gets a line there, and is
// compiled here. The firmware itself does nothing.
#include "ApplicationConfig.hpp"
//
#include "hwtest/Runner.hpp"
#include "hwtest/tests/GuestTests.hpp"

#include <kvasir/Devices/I2C/chips/Every.hpp>
#include <kvasir/StartUp/StartUp.hpp>

namespace HwTestAll {
template<typename Chip>
using Guest = OnChannel<Chip, 5>;
template<typename Chip>
using GuestBus = Kvasir::I2C::Bus<I2c1, Clock, Mux, Guest<Chip>>;
template<typename Chip>
using Tests =
  typename HwTest::GuestTests<Guest<Chip>,
                              HwTest::RawAccess<GuestBus<Chip>, Mux, SwitchSharing>>::type;
}   // namespace HwTestAll

/// `run` of the Runner of every chip, named -- which is what makes the compiler build it.
template<typename L>
struct Every;

template<typename... Cs>
struct Every<Kvasir::Engine::List<Cs...>> {
    template<typename Chip>
    using RunnerOf = HwTest::Runner<HwTestAll::GuestBus<Chip>,
                                    Mux,
                                    SwitchSharing,
                                    Catalogue,
                                    HwTestAll::Tests<Chip>,
                                    I2c1,
                                    Runtime::StackProtector,
                                    Startup,
                                    HwTest::Mode::automatic>;

    /// Naming `run` is what has it built; nothing is called.
    static void name() { (static_cast<void>(&RunnerOf<Cs>::run), ...); }
};

// The bench's own PCA9956B is the diagnostics variant, which the library's list does not carry.
using AllChips = Every<Kvasir::I2C::Chips::Every>;
template struct HwTest::Runner<HwTestAll::GuestBus<HW::Pca9956b>,
                               Mux,
                               SwitchSharing,
                               Catalogue,
                               HwTestAll::Tests<HW::Pca9956b>,
                               I2c1,
                               Runtime::StackProtector,
                               Startup,
                               HwTest::Mode::automatic>;

int main() {
    AllChips::name();
    while(true) {}
}

template struct Kvasir::Startup::Start<Startup>;
