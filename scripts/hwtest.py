#!/usr/bin/env python3
"""Run the hardware test on the bench and judge it (doc/hwtest.md).

Flashes the hwtest firmware through devcycle.sh (kvasir_bench.py cycle: refused on another session's
board), follows the log of its printer until the firmware says HWTEST|DONE, prints one row per
check and leaves a JSON report in build/hwtest/. Exit code: 0 all passed, 1 a check
failed (or an expected part was skipped), 2 the run never finished.

    scripts/hwtest.py                      # flash + run + judge
    scripts/hwtest.py --no-flash           # judge the run that is on the board now
    scripts/hwtest.py --log some.rttlog    # judge a capture
    scripts/hwtest.py --expect doc/hwtest-expected.txt   # a SKIP of a listed part is a FAIL
    scripts/hwtest.py --self-test          # this script's own checks: no board, no printer

The target's printer stays across a flash, and so does its file, with the run before this one in it,
START to DONE, until the new run's first burst is written. So the lines come from that printer's
history behind the mark kvasir_bench set at the flash (`kvasir_bench.py log --since-mark`), every line
as it arrives. The newest .rttlog is read only when no printer serves the target, or its history no
longer holds the whole run; the printer writes it in ~8 KB bursts, and the firmware repeats its DONE
line every few seconds, which pushes the last one out.
"""

import argparse
import csv
import json
import os
import subprocess
import sys
import time
from datetime import datetime, timezone
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent

# The checks every part gets (src/hwtest/Generic.hpp); anything else is a chip's own test.
GENERIC = {"present", "scan", "link", "identified", "rate", "errors",
           # ... and every part of a shape gets (src/hwtest/Shapes.hpp)
           "ambient", "agree-t", "humidity", "agree-rh", "pressure", "gravity", "rest", "field",
           "lux", "distance", "power"}


def messages(log: Path):
    """The quoted message of every log line: the 8th CSV field (a 9th, the log module, follows
    it in logs written since 2026-09-21)."""
    with log.open(newline="", errors="replace") as f:
        for row in csv.reader(f):
            if len(row) >= 8:
                yield row[7]


# What the firmware has asked somebody at the bench to do, in order (interactive mode).
asks = []


def parse(log: Path):
    """(checks, done, start) of the *last* run in the capture: a START line begins a new one."""
    return parse_messages(messages(log))


def parse_messages(msgs):
    """(checks, done, start) of the *last* run in these log messages: a START line begins a new one."""
    checks, done, start = [], None, None
    asks.clear()
    for msg in msgs:
        if not msg.startswith("HWTEST|"):
            continue
        fields = msg.split("|", 5)
        if fields[1] == "START":
            checks, done, start = [], None, msg
            asks.clear()
        elif fields[1] == "ASK":
            # interactive mode: said in a burst so that it gets out of the printer's buffer
            ask = (fields[2], fields[3], fields[4] if len(fields) > 4 else "")
            if done is None and ask not in asks:
                asks.append(ask)
        elif fields[1] == "DONE":
            if done is None:
                done = msg
        elif len(fields) >= 5 and done is None:
            checks.append(
                {
                    "segment": fields[1],
                    "chip": fields[2],
                    "check": fields[3],
                    "verdict": fields[4],
                    "detail": fields[5] if len(fields) > 5 else "",
                }
            )
    return checks, done, start


def newest_log(log_dir: Path, after: float):
    logs = [p for p in log_dir.glob("*.rttlog") if p.stat().st_mtime >= after]
    return max(logs, key=lambda p: p.stat().st_mtime) if logs else None


def bench_of(build_dir: Path) -> Path:
    """kvasir_bench.py of the SDK this TREE builds with (the KVASIR_ROOT its cache records: the printer comes from
    that checkout's uc_log, and tool and printer speak one protocol only from one checkout), else the sibling's."""
    cache = build_dir / "CMakeCache.txt"
    if cache.is_file():
        for line in cache.read_text(errors="replace").splitlines():
            name, _, value = line.partition("=")
            if name.split(":")[0] == "KVASIR_ROOT" and (Path(value) / "tools" / "kvasir_bench.py").is_file():
                return Path(value) / "tools" / "kvasir_bench.py"
    return BENCH


