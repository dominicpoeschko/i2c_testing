#!/usr/bin/env python3
"""Judge the combo's log (src/Combo.hpp): core 1 and the log path, beside what scripts/smoke.py
judges of the bus.

Core 1 numbers every line it writes: a beat every 5 ms from its thread (RTT buffer 2) and a tick
every 3 ms from its TIMER1 alarm (RTT buffer 3). Any number missing between the first and the last
one seen is a line lost on the way (the RTT ring in skip mode, the printer), any number seen twice or
out of order a broken log path. Its summary lines say whether the Seqlock ever handed it a torn
snapshot of core 0's state and whether its CRC ever came out wrong.

    scripts/combo_check.py                            # the newest log of combo_sanitize
    scripts/combo_check.py --log some.rttlog          # a capture
    scripts/combo_check.py --variant combo_release_log

The checks are over the LAST boot in the log (from its `core1 launch` line on). Exit code: 0 all
passed, 1 a check failed, 2 no boot of the combo in the log.
"""

import argparse
import csv
import re
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent

BEAT = re.compile(r"core1 beat (\d+) snap (\d+)$")
TICK = re.compile(r"core1 tick (\d+)$")
SUMMARY = re.compile(r"core1: (\d+) beats, (\d+) ticks, (\d+) crc runs \((\d+) wrong\), snapshots "
                     r"(\d+) read (\d+) busy (\d+) torn (\d+) stale.*stack high-water (\d+) of (\d+)")


def boots_of(log: Path):
    """[[(channel, uc_time ns, level, message)]] per boot.

    Each RTT buffer is cut where its own time goes backwards (a reboot restarts the clock): at a
    reboot the printer may still be draining core 1's rings of the old boot after core 0's first
    line of the new one, so the order lines arrive in does not say which boot they belong to.
    Boot k is then the k-th piece of every buffer; the first boot is the one with the first
    `core1 launch`."""
    pieces = {}
    with log.open(newline="", errors="replace") as f:
        for r in csv.reader(f):
            if len(r) < 8 or r[0] == "recv_time_utc" or r[2] == "uc_log":
                continue
            m = re.match(r"(\d+)", r[6])
            row = (int(r[1]), int(m.group(1)) if m else 0, r[5], r[7])
            runs = pieces.setdefault(row[0], [[]])
            if runs[-1] and row[1] < runs[-1][-1][1]:
                runs.append([])
            runs[-1].append(row)
    # boots are counted on channel 0, where each begins with the firmware's own lines
    launches = [i for i, run in enumerate(pieces.get(0, []))
                if any(msg.startswith("core1 launch") for _, _, _, msg in run)]
    boots = []
    for i in launches:
        rows = [row for runs in pieces.values() if i < len(runs)
                for row in runs[i]]
        rows.sort(key=lambda row: row[1])
        # from the launch line on, as in a single boot
        start = next(k for k, row in enumerate(rows)
                     if row[0] == 0 and row[3].startswith("core1 launch"))
        boots.append(rows[start:])
    return boots


def sequence(numbers):
    """(lost, repeated or backwards) of a run that should count up by one."""
    lost = repeated = 0
    for a, b in zip(numbers, numbers[1:]):
        if b == a + 1:
            continue
        if b > a + 1:
            lost += b - a - 1
        else:
            repeated += 1
    return lost, repeated


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--variant", default="combo_sanitize")
    ap.add_argument("--build-dir", type=Path, default=REPO / "build")
    ap.add_argument("--log", type=Path)
    ap.add_argument("--all-boots", action="store_true",
                    help="judge every boot in the log, not only the last (a USB suite reboots it)")
    args = ap.parse_args()

    log = args.log
    if log is None:
        logs = sorted((args.build_dir / "rtt_log" /
                      args.variant).glob("*.rttlog"))
        if not logs:
            print(f"no log of {args.variant} in {args.build_dir}")
            return 2
        log = logs[-1]
    boots = boots_of(log)
    if not boots:
        print(f"no boot of the combo in {log}")
        return 2
    failed = 0
    for n, rows in enumerate(boots if args.all_boots else boots[-1:], start=1):
        if args.all_boots:
            print(f"--- boot {n} of {len(boots)}")
        failed += judge(rows, log)
    print(f"\nlog: {log}")
    print(f"{'all passed' if failed == 0 else f'{failed} check(s) failed'}")
    return 1 if failed else 0


