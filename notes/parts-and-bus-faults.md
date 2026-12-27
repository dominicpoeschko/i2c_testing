# The bench's parts and bus faults: missing parts, probe firmwares, the wire tap, stuck SDA

## Parts that survive an MCU reset in a bad state

- **CH0 "54 of 56": TSL2591 + APDS-9960 lost until dominic power-cycles the bench.** First 2026-09-28 evening, every
  boot from 20:03: `bus scan 0: 0x29 TSL2591 does not answer`, `bus scan 0: 0x38 answers, and is not a part of the Bus`
  (nothing at 0x38 on CH0), `APDS-9960 at 0x39: id (0x0092) reads 0x0` (0xAB wanted). Not firmware: two flashes without
  power cycle (IC_FS_SPKLEN 18 and 10) kept it; the scan NAKing 0x29 is raw probing outside the engine; after the power
  cycle 56 of 56 on the same image. Start unknown: 13:56 clean, then six hours of combo without printer.
  - **Why the bus cannot revive them:** MCU reset does not reset parts (same 3V3); TSL2591's only reset is
    CONTROL.SRESET (datasheet, CONTROL register), a write it cannot take while NAKing its address; APDS-9960 has no
    reset but power-on (datasheet names none, no general call); firmware sends CH0 only probes and ID reads (general
    call to CH6 only). Chain neighbours (VEML6030 - TSL2591 - APDS-9960 - LTR-507): check that connector first. Next
    time, before the power cycle: capture what is at 0x38, try general call 0x06 on CH0.
  - **Again 2026-09-29, 21:16-21:37**: `0x29 TSL2591 does not answer`, `0x40 HTU21D does not answer`, `0x38 answers, and
    is not a part of the Bus` (CH0 10 of 12, 54 of 56 every boot after). Last 56-of-56 run ended 21:16; next image hung
    in boot ROM (QMI), freed by the watchdog reset of every PSM domain (kvasir-chip-rp/flash-writes-qmi.md, "The QMI wedge") -
    whether that set it off is open: the same recovery at 20:47 was followed by 56 of 56.
  - **2026-09-30: APDS-9960 (ch0, 0x39) id 0x00 ("not this chip", `starting` for ever) after a broken mixed-clock image
    of mine ran ~5 min clocking the bus at several MHz** (requests without device timing went out with HCNT=LCNT=0,
    fixed within the hour) - most likely cause: it answered in the normal image right before, failed from that image's
    first boot. Survives MCU resets and reflashing; until dominic's power cycle hwtest fails APDS-9960
    link/identified/rate on every image.
  - Also seen 2026-10-01 night and morning, 2026-10-02 (Transfer counter), 2026-09-30 (Verdict log, mixed clocks).
  - **Again 2026-10-20 ~15:56Z, mid-run** (CP6 verify, `sanitize`): 56 of 56 for 8 s, then `i2c1 send addr=0x29: no
    ACK`, `0x29 not responding` at 8.8 s, CH0 11 of 12; every image after (combo, hwtest) booted 54 of 56 with
    `APDS-9960 ... id (0x0092) reads 0x0`. Same image 30 s earlier: 56 of 56. hwtest 437 / 9 / 5 (TSL2591, APDS-9960,
    scan, soak, TCA9548A, SAM-M8Q). Each time left for dominic's power cycle.
- **A backup-supplied part keeps what a bad day wrote** (RV-8803, 2026-09-19): "answering, samples 0, rejected N" for
  ever = registers hold no time (hour 0x3E, weekday 0x7E) while V2F is clear; register dump (ch6.cpp engine 44) showed
  it. RtcSync treats 3 s of answers without a good sample as lost time. Watch `rejected` in health lines, not only
  `errors`.

## Rewiring: who is where

- **Since 2026-09-20 only the switch is in front of the switch**; the old front chain (MCP23017, BH1750, OLED 64x48,
  CAT24C512, RV-8803, SAM-M8Q) is CH0's tail, the switch's second upstream port is the test bed (bench-wiring.md section
  2). Front parts as `OnChannel<..., 0>` run on BOTH wirings (on the wire whenever "their" channel is open), so firmware
  could be tried before the replug.
- "N of M parts up" after rewiring (2026-09-19): compare the `bus:` line's `up per segment` with doc/bench-wiring.md
  section 2, then `kvasir_bench.py log i2c_testing/build sanitize --last 4000 --width 400 | grep 'bus scan' | grep -v
  ' answers$'` - wrong channel = `bus scan 1: 0x22 answers, and is not a part of the Bus: ... TMAG5273` next to
  `bus scan 7: 0x22 TMAG5273 absent`. TLV493D at 0x1f instead of 0x5e = reset with SDA low (user manual 5.2 / 5.7.1:
  address re-read from SDA at every power-up and general reset) - check its supply and cable, and `rate 6` /
  `i2c1 faults` lines for stuck-SDA recoveries on its channel.
  - Who holds SDA: what the BOOT scan says in the 2 ms before the first `SDA stuck low while idle` - six boots running:
    `bus scan 5: 0x2a NAU7802 does not answer`, stuck SDA 2 ms later, `0x2b bus fault` (same board clean on CH4). With
    NAU7802 and TLV493D (dead after 4 samples every boot, then at 0x1f) unplugged: 0 stuck, 0 timeouts, 0 errors on
    every segment. Test: unplug one board per power cycle, read `i2c1 faults since boot` after 30 s. Per-part error
    counts do not show it: they land on whoever talks while the line is held.
