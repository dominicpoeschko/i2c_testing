#pragma once
#include "ApplicationConfig.hpp"
//

#include <bit>
#include <cstdint>
#include <string_view>

// -- from a part's quantities to the numbers a person reads ------------------------------------
//
// Every value goes through its description's own accessor and its own unit. What happens here
// is only the step to the unit a person reads -- centi-degrees to degrees, microamps to
// milliamps -- and that is mp-units' conversion, not a second copy of the chip's arithmetic.
// The pages and the log lines built on it are Views.hpp's.

namespace Readings {
namespace mpu = Kvasir::Units::mpu;
namespace si  = Kvasir::Units::si;

/// A DHT20 is calibrated when its status said so at bring-up, or when the restore run since
/// (Dht20Watch in main.cpp) read the bits back set.
template<typename D>
bool dht20Calibrated(D const& d) {
    return d.state().calibrated()
        || (d.template valid<Chips::Dht20::Restore>()
            && d.template latest<Chips::Dht20::Restore>().calibrated());
}

using Kvasir::Units::celsius;

/// Whole lux for a display: a reading is a quantity, and the panel wants a number.
template<auto R,
         typename Rep>
constexpr int wholeLux(mp_units::quantity<R,
                                          Rep> l) {
    auto const lux = Kvasir::Units::in(l, si::lux);
    return static_cast<int>(lux + (lux < 0.0F ? -0.5F : 0.5F));
}

}   // namespace Readings
