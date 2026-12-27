# hwtest and smoke: verdicts, clock variants, the engine matrix, coverage

## Verdict log

- **Verdict log** (hwtest pass / fail / skip):
  - 2026-09-20: all green (457 checks). 2026-09-24, uncommitted SDK/uc_log/chip set: hwtest 456 passed / 0 failed /
    1 skip (AS5600, no magnet), smoke 10/10 twice, 56 of 56 parts, 0 UB.
  - 2026-09-28, kvasir_devices kv.diff + review fixes (periodic writes follow `known`, combined offline reasons, Config
    `Confirm` list): 456 / 0 / 1 (AS5600), smoke 10/10, 56 of 56, 0 UB. Regression check only: no bench part uses a
    bridge, `enabled()`, `confirmChange` or an MCP4725 `levelPeriod`.
  - 2026-09-30 ~15:00, after engine_minimal phases 1-4: 441 / 5 / 5 (+ summary's `scan`), smoke 8 / 2, 0 UB; every FAIL
    CH0's "54 of 56" (The wiring) + TLV493D `healed`. Same state earlier, pre-phase images: 435 / 11 / 5. smoke: 0 bus
    incidents, 62 NAV-PVT, 0 bad checksums.
  - 2026-10-01 evening (FaultHandler SP, gcc ResetISR, Extends on the SPI masters, EIC/SVD, per-device clock for
    hwall/hwguest): sanitize 455 / 1 / 1 (FAIL TLV493D `healed`, SKIP AS5600: environment), **smoke 10 / 0, 56 of 56,
    0 UB** - first clean smoke that day; the morning's "54 of 56" went with the reboot (16:54), which power-cycled only
    the PC, nothing on the bench.
  - 2026-10-01 night (plans/night_2026-10-01 SDK/driver changes): three runs 438 / 6 / 8, smoke 8 / 2, every FAIL CH0's
    "54 of 56" (TSL2591 absent, stranger at 0x38, APDS-9960 id 0x00) + TLV493D `healed`; bench wanted a power cycle,
    verdicts did not move between changes.

## smoke and the SAM-M8Q's bus incidents

- **2026-09-29 ~11:30: smoke failed `bus-after` + `gnss-stream` every run, 56 of 56 up** (2-8 timeouts at 0x71, each
  then "SDA stuck low while idle" + recovery; 4-15 bad NAV-PVT checksums a run). A/B on the Feather: today's trees 2/4,
  2/5; kvasir_devices before `882b6cf` 8/15; chip_rp_common's old SPKLEN (`I2C.hpp` before `3cb0070`) 3/5 - neither
  commit; the bench state (dominic: known, needs a power cycle).
  - A/B of a library commit without touching trees: `git archive <commit>` (or rsync the chip package with one file put
    back) into the scratchpad, scratch tree with that `KVASIR_DEVICES_ROOT` / `CHIP_ROOT`, **build its `uc_log_printer`
    target first** (else "no .rttlog appeared"), `BUILD_DIR=<scratch> scripts/smoke.py`.
  - After dominic's power cycle (2026-09-29 ~18:10, kv.diff trees): reset cause `por`, 56 of 56, 0 UB; smoke x2:
    `bus-after` PASS then FAIL (1 timeout at 0x71 + stuck SDA + 1 recovery), `gnss-stream` FAIL both (4 and 1 bad
    checksums in ~62 frames) - helps, does not cure. Printer's 7 errors at a power cut (`core halted: pc=0xeffffffe`,
    `JLINK_IsHalted: -1`, `Connect failed: -259`) = power gone; it reconnects and re-finds RTT itself.
  - **Cause, found that evening (doc/hwtest-findings.md, NAV-PVT): both are the SAM-M8Q.** The 0x71 timeout is the
    switch transaction after a GNSS stream read whose STOP the receiver blocked by holding SDA after the master's NAK
    (5 of 5 wire captures); bad checksums = wrong bytes the receiver put on the wire (tap = controller, byte for byte).
    SPKLEN, 100 kHz, 250 kHz, reading one byte past the count: none helps; 400 kHz best.
  - Wire captures of a stuck SDA: `cmake -DI2C_TESTING_WIRETAP=ON` in a scratch tree +
    `-DCMAKE_PROJECT_INCLUDE=<file: add_compile_definitions(I2C_TESTING_WIRETAP_ON_STUCK_ONLY)>`; main.cpp re-arms the
    tap after each dump (up to 5 a run, `wire tap frozen at an SDA stuck while idle #N`). Other clock:
    `add_compile_definitions(I2C_TESTING_I2C_HZ=...)` likewise. **A/B here needs 10 min a side, alternating**: loss
    rate swung 28..90 per 10 min for one image in one evening.
  - **Smoke tolerates it since 2026-09-30 (dominic: accept it)**: `bus-after` passes up to `BUS_INCIDENTS_PER_MIN` 1.2
    timeouts/recoveries a minute after boot (at least `BUS_INCIDENTS_MIN` 2 a run) that each freed the line; a recovery
    leaving SDA LOW or a disable wait run out fails at once. `gnss-stream` passes up to `GNSS_BAD_FRACTION` 20 % bad
    checksums per NAV-PVT; oversize or CFG NAK fail. Constants + reasons atop scripts/smoke.py. Checked with `--log` on
    that night's captures (both failing 2026-09-29 runs pass, a 10-min 400 kHz run passes, the same log with a
    `SDA LOW` recovery line added fails with that reason).
  - **2026-11-06, the Pico 2 W (`board=pico2w`, first contact, sanitize): 75 s smoke 10/0, but the same boot judged
    at 11.2 min fails `bus-after`: 69 incidents, 13 tolerated.** None for the first 168 s, then 5-8 a minute (5.6/min
    measured later with no build of mine on the host): every logged one `i2c1 abort recv|send addr=0x42 arb_lost` +
    `SDA stuck low while idle`, each freed by one recovery (0 fails in a row, no part down, 0 timeouts). GNSS noFix, 1
    bad checksum in 608 NAV-PVT - unlike 2026-09-29's 3..7 holds and 28..90 bad frames per 10 min with a 3D fix.
    Whether it is this host's wiring or the receiver's state is open: no Feather A/B (the chain moved), no power cycle.

