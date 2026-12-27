#pragma once
// The board, then its chip family, then the bench's wiring. CMakeLists.txt picks the board
// header from -DI2C_TESTING_BOARD; the board header says which family it is. Nothing else in
// src/ asks which board this is: what a board has or lacks is a constant in namespace HW
// (HW::HasNeoPixel, HW::HasBootRecord, ...).
#ifndef I2C_TESTING_BOARD_HEADER
    #error                                                                                       \
      "I2C_TESTING_BOARD_HEADER is not defined: CMakeLists.txt sets it from -DI2C_TESTING_BOARD"
#endif
#include I2C_TESTING_BOARD_HEADER

#ifdef I2C_TESTING_CHIP_SAM
    #include "HWConfigSam.hpp"
#else
    #include "HWConfigRp.hpp"
#endif

#include "BenchWiring.hpp"
