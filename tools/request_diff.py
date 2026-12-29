#!/usr/bin/env python3
"""The requests of the ordinary entries, the debug menu and the Labs, build
against build (M4-B1n, docs/b1n-rental-battle.md).

  make check TESTS="GC B1m entries" and TESTS="GC E1 compat hash: every Lab fixture"
  on both builds, each build's output in one file, then
  request_diff.py BASE.log NEW.log [--cube 4] [--debug 26] [--labs 329]

An entry's request (B1M_REQ / B1M_HEX kind=now, ids 101-138) is compared byte by
byte, a Lab's (E1H_LAB) by its hash and by whether it was built. The debug menu
has 22 entries; four of them use the player's party and are taken with two
parties, which makes 26.
Counted apart, never added up:
  tool failure    a line that cannot be read, bytes missing, twice with two values
  not comparable  in one log only, or a Lab whose hash is not the same twice in a run
  different       both whole, and not equal
Exit 0 only when every wanted request was compared and is equal.
"""
import argparse
import re
import sys


def fields(text):
    return dict(re.findall(r'(\w+)=(\S+)', text))


def read(path):
    entries, labs, broken = {}, {}, []
    for number, line in enumerate(open(path, encoding='utf-8', errors='replace'), 1):
        m = re.search(r'(B1M_REQ|B1M_HEX|E1H_LAB) .*', line)
        if not m:
            continue
        f = fields(m.group(0))
        try:
            if m.group(1) == 'E1H_LAB':
                lab, value = int(f['lab']), (f['det'], f['b'], f['h'])
                if labs.setdefault(lab, value) != value:
                    broken.append('lab %d twice, differently' % lab)
            elif f['kind'] == 'now' and 101 <= int(f['id']) <= 138:
                e = entries.setdefault(int(f['id']), {'built': None, 'len': None, 'parts': {}})
                if m.group(1) == 'B1M_REQ':
                    e['built'], e['len'] = int(f['built']), int(f['len'])
                else:
                    e['parts'][int(f['off'])] = bytes.fromhex(f['hex'])
        except (KeyError, ValueError) as error:
            broken.append('line %d: %r' % (number, error))
    out = {}
    for key, e in entries.items():
        data = b''
        for off in sorted(e['parts']):
            if off == len(data):
                data += e['parts'][off]
        if e['len'] is None or len(data) != e['len']:
            broken.append('entry %d: %d of %s bytes' % (key, len(data), e['len']))
        else:
            out[key] = (e['built'], data)
    return out, labs, broken


def compare(name, base, new, want, usable):
    same, different, apart = 0, [], []
    for key in sorted(set(base) | set(new)):
        if key not in base or key not in new or not usable(base[key]) or not usable(new[key]):
            apart.append(key)
        elif base[key] == new[key]:
            same += 1
        else:
            different.append(key)
    print('%s: compared %d of %d, same %d, different %d %s, not comparable %d %s' % (
        name, same + len(different), want, same, len(different), different, len(apart), apart))
    return same == want and not different and not apart


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('base')
    ap.add_argument('new')
    ap.add_argument('--cube', type=int, default=4)
    ap.add_argument('--debug', type=int, default=26)
    ap.add_argument('--labs', type=int, default=329)
    a = ap.parse_args()
    (e0, l0, b0), (e1, l1, b1) = read(a.base), read(a.new)
    for path, broken in ((a.base, b0), (a.new, b1)):
        for text in broken:
            print('tool failure: %s: %s' % (path, text))
    print('tool failures: %d' % len(b0 + b1))
    def part(entries, cube):
        return {k: v for k, v in entries.items() if (k <= 104) == cube}
    ok = compare('Cube Tester', part(e0, True), part(e1, True), a.cube, lambda v: v[0] == 1)
    ok &= compare('debug menu', part(e0, False), part(e1, False), a.debug, lambda v: v[0] == 1)
    ok &= compare('Labs', l0, l1, a.labs, lambda v: v[0] == '1')
    return 0 if ok and not b0 + b1 else 1


if __name__ == '__main__':
    sys.exit(main())
