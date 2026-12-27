# Bench to-do

Things that need hands at the bench, kept here so they are not forgotten. The firmware side
of each is ready or one small step away; `doc/bench-wiring.md` has the background.

## Wiring: CH1, CH2, CH3 boards

Waiting on cables. Per channel (one interconnector hub each, upstream on the TCA9548A's port):

- **CH1** (light and distance): AS7341 (0x39), OPT4048 (0x44), TMP119 (0x48), INA3221 (0x40).
  VL53L1X (0x29) is on already.
- **CH2** (climate): SHT41 (0x44), AHT20 (0x38), DPS310 (0x77), MCP9808 (0x18), TMP117 (0x48).
  SHTC3 (0x70) is on already.
- **CH3** (analog): MCP47A1 DAC (0x2E), ADS1115 (0x48), MCP4018 digipot (0x2F), INA219 (0x40),
  Soldered slider (0x30). SHT45 (0x44) is on already. Wire the DAC's output to ADS1115 AIN0 for
  the loopback (`ApplicationConfig.hpp`, channel 3 comment).

All of them are in the catalogue and in the `Bus` (`ApplicationConfig.hpp`), so nothing changes
in the firmware: after a reflash the boot scan lists what answers, `bus:` counts them up, and
the per-segment rate lines say whether each part reaches its nominal rate. Anything "not
responding" after that is a wiring or address (jumper) problem.

## CH2: the LCD 1602 (Funduino backpack, PCF8574T, 0x27)

In the firmware already (`Lcd1602` in `ApplicationConfig.hpp`, `ClimateLcd` in `Overview.hpp`).
At the bench (`bench-wiring.md`, section 2):

- With the backpack unpowered, measure SDA→VCC and SCL→VCC; a few kΩ means pull-ups to 5 V are
  fitted -- take them off before it goes on CH2.
- Jumper wires to CH2's header: GND, VCC → 5 V (Feather USB pin), SDA, SCL. Backlight jumper on.
- After a reflash: `bus scan 2: 0x27 LCD1602 answers`, `LCD1602 at 0x27: up`, CH2 still at
  ~100 % in the `rate` lines. Turn the contrast pot until the two rows read.
- If it does not answer or shows garbage: the 3.3 V high is below the PCF8574T's 3.5 V at 5 V;
  a BSS138 level shifter, as for the LCD 2004.

## CH4: the encoder's cable

Turning the easyC rotary made it and the Vibra Sense 2 behind it NAK together, in the same
instant, for seconds at a time (2026-09-14, three times in ten minutes), while the ADS1015,
INA228 and DS3502 on the channel went on answering. The encoder kept counting through the
outages (its count came back higher, never at zero), so it had power the whole time and only
its I2C lines went away, the Vibra's with them. Everything points at the cable between the CH4
hub and those two boards losing a data-line contact when the knob is pushed: reseat or replace it, and
fix the encoder board down. `HW::RotaryConfig` hides the symptom (no parking under 200 ms of
NAKs, a probe every second) but not the cause; the `i2c device 0x30 not responding` lines say
whether it still happens.

## DS3502 wiper against a meter

The self-test writes wiper 64 and reads it back (`main.cpp`, DS3502), which only proves the
register. Measure RW–RL with a multimeter: 10 kΩ full scale over 128 taps is 78 Ω per tap, so
tap 64 is ~5.0 kΩ and tap 0 is ~0 Ω (plus wiper resistance, ~70 Ω). Temporarily write a few
more taps (0, 32, 127) from the same place and note the readings in `bench-wiring.md`.

## CH7: two addresses no part owns

Every bus scan reports `0x70` and `0x77` answering behind CH7 with no part of the Bus there
(catalogue hints: PCA9685 / SHTC3 / TCA9548A, and BME280 / BMP180 / DPS310). They were there before
the 2026-09-15 rework too. Identify the boards on CH7 that answer there -- a second switch strapped
to 0x70, or a pressure sensor at 0x77 -- and either add them to the Bus or note them in
bench-wiring.md. (The `bus scan 0: 0x28 ... DS3502` line is not the DS3502: segment `0` is CH0,
where the TSL2591 answers at 0x28 as well as 0x29; `U` is the front.)

## LTR-507 alternate address

Soldered's docs and the datasheet disagree on the address pads, so both LTR-507 boards sit at
0x3A on different channels. With one board: change its address pad, run a boot scan, and note
which address answers. If a second address exists, both boards can share one channel.

## PCA9956B: LED ERROR / "shorted outputs"

*2026-09-15:* since MODE2 always writes (`AlwaysWrite`, so the CLRERR after every bring-up is
not skipped as an unchanged value) the part reports `mode2 0x05` with no LED ERROR and no
"shorted outputs" line at all. The flag was most likely latched from bring-up and never cleared,
not the supply headroom below; worth one look with the meter before this item is closed.

MODE2 reports LED ERROR from bring-up on, and the per-output flags say "short" on exactly the
lit segments (`bench-wiring.md`, section 7, point 5): the flag fires when an output sits at or
above ~2.85 V, which is the LED supply's headroom over the segments' forward voltage, not a
shorted LED. To confirm: measure the LED supply and one lit output pin; lowering the LED supply
(or raising the segments' forward drop) should clear the flag. If it does not, look for a dark
or stuck segment while the firmware cycles the outputs.

## Cortex-M0+ hardware check -- DONE 2026-09-21

Answered on the ItsyBitsy M0 (ATSAMD21G18A rev D) running this repository's bench firmware,
read through the log printer's peek socket while the core ran (no halt, no second J-Link
client -- JLinkExe blocks while a printer owns the probe):

- `read E000E400:32` gave `00`x12, then **`c0`**, then zeros. NVIC line 12 is SERCOM3 (data
  sheet DS40001882L table 11-3 "Interrupt Line Mapping"), which is this firmware's I2C at
  `isrPriority = 3`: 0xC0 is level 3 in bits [7:6] with nothing in [5:0], so the M0+'s
  two implemented priority bits carry it exactly as the config asks.
- `read E000ED20:4` gave `00000000` -- SHPR3, so SysTick is at level 0.
- The `delay()` sanity loop is covered by the run itself: 141 hardware checks and a smoke run
  whose waits, periods and timeouts are all `SystickClock` (the bus would not survive them
  being wrong). Its absolute rate is the open-loop DFLL's, 45..49 MHz by the data sheet.

## cortex_common's home

The `core/src/cortex_common` symlinks in the three core checkouts point outside their
submodules and must not be committed as they are: a chip fetched from GitHub would carry a
link to nowhere. Decide where `cortex_common` lives (own repository as a submodule, like
`chip_rp_common`, is the existing precedent) before the cores are committed.
