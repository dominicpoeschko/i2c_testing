# Hardware test findings

What `just hwtest` failed on, and what it turned out to be: a test bug, the wiring, or a driver.

## 2026-09-19, all 56 parts wired, the switch alone in front: 446 pass, 1 fail, 1 skip

First run of the day (the checks as they were): 435 pass, 4 fail. None of the four was a part.

### Open

- (solved, see "Bus and firmware bugs, fixed" below: `U i2c boot`)
- **main.cpp: a NAV-PVT with a bad checksum every few minutes -- on some evenings.** Seen in five
  runs of the sanitize build between 22:15 and 00:49 (2026-09-19/20), about one in 250 s; not in
  three runs after that (release_log 2000 s, sanitize 1700 s with the wire tap on core 1,
  sanitize 600 s as it was), so the capture made for it has caught nothing yet. What the dumps
  GnssWatch now writes (`SAM-M8Q: frame lost ...`, the chunk and the last good one, 8 bytes a
  line) say about the seven frames: always a whole 100-byte chunk, no bus error, no device
  error; one or two bytes wrong by one or two BITS (0x42 read as 0xc2 in the last byte; 0x8e as
  0x88; 0xdf as 0x8f; a last byte 0x9d as 0x98) -- mostly a 1 read as 0. All seven fell inside
  one of main.cpp's periodic bus scans, which is 17 s of every 30, so that says little (3 %).
  Ruled out: the DDC port's 2 s timeout (the scan lets the switch go after every probe), the
  other session's USB stress test (kernel log: it ran 00:30..02:00, the losses were before and
  during it, none in its busiest hour), the zombie core 1 (fixed before these runs), a byte of
  the stream taken for an address by a neighbour (the bytes before the wrong ones are 0x99,
  0x98, 0x49, 0x69: nobody's address). Not ruled out: the receiver driving a bit late after its
  clock stretch (the wire tap of 2026-09-19 saw SCL released and SDA driven in one 40 ns
  sample), a fault inside the MCU. Next: `cmake -DI2C_TESTING_WIRETAP=ON build`, any variant
  (the recorder is sanitizer-free since 2026-09-20) -- at the first lost frame the wire as core
  1 saw it goes out as `TAP|` lines beside the dump, and whether the WIRE carried the wrong bit
  is one comparison (the script is in the notebook entry). The frame itself is not lost
  silently: the checksum is what rejects it, and the next comes a second later.
  **2026-09-29, answered - the WIRE carries the wrong bytes, and the receiver is the source.**
  With a 3D fix (7-11 satellites) it came every 10-20 s all evening (30-40 frames lost per 10 min
  at 400 kHz, ~7 %). The wire tap and the controller hold the SAME wrong bytes (a whole frame
  compared, 0 differences), so neither the RP2350's controller nor the driver alters anything.
  The wrong frames are not one or two flipped bits (0 of 34 fixable by <= 2 bit flips) and not a
  slipped bit (1 of 34); the payload is often self-consistent (gSpeed = |vel|, height - hMSL as
  the frame before) with only the checksum bytes off. Timing seen on the wire: the receiver
  stretches SCL constantly (up to 700 us inside one NAV-PVT read) and at 158 of 523 stretch ends
  SDA changes within the tap's 150 ns resolution of SCL being released - the u-blox behaviour
  SparkFun measured (SparkFun_Ublox_Arduino_Library issue #40: "The ZED-F9P is releasing the SCL
  line before it has properly set SDA", setup 62.5 ns; SAM-M8Q 187 ns). The same receiver also
  **holds SDA after the master's NAK at the end of a stream read** (5 of 5 captures of a stuck
  SDA with the plain driver: the next transaction, to the switch at 0x71, times out, the recovery
  frees the line in 3 clocks) - that is the smoke check `bus-after`.
  Tried and measured, 10 min each, alternating (count = frames lost / stuck SDA per 10 min):
  400 kHz (as is) 40/7, 37.5/4.4, 33/3, 31/4; SPKLEN back to lcnt/16 (before chip_rp_common
  `3cb0070`) 90/4, 28/2 - noise, not the cause; one byte read past the count (so a read never ends
  on the last byte waiting) 44/6 - the byte past the end came back 0x7f/0x8c/0x63, not 0xff, and
  the hang stayed, reverted; 100 kHz 11/20 (fewer bad frames, but 103 recoveries: the pads drop to
  2 mA at <= 100 kHz, I2C.hpp `i2cDrive`); 250 kHz 32/14. **400 kHz is the best of them.** What is
  left is not in the code: the receiver on its own switch channel (it sees only its own traffic),
  or on UART instead of DDC; or accept it (the checksum rejects every bad frame, the recovery frees
  the line in ms) and let smoke count instead of failing on the first one.

### Bus and firmware bugs, fixed

- **`U i2c boot`: one stuck SDA in every boot** -- *fixed 2026-09-19: the receiver's NAV-PVT rate
  goes out as the six-port UBX-CFG-MSG (`HW::GnssTiming`, kvasir_devices chips/SamM8q.hpp
  `MessageRatePerPort`), and ApplicationConfig.hpp checks the bring-up frames at compile time.*
  What was found, with the wire tap and then src/probe/ch6.cpp engine 31: the fault followed
  the write of `b5 62 06 01 03 00 01 07 01 13 51` -- every byte acknowledged, SCL up for the
  STOP, SDA never released. Not the frame's place in the bring-up, not its length, not the
  time since CFG-PRT: the byte 0x51, which is "0x28, read", the TSL2591's second address. In
  a write to the SAM-M8Q a TSL2591 (0x51, 0x53), an APDS-9960 (0x73) and an LTR-507ALS (0x75)
  take such a byte for their own address and, addressed for reading, hold SDA until a
  recovery clocks them out. The other nine parts of channel 0 do not, the same bytes written
  to the RV-8803's RAM register do nothing, and the receiver's READ side is clean (35 of 35
  MON-VER replies whole). It is the receiver's acknowledge -- SDA low 0.8 us after SCL fell,
  where everybody else is done after 0.3 -- that these three take for a START; at 100 kHz the
  TSL2591 no longer does, the APDS-9960 still. A frame of the application's own
  (`Command`) with such a byte would do the same: the receiver wants a segment without those
  three, or frames checked like the bring-up's.
- **`U firmware sanitizer`: one `load_invalid_value` in `Device::periodNow_`, once in five
  runs** -- *fixed 2026-09-19 in chip_rp2350 (`StartUp.hpp`: core 1 forced into reset as the
  first instruction of every image), uc_log (`JLink.hpp` `parkSecondaryCores`) and Kvasir_SDK
  (`cmake/jlink.cmake`).* It was not this firmware's code at all: a J-Link flash restarts core
  0 only, and core 1 -- still spinning in the wire tap's RAM loop of the probe firmware
  flashed before -- ran on into the new image's stack and code with garbage registers, reported
  the UB on ITS log ring (channel 1, uc_time 83886075ns), and ended in lockup. The same
  explains the absurd RV-8803 line and the sanitizer reports of the 16:53 log, and a COREFAULT
  in a probe log. kvasir_work/CLAUDE.md "Traps" has the recipe to tell.
- **TLV493D `converting` (2 of 4 readouts with CH 00), twice** -- in the two runs made right after
  a session with the zombie core 1, not since (three runs). Not explained separately.

### Test bugs, fixed

- **TMAG5273 `rate` (8552 of 18176), and IIS2DULPX `rate` with it.** The hardware test ran the
  part at its description's 4 ms; main.cpp sets 50 ms at run time (`HW::Tmag5273Period`), the
  test never did. 250 reads a second through the switch also starved channel 6 and stretched the
  soak to 90 s. The hooks set the period now, and `rate` judges against the period a group runs
  at (`Device::period<G>()`), not only the description's.
- **SAM-M8Q `rate` (91 of 1454).** Its Stream group is polled every 50 ms and has a sample only
  when the receiver had bytes: about one a second. A part with a counted read owes a chunk every
  other second now; what it says is judged by the new `stream` / `nav-pvt` checks.
- **IIS2DULPX `rate` in the sanitize build (74 of 100 a second; 100 in release_log).** The
  instrumented loop with 56 parts is too slow for a 10 ms part. The sanitize build's threshold is
  0.6; release_log keeps 0.8.
- **TSL2591 `gain` (ratio 1.16, 1.21).** The other gain was 1x, which at 100 ms counts once per
  4 lx: 20 lx read "25.0 lx". Now 428x, skipped above 200 lx (full scale 37888 counts,
  TSL2591.md:402).
- **SHT3x `heater`: PASS and FAIL by turns at the same readings.** The watch ended as soon as the
  temperature was up 0.8 K, when the humidity stood at -0.3 %RH to the rounding. It ends early
  now only when both are past twice what is asked.
- **RV-8803 `ticks` (new the same day): -1000 ms.** The second sample was one that had arrived up
  to a read period before it was looked at. Every sample is taken off as it comes now.
- **`doc/hwtest-expected.txt` was the wiring of 2026-09-18**: the front parts as `U`, five parts
  missing. A cable out of one of those would have been a SKIP. All 56 now.

## 2026-09-18, first runs (auto, 51 of 56 parts wired): 260 pass, 2 fail, 5 skip

### Open

- **The two SHT4x answer the same heater pulse very differently.** `Heated` (0x24: 110 mW for
  0.1 s, measured at the end): the SHT45 on channel 3 reads +14 K (21.97 -> 36.06 degC), the SHT41
  on channel 2 +0.5 K (21.92 -> 22.45 degC). Both frames pass their CRC and both parts agree with
  the other thermometers at rest, so the driver reads what the parts say. Not a driver question as
  far as can be seen -- a different board, package or part generation -- but odd enough to look
  at once: is the channel 2 board's part an SHT41 at all, or an SHT40 variant without the full
  heater? The test asks only for a rise, so both pass.
### Driver bugs, fixed

- **The data sheet's identity is the engine's gate now** -- *2026-09-18.* Each description carries
  its own `Identity` array, beside its register map and with its citation (41 parts),
  and the engine reads and compares it first in every bring-up -- the only read of it; the
  descriptions' own ID reads and `setup()` comparisons are gone: a device is not identified, not
  answering and not written to until it matches. On the bench all 51 parts pass it (408 checks);
  the INA226 description pointed at the INA3221 on channel 1 is turned down with "die-id (0x00ff)
  reads 0x3220, the data sheet says 0x2260", 0 samples, nothing written. Host tests: `oracle_test`
  (a fake part built from each oracle, and the same with its identity inverted), `identify_test`.

- **LTR390 (CH0, 0x53): the bring-up took up to 12 s, with `arb_lost` aborts** -- *fixed
  2026-09-18 in the engine (`Device.hpp`, `Step.hpp`): a bus fault on a `mayNak` write is treated
  like its NAK, the script goes on. Host test added to `engine_test`. Four boots afterwards: up at
  0.22 s every time, no errors.* What was found: the description's Init sends the software reset
  (MAIN_CTRL 0x10) with `mayNak`, because the part resets before it acknowledges. On this bench the
  controller does not see that as a NAK: an experiment sent the reset thirty times past the driver
  and got a bus fault (lost arbitration) thirty times, a NAK never -- the part lets go of SDA in
  the middle of the byte. The engine forgave the NAK only, so the fault restarted the bring-up,
  which sent the reset again: a loop that ended when a reset happened to come out differently,
  after 0.2 s to 12 s. Seen in the logs from the first hardware test run on, so older than any of
  today's changes; past the test's 10 s window it failed `errors` with 76 errors.
- **TLV493D (CH6, 0x5E): every Field frame rejected** -- *fixed 2026-09-18 in kvasir_devices
  `chips/Tlv493d.hpp`: PD is no longer required (decision: dominic); a never-converted frame is
  told by its all-zero counts instead. 658 samples in 30 s afterwards, 0 rejected; host test
  `tlv493d_test` updated.* What was found: (`rate` 60 of 480, `errors` ~590 rejected
  in 30 s, `converting`, `driver`). What `tests/Tlv493d.hpp` established with its own readouts:
  - The general reset works: right after it the part reads PD 1, FF 1, CH 00, and its factory
    bits are genuinely 0 (0x07..0x09 = `00 00 20`), so the driver's configuration `00 83 00 60`
    is the right one and reads back as written (`factory-bits` passes). The driver does not
    corrupt the part.
  - Configured for master-controlled mode, **PD reads 0 in every readout** and CH is 00 in most,
    while the field bytes are sane (a count or two around zero, ~29 degC). FRM does not step
    once per readout (seen: 0 3 1 0, 0 0 0 1).
  - The description follows the user manual to the letter ("PD must be 1 at readout", 7.2.1.1),
    so it rejects them all. The manual also gives PD's reset value as 0, and the part reads 1
    after a reset -- the manual and this part disagree about PD.
  - One try at putting it into low-power mode from the test did not take (0x07 still read 0x83
    30 ms later); not followed up.
  Open question, for a decision rather than more guessing: is this one part hung in the way
  user manual 5.6 describes and the reset does not cure, or does the A1B6 start its next
  conversion at the start of a readout, so that PD at byte 5 is always 0 in master-controlled
  mode at 400 kHz? A second TLV493D on the guest channel would tell at once. Linux `tlv493d.c`
  (`~/datasheeds/drivers/TLV493D`) checks neither PD nor CH nor FRM: it takes every frame.

- **LTR-507: a frame with "old data" counted as rejected** -- *fixed 2026-09-18 in
  `chips/Ltr507.hpp`.* ALS_PS_STATUS bit 2 clear means the reading was read before (LTR507.md:709),
  not that it is bad; the hardware test saw one such frame a minute fail `errors`. It is
  `Outcome::unchanged()` now, as the TMP117's Data_Ready already was. Host test updated.
- **Identity checked only after the configuration was written** -- *fixed 2026-09-18:*
  `Step::identify()` after the identity reads of 25 Init scripts in 23 descriptions, so a part that
  only shares the address is turned down before anything is written to it. New host test
  `identify_test` holds every one of them (and the eight that had the step) to it. On the bench
  all 51 parts still identify and come up.

### Test bugs, fixed

- `link` judged before the soak failed the CAT24C512: a description with no Init and no cyclic
  read is `starting` until something is asked of it. Judged at the end of the run now.
- `errors` asked for no rejected frame at all, and failed the OPT4048 for one CRC mismatch in
  1300 reads -- a read that landed in the part's register update, which the description is right
  to reject. Up to 1 + 1 % of the samples are in order now; bus errors and re-bring-ups never.
- `gain` failed the TSL2591 once when the room's light changed between the two measurements. It
  measures at the bench's gain before and after now, and starts over if those differ.
- `scan` failed HTU21D, both SHT4x and the IIS2DULPX: they NAK the scan's address-only read and
  answer their drivers. `scan` passes when either the scan or the driver reached the part, and
  says which.

### Checked

- **AN6059 and the MPU-6000/6050 product specification are in `~/datasheeds/i2c` now**
  (`AN6059_IIS2DULPX.md`, `MPU6050.md`, converted 2026-09-18). The IIS2DULPX self-test is the
  note's section 10 to the letter -- Rev 2 waits 100 ms where ST's example code waits 50, clears
  ST[1:0] before the last power-down, and asks for FIFO words tagged as accelerometer data --
  and runs both signs: 302 / 302 / 490 mg positive, 316 / 316 / 504 mg negative, inside 50..700
  and 200..1200. The MPU-6050's +-14 % from factory trim, which was from memory, is the
  specification's (MPU6050.md:377..378 gyroscope, :424..425 accelerometer): 1.5 / 1.2 / 3.9 % and
  6.8 / 12.6 / 0.7 % on the bench. The gyroscope's Y axis is the one to watch.
- The LSM6DSO's numbers are its own data sheet's now (`~/datasheeds/i2c/lsm6dso.md`, added
  2026-09-18): WHO_AM_I 6Ch, 0.061 mg/LSB, self-test 50..1700 mg -- what the first run assumed --
  and the gyroscope's 20..80 dps at 250 dps, which is a check of its own now (`self-test-gyro`).
