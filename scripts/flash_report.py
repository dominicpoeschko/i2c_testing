#!/usr/bin/env python3
"""Where an image's flash goes: `scripts/flash_report.py build/release_log.elf [--top N] [--part NAME]`.

Sums the code and constant symbols of an ELF (llvm-nm -S -C) three ways:

  by part      every symbol whose name mentions a chip description (Chips::Xyz) counts for that
               chip - its Device<> engine instance, its views, its log lines, its tests
  by kind      within the parts: the engine (Device<...> members), the views and pages, the rest;
               outside them: the bus and its scan, drawing and fonts, logging, libc and the
               compiler's arithmetic (soft float, 64-bit division), everything else
  by function  the same member function summed over every part it was instantiated for -
               the candidates for code that need not be a template

Nothing is flashed or built. doc/flash-usage.md holds what it said and what was done about it.
"""
import argparse
import collections
import re
import subprocess
import sys

CHIP = re.compile(r"Chips::(?:\w+Detail::)?(\w+)")


def flash_ranges(elf):
    """The address ranges of the sections that are bytes in the image: allocated and not NOBITS.
    A symbol's letter does not say it - a weak object ('V') is the 48 KB of RTT buffers in RAM
    as readily as a table in flash."""
    out = subprocess.run(["llvm-readelf", "-S", "-W", elf],
                         capture_output=True, text=True, check=True).stdout
    ranges = []
    for line in out.splitlines():
        m = re.match(
            r"\s*\[\s*\d+\]\s+(\S+)\s+(\w+)\s+([0-9a-f]+)\s+[0-9a-f]+\s+([0-9a-f]+)\s+\w+\s+(\w*)", line)
        if m and m.group(2) == "PROGBITS" and "A" in m.group(5):
            start, size = int(m.group(3), 16), int(m.group(4), 16)
            ranges.append((start, start + size, m.group(1)))
    return ranges


def symbols(elf):
    ranges = flash_ranges(elf)
    out = subprocess.run(["llvm-nm", "-S", "-C", "--defined-only", elf], capture_output=True, text=True,
                         check=True).stdout
    seen = set()
    for line in out.splitlines():
        m = re.match(r"([0-9a-f]+) ([0-9a-f]+) (\w) (.*)", line)
        if not m:
            continue
        address, size = int(m.group(1), 16) & ~1, int(m.group(2), 16)
        if not any(lo <= address < hi for lo, hi, _ in ranges):
            continue
        if (address, size) in seen:  # an alias (__aeabi_ddiv and __divdf3) is one piece of flash
            continue
        seen.add((address, size))
        yield size, m.group(4)


def part_of(name):
    # The first chip named is the device the symbol was instantiated for; a Bus<> or a
    # Catalogue<> names dozens and belongs to none.
    if re.search(r"I2C::(Bus|BusScan|Catalogue|BusRates|SwitchStats)<", name) or "BenchApp" in name or "Runner<" in name:
        return None
    m = CHIP.search(name)
    return m.group(1) if m else None


def kind_of(name, part):
    if part:
        if re.search(r"I2C::Device<", name) and "Views" not in name and "HwTest" not in name:
            return "part: engine (Device<>)"
        if "HwTest" in name:
            return "part: hardware test"
        if re.search(r"Views|Pages|draw|PartView|Overview", name):
            return "part: views and pages"
        return "part: description, watchers, log lines"
    table = [
        (r"App::run|BenchApp<.*>::run|Runner<.*>::run",
         "the app's loop (run(), with everything LTO inlined into it)"),
        (r"I2C::(SizedCatalogue|Catalogue)", "the bus scan's catalogue"),
        (r"I2C::(Bus|BusScan|BusRates|SwitchStats|Mux|Scanner)|BenchApp|Runner<|__tuple_impl",
         "bus: turn, health, scan, construction"),
        (r"gfx::|mcufont|Fonts::|font", "drawing and fonts"),
        (r"uc_log|remote_fmt|rtt::|sc::", "logging"),
        (r"^__|^_?mem|^str|aeabi|__divdi|__udiv|__mul|__float|__fix|__add|__sub|^f?log|^pow|^sqrt|^fmod|^exp|^sin|^cos|^atan|^round|^lround|^ceil|^floor|^scalbn|^frexp",
         "libc, libm, compiler arithmetic"),
        (r"ubsan|__sanitizer", "sanitizer runtime"),
        (r"Sercom|I2CBehavior|LineRecovery|Startup|Nvic|Systick|Fault|DMA|Pio|Clocks|Flash|StackProtector",
         "chip layer"),
    ]
    for pat, label in table:
        if re.search(pat, name):
            return label
    return "everything else"