def run_bench(build_dir: Path, *args: str) -> subprocess.CompletedProcess:
    return subprocess.run([sys.executable, "-B", str(bench_of(build_dir)), *args], capture_output=True, text=True)


def history_since_flash(build_dir: Path, target: str, bench=run_bench):
    """The HWTEST messages the target's printer holds since the last flash through kvasir_bench (its mark), oldest
    first - or None when no printer serves the target, or its history no longer holds every line since then: the
    caller reads the file. Asked first whether a printer serves it: `log` would start one of its own for the call."""
    log_dir = str(build_dir.resolve() / "rtt_log" / target)
    status = bench(build_dir, "printer", "status")
    if status.returncode != 0 or not any(line.split()[-1:] == [log_dir] for line in status.stdout.splitlines()):
        return None
    got = bench(build_dir, "log", str(build_dir), target, "--since-mark", "--grep", r"HWTEST\|", "--last", "10000000",
                "--width", "100000")
    lines = got.stdout.splitlines()
    if got.returncode != 0 or not lines or "no longer held" in lines[-1]:
        return None
    # `<ms> ms <level> [<module>] <file>:<line> <message>`, and kvasir_bench's count as the last line
    return [line[line.index("HWTEST|"):] for line in lines[:-1] if "HWTEST|" in line]


def expected_parts(path: Path):
    """Lines of `<segment> <chip name>`; # starts a comment."""
    parts = set()
    for line in path.read_text().splitlines():
        line = line.split("#", 1)[0].strip()
        if line:
            segment, chip = line.split(None, 1)
            parts.add((segment, chip.strip()))
    return parts


BENCH = REPO.parent / "Kvasir_SDK" / "tools" / "kvasir_bench.py"


def boots(args):
    """A fault that comes with the boot shows in one run or does not: N boots, one row each.

    The firmware judges a boot 10 s after its reset (Runner.hpp BringUp): the scan, the bus
    faults up to then, and which parts are not there. Exit 0 only if every boot passed both bus
    checks and had every expected part."""
    if not args.no_flash:
        env = dict(os.environ, BUILD_DIR=str(args.build_dir))
        if subprocess.run([str(REPO / "devcycle.sh"), args.variant], env=env).returncode != 0:
            print("hwtest: devcycle.sh failed", file=sys.stderr)
            return 2
    want = expected_parts(args.expect) if args.expect else set()
    log_dir = args.build_dir / "rtt_log" / args.variant
    bad = 0
    for n in range(1, args.boots + 1):
        if n > 1 or args.no_flash:
            subprocess.run([sys.executable, str(BENCH), "reset", str(args.build_dir), args.variant],
                           capture_output=True)
        found = subprocess.run(
            [sys.executable, str(BENCH), "wait-for", str(args.build_dir), args.variant,
             r"HWTEST\|U\|i2c\|boot\|", "--timeout", "40"], capture_output=True, text=True)
        # the `present` SKIPs come in the same burst, behind it
        time.sleep(1.5)
        checks, _, _, log = read_run(args.build_dir, args.variant, log_dir, 0)
        row = {c["check"]: c for c in checks if c["chip"] == "i2c"}
        absent = [f'{c["segment"]} {c["chip"]}' for c in checks
                  if c["check"] == "present" and c["verdict"] == "SKIP"]
        missing = [a for a in absent if tuple(
            a.split(None, 1)) in want] if want else absent
        verdicts = {k: row[k]["verdict"]
                    if k in row else "----" for k in ("scan", "boot")}
        ok = found.returncode == 0 and all(
            v == "PASS" for v in verdicts.values()) and not missing
        bad += not ok
        print(f'boot {n:>3}  scan {verdicts["scan"]}  boot {verdicts["boot"]}  '
              f'{"ok  " if ok else "FAIL"}  '
              + (row["boot"]["detail"]
                 if "boot" in row and verdicts["boot"] != "PASS" else "")
              + (row["scan"]["detail"]
                 if "scan" in row and verdicts["scan"] != "PASS" else "")
              + (" not there: " + ", ".join(missing) if missing else ""), flush=True)
    print(f"\n{args.boots - bad} of {args.boots} boots clean")
    return 1 if bad else 0


