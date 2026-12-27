# i2c_testing: lab notebook for Claude

The I2C bench: a switch and ~50 parts on one cable, test bed for kvasir_devices' drivers and the bus - for an RP2350
(Feather, Pico 2 W), an RP2040 Pico and a SAM D21 (ItsyBitsy M0). Which of them is on a probe: the root CLAUDE.md,
"Boards and probes" (2026-12-24: only the Pico 2 W, without the chain). No board has a default probe in the justfile
since 2026-12-25: `just board=... probe=<name>`.
Wiring `doc/bench-wiring.md`, open questions `doc/hwtest-findings.md`.

**This project's half of the lab notebook: what is only true here goes here, same turn, short, dated, concrete.**
Whole-bench / any-firmware knowledge (kvasir_bench.py, printer, RTT, libraries, general traps) goes to the `kvasir-*`
skill the routing table of `../CLAUDE.md` (kvasir_work's core) names - load the skill for the area before flashing or
debugging here.

## Notes

- [notes/parts-and-bus-faults.md](notes/parts-and-bus-faults.md) - the parts on the wire: CH0 "54 of 56" (TSL2591, APDS-9960 until a power cycle), the RV-8803's kept registers, rewiring and boot-scan checks, the probe firmwares (tlvprobe, ch6.cpp engines), the wire tap, the SAM-M8Q vs TLV493D findings, SDA held low. Read when a part is missing or at the wrong address, or SDA sticks.
- [notes/suites.md](notes/suites.md) - the hwtest/smoke verdict log, smoke's bus-incident and GNSS tolerances and why, per-device and mixed I2C clocks (hwall, hwguest), the engine feature matrix (scripts/matrix.py), the transfer counter, hwtest_coverage. Read before judging a run against an older one, or running the matrix or a clock variant.
- [notes/runtime.md](notes/runtime.md) - the combo image (USB tty stress + core 1, combo_check.py), the flash boot record (CellStore), the boot report, the health-gated watchdog and the `i2c` check's recovery ladder (`busSilence` poke). Read before changing PlatformExtras*.hpp, main.cpp's run() or the combo.

A new entry goes to the end of the fitting section of this file or of the fitting notes file, dated and short.

## Boards and part lists (2026-09-20)

- **One tree per board: `just board=feather|pico|pico2w|itsybitsy <recipe>`**, default feather = `build/` (paths below);
  `build_pico/`, `build_pico2w/`, `build_itsybitsy/`. Board = `src/boards/<Board>.hpp` (pins, clock, RTT/queue sizes) +
  `HWConfigRp.hpp` / `HWConfigSam.hpp` + `PlatformExtras*.hpp` (NeoPixel, flash boot record, resus: RP only). Probe per
  board: `just board=<b> probe=<name>`, given once, the tree keeps it; devcycle.sh takes the J-Link device name from build.ninja. ItsyBitsy: SDA = PA22, SCL = PA23 (SERCOM3 PAD0/1),
  no pull-ups, no crystal: DFLL open loop (45..49 MHz by the data sheet), log times off by up to -6/+2 %, bus asked for
  384 kHz. Pico: GP2/GP3 (pins 4/5) = I2C1 like the Feather. Pico 2 W: GP20/GP21 (pins 26/27) = I2C0 since 2026-11-15;
  no LED on a GPIO (the radio's), `HW::hasLed` false.
- **Parts a firmware knows: `src/benches/<name>.hpp`** (`using Sensors = Bench<...>`), default = board name,
  `bench=<name>` for another (`just bench=itsybitsy smoke` on the Feather: 7 of 7, GNSS/RTC SKIP). Every named use of a
  part sits behind `if constexpr(has<Part>)` / `BenchDetail::Maybe` (main.cpp's `BenchApp<Bus>`, WidePages.hpp,
  Overview.hpp, hwtest's `Select<On<Test, Parts...>>`) - a new one too, or the small list stops compiling (build
  `board=itsybitsy`). In a template over the Bus: `bus.template get<X>()`, `dev.template set<...>()`.
- ch6.cpp engines (`TLVPROBE_ENGINE` >= 1) and the wire tap: feather only (CMake refuses elsewhere) - RP2350 pad
  registers by address, a second core, DWT cycle counter (Cortex-M0+ has none).
- `scripts/flash_report.py <elf>`: flash by part / kind / function. Classify by ADDRESS, not nm's letter: the 48 KB RTT
  buffers are a weak object ('V') in RAM and looked like flash. Findings: doc/flash-usage.md.

## Flashing, logging and the suites

- `just cycle` flashes and logs through `kvasir_bench.py cycle`: the target's printer stays. `just readlog` reads that
  printer's history, the newest `build/rtt_log/release_log/*.rttlog` when none runs.
- **Two automatic suites (2026-09-19)**: `just hwtest auto --variant hwtest_sanitize --expect doc/hwtest-expected.txt`
  (drivers vs parts, ~150 s, 447 checks; since then also `U i2c scan|boot|soak|forced-stop`, `U firmware sanitizer`,
  SAM-M8Q `stream`/`nav-pvt`, RV-8803 `ticks`) and `just smoke` (scripts/smoke.py: main.cpp flashed, 75 s, judged by
  its log lines; `--log file` judges a capture). Both run devcycle.sh, which starts a printer: stop it after
  (`kvasir_bench.py printer stop`). hwtest removes the bench firmware, `just smoke` restores it. justfile gitignored.
  - `smoke.py --no-flash` judges at once (2026-10-20): flash via kvasir_bench, run 75 s, `smoke.py --no-flash
    --build-dir build` (at 7 s: "no `bus:` line"). `wait-for ... 'bus:'` is no wait: matches `starting the bus: 56
    parts` at 0.14 s (2026-10-20, CP6); wait for `'bus: [0-9]+ of'` (~2 s), then 75 s.
  - `scripts/hwtest.py --variant hwtest_sanitize --boots N [--no-flash]`: N resets, a row per boot (boot-time faults).
    Tests that break something on purpose go in Runner's `After` list (TLV493D sent to 0x1F and healed). Sanitize
    `rate` threshold 0.6 (loop too slow for 10 ms parts); hwtest_release_log links ~8 min.
- **Hardware test as Kvasir::Test suites since 2026-11-01** (kvasir_work plan 15 Step 9; doc/hwtest.md "As Kvasir::Test
  suites"): `just hwtest-suites`, targets `hwtest_suites_{0,1}_{sanitize,release_log}`, one test per HWTEST check (456,
  from `scripts/hwtest_suites.py` over the 2026-10-24 452/0/5 log), two parts since a test image holds 256. Traps: a
  header `#include`d above a log line moves its `__LINE__` into the catalog - Runner.hpp's `runLoop<bool>` keeps the
  line count above its two log lines (release `hwtest_*` byte-identical but build id; sanitize's inlining moved); the
  suites image must not name `Startup` for the runner's idle loop (Health service would arm the gated watchdog only the
  bench main feeds). First run 2026-11-02 (Feather, part 0 sanitize): 216 pass / 2 fail / 4 skip (dark gains), ub 0 -
  one finding: the naming pass renamed check `"soak"` to `"soakArg"` (BusHealth.hpp), so `I2cSoak` "not produced" and
  `Bench.Unlisted` named `U|i2c|soakArg`; literal is `"soak"` again (kvasir-tidy).
- **A tree on a Kvasir debug probe** (2026-12-06; `just board=pico2w set-probe usb`, back with `jlink`, or
  `debug_probe=usb` for one call - the justfile is gitignored, without it: `cmake -DKVASIR_DEBUG_PROBE=usb
  build_pico2w`; kvasir-bench/trees.md; simulated probe only, no board run yet): devcycle.sh takes the bench lock
  `kvasir_probe`, runs `kvasir_bench.py cycle` (the printer stays and is claimed) and readlog.sh reads its history;
  hwtest.py reads the run from that printer's history since the flash (`log --since-mark`: the file still ends with
  the run before) and its flush kills nothing there (`scripts/hwtest.py --self-test`, in CI); matrix.py holds no
  J-Link for such a tree and a probe printer holds none.

## Environment, not the change

- **Environment checks - a FAIL is NOT a failure of the change** (dominic, 2026-09-29): report as "environment", do not
  bisect, do not count in a verdict:
  - `TSL2591 gain` needs ambient light: dim room, both gains near floor ("75.4 lx at the bench's gain ..., 4.4 lx at
    the other: ratio 0.06"); dark: SKIP.
  - `TLV493D` (`rate`, `errors`, `moved`, `healed`, `converting`): prone to bus dropouts (CH6 below), falls off its
    address or stops converting by itself.
  - 2026-09-29, TLV493D `healed`: with kv.diff's SysTick change (64-bit overrun count read as two halves instead of an
    interrupt-masked `__atomic_load_8`, used at 200 MHz) failed 6 of 6 at 15000 ms, HEAD passed 5 of 5; bisected to it
    alone. Counter proven correct on hardware (60 forced carries, never backwards); HEAD's interrupt masking around the
    new read did NOT fix it (2 of 2 failed): left is `now()`'s cost and code placement (HEAD's: library call with
    interrupt guard + stack-protector check). Failing runs: part back at 0x5e and "up", no new frame, every later
    general call gets its data byte NAKed (~875 retries in 4 s, `abort send addr=0x00 abrt_txdata_noack`). Look at the
    heal path, not the clock.
