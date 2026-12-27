#!/usr/bin/env python3
"""The engine feature matrix: build, flash and judge every combination, and compare what each
feature costs. `scripts/matrix.py [--set one-off|full] [--masks 0,1,3] [--variant sanitize] [--no-run]
[--repeat N] [--layouts flash,pad64,ram] [--compare]`.

One firmware (src/matrix/main.cpp) built once per combination of the port's engine features:
target matrix_m<mask>_<variant>, bit n of the mask = feature n (src/matrix/Features.hpp) OFF, so
mask 0 is everything on. Which masks: --masks, else --set - one-off (default: everything on, each
switchable feature off alone, everything off; n+2 images) or full (2^n). They go into CMake's
I2C_TESTING_MATRIX_MASKS, all images are built in ONE ninja run (the LTO links in parallel), then
for each mask:

  build     cmake --build <tree> --target matrix_m<mask>_<variant>
  size      llvm-size -A (.text .data .bss) and the bytes of Kvasir::I2C's own symbols, flash and
            RAM apart (mangled names, never demangled: see ../CLAUDE.md "Never let llvm-symbolizer
            demangle")
  run       a printer on the target, flash through it, wait for MATRIX|DONE, read the MATRIX|
            lines, `kvasir_bench.py ub`, stop the printer (skipped with --no-run)

--repeat N runs each image N times: flashed once, then reset N-1 times (no reflash), every run a
row of its own in doc/engine-matrix-runs.csv; the image's row holds the mean of the runs and, for
the cycle columns, their standard deviation (`<col>_sd`) and N. --layouts builds the same code
built differently (CMake I2C_TESTING_MATRIX_LAYOUTS): `flash` as always, else tokens joined by
`_` - `pad<n>` n bytes of code space ahead of the program, `ram` a RAM_ONLY image (no XIP cache at
all) - for kvasir_work plans/engine_followup.

and one row per (mask, variant, layout) into doc/engine-matrix.csv (replacing that key's row, with the
differences to the row it replaces printed), doc/engine-matrix.md regenerated from the csv.
--compare prints, per feature, what switching it off saves: the mean over every pair of rows
that differ in that feature alone, with the 95 % half-width of that mean where the rows have
repeats: a saving smaller than it is marked "not resolved".

Exit 0 all judged combinations passed, 1 a check failed or UB, 2 build/tooling error, 4 refused
(another printer holds the Feather's probe: stop it first, it may be dominic's).
"""
import argparse
import csv
import datetime
import re
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
REPO = HERE.parent
BENCH = REPO.parent / "Kvasir_SDK" / "tools" / "kvasir_bench.py"
FEATURES_HPP = REPO / "src" / "matrix" / "Features.hpp"
CSV = REPO / "doc" / "engine-matrix.csv"
RUNS_CSV = REPO / "doc" / "engine-matrix-runs.csv"
MD = REPO / "doc" / "engine-matrix.md"

ENGINE = "N6Kvasir3I2C"   # Kvasir::I2C in a mangled name
RAM_BASE = 0x20000000

COLUMNS = ["mask", "variant", "layout", "off", "date", "run", "n", "text", "data", "bss", "engine_flash", "engine_ram", "bus_ram",
           "pass", "fail", "skip", "ub", "bus_calls", "bus_min", "bus_mean", "bus_max", "bus_total",
           "drv_mean", "drv_total", "window", "bus_share_ppm",
           "isr_calls", "isr_mean", "isr_total", "isr_share_ppm", "xip_hit", "xip_acc", "xip_miss_ppm"]
# The columns that vary from run to run of one image: their spread is kept with the mean.
SPREAD = ["bus_min", "bus_mean", "isr_calls",
          "isr_mean", "isr_share_ppm", "xip_miss_ppm"]
COLUMNS += [f"{c}_sd" for c in SPREAD]
NUMERIC = [c for c in COLUMNS if c not in (
    "mask", "variant", "layout", "off", "date", "run")]
RUN_COLUMNS = ["run", "rep", "mask", "variant", "layout"] + \
    [c for c in COLUMNS[7:] if not c.endswith("_sd")]
