cmake_minimum_required(VERSION 3.28)

if(NOT KVASIR_ROOT)
    if(DEFINED ENV{KVASIR_ROOT})
        set(KVASIR_ROOT $ENV{KVASIR_ROOT})
    else()
        message(
            FATAL_ERROR
                "KVASIR_ROOT is not set. Please set it as a CMake variable (-DKVASIR_ROOT=<path>) or environment variable (export KVASIR_ROOT=<path>)"
        )
    endif()
endif()

# The board decides the chip, and the chip package has to be known before kvasir.cmake is included. The justfile passes
# the matching CHIP_ROOT (chip_rp2350 for feather and pico2w, chip_rp2040 for pico, chip_atsamd21 for itsybitsy); a
# mismatch is refused after the include, against the package's own identity, rather than compiling one chip against the
# other's headers. One build tree per board.
set(I2C_TESTING_BOARD
    "feather"
    CACHE STRING "Which board: feather (Feather RP2350), pico (RP2040), pico2w (Pico 2 W) or itsybitsy (ATSAMD21G18A)")
set_property(CACHE I2C_TESTING_BOARD PROPERTY STRINGS feather pico pico2w itsybitsy)
if(I2C_TESTING_BOARD STREQUAL "feather")
    set(I2C_TESTING_BOARD_HEADER "boards/Feather.hpp")
    set(_chip_id KVASIR_CHIP_RP2350)
    set(_board_is_rp TRUE)
elseif(I2C_TESTING_BOARD STREQUAL "pico")
    set(I2C_TESTING_BOARD_HEADER "boards/Pico.hpp")
    set(_chip_id KVASIR_CHIP_RP2040)
    set(_board_is_rp TRUE)
elseif(I2C_TESTING_BOARD STREQUAL "pico2w")
    set(I2C_TESTING_BOARD_HEADER "boards/Pico2W.hpp")
    set(_chip_id KVASIR_CHIP_RP2350)
    set(_board_is_rp TRUE)
elseif(I2C_TESTING_BOARD STREQUAL "itsybitsy")
    set(I2C_TESTING_BOARD_HEADER "boards/ItsyBitsy.hpp")
    set(_chip_id KVASIR_CHIP_ATSAMD21G18A)
    set(_board_is_rp FALSE)
    # chip_atsamd21 defaults to the ATSAMD21G17L (16 KB of RAM); the ItsyBitsy M0 Express carries the G18A.
    set(KVASIR_ATSAMD21_MPU ATSAMD21G18A)
else()
    message(FATAL_ERROR "I2C_TESTING_BOARD must be feather, pico, pico2w or itsybitsy, not '${I2C_TESTING_BOARD}'")
endif()

# One config header per board target (the log sink and clock, src/config/): no board #if in a header. The combo has its
# own (both cores log).
set(I2C_TESTING_CONFIG_HEADER src/config/kvasir_config_${I2C_TESTING_BOARD}.hpp)
set(I2C_TESTING_COMBO_CONFIG_HEADER src/config/kvasir_config_combo.hpp)

include(${KVASIR_ROOT}/cmake/kvasir.cmake)

# the package's identity (its kvasir_chip DEFINITIONS, what every TU gets), not a file in it
kvasir_chip_get(_chip_ids DEFINITIONS)
if(NOT "${_chip_id}=1" IN_LIST _chip_ids)
    message(FATAL_ERROR "board ${I2C_TESTING_BOARD} needs the ${_chip_id} chip package: CHIP_ROOT='${CHIP_ROOT}' "
                        "defines ${_chip_ids}")
endif()

project(
    "i2c_testing"
    VERSION 0.1.0
    DESCRIPTION "The I2C bench: kvasir_devices' drivers against real parts, on an RP2350, an RP2040 or a SAM D21")

include(${KVASIR_ROOT}/cmake/util.cmake)