- **Which parts exclude each other: tabulate a day's boot scans** (a few lines of Python over
  `build/rtt_log/<variant>/*.rttlog`, one row per `Reset cause`): NAU7802 up in 1 boot of 34 - the only one in which the
  soil sensor chained behind it was not. No firmware setting reaches it (never acks 0x2A); wiring: bench-wiring.md
  section 4.

## The probe firmwares

- **`tlvprobe_<variant>`** (src/probe/tlv493d.cpp, 2026-09-19): TLV493D without the Device engine - every transaction
  waited for, `TLV|` lines, a `verdict` per 10 s phase (readouts only / driver's Configure / read of one CH6 neighbour
  after each readout, outside and inside the conversion). With a switch at 0x71 it opens CH6 alone, else the part is
  alone. dominic runs `cmake --build build --target log_tlvprobe_sanitize` (a printer decodes only its own target's
  strings), then `kvasir_bench.py flash i2c_testing/build tlvprobe_sanitize`. Alone: 13 000 readouts, no NAK, never at
  0x1f - but the ADC hang (user manual 5.6, frame counter stuck) came after 175 s in a 5 ms-read phase; Configure does
  not cure it, general call 0xFF does (driver reports it FAILED, part reset anyway: registers 00 .. 30 00 / factory
  00 00 20 again). Read registers 0x07..0x09 mirror the last write to 0x11..0x13 (83 00 60), not only factory bits.
- The probe firmware leaves CH6 open; a main-firmware flash without power cycle lets its boot bus probe wiggle SDA/SCL
  into CH6 and the TLV493D comes up at 0x1f (clocks with SDA low = general call to it).
- ch6.cpp engines beyond the Bus sets: 30 SAM-M8Q alone with `GPS|` lines (UBX-MON-HW, UBX-NAV-SAT); 40 raw probe of one
  address (every pad drive strength and slew rate, 40 clocks by hand, channel scan); 41 pull-up meter (each line driven
  low at 2/4/8/12 mA on every switch position: all solid lows here); 42 leaves TLV493D at 0x1F; 43 = 40 with the soil
  sensor in deep sleep first. `-DTLVPROBE_I2C_HZ=100000` sets the clock (careful: <= 100 kHz makes the pads 2 mA,
  I2C.hpp `i2cDrive`). SAM (`board=itsybitsy`, same value via `I2C_TESTING_I2C_HZ`): above 1 MHz no longer compiles
  since 2026-10-17 (chip_atsam_common refuses high-speed mode, plans/refactor_analysis 0.19); RP unaffected.

## The wire tap

- **No scope? `i2c_testing/wiretap/`** (2026-09-19; own component since 2026-09-30 - `WireTap::TapOn<sda, scl>`, any two
  of GPIO0..31, README.md has the port recipe, `wiretap.zip` in kvasir_work is a copy to hand out; main.cpp / hwtest /
  ch6.cpp use it as `BenchTap`): RP2350 core 1 spins on SIO GPIO_IN, rings every SDA/SCL edge with its DWT cycle
  counter (5 ns; a loop count as time ran 28 % short while storing edges); core 0 freezes it at the first fault, logs
  `TAP|` lines; `wiretap/wiretap_decode.py` prints starts, bytes, acks, SDA/SCL changing in one sample. Core 1 launched
  raw (`Kvasir::Multicore::launchCore1`, own stack, core 0's VTOR, no Startup list, no logging). In a SANITIZE build it
  needs 350 ns an edge: SCL's fall and the data change merge, the decoder shows nonsense ("STOP in the middle of a byte"
  everywhere) - capture with release_log. Showed the SAM-M8Q ending its clock stretch and driving its first data bit in
  the same 40 ns sample - the `abrt arb_lost` on reads of 0x42. `abrt ... arb_lost` on a READ = a second part drives
  SDA.

## The SAM-M8Q and the TLV493D

