# One driver for I2C devices: how the pattern was found, and what it is

2026-09-05, i2c_testing (Adafruit Feather RP2350, STEMMA QT bus, J-Link "Base Black").

## 1. The process

The brief was not to start from the drivers that existed but from the parts themselves:
download the datasheets of the I2C sensors and actuators one finds on cheap breakouts,
write a driver for each straight from its datasheet, and only then look at what they have
in common, turn that into building blocks, and rebuild every driver on those.

1. **Datasheets.** 57 PDFs into `~/downloads/i2c/`, converted with `~/downloads/pdf2md.py`
   into `~/datasheeds/i2c/*.md` (55 converted; the PCF8563 link served a MOSFET
   datasheet, the DS3231's host refused every mirror, so those two are described from the
   DS1307's register layout and public knowledge and say so in their headers).
2. **Nine drivers by hand** (`src/drivers/naive/` -- removed on 2026-09-13 together with
   `Kvasir::I2CDeviceBase`, once every one of them had a description and a test in
   kvasir_devices; this section is the record -- plus the BH1750 and VEML6030 that were
   already on the bench): BME280, MPU6050, INA219, ADS1115, SHT3x, AHT20, DS1307, PCA9685,
   PCF8574. Each is its own state machine on `Kvasir::I2CDeviceBase`, host-tested against
   a device model (`host/naive_test.cpp`, all passing). They were chosen to cover every
   protocol style seen across the 55 datasheets.
3. **What they share** (section 2), and the building blocks that make it data (section 3).
4. **Every driver rebuilt** as a chip *description* on one engine (`src/i2c/`), 38 chips,
   host-tested with the same wire sequences and worked examples (`host/device_test.cpp`),
   two of them on the glass.

## 2. What the hand-written drivers had in common

Reading the nine side by side, every one of them re-implemented:

| Mechanics repeated in every driver | Lines per driver |
|---|---|
| A `State` enum with a `xWait` state after every transaction | 8 - 11 states |
| The pending handshake (`Pending::take()` switch, `running / ok / failed`) | ~10 |
| `write_(reg, value)`, `read_(reg, into)`, `command_()`, `receive_()`: the register prefix (0, 1 or 2 bytes) and a `tx_` staging buffer | 20 - 30 |
| `waitUntil_` and the gate `if(now > waitUntil_)` in every idle state | per state |
| The failure policy: bring-up failure restarts the bring-up, a data failure skips that sample, a write failure keeps the value owed | ad hoc, and subtly different in each |
| The period loop, including the `else if(state_ == idle) waitUntil_ = now + Period` branch that was needed when a step failed | duplicated, twice wrong |
| `valid()`, `initialised()`, `samples()`, `errors()` | 4 |
| Byte decoders (`be16`, `le16`, `s16`, 20-bit fields, BCD) as local lambdas | 5 - 15 |
| The Sensirion CRC-8 (SHT3x, AHT20 -- copied twice before the third chip) | 12 |

And what actually differed, per chip, was **data**:

- the address(es) and the register address width (none: BH1750, SHT3x, AHT20, PCF8574,
  MCP3421, MCP4725, TCA9548A; one byte: most; two bytes: EEPROMs),
- a **bring-up script**: writes, reads and waits in order, one read feeding a check (a
  chip id) or state (the BME280's 33 trimming bytes, the BMP180's 22),
- one or more **cyclic read sequences**: steps (a trigger write, a wait, a read) at a
  period, decoded into a sample -- sometimes several reads (INA219: four registers),
  sometimes a trigger per channel (ADS1115: four conversions in one sweep), sometimes a
  status to poll (AHT20 busy bit, SCD4x data-ready word),
- **values the application sets** that go to the chip when they change (PCF8574 port,
  PCA9685's sixteen channels, an RTC's time), sometimes with a settling time (an EEPROM
  page, the MCP4725's EEPROM),
- the failure policy per phase, which was the same everywhere once written down.

The test side said the same thing: every test needed the same fake bus and a register
model with the chip's register width, and answered from a table.

## 3. The building blocks (`src/i2c/`)

**`Step`** (Step.hpp) -- one scripted transaction: `write(reg, {bytes}, delayMs)`,
`command({bytes})` (no register), `read(reg, count, into)`, `receive(count, into)`,
`writeBuffer(reg, offset, count)` / `commandBuffer()` (payload from the group's buffer),
`readIndirect(regOffset, count, into)` (register address from the buffer: a memory read),
`wait(ms)`, and `check(retryMs)` (the group's `ready(Bytes)` decides whether to go on or
run the sequence again). A script is `std::array<Step, N>`; `wellFormed()` is
static_asserted with a sentence naming the fault.

**`Bytes`** (Bytes.hpp) -- a view with `u8/s8/be16/le16/s16be/s16le/be24/le24/be32/le32/
bcd/signExtend`, `Sensirion::crc8` (poly 0x31, init 0xFF or 0x00 for the HTU21D),
`Sensirion::wordOk`, `crc8Smbus` (PEC).

**`Device<I2c, Clock, Chip, Config, Reset>`** (Device.hpp) -- the one engine, on
`Kvasir::I2CDeviceBase` (which keeps the in-flight watchdog and parks an absent device
after three NAKs, probing it with the chip's first bring-up transaction). It runs:

- the reset line (if any) and `StartupDelay`, the `Init` script, then `Chip::setup(Bytes,
  State&)` over what the script read (identification, trimming);
- **read groups** (`Chip::Reads = List<...>`): each a `Steps` script, an optional `Period`
  (none: on demand through `request<G>()`), a `Sample` and a `decode(Bytes[, State
  const&])` returning the sample or an `Outcome` (`ok`, `reject`, `retry(ms)`), an
  optional `Request` + `prepare()` for parametrised reads, an optional `ready(Bytes)` for
  `check` steps;
- **write groups** (`Chip::Writes = List<...>`): a `Value`, `Bytes`, `encode(Value[,
  item], buffer) -> Step`, optional `Items` (a dirty bit each: the PCA9685's channels),
  optional `Initial` (written after every bring-up), optional `Period` (rewritten
  cyclically). `set<W>(value)` marks dirty; a set during the write re-dirties.

Scheduling: dirty writes first, then the due read group with the earliest deadline, a
requested one first. Failure policy, once: bring-up -> back to the reset (the base parks
after enough NAKs); read group -> that run is lost, the period continues; write ->
stays owed, retried after 5 ms; `retry`/`check` -> the sequence runs again after the
given time, up to 8 times, then the run is rejected and counted.

Application side: `handler()` per loop turn; `up()`, `valid()`, `identified()`,
`latest<G>()` (or `latest()` when there is one group), `fresh<G>()`, `seq<G>()`,
`samples<G>()`, `rejected<G>()`, `request<G>()`, `set<W>()`, `value<W>()`, `pending()`,
`errors()`, `state()`.

**`Catalogue<Chips...>`** (Catalogue.hpp) -- a compile-time table from address to the
chips that answer there, for the bus scan: `0x48 ACK  ADS1115 / INA219 / INA226 / TMP102
/ LM75 / VEML6030`.

**Host side** (`host/FakeBus.hpp`): a queued bus answered by a device model --
`RegisterModel<RegBytes, Width>` (a register file with auto-increment, read-only
registers, a write hook) for register chips, a `CommandModel` for command-and-answer
chips, or any lambda.

### A chip is a description

```cpp
struct Sht4x {
    static constexpr std::string_view Name = "SHT4x";
    static constexpr std::uint8_t Address = 0x44;
    static constexpr std::array<std::uint8_t, 3> Addresses{0x44, 0x45, 0x46};
    static constexpr std::size_t RegisterBytes = 0;

    static constexpr std::array Init{Step::command({0x94}, 1), Step::command({0x89}, 1), Step::receive(6, 0)};
    struct State { std::uint32_t serial{}; };
    static constexpr bool setup(Bytes b, State& s) { ... return Sensirion::wordOk(b, 0) && ...; }

    struct Measurement {
        static constexpr auto Period = std::chrono::milliseconds{1000};
        static constexpr std::array Steps{Step::command({0xFD}, 9), Step::receive(6, 0)};
        struct Sample { std::int32_t temperatureCenti{}; std::uint32_t humidityCenti{}; };
        static constexpr Outcome<Sample> decode(Bytes b) { ... }
    };
    using Reads = List<Measurement>;
};

using Sensor = Kvasir::I2C::Device<I2c1, Clock, Chips::Sht4x>;
```

The SHT3x took 202 lines as a state machine and takes 57 as a description; the PCA9685
went from 177 to 66, the BME280 from 274 to 182 (the compensation arithmetic is most of
both). The engine is 1100 lines, written once. None of the descriptions contains a state,
a wait or a retry.

## 4. The catalogue (`src/i2c/chips/`)

| Chip | Address | Style | Groups |
|---|---|---|---|
| BH1750 | 0x23/0x5C | opcodes, bare read | Light |
| VEML6030, VEML7700 | 0x10/0x48 | 1-byte code, 16-bit LE | Light |
| BME280 / BMP280 | 0x76/0x77 | 1-byte regs, trimming in State | Measurement |
| BMP180 | 0x77 | two triggered conversions per sample | Measurement |
| MPU6050 | 0x68/0x69 | 1-byte regs, 14-byte burst BE | Motion |
| LIS3DH, LSM6DS3, ADXL345 | 0x18/0x19, 0x6A/0x6B, 0x53/0x1D | 1-byte regs, LE | Motion |
| HMC5883L | 0x1E | 1-byte regs, X Z Y order | Field |
| AS5600 | 0x36 | 1-byte regs | Angle, Gain |
| INA219, INA226 | 0x40..0x4F | 16-bit BE, calibration from template parameters | Power |
| ADS1115 | 0x48..0x4B | trigger + read per channel | Sweep |
| MCP3421 | 0x68.. | config byte, RDY bit -> retry | Conversion |
| SHT3x, SHT4x, SHTC3 | 0x44/0x45, 0x70 | 16-bit commands, CRC | Measurement |
| HTU21D, Si7021 | 0x40 | 1-byte commands, CRC init 0 | Measurement |
| HDC1080 | 0x40 | pointer-only trigger, bare read | Measurement |
| AHT20 | 0x38 | command, busy bit -> retry | Measurement |
| TMP102, LM75, MCP9808 | 0x48.., 0x18.. | 16-bit BE temperature | Temperature |
| SCD4x | 0x62 | data-ready `check` step, then read | Measurement |
| SGP40 | 0x59 | 8-byte command | Raw |
| MLX90614 | 0x5A | SMBus read word with PEC | Temperatures |
| TCS34725, TSL2561, VCNL4040 | 0x29, 0x39, 0x60 | command bit / word protocol | Colour / Light |
| DS1307, DS3231 | 0x68 | BCD | Clock (+ Temperature); SetTime |
| PCF8574, PCF8575 | 0x20..0x27 | no registers | Pins; Port |
| MCP23017 | 0x20..0x27 | paired A/B registers | Pins; Direction, PullUp, Output |
| PCA9685 | 0x40.. | 16 items, 4 bytes each | Channel |
| MCP4725 | 0x60.. | fast-mode write, EEPROM write with 50 ms | Status; Level, Persist |
| TCA9548A | 0x70.. | one control byte | Selected; Channels |
| AT24C32 / AT24C02 | 0x50.. | 2- or 1-byte address, `readIndirect` | ReadPage; WritePage |

**On the glass** (2026-09-05, this board): BH1750 and VEML6030 through the engine, five
samples a second each, zero errors over minutes, readings identical to the hand-written
drivers'. BME280 and SHT3x compiled in but absent: parked after three NAKs, probed at 1,
2, 4, 8, 16 s with their first bring-up transaction as the datasheet says. Everything
else is host-tested against its datasheet's worked example where the datasheet has one
(BMP280's compensation example, INA226's Table 6-1, SCD4x's Table 11 -- whose printed CRC
for 0x01F4 is wrong, HTU21D's CRC examples, MLX90614's PEC example, BMP180's Figure 4)
and against the obvious value otherwise; nobody has seen those chips answer yet.

Sizes (`release`, all 38 descriptions compiled in for the catalogue, four devices
instantiated): `.text` 43 KB, `.data` 2.5 KB, `.bss` 23 KB. A `Device` instance is its
buffers plus ~40 bytes; the engine's code is instantiated per chip.

## 5. What is deliberately not in the engine

- **Conditional bring-up.** The AHT20 datasheet initialises only when a status bit says
  so; the description initialises always (as the reference drivers do). A script is
  linear; a chip that needs a branch gets a `check` step or a second group.
- **Multi-transaction writes.** A write group is one transaction per item. A write that
  needs a sequence (the PCA9685's prescale change while asleep) belongs in `Init` or in a
  read group with no sample run on request.
- **INT-driven reads.** Groups are polled at a period; a chip with an interrupt line can
  be given `request<G>()` from the pin's ISR. The touch driver in defender_display does
  that by hand.
- **Clock stretching / hold-master modes.** Never used; the no-hold variants with the
  datasheet's maximum conversion time are.
- **Devices behind a TCA9548A.** They are ordinary `Device`s; the application selects the
  channel first. Nothing sequences that yet.
- **Periods in the config.** They are the chip's; a bench that wants another rate derives
  from the chip and redeclares the group.

## 6. Files

```
src/i2c/Step.hpp Bytes.hpp Device.hpp Catalogue.hpp     the building blocks (SDK: I2CDeviceBase, Pending)
src/i2c/chips/*.hpp, All.hpp                          38 descriptions
src/drivers/naive/*.hpp                               the nine + two hand-written drivers, the before picture
host/FakeBus.hpp Check.hpp naive_test.cpp device_test.cpp   ctest: naive_test, device_test
~/datasheeds/i2c/*.md  (~/downloads/i2c/*.pdf)        the sources, section numbers cited in every header
```
