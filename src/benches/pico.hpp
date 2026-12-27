#pragma once
// The whole bench of doc/bench-wiring.md, for the Pico: the same cable, the same parts as the Feather (feather.hpp): one line per
// part, the switch first, then channel by channel. Included by BenchParts.hpp.
//
// Everything on the bus, as one object: the Bus static_asserts that no two of these clash
// and that I2c1's queue is deep enough for them, and busLoad() says what fraction of the
// 400 kHz their periodic traffic wants -- all from the Period and Steps the descriptions
// already carry. What it does not count is the switch: a gated part holds its channel for
// the whole of a script, conversion delays included, and the other channels wait meanwhile.
/// This list is the whole bench, as the feather drives it.
/// A partial list shares the wire with parts it does not drive, and their answers in the boot
/// scan are in order: the hardware test's `scan` check counts them but does not fail on them.
inline constexpr bool partialBench = false;

using Sensors = Bench<Mux,
                      // channel 0, light -- and the chain that used to be in front of the switch
                      Veml6030,
                      Tsl2591,
                      Apds9960,
                      Ltr507,
                      Ltr390,
                      Htu21d,
                      Expander,
                      Bh1750,
                      OledSmall,
                      Eeprom,
                      Rtc,
                      Gnss,
                      // channel 1, light and distance
                      As7341,
                      Vl53l1x,
                      Opt4048,
                      Tmp119,
                      Ina3221,
                      OledBlack,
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
                      Mpu6050,
                      // channel 4
                      Ads1015,
                      Ina228,
                      Rotary,
                      Ds3502,
                      Vibra,
                      // channel 5
                      Ads1219,
                      Sht31,
                      OledBig,
                      Scale,
                      Soil,
                      Dht20,
                      // channel 6, motion
                      Lsm6dso,
                      Iis2dulpx,
                      As5600,
                      Tlv493d,
                      Mpr121,
                      Ina237,
                      ResetCh6,
                      // channel 7, motion and the displays
                      Lsm303Accel,
                      Lsm303Mag,
                      Tmag5273,
                      OledWide,
                      SevenSeg,
                      Lcd>;