Z95 = 1.96
# One value per run of this script: --compare pairs only rows of the newest run, so a row the
# engine code has changed under since is never compared with a new one.
RUN = datetime.datetime.now().isoformat(timespec="seconds")
# What --compare reports per feature, and in which unit.
COST = [("text", "B flash"), ("data", "B data"), ("bss", "B bss"), ("engine_flash", "B engine flash"),
        ("engine_ram", "B engine RAM"), ("bus_ram", "B RAM of the Bus"), ("bus_min",
                                                                          "cycles idle turn"), ("bus_mean", "cycles mean turn"),
        ("bus_share_ppm", "ppm of the core"),
        ("isr_mean", "cycles an I2C interrupt"), ("isr_share_ppm", "ppm of the core in the I2C interrupt")]


def features():
    """The feature names in bit order, from the enum in Features.hpp."""
    text = FEATURES_HPP.read_text()
    body = re.search(r"enum class Feature[^{]*\{(.*?)\};", text, re.S).group(1)
    return re.findall(r"^\s*(\w+),", body, re.M)


def switchable_bits(names):
    """The bits the engine can switch off so far: the features named in Features.hpp's
    CanSwitchOff (any other bit fails the build)."""
    text = FEATURES_HPP.read_text()
    expr = re.search(r"CanSwitchOff\s*=(.*?);", text, re.S).group(1)
    return [names.index(n) for n in re.findall(r"Feature::(\w+)", expr)]


def mask_set(kind, bits):
    """one-off: everything on, each feature off alone, everything off - n+2 images, which is all
    --compare needs (one pair per feature) and what caught the only real bug so far (a feature
    off alone). full: every combination, 2^n images, for interactions now and then."""
    if kind == "full":
        return sorted({sum(1 << b for i, b in enumerate(bits) if k >> i & 1) for k in range(1 << len(bits))})
    everything = sum(1 << b for b in bits)
    return sorted({0, everything, *(1 << b for b in bits)})


def target_of(mask, layout, variant):
    """CMakeLists.txt's name for the image: matrix_m<mask>[_<layout>]_<variant>, flash unnamed."""
    return f"matrix_m{mask}_{variant}" if layout == "flash" else f"matrix_m{mask}_{layout}_{variant}"


def mean_sd(values):
    n = len(values)
    mean = sum(values) / n
    sd = (sum((v - mean) ** 2 for v in values) /
          (n - 1)) ** 0.5 if n > 1 else 0.0
    return mean, sd


def half_width(sd, n):
    """The 95 % half-width of a mean of n runs (normal approximation: N >= ~8 makes it fair)."""
    return Z95 * sd / n ** 0.5 if n > 1 else float("nan")


def off_names(mask, names):
    return "+".join(n for i, n in enumerate(names) if mask >> i & 1) or "-"


def run(cmd, check=True, **kw):
    return subprocess.run(cmd, text=True, capture_output=True, check=check, **kw)


def bench(*args, check=True):
    return run([sys.executable, "-B", str(BENCH), *args], check=check)


def sizes(elf):
    out = run(["llvm-size", "-A", str(elf)]).stdout
    sec = {}
    for line in out.splitlines():
        parts = line.split()
        if len(parts) == 3 and parts[1].isdigit():
            sec[parts[0]] = int(parts[1])
    flash = ram = 0
    for line in run(["llvm-nm", "-S", "--no-demangle", str(elf)]).stdout.splitlines():
        parts = line.split()
        if len(parts) != 4 or ENGINE not in parts[3]:
            continue
        addr, size = int(parts[0], 16), int(parts[1], 16)
        if addr >= RAM_BASE:
            ram += size
        else:
            flash += size
    return {"text": sec.get(".text", 0) + sec.get(".rodata", 0) + sec.get(".vectors", 0),
            "data": sec.get(".data", 0), "bss": sec.get(".bss", 0),
            "engine_flash": flash, "engine_ram": ram}


KVASIR_DEBUG_PROBE = "a Kvasir probe"