## Per-device and mixed clocks

- **`hwall_*` / `hwguest_*` always run per-device clocks** (2026-10-01): `I2C_TESTING_PER_DEVICE_CLOCK` (CMakeLists, 1
  with MIXED_CLOCKS or for those two) turns on `perDeviceClock` + `minBaudRate` 100 000 in HWConfigRp/Sam. Without it
  hwall failed to compile: DS1307 (`Chip::I2cMaxClock` 100 kHz, data sheet "operates in the standard mode (100kHz)
  only") on the 400 kHz bus is the deliberate compile error (`Device.hpp` `BusTiming` "not a constant expression", note
  `i2cDeviceClockBelowTheBusClockSetPerDeviceClockOnTheBus`) - read past the first error line to the note. Guests share
  hwall's bus: DS1307 guest (`HWTEST_GUEST=Chips::Ds1307`) runs at 100 kHz, rest 400. Other targets: macro 0 (old
  branch).
- **Each part its own clock: `-DI2C_TESTING_MIXED_CLOCKS=ON`** (2026-09-30; kvasir-libs/engine.md). `src/BenchParts.hpp` `Clk<Hz[, Config]>`: SAM-M8Q 400, TLV493D 100, LSM6DSO 150, SHT41 200,
  TMP117 250, INA219 300, ADS1115 350 kHz; HWConfigRp/Sam set `perDeviceClock`, `minBaudRate` 100 000. Off (default):
  byte-identical images (15 compared). On: sanitize +972 B `.text`, +804 B `.bss` (64-slot queue, 12 B a slot); boot log
  names each clocked part, stats count `clock switch(es)` (~330/s). Wire tap (`wiretap/wiretap_decode.py` + a script
  taking the channel from the last 0x71 write): TLV493D 98.3, LSM6DSO 146.3, SHT41 192.7, TMP117 238.7, INA219 290.8,
  ADS1115 338.3, SAM-M8Q 361.4 (stretches), rest 372-391 kHz - the DW block counts from the SCL it sees high, every rate
  3-6 % low. hwtest auto mixed 438/8/5 vs normal 435/11/5 (APDS-9960 wedged, TSL2591 absent): same failures, none new.
  Scratch trees `i2c_mixed`, `i2c_tap` (tap) have no `JLINK_PROBE`: with two probes the printer refuses ("caught more
  than one J-Link") and `hwtest.py`'s devcycle.sh flash fails "Cannot connect" - start the printer with
  `--jlink "Base Black"`, flash through it, `hwtest.py --build-dir <tree> --no-flash`.

## The engine feature matrix

- **Engine feature matrix: `scripts/matrix.py`** (2026-09-30, kvasir_work plans/engine_minimal/PLAN.md phase 0; Feather
  only). `src/matrix/main.cpp` = switch + TMP117, INA219, CAT24C512, IIS2DULPX, a TMP117 at ch7 0x4B (nothing answers),
  an MCP9808 behind `Config::enabled()`; ~25 s, `MATRIX|<check>|PASS/FAIL/SKIP`, `MATRIX|cpu|bus.turn|...`
  (`bus.handler` before 2026-10-19; DWT cycles per loop turn), `MATRIX|DONE`. Targets `matrix_m<mask>_<variant>`, not
  in `all`; masks `-DI2C_TESTING_MATRIX_MASKS=0;1;...` (bit n = feature n of `src/matrix/Features.hpp` OFF; an
  unswitchable bit fails the build). `--no-run` builds/sizes only; else refuses while ANY printer runs (exit 4; a
  printer decodes only its own target). Rows -> `doc/engine-matrix.csv` (baseline; a rerun prints what moved) + `.md`;
  `--compare`: per feature, mean saving over pairs differing in it alone.
  - Baseline (mask 0, sanitize, 3 runs): 8/0/0, UB 0; .text 52 516, engine (`N6Kvasir3I2C` symbols) 33 024 B flash /
    2 856 B RAM; `bus.turn()` 1 247-1 249 cycles idle, mean ~1 320, max 52-57 k; run-to-run ~1-2 % on totals.
  - First-run traps: TMP117 converts 1/s, so `period<G>(250ms)` adds no samples (`unchanged`) - check slows it to 2 s;
    IIS2DULPX (10 ms) longest gap 50-70 ms, ~7-9 late per 10 s window in sanitize - timestamps check asks only for a
    sane measurement (< 20 periods), not a rate.
  - Phase 4 (same day): parts on their own port, `MI2c = WithFeatures<I2c1, {...}>` from the mask, masks 0..7 build
    (switchable, presence, inFlightNet); `MATRIX|ram|bus=N` = `sizeof` of the Bus (devices on the stack, no symbol).
    **Every image drives the same parts**: an off feature makes its part plain, never drops it (the first 8-mask run
    did; "switchable" then saved a whole MCP9808). All 8 green; table in plans/engine_minimal/PLAN.md phase 4.
  - Phase 6 profiles the i2c1 interrupt: since 2026-10-19 (SDK 5.7) Startup entry
    `Kvasir::Startup::IsrProfiling<ProfileIndicesPolicy<Kvasir::Interrupt::i2c1>>` (PlatformExtrasRp.hpp, only with
    `I2C_TESTING_ISR_PROFILING`, which the matrix main defines before its includes) + plain `Start<Startup>`; window deltas of `IsrProfileStats<..>::callCount` / `totalDuration` ->
    `MATRIX|cpu|i2c1.isr|...`, csv `isr_*`. Completion work (and a timestamp's clock read) runs there, unseen by
    `bus.turn()`. Samples: `delivered(d)` = `samples()` or, without the stats feature, the primary group's `seq()`.
  - **Cycle time (dominic, 2026-09-30):** default `--set one-off` (all on, each off alone, all off: n+2 images - all
    `--compare` needs), all in ONE `cmake --build --target a b c ...` (LTO links single-threaded, run side by side);
    `--set full` = 2^n. 32-image full run ~70 min serially (~1 min build + ~1 min board each); first one-off (8 images)
    267 s. `--compare` averages EVERY csv row incl. older code - after an engine change read one run's one-off pairs
    (mask 0 vs 1<<b).
  - **Repeats, layouts, XIP (2026-10-02, kvasir_work plans/engine_followup "Results"):** `--repeat N` (flash once, reset
    between; `doc/engine-matrix-runs.csv` keeps every run, row = mean + `_sd` + `n`, `--compare` prints +- 95 % and "not
    resolved"), `--layouts flash,pad<n>,ram` (`ram` = RAM_ONLY image via the printer, `pad<n>` = code n bytes on),
    `MATRIX|xip|hit= acc=` per run. One image is stable (ISR sd 2-5 cycles over 10 runs; ~1 in 6 a discrete slow run,
    bus mean +25); moving all code changes nothing, but **45 % of the flash ISR is XIP refills** (1990 flash vs 1088 RAM)
    and switching a feature off moves that share by hundreds of cycles (runtimePeriod +375 flash, +3 RAM). **Feature
    interrupt cost: `--layouts ram`**; flash numbers = what the product pays, not what the code costs. `ub` only for
    sanitize images (`--variant release_log` works: ISR 456 cycles in flash).

## Read-back of every part (`I2C_TESTING_READ_BACK_MS`)

- **`cmake -DI2C_TESTING_READ_BACK_MS=1000 build_pico2w`** (2026-11-06, kvasir_devices read-back backport): every
  part's Config gets `readBackInterval` (src/Platform.hpp `WithReadBack`, the switch's too); 0 = the images as
  before. A warning `... reads X, not what it was written -- the part lost its registers` from a part nobody reset is
  a description that gets a register wrong. First runs found three: TMP117/119 Config (Data_Ready), the SAM-M8Q's UBX
  frames (read back from its stream: smoke `gnss-stream` 1567 frames, bus incidents in the first 10 s), PCA9956B MODE2
  (bring-ups every ~140 ms: the bench's 7-segment driver "down" in `parts-stay-up`). Fixed in kvasir_devices; then 0
  warnings in 5 min, 56 of 56, ub 0. Set it back to 0 after a run (dominic's tree). The SAM-M8Q's 0x42 `arb_lost` SDA
  holds came at the same rate with it off (5 in 1.8 min) and on (3 in 1.2 min, 11 in 5 min): environment.

## Transfer counter

- **Transfer counter (2026-10-02)**: `countTransfers = true` in both bus configs (since 2026-10-25 one of the
  `queueFeatures.counters` switches, on by default); stats `i2c1: N transfer(s) since boot, M in the last 2 s` -
  ~4 200-4 600 per 2 s with 56 parts (release_log and sanitize). Same day segment 0 in its bad state (TSL2591 absent at
  0x29, APDS-9960 id 0x00, scan stranger): hwtest 441/6/5, smoke 54/56 - identical with the counter off (control run):
  bench, not change; a bench power cycle clears it.

## Coverage of the driver paths

- **Driver paths `hwtest auto` never takes: `hwtest_coverage`** (2026-10-08, plans/atfe_ideas/04; clang trees):
  `just hwtest auto --variant hwtest_coverage --expect doc/hwtest-expected.txt`, then `kvasir_bench.py coverage build
  hwtest_coverage` (uses the printer devcycle.sh left running; stop it after). `Kvasir::Coverage` joins the shared
  Startup list only under `KVASIR_COVERAGE` (PlatformExtrasRp.hpp). Cost: `.text` 252 -> 473 KB, 1.7 MB records/names
  in flash, 41 KB counters. First run 450 / 5 / 2 - FAILs `soak` + error counts of one timeout and a stuck SDA;
  uninstrumented `hwtest_sanitize` right after: 453 / 3 / 1, same class, 0 UB (SAM-M8Q bus incidents, environment).
  Result (per file; paths never taken: dead-bus resuscitation, queue-full refusal, device resets, runtime periods,
  in-flight net expiry, LineRecovery's forced STOP, ...) in plans/atfe_ideas/04_profile_coverage.md "Results".
