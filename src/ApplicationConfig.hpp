#pragma once
// Everything a firmware of the whole bench needs: the platform, and the parts with this
// build's part list. A firmware that brings its own Bus (hwtest/guest.cpp, the probes)
// includes only what it uses of the two.
#include "Platform.hpp"
///
#include "BenchParts.hpp"
///
#include "gfx/Display.hpp"