- **FOUND (2026-09-19): the TLV493D-A1B6 must not see the SAM-M8Q's traffic.** CH6's six drivers + the SAM-M8Q driver
  (in front of the switch, on the wire whenever CH6 is open), nothing else: TLV493D lost after 5 samples, 198 stuck SDA
  / 39 recoveries in 10 s. CH6 with any other segment or any other single front part (MCP23017, BH1750, OLED,
  CAT24C512, RV-8803): clean. SAM-M8Q described as `OnChannel<Chips::SamM8q<>, 2>` while still in front (its gate opens
  CH2, cutting CH6 off, when it talks): TLV493D 659 samples / 0 errors in 30 s, 1 stuck SDA. Why (wire tap): the
  receiver's first data bit falls with SCL's rise, a START, and 0x0000 after it is a general call. FIXED same day with
  `Kvasir::I2C::MuxFrontGate` (kvasir_devices Mux.hpp): part stays in front, on segment U, its transactions claim the
  switch CLOSED. Story: i2c_testing doc/bench-wiring.md section 8. Found with `i2c_testing/src/probe/ch6.cpp`, the real
  Device engine with a configure-time Bus - `cmake -DTLVPROBE_ENGINE=<1..24> build`, `kvasir_bench.py flash
  i2c_testing/build tlvprobe_sanitize`, 40 s a set, hands-free; every run starts with general call 0xFF since a flash
  does not power-cycle the part (a TLV493D left at 0x1f by one run made the next six read "absent" before that).
  Bisecting the Bus type list in firmware beats unplugging boards.
- **FOUND (2026-09-19): the one stuck SDA per boot was a DATA BYTE.** In a WRITE to the SAM-M8Q, a byte equal to a
  neighbour's address + read bit makes that neighbour answer and hold SDA behind the frame: TSL2591 (0x53, and 0x51 for
  its second address 0x28), APDS-9960 (0x73), LTR-507ALS (0x75) - nine other channel parts do not, the same bytes to the
  RV-8803 do nothing, nothing happens in what is READ from the receiver (35 MON-VER replies full of 'S' 'Q' 's', all
  whole). Those three take the receiver's acknowledge (SDA low 0.8 us after SCL fell) for a START. The short UBX-CFG-MSG
  for NAV-PVT ends in checksum 13 51. Fixed: `Timing::messageRatePerPort` in chips/SamM8q.hpp sends the six-port form;
  ApplicationConfig.hpp static_asserts the bring-up frames against the three (`Chip::bringUpWrites(byte)`). Found with
  ch6.cpp engine 31 (frames and raw bytes by hand, SDA checked after each, line freed in between - else one hold spoils
  the next five verdicts), engine 32 (MON-VER polled), engines 100 + mask (receiver with any set of its channel-0
  neighbours). Bisecting neighbours was a dead end: they are on the wire whether the Bus knows them or not. Before
  (same day, open): blamed "the first write to the SAM-M8Q" - `cmake -DHWTEST_WIRETAP=ON build` + `hwtest_release_log`
  recorded every edge from reset to the first stuck SDA (`TAP|` lines 15 s later): UBX-CFG-MSG last, all bytes acked,
  SCL up for the STOP, SDA never released; not the boot scan's read (same with `Owned::skip`); doc/hwtest-findings.md.
- **SAM-M8Q checks (2026-09-19)**: alone on the Bus (`-DTLVPROBE_ENGINE=30`) DDC is clean - 1 NAV-PVT/s, 0 bad
  checksums, CFG ACK 3 NAK 0, 0 bus faults. `GPS|` polls UBX-MON-HW, UBX-NAV-SAT: at the bench 14 satellites, 17 dBHz
  max, CW jamming 96/255 (no fix after 51 min); near the window, 45 s after power-on: 30 dBHz, jamming 26, time and date
  valid. With CH6 (TLV493D) on the wire at 100 kHz (`-DTLVPROBE_I2C_HZ=100000`) the TLV493D survives but EVERY NAV-PVT
  has a bad checksum: the stream loses the bytes of reads aborted with `arb_lost` (not flipped bits; a dump line with
  18 arguments had been dropped whole by the printer - 8 bytes a line works).
- **Open (2026-09-20): occasional NAV-PVT bad checksum** (one or two bits wrong in a whole 100-byte chunk, no bus
  error). `GnssWatch` logs `SAM-M8Q: frame lost` with the chunk and the last good one; `cmake -DI2C_TESTING_WIRETAP=ON
  build` adds the wire (core 1) frozen at the first loss, `scripts/wiretap_vs_chunk.py <rttlog>` compares. ~every 250 s
  for three hours, then none for an hour: one quiet run proves nothing. Ruled out: doc/hwtest-findings.md.

## SDA held low

- **i2c1 SDA held low 700 s, 356 recoveries useless, freed at once by the boot's GPIO bus probe** (2026-09-19 ~12:00):
  `recovery #N complete -- SDA LOW, 0 of 9 clocks unused` every 2 s, then a reset (run_low), `bus probe SDA: idle LOW
  ... HELD LOW by a device`, and the next scan found 50 parts. The probe (main.cpp `probeLine`) drives SDA high
  push-pull 20 us while SCL is high - a forced STOP, which open-drain recovery cannot make while a slave holds SDA.
  Holder most likely the TLV493D, addressed by accident (FOUND above); with MuxFrontGate the lock never came back. The
  bus recovery (now kvasir_devices' I2C LineRecovery) got the forced STOP as last step that evening (kvasir-libs, "I2C
  LineRecovery ends with a forced STOP").