def probe_of(tree):
    """The J-Link the tree flashes through (its CMakeCache's JLINK_PROBE), or None; KVASIR_DEBUG_PROBE for a tree on a
    Kvasir debug probe (its KVASIR_DEBUG_PROBE is set: the J-Link variables mean nothing there)."""
    cache = (Path(tree) / "CMakeCache.txt").read_text()
    if re.search(r"^KVASIR_DEBUG_PROBE:\w+=.", cache, re.M):
        return KVASIR_DEBUG_PROBE
    m = re.search(r"^JLINK_PROBE:\w+=(.*)$", cache, re.M)
    return m.group(1).strip() if m else None


def printers_on(probe):
    """The running printers that hold `probe` - or may: one that names no probe takes the only
    one plugged in. A printer on another probe (defender_display on EDU) or on a network J-Link
    (`--host`) is no obstacle. A Kvasir probe takes several clients and is no J-Link: a tree on one
    is held by nobody here (kvasir_bench refuses where one on USB is taken), and a printer on one
    holds no J-Link."""
    blocking = []
    if probe == KVASIR_DEBUG_PROBE:
        return blocking
    for pid in run(["pgrep", "-f", "[u]c_log_printer"], check=False).stdout.split():
        try:
            args = Path(f"/proc/{pid}/cmdline").read_bytes().split(b"\0")
        except OSError:
            continue
        args = [a.decode(errors="replace") for a in args]
        if "--backend" in args and args[args.index("--backend") + 1:][:1] == ["probe"]:
            continue   # on a Kvasir probe
        if "--host" in args:
            continue   # a network J-Link (water_mix's), never a USB probe
        theirs = args[args.index("--probe") + 1] if "--probe" in args else None
        if probe is None or theirs is None or theirs == probe:
            blocking.append(f"{pid} " + " ".join(args)[:200])
    return blocking