def function_of(name):
    """`Device<...>::turn()` -> `Device::turn`: a member without its template arguments."""
    flat, depth = [], 0
    for c in name:
        if c == "<":
            depth += 1
        elif c == ">":
            depth -= 1
        elif depth == 0:
            flat.append(c)
    return re.sub(r"\(.*", "", "".join(flat)).strip()


def table(title, counter, total, top):
    print(f"\n{title}")
    for key, size in counter.most_common(top):
        print(f"  {size:8d}  {100.0 * size / total:5.1f} %  {key}")


def totals(elf):
    """(image bytes, {kind: bytes}, {function: bytes}, {part: bytes})"""
    kinds, functions, parts = (collections.Counter() for _ in range(3))
    for size, name in symbols(elf):
        part = part_of(name)
        kinds[kind_of(name, part)] += size
        if part:
            parts[part] += size
            functions[function_of(name)] += size
    return sum(hi - lo for lo, hi, _ in flash_ranges(elf)), kinds, functions, parts


def compare(before, after, top):
    """The one number a refactoring stage is judged by, and where it moved."""
    b_image, b_kinds, b_fn, b_parts = totals(before)
    a_image, a_kinds, a_fn, a_parts = totals(after)
    delta = a_image - b_image
    print(f"{before}  {b_image} bytes")
    print(f"{after}  {a_image} bytes")
    print(f"delta {delta:+d} bytes ({100.0 * delta / b_image:+.1f} %)")
    for title, b, a in (("by kind", b_kinds, a_kinds), ("by function", b_fn, a_fn),
                        ("by part", b_parts, a_parts)):
        moved = {k: a.get(k, 0) - b.get(k, 0) for k in set(a) | set(b)}
        moved = {k: d for k, d in moved.items() if d}
        if not moved:
            print(f"\n{title}: unchanged")
            continue
        print(f"\n{title} ({len(moved)} moved)")
        for k, d in sorted(moved.items(), key=lambda kv: abs(kv[1]), reverse=True)[:top]:
            print(
                f"  {d:+9d}  {b.get(k, 0):8d} -> {a.get(k, 0):<8d}  {k[:110]}")
    return 0


def main():
    ap = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("elf")
    ap.add_argument("--top", type=int, default=25)
    ap.add_argument("--part", help="list the largest symbols of one part")
    ap.add_argument("--compare", metavar="OTHER.elf",
                    help="what changed against an earlier image: totals, kinds and functions")
    args = ap.parse_args()

    if args.compare:
        return compare(args.compare, args.elf, args.top)

    by_part, by_kind, by_function, instances = (
        collections.Counter() for _ in range(4))
    total, listed = 0, []
    for size, name in symbols(args.elf):
        total += size
        part = part_of(name)
        by_kind[kind_of(name, part)] += size
        if part:
            by_part[part] += size
            fn = function_of(name)
            by_function[fn] += size
            instances[fn] += 1
            if args.part and part.lower() == args.part.lower():
                listed.append((size, name))
    if not total:
        sys.exit("no sized symbols: stripped image?")

    image = sum(hi - lo for lo, hi, _ in flash_ranges(args.elf))
    print(f"{args.elf}: {image} bytes in the image, {total} of them in sized symbols")
    if args.part:
        for size, name in sorted(listed, reverse=True)[: args.top]:
            print(f"  {size:6d}  {name[:200]}")
        return
    table("by kind", by_kind, total, args.top)
    parts = sum(by_part.values())
    print(
        f"\nby part: {len(by_part)} chips, {parts} bytes, {parts // max(len(by_part), 1)} a chip on average")
    for key, size in by_part.most_common(args.top):
        print(f"  {size:8d}  {100.0 * size / total:5.1f} %  {key}")
    print("\nby function, summed over the parts it is instantiated for (size, instances, mean)")
    for fn, size in by_function.most_common(args.top):
        print(
            f"  {size:8d}  {instances[fn]:4d}  {size // instances[fn]:6d}  {fn[:150]}")


if __name__ == "__main__":
    main()
