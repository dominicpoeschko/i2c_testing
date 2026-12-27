#pragma once
// The ItsyBitsy M0's share of the bench: 256 KB of flash do not hold all fifty-odd drivers
// (doc/flash-usage.md: about 4 KB a part on a Cortex-M0+, 5.5 KB in the sanitize build, on
// top of 60 KB that every image has), so this is the switch and two of its channels. Any part
// of BenchParts.hpp can be added while the linker agrees and HW::Board::i2cQueueDepth
// (boards/ItsyBitsy.hpp: a slot per device and one for the scan) has a slot for it;
// `just board=itsybitsy bench=<file>` builds another list without touching this one.
/// This list is two channels of it; the other forty-odd parts are on the wire and answer.
/// A partial list shares the wire with parts it does not drive, and their answers in the boot
/// scan are in order: the hardware test's `scan` check counts them but does not fail on them.
inline constexpr bool partialBench = true;

using Sensors = Bench<Mux,
                      // channel 2, climate
                      Sht41,
                      Shtc3,
                      Aht20,
                      Dps310,
                      Mcp9808,
                      Tmp117,
                      Lcd1602,
                      // channel 3, analog
                      Mcp47a1,
                      Ads1115,
                      Mcp4018,
                      Ina219,
                      Slider,
                      Sht45,
                      Mpu6050>;
