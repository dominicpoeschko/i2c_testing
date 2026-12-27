# Bench wiring: one I2C bus, one TCA9548A

Everything on the bench -- the parts already there and the shipments of 2026-09 -- on
the Feather RP2350's STEMMA QT bus (I2C1, GPIO2 SDA / GPIO3 SCL), with a TCA9548A splitting
the parts that share an address across its eight channels.

**The host is one of four boards** (README.md "Boards"; three since 2026-09-20, the Pico 2 W
since 2026-11-06): the Feather, a Raspberry Pi Pico (GP2 SDA pin 4, GP3 SCL pin 5, 3V3 pin 36,
GND pin 38 -- I2C1, as on the Feather), a Raspberry Pi Pico 2 W (GP20 SDA pin 26, GP21 SCL
pin 27 -- I2C0, so its log says `i2c0`; 3V3(OUT) pin 36, GND pin 23 or 38) or an Adafruit ItsyBitsy M0 Express (the
pins marked SDA and SCL: PA22 / PA23, SERCOM3; 3V and G). It is the same four wires into the
switch's upstream port; "the Feather" below is whichever board that is. Neither the Picos nor
the ItsyBitsy has pull-ups of its own (the switch's breakout has), and the two 5 V LCDs take
their supply from the host's USB pin.
A board drives the parts of its part list (src/benches/) and leaves the rest alone.

The only hardware change: **close jumper A0 on the mux**, so it answers at **0x71**. Every
other board stays at its default address.

**Since 2026-09-20 the switch is the only part in front of the switch.** The wire between the
Feather and the switch -- the switch's second upstream port -- is the *test bed*: a board under
test is plugged in there with the whole bench still running behind the switch (section 2, "The
test bed"). The six boards that used to sit there are the tail of channel 0.

The EMC2101 is gone from the bench and from the firmware.

## 1. The boards

Default address in **bold**.

| Dev board (qty) | Chip | Selectable addresses | What it is |
|---|---|---|---|
| **Already on the bench** | | | |
| 0.91" OLED 128×32 | SSD1315 | **0x3C** / 0x3D | mono display |
| 0.66" OLED 64×48 | SSD1315 | 0x3C / **0x3D** (jumper moved) | mono display |
| MCP23017 board | MCP23017 | **0x20**–0x27 (A0–A2) | 16-bit IO expander |
| 7-segment board | PCA9956B | **0x3F** strapped; **also 0x70 (All Call) + 0x77 (SUBADR1)** | 24-ch LED driver, 3 digits |
| VEML6030 board | VEML6030 | 0x10 / **0x48** | ambient light |
| BH1750 board | BH1750 | **0x23** / 0x5C | ambient light |
| EEPROM | CAT24C512 | **0x50**–0x57 | 512 kbit EEPROM |
| **Soldered (Pi Hut)** | | | |
| DAC 6-bit breakout (4) | MCP47A1 | **0x2E** fixed | 1-ch DAC |
| OLED 0.96" (1) | SSD1306 | **0x3C** / 0x3D (JP6) | mono display 128×64 |
| Digipot 5k (2) | MCP4018 | **0x2F** fixed | digital pot |
| I2C mux (1) | TCA9548A | 0x70–0x77 (A0–A2 jumpers), **0x70** | 8-ch I2C switch |
| ADC 24-bit (1) | ADS1219 | **0x40**–0x4F (JP3–JP10) | 4-ch ADC + PGA |
| Accelerometer (1) | IIS2DULPX | **0x19** fixed on this board | low-power 3-axis accel |
| ADC 16-bit (1) | ADS1115 | **0x48**–0x4B (JP2–JP5) | 4-ch ADC + PGA |
| ADC 12-bit (2) | ADS1015 | **0x48**–0x4B (JP2–JP5) | 4-ch ADC + PGA |
| Accel + gyro (2) | LSM6DSO | **0x6B** / 0x6A (JP5) | 6-DOF IMU |
| Slider pot (1) | ATtiny404 | **0x30**–0x37 (DIP switch) | slide potentiometer |
| Rotary encoder (1) | ATtiny404 | **0x30**–0x37 (DIP switch) | rotary encoder |
| Colour/gesture (1) | APDS-9960 | **0x39** fixed | colour, gesture, proximity |
| Temp/humidity (1) | SHTC3 | **0x70** fixed | T/RH |
| Light/proximity (2) | LTR-507 | **0x3A** (alternates unconfirmed) | light + proximity |
| Voltage/current (1) | INA219 | **0x40**, 0x41, 0x44, 0x45 | power monitor |
| NULA Max (1) | RP2350 | — | MCU board; its Qwiic port is I2C0 on GPIO8/9 |
| easyC hub (4) | — | — | 6 Qwiic ports, all in parallel |
| Qwiic cables | — | — | 10 × 10 cm, 10 × 6 cm |
| **Adafruit** | | | |
| OPT4048 | OPT4048 | **0x44** / 0x45 | XYZ colour + lux |
| INA237 | INA237 | **0x40**, 0x41, 0x44, 0x45 | 85 V power monitor |
| TMP119 | TMP119 | **0x48** / 0x49 | ±0.03 °C temperature |
| HTU21D-F | HTU21D | **0x40** fixed | T/RH |
| INA3221 | INA3221 | **0x40** / 0x41 | 3-ch power monitor |
| MPR121 Gator | MPR121 | **0x5A** / 0x5B | 12-key capacitive touch |
| MPR121 | MPR121 | **0x5A**–0x5D (ADDR pin) | 12-key capacitive touch |
| LSM303AGR | LSM303AGR | **0x19 + 0x1E** fixed (both) | accel + magnetometer |
| TLV493D | TLV493D | **0x5E** / 0x1F | 3D magnetometer |
| MCP9808 | MCP9808 | **0x18**–0x1F | temperature |
| AS5600 | AS5600 | **0x36** fixed | magnetic angle |
| SHT31-D | SHT31 | **0x44** / 0x45 | T/RH |
| DS3502 | DS3502 | **0x28**–0x2B | 10k digipot |
| TMP117 | TMP117 | **0x48**–0x4B | ±0.1 °C temperature |
| LTR390 | LTR390 | **0x53** fixed | UV + light |
| DPS310 | DPS310 | **0x77** / 0x76 | barometric pressure |
| AHT20 | AHT20 | **0x38** fixed | T/RH |
| AS7341 | AS7341 | **0x39** fixed | 10-ch colour |
| TSL2591 | TSL2591 | **0x29** fixed | high dynamic range light |
| INA228 | INA228 | **0x40**, 0x41, 0x44, 0x45 | 20-bit power monitor |
| VL53L1X | VL53L1X | **0x29** (software only) | ToF distance, to 4 m |
| SHT41 | SHT41 | **0x44** fixed | T/RH |
| SHT45 | SHT45 | **0x44** fixed | T/RH |
| Pico Display Pack | ST7789 | — | **not I2C** (SPI), not on the bus |
| **From the drawer (2026-09-14)** | | | |
| Vibra Sense 2 Click (MikroE) | MCP3221A5 | **0x4D** fixed | piezo vibration: LDT0-028K film, MCP6282, 12-bit ADC; mikroBUS, VCC SEL 3V3/5V |
| GY-521 | MPU-6050 | **0x68** / 0x69 (AD0) | 6-DOF IMU |
| LCD 2004 + I2C backpack | PCF8574T | **0x27** (A0–A2 open), 0x20–0x27 | 20×4 character LCD (HD44780), 5 V |
| OLED 0.96" (black PCB) | SSD1306 | **0x3C** (printed as 8-bit "0x78") | mono display, 128×64 assumed |
| DHT20 | AHT20 core | **0x38** fixed | T/RH, four bare pins, no pull-ups |
| **From the shelf (2026-09-16)** | | | |
| LCD 1602 + Funduino LCM1602 backpack | PCF8574T (NXP) | **0x27** (A0–A2 open), 0x20–0x27 | 16×2 character LCD (HD44780), 5 V |
| **Shipment of 2026-09-16 (Antratek)** | | | |
| SparkFun Real Time Clock RV-8803 (BOB-16281) | RV-8803-C7 | **0x32** fixed | temperature-compensated real-time clock |
| SparkFun GNSS SAM-M8Q (GPS-30018) | SAM-M8Q | **0x42** (movable by UBX-CFG-PRT, not moved) | GPS/GLONASS/Galileo module with its own patch antenna; UBX binary over I2C |
| SparkFun Qwiic Scale (SEN-15242) | NAU7802 | **0x2A** fixed | 24-bit bridge ADC for a load cell |
| SparkFun TMAG5273 3D Hall (SEN-23880) | TMAG5273 | **0x22** (B), 0x35 (A), 0x78 (C), 0x44 (D) -- fixed by the part's version; SparkFun's hookup guide says 0x35, its library 0x22 | 3D linear Hall sensor, angle and magnitude |
| SparkFun Qwiic Soil Moisture Sensor, capacitive (SEN-30480) | CY8CMBR3102 | **0x37** (stored in the part's flash) | capacitive soil moisture plate, one LED |

## 2. What goes where

**One board of each kind is on the bench.** The spares stay in the box: the second LTR-507,
the second LSM6DSO, three of the four MCP47A1 DACs, the second MCP4018, the second ADS1015 and
the plain MPR121 (the Gator is the one wired). The quantities in section 1 are what was bought.

Rules, because an open channel is electrically part of the upstream bus:

- A board upstream must have an address **no other board anywhere** uses.
- Boards that share an address go on **different channels**.
- The mux must not be at 0x70: the SHTC3 is fixed there, and the PCA9956B answers there too.

Two bench boards move behind the mux for that: the **7-segment board** (its 0x70/0x77 collide
with the SHTC3 and the DPS310) and **one 0x3C OLED** (the new 0.96" one is 0x3C as well, and
the 64×48 already holds 0x3D).

Chain: Feather STEMMA QT → mux upstream in (10 cm). On each channel: mux port → first board
(10 cm), then 6 cm between boards, in the order listed.

| Segment | Boards in chain order |
|---|---|
| **Upstream** (mux 2nd upstream port) | nothing: the test bed -- mux itself at **0x71** |
| **CH0** light, and the former front | VEML6030 · TSL2591 · APDS-9960 · LTR-507 · LTR390 · HTU21D-F · MCP23017 · BH1750 · OLED 64×48 · CAT24C512 · RV-8803 · SAM-M8Q |
| **CH1** light / distance | AS7341 · VL53L1X · OPT4048 · TMP119 · INA3221 · *OLED 0.96" black* |
| **CH2** climate | SHT41 · SHTC3 · AHT20 · DPS310 · MCP9808 · TMP117 · *LCD 1602* |
| **CH3** analog A | DAC · ADS1115 · digipot · INA219 · slider · SHT45 · *MPU-6050* |
| **CH4** analog B | ADS1015 · INA228 · rotary encoder · DS3502 · *Vibra Sense 2* |
| **CH5** analog C | ADS1219 · SHT31-D · OLED 0.96" · NAU7802 · soil moisture · *DHT20* |
| **CH6** motion | LSM6DSO · IIS2DULPX · AS5600 · TLV493D · MPR121 Gator · INA237 |
| **CH7** motion / bench displays | LSM303AGR · TMAG5273 · OLED 128×32 · 7-segment board · *LCD 2004* |

The DAC sits next to the ADS1115 on CH3, so a DAC → ADC loopback is one short wire.

### The test bed (2026-09-20)

The former front chain -- MCP23017 · BH1750 · OLED 64×48 · CAT24C512 · RV-8803 · SAM-M8Q, cables
and all -- hangs on the free port of the HTU21D-F, the last board of channel 0: **one plug
moved**, from the switch's second upstream port to that board. Their six addresses (0x20, 0x23,
0x3D, 0x50, 0x32, 0x42) are used nowhere else on the bench, so they fit any channel; channel 0
because it is a light channel (the BH1750 is one), it is lightly loaded (7 % of the switch's
time before, 33 transactions a second), and it is neither channel 6 -- the TLV493D must not hear
the SAM-M8Q, section 8 -- nor channel 5 with its NAU7802. The receiver's long cable to the window
now loads channel 0 alone instead of every channel.

What the second upstream port is for now: **plug a board under test in there.** It is on the
wire of whatever channel is open, so

- its address must be one **no board anywhere on the bench** uses (the map below: a free row);
- the boot scan names it (`bus scan U: 0x.. answers, and is not a part of the Bus: ...`) before
  there is a driver for it, and every 30 s again;
- in the firmware it is a plain `Kvasir::I2C::Device<I2c1, Clock, Chips::...>` added to `Sensors`
  after `Mux`. A part that does not get along with one behind the switch, as the SAM-M8Q and
  the TLV493D did not, gets `Kvasir::I2C::MuxFrontGate<Mux, SwitchSharing>` as its gate and then
  talks only while every channel is closed;
- it shares the pull-ups and the capacitance of the front with every channel: short cable, and
  if it has strong pull-ups of its own (SparkFun: 2.2 k) and a channel turns marginal, cut them.

The 0.96" panel's rows: the top row is the switch's one cell; channel 0 has twelve, so the cells
are 5 px wide on a 7 px pitch (the pitch follows the fullest row, Overview.hpp).

### The Antratek boards (2026-09-16)

All five are Qwiic boards and go in the chains, in the order of the table above.

- **RV-8803 (0x32) and SAM-M8Q (0x42)** -- upstream until 2026-09-20, since then the last two
  boards of channel 0 with the rest of the former front (the test bed, above); what follows is
  how they were placed. No board anywhere else answers at either
  address, which is the rule for the front. The SAM-M8Q is the last board of the upstream chain,
  on the longest cable there is, towards the window: the patch antenna wants sky, face up. Every
  centimetre of that cable is on the whole bus (the front is on every channel's wire), so no
  longer than it has to be; if the bus turns marginal -- NAKs, timeouts in the `i2c1 faults`
  line -- that cable is the first thing to shorten. Upstream then has seven cells on the 0.96"
  panel's row (the mux and six boards), the most a row holds.
- **NAU7802 (0x2A) and soil moisture sensor (0x37) on CH5**, behind the 0.96" OLED: free
  addresses on every channel, with the analog parts, and the row had room (six cells). The soil
  sensor is last in the chain, so its plate can go into a pot on its cable.
- **TMAG5273 on CH7**, directly behind the LSM303AGR, the two magnetometers about 10 cm apart so
  they can be read against each other -- close enough to see the same field, not so close that
  one board's parts disturb the other. Its address depends on the part's version, and all four a
  TMAG5273 can have are free on CH7: 0x22 and 0x35 are used nowhere on the bench, 0x44 only on
  CH1, CH2, CH3 and CH5, and 0x78 nowhere (0x78 is in the reserved range, so the scan cannot see a
  C version at all). **The firmware's address must match what the boot scan shows**
  (`HW::Tmag5273Config`, `At<0x22>` until then): a part at 0x35 answers in the scan as an address
  that is not a part of the Bus, and the Device at 0x22 stays absent. CH7 then has six cells.

**Pull-ups:** SparkFun's Qwiic boards carry their own SDA/SCL pull-ups (usually 2.2 k) behind a
cut jumper on the back, marked I2C or PU. Check each board. **Cut them on the RV-8803 and the
SAM-M8Q**: upstream is in parallel with every open channel, and the front already has the mux's
10 k plus four boards' worth. On CH5 and CH7 they may stay for now; if either channel
misbehaves, the new boards' jumpers are the first to cut.

### The boards from the drawer (in *italics* above)

Why those channels: 0x4D, 0x68 and 0x27 are used nowhere else on the bench, so they could go
anywhere; the DHT20 (0x38) must not share a channel with the AHT20 (CH2), and the black OLED
(0x3C) must not share one with the other two 0x3C panels (CH5, CH7) or sit upstream. Each went
where its kind already is and where the 0.96" panel's rows still have room (at most seven cells).
The MPU-6050 first sat on CH7 with the other motion parts; on 2026-09-15 it moved to CH3, the
only channel whose header no board from the drawer used, so each of them now has a header to
itself.
The LCD 1602 from the shelf (2026-09-16) took CH2, the one header still free: its 0x27 is the
LCD 2004's, which rules out CH7 and the front, and nothing on CH2 answers there.

None of them has a Qwiic connector, so they go on **jumper wires to the mux's 4-pin header of
that channel** (same lines as the channel's Qwiic port: the existing Qwiic chain stays where it
is), one board per header.
The channel headers carry 3.3 V: the mux board's only pull-ups (10 k) are on its upstream side,
so a channel's high level is whatever the boards on it pull to. Read the pin names off each
board's silkscreen -- the order differs between boards, and on cheap OLED modules VCC and GND
are sometimes swapped.

| Board | → mux header | Wires | Notes |
|---|---|---|---|
| Vibra Sense 2 Click | **CH4** | 3V3 → VCC, GND, SDA, SCL (mikroBUS pins of those names) | **VCC SEL jumper on 3V3** before powering: it supplies the ADC (whose reference is its supply) and the click's pull-ups. Leave its 5V pin unconnected. |
| MPU-6050 (GY-521) | **CH3** | VCC → 3V3, GND, SCL, SDA | AD0, XDA, XCL, INT unconnected (AD0 pulled low on the board: 0x68). Its regulator runs fine from 3.3 V. |
| DHT20 | **CH5** | pin 1 VDD → 3V3, pin 2 SDA, pin 3 GND, pin 4 SCL | Pins counted from the left, grille towards you, pins down. No pull-ups of its own (CH5's SHT31-D and ADS1219 have them); a 100 nF across VDD–GND at the sensor, as the data sheet asks. |
| OLED 0.96" black | **CH1** | VCC → 3V3, GND, SCL, SDA | Check the pin order on the silkscreen first. |
| LCD 2004 backpack | **CH7** | GND, **VCC → 5 V** (Feather USB pin, on USB power), SDA, SCL | See below: **its pull-ups must not reach the bus.** |
| LCD 1602 backpack (Funduino) | **CH2** | GND, **VCC → 5 V** (the same Feather USB pin), SDA, SCL | As the LCD 2004: **pull-ups off** first. Set the contrast pot once it is powered -- all blocks or a blank glass is contrast, not I2C. |

**The two LCDs are the 5 V parts.** The HD44780 glass needs ~5 V for contrast, and the usual
PCF8574T backpack has pull-ups on SDA/SCL to its own VCC. On CH7 that would lift the channel --
LSM303AGR, SSD1315, PCA9956B, all 3.3 V parts -- towards 5 V whenever it is open, and on CH2
the six climate sensors with it.
Before wiring it: with the backpack unpowered, measure SDA→VCC and SCL→VCC; a few kΩ means
pull-ups are fitted, and those two resistors come off (the channel's other boards pull it up
to 3.3 V). What remains is out of spec by a little: the PCF8574 at 5 V wants 0.7 × VDD = 3.5 V
for a high, and the bus gives 3.3 V. It usually works (the input switches near VDD/2), but if
the LCD shows garbage or does not answer, put a BSS138-type level shifter between CH7 and the
backpack (3.3 V side on the channel, 5 V side with the backpack's pull-ups back on), or run the
backpack from 3.3 V and turn its contrast pot to the end (often too faint to read).

### Address map per segment

What is on the wire while that channel is open (upstream always included -- since 2026-09-20
that is the switch and whatever is on the test bed):

| Addr | UP | CH0 | CH1 | CH2 | CH3 | CH4 | CH5 | CH6 | CH7 |
|---|---|---|---|---|---|---|---|---|---|
| 0x18 | | | | MCP9808 | | | | | |
| 0x19 | | | | | | | | IIS2DULPX | LSM303AGR |
| 0x1E | | | | | | | | | LSM303AGR |
| 0x20 | | MCP23017 | | | | | | | |
| 0x22 | | | | | | | | | TMAG5273 |
| 0x23 | | BH1750 | | | | | | | |
| 0x27 | | | | LCD 1602 | | | | | LCD 2004 |
| 0x28 | | | | | | DS3502 | | | |
| 0x29 | | TSL2591 | VL53L1X | | | | | | |
| 0x2A | | | | | | | NAU7802 | | |
| 0x2E | | | | | DAC | | | | |
| 0x2F | | | | | digipot | | | | |
| 0x30 | | | | | slider | rotary | | | |
| 0x32 | | RV-8803 | | | | | | | |
| 0x36 | | | | | | | | AS5600 | |
| 0x37 | | | | | | | soil moisture | | |
| 0x38 | | | | AHT20 | | | DHT20 | | |
| 0x39 | | APDS-9960 | AS7341 | | | | | | |
| 0x3A | | LTR-507 | | | | | | | |
| 0x3C | | | OLED 0.96" black | | | | OLED 0.96" | | OLED 128×32 |
| 0x3D | | OLED 64×48 | | | | | | | |
| 0x3F | | | | | | | | | PCA9956B |
| 0x40 | | HTU21D-F | INA3221 | | INA219 | INA228 | ADS1219 | INA237 | |
| 0x42 | | SAM-M8Q | | | | | | | |
| 0x44 | | | OPT4048 | SHT41 | SHT45 | | SHT31-D | | |
| 0x48 | | VEML6030 | TMP119 | TMP117 | ADS1115 | ADS1015 | | | |
| 0x4D | | | | | | Vibra Sense 2 | | | |
| 0x50 | | CAT24C512 | | | | | | | |
| 0x53 | | LTR390 | | | | | | | |
| 0x5A | | | | | | | | MPR121 Gator | |
| 0x5E | | | | | | | | TLV493D | |
| 0x68 | | | | | MPU-6050 | | | | |
| 0x6B | | | | | | | | LSM6DSO | |
| 0x70 | | | | SHTC3 | | | | | PCA9956B |
| 0x71 | TCA9548A | | | | | | | | |
| 0x77 | | | | DPS310 | | | | | PCA9956B |

The TMAG5273 is in the map at 0x22, its B version. Another version sits at 0x35 (A), 0x44 (D) or
0x78 (C) instead; each of those is free on CH7 too (see above).

## 3. Cables and hubs

- **Hubs don't save cables.** Almost every breakout has two Qwiic ports, so a chain of N
  boards takes N cables; on a hub the same N boards take N+1. Use a hub only for a board
  with a single port.
- **Cable count:** the Feather → mux cable plus the 8 channel roots take 9 of the 10 × 10 cm.
  The 39 boards behind the mux need 31 more board-to-board links; there are 11 (10 × 6 cm
  plus the spare 10 cm). **About 20 short** (3 fewer if the 128×32 OLED, VEML6030 and
  7-segment board are on jumper wires rather than Qwiic). Until more arrive: the upstream
  bus plus two or three channels.
- **The boards from the drawer take no Qwiic cables:** all five are on jumper wires to the
  channel headers of the mux (section 2), so the count above does not change.
- **The Antratek boards take five more Qwiic links:** CAT24C512 → RV-8803 → SAM-M8Q upstream
  (two, the second the long one to the window), OLED 0.96" → NAU7802 → soil moisture on CH5
  (two), and the TMAG5273 put between the LSM303AGR and the 128×32 OLED on CH7 (one). So
  **about 25 short** until more cables arrive.
- **Pull-ups:** up to 7 boards a channel, most with their own pull-ups, in parallel with the
  upstream bus while a channel is open. If a channel misbehaves, cut the pull-up jumpers on a
  few of the Soldered boards on it. The SparkFun boards have theirs behind a cut jumper too; the
  two upstream ones are cut (section 2).

## 4. Open points

- The LTR-507's alternate addresses are unconfirmed (Soldered's docs contradict the
  datasheet), so both stay at 0x3A on different channels.
- The TCA9548A carries 10 Qwiic connectors: two upstream (pass-through) and one per channel.
- On the NULA Max instead of the Feather, the Qwiic port is I2C0 on GPIO8/9.
- **Black 0.96" OLED geometry is assumed**, not measured: 128×64 like the other 0.96" panel. If
  the picture is cut off or doubled, measure it as the 64×48 was (`SmallRuler` in main.cpp).
- **DHT20 restore** (`chips/Dht20.hpp`) is the vendor's undocumented register sequence, checked
  against a fake bus only. A part that comes up with its calibration bits set never runs it,
  and the one on the bench did (first run, 2026-09-14).
- **First run of the DHT20 and the Vibra Sense 2 (2026-09-14, ~32 s):** the wiring scan found
  0x4D on channel 4 and 0x38 on channel 5, both parts came up at once, and in 30 s:
  MCP3221 1597 samples (50 a second), DHT20 32, both 0 rejected and 0 errors; CH4 and CH5 at
  100 % of their nominal rate. DHT20 23.89 °C, 54.4 %RH next to the SHT31-D's 24.50 °C,
  52.9 %RH. The Vibra Sense 2 at rest reads **386** (310 mV, level 0), swinging 384..389 --
  lower than the ~470 MikroE's level table assumes, so level 0 reaches further up here; not yet
  tapped.
- **LCD 2004 and LCD 1602 at 5 V on a 3.3 V bus**: see section 2 -- the backpack's pull-ups off, and a level
  shifter if the PCF8574T does not take 3.3 V as a high.
- The Vibra Sense 2's levels are MikroE's thresholds, not a calibration of this board.
- **TMAG5273 address and version:** SparkFun's hookup guide says 0x35 (A), its library 0x22 (B);
  the boot scan says which part the board carries, and `HW::Tmag5273Config` has to follow it.
  The field scale follows the part's own VER register (±40 mT or ±133 mT), read at bring-up.
- **TMAG5273 temperature slope:** the description uses 58 LSB/°C (data sheet revision C, "updated
  temp sensing resolution"); older revisions and SparkFun's library use 60.1. At 25 °C they
  agree, at 45 °C they are about 0.7 °C apart -- hold it against a thermometer next to the
  board.
- **NAU7802 and soil moisture sensor calibrations are not measured.** The NAU7802 has no load cell
  yet, so no tare and no counts per gram; its calibration registers are logged at every bring-up
  but not stored. The soil sensor's `HW::SoilMoisture` dry and wet counts are placeholders (1000
  and 3000): read the raw count with the plate in air and in water (or dry and wet soil) and put
  those in.
- **CY8CMBR3102 configuration CRC** is Cypress's host-API algorithm (CRC-16/CCITT-FALSE, nibble
  at a time), checked against the published check value only, not yet against a real part. The
  first power-up writes the configuration to the part's flash once (section 5); if the part
  refuses it, the next bring-up logs `the last command came to crcMismatch` and the firmware
  does not write it again before the next power-up.
- **RV-8803 offset is uncalibrated** (0 steps; 0.238 ppm a step; `HW::RtcOffsetSteps`, written
  at every bring-up since 2026-09-19). The `GNSS UTC minus the clock`
  line shows its drift over days; application manual 5.4 measures it on the 1 Hz CLKOUT.
- **SAM-M8Q configuration:** the order of the DDC byte count and the CFG-PRT bitfields are marked
  VERIFY in `chips/SamM8q.hpp`. The log line's `CFG ACK 3 NAK 0` after a bring-up says the three
  configuration messages were taken; a NAK line names the one that was not.
- **7-segment digit order:** the display now goes through kvasir_devices' `SevenSegment` helper
  with jbc_solder_station_fw's wiring, which has the *rightmost* digit on channels 0..7; this
  firmware's own table had the leftmost there. One of the two is wrong about this glass. Check
  it on a page with an uneven number -- the CAT24C512's boots, the BH1750's lux -- against the
  128×32 panel: reversed digits mean the wiring's digit order has to be flipped.

- **NAU7802 does not answer (2026-09-19), and it is the wiring, not the firmware.** On channel 5
  it has answered in exactly one boot of thirty-four that day (08:48: up, 289 samples, 0 errors,
  calibration done) -- the one boot in which the soil moisture sensor behind it did *not* answer;
  in every boot with the soil sensor up it is silent, and on channel 4, away from the soil
  sensor, it answered every scan. By hand (src/probe/ch6.cpp, engine 40, with the wire tap): its
  address goes out clean and nothing pulls SDA in the acknowledge slot -- at 2, 4, 8 and 12 mA
  pad drive, slow and fast slew, with the soil sensor in deep sleep, after 40 clocks and a STOP.
  *Later that evening, with the soil sensor unplugged,* the part showed its other face, and the
  wire tap what it does: a plain read of 0x2A is not acknowledged, and at the falling edge of
  that ninth clock -- one clock late, at 400 kHz and at 101 kHz alike -- the part takes SDA low
  and keeps it. One clock makes it let go and it takes the line again, so the recovery's clocks
  never freed the bus (SDA held for minutes); a write to 0x2A is simply not acknowledged. A
  forced STOP frees it at once, which is what the bus recovery (kvasir_devices' I2C LineRecovery) ends with when its
  own STOP leaves SDA low (`forced STOP(s)` in the recovery line): with the part
  in this state the bench runs at 55 of 56 and 0 errors per segment, a few recoveries a minute.
  The board itself needs looking at: it answered properly on channel 4, and once on channel 5.
  **To do at the bench:** unplug the soil sensor from the NAU7802's second port and power-cycle;
  if the NAU7802 answers then, give the soil sensor another place (the end of another chain, or
  a hub port) or another cable. In the morning the same board answered a probe late instead
  (a NAK, SDA held low 2 ms later, the next address a bus fault), which was one of the two things
  that locked the bus that day.

## 5. Firmware

`src/ApplicationConfig.hpp` lists every board above on one `Sensors` bus, in the order of the
table in section 2, each behind its channel. A board that is not plugged in yet is parked after
three NAKs and probed every 1..30 s, so the firmware runs the whole bench while it is wired.

- **Close A0 on the mux first.** The firmware expects it at 0x71; at 0x70 nothing behind it
  can talk (the boot scan then names a TCA9548A at 0x70).
- **0.96" OLED (CH5):** one row per segment -- upstream on top, then CH0..CH7 -- and one cell
  per board in the table's order: filled = up (answering and through its bring-up). The
  number on the right is boards up, `e` the bus's error count. Upstream's first cell is the
  mux itself; LSM303AGR is two cells (accelerometer, magnetometer). Seven cells is the most a
  row held next to the numbers on a 13 px pitch; since 2026-09-20 the pitch follows the fullest
  row (channel 0, twelve cells on 7 px) and the top row is the switch alone.
- **128×32 OLED (CH7):** one page per part on the bus (`src/Pages.hpp`, in 6×12 Terminus: 21
  characters a row, three rows -- `cmake/fonts.cmake` says why a bitmap face), plus the overview
  page (`U4 0:1 1:0 ...` -- boards up per segment). A part's page is a header -- its segment
  (`U` or the channel digit), name, address, and `up` / `init` / `absent` -- and two rows of its
  reading; the BH1750, MCP23017, CAT24C512, PCA9956B and SAM-M8Q pages show more (main.cpp). The
  **easyC rotary (CH4)** turns the pages: one detent one page, a click goes back to the overview,
  and a page chosen by the knob stands for 15 s after the last touch (`WidePager::ManualHold`);
  after that the pages cycle again at 3 s each, on from where the knob left them. The 7-segment
  display shows the page's headline number (boards up, lux, boots, the port byte or MODE2 as
  hex, the GNSS satellites) and on any other part's page that part's address as hex. The log's `oled frames:` line
  names the page (`wide page 4 of 52 (SSD1315), knob turns 0 clicks 0`), and every page the
  knob picks is a line (`wide page 7 by the knob`). Turning the knob has cost the encoder its
  cable contact on this bench (2026-09-14: it and the Vibra Sense 2 behind it NAKed together
  for seconds while the rest of CH4 answered), which with the default parking looked like a
  dead knob for minutes; `HW::RotaryConfig` parks it only after 200 ms of NAKs and probes it
  every second. Check the cable between the CH4 hub and those two boards.
- **Black 0.96" OLED (CH1):** the boards from the drawer -- MPU-6050 acceleration (mg) and rotation
  (°/s), DHT20 °C and %RH (`cal?` while it is not calibrated), the Vibra Sense 2's code and level,
  and under them a vibration trace: one column per frame, the swing of the codes in that frame,
  newest on the right.
- **LCD 2004 (CH7):** `UP 55/55  err 3`, then parts up per segment over two rows as on the
  overview page -- the second ending in `sv12`, the satellites of the SAM-M8Q's last solution
  (`sv--` before one) -- then the DHT20 and the highest vibration level of the last half second.
  Updated twice a second; only a row whose text changed is sent.
- **LCD 1602 (CH2):** `23.4C 45.2% 7/7` -- the SHT41, and CH2's parts up of all on it -- over
  `1013.2hPa d0.5C`: the DPS310's pressure and the spread between the channel's six
  thermometers (SHT41, SHTC3, AHT20, DPS310, MCP9808, TMP117; `d--` while fewer than two read).
  Updated once a second (`ClimateLcd`, Overview.hpp); only a row whose text changed is sent.
- **DHT20 (CH5):** if its status lacks the calibration bits at bring-up, the firmware runs the
  vendor's register restore once and logs `DHT20: status ... restoring` and `restore done`.
- **Vibra Sense 2 (CH4):** read 50 times a second; every sample goes through `VibraWatch`
  (main.cpp), which keeps the lowest and highest code for the log line, the LCD and the trace.
- **SAM-M8Q: behind channel 0 since 2026-09-20**, where the TLV493D of channel 6 cannot hear it
  (section 8 has why that matters). While it sat in front of the switch (2026-09-19) it had a
  `MuxFrontGate` (kvasir_devices Mux.hpp) and talked only while the switch was closed; that gate
  is what a part on the test bed gets if it needs the same.
- **SAM-M8Q (CH0):** its bring-up switches the I2C port to UBX only and asks for UBX-NAV-PVT
  every second. The stream is polled every 50 ms and every chunk goes through `GnssWatch`
  (Parts.hpp), a UBX framer that keeps the last NAV-PVT and counts frames, bad checksums and the
  ACK/NAK of the configuration. Its page: `fix 3 sv 9 h 2.4m` (NAV-PVT's fixType as its number:
  0 none, 2 2D, 3 3D) over the latitude and longitude to five decimals; `frames 12 bad 0` and
  `no NAV-PVT yet` before the first solution.
- **RV-8803 (CH0):** its page is the date and time (UTC) over `valid` / `NOT VALID` (V2F: the
  time is not one that was set), `comp` / `V1F` and the offset in steps. `RtcSync` (Parts.hpp) sets
  it from the GNSS once the receiver has a valid, fully resolved UTC time and the clock has lost
  its time or is more than a second off -- at most once per bring-up of the clock, in the first
  20 ms of a UTC second, logged as `RV-8803: time not valid -- set from GNSS to ...`.
- **NAU7802 (CH5):** gain 128, 10 conversions a second, channel 1 (`HW::Nau7802`). Its page:
  `code -1234` over `-3uV x128 10sps` (what CTRL1/CTRL2 hold). At every bring-up the firmware reads
  the calibration registers once and logs them (`ScaleWatch`). They are not stored in the
  CAT24C512: its page read and page write are one request each, which the log book's read-back
  walk already uses every 5 s, and the offset calibration is the part's own, made again at every
  bring-up -- a system calibration against a load would be worth storing, once there is a load.
- **Soil moisture sensor (CH5):** read every 100 ms. Its page: `raw 1234 base 1230` over
  `12 % 9 pF`, the percentage between `HW::SoilMoisture`'s dry and wet counts. The part keeps its
  configuration in its own flash, so the firmware does **not** write it at every boot: the
  bring-up compares the CRC the part holds with this firmware's, and only when they differ
  `SoilWatch` logs a warning and provisions it -- once per power-up of the firmware at most.
  `NOT CFG` on the page while the part does not hold it. It NAKs while it wakes from its low-power
  scan; the driver retries each transaction up to five times, but the boot scan's bare probe may
  still find 0x37 not answering.
- **TLV493D (CH6), two watches:** `StallWatch` sends the general call 0xFF when the part answers
  without a new frame for 1 s (the A1B6's hung ADC, section 7), and `AbsentWatch` sends the same
  call when the part has not answered at 0x5E for 2 s -- it re-reads its address pin at every
  general call, and nine recovery clocks with SDA low are one to it, so after a bus recovery on
  channel 6 it sits at 0x1F. Tried on the bench: left at 0x1F on purpose, it was back 250 ms
  after the call (`TLV493D: not answering at 0x5e for 2 s -- general call 0xFF ...`).
- **Power (2026-09-19):** the 7-segment display runs at 1 mA a segment and PWM 96 of 256
  (`HW::SegmentCurrent`, `HW::SegmentPwm`; it was 5 mA at full PWM) -- the two LCDs had
  flickered on the Feather's supply. The LCDs' backlight is one line too (`HW::LcdBacklight`, in
  every byte the PCF8574 gets): off for the evening of 2026-09-19, on again since.
- **TMAG5273 (CH7):** read every 50 ms (`HW::Tmag5273Period`) instead of at its 4 ms conversion
  time, so it does not hold channel 7. Its page: the field in µT over temperature, angle and
  magnitude.
- **Rates of the TMAG5273 and SAM-M8Q:** the `rate` lines hold every part against its
  description's Period, and both are asked for less on purpose -- the TMAG5273 by the 50 ms above,
  the SAM-M8Q because a poll counts only when bytes were waiting (about one a second). `askedFor`
  (main.cpp) holds those two against what they are asked for, in their own line and in their
  segment's, so neither is a line every report and the upstream and CH7 figures stay comparable
  with section 7.
- **Bus scan at boot and every 30 s** (kvasir_devices `BusScan`): the front with the switch
  closed (segment `U`), then each channel on its own (`0`..`7`), one probe at a time through the
  switch's arbiter. At boot, before the drivers start, every address is probed and a part says
  `bus scan 0: 0x29 TSL2591 answers` or `does not answer`; an address no part owns says
  `bus scan 7: 0x77 answers, and is not a part of the Bus: BME280 / ...`. The rescans leave the
  parts' addresses alone and name only parts that are not answering. Each scan ends with
  `bus scan #N: 50 part(s) answering, 3 other device(s), 0 bus fault(s)`. Hold these lines
  against the table in section 2 after rewiring. The names are every part that *may* sit at
  the address, not an identification. Two things the scan does not show as the table has
  them: parts that NAK a bare read until they are given a command (HTU21D, SHT31-D, and
  likely the other Sensirion parts and the AHT20) are missing from it though their drivers
  run, and the TSL2591 answers at 0x28 as well as 0x29. Verified against the wiring on
  2026-09-14: every channel matched section 2.
- **Log:** every 2 s `bus: N of M parts up ... up per segment`; every 30 s one line per board
  (present, up, samples, rejected, errors). An `i2c1: SDA ... SCL ...` warning means a line was
  held low for the whole 2 s, the bus is recovering or failing, or it recovered since the last
  such line -- not an ordinary transfer.
- **Logged readings:** every 30 s, after the health lines, one line per board that is up, with
  its measurement (`CH2 SHT41: 23.41 C, 45.2 %RH`). The boards from the drawer:
  `CH4 VIBRA SENSE 2: 471 (379 mV, level 1), 466 .. 480 since the last line`,
  `CH5 DHT20: 24.10 C, 48.3 %RH`, `CH3 MPU6050: 12 -40 998 mg, 0.4 -1.1 0.2 dps, 27.31 C`.
  The Antratek boards: `CH5 NAU7802: code -1234, -0.004 mV (gain x128, 10 SPS, input ch1, 3
  rejected)`, `CH5 SOIL MOISTURE: 12 % (raw 1234 between dry 1000 and wet 3000), baseline 1230,
  difference 4, 9 pF`, `CH7 TMAG5273: 21.3 -4.2 -40.1 uT, 24.51 C, angle 348.75 deg, magnitude
  21.9 uT`, and for the two in front of the switch `RV-8803: 2026-09-16 19:12:03.41 UTC, time
  valid, compensation running, offset 0 step(s); 1 set(s) from GNSS` with `RV-8803: GNSS UTC
  minus the clock 30ms`, and `SAM-M8Q: fix fix3d, 9 satellite(s), 47.071234 15.438123, hAcc 2.4 m,
  380.2 m above sea level; 41 frame(s), 38 NAV-PVT, 0 bad checksum(s), 0 oversize, CFG ACK 3 NAK
  0`.
- **To watch:** a board behind the switch holds its channel for its whole measurement, delays
  included (AS7341, LTR390, AHT20, HTU21D are the long ones), and the other channels wait. If
  the fast boards (IIS2DULPX, AS5600, encoder) show far fewer samples than their period says,
  that is why.

## 6. Bench test, 2026-09-14

Firmware from this repository, release_log, 76 s run with upstream, CH0, CH4, CH5, CH6 and
CH7 connected (CH1, CH2, CH3 still to wire). Samples are counted over the first 62 s.

| Segment | Board | Result |
|---|---|---|
| Upstream | TCA9548A | up at 0x71 |
| Upstream | MCP23017 | 1238 samples, pins 0xffff (nothing wired) |
| Upstream | BH1750 | 309 samples, ~120 lx |
| Upstream | OLED 64×48 | ~10 frames/s |
| Upstream | CAT24C512 | log book verified, 0 bad read-backs |
| CH0 | VEML6030 | 309 samples, ~77 lx |
| CH0 | TSL2591 | 124 samples, ~52 lx |
| CH0 | APDS-9960 | 793 samples, colour counts, proximity 0 |
| CH0 | LTR-507 | 460 samples (after the ALS_CONTR fix), raw light ~270 |
| CH0 | LTR390 | 206 samples, ~92 lx, UV index ~0 |
| CH0 | HTU21D | 62 samples, 24.3 °C, 57 %RH |
| CH4 | ADS1015 | 619 samples, open inputs ~280 mV |
| CH4 | INA228 | 124 samples, no load (−2.5 mA offset) |
| CH4 | rotary encoder | 2724 samples, count follows the knob |
| CH4 | DS3502 | 123 samples, reads tap 0 -- not yet checked against a meter |
| CH5 | ADS1219 | 308 samples, 0.71 mV on all inputs |
| CH5 | SHT31-D | 62 samples, 25.0 °C, 51.5 %RH |
| CH5 | OLED 0.96" | ~8 frames/s |
| CH6 | LSM6DSO | 2688 samples, ~1 g, 23.8 °C |
| CH6 | IIS2DULPX | 4228 samples, 69 −40 991 mg |
| CH6 | AS5600 | 2782 samples, no magnet |
| CH6 | TLV493D | 1067 samples, field within ±200 µT |
| CH6 | MPR121 Gator | 1233 samples, no touch |
| CH6 | INA237 | 124 samples, no load (−4.6 mA offset) |
| CH7 | LSM303AGR | 1225 / 1238 samples, ~1 g, ~58 µT |
| CH7 | OLED 128×32 | ~9 frames/s |
| CH7 | PCA9956B | up, but MODE2 reports **LED ERROR** (open or shorted output) from bring-up on |

Open points from this run:

- **Transaction timeouts:** the first count here (56 in 76 s) was wrong. It added the log's
  `(+N not logged)` to each timeout line, but that counter is shared by every kind of fault,
  the NAKs of boards not yet plugged in included. The parts' own error counters say about
  10 errors in 120 s over the whole bus (run of 2026-09-14 with 31 boards), spread over the
  segments. The driver now counts timeouts itself (section 7).
- **PCA9956B LED ERROR**: check the 7-segment display for a dark or stuck segment.
- The **boot scan** ran with whatever channel the switch kept from before a reset of the
  RP2350 (a flash does not reset the switch), so it could show a channel's boards as if they
  were in front of it. Fixed since: the wiring scan closes the switch first (section 5).

## 7. Throughput and faults, measured (2026-09-14)

31 boards connected (upstream, CH0, CH4–CH7, plus VL53L1X on CH1, SHTC3 on CH2, SHT45 on
CH3). Two instruments in the firmware make these numbers trustworthy where the log alone was
not -- the fault log's rate limiter shares one budget across every kind of fault, and the RTT
buffer drops whole lines when a scan floods it:

- **`rate` lines** (every 30 s, `BusStats` in main.cpp): per segment, samples a second against
  the nominal rate the descriptions' Periods ask for, and errors in the interval; one line for
  each part below 80 % or with an error. Only answering parts count.
- **`i2c1 faults since boot`** (whenever a counter moves): the driver's own counters -- timeouts,
  SDA low after an abort, SDA stuck while idle, recovery sequences, requests drained -- and at
  every new timeout a snapshot of the controller (IC_STATUS, IC_RAW_INTR_STAT, FIFO levels,
  bytes done, SDA and SCL).

### Before and after

| Segment | Before | After | What limited it |
|---|---|---|---|
| UP | 101 % | 101 % | |
| CH0 | 84–86 % | 100 % | LTR-507 rejecting stale results |
| CH1 | 99 % | 99 % | |
| CH2, CH3 | 100 % | 100 % | |
| CH4 | 60–62 % | 100 % | encoder starved by the switch |
| CH5 | 77–81 % | 100 % | |
| CH6 | 48 % | 100 % | IIS2DULPX 40/s → 100/s, AS5600 29/s → 52/s, TLV493D 0/s → 20/s |
| CH7 | 83–88 % | 100 % | |

Faults over ~150 s each: recovery sequences **2–6 per boot → 0**, requests drained **2 → 0**;
timeouts 9–18 per ~150 s → **0** (the clock fix below); errors 0 on every segment.

### What was wrong, and what changed

1. **A part behind the switch held its channel through its own waits** (kvasir_devices,
   Device.hpp). The gate was released only at the end of a script, so a conversion delay or a
   data-ready poll kept every other channel off the wire. The VL53L1X polling its flag every
   15 ms was enough to halve the fast parts on CH4 and CH6. The gate is now let go whenever a
   run waits and claimed again before the next transaction; a switch write can still never
   land inside a transaction, because a transaction is one request on the FIFO queue. New host
   test: the other channel talks while an SHT3x waits for its measurement.
2. **Recoveries at every boot for nothing** (chip_rp2350, I2CQueued.hpp). After an abort the
   driver looked at SDA once, the instant the controller went idle, and on a heavily loaded
   wire that look caught the line still rising: it failed the whole queue and clocked a
   recovery, 2–6 times per boot during the wiring scan's NAKs. It now only defers the next
   start by 1 ms and leaves "is SDA really held" to the idle watchdog's 1.25 ms threshold.
3. **LTR-507** (kvasir_devices): the ALS was never switched on (mode bit 1, not 0), the PS LED
   duty field was invalid, integration was 1.2 s against a 100 ms poll. Fixed earlier; then
   still ~21 % of polls found stale data, because with PS measuring every 70 ms fresh ALS
   results arrived every ~140 ms. PS now measures every 100 ms and the poll is 110 ms:
   rejections 227 → 10 in two minutes, 100 % of the nominal rate.
4. **TLV493D stopped converting** and answered with the same frame through three flashes (the
   part is never power-cycled by a flash). Its description wrote the configuration before
   every readout; Infineon writes it once and lets each readout start the next conversion. The
   description now configures twice a second in a group of its own, and the firmware sends
   Infineon's reset -- a general call with 0xFF on channel 6 -- when the part answers for 3 s
   without a new frame (`TlvWatch`). On the bench it fired once, 4 s after boot, and the part
   has converted since: 20 samples a second of 20, the frame counter stepping.
   *2026-09-15:* it is the A1B6\'s documented ADC hang-up (user manual 5.6: in master-controlled
   or fast mode the conversion may hang, the frame counter stops, a general reset is the cure).
   The watch fired five times in two days, 4 s to 3.5 h after boot, each time with nothing
   wrong on the wire, and each reset cost 67 readouts. Since then the description leaves the
   part 1 ms after every transaction, so no readout or write lands in the ~270 us conversion
   the one before it started (the data sheet asks for that; whether it is the trigger is not
   known), and the watch fires after 1 s instead of 3 s.
5. **PCA9956B "LED ERROR"** is not a fault on this board: EFLAGn (now read) reports *short* on
   exactly the lit segments and nothing open. The part flags a short whenever an output pin
   sits at or above ~2.85 V (data sheet 7.3.14.2), which is the LED supply's headroom over the
   segments' forward voltage, not a shorted LED. Lowering the LED supply would clear it and the
   heat it costs the driver.
6. **DS3502 tap 0** was its stored power-up value: a volatile write of 64 reads back as 64.

### The timeouts, found without a logic analyser

The timeouts were never the bus. More instruments, one run each:

1. A snapshot of IC_TAR, IC_ENABLE and the interrupt entries of the timed-out request: the
   address was right, no abort pending, and the last interrupt had come **8–41 µs** before the
   timeout was declared -- the transfer was still moving.
2. The wait from a request's start to its first interrupt, and between two of its interrupts,
   per 2 s: normally ~70 µs and ~55 µs, but at every timeout **83,890 µs** -- and some gaps came
   out *negative*, the same 83.9 ms, time running backwards.
3. 83.9 ms is 2^24 counts at 200 MHz: one reload of the 24-bit SysTick counter.

**Cause (chip_rp2350/core, Systick.hpp):** `now()` paired the counter with the overrun count by
looping on COUNTFLAG, which reading CSR clears for every caller. Called where the SysTick
exception cannot run -- the I2C ISR, see below -- just after a wrap, it found the counter
reloaded and the wrap not yet counted, and returned a time one reload in the past. The driver
starts the next request from its ISR, so that request's start time was 83.9 ms old and its
10 ms deadline long gone: the next turn aborted a healthy transfer. (Nested callers could also
take each other's COUNTFLAG and read one reload *ahead*.) `now()` now takes the overruns before
and after the counter and adds a wrap the handler has not counted yet from ICSR.PENDSTSET.

**Result:** timeouts 9–18 per 150 s → **0**; first-interrupt wait ≤ 72 µs, gaps ≤ 57 µs; errors
0 on every segment. The same COUNTFLAG loop was in `chip_rp2040` and `chip_atsamd21`; all three
cores now share the fixed clock (see *cortex_common* below).

**Also found on the way:**

- **Interrupt priorities were not what the configs say** (chip_rp2350/core, Nvic.hpp and
  SystemControl.hpp): the value was written straight into the 8-bit IPR/SHPR field, while the
  Cortex-M33 implements only its top four bits. `isrPriority = 3` for I2C and `1` for resus landed
  in unimplemented bits: every interrupt ran at priority 0, and nothing preempted anything --
  which is why SysTick could not preempt the I2C ISR above. The Cortex-M0+ cores had the NVIC
  right (`<< 6`) but wrote SysTick's level unshifted, and the RP2350's SystemControl carried the
  M0+'s `<< 6` for PendSV and SVCall. Fixed in the SVDs rather than with shifts: each core's
  `core.svd` now describes only the implemented bits of every priority byte (IPR `PRI_%s` at
  [7:6] on the M0+, [7:4] on the M33; SHPR likewise), so level n is written as n on both cores,
  and a level the core cannot hold fails the build (the register layer's literal-fits check,
  plus a message naming the range). **Real nesting is now on for every RP2350 firmware**: here
  I2C runs at 3 and resus at 1 (lower number preempts), SysTick at 0. Read back over SWD on the
  running bench: IPR byte of IRQ 37 (I2C1) 0x30, IRQ 30 (clocks) 0x10, SHPR3 0. 218 s with it:
  every segment 99–103 % of nominal, 0 errors per segment, 0 timeouts, 1 spurious interrupt,
  IIS2DULPX longest sample gap 20.4 ms.

**cortex_common** (`kvasir_work/cortex_common/src/cortex_common`, linked into each core as
`core/src/cortex_common`): `Nvic.hpp`, `SystemControl.hpp` and `Systick.hpp`, one copy for
chip_rp2040, chip_rp2350 and chip_atsamd21. Each core's `core/src/core/*.hpp` is a one-line
include of it. Built on the generated registers only, which needed the M0+ SVD's NVIC write
values renamed to the M33's wording (`enable_interrupt`, `disable_interrupt`, `pend_interrupt`,
`clear_pending_state_of_interrupt`) and its IPR fields made one `PRI_%s` array. What the M0+
cores gain: the clock fix, `delay(duration)` / `delayUntil`, ICSR written without
read-modify-write (a clear of SysTick's pending bit could re-pend PendSV), SysTick's
TICKINT counted by Startup's enabled-interrupt check, the ProcessorClock claim (an optional
provider, so atsamd21, which declares no clocks, stays unchecked), and PendSV/SVCall priority
actions that previously had no MakeAction at all. Built: i2c_testing (all four variants),
rp2350_template, flash_probe, rp2040_template, jbc_solder_station_fw, water_mix.

**Follow-ups found while doing it (same day):**

- **A parked chip without Init came "up" at every probe** (kvasir_devices Device.hpp). With no
  Init there was nothing to send, so the probe's bring-up declared the chip up before anything
  had answered; its first read then NAKed. MCP4018, MCP47A1 and ADS1115 on CH3 (not fitted)
  logged "up" 13 times each in 218 s. Now a bring-up that is a presence probe waits for the
  first ACK (`Device::up()`); at power-up such a chip is still up at once, as the engine's tests
  require. Host test: "presence: a parked chip with no Init is up again only once it has
  answered". *2026-09-15:* `up()` and `present()` are gone; `Device::link()` is `starting` for
  such a chip until its first ACK at power-up too, so the general call on CH6 (nothing to send
  until TlvWatch needs it) now counts as not answering, and `bus:` reads 49 of 51 with the
  MPU-6050 absent. Later the same day the MPU-6050 answers on CH3 (about 1 g at rest), and
  `bus:` reads 50 of 51: the general call is the one part that never talks. *Night of 2026-09-15:* the general call is a `Broadcast` (kvasir_devices
  Concepts.hpp), not a part, and `bus:`, the overview pages and the LCD read 50 of 50.
- **The rising bus error total is not a fault:** 126 → 210 in 218 s is one NAK per presence probe
  of the 14 parts that are not fitted (every 1 s .. 30 s each); every segment reports 0 errors.
- **Logging from nested ISRs could corrupt the RTT stream** (uc_log): one record is many writes,
  and all ISRs share one ring. A record written from an exception now holds PRIMASK for the whole
  record (`uc_log/CortexM.hpp`, used by the three RTT backends). i2c_testing was
  not affected yet -- the I2C ISR is its only logging ISR. The log macro sees a backend only
  through `LevelBoundBackend`, which now forwards the guard; before that it compiled away
  unnoticed (`cpsid` in rp2350_template 3 → 9 instructions once it was really in). Cost here:
  the guard is inlined at every log call site, release_log text 218,260 → 225,324 bytes
  (+3.2 %); release, without logging, is unchanged.
- **Priority defaults:** DMA and the SIO FIFO interrupts defaulted to 0, level with SysTick and
  above everything else; now 3 like the other drivers. i2c_testing's DMA sets 3 explicitly.
- **I2C driver:** the failure streak, the post-abort settle gate (a 64-bit time) and the
  recovery log decision are read with the I2C interrupt masked; the ISR writes all three.
- **SDK:** `setPriority8`..`15` for the M33, the unused `PriorityDisambiguator` removed, two
  comments that still named the chip layer corrected.
- **cortex_common** also holds `Barrier.hpp`, the common part of `CoreInterrupts.hpp`, and
  `SystickReading.hpp` -- the `now()` arithmetic apart from the registers, tested on the host
  (`cortex_common/tests`). The `src/cortex_common` symlinks must not be committed into the core
  repos yet: a GitHub fetch of a chip would carry a link to nowhere.
- **Bench scripts:** a second Claude session reflashed this board mid-capture. Now
  each probe has one owner: `devcycle.sh` goes through `kvasir_bench.py cycle`, which refuses on a
  printer another session started (`--take-over` overrides), and `readlog.sh` reads the log without
  stopping the capture.

**Bench, 260 s with the presence fix, the priority defaults and the driver guards:** every part
"up" once (no CH3 repeats), every segment 99–101 % with 0 errors, no fault counter moved, IIS2DULPX
longest gap 18.7 ms and no gap of two periods. Read over SWD: IPR of IRQ 10 (DMA 0) 0x30, IRQ 30
(clocks) 0x10, IRQ 37 (I2C1) 0x30, SHPR3 0. Then 168 s with the ISR log guard in as well: the
same rates and zero errors, no fault counter moved, IIS2DULPX longest gap 17.4 ms, and the log
decoded whole.

**Later the same day:**

- **SVDs narrowed to the cores:** the Cortex-M0+ `core.svd` (chip_rp2040, chip_atsamd21) now
  has one ISER/ICER/ISPR/ICPR and eight IPR registers (Armv6-M's 32 interrupts; it carried the
  Armv7-M's 16 and 124), the Cortex-M33's 120 IPR registers (480 interrupts, not 123), and the
  RES0 bytes of SHPR2/SHPR3 are gone. All six firmware projects and test_examples'
  `14_multicore` build on them.
- **Disabling one interrupt disabled others** (found by the stress test below, whose
  priority-1 alarm never fired). `Nvic::makeDisable(Index<n>)` was a read-modify-write of
  ICER: the generated register said bits 31..1 are "no-op when written as zero" but not bit 0,
  so the layer read the register -- which returns the *enable state* -- and wrote bit 0 back as
  it read it: a 1, which on a one-to-clear register disables IRQ 0. Same for `makeClearPending`
  and ICPR. Two causes, both fixed: the svd_converter took only the first element of a `dim`
  field out of the "zero is a no-op" mask (`svd_parser.hpp`; a write of one NVIC_IPR priority
  also zeroed the other three of its register, which Startup's merged writes happened to hide),
  and the NVIC set/clear fields now say `oneToSet`/`oneToClear` in both `core.svd`s, so those
  writes are plain stores with no read at all. Parser test added
  (`testZeroMaskCoversDimFieldElements`). The M0+ cores had this only since they moved to the
  generated registers this morning; the M33 core had it all along.
- **ISR log stress, on the bench** (`src/IsrLogStress.hpp`, built with
  `-DI2C_TESTING_ISR_LOG_STRESS=ON`): two TIMER0 alarms re-arming from their handlers, one at
  NVIC priority 1 logging one line every 2.7 ms, one at priority 3 logging two lines every
  4 ms, the whole bench running underneath. Every line carries the handler's count, so the host
  can see a line missing or out of order; the printer reports undecodable bytes on stderr
  (`kvasir_bench.py messages`).
  - **With the guard**, 75 s: 27,374 priority-1 lines and 2 × 18,444 priority-3 lines, every
    sequence unbroken, 0 corrupt-data reports, 579 times the priority-1 handler found the
    priority-3 one active (so the two did nest), and the I2C segments still at 99–100 %.
  - **Guard defeated** (the same firmware with `RecordGuardOf` not forwarded), 60 s: 259
    "corrupted data removed" reports, 270/213/273 breaks in the three sequences, and the first
    lines of each handler lost. That is the failure the guard exists for, and what any ISR
    that logs at a priority above another logging ISR would have hit.
- **The I2C ISR acted on any entry** (I2CQueued.hpp): a request completed in the ISR starts the
  next one there, and an entry latched for the old one could land on the new one -- a receive
  then stored IC_DATA_CMD with the RX FIFO empty. Entries are now checked for TX_EMPTY / a
  non-empty RX FIFO first; 1–4 such entries per 150 s were seen and dropped.

### IIS2DULPX (CH6)

84.5 samples a second of 100 with everything else at its rate: a 10 ms part loses a tick when
it waits longer than its period, and waits came from two places -- a channel change costing a
whole loop turn before the switch write went out (and a write even when the switch was already
on the channel), and one loop turn rendering all three OLEDs (up to 7.5 ms). The gate now puts
the switch write out in the same turn and skips it when the switch is already there
(kvasir_devices, Mux.hpp), and the panels are drawn one per turn, a third of a frame apart.
Measured: the longest render turn 7.5 → 3.7 ms, the IIS2DULPX 84.5 → 89.2 samples a second,
CH6 93 → 96 %, timeouts and errors still 0.

The rest was the OLEDs themselves. The switch's own books (`switch CHn` lines: share of time
held, grants, and which channel each one waited behind) showed CH5 holding it **31 %** of the
time and CH7 **20 %**, in ~100 and ~70 grants a second -- one OLED page each, and CH6 waiting
behind CH5 more than behind everything else together. A panel sent every page a frame had
*drawn into*, and every frame starts with clear(): ~180 pages a second, nearly all of them the
same bytes again. `MonoPanelRef` (kvasir_devices, MonoPanel.hpp) now keeps a 32-bit hash per
page of what it last sent and only sends pages whose bytes changed (host test added).
Measured: CH5's share **31 → 2.3 %**, CH7's **20 → 6 %**, IIS2DULPX **0** missed periods (longest
gap 17 ms), **every segment 99–101 %**, the panels still at ten frames a second, timeouts and
errors 0.

Tried and dropped on the way: a round-robin arbiter. The host test built to show a busy channel
starving a later one passed on the first-come arbiter as it is -- a part only learns its
transaction is done on its next turn, and by then the other channel has claimed the switch --
so it stays as a regression guard and the arbiter was not changed.

## 8. The day the bus locked (2026-09-19): SAM-M8Q, TLV493D, and a logic analyser on core 1

With every board of section 2 connected for the first time the firmware showed 53 of 56 parts,
`SDA stuck low while idle` every few seconds, once SDA held low for 700 s through 356 recovery
sequences, and a TLV493D that came up at 0x5E, gave four samples and was then found at 0x1F.
Two boards in the wrong channel (the scan lines of section 5 name them) and then:

**Found by bisecting the Bus in firmware, not by unplugging.** `src/probe/ch6.cpp` is the real
Device engine with a Bus chosen at configure time (`cmake -DTLVPROBE_ENGINE=<n> build`, then
`kvasir_bench.py flash i2c_testing/build tlvprobe_sanitize`; 40 s a set, nobody at the bench).
Channel 6 alone, with any other channel, with any single part in front of the switch: clean.
Channel 6 with the SAM-M8Q: the TLV493D lost after five samples, 198 stuck SDA in 10 s. (The
raw probe next to it, `src/probe/tlv493d.cpp`, had shown the TLV493D clean alone, with its
neighbours read, and with the switch going back and forth.)

**Seen with `wiretap/WireTap.hpp`:** the RP2350's second core spinning on GPIO_IN, every edge
of SDA and SCL into a ring with core 1's cycle counter (5 ns), frozen at the first fault and
decoded by `wiretap/wiretap_decode.py`. The controller's `abrt arb_lost` on a read of 0x42 is
this: the receiver acknowledges its address, stretches the clock about 5 us, and lets SCL go in
the same 40 ns sample in which it pulls SDA low for its first data bit -- on a quiet bus it has
SDA down 0.7 us *before* it releases SCL. A falling SDA on a rising SCL is a START to whoever
sees SCL first; the byte that follows is the count of waiting bytes, 0x0000 on nearly every
poll, which is the general call address; and the TLV493D-A1B6 resets on a general call and reads
its address from SDA (user manual 5.7.1) -- low, so 0x1F -- acknowledging into the receiver's
transfer as it goes. The master loses arbitration, the stream loses the bytes of the aborted
read (the day's `bad checksum(s)`), and the TLV493D is gone; held SDA and the recoveries --
whose nine clocks with SDA low are a general call again -- follow from there.

**The fix is the switch.** The receiver keeps its place in front of it; its Device has a
`MuxFrontGate` (kvasir_devices Mux.hpp, with a host test in mux_gate_test.cpp), which claims
the switch *closed* for each of its transactions through the same arbiter the channels use.
Measured, sanitize build, all boards connected, 300 s: 55 of 56 parts up (the NAU7802, section
4), every segment 0 errors per 30 s, 0 timeouts, 0 stuck SDA, 0 recoveries, 0 sanitizer
reports; SAM-M8Q 303 NAV-PVT with 0 bad checksums, fix3d with 9..10 satellites; TLV493D 0
errors. release_log, 60 s: every segment 96..100 % of nominal except channel 6 at 86 % (the
IIS2DULPX at 68 of 100 samples a second; 93 % the day before with four parts fewer on the bus),
longest loop turn 3.1 ms. What is left over: about 0.7 spurious I2C interrupts a second
(dropped by the driver; 1 in 218 s on 2026-09-14) -- not looked into.

**What the stray traffic left behind.** The RV-8803 keeps its registers on the board's backup
supply, and after that day it held an hour of 0x3E, a weekday of 0x7E and an offset of 28 steps
with V2F *clear*: every clock sample was rejected and nothing said the time was lost, so
`RtcSync` never set it. It now also counts a clock that has answered for 3 s without one good
sample as lost (set from GNSS 3.8 s after boot, 3..12 ms off the receiver since), and the
offset is written from `HW::RtcOffsetSteps` (0) at every bring-up.

**Also that day:** the receiver had tracked 14 satellites at 17 dBHz at most next to the bench
(UBX-NAV-SAT; UBX-MON-HW: CW jamming 96 of 255) -- no fix in 51 minutes; by the window 30 dBHz
after 45 s and a 3D fix. A pull-up meter (engine 41: each line driven low at the pad's four
drive strengths on every position of the switch) reads a solid low at 2 mA everywhere, so the
pull-ups are not the problem they were suspected to be.

## Sources

- Soldered hardware docs: `https://docs.soldered.com/<board>/hardware/`
- Soldered TCA9548A BOM: github.com/SolderedElectronics/I2C-multiplexer-TCA9548A-breakout-hardware-design
- Soldered easyC hub BOM: github.com/SolderedElectronics/easyC-hub-hardware-design
- Adafruit learn guides, `/pinouts` page of each board
- NULA Max: pico-sdk `src/boards/include/boards/soldered_nula_max_rp2350.h`
- PCA9956B All Call / SUBADR1: data sheet rev 1.2, sections 7.1.2 and 7.1.3

### The receiver's acknowledge, and three neighbours that take it for a START (2026-09-19, evening)

With the SAM-M8Q at the tail of channel 0 every boot had one stuck SDA, 15 ms after the scan,
cleared by one recovery. It followed the write of UBX-CFG-MSG `b5 62 06 01 03 00 01 07 01 13 51`:
the last byte, 0x51, is "0x28, read" -- the TSL2591's second address. In a WRITE to the receiver,
a TSL2591 (0x51, 0x53), an APDS-9960 (0x73) and an LTR-507ALS (0x75) take such a data byte for
their address and, addressed for reading, hold SDA behind the frame. The other nine parts of the
channel do not; the same bytes written to the RV-8803 do nothing; what is READ from the receiver
is not affected (35 of 35 UBX-MON-VER replies whole, a text full of those bytes). It is the
receiver's acknowledge -- SDA falling 0.8 us after SCL, where the controller and the other parts
are done after 0.3 -- that these three take for a START. The same family as the TLV493D story
above, from the other side.

What the bench does about it: the NAV-PVT rate goes out as the six-port form of the frame
(`HW::GnssTiming`), which holds no such byte, and `ApplicationConfig.hpp` checks the three
bring-up frames against the three parts at compile time. What it does not cover is a frame the
application makes up at run time (`Gnss::Chip::Command`): check it the same way, or give the
receiver a segment without those three. `src/probe/ch6.cpp` engine 31 is the test for a new
neighbour (one line: the address with the read bit behind `ff 13`).