- **TLV493D fails `converting` in hwtest whatever the firmware**: "2 of 4 readouts with CH 00 (PD set in 0), FRM ...
  changed 3 times". The part: kvasir_devices at HEAD gave the identical verdict (451 passed, 1 failed, 5 skipped).
  Documented ADC hang (user manual 5.6); the bench firmware heals it with a general call, hwtest does not wait. Before
  blaming a driver change, rerun with the library at HEAD (one rebuild).
- The four `gain` checks (LTR390, TSL2591, VEML6030, OPT4048) SKIP after dark ("1.7 lx is too dark to compare gains"),
  PASS in daylight: night run = 456 passed / 0 failed / 1 skipped minus those four.

## The whole-chain baseline (2026-09-22, evening)

- Chain back on the Feather: `hwtest auto --expect doc/hwtest-expected.txt` 452 / 0 / 5 x3 (SKIPs: LTR390, TSL2591,
  VEML6030, OPT4048 `gain` below ~1 lx, AS5600 `angle` no magnet), `--boots 12` 12 of 12, `smoke` 56 of 56 in sanitize
  and release_log, 22-min soak 0 parts down, 0 error lines. "spurious interrupt(s)" in `i2c1 faults` (~0.5-0.75/s on
  this wiring) are no fault (interrupt found FIFO empty); smoke lets them through; HEAD/new A/B same order.
