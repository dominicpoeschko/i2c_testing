# The wire tap (WireTap.hpp): header only, RP2350 only. `add_subdirectory(<path>/wiretap)` and
# `target_link_libraries(<firmware> PRIVATE wiretap::wiretap)`; the chip package, the SDK and uc_log come from the
# firmware itself. README.md has the rest.
add_library(wiretap INTERFACE)
add_library(wiretap::wiretap ALIAS wiretap)
target_include_directories(wiretap INTERFACE ${CMAKE_CURRENT_SOURCE_DIR})