# The drawing library is the gfx repository (gfx::gfx, with mcufont's decoder and encoder), resolved as a sibling
# checkout, the same convention wiznet_playground uses for slook. The OLEDs are chip descriptions in kvasir_devices
# (chips/Ssd1306.hpp, MonoPanel.hpp) that gfx::MonoFrame draws through.
if(NOT GFX_ROOT)
    if(DEFINED ENV{GFX_ROOT})
        set(GFX_ROOT $ENV{GFX_ROOT})
    else()
        get_filename_component(GFX_ROOT "${CMAKE_CURRENT_LIST_DIR}/../gfx" ABSOLUTE)
    endif()
endif()
if(NOT EXISTS "${GFX_ROOT}/CMakeLists.txt")
    message(FATAL_ERROR "GFX_ROOT does not point at a gfx checkout: ${GFX_ROOT}")
endif()
add_subdirectory(${GFX_ROOT} ${CMAKE_BINARY_DIR}/gfx_build)

message(STATUS "i2c_testing: GFX_ROOT=${GFX_ROOT}")

include(cmake/fonts.cmake)
i2c_testing_fonts()

# The NeoPixel (the Feather's, on GPIO21): the chip layer's WS2812 driver, whose PIO program the compiler assembles
# (chip_rp_common pio/ws2812.hpp). A board header says whether the board has the LED (HW::Board::NeoPixelPin).
set(_board_libraries kvasir::devices)

# The bench lives on main()'s stack (src/main.cpp `App`). The SAM D21 has 32 KB of RAM in all.
if(I2C_TESTING_BOARD STREQUAL "itsybitsy")
    set(_stack 12k)
else()
    set(_stack 64k)
endif()

# Which parts are plugged in: src/benches/<name>.hpp, one type list. The default is the board's own file; any other list
# runs on any board that has the flash and the RAM for it (`just board=itsybitsy bench=climate build`).
set(I2C_TESTING_BENCH
    ""
    CACHE STRING "the part list, a file name in src/benches/ without .hpp; empty: the board's own")
if(I2C_TESTING_BENCH STREQUAL "" AND I2C_TESTING_BOARD STREQUAL "pico2w")
    set(_bench feather) # the Feather's cable on GP20/GP21: its list, not a copy (doc/bench-wiring.md)
elseif(I2C_TESTING_BENCH STREQUAL "")
    set(_bench ${I2C_TESTING_BOARD})
else()
    set(_bench ${I2C_TESTING_BENCH})
endif()
if(NOT EXISTS "${CMAKE_CURRENT_LIST_DIR}/src/benches/${_bench}.hpp")
    message(FATAL_ERROR "no part list src/benches/${_bench}.hpp")
endif()
message(STATUS "i2c_testing: board ${I2C_TESTING_BOARD}, parts ${_bench}, chip package ${CHIP_ROOT}")

# The ISR log stress (src/IsrLogStress.hpp): two timer alarms at different priorities logging hard. A bench test of
# uc_log's ISR record guard, not part of the normal firmware.
option(I2C_TESTING_ISR_LOG_STRESS "log from two nested interrupts, to test the log path" OFF)

kvasir_executable_variants(
    ""
    CONFIG_HEADER
    ${I2C_TESTING_CONFIG_HEADER}
    SOURCES
    src/main.cpp
    LIBRARIES
    ${_board_libraries}
    MIN_STACK_SIZE
    ${_stack}
    OPTIMIZATION
    size
    # the post-link stack bound (Kvasir_SDK cmake/tools/stack_bound.py, <variant>_stack.txt) over MIN_STACK_SIZE or the
    # fault reserve fails the link
    STACK_BOUND_CHECK)

# The hardware test (src/hwtest, doc/hwtest.md): the same bench, run once and judged, one HWTEST| line per check.
# HWTEST_MODE says how much it may ask of the bench: auto (nothing but the bus), loopback (plus the wires of
# doc/hwtest-wiring.md), interactive (plus somebody at the bench).
set(HWTEST_MODE
    "auto"
    CACHE STRING "what the hardware test may ask of the bench: auto, loopback or interactive")
