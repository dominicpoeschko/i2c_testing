#pragma once
// The engine features the matrix switches (kvasir_work plans/engine_minimal/PLAN.md). CMake builds
// one matrix_m<mask> target per entry of I2C_TESTING_MATRIX_MASKS and passes the mask as
// ENGINE_FEATURES_OFF: bit n set = feature n off. Mask 0 is everything on, the engine as it was
// before any switch existed, so its row stays comparable with every later one.
//
// A feature gets its bit here once, and keeps it: a new feature takes the next free bit, so an old
// mask still means the same combination and the rows in doc/engine-matrix.csv stay comparable.
#include <cstdint>

#ifndef ENGINE_FEATURES_OFF
    #define ENGINE_FEATURES_OFF 0
#endif

namespace Matrix {

enum class Feature : std::uint8_t {
    switchable,      ///< Bridge / Config::enabled(): link() can say `offline`
    presence,        ///< parking a part that does not answer, and finding it back
    inFlightNet,     ///< the engine's own timeout on a submitted request
    timestamps,      ///< the bus completion time of every sample (takeGaps)
    stats,           ///< samples / rejected / errors counters
    answers,         ///< request<G>() tickets and answer<G>()
    runtimePeriod,   ///< period<G>(ms) at run time
    faultBackoff,    ///< hold-off and re-init after repeated faults
    rest,            ///< resting turns: the engine skips turns with nothing due
};

inline constexpr std::uint32_t off = ENGINE_FEATURES_OFF;

/// The features the engine can switch off so far: a mask with any other bit set does not build.
/// Each phase of the plan that adds a port feature adds its bit here.
inline constexpr std::uint32_t canSwitchOff = (1U << static_cast<unsigned>(Feature::switchable))
                                            | (1U << static_cast<unsigned>(Feature::presence))
                                            | (1U << static_cast<unsigned>(Feature::inFlightNet))
                                            | (1U << static_cast<unsigned>(Feature::timestamps))
                                            | (1U << static_cast<unsigned>(Feature::stats))
                                            | (1U << static_cast<unsigned>(Feature::runtimePeriod))
                                            | (1U << static_cast<unsigned>(Feature::faultBackoff))
                                            | (1U << static_cast<unsigned>(Feature::rest));

static_assert((off & ~canSwitchOff) == 0,
              "ENGINE_FEATURES_OFF switches off a feature the engine cannot switch off yet "
              "(src/matrix/Features.hpp, CanSwitchOff)");

[[nodiscard]] constexpr bool on(Feature f) { return (off & (1U << static_cast<unsigned>(f))) == 0; }

}   // namespace Matrix