- `run_low` reboots while dominic plugged the chain in (21:02-21:09) = hands on the board: 60 `bulk fast` runs after,
  none.

## The ItsyBitsy on the bench (2026-09-20 23:40, first contact)

- **Worked on first flash**: `just board=itsybitsy cycle sanitize` -> 15 of 15 up, 0 errors, 0 bus faults, 0 sanitizer
  reports, real readings (SHT41 23.87 C, DPS310 980.21 hPa, MPU6050, slider, ADS1115 millivolts). `smoke` 8 passed /
  0 failed / 2 skipped (GNSS, RTC not on its list), `hwtest auto --variant hwtest_sanitize` **141 passed / 0 failed /
  0 skipped**.
- Wiring: pins `SDA` (PA22), `SCL` (PA23) -- SERCOM3 PAD[0]/PAD[1], checked in Adafruit's variant.cpp and data sheet
  table 7-1 -- plus `3V`, `G`. No pull-ups on the board (the switch's breakout has them). 384 kHz, not 400: DFLL open
  loop.
- **Check the chip before a board's first flash**: `mem32 0x41002018 1` read `0x10010305`; errata silicon
  identification table: `0x10010x05` = ATSAMD21G18A (`x` = revision nibble, 3 = rev D). `--device` is taken on trust.
- **The SAM D21 sees all 56 parts**, drives its 15: the boot scan reports the other 42 as "answers, and is not a part of
  the Bus", which failed hwtest's `scan` (strangers). Every part list declares `inline constexpr bool PartialBench`
  beside `Sensors`; when true, strangers are counted, not failed.
- **Unplug the Feather while the ItsyBitsy is host** (one master). Its USB off, the Base Black probe reads
  `VTref=0.000V` + "Could not connect to the target device" = unpowered board, not a broken probe: check VTref first.

## Judging a board (2026-09-21)

- **`i2c1` and `i2c3` in one ItsyBitsy log = same bus**: driver says `i2c{Instance}` = SERCOM3; main.cpp's loop /
  fault-counter lines had `i2c1` hard-coded from RP days, now `HW::Board::I2cInstance` (smoke.py matches `i2c\d+`).
- **Expected-parts file per board**: `doc/hwtest-expected.txt` whole bench (`board=feather`),
  `doc/hwtest-expected-itsybitsy.txt` the SAM's fifteen. `--expect` turns a listed part's SKIP into FAIL; a present part
  emits no `present` line, only its checks (`Generic.hpp` writes the SKIP when nothing answers) - an all-present run
  shows the file doing nothing, correctly.

## The Pico 2 W on the bench (2026-11-06, first contact)

- **`board=pico2w`** (`src/boards/Pico2W.hpp`, `build_pico2w/`, chip_rp2350; its probe: root board table; the I2C chain was taken off it by 2026-12-22): the whole chain moved here from the Feather, on GP20 SDA (pin 26) / GP21 SCL (pin 27) =
  I2C0 since 2026-11-15 (dominic moved the cable; GP18/19 = I2C1 until then) (RP2350 Table 3; pinout transcribed
  into `~/datasheeds/other/pico-2-w-datasheet.md`). Part list = the
  Feather's (CMakeLists.txt picks `benches/feather.hpp` for `board=pico2w`; the log line says `list feather`), 200 MHz like the Feather. The board also carries the
  LAN8651 (GPIO2-7) and the CYW43439 (GPIO23/24/25/29, its LED is the radio's): `ledPin = -1`, `HW::hasLed` false
  drops the blink and the LED's pin config, so the image touches GP20/21 only.
- **Worked on first flash**, sanitize: `kvasir_bench.py printer start i2c_testing/build_pico2w sanitize`, `flash`,
  `wait-for ... 'bus: [0-9]+ of'` (56 of 56 at 2.0 s), 80 s, `scripts/smoke.py --no-flash --build-dir build_pico2w`
  **10 / 0 / 0**, `ub` 0; 0 bus faults, ~0.34 spurious interrupts/s (Feather 0.5-0.75), CAT24C512 log book went on
  counting (boot 576). `printer start` before the flash shows "3 status error(s)" = its firmware-mismatch lines about
  the image that was on the board, not a fault. **Longer runs fail `bus-after`** (notes/suites.md, 2026-11-06): the
  SAM-M8Q's SDA holds start ~3 min after boot, so a 75 s smoke never sees them - judge a new board over 10+ min too.
- **Which pins an image set up, through the printer**: `uc_log_client.request(sock, req_read([(0x40028000, 240),
  (0x40038004, 120)]))` = IO_BANK0 GPIOn_CTRL at +8n+4, PADS_BANK0 GPIOn at +4n (RP2350 9.11). This image: GPIO20/21
  (GPIO18/19 until 2026-11-15) FUNCSEL 3, pad 0x52; every other pad as reset (CTRL 0x1f, pad 0x116: ISO 1, PDE 1).
- The wiznet W5500 board's images (`wired`/`dual_`, on `EDU`) drive GP16-20 (SPI0; GP20 = RSTn, a push-pull output)
  and GP25: one of them on `Base Black` holds this chain's SDA.
- **2026-11-15: the cable moved to GP20/GP21, and that is I2C0** (RP2350 Table 3: no I2C1 on those pins):
  `Pico2W.hpp` `i2cInstance = 0`, pins 20/21 - the driver static_asserts `Io::pinServes` for the instance, so a pin
  pair of the other block does not compile. The log says `i2c0 ...` (smoke.py takes `i2c\d+`; tlvprobe's wire line
  had `i2c1` fixed in its text, now the instance). `Kvasir::Interrupt::i2c1` in the matrix's ISR profiling and the
  `i2c1.isr` label stay: Feather only (CMake). Ran: sanitize, 56 of 56 at 2.0 s, pins read back as above, `ub` 0,
  smoke 9 / 1 (`bus-after`, notes/suites.md). test_examples on this board: 42 and 92 put GPOUT0 on GP21, 79 its
  backlight on GP20 - into this chain (test_examples/CLAUDE.md).
