#!/usr/bin/env python3
"""Decode the `TAP|` lines of WireTap.hpp (from `kvasir_bench.py log ...`) as I2C.

    kvasir_bench.py log <build> <target> --since-mark --width 200 | wiretap/wiretap_decode.py

Prints one line per start, byte and stop with the time in microseconds, and flags what should not
be there: a start or stop in the middle of a byte, and pulses shorter than --glitch microseconds.
"""
import re
import sys
import argparse

ap = argparse.ArgumentParser()
ap.add_argument("--glitch", type=float, default=0.6,
                help="flag SCL/SDA pulses shorter than this (us)")
ap.add_argument("--raw", action="store_true", help="also print every edge")
args = ap.parse_args()

rate = None
edges = []
for line in sys.stdin:
    m = re.search(r"TAP\| begin (\d+) edges, (\d+) turns/s", line)
    if m:
        rate = int(m.group(2))
        edges = []
        continue
    m = re.search(r"TAP\| ((?:[0-9a-f]{8} ?){6})", line)
    if m and rate:
        for w in m.group(1).split():
            v = int(w, 16)
            edges.append((v >> 2, v & 1, (v >> 1) & 1))
if not rate or not edges:
    sys.exit("no TAP| block found")

t = 0.0
us = 1e6 / rate
sda, scl = edges[0][1], edges[0][2]
bits = []
inframe = False
out = []


def flush_byte(tnow):
    global bits
    if len(bits) >= 9:
        val = 0
        for b in bits[:8]:
            val = (val << 1) | b
        out.append(
            f"{tnow:12.1f} us  byte 0x{val:02x} {'ACK' if bits[8] == 0 else 'NAK'}")
        bits = bits[9:]


prev_t = {0: 0.0, 1: 0.0}
print(f"# {len(edges)} edges, {rate} turns/s = {us*1000:.0f} ns a turn")
first = True
for dt, nsda, nscl in edges:
    t += dt * us
    if first:
        first = False
        sda, scl = nsda, nscl
        t = 0.0
        continue
    if args.raw:
        out.append(f"{t:12.1f} us  edge SDA={nsda} SCL={nscl}")
    if nsda != sda and nscl != scl:
        out.append(
            f"{t:12.1f} us  !! SDA and SCL changed in the same sample (SDA {sda}->{nsda}, SCL {scl}->{nscl})")
    if nscl != scl:
        width = t - prev_t[1]
        if width < args.glitch:
            out.append(f"{t:12.1f} us  !! SCL pulse of {width:.2f} us")
        prev_t[1] = t
        if nscl == 1 and inframe:
            bits.append(nsda)
            if len(bits) == 9:
                flush_byte(t)
    if nsda != sda:
        width = t - prev_t[0]
        if width < args.glitch:
            out.append(f"{t:12.1f} us  !! SDA pulse of {width:.2f} us")
        prev_t[0] = t
        if scl == 1 and nscl == 1:
            if nsda == 0:
                mid = f"  !! IN THE MIDDLE OF A BYTE ({len(bits)} bits in)" if inframe and len(
                    bits) not in (0, 1) else ""
                out.append(
                    f"{t:12.1f} us  START{' (repeated)' if inframe else ''}{mid}")
                inframe = True
                bits = []
            else:
                mid = f"  !! IN THE MIDDLE OF A BYTE ({len(bits)} bits in)" if inframe and len(
                    bits) not in (0, 1) else ""
                out.append(f"{t:12.1f} us  STOP{mid}")
                inframe = False
                bits = []
    sda, scl = nsda, nscl
print("\n".join(out))
