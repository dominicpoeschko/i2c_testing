# Where the flash goes

Measured 2026-09-20 with `scripts/flash_report.py <elf>` (symbols of the image's sections,
summed by part, by kind and by function; nothing is built or flashed). The question came with
the SAM D21: 256 KB of flash against a bench firmware of 337 KB on the RP2350.

## The numbers

Bench firmware (`src/main.cpp`), 57 devices on the Bus, `release_log`:

| board | core | at the start of the day | after the catalogue fix | after the engine work |
|---|---|---|---|---|
| feather | Cortex-M33, Thumb-2 | 336 616 B | 319 948 B | **236 604 B** |
| pico | Cortex-M0+, Thumb-1 | 466 040 B | 450 108 B | **307 720 B** |

The same source costs 1.4 times the flash on a Cortex-M0+. `sanitize` is 1.2 times `release_log`
on both (391 620 B feather, 543 412 B pico); `debug` is unoptimised and several times that - on
the SAM D21 it does not link at all (CMakeLists.txt leaves it out of `all` there).

What one more part costs, from the ItsyBitsy's list at 7 and at 15 devices (M0+), before the
engine work and after it:

| image | a part, before | a part, now | what 256 KB hold now |
|---|---|---|---|
| `release_log` | 4.4 KB | **2.48 KB** | ~75 parts |
| `sanitize` | 5.4 KB | ~3.2 KB | ~55 parts |

(7-device figures less the 17 KB the catalogue fix took off afterwards.) RAM is not the limit:
the 15-device bench has under 4 KB of statics, the App on the stack is a few KB, the rest of the
32 KB is stack.

## Two things that are ruled out

- **The linker already folds what it can.** `--icf=all` is in the SDK's link flags, and the
  101 KB survives it: the per-device copies differ by constants and types, so they are not
  duplicates the linker could merge. Only sharing by design helps.
- **It is not the descriptions.** 57 devices for 52 chip types; the descriptions are 22 KB of
  the 320. The three chips that appear twice (two LCDs, two SHT4x) and the panel that appears
  four times cost 6 058 B in second copies, because the mux channel is a template parameter.

## By kind (feather, `release_log`, 320 KB)

| share | what |
|---|---|
| 32 % | `Device<>` members, one set per device: `finish_` 585 B x 31, `startStep_` 259 B x 57, `nextStep_` 199 B x 57, `submit_` 195 B x 57, `fail_`, `logUp_`, `reset_`, `beginInit_` ... |
| 18 % | the Bus: `handler()` with every device's `handler()` inlined into it (that is engine code too), health lines, the scan, the constructor (10 KB: 57 devices' member initialisers) |
| 22 % | `run()`: main.cpp's loop with the views, pages and log lines of every part inlined |
| 7 % | the chip descriptions themselves: scripts, decode, watchers |
| 6 % | drawing and the two fonts |
| 3 % | the bus scan's catalogue (names) |
| 2 % | libc, libm, soft float and 64-bit arithmetic |
| 2 % | logging runtime (the strings are not in the image: they are catalogued on the host) |
| 2 % | chip layer: I2C driver, recovery, startup, DMA, PIO |

So **half of the image is the I2C engine, instantiated once per device**: about 2.8 KB a device
on the M33 and 3.8 KB on the M0+, against well under 1 KB for what is really the chip's own
(its description). Two devices of one chip type on different channels are two instantiations
as well, because the gate's channel is part of the type (Sht41/Sht45, the two SSD1306, the two
SSD1315).

## Done

- **The catalogue's hint table** was 120 fixed-width entries (`Width` + 5 bytes, mostly zeros):
  20 160 B in every image with a bus scan. Packed back to back (kvasir_devices `Catalogue.hpp`
  `Packed`): 3 494 B. -16.7 KB on every image; `hwguest_release_log` 54 972 -> 38 324 B (-30 %).
- **Names in a build without logging.** Checked on the flash images (`llvm-objcopy -O binary`,
  then `strings` against the chip names of kvasir_devices): `hwtest_release` and
  `hwguest_release` hold none - the catalogue, `Chip::Name` and the HWTEST lines all go with the
  log calls. `release` of the bench holds 51: the OLED pages and the LCD draw them. One leak:
  `tlvprobe_release` held the five names of channel 6's neighbours, because name and address
  were members of one struct in an array indexed at run time. Two tables now; the rule for new
  code: **a string that is only logged must not share an aggregate with data that is used.**
- The refactoring for the part lists cost nothing: 337 064 -> 336 616 B.

`scripts/flash_report.py <new.elf> --compare <old.elf>` prints the delta by kind, function and
part: that is how a change is judged. The catalogue packing on the Pico, for instance:
`-15 932 B`, `SizedCatalogue::Table 20 160 -> 0`, `::Packed 0 -> 3 494`.

## Done: the engine core

Carried out on 2026-09-20; `kvasir_devices/docs/engine-factoring.md` has the design, the
stage-by-stage numbers and what is left (the write side, worth another 10-15 KB). The shape:
`detail::EngineState` holds the 23 chip-independent scalars, `detail::ReadSlotBase` the half of
a read slot that has no Sample in it, `detail::Ops` is a `static constexpr` table of constants
and trampolines per Device instantiation, and `detail::Engine` is one copy of the state machine
for the whole firmware. `Device<>`'s public API did not change.

-26 % on the feather, -31.6 % on the pico, -30 % from where the day started, and a part went
from 4.4 KB to 2.48 KB. The loop turn grew by 1.7 % on the RP2350 and 6 % on the SAM D21 -- one
indirect call per step -- and no part lost a sample. The bench: `hwtest` 452/0/5 on the
RP2350 up to the read side, 141/0/0 on the SAM D21 after the write side.

## The plan it came from

An engine core that is not a template over the chip. `startStep_`, `nextStep_`, `submit_`,
`progress_`, `afterTransaction_`, `fail_`, the presence logic and the waits use the chip only
through a handful of things - the script (a span of steps), the buffer, `ready()`, the four
`finish*`, the identity check, the gate's claim and release, the address and the register width.
Behind a table of function pointers (or a small virtual interface) per device they would exist
once: from the table above roughly 45 KB of the 101 KB of `Device<>` members, and a similar
share of the 56 KB Bus handler - some 70 KB of 320 KB on the M33, about 100 KB of 450 KB on the
M0+. The cost is an indirect call per step and a rewrite of the most tested 2 900 lines of
kvasir_devices (447 hardware checks and the host tests stand on them), which is why it is
written down here and not done in passing -- **and then done**, in the stages of
`kvasir_devices/docs/engine-factoring.md`, which is also where the remaining write side is
described. The estimate above (70 KB of 320 on the M33) was close: 68 KB.

Smaller candidates: the `Ops` table is 224 bytes a device (12.8 KB over the bench) and six of
its fields are 8-byte `std::chrono::milliseconds` that would be 4-byte millisecond counts;
`Presence<Clock, Config>` is still one instantiation per Config. The Bus constructor, which the
first reading of the classifier made look like 10 KB, is 1 004 bytes -- there is nothing there.