def parse(log):
    """The run columns from one run's MATRIX lines."""
    row = {}
    for line in log.splitlines():
        m = re.search(r"MATRIX\|(\w+)\|(PASS|FAIL|SKIP)\|(.*)", line)
        if m:
            print(f"    {m.group(1):<11} {m.group(2)}  {m.group(3)}")
        m = re.search(r"MATRIX\|cpu\|(\S+)\|calls=(\d+) min=(\d+) mean=(\d+) max=(\d+) total=(\d+) window=(\d+)",
                      line)
        if m:
            calls, mn, mean, mx, total, window = map(int, m.groups()[1:])
            if m.group(1) == "bus.turn":
                row.update(bus_calls=calls, bus_min=mn, bus_mean=mean, bus_max=mx, bus_total=total,
                           window=window, bus_share_ppm=total * 1_000_000 // max(window, 1))
            elif m.group(1) == "i2c1.isr":
                row.update(isr_calls=calls, isr_mean=mean, isr_total=total,
                           isr_share_ppm=total * 1_000_000 // max(window, 1))
            else:
                row.update(drv_mean=mean, drv_total=total)
        m = re.search(r"MATRIX\|xip\|hit=(\d+) acc=(\d+)", line)
        if m:
            hit, acc = map(int, m.groups())
            row.update(xip_hit=hit, xip_acc=acc, xip_miss_ppm=(
                acc - hit) * 1_000_000 // max(acc, 1))
        m = re.search(r"MATRIX\|ram\|bus=(\d+)", line)
        if m:
            row["bus_ram"] = int(m.group(1))
        m = re.search(r"MATRIX\|DONE\|pass=(\d+) fail=(\d+) skip=(\d+)", line)
        if m:
            row.update(zip(("pass", "fail", "skip"), map(int, m.groups())))
    if "pass" not in row:
        raise RuntimeError("the log has no MATRIX|DONE line:\n" + log)
    return row


def judge(tree, target, timeout, repeat):
    """Flash the target through a printer of its own, then run it `repeat` times (a reset before
    every run after the first, never a reflash) and read each run's verdict. Returns the runs'
    column dicts, or raises RuntimeError."""
    started = bench("printer", "start", str(tree), target, check=False)
    if started.returncode != 0:
        raise RuntimeError(f"printer start: {started.stdout}{started.stderr}")
    runs = []
    try:
        for i in range(repeat):
            how = ("flash", "--no-build") if i == 0 else ("reset",)
            moved = bench(*how, str(tree), target, check=False)
            if moved.returncode != 0:
                raise RuntimeError(f"{how[0]}: {moved.stdout}{moved.stderr}")
            done = bench("wait-for", "--timeout", str(timeout),
                         str(tree), target, r"MATRIX\|DONE", check=False)
            if done.returncode != 0:
                raise RuntimeError(
                    f"run {i + 1}: no MATRIX|DONE within {timeout} s:\n{done.stdout}{done.stderr}")
            log = bench("log", "--since-mark", "--grep", "MATRIX",
                        "--width", "600", str(tree), target).stdout
            if repeat > 1:
                print(f"  run {i + 1}/{repeat}")
            row = parse(log)
            if target.endswith("_sanitize"):   # only a sanitize image counts reports
                ub = bench("ub", str(tree), target, check=False)
                if ub.returncode not in (0, 3):
                    raise RuntimeError(f"ub: {ub.stdout}{ub.stderr}")
                row["ub"] = 0 if ub.returncode == 0 else 1
            runs.append(row)
    finally:
        bench("printer", "stop", str(tree), target, check=False)
    return runs


def summarise(runs):
    """One row from the runs: means (rounded), the spread columns' standard deviations, the
    worst verdict."""
    row = {"n": len(runs)}
    for c in NUMERIC:
        vals = [r[c] for r in runs if c in r]
        if not vals or c.endswith("_sd") or c == "n":
            continue
        if c in ("fail", "ub"):
            row[c] = max(vals)
        elif c in ("pass", "skip"):
            row[c] = min(vals)
        else:
            mean, sd = mean_sd(vals)
            row[c] = round(mean)
            if c in SPREAD:
                row[f"{c}_sd"] = round(sd, 1)
    return row


def load():
    if not CSV.exists():
        return {}
    with CSV.open() as f:
        rows = {}
        for r in csv.DictReader(f):
            rows[(r["mask"], r["variant"], r["layout"])] = r
        return rows


def append_runs(runs, key):
    """Every run as a row of its own, kept for later statistics (never rewritten)."""
    new = not RUNS_CSV.exists()
    with RUNS_CSV.open("a", newline="") as f:
        w = csv.DictWriter(f, fieldnames=RUN_COLUMNS, lineterminator="\n")
        if new:
            w.writeheader()
        for i, r in enumerate(runs):
            w.writerow({c: r.get(c, "") for c in RUN_COLUMNS} | dict(zip(("run", "rep", "mask", "variant", "layout"),
                                                                         (RUN, i, *key))))


def save(rows, names):
    ordered = sorted(rows.values(), key=lambda r: (
        r["variant"], r["layout"], int(r["mask"])))
    with CSV.open("w", newline="") as f:
        w = csv.DictWriter(f, fieldnames=COLUMNS, lineterminator="\n")
        w.writeheader()
        for r in ordered:
            w.writerow({c: r.get(c, "") for c in COLUMNS})
    lines = ["# Engine feature matrix", "",
             "Written by `scripts/matrix.py` from `engine-matrix.csv` - do not edit by hand. One row per combination",
             "of the port's engine features (`src/matrix/Features.hpp`; mask bit n = feature n off, 0 = everything",
             "on). Sizes in bytes; `engine` = symbols of `Kvasir::I2C`; cycles of `bus.turn()` per loop turn",
             "(min = a turn with nothing to do) and its share of the core over the ~20 s window, on the Feather's",
             "RP2350 (clk_sys in the MATRIX|start line).", "",
             "`n` = runs of the image (`--repeat`); with n > 1 the cycle figures are means, `±` their standard",
             "deviation. `layout`: flash as always, pad<n> the same code n bytes further on, ram a RAM-only image.",
             "XIP miss = accesses not served by the XIP cache, ppm of all XIP accesses over the window.", "",
             "| mask | variant | layout | off | .text | .data | .bss | engine flash | engine RAM | Bus RAM | pass/fail/skip | UB |"
             " n | turn min | turn mean | turn max | bus ppm | isr mean | XIP miss ppm | date |",
             "|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|"]

    def pm(r, c):
        v, sd = r.get(c, ""), r.get(f"{c}_sd", "")
        return f"{v} ± {sd}" if v != "" and sd not in ("", "0", "0.0") else v
    for r in ordered:
        lines.append(f"| {r['mask']} | {r['variant']} | {r['layout']} | {r['off']} | {r['text']} | {r['data']} | {r['bss']} | "
                     f"{r['engine_flash']} | {r['engine_ram']} | {r.get('bus_ram', '')} | {r.get('pass', '')}/{r.get('fail', '')}/"
                     f"{r.get('skip', '')} | {r.get('ub', '')} | {r.get('n', '') or 1} | {pm(r, 'bus_min')} | "
                     f"{pm(r, 'bus_mean')} | {r.get('bus_max', '')} | {r.get('bus_share_ppm', '')} | {pm(r, 'isr_mean')} | "
                     f"{pm(r, 'xip_miss_ppm')} | {r['date']} |")
    lines += ["", "Feature bits: " +
              ", ".join(f"{i} `{n}`" for i, n in enumerate(names)), ""]
    MD.write_text("\n".join(lines))


def diff(old, new):
    out = []
    for c in NUMERIC:
        a, b = old.get(c, ""), new.get(c, "")
        if a != "" and b != "" and str(a) != str(b):
            out.append(f"{c} {a} -> {b} ({float(b) - float(a):+g})")
    return out


def compare(rows, names):
    """Per feature: the mean saving over every pair of rows that differ in that feature alone,
    among the rows of each (variant, layout)'s newest run. Where the rows have repeats, the mean's
    95 % half-width comes along: each pair's difference has sqrt(hw_on^2 + hw_off^2), the mean of k
    of them sqrt(sum)/k."""
    newest = {}
    for r in rows.values():
        k = (r["variant"], r["layout"])
        newest[k] = max(newest.get(k, ""), r["run"])
    by = {}
    for r in rows.values():
        k = (r["variant"], r["layout"])
        if r["run"] == newest[k]:
            by.setdefault(k, {})[int(r["mask"])] = r
    for (variant, layout), masks in sorted(by.items()):
        print(
            f"## {variant}, {layout}: what switching a feature off saves (mean over pairs that differ in it alone)")
        for bit, name in enumerate(names):
            pairs = [(masks[m], masks[m | 1 << bit])
                     for m in masks if not m >> bit & 1 and m | 1 << bit in masks]
            if not pairs:
                continue
            parts = []
            for col, unit in COST:
                both = [(on, off)
                        for on, off in pairs if on.get(col) and off.get(col)]
                if not both:
                    continue
                delta = sum(float(on[col]) - float(off[col])
                            for on, off in both) / len(both)
                text = f"{delta:+.0f} {unit}"
                if col in SPREAD and all(int(r.get("n") or 1) > 1 and r.get(f"{col}_sd") for p in both for r in p):
                    hw = sum(half_width(float(on[f"{col}_sd"]), int(on["n"])) ** 2
                             + half_width(float(off[f"{col}_sd"]), int(off["n"])) ** 2 for on, off in both) ** 0.5 / len(both)
                    text += f" ±{hw:.0f}" + \
                        (" (not resolved)" if abs(delta) <= hw else "")
                parts.append(text)
            print(f"  {name:<14} ({len(pairs)} pair(s)): " + ", ".join(parts))


def report_spread(target, runs, claim):
    """One image's run-to-run spread, and the runs a claim of +-`claim` cycles would need."""
    for c in ("isr_mean", "bus_mean", "bus_min", "isr_calls", "xip_miss_ppm"):
        vals = [r[c] for r in runs if c in r]
        if len(vals) < 2:
            continue
        mean, sd = mean_sd(vals)
        need = (Z95 * sd / claim) ** 2
        print(f"  {c:<13} mean {mean:10.1f}  sd {sd:7.1f}  min {min(vals)}  max {max(vals)}  "
              f"95% +-{half_width(sd, len(vals)):.1f}  runs for +-{claim:g}: {max(1, int(need + 0.999))}")


def main():
    ap = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--build-dir", default=str(REPO / "build"))
    ap.add_argument("--variant", default="sanitize")
    ap.add_argument(
        "--masks", help="comma-separated, e.g. 0,1,2,3 (default: the tree's I2C_TESTING_MATRIX_MASKS)")
    ap.add_argument("--no-run", action="store_true",
                    help="build and size only, keep the rows' run columns")
    ap.add_argument("--set", choices=["one-off", "full"], default="one-off",
                    help="which combinations without --masks: one-off (default, n+2) or full (2^n)")
    ap.add_argument("--timeout", type=int, default=60)
    ap.add_argument("--repeat", type=int, default=1,
                    help="runs per image: flashed once, reset before each further run")
    ap.add_argument("--layouts", default="flash",
                    help="comma-separated: flash, or tokens pad<bytes>/ram joined by _ (default flash)")
    ap.add_argument("--claim", type=float, default=20,
                    help="cycles: with --repeat, print how many runs a +-claim needs (default 20)")
    ap.add_argument("--compare", action="store_true",
                    help="only print the per-feature comparison of the csv")
    args = ap.parse_args()
    names = features()
    rows = load()
    if args.compare:
        compare(rows, names)
        return 0
    tree = Path(args.build_dir).resolve()
    if args.masks:
        masks = [int(m, 0) for m in args.masks.split(",")]
    else:
        masks = mask_set(args.set, switchable_bits(names))
    layouts = args.layouts.split(",")
    r = run(
        ["cmake", f"-DI2C_TESTING_MATRIX_MASKS={';'.join(map(str, masks))}",
         f"-DI2C_TESTING_MATRIX_LAYOUTS={';'.join(layouts)}", str(tree)], check=False)
    if r.returncode != 0:
        print(r.stdout + r.stderr)
        return 2
    # Every image in one ninja run: the LTO links are single-threaded, so they go side by side
    # (32 images: ~35 min one after the other); the board then takes them one at a time.
    images = [(m, lay) for lay in layouts for m in masks]
    targets = [target_of(m, lay, args.variant) for m, lay in images]
    print(
        f"building {len(targets)} image(s): masks {','.join(map(str, masks))}")
    b = run(["cmake", "--build", str(tree), "--target", *targets], check=False)
    if b.returncode != 0:
        print(b.stdout[-4000:] + b.stderr[-2000:])
        return 2
    if not args.no_run:
        blocking = printers_on(probe_of(tree))
        if blocking:
            print(
                "refused: a printer holds this tree's probe (it may be dominic's):\n" + "\n".join(blocking))
            return 4
    worst = 0
    for mask, layout in images:
        target = target_of(mask, layout, args.variant)
        key = (str(mask), args.variant, layout)
        print(f"== {target} (off: {off_names(mask, names)})")
        row = {"mask": str(mask), "variant": args.variant, "layout": layout, "off": off_names(mask, names),
               "date": datetime.date.today().isoformat(), "run": RUN, **sizes(tree / f"{target}.elf")}
        old = rows.get(key, {})
        if args.no_run:
            # the measured columns are that run's
            row["run"] = old.get("run", "")
            row.update({c: old[c]
                       for c in NUMERIC if c not in row and c in old})
        else:
            try:
                runs = judge(tree, target, args.timeout, args.repeat)
            except RuntimeError as e:
                print(f"  {e}")
                save(rows, names)
                return 2
            append_runs(runs, key)
            row.update(summarise(runs))
            if len(runs) > 1:
                report_spread(target, runs, args.claim)
            if row["fail"] or row.get("ub"):
                worst = 1
        print(f"  .text {row['text']} .data {row['data']} .bss {row['bss']}, engine {row['engine_flash']} B flash "
              f"{row['engine_ram']} B RAM" + (f"; {row['pass']}/{row['fail']}/{row['skip']}, UB {row['ub']}, turn "
                                              f"{row['bus_min']}/{row['bus_mean']}/{row['bus_max']} cycles"
                                              if row.get("pass", "") != "" else ""))
        if old:
            changes = diff(old, row)
            print("  vs the csv: " + ("; ".join(changes)
                  if changes else "unchanged"))
        rows[key] = {k: str(v) for k, v in row.items()}
    save(rows, names)
    print(f"wrote {CSV.relative_to(REPO)} and {MD.relative_to(REPO)}")
    return worst


if __name__ == "__main__":
    sys.exit(main())
