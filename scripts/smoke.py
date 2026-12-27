#!/usr/bin/env python3
"""Smoke test of the bench firmware itself (src/main.cpp), where scripts/hwtest.py judges the drivers.

Flashes a variant through devcycle.sh (kvasir_bench.py cycle, through its printer), lets it run, and
judges what its own log says: every part up, no bus fault after the boot beyond what the SAM-M8Q
causes (BUS_INCIDENTS_PER_MIN, each one recovered), the GNSS stream with at most GNSS_BAD_FRACTION
bad frames, the clock valid, no error line, no sanitizer report. Exit code: 0 all passed, 1 a check failed,
2 the firmware never got as far as a `bus:` line.

    scripts/smoke.py                          # sanitize, 75 s
    scripts/smoke.py --seconds 300            # a longer soak
    scripts/smoke.py --no-flash               # judge what runs now, from its last reset on
    scripts/smoke.py --log some.rttlog        # judge a capture (its last boot)

The board is the build tree's: `just board=itsybitsy smoke` passes BUILD_DIR. A part that the
build's part list (src/benches/) leaves out is skipped, not failed.

The checks are over the LAST boot in the log (a `Reset cause` line begins one).
"""

import argparse
import csv
import os
import re
import subprocess
import sys
import time
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent
BENCH = REPO.parent / "Kvasir_SDK" / "tools" / "kvasir_bench.py"

# The boot's own fault (a stuck SDA ~15 ms after the scan, one recovery) is judged apart from
# what comes after it: faults counted once the bring-up is over are the ones that matter in use.
SETTLED_NS = 10_000_000_000

FAULTS = re.compile(
    r"i2c\d+ faults since boot: (\d+) timeout\(s\), (\d+) SDA low after an abort, (\d+) SDA stuck "
    r"while idle, (\d+) recovery sequence\(s\), (\d+) request\(s\) drained, (\d+) disable "
    r"wait\(s\) run out, (\d+) spurious")
BUS = re.compile(r"bus: (\d+) of (\d+) parts up.*up per segment (.*?);")
# What the SAM-M8Q does to a healthy bus, tolerated rather than failed (dominic, 2026-09-30;
# doc/hwtest-findings.md, the NAV-PVT entry): the receiver now and then holds SDA after the NAK
# at the end of its stream read (a timeout of the next transaction, one recovery that frees the
# line) and puts frames with a bad checksum on the wire, which the framer rejects. Measured at
# 400 kHz with a 3D fix: 3..7 stuck SDA and 28..90 bad frames per 10 min (up to 18 % of them).
# A recovery that does NOT free the line, a disable wait that runs out, a forced STOP, a part
# going down, an oversize frame or a CFG NAK still fail at once.
# timeouts / recoveries after the boot, each one freed the line
BUS_INCIDENTS_PER_MIN = 1.2
# allowed in any run, however short (smoke's default is 75 s)
BUS_INCIDENTS_MIN = 2
GNSS_BAD_FRACTION = 0.20       # bad checksums per NAV-PVT frame

GNSS = re.compile(r"SAM-M8Q: fix (\w+).*?(\d+) satellite.*?(\d+) frame\(s\), (\d+) NAV-PVT, "
                  r"(\d+) bad checksum\(s\), (\d+) oversize, CFG ACK (\d+) NAK (\d+)")


