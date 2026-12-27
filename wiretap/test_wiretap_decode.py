#!/usr/bin/env python3
"""A synthetic capture through wiretap_decode.py: `python3 wiretap/test_wiretap_decode.py`.

Builds TAP| lines the way WireTap.hpp writes them (bits 31..2 cycles since the edge before, bit 1
SCL, bit 0 SDA) at 1 MHz, so one count is one microsecond, and checks what the decoder makes of:
a write of 0x84 0x00 with ACKs and a STOP, a byte the slave NAKs, and a START four bits into a byte.
"""
import pathlib
import subprocess
import sys

DECODER = pathlib.Path(__file__).with_name("wiretap_decode.py")
RATE = 1_000_000


class Wire:
    def __init__(self):
        self.sda, self.scl = 1, 1
        # the first entry: a long silence, both high
        self.words = [(0x3FFFFFFF << 2) | 0b11]

    def _edge(self, sda, scl, dt=5):
        if (sda, scl) == (self.sda, self.scl):
            return
        self.sda, self.scl = sda, scl
        self.words.append((dt << 2) | (scl << 1) | sda)

    def start(self):
        if self.scl == 0:
            self._edge(1, 0)
            self._edge(1, 1)
        self._edge(0, 1)
        self._edge(0, 0)

    def bit(self, b):
        self._edge(b, 0)
        self._edge(b, 1)
        self._edge(b, 0)

    def byte(self, value, ack):
        for i in range(7, -1, -1):
            self.bit((value >> i) & 1)
        self.bit(0 if ack else 1)

    def stop(self):
        self._edge(0, 0)
        self._edge(0, 1)
        self._edge(1, 1)

    def lines(self):
        words = list(self.words)
        while len(words) % 6:           # WireTap dumps whole lines: pad with idle SCL pulses
            self._edge(self.sda, 1 - self.scl, 50)
            words = list(self.words)
        out = [f"TAP| begin {len(words)} edges, {RATE} turns/s"]
        for i in range(0, len(words), 6):
            out.append("TAP| " + " ".join(f"{w:08x}" for w in words[i:i + 6]))
        out.append("TAP| end")
        return "\n".join(out) + "\n"


def decode(text, decoder=DECODER):
    r = subprocess.run([sys.executable, str(decoder)],
                       input=text, capture_output=True, text=True)
    assert r.returncode == 0, r.stderr
    return r.stdout


def main():
    w = Wire()
    w.start()
    w.byte(0x84, ack=True)
    w.byte(0x00, ack=True)
    w.stop()
    w.start()
    w.byte(0x91, ack=False)
    w.stop()
    w.start()
    for b in (1, 0, 1, 0):
        w.bit(b)
    w.start()                          # a START in the middle of a byte
    w.stop()
    text = w.lines()
    out = decode(text)
    events = [" ".join(line.split()[2:])
              for line in out.splitlines() if not line.startswith("#")]
    expected = [
        "START",
        "byte 0x84 ACK",
        "byte 0x00 ACK",
        "STOP",
        "START",
        "byte 0x91 NAK",
        "STOP",
        "START",
        "START (repeated) !! IN THE MIDDLE OF A BYTE (5 bits in)",
        "STOP",
    ]
    failed = events != expected
    if failed:
        print("FAIL: decoded\n  " + "\n  ".join(events) +
              "\nexpected\n  " + "\n  ".join(expected))
    if "!! SDA and SCL changed" in out or "pulse of" in out:
        print("FAIL: a clean capture flagged:\n" + out)
        failed = True
    # A capture other than the clean one must still be flagged.
    glitch = "TAP| begin 6 edges, 1000000 turns/s\nTAP| fffffffb 00000016 00000014 00000002 00000014 00000016\n"
    if "SCL pulse of" not in decode(glitch):
        print("FAIL: a 0-us SCL pulse was not flagged")
        failed = True
    print("FAIL" if failed else "ok: wiretap_decode.py")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
