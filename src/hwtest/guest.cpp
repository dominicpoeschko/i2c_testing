// The hardware test for one chip that has no place on the bench (doc/hwtest.md, "A guest"): the
// switch and the guest behind one of its channels, nothing else in the Bus, so no address of the
// bench's own parts can clash with it in the firmware -- on the wire the channel's other boards
// are still there, and the guest must not share an address with them or with anything in front of
// the switch. The boot scan's lines say what else answers.
//
//     just hwtest-chip 'Chips::Bme280' 5            # chip description, channel
//     just hwtest-chip 'Chips::Ads1115<>' 5 0x49    # and an address other than the description's
//
// The chip is any type of kvasir_devices chips/All.hpp, spelled as in C++. It gets the generic and
// shape checks of every part, and its register oracle if tests/GuestTests.hpp knows one.
#include "ApplicationConfig.hpp"
//
#include "hwtest/Runner.hpp"
#include "hwtest/tests/GuestTests.hpp"

#include <kvasir/StartUp/StartUp.hpp>

namespace {

#if HWTEST_MODE == 2
constexpr auto runMode = HwTest::Mode::interactive;
#elif HWTEST_MODE == 1
constexpr auto runMode = HwTest::Mode::loopback;
#else
constexpr auto runMode = HwTest::Mode::automatic;
#endif

#if HWTEST_GUEST_ADDRESS != 0
using GuestConfig = Kvasir::Engine::At<HWTEST_GUEST_ADDRESS>;
#else
using GuestConfig = Kvasir::Engine::DefaultConfig;
#endif

using Guest    = OnChannel<HWTEST_GUEST_CHIP, HWTEST_GUEST_CHANNEL, GuestConfig>;
using GuestBus = Kvasir::I2C::Bus<I2c1, Clock, Mux, Guest>;
using Raw      = HwTest::RawAccess<GuestBus, Mux, SwitchSharing>;
using Tests    = HwTest::GuestTests<Guest, Raw>::type;

using App = HwTest::Runner<GuestBus,
                           Mux,
                           SwitchSharing,
                           Catalogue,
                           Tests,
                           I2c1,
                           Runtime::StackProtector,
                           Startup,
                           runMode>;

}   // namespace

int main() {
    App app{};
    app.run();
}

template struct Kvasir::Startup::Start<Startup>;