def read_run(build_dir: Path, target: str, log_dir: Path, after: float, history=history_since_flash):
    """(checks, done, start, where it was read) of the run on the board: from the printer's history since the flash,
    else - when no printer holds that - from the newest .rttlog written since `after`."""
    msgs = history(build_dir, target)
    if msgs is not None:
        return *parse_messages(msgs), f"the history of the printer of {log_dir} since the flash"
    log = newest_log(log_dir, after)
    return (*parse(log), log) if log else ([], None, None, None)


def self_test() -> int:
    """The reading of a run, against a made-up tree and a stand-in kvasir_bench."""
    import tempfile
    bad = []

    def check(name, got, want):
        if got != want:
            bad.append(f"{name}: got {got!r}, wanted {want!r}")

    old_run = ['HWTEST|START|run 1',
               'HWTEST|U|Bme280|present|FAIL|the run BEFORE this flash', 'HWTEST|DONE|1 failed']
    new_run = ['HWTEST|START|run 2', 'HWTEST|U|Bme280|present|PASS|0x76']

    def rttlog(path: Path, msgs):
        with path.open("w", newline="") as f:
            csv.writer(f).writerows(
                [["t", "0", "f.cpp", "1", "fn", "I", "5", m, "hw"] for m in msgs])

    with tempfile.TemporaryDirectory(prefix="hwtest_selftest_") as tmp:
        tree = Path(tmp) / "build"
        log_dir = tree / "rtt_log" / "hwtest_release_log"
        log_dir.mkdir(parents=True)
        # the printer's file as it stands right after a flash: the run before, whole
        rttlog(log_dir / "a.rttlog", old_run)

        calls = []

        def bench(serves=True, lines=(), lost=False, rc=0):
            def run(build_dir, *args):
                calls.append(args)
                if args[:2] == ("printer", "status"):
                    out = f"pid 7  probe usb  up 3 s  {log_dir.resolve()}\n" if serves else "no uc_log_printer is running\n"
                    return subprocess.CompletedProcess(args, 0, out, "")
                out = "".join(
                    f"   12.000 ms I     [hw] Runner.hpp:9 {m}\n" for m in lines)
                out += f"({len(lines)} matching lines from the printer's history, the last {len(lines)} shown"
                return subprocess.CompletedProcess(args, rc, out + (", 3 lines no longer held)\n" if lost else ")\n"), "")
            return run

        def run(target, **kw):
            return read_run(tree, target, tree / "rtt_log" / target, 0,
                            lambda b, t: history_since_flash(b, t, bench(**kw)))

        # the run since the flash, from the history - never the earlier run the file still ends with
        checks, done, start, where = run("hwtest_release_log", lines=new_run)
        check("the run since the flash", (start, done, [c["verdict"] for c in checks]),
              ("HWTEST|START|run 2", None, ["PASS"]))
        check("read from the history", "history" in str(where), True)
        check("asked since the mark",
              ("--since-mark" in calls[-1], calls[-1][0]), (True, "log"))
        checks, done, start, _ = run("hwtest_release_log", lines=())
        check("nothing since the flash yet is no run, not the last one",
              (checks, done, start), ([], None, None))
        checks, done, start, _ = run(
            "hwtest_release_log", lines=new_run + ["HWTEST|DONE|0 failed"])
        check("done", done, "HWTEST|DONE|0 failed")
        # no printer serves it, or its history dropped lines: the file, as it stands
        for name, kw in (("no printer", dict(serves=False)), ("lines dropped", dict(lines=new_run, lost=True)),
                         ("kvasir_bench failed", dict(rc=1))):
            checks, done, start, where = run("hwtest_release_log", **kw)
            check(f"{name}: the file", (done, where),
                  ("HWTEST|DONE|1 failed", log_dir / "a.rttlog"))

    for line in bad:
        print(f"FAILED {line}")
    print(
        f"hwtest.py self-test: {len(bad)} FAILED" if bad else "hwtest.py self-test: ok")
    return 1 if bad else 0