set_property(CACHE HWTEST_MODE PROPERTY STRINGS auto loopback interactive)
# A diagnosis, not a run to judge: core 1 records every SDA/SCL edge from reset on, frozen at the first stuck SDA and
# logged as TAP| lines. The tap is a component of its own, made to be copied into other RP2350 projects: wiretap/
# (WireTap.hpp, wiretap_decode.py, README.md).
add_subdirectory(wiretap)
option(I2C_TESTING_WIRETAP "the bench firmware records i2c1's edges up to the first lost UBX frame (release_log)" OFF)
# Each part at its own clock (I2CConfig::perDeviceClock): the GNSS and six sensors get a rate of their own, 100..400 kHz
# (src/BenchParts.hpp `Clk`). Off, every image is the one built without the feature.
option(I2C_TESTING_MIXED_CLOCKS "run seven bench parts at clocks of their own, switched between transfers" OFF)
# Every part's write groups read back this often (kvasir_devices EngineDefaults::readBackInterval, src/Platform.hpp
# `WithReadBack`): a part reset behind the engine's back is configured again. 0 (off): every image is the one built
# without it.
set(I2C_TESTING_READ_BACK_MS
    0
    CACHE STRING "read back every part's write groups this often, in milliseconds; 0: off")
option(HWTEST_WIRETAP "the hardware test records i2c1's edges up to the first stuck SDA" OFF)
if(HWTEST_MODE STREQUAL "auto")
    set(_hwtest_mode 0)
elseif(HWTEST_MODE STREQUAL "loopback")
    set(_hwtest_mode 1)
elseif(HWTEST_MODE STREQUAL "interactive")
    set(_hwtest_mode 2)
else()
    message(FATAL_ERROR "HWTEST_MODE is auto, loopback or interactive, not '${HWTEST_MODE}'")
endif()

# COVERAGE: hwtest_coverage, which driver paths a suite run executes (`kvasir_bench.py coverage build hwtest_coverage`
# after `scripts/hwtest.py --variant hwtest_coverage`; clang trees only)
kvasir_executable_variants(
    hwtest
    CONFIG_HEADER
    ${I2C_TESTING_CONFIG_HEADER}
    SOURCES
    src/hwtest/main.cpp
    LIBRARIES
    ${_board_libraries}
    MIN_STACK_SIZE
    ${_stack}
    OPTIMIZATION
    size
    COVERAGE)

