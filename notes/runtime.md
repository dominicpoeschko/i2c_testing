# The bench image at run time: combo image, boot record, boot report, health watchdog

## The combo image: I2C, USB and both cores (2026-09-23)

- **`combo_<variant>`** (Feather only; `src/Combo.hpp`, main.cpp under `I2C_TESTING_COMBO`): bench firmware +
  usb_playground's tty stress device (from `../usb_playground`, `I2C_TESTING_USB_PLAYGROUND_ROOT`; driven by
  `usbstress tty --board feather <suite>|all`) + a core-1 worker (launched from `run()` AFTER the boot record's flash
  write - SDK rule: flash writes need core 1 parked). Logging `RttLog` on two cores (`RingLayout<TwoCores<CpuId>>`;
  buffers 0/1 core 0 thread/ISR, 2/3 core 1, all 16 KB, MaskedRecord); log clock **each core's own SysTick**, core 1
  given core 0's epoch by `Kvasir::Multicore::ClockSync` at launch (`CoreSystickClock` in HWConfigRp.hpp picks by SIO
  CPUID) - dominic: synchronised SysTick, not TIMER0. Core 1 logs a numbered beat every 5 ms and tick every 3 ms (TIMER1
  alarm on core 1), reads a Seqlock snapshot core 0 publishes every turn, checks it and a known CRC.
- **Judge: `scripts/combo_check.py [--all-boots]`** (every beat/tick accounted, torn snapshots, wrong CRCs, both cores
  on one time line, printer errors) + `scripts/smoke.py --log <rttlog>` for the bus. A rebooting USB suite (`picotool`)
  starts a new boot: `--all-boots`; smoke judges the last boot only. combo_check FAILs `core1-beats` and `log-clock` on
  a log starting with the backlog of the image before the flash (printer started before the flash) - count per channel in file order.