def judge(rows, log):
    failed = 0

    def check(name, ok, detail):
        nonlocal failed
        failed += not ok
        print(f"{name:<16}{'PASS' if ok else 'FAIL'}  {detail}")

    check("core1-launch", rows[0][3] == "core1 launch: running, SysTick synchronised: true",
          rows[0][3])

    beats = [(int(m[1]), int(m[2]))
             for c, _, _, msg in rows if c == 2 and (m := BEAT.search(msg))]
    ticks = [int(m[1]) for c, _, _, msg in rows if c ==
             3 and (m := TICK.search(msg))]
    seconds = (rows[-1][1] - rows[0][1]) / 1e9

    lost, bad = sequence([n for n, _ in beats])
    check("core1-beats", beats and lost == 0 and bad == 0,
          f"{len(beats)} beats (#{beats[0][0] if beats else '-'}..#{beats[-1][0] if beats else '-'}) "
          f"on RTT buffer 2 in {seconds:.0f} s, {lost} lost, {bad} repeated or out of order")
    lost, bad = sequence(ticks)
    check("core1-ticks", ticks and lost == 0 and bad == 0,
          f"{len(ticks)} alarm ticks (#{ticks[0] if ticks else '-'}..#{ticks[-1] if ticks else '-'}) on "
          f"RTT buffer 3, {lost} lost, {bad} repeated or out of order")
    snaps = [s for _, s in beats]
    check("core0-snapshots", snaps and snaps[-1] > snaps[0] and all(b >= a for a, b in zip(snaps, snaps[1:])),
          f"core 0's snapshot went from #{snaps[0] if snaps else '-'} to #{snaps[-1] if snaps else '-'}"
          f", never backwards")

    summaries = [SUMMARY.search(msg) for c, _, _, msg in rows if c == 2]
    summaries = [m for m in summaries if m]
    if summaries:
        s = summaries[-1]
        crc_bad, torn, busy = int(s[4]), int(s[7]), int(s[6])
        check("core1-work", crc_bad == 0 and torn == 0,
              f"{s[3]} CRC runs, {crc_bad} wrong; snapshots {s[5]} read, {torn} torn, {busy} busy, "
              f"{s[8]} stale; stack high-water {s[9]} of {s[10]} B")
    elif seconds < 2.5:
        print(
            f"{'core1-work':<16}SKIP  the boot lasted {seconds:.1f} s, less than a summary period (2 s)")
    else:
        check("core1-work", False, "no `core1:` summary line")

    # both cores on one time line: core 1's beats land between core 0's lines, not seconds off
    c0 = [u for c, u, _, _ in rows if c == 0]
    c2 = [u for c, u, _, _ in rows if c == 2]
    if c0 and c2:
        spread = abs(c2[-1] - c0[-1]) / 1e9
        check("log-clock", spread < 3.0,
              f"core 0's and core 1's last lines {spread:.3f} s apart on the shared time line "
              f"(each core's SysTick, synchronised at launch)")

    errors = [f"[{c}] {msg}" for c, _, level,
              msg in rows if level in ("error", "crit")]
    check("error-lines", not errors, f"{len(errors)} error line(s)" +
          (": " + " | ".join(errors[:3]) if errors else ""))

    status = log.with_suffix(".status.log")
    if status.exists():
        text = status.read_text(errors="replace").splitlines()
        # after the last flash or, without one, after the session started
        start = max((i for i, line in enumerate(text)
                    if "flashing target" in line), default=0)
        bad_lines = [line for line in text[start:]
                     if "[error]" in line or "[tool error]" in line]
        check("printer", not bad_lines, f"{len(bad_lines)} error(s) in {status.name}" +
              (": " + bad_lines[0][:120] if bad_lines else ""))

    return failed


if __name__ == "__main__":
    sys.exit(main())
