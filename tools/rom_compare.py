#!/usr/bin/env python3
"""Compares Frontier release ROMs whose only build-time content is the stamp (M4-B1h).

src/gc_companion_pokemon.c puts __DATE__ " " __TIME__ (sBuildStamp, 20
characters and a NUL) into the ROM, so two builds of the same source differ
there and nowhere else. This tool finds the stamp by its exact form, checks
that there is one and only one, masks those 20 bytes and nothing else, and
compares the rest byte by byte. The NUL is not masked. Any other difference is
an error, with its offsets: it is never assumed to come from the date.

  tools/rom_compare.py A.gba [B.gba] [--symbol 0x085d9988] [--identical]

  one ROM      prints its SHA-256, the stamp, its range and the masked SHA-256
  two ROMs     exit 0 if they are equal outside the stamp
  --symbol     the address of sBuildStamp (arm-none-eabi-nm pokeemerald.elf |
               grep sBuildStamp); the stamp must be there. The address moves
               when the code changes, so take it from the build's own ELF
  --identical  two ROMs built with the same SOURCE_DATE_EPOCH: every byte
"""
import argparse
import hashlib
import re
import sys

STAMP = re.compile(rb"(?:Jan|Feb|Mar|Apr|May|Jun|Jul|Aug|Sep|Oct|Nov|Dec) [ 1-3][0-9] 20[0-9]{2} "
                   rb"[0-2][0-9]:[0-5][0-9]:[0-6][0-9]")
LENGTH, ROM_BASE = 20, 0x08000000


def load(path, symbol):
    data = open(path, "rb").read()
    found = [m.start() for m in STAMP.finditer(data)]
    if len(found) != 1:
        sys.exit("%s: %d build stamps found, expected one (%s)" % (path, len(found), ", ".join(map(hex, found)) or "none"))
    at = found[0]
    if symbol is not None and at != symbol - ROM_BASE:
        sys.exit("%s: the stamp is at 0x%x, sBuildStamp at 0x%x" % (path, at, symbol - ROM_BASE))
    masked = data[:at] + bytes(LENGTH) + data[at + LENGTH:]
    print("%s\n  sha256 %s\n  stamp  \"%s\" at 0x%x-0x%x (%d-%d)\n  masked %s" % (
        path, hashlib.sha256(data).hexdigest(), data[at:at + LENGTH].decode(), at, at + LENGTH - 1, at, at + LENGTH - 1,
        hashlib.sha256(masked).hexdigest()))
    return data, masked


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("rom", nargs="+")
    ap.add_argument("--symbol", type=lambda v: int(v, 16))
    ap.add_argument("--identical", action="store_true")
    a = ap.parse_args()
    if len(a.rom) > 2 or (a.identical and len(a.rom) != 2):
        ap.error("one or two ROMs (two with --identical)")
    roms = [load(p, a.symbol) for p in a.rom]
    if len(roms) == 1:
        return
    x, y = (r[0] for r in roms) if a.identical else (r[1] for r in roms)
    if len(x) != len(y):
        sys.exit("FAIL: the lengths differ (%d, %d)" % (len(x), len(y)))
    diff = [i for i in range(len(x)) if x[i] != y[i]] if x != y else []
    if diff:
        sys.exit("FAIL: %d bytes differ%s, first at %s" % (
            len(diff), "" if a.identical else " outside the stamp", ", ".join(hex(i) for i in diff[:8])))
    print("PASS: %s" % ("every byte is the same" if a.identical else "the same outside the 20 bytes of the stamp"))


if __name__ == "__main__":
    main()