# The hardware test as Kvasir::Test suites (src/hwtest/main.cpp + suites/, doc/hwtest.md "As Kvasir::Test suites"): the
# same run, one test per HWTEST check, judged by Kvasir_SDK/tools/kvasir_test.py. The checks (suites/Checks.hpp, written
# by scripts/hwtest_suites.py from a hwtest log) are more than one image's run state holds, so the image comes in parts
# of whole segments: hwtest_suites_<part>_<variant>. Automatic mode only. With -DKVASIR_DEVICE_TESTS=ON each part is a
# ctest (`ctest --test-dir build -L device`).
set(_hwtest_suites_variants)
foreach(part 0 1)
    kvasir_executable_variants(
        hwtest_suites_${part}
        CONFIG_HEADER
        ${I2C_TESTING_CONFIG_HEADER}
        SOURCES
        src/hwtest/main.cpp
        LIBRARIES
        ${_board_libraries}
        MIN_STACK_SIZE
        ${_stack}
        OPTIMIZATION
        size
        VARIANTS
        release_log
        sanitize)
    foreach(variant release_log sanitize)
        target_compile_definitions(
            hwtest_suites_${part}_${variant} PRIVATE HWTEST_MODE=0 HWTEST_SUITES=1 HWTEST_SUITES_PART=${part}
                                                     I2C_TESTING_REPORT_IN_MAIN=1)
        # every HWTEST verdict counted for its test: the record hook, before Report.hpp
        target_compile_options(
            hwtest_suites_${part}_${variant}
            PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:SHELL:-include ${CMAKE_CURRENT_LIST_DIR}/src/hwtest/suites/Record.hpp>")
        list(APPEND _hwtest_suites_variants hwtest_suites_${part}_${variant})
    endforeach()
    # the whole bench in ~3 minutes a part (bring-up, soak, the chip tests)
    kvasir_device_test_ctests(hwtest_suites_${part} TIMEOUT 600 LABELS i2c_testing)
endforeach()

# The guest (src/hwtest/guest.cpp): the hardware test for one chip that has no place on the bench, behind one channel of
# the switch. HWTEST_GUEST is the chip description as C++ spells it (Chips::Bme280, Chips::Ads1115<>),
# HWTEST_GUEST_CHANNEL the channel it is plugged into, HWTEST_GUEST_ADDRESS its address when that is not the
# description's. `just hwtest-chip`.
set(HWTEST_GUEST
    "Chips::Tmp117"
    CACHE STRING "the chip description the guest firmware tests")
set(HWTEST_GUEST_CHANNEL
    "5"
    CACHE STRING "the channel of the switch the guest is behind, 0..7")
set(HWTEST_GUEST_ADDRESS
    "0"
    CACHE STRING "the guest's 7-bit address, 0 for the description's own")

kvasir_executable_variants(
    hwguest
    CONFIG_HEADER
    ${I2C_TESTING_CONFIG_HEADER}
    SOURCES
    src/hwtest/guest.cpp
    LIBRARIES
    ${_board_libraries}
    MIN_STACK_SIZE
    ${_stack}
    OPTIMIZATION
    size)

# Compile only (src/hwtest/all.cpp): the hardware test instantiated for every chip description. Minutes of compile time,
# so not part of `all`: `just hwtest-compile-all`.
kvasir_executable_variants(
    hwall
    CONFIG_HEADER
    ${I2C_TESTING_CONFIG_HEADER}
    SOURCES
    src/hwtest/all.cpp
    LIBRARIES
    ${_board_libraries}
    MIN_STACK_SIZE
    ${_stack}
    OPTIMIZATION
    size)
# The TLV493D probes, one target so one log printer serves both: TLVPROBE_ENGINE 0 is src/probe/tlv493d.cpp (that one
# part without the Device engine, every transaction logged), 1..7 is src/probe/ch6.cpp (the Device engine on channel 6
# with a chosen set of the part's neighbours; the file lists the sets).
set(TLVPROBE_ENGINE
    "0"
    CACHE STRING "0: the raw TLV493D probe; 1..7: the Device engine on channel 6, see src/probe/ch6.cpp")
# ch6.cpp and the wire tap are the Feather's: the engines name the whole bench, the pad sweeps write the RP2350's
# PADS_BANK0 by address, and the tap needs a second core AND a cycle counter (the RP2040's Cortex-M0+ has no DWT).
if(NOT I2C_TESTING_BOARD STREQUAL "feather")
    if(NOT TLVPROBE_ENGINE STREQUAL "0")
        message(FATAL_ERROR "TLVPROBE_ENGINE ${TLVPROBE_ENGINE} (src/probe/ch6.cpp) is for board feather only; "
                            "engine 0, the raw TLV493D probe, runs on every board")
    endif()
    if(I2C_TESTING_WIRETAP OR HWTEST_WIRETAP)
        message(FATAL_ERROR "the wire tap (wiretap/WireTap.hpp) needs the RP2350: board feather only")
    endif()
endif()
if(TLVPROBE_ENGINE STREQUAL "0")
    set(_tlvprobe_source src/probe/tlv493d.cpp)
else()
    set(_tlvprobe_source src/probe/ch6.cpp)
endif()
kvasir_executable_variants(
    tlvprobe
    CONFIG_HEADER
    ${I2C_TESTING_CONFIG_HEADER}
    SOURCES
    ${_tlvprobe_source}
    LIBRARIES
    ${_board_libraries}
    MIN_STACK_SIZE
    ${_stack}
    OPTIMIZATION
    size)
set(TLVPROBE_I2C_HZ
    "400000"
    CACHE STRING "the I2C clock of the probes")
foreach(variant tlvprobe_debug tlvprobe_release tlvprobe_release_log tlvprobe_sanitize)
    target_compile_definitions(${variant} PRIVATE TLVPROBE_ENGINE=${TLVPROBE_ENGINE}
                                                  I2C_TESTING_I2C_HZ=${TLVPROBE_I2C_HZ})
endforeach()

set_target_properties(hwall_debug hwall_release hwall_release_log hwall_sanitize PROPERTIES EXCLUDE_FROM_ALL TRUE)
# The debug variant is unoptimised code, and 256 KB of flash do not hold it: with the ItsyBitsy's own part list the
# bench firmware is 47 KB over, the guest 140 KB, the hardware test 727 KB (2026-09-20). They can still be asked for by
# name (a shorter part list may fit); `all` and `just build-all` leave them out there.
if(I2C_TESTING_BOARD STREQUAL "itsybitsy")
    set_target_properties(debug hwtest_debug hwguest_debug tlvprobe_debug PROPERTIES EXCLUDE_FROM_ALL TRUE)
endif()
# The unoptimised hardware test of the whole bench for a Cortex-M0+ links on the Pico, but the step after the link
# (uc_log's generate_string_constants.py) then grew to 58 GB of RAM and was ended by the kernel's OOM killer, twice
# (2026-09-20). Not built unless asked for by name - and do not ask for it without a memory limit.
if(I2C_TESTING_BOARD STREQUAL "pico")
    set_target_properties(hwtest_debug PROPERTIES EXCLUDE_FROM_ALL TRUE)
endif()
# the coverage variant exists in the clang trees only
set(_coverage_variants)
if(TARGET hwtest_coverage)
    list(APPEND _coverage_variants hwtest_coverage)
endif()

foreach(
    variant
    hwtest_debug
    hwtest_release
    hwtest_release_log
    hwtest_sanitize
    ${_coverage_variants}
    hwguest_debug
    hwguest_release
    hwguest_release_log
    hwguest_sanitize)
    target_compile_definitions(${variant} PRIVATE HWTEST_MODE=${_hwtest_mode})
    if(HWTEST_WIRETAP)
        target_compile_definitions(${variant} PRIVATE HWTEST_WIRETAP=1)
    endif()
endforeach()
foreach(variant hwguest_debug hwguest_release hwguest_release_log hwguest_sanitize)
    target_compile_definitions(
        ${variant} PRIVATE "HWTEST_GUEST_CHIP=${HWTEST_GUEST}" HWTEST_GUEST_CHANNEL=${HWTEST_GUEST_CHANNEL}
                           HWTEST_GUEST_ADDRESS=${HWTEST_GUEST_ADDRESS})
endforeach()

# The combo (src/Combo.hpp): the bench firmware with the USB stress device of usb_playground next to the bus and a
# worker on core 1, so one image exercises I2C, USB and logging from both cores at once. `usbstress tty --board feather`
# drives its USB side, scripts/combo_check.py judges its log. The Feather only (the RP2350's two cores, TIMER0 as the
# log clock both cores read); it takes the stress device's sources from a usb_playground checkout next to this one and
# is left out without it.
set(_combo_variants)
set(_combo OFF)
if(I2C_TESTING_BOARD STREQUAL "feather")
    set(I2C_TESTING_USB_PLAYGROUND_ROOT
        "${CMAKE_CURRENT_LIST_DIR}/../usb_playground"
        CACHE PATH "the usb_playground checkout the combo takes its USB stress device from")
    set(_combo ON)
    if(NOT EXISTS "${I2C_TESTING_USB_PLAYGROUND_ROOT}/src/StressApp.hpp")
        set(_combo OFF)
        message(STATUS "i2c_testing: combo left out, no usb_playground checkout at "
                       "'${I2C_TESTING_USB_PLAYGROUND_ROOT}' (I2C_TESTING_USB_PLAYGROUND_ROOT)")
    endif()
endif()
if(_combo)
    kvasir_executable_variants(
        combo
        CONFIG_HEADER
        ${I2C_TESTING_COMBO_CONFIG_HEADER}
        SOURCES
        src/main.cpp
        LIBRARIES
        ${_board_libraries}
        MIN_STACK_SIZE
        ${_stack}
        CORE1_STACK_SIZE
        16k
        OPTIMIZATION
        size)
    foreach(v debug release release_log sanitize)
        list(APPEND _combo_variants combo_${v})
        # the checkout's root, not its src/: that one has an HWConfig.hpp of its own (Combo.hpp includes "src/...")
        target_include_directories(combo_${v} PRIVATE ${I2C_TESTING_USB_PLAYGROUND_ROOT}
                                                      ${I2C_TESTING_USB_PLAYGROUND_ROOT}/protocol)
        target_compile_definitions(combo_${v} PRIVATE USB_PLAYGROUND_VARIANT="${v}" USB_PLAYGROUND_BOARD_NAME="feather")
    endforeach()
endif()

# The engine feature matrix (src/matrix/, doc/engine-matrix.md, kvasir_work plans/engine_minimal/PLAN.md phase 0): a
# subset of the bench, one part per engine feature, built once per combination of the port's engine features and judged
# by its own MATRIX| lines, with the cycles the engine takes. `I2C_TESTING_MATRIX_MASKS` lists the combinations: bit n
# set = feature n (src/matrix/Features.hpp) switched off, so mask 0 is everything on - the engine as it was before any
# switch existed. scripts/matrix.py builds, flashes and judges each one. The Feather only (DWT cycle counter, and the
# parts it names are on its bench); out of `all`.
set(I2C_TESTING_MATRIX_MASKS
    "0"
    CACHE STRING "the engine feature combinations the matrix_m<mask> targets are built for, bit n = feature n off")
# `I2C_TESTING_MATRIX_LAYOUTS` builds the same matrix differently: `flash` = matrix_m<mask>_<variant> as always; any
# other layout is matrix_m<mask>_<layout>_<variant>, its name tokens joined by `_`: `pad<n>` n bytes of code space ahead
# of the program (MATRIX_TEXT_PAD, the same code at another address), `ram` a RAM_ONLY image (no XIP at all; loaded by
# the printer, never written to flash). E.g. `ram_pad64`.
set(I2C_TESTING_MATRIX_LAYOUTS
    "flash"
    CACHE STRING "how the matrix_m<mask> images are built: flash, or tokens pad<bytes> ram joined by _")
set(_matrix_variants)
if(I2C_TESTING_BOARD STREQUAL "feather")
    foreach(mask ${I2C_TESTING_MATRIX_MASKS})
        foreach(layout ${I2C_TESTING_MATRIX_LAYOUTS})
            set(_layout_args)
            set(_layout_defs)
            if(layout STREQUAL "flash")
                set(_name matrix_m${mask})
            else()
                set(_name matrix_m${mask}_${layout})
                string(REPLACE "_" ";" _tokens "${layout}")
                foreach(token ${_tokens})
                    if(token STREQUAL "ram")
                        list(APPEND _layout_args RAM_ONLY)
                    elseif(token MATCHES "^pad([0-9]+)$")
                        list(APPEND _layout_defs MATRIX_TEXT_PAD=${CMAKE_MATCH_1})
                    else()
                        message(
                            FATAL_ERROR
                                "I2C_TESTING_MATRIX_LAYOUTS: unknown token '${token}' in '${layout}' (pad<bytes>, ram)")
                    endif()
                endforeach()
            endif()
            kvasir_executable_variants(
                ${_name}
                CONFIG_HEADER
                ${I2C_TESTING_CONFIG_HEADER}
                SOURCES
                src/matrix/main.cpp
                LIBRARIES
                ${_board_libraries}
                MIN_STACK_SIZE
                ${_stack}
                OPTIMIZATION
                size
                ${_layout_args})
            foreach(v debug release release_log sanitize)
                list(APPEND _matrix_variants ${_name}_${v})
                target_compile_definitions(${_name}_${v} PRIVATE ENGINE_FEATURES_OFF=${mask} ${_layout_defs})
                set_target_properties(${_name}_${v} PROPERTIES EXCLUDE_FROM_ALL TRUE)
            endforeach()
        endforeach()
    endforeach()
endif()

foreach(
    variant
    ${_combo_variants}
    ${_matrix_variants}
    debug
    release
    release_log
    sanitize
    hwtest_debug
    hwtest_release
    hwtest_release_log
    hwtest_sanitize
    ${_coverage_variants}
    hwguest_debug
    hwguest_release
    hwguest_release_log
    hwguest_sanitize
    hwall_debug
    hwall_release
    hwall_release_log
    hwall_sanitize
    ${_hwtest_suites_variants}
    tlvprobe_debug
    tlvprobe_release
    tlvprobe_release_log
    tlvprobe_sanitize)
    target_include_directories(${variant} PRIVATE ${CMAKE_CURRENT_LIST_DIR}/src)
    target_compile_definitions(
        ${variant} PRIVATE I2C_TESTING_BOARD_HEADER="${I2C_TESTING_BOARD_HEADER}"
                           I2C_TESTING_BENCH_HEADER="benches/${_bench}.hpp" I2C_TESTING_BENCH_NAME="${_bench}")
    target_link_libraries(${variant} gfx::gfx)
    mcufont_add_library(${variant} FONTS ${I2C_TESTING_FONTS})
    # Fonts::X("...") measures the literal at compile time, kerning included, and a kerning pair decodes two glyphs. A
    # handful of labels exceed clang's default million steps. The same budget as defender_display.
    kvasir_constexpr_budget(16777216 ${variant})
    # Always defined, 0 or 1: the sources test it with #if under -Wundef.
    target_compile_definitions(${variant} PRIVATE I2C_TESTING_ISR_LOG_STRESS=$<BOOL:${I2C_TESTING_ISR_LOG_STRESS}>)
    target_compile_definitions(${variant} PRIVATE I2C_TESTING_MIXED_CLOCKS=$<BOOL:${I2C_TESTING_MIXED_CLOCKS}>)
    target_compile_definitions(${variant} PRIVATE I2C_TESTING_READ_BACK_MS=${I2C_TESTING_READ_BACK_MS})
    # The bus runs each device at its own clock (I2CConfig::perDeviceClock): with the mixed clocks, and always in the
    # guest and in hwall, which stands for every guest - a part slower than the bus (DS1307: 100 kHz, Chip::I2cMaxClock)
    # is a compile error on a bus without it.
    if(I2C_TESTING_MIXED_CLOCKS OR variant MATCHES "^(hwguest|hwall)_")
        target_compile_definitions(${variant} PRIVATE I2C_TESTING_PER_DEVICE_CLOCK=1)
    else()
        target_compile_definitions(${variant} PRIVATE I2C_TESTING_PER_DEVICE_CLOCK=0)
    endif()
    if(variant MATCHES "^combo_")
        target_compile_definitions(${variant} PRIVATE I2C_TESTING_COMBO=1)
    else()
        target_compile_definitions(${variant} PRIVATE I2C_TESTING_COMBO=0)
    endif()
    # the tap takes core 1, which the combo's worker has
    if(I2C_TESTING_WIRETAP AND NOT variant MATCHES "^(combo|matrix)_")
        target_compile_definitions(${variant} PRIVATE I2C_TESTING_WIRETAP=1)
    endif()
    # Only an include directory: ch6.cpp (tlvprobe) always has the tap, main.cpp and hwtest/main.cpp with the options
    # above. The header refuses any chip but the RP2350.
    if(I2C_TESTING_BOARD STREQUAL "feather")
        target_link_libraries(${variant} wiretap::wiretap)
    endif()
endforeach()
