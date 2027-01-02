#!/usr/bin/env python3
"""The request bytes of the rental battles in a Dolphin log (M4-B1n, M4-B1p).

The GameCube writes a request's bytes to its log only for a fixed seed, which a
rental battle does not have. It does write the request's length and CRC-32 (the
PH3 MODE line, from the GBA) and the seed. This tool takes the requests that the
Frontier test built (tools/rental-check.sh LOG REQUESTS), puts in the four
values that belong to the one battle and are in the log too (battle id,
environment, trainer and trainer class), and keeps the one whose length and
CRC-32 are the ones the GBA announced: those are the bytes that were sent. It
then writes the log with the PH9 REQ lines in their place, for battle-replay and
tools/dolphin_verify.py. A battle that no request fits is a failure.

  rental_log.py REQUESTS IN.log OUT.log
"""
import re
import struct
import sys
import zlib

MARK = 'OSREPORT]: '


def fields(text):
    return dict(re.findall(r'(\w+)=(\S+)', text))


def main():
    if len(sys.argv) != 4:
        print(__doc__)
        return 2
    requests = {}
    for line in open(sys.argv[1], encoding='ascii'):
        name, data = line.split()
        requests[name] = bytes.fromhex(data)
    mode, found, failed, battles = None, 0, 0, 0
    with open(sys.argv[2], encoding='utf-8', errors='replace') as src, open(sys.argv[3], 'w', encoding='utf-8') as out:
        for raw in src:
            out.write(raw)
            at = raw.find(MARK)
            if at < 0:
                continue
            head, line = raw[:at + len(MARK)], raw[at + len(MARK):].rstrip()
            m = re.match(r'PH3 MODE id=\d+ v\d+ app=[0-9a-f]+ v(\d+) request=(\d+) crc=([0-9a-f]+)', line)
            if m:
                mode = (int(m.group(1)), int(m.group(2)), int(m.group(3), 16))
            if not line.startswith('PH3 REQUEST format='):
                continue
            f = fields(line)
            if int(f['rules'], 16) & 0x80:  # fixed seed: the GameCube writes the bytes itself
                continue
            battles += 1
            hits = []
            for name, data in requests.items():
                if mode is None or len(data) != mode[1] or data[0] != mode[0]:
                    continue
                d = bytearray(data)
                struct.pack_into('<H', d, 8, int(f['trainer']))
                d[10] = int(f['class'])
                struct.pack_into('<I', d, 16, int(f['battle'], 16))
                d[20] = int(f['env']) & 0xff
                if zlib.crc32(d) & 0xffffffff == mode[2]:
                    hits.append((name, bytes(d)))
            if len(hits) != 1:
                failed += 1
                print('battle %s: %d requests fit MODE %s FAIL' % (f['battle'], len(hits), mode))
                continue
            found += 1
            name, data = hits[0]
            print('battle %s: %s request %s (picks %s, team %s), %d bytes, CRC %08x' % (
                f['battle'], 'Double' if name[0] == '2' else 'Single', name, '-'.join(name[2:]), 'ABC'[int(name[1])], len(data), mode[2]))
            for o in range(0, len(data), 32):
                out.write('%sPH9 REQ %04x %s\n' % (head, o, data[o:o + 32].hex()))
    print('rental battles %d, bytes found %d, failed %d' % (battles, found, failed))
    return 1 if failed or not found else 0


if __name__ == '__main__':
    sys.exit(main())
