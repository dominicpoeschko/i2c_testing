#pragma once

/// The wires the loopback mode counts on (doc/hwtest-wiring.md). A loop that is not wired is -1,
/// and its test says SKIP; one that is declared here and is not there on the bench FAILs, which
/// is the point of declaring it. Edit this when a wire goes in.
namespace HwTest::Wiring {

/// MCP47A1 VOUT (channel 3) to this input of the ADS1115 beside it, AIN0..AIN3.
constexpr int dacToAds1115Input = -1;

/// DS3502 wiper RW (channel 4) to this input of the ADS1015 beside it, with RH on 3V3 and RL on
/// GND, so that the wiper is a divider of the supply.
constexpr int ds3502ToAds1015Input = -1;

/// MCP4018 wiper (channel 3, a rheostat against a resistor to 3V3 is *not* this: terminal A on
/// 3V3, B on GND, W to the input) to this input of the ADS1115.
constexpr int mcp4018ToAds1115Input = -1;

/// MCP23017: this pin wired to that pin, 0..7 GPA0..7 and 8..15 GPB0..7.
constexpr int expanderFrom = -1;
constexpr int expanderTo   = -1;

/// What the dividers hang on, as the ADC sees it.
constexpr float supplyVolt = 3.3F;

}   // namespace HwTest::Wiring
