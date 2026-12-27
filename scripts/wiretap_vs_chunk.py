#!/usr/bin/env python3
"""wiretap_vs_chunk.py <rttlog>: the last long read from the SAM-M8Q (0x42) on the wire (TAP| lines,
cmake -DI2C_TESTING_WIRETAP=ON) against GnssWatch's dump of what the controller made of it. Run from the repo root."""
import csv
import re
import subprocess
import sys
log = sys.argv[1]
tap, lost = [], {}
for r in csv.reader(open(log, newline='', errors='replace')):
    if len(r) < 8:
        continue
    m = r[7]
    if m.startswith('TAP|'):
        tap.append(f"{r[6]} info x TAP|{m[4:]}" if False else m)
    k = re.match(r'SAM-M8Q lost \+(\d+): (.*)', m)
    if k:
        lost[int(k.group(1))] = [int(x, 16) for x in k.group(2).split()]
got = [x for off in sorted(lost) for x in lost[off]]
dec = subprocess.run([sys.executable, 'wiretap/wiretap_decode.py'], input='\n'.join(tap) + '\n',
                     capture_output=True, text=True).stdout.splitlines()
# transactions
txs, cur = [], None
for l in dec:
    if 'START' in l and 'repeated' not in l:
        cur = {'t': l.split()[0], 'bytes': [], 'flags': []}
        txs.append(cur)
    if cur is None:
        continue
    if 'repeated' in l:
        cur['bytes'].append('Sr')
    m = re.search(r'byte 0x(..) (\w+)', l)
    if m:
        cur['bytes'].append((int(m.group(1), 16), m.group(2), l.split()[0]))
    if '!!' in l:
        cur['flags'].append(l.strip())
print(len(dec), 'decoded lines,', len(txs),
      'transactions,', len(got), 'dumped bytes')
reads = [t for t in txs if any(isinstance(
    b, tuple) and b[0] == 0x85 for b in t['bytes'][:4]) and len(t['bytes']) > 60]
if not reads:
    print('no long read of 0x42 in the capture')
    sys.exit(1)
t = reads[-1]
i = next(k for k, b in enumerate(t['bytes'])
         if isinstance(b, tuple) and b[0] == 0x85)
wire = [b for b in t['bytes'][i + 1:] if isinstance(b, tuple)]
print('read at', t['t'], 'us:', len(wire),
      'bytes on the wire; flags in it:', len(t['flags']))
n = min(len(wire), len(got))
diff = [(k, wire[k][0], got[k], wire[k][2])
        for k in range(n) if wire[k][0] != got[k]]
print('wire vs controller: %d differ of %d' % (len(diff), n))
for k, w, g, at in diff:
    print('  offset %d: wire %02x, controller %02x (at %s us)' % (k, w, g, at))


def ck(b):
    a = c = 0
    for x in b:
        a = (a + x) & 255
        c = (c + a) & 255
    return a, c


wb = [b[0] for b in wire][:100]
if len(wb) == 100:
    print('checksum of the wire bytes: calc %02x %02x, in frame %02x %02x' %
          (*ck(wb[2:-2]), wb[-2], wb[-1]))
for f in t['flags'][:12]:
    print('  ', f)
