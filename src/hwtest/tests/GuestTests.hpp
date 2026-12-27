#pragma once

#include "Registers.hpp"

#include <tuple>

/// Which tests a chip gets when it is the guest (guest.cpp): the registers its description is held
/// to, if it names any (`Identity`, `AfterBringUp`). The generic and the shape checks come with
/// the Runner for every chip; the tests that need a particular write group or a second part are
/// the bench's (main.cpp) and move here as chips get a guest run of their own.
namespace HwTest {

template<typename D, typename Raw, bool = hasRegisters<typename D::Chip>>
struct GuestTests {
    using type = std::tuple<RegistersTest<D, Raw>>;
};

template<typename D, typename Raw>
struct GuestTests<D, Raw, false> {
    using type = std::tuple<>;
};

}   // namespace HwTest
