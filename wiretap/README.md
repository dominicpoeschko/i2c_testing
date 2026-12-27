# wiretap: an I2C logic analyser on the RP2350's second core

No scope on the bench? Core 1 spins on SIO `GPIO_IN` in a RAM loop and records every change of
SDA or SCL with its own `DWT_CYCCNT` (one count per clk_sys cycle: 5 ns at 200 MHz) into a ring.
Core 0 freezes the ring when something went wrong and logs the last edges as `TAP|` lines;
`wiretap_decode.py` turns them back into START / bytes / ACK / NAK / STOP and flags what should
not be there. Made in i2c_testing (2026-09-19), a component of its own since 2026-09-30.

| file | what |
|---|---|
| `WireTap.hpp` | the component, header only |
| `CMakeLists.txt` | INTERFACE target `wiretap::wiretap` (include dir only) |
| `wiretap_decode.py` | `TAP|` lines -> I2C |
| `test_wiretap_decode.py` | the decoder against a synthetic capture: `python3 wiretap/test_wiretap_decode.py` |

## Porting it into another project

1. Copy this folder into the project (or point at it), then in the CMakeLists:
   ```cmake
   add_subdirectory(wiretap)                        # or add_subdirectory(<path>/wiretap wiretap)
   target_link_libraries(<firmware target> PRIVATE wiretap::wiretap)
   ```
   Only for RP2350 targets: the header refuses anything else (`#error`).
2. In the firmware, **after** the board header and log setup (the chip package's
   headers come first there, the dump needs uc_log's clock and backend):
   ```cpp
   #include "WireTap.hpp"
   using Tap = WireTap::TapOn<HW::Pin::sda, HW::Pin::scl>;   // or WireTap::Tap<SdaGpio, SclGpio>
   ```
3. Start it once after Startup, freeze and dump when your fault shows:
   ```cpp
   UC_LOG_I("wire tap on core 1: {}", Tap::start());
   ...
   if(fault) {
       Tap::freeze();
       Tap::dump<Clock>(1500, HW::clockSpeedValue, [&] { I2c::turn(); bus.turn(); });
       Tap::resume();                                // re-arm, if you want the next one too
   }
   ```
   The idle callback runs between dump lines (one a millisecond by default, since RTT drops lines
   that come faster; the 4th argument changes it): keep your buses turning there.
4. Build **`<main>_release_log`**, flash, and decode:
   ```sh
   kvasir_bench.py log <build> <target> --since-mark --width 200 | wiretap/wiretap_decode.py
   ```
   `--raw` adds every edge, `--glitch <us>` sets the shortest pulse that is not flagged (0.6).

## What it costs, and what it cannot do

- **Core 1, completely.** Nothing else may run there (no `SecondaryCore`, no core-1 logging). One
  `Tap` per firmware. i2c_testing turns the tap off for its `combo_` and `matrix_` images for that
  reason.
- **RAM**: the ring, `Entries` x 4 bytes (default 16384 = 64 KB), plus core 1's stack
  (`StackWords` x 4, default 2 KB). `WireTap::Tap<Sda, Scl, Entries, StackWords>` sets both.
- **Pins**: GPIO0..31 only (it reads `GPIO_IN`, not `GPIO_HI_IN`). Adjacent pins with SDA the lower
  one cost the loop one shift less; any other pair works too.
- **Not in a sanitize build**: the loop itself is not instrumented, but the image's code around it
  is slower. i2c_testing measured 350 ns per stored edge in sanitize. SCL's fall and the data
  change behind it then land in one sample, and the decoder shows nonsense ("STOP in the middle of
  a byte" everywhere). Captures are taken with `release_log`.
- **Timing**: one loop turn is a handful of cycles. Two changes closer together than a turn show as
  `!! SDA and SCL changed in the same sample`. That is sometimes the finding, e.g. a slave driving
  its first data bit with the end of its clock stretch.
- Silence over ~0.34 s (0x04000000 cycles) is stored as "long" (`0x3FFFFFFF`) rather than as a number.
- It runs from RAM and reaches nothing in flash; the SDK's `check_ram_funcs.py` verifies that at
  every link.

## Reading a capture

`TAP| begin <n> edges, <clk_sys> turns/s`, then six 32-bit words a line: bits 31..2 the cycles
since the edge before, bit 1 SCL, bit 0 SDA; `TAP| end`. `TAP| cycle counter dead?` means
DWT_CYCCNT never counted (TRCENA off?). The decoder prints the time in µs from the first edge:

```
        12.3 us  START
        35.0 us  byte 0x84 ACK
        ...
       140.1 us  STOP  !! IN THE MIDDLE OF A BYTE (5 bits in)
```

Look first at `IN THE MIDDLE OF A BYTE`, and at SDA/SCL changing in the same sample. Short-pulse
lines (`!! SDA pulse of 0.40 us`) can come in long regular runs; check against `--glitch` and
the part's timing before calling them a fault.

## References (checked 2026-09-30)

- SIO_BASE 0xd0000000: RP2350 data sheet 2.2.6, Table 15. GPIO_IN at offset 0x004, GPIO0..31:
  3.1.11, Table 19. Non-secure SIO reads Secure-only GPIOs as 0.
- Each core's DWT is on its own private peripheral bus: RP2350 data sheet 2.2.7, Table 16.
- DEMCR 0xE000EDFC bit 24 TRCENA (D1.2.37), DWT_CTRL 0xE0001000 bit 0 CYCCNTENA (D1.2.58),
  DWT_CYCCNT 0xE0001004 (D1.2.59): Armv8-M ARM DDI0553B.y (`~/datasheeds/mcu/`).
- Core 1 launch: `Kvasir::Multicore::resetCore1` / `launchCore1` (chip_rp_common Multicore.hpp),
  the boot ROM's `0, 0, 1, VTOR, SP, PC` handshake.

## What it found (i2c_testing)

- The SAM-M8Q ends its clock stretch and drives its first data bit in the same 40 ns sample. A
  neighbour takes that for a START, and a 0x00 after it for a general call. That explained
  `abrt arb_lost` on reads of 0x42 and the TLV493D dropping off (fixed with `MuxFrontGate`).
- The one stuck SDA per boot was a data byte in a write to the SAM-M8Q that is a neighbour's read
  address.
- The receiver holds SDA after the master's NAK and blocks the STOP (5 of 5 captures, 2026-09-29).
- The per-device I2C clocks measured on the wire (`I2C_TESTING_MIXED_CLOCKS`).

Details: `i2c_testing/CLAUDE.md`, *The probe firmwares* and *What was found*.