- Measured (sanitize): all 111 usbstress checks pass beside the bench; 173 s: 34 560 beats, 55 268 ticks, 0 lost, 0
  torn, 0 wrong CRCs, 56 of 56, 0 error lines. **Host to device ~0.18-0.20 MiB/s** (0.9 in usb_playground's image): USB
  interrupt ~4400 cycles here vs ~800 there (XIP cache under 337 KB of code; core 1 asleep changed nothing), so OUT is
  re-armed late, ~3 packets a frame. usbstress floor for `feather`: 0.1. I2C "spurious interrupts" ~3/s under USB
  (0.6/s without) - benign per the driver, but the number to watch.
- **2026-09-25, uc_log fixes (control server long-line discard, LogFilter consteval copy) + rtt working tree,
  combo_sanitize (printer rebuilt):** 5 min, whole bench, 3 control-socket subscribers, 200 reads/s + 10 status/s:
  96 009 lines to each, identical, no seq gap; beats #1..#59223, ticks #1..#94663 gapless; smoke 9/9, 56 of 56, 0 UB,
  0 printer errors. Printer stopped 35 s + started + `reset`: one gap per channel (the pause), nothing backwards,
  combo_check passed on the new boot. USB suites not run: seat0 had no active session (kvasir-bench/usb-faults.md, usbstress
  "device not found").
- **Same day with USB (udev rule `/etc/udev/rules.d/98-usb-playground-uucp.rules`: test device nodes to group uucp, no
  seat session needed):** `usbstress tty --board feather all` 89 PASS / 1 SKIP beside the combo, out 0.188 MiB/s; every
  boot's beats/ticks complete, smoke 9/9, 0 UB. At `picotool reboot -u` (BOOTSEL) the printer used to deliver core 1's
  ISR ring lines twice (80 ticks + 11.7 KB garbage once) - fixed same day in uc_log (kvasir-printer/resets.md, "A reset
  from outside the printer"): 15 picotool runs, every boot from #1, 0 repeats, 0 gaps. Each BOOTSEL return is followed
  ~0.65 s later by a second boot, `Reset cause: watchdog_timer` (boot ROM's armed watchdog,
  kvasir-chip-rp/watchdog-reset-cause.md) - the firmware's, not the printer's.

## Flash boot record

- **Flash boot record = `Kvasir::Flash::CellStore` since 2026-10-04** (plan 26, dominic's choice; `PlatformExtrasRp.hpp`):
  sectors 4th and 3rd to last (0x103FC000 on the Feather), 256-byte cell per boot, sector erase every 16th; the old
  SimpleEeprom record (2nd to last sector; RP2040: `.eeprom` last sector) imported once - Feather boot 15 -> 16, then
  17, 18, 19 across resets, each write 0.5 ms (was a 66 ms erase + program every boot - why every reset of this board
  was near a flash erase). Log: `flash boot record at 0x103fc000: this is boot N (sequence S, sector B cell C, written in
  ...)`. Since 2026-10-19 (refactor step 81) no import: plain `CellStore<BootRecordRegion, BootRecord>`; DMA channel 1
  (the old record's CRC-16) no longer claimed.

## Boot report

- **Bench image reports how the previous run ended since 2026-10-05** (`main.cpp` `BenchApp::run`: taken fault/panic
  records via `Kvasir::Fault::logFault` / `Kvasir::Panic::logPanic` (then the SDK's take-and-log wrappers, deleted
  2026-10-21, refactor step 123) right after the `Reset cause` line, which smoke.py parses and stays). Before, a
  panic/fault record sat in RAM after every reset and the printer showed PANIC / FAULT for good. Feather (sanitize):
  panics from the printer's Health tab and `kvasir_bench.py panic`, reset, each boot said "the run before this one ended
  in a panic: <cause>, PC=..." once, 0 UB. Feather + Pico warning-free in all four variants; no ItsyBitsy tree to build.
  - **Since 2026-10-19 (refactor 4.3, dominic's Q4.3-A): Startup entry
    `Kvasir::Boot::Report<Kvasir::Boot::ParsedLine>` in the shared lists of `PlatformExtrasRp.hpp`/
    `PlatformExtrasSam.hpp`**: every main (bench, hwtest, probe, matrix) says `Reset cause: <cause>` + how the previous
    run ended before its first line; `BenchApp::run` keeps only the fullVersion line, now after it. smoke.py's "a boot
    begins at `Reset cause`" holds: 10/10 Feather (sanitize); `kvasir_bench.py panic` gave `Reset cause:
    watchdog_timer`, panic line, fullVersion. Same day -> `Runtime::Standard<Clock, RuntimeOptions>` (Platform.hpp:
    board's fault handler, report as ParsedLine) with a BootGuard: its `boot guard: ...` line comes BEFORE
    `Reset cause`, so smoke.py counts it into the previous boot (no check reads it; smoke 10/10). A combo
    reset-interface reboot calls `plannedReset()`.

## The health-gated watchdog and the i2c recovery ladder

- **Bench main under the health-gated watchdog since 2026-10-05** (RP boards; `PlatformExtrasRp.hpp`, `main.cpp`;
  ItsyBitsy unsupervised - PlatformExtrasSam.hpp has no Platform::Health; corrected 2026-11-03: a gated SAM watchdog
  exists since 2026-10-27, chip_atsam_common `Wdt.hpp` `gatedFeed = true`, not adopted here yet). Gated 4 s watchdog
  (`pauseOnDebug` on), fed/armed/held off only by `Platform::Health`; checks `stats` (2 s statistics block comes round;
  6 s) and `i2c` (driver took a request for the wire or counted a fault; 10 s, 10 s grace for the boot scan). "Moved",
  not "transferred", on purpose: the Pico's header has no pull-ups, its driver reports `SDA stuck while idle` for ever
  (65 480 in 88 s) yet the board is healthy - worst `i2c` silence 10 ms. `Platform::Health::holdOff()` replaced
  `Platform::disarmWatchdog()` in the bench main (matrix keeps the latter); boot said "watchdog found enabled ... held
  off" whenever one counted - on RP2350 every boot after the first (keeps the watchdog enabled across resets). **Since
  2026-10-24 (step 140 P5) `Kvasir::Health::Service<>`'s runtimeInit holds it off (and reports starvation) before main:
  warn line gone** (main finds it stopped; the matrix main's `disarmWatchdog()` no longer warns either).
  - **Feather (sanitize):** 10 min soak, 0 resets, worst silence 2000 ms (`stats`) / 0 ms (`i2c`), watchdog never
    below 3.989 s of 4 s, 0 UB. Starvation from outside - supervisor's `silentMs_[0]` written to 100000 via the printer
    (`llvm-nm -C -S sanitize.elf | grep 'Health::Supervisor<'`, control socket `write`) - gave `health: check 'stats'
    silent 100010 ms (allowed 6000 ms): watchdog reset follows`, printer "the target announced a reset: the probe stays
    off it for 5000 ms", `Reset cause: watchdog_timer`, `health: the run before this one starved check 'stats' (#0):
    ...` 6 s after the write. Core halted by a raised panic for 12 s kept WATCHDOG CTRL.TIME at 3 999 291 us: pause
    bits hold, board stays HALTED until `r`. Pico: 98 s, one boot, no health line. Feather + Pico warning-free in four
    variants; hwtest, hwguest, combo, matrix, tlvprobe (share the Startup list, which gained `HealthChecks`) build. Not
    tried: smoke.py / hwtest.py against the supervised image, soak over ten minutes.
- **`i2c` check recovers locally before the watchdog since 2026-10-10** (plans/zephyr_ideas/13, Health's `onStarved`):
  `BusHealth` two rungs of 3 s - `I2c1::requestRecovery()` (nine clocks + forced STOP, run by the driver's handler),
  then `Platform::busRestartRequested`, served by main's loop with `bus.restart()` then `I2c1::reset()` (that order:
  late callbacks of old requests dropped by the generation) - only then the watchdog. Cost (Feather release_log):
  +2.4 KB ladder + log lines, **+7.3 KB `bus.restart()`** (every part's re-bring-up instantiated). Feather (sanitize)
  70 s: no `health:` line, 0 UB.
  - **Triggering the ladder** (2026-10-10): a running bus beats every turn (writing `silentMs_[1]` is undone next turn),
    so log variants have a bench hook `Platform::busSilence` (PlatformExtrasRp.hpp; not in release):
    `kvasir_bench.py poke build sanitize busSilence N` keeps the check silent - 1 until rung 1 ran, 2 until rung 2 ran,
    3 for good. Feather sanitize, 0 UB: 1 -> `recovery 1 of 2`, back 9 ms later; 2 -> rung 1, `recovery 2 of 2`,
    `bus check rung 2: restarting every part and the I2C block`, parts re-probed, back 10 ms later; 3 -> both rungs,
    `still silent after 2 recovery attempt(s): escalating`, `watchdog reset follows`; next boot reports
    `recovered 2 time(s) by onStarved`, `escalated a check after 2 recovery attempt(s)`, `starved check 'i2c' (#1)`.
    `kvasir_bench.py crash build sanitize` decodes the live KHRV mid-run (`1 recovery this run, the last check 'i2c'
    (#1) at 37084 ms after boot`); after the reset the boot report has taken the records.
