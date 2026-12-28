#!/usr/bin/env python3
"""The JoyBus counters and sizes of each battle in companion logs.

    link_stats.py LOG...

Counts of one battle are the difference from the dump before it in the same
log. Counters go back to 0 with a new connection: a dump lower than the one
before it is counted from 0. "recovered" means there were faults and every
request was answered in the end; "ENDED?" means a battle has no PH3 RESULT.
Exits 1 for a request that failed, a full event log, a GBA queue overflow, a
battle without an end or counters, or a log without a battle.
"""
import re
import sys

LINK = ('crc', 'bad_headers', 'nacks', 'retries', 'timeouts', 'duplicates', 'write_errors', 'read_errors', 'resyncs')
GBA = ('overflows', 'crc', 'nacks', 'duplicates', 'stale_drops', 'resyncs')


def fields(text):
    return {k: int(v) for k, v in re.findall(r'(\w+)=(\d+)\b', text)}


def delta(new, old):
    if any(new.get(k, 0) < old.get(k, 0) for k in new):
        old = {}
    return {k: v - old.get(k, 0) for k, v in new.items()}


def read(path):
    battles, battle, last = [], None, {'link': {}, 'gba': {}, 'head': {}, 'full': {}}
    with open(path, encoding='utf-8', errors='replace') as f:
        for line in f:
            if m := re.search(r'PH3 REQUEST (.*)', line):
                r = m.group(1)
                battle_id = re.search(r'battle=([0-9a-f]+)', r)
                battle = {'id': battle_id.group(1) if battle_id else '?', 'request': fields(r), 'end': None,
                          'per_turn': {}}
                battles.append(battle)
            elif m := re.search(r'DIAG (link|gba|peaks) (.*)', line):
                kind, now = m.group(1), fields(m.group(2))
                if kind == 'peaks':
                    now, kind = {k: now.get(k, 0) for k in ('events_full', 'anim_full')}, 'full'
                if battle is not None and now:
                    battle[kind] = delta(now, last[kind])
                last[kind] = now
            elif m := re.search(r'DIAG .* session=\d+ battle=[0-9a-f]+ requests=(\d+) failures=(\d+)', line):
                now = {'requests': int(m.group(1)), 'failures': int(m.group(2))}
                if battle is not None:
                    battle['head'] = delta(now, last['head'])
                last['head'] = now
            elif battle is None:
                continue
            elif m := re.search(r'PH3 EVENT turn=(\d+)', line):
                battle['per_turn'][m.group(1)] = battle['per_turn'].get(m.group(1), 0) + 1
            elif m := re.search(r'(?:PH3 RESULT|BATTLE END) (.*)', line):
                battle['end'] = fields(m.group(1))
            elif m := re.search(r'BATTLE PERF (.*)', line):
                battle['perf'] = fields(m.group(1))
    return battles


def name(battle_id):
    n = int(battle_id, 16) if battle_id != '?' else 0
    return f'L{n - 0x4C414200}' if 0 < n - 0x4C414200 < 0x1000 else battle_id


def main(paths):
    bad, total, count = [], {}, 0
    for path in paths:
        battles = read(path)
        if not battles:
            bad.append(f'{path}: no battle')
        for i, b in enumerate(battles, 1):
            count += 1
            where = f'{path}#{i} {name(b["id"])}'
            link, gba, head, full = (b.get(k, {}) for k in ('link', 'gba', 'head', 'full'))
            for k in LINK:
                total[k] = total.get(k, 0) + link.get(k, 0)
            total['gba overflows'] = total.get('gba overflows', 0) + gba.get('overflows', 0)
            faults = [f'{k}={link[k]}' for k in LINK if link.get(k)] + [f'gba_{k}={gba[k]}' for k in GBA if gba.get(k)]
            wrong = [what for what, is_so in (
                ('ENDED?', b['end'] is None), ('no DIAG link', not link), ('no DIAG head', not head), ('no DIAG gba', not gba), ('no DIAG peaks', not full),
                (f'failed requests={head.get("failures")}', head.get('failures')),
                ('GBA queue overflow', gba.get('overflows')), ('event log full', full.get('events_full')),
                ('animation full', full.get('anim_full'))) if is_so]
            state = ', '.join(wrong) or ('recovered' if faults else 'clean')
            print(f'{where}: bytes={b["request"].get("bytes", 0)} turns={(b["end"] or {}).get("turns", "?")} '
                  f'max_events={max(b["per_turn"].values(), default=0)} core_peak_us={b.get("perf", {}).get("core_peak_us", "?")} '
                  f'requests={head.get("requests", "?")} {" ".join(faults)} [{state}]')
            bad += [f'{where}: {w}' for w in wrong]
    print(f'total: battles={count} ' + ' '.join(f'{k}={v}' for k, v in total.items()))
    for line in bad:
        print('  ' + line)
    print(f'FAIL: {len(bad)} problems' if bad else 'PASS')
    return 1 if bad else 0


if __name__ == '__main__':
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    sys.exit(main(sys.argv[1:]))