def last_boot(log: Path):
    """[(uc_time ns, level, message)] of the last boot in the capture."""
    rows = []
    with log.open(newline="", errors="replace") as f:
        for r in csv.reader(f):
            if len(r) < 8 or r[0] == "recv_time_utc":
                continue
            m = re.match(r"(\d+)", r[6])
            row = (int(m.group(1)) if m else 0, r[5], r[7])
            if r[7].startswith("Reset cause"):
                rows = rows[-1:] if rows and rows[-1][2].startswith(
                    "i2c_testing(") else []
            rows.append(row)
    return rows


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--variant", default="sanitize")
    ap.add_argument("--seconds", type=float, default=75.0,
                    help="how long it runs before the verdict")
    ap.add_argument("--build-dir", type=Path,
                    default=Path(os.environ.get("BUILD_DIR", REPO / "build")))
    ap.add_argument("--no-flash", action="store_true")
    ap.add_argument("--log", type=Path)
    args = ap.parse_args()

    started = time.time()
    if args.log:
        log = args.log
    else:
        if not args.no_flash:
            env = dict(os.environ, BUILD_DIR=str(args.build_dir))
            if subprocess.run([str(REPO / "devcycle.sh"), args.variant], env=env).returncode != 0:
                print("smoke: devcycle.sh failed (bench in use, or the flash did not take)",
                      file=sys.stderr)
                return 2
            time.sleep(args.seconds)
        logs = sorted((args.build_dir / "rtt_log" / args.variant).glob("*.rttlog"),
                      key=lambda p: p.stat().st_mtime)
        if not logs or (not args.no_flash and logs[-1].stat().st_mtime < started - 5):
            print("smoke: no .rttlog appeared", file=sys.stderr)
            return 2
        log = logs[-1]

    rows = last_boot(log)
    results = []

    def check(name, ok, detail):
        results.append((name, ok, detail))

    bus = [(t, BUS.search(m)) for t, _, m in rows if m.startswith("bus: ")]
    bus = [(t, m) for t, m in bus if m]
    if not bus:
        print(f"smoke: no `bus:` line in {log}", file=sys.stderr)
        return 2
    t_end, last = bus[-1]
    check("parts-up", last.group(1) == last.group(2),
          f"{last.group(1)} of {last.group(2)} after {t_end / 1e9:.0f} s; per segment {last.group(3)}")
    dips = [(t, m.group(1))
            for t, m in bus if t > SETTLED_NS and m.group(1) != m.group(2)]
    check("parts-stay-up", not dips,
          f"{len(dips)} of {len(bus)} `bus:` lines after the bring-up had a part down"
          + (f" (first: {dips[0][1]} up at {dips[0][0] / 1e9:.0f} s)" if dips else ""))

    faults = [(t, tuple(map(int, m.groups())))
              for t, _, msg in rows if (m := FAULTS.search(msg))]
    names = ("timeout", "SDA low after abort", "stuck SDA",
             "recovery", "drained", "wait run out")
    boot = max((f for t, f in faults if t <= SETTLED_NS), default=(0,) * 7)
    final = faults[-1][1] if faults else (0,) * 7

    def told(f): return ", ".join(
        f"{n} {k}" for n, k in zip(f[:6], names) if n) or "none"
    check("bus-boot", not any(boot[:6]),
          f"in the first {SETTLED_NS // 10**9} s: {told(boot)}")
    later = tuple(a - b for a, b in zip(final, boot))
    # Tolerated: incidents the recovery cleared, up to a rate (BUS_INCIDENTS_PER_MIN). A recovery
    # that left SDA low, or a disable wait run out, is a different fault and fails at once.
    minutes = max(0.0, (rows[-1][0] - SETTLED_NS) / 60e9) if rows else 0.0
    allowed = max(BUS_INCIDENTS_MIN, int(
        BUS_INCIDENTS_PER_MIN * minutes + 0.5))
    incidents = max(later[0], later[3])
    unfreed = [m for t, _, m in rows if t > SETTLED_NS and re.search(
        r"recovery #\d+ complete -- SDA LOW", m)]
    check("bus-after", incidents <= allowed and not unfreed and later[5] == 0,
          f"after that: {told(later)}; {incidents} incident(s), up to {allowed} tolerated in "
          f"{minutes:.1f} min" +
          (f"; {len(unfreed)} recovery(ies) left SDA LOW" if unfreed else "")
          + f"; {final[6]} spurious interrupt(s) in all")
    forced = [m for _, _, m in rows if "forced STOP" in m and not m.rstrip(
    ).endswith("0 forced STOP(s) so far")]
    check("forced-stop", not forced,
          f"{len(forced)} recovery line(s) with a forced STOP")

    # A part the build's part list (src/benches/) leaves out has no line at all, not even the
    # health line every part on the list gets each 30 s: its check is skipped, not failed.
    def listed(chip):
        return any(m.startswith(chip) or f" {chip} " in m for _, _, m in rows)

    gnss = [m for _, _, msg in rows if (m := GNSS.search(msg))]
    if not listed("SAM-M8Q"):
        results.append(("gnss-stream", None, "no SAM-M8Q on this part list"))
    elif gnss:
        g = gnss[-1]
        pvt, bad = int(g.group(4)), int(g.group(5))
        fraction = bad / pvt if pvt else 1.0
        check("gnss-stream", pvt > 0 and fraction <= GNSS_BAD_FRACTION and g.group(6) == "0" and g.group(8) == "0",
              f"{g.group(3)} frame(s), {pvt} NAV-PVT, {bad} bad checksum(s) ({100 * fraction:.0f} %, "
              f"up to {100 * GNSS_BAD_FRACTION:.0f} % tolerated), {g.group(6)} oversize, CFG NAK {g.group(8)}; "
              f"fix {g.group(1)}, {g.group(2)} satellite(s)")
    else:
        check("gnss-stream", False, "no SAM-M8Q line")

    rtc = [m for _, _, m in rows if m.startswith("RV-8803: 20")]
    if not listed("RV-8803"):
        results.append(("rtc-valid", None, "no RV-8803 on this part list"))
    else:
        check("rtc-valid", bool(rtc)
              and "time valid" in rtc[-1], rtc[-1] if rtc else "no RV-8803 time line")

    resets = [m for _, _, m in rows if "general call" in m and "TLV493D" in m]
    check("tlv493d-resets", len(resets) <= 1,
          f"{len(resets)} general-call reset(s) of the TLV493D")

    errors = [(t, m) for t, lvl, m in rows if lvl in (
        "error", "critical") and t > SETTLED_NS]
    check("error-lines", not errors,
          f"{len(errors)} error line(s) after the bring-up" + (f", first: {errors[0][1][:120]}" if errors else ""))

    if not args.log:
        ub = subprocess.run([sys.executable, str(BENCH), "ub", str(args.build_dir), args.variant],
                            capture_output=True, text=True)
        text = (ub.stdout + ub.stderr).strip().splitlines()
        check("sanitizer", ub.returncode == 0,
              text[-1] if text else f"exit {ub.returncode}")

    width = max(len(n) for n, _, _ in results)
    for name, ok, detail in results:
        print(
            f'{name:<{width}}  {"SKIP" if ok is None else "PASS" if ok else "FAIL"}  {detail}')
    failed = [n for n, ok, _ in results if ok is False]
    skipped = [n for n, ok, _ in results if ok is None]
    board = next((m for _, _, m in rows if m.startswith("board ")), "board ?")
    print(f"\n{board}\nlog: {log}\n{len(results) - len(failed) - len(skipped)} passed, "
          f"{len(failed)} failed, {len(skipped)} skipped")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
