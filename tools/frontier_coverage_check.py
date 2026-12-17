#!/usr/bin/env python3
"""Checks that a Frontier coverage run covered every set once (M4-B1d-0a).

The Frontier coverage tests split the 2,040 Battle Frontier sets into 17
chunks of 120 (one test each), and every chunk prints one summary line. A
chunk that did not run, ran twice or stopped early would still leave the
other chunks' totals looking plausible; this check refuses such a log.

  tools/frontier_coverage_check.py LOG [--tag TAG[:FIELD]=B/I/SI/SA ...]

Tags understood (each optional, each checked when present or required):
  COVER22 chunk=N sets=120 built=B items=I strictItems=SI strictAll=SA ...
  COVER23 chunk=N sets=120 v22=B/I/SI/SA v23=B/I/SI/SA ...
  COVER23E1 chunk=N sets=120 v23e1=B/I/SI/SA ...  (M4-B1d-0c: V23 at exporter generation 2;
            COVER23's v23 is then generation 1)
  SBDB_CHUNK chunk=N sets=120 built=B items=I strictItems=SI strictAll=SA ...
  SBDB set=K ...   (gc_strict_blockers_dump.c: one line per set)
For each chunk tag: chunks 0..16 each exactly once, sets=120 each, and the
totals equal the --expect value when one is given. SBDB set lines: sets
0..2039 each exactly once.

  --expect COVER23:v23=1996/1195/1195/133 --expect SBDB_CHUNK=1996/1195/1195/133
  --require COVER23 (the tag must be in the log)
Exits 1 on any gap, duplicate, short chunk or total that differs.
"""
import argparse
import re
import sys

CHUNKS, PER_CHUNK = 17, 120
SETS = CHUNKS * PER_CHUNK  # 2,040


def counts(f, tag, field):
    """(built, items, strictItems, strictAll) of one chunk line."""
    if tag == 'COVER23':
        return tuple(int(x) for x in f[field or 'v23'].split('/'))
    if tag == 'COVER23E1':
        return tuple(int(x) for x in f['v23e1'].split('/'))
    return tuple(int(f[k]) for k in ('built', 'items', 'strictItems', 'strictAll'))


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('log')
    ap.add_argument('--expect', action='append', default=[], help='TAG[:FIELD]=B/I/SI/SA')
    ap.add_argument('--require', action='append', default=[], help='a tag that must be present')
    a = ap.parse_args()
    lines = [l.rstrip('\r\n') for l in open(a.log, encoding='utf-8', errors='replace')]
    problems = []
    expects = {}
    for e in a.expect:
        key, value = e.split('=', 1)
        tag, _, field = key.partition(':')
        expects[(tag, field)] = tuple(int(x) for x in value.split('/'))
    chunk_lines = {}
    sets_seen = {}
    for number, line in enumerate(lines, 1):
        at = line.find('OSREPORT]: ')  # also accept lines with a logger prefix
        body = line[at + 11:] if at >= 0 else line
        m = re.match(r'(COVER22|COVER23E1|COVER23|SBDB_CHUNK) (chunk=.*)$', body)
        if m:
            chunk_lines.setdefault(m.group(1), []).append((number, dict(re.findall(r'(\w+)=(\S+)', m.group(2)))))
            continue
        m = re.match(r'SBDB set=(\d+) ', body)
        if m:
            sets_seen.setdefault(int(m.group(1)), []).append(number)
    for tag in a.require:
        if tag not in chunk_lines and not (tag == 'SBDB' and sets_seen):
            problems.append('%s: no line in the log' % tag)
    for tag, rows in sorted(chunk_lines.items()):
        by_chunk = {}
        for number, f in rows:
            by_chunk.setdefault(int(f['chunk']), []).append((number, f))
        missing = [c for c in range(CHUNKS) if c not in by_chunk]
        extra = sorted(c for c in by_chunk if not 0 <= c < CHUNKS)
        dup = sorted(c for c, v in by_chunk.items() if len(v) > 1)
        short = sorted(c for c, v in by_chunk.items() if any(int(f['sets']) != PER_CHUNK for _, f in v))
        if missing: problems.append('%s: chunks missing %s' % (tag, missing))
        if extra: problems.append('%s: unknown chunks %s' % (tag, extra))
        if dup: problems.append('%s: chunks logged more than once %s' % (tag, dup))
        if short: problems.append('%s: chunks without %d sets %s' % (tag, PER_CHUNK, short))
        fields = ['v22', 'v23'] if tag == 'COVER23' else ['']
        for field in fields:
            total = [0, 0, 0, 0]
            for c, v in by_chunk.items():
                for i, n in enumerate(counts(v[0][1], tag, field)):
                    total[i] += n
            sets = sum(int(v[0][1]['sets']) for v in by_chunk.values())
            label = tag + (':' + field if field else '')
            print('%-14s chunks %2d/%d sets %4d  built/items/strictItems/strictAll %s'
                  % (label, len(by_chunk), CHUNKS, sets, '/'.join(map(str, total))))
            want = expects.get((tag, field))
            if want is not None and tuple(total) != want:
                problems.append('%s: totals %s, expected %s' % (label, '/'.join(map(str, total)),
                                                                '/'.join(map(str, want))))
    for (tag, field) in expects:
        if tag not in chunk_lines:
            problems.append('%s: expected totals, but no line in the log' % tag)
    if sets_seen:
        missing = [s for s in range(SETS) if s not in sets_seen]
        dup = sorted(s for s, v in sets_seen.items() if len(v) > 1)
        extra = sorted(s for s in sets_seen if not 0 <= s < SETS)
        print('SBDB sets      %d lines, %d distinct' % (sum(map(len, sets_seen.values())), len(sets_seen)))
        if missing: problems.append('SBDB: %d sets missing (first %s)' % (len(missing), missing[:5]))
        if dup: problems.append('SBDB: sets logged more than once %s' % dup[:5])
        if extra: problems.append('SBDB: unknown sets %s' % extra[:5])
    if not chunk_lines and not sets_seen:
        problems.append('no coverage line in the log')
    if problems:
        print('FAIL')
        for p in problems:
            print('  ' + p)
        return 1
    print('PASS')
    return 0


if __name__ == '__main__':
    sys.exit(main())