def main():
    if sys.argv[1:] == ["--self-test"]:
        return self_test()
    ap = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--variant", default="hwtest_release_log")
    ap.add_argument("--build-dir", type=Path,
                    default=Path(os.environ.get("BUILD_DIR", REPO / "build")))
    ap.add_argument("--no-flash", action="store_true",
                    help="judge what is running, do not flash")
    ap.add_argument("--log", type=Path,
                    help="judge this capture instead of running anything")
    ap.add_argument("--timeout", type=float, default=400.0,
                    help="seconds to wait for HWTEST|DONE")
    ap.add_argument("--expect", type=Path,
                    help="parts that must not be skipped")
    ap.add_argument("--quiet", action="store_true",
                    help="only failures, skips and the totals")
    ap.add_argument("--boots", type=int, default=0, metavar="N",
                    help="flash once, then reset N times and tabulate what every boot says "
                         "(U i2c scan, U i2c boot, parts not present); no full run")
    args = ap.parse_args()
    if args.boots:
        return boots(args)

    started = time.time()
    if args.log:
        log = args.log
        checks, done, start = parse(log)
    else:
        if not args.no_flash:
            env = dict(os.environ, BUILD_DIR=str(args.build_dir))
            r = subprocess.run(
                [str(REPO / "devcycle.sh"), args.variant], env=env)
            if r.returncode != 0:
                print(
                    "hwtest: devcycle.sh failed (bench in use, or the flash did not take)", file=sys.stderr)
                return 2
        log_dir = args.build_dir / "rtt_log" / args.variant
        log, checks, done, start = None, [], None, None
        deadline = time.time() + args.timeout
        shown = 0
        while time.time() < deadline:
            checks, done, start, log = read_run(args.build_dir, args.variant, log_dir,
                                                0 if args.no_flash else started - 5)
            if log:
                for segment, chip, text in asks[shown:]:
                    print(f"\n>>> {segment} {chip}: {text}", flush=True)
                shown = len(asks)
                if done:
                    break
            time.sleep(1)

    if not log:
        print("hwtest: no .rttlog appeared", file=sys.stderr)
        return 2

    failed = [c for c in checks if c["verdict"] == "FAIL"]
    skipped = [c for c in checks if c["verdict"] == "SKIP"]
    if args.expect:
        want = expected_parts(args.expect)
        for c in skipped:
            # Only the part itself being absent: a check of its own that had nothing to work with
            # (an AS5600 with no magnet, light too dim for a gain test) is a skip all the same.
            if c["check"] == "present" and (c["segment"], c["chip"]) in want:
                failed.append(
                    dict(c, verdict="FAIL", detail="expected on the bench: " + c["detail"]))

    width = max((len(c["chip"]) for c in checks), default=4)
    wcheck = max((len(c["check"]) for c in checks), default=5)
    for c in checks:
        if args.quiet and c["verdict"] == "PASS":
            continue
        print(
            f'{c["segment"]:>2}  {c["chip"]:<{width}}  {c["check"]:<{wcheck}}  {c["verdict"]:<4}  {c["detail"]}')

    # One row per part: how many of its checks passed, and which did not.
    parts = {}
    for c in checks:
        parts.setdefault((c["segment"], c["chip"]), []).append(c)
    print()
    for (segment, chip), cs in parts.items():
        bad = [c["check"] for c in cs if c["verdict"] == "FAIL"]
        if bad:
            state = "FAIL  " + " ".join(bad)
        elif all(c["verdict"] == "SKIP" for c in cs):
            state = "SKIP  not on the bench"
        else:
            own = len(cs) - sum(c["check"] in GENERIC for c in cs)
            state = "ok" + (f"    +{own} of its own" if own else "")
        ok = sum(c["verdict"] == "PASS" for c in cs)
        print(f"{segment:>2}  {chip:<{width}}  {ok:>2}/{len(cs):<2}  {state}")

    passed = sum(c["verdict"] == "PASS" for c in checks)
    print()
    print(f"log:   {log}")
    print(f"start: {start}")
    print(f"done:  {done}")
    print(f"{passed} passed, {len(failed)} failed, {len(skipped)} skipped")

    out = args.build_dir / "hwtest"
    out.mkdir(parents=True, exist_ok=True)
    stamp = datetime.now(timezone.utc).strftime("%Y-%m-%dT%H-%M-%SZ")
    report = out / f"{stamp}.json"
    report.write_text(
        json.dumps({"log": str(log), "start": start, "done": done,
                   "checks": checks, "failed": failed}, indent=1)
    )
    print(f"report: {report}")

    if not done:
        print("hwtest: the firmware never said HWTEST|DONE", file=sys.stderr)
        return 2
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
