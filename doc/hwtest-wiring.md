# The wires of the loopback mode

`just hwtest loopback` runs everything the auto mode runs, plus the checks below. Each holds two
drivers against each other through a wire: what one writes, the other has to measure, in volts.
None of these wires is on the bench yet. Put one in, then declare it in `src/hwtest/Wiring.hpp`
-- a loop that is not declared is a SKIP, one that is declared and not there is a FAIL.

All of it is 3.3 V and stays on one channel of the switch, so no wire crosses between boards that
could be powered differently.

| loop | wire | declare | what is checked |
|---|---|---|---|
| DAC into ADC | MCP47A1 `VOUT` -> ADS1115 `AIN0` (both channel 3; VREF of the DAC on 3V3) | `DacToAds1115Input = 0` | codes 8, 20, 36 of 64: 0.41, 1.03, 1.86 V within 3 % + 25 mV |
| pot into ADC | DS3502 `RH` -> 3V3, `RL` -> GND, `RW` -> ADS1015 `AIN0` (both channel 4) | `Ds3502ToAds1015Input = 0` | taps 16, 40, 70 of 127: 0.42, 1.04, 1.82 V |
| pot into ADC | MCP4018 `A` -> 3V3, `B` -> GND, `W` -> ADS1115 `AIN1` (both channel 3) | `Mcp4018ToAds1115Input = 1` | the same taps |
| pin to pin | MCP23017 `GPA0` -> `GPB0` | `ExpanderFrom = 0`, `ExpanderTo = 8` | driven low then high, read low then high |

The codes stay under 2.048 V, the range the ADS1x15 descriptions run at. The DS3502's `V+` must be
at or above `RH` (its data sheet's condition for the wiper range); on the Adafruit board that is
the 3V3 jumper default.

Ideas that need more than a wire, not written: an INA2xx across a known resistor driven by an
expander pin (exact current and power); the PCA9685's PWM or an RTC's CLKOUT into an RP2350 pin
(frequency and duty); ALERT/INT pins into RP2350 pins (the alert tests' flags, as an edge).
