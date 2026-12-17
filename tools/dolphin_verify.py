#!/usr/bin/env python3
"""Checks the fixed-seed battles of Dolphin logs (M4-B1d-0a).

Each battle of each log is cut out on its own (from its PH3 MODE line to the
next battle), and then:

  1. the request: every PH9 byte present once (no gap, no conflicting chunk),
     its length equal to the PH3 REQUEST and PH3 MODE lines, its CRC-32 equal
     to MODE's, and the MODE app version equal to the expected request version;
  2. the Lab: the battle id is 0x4C4142nn, Lab nn; each expected Lab appears
     exactly once (a missing Lab, a repeated one or an unknown one fails), a
     Lab refused on the GBA sends no request at all, the format, rules and
     request length are the ones written down from the references;
  3. expected values: the uses of the checked items (EV_ITEM_CONSUMED and the
     EV_STAGE lines that item made, by turn, side, position and stat) equal
     the written ones, and no other event of those items appears;
  4. GC Native: battle-replay replays the battle on its own and must pass
     (every line compared, none different; a refused start fails).

With --expected absent only 1 and 4 run (and --battles N, if given, must
equal the battles found): the self-tests' synthetic logs use that.

  tools/dolphin_verify.py --replay build/battle-replay \\
      --expected docs/verification/v23-lab-expected.json dolphin.log [more.log]

Exits 0 only when every battle passes and every count holds.
"""
import argparse
import json
import os
import re
import subprocess
import sys
import tempfile
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
CORE_H = os.path.join(HERE, '..', 'gamecube', 'battle', 'battle_core.h')
MARK = 'OSREPORT]: '


def event_kinds(path):
    """EV_* name -> number, from the EventKind enum of battle_core.h."""
    text = open(path, encoding='utf-8').read()
    body = text[text.index('typedef enum { EV_MOVE_USED'):text.index('} EventKind;')]
    body = re.sub(r'//[^\n]*', '', body).replace('typedef enum {', '')
    names = [n.strip() for n in body.split(',') if n.strip()]
    return {n: i for i, n in enumerate(names)}


class Battle:
    def __init__(self, source, first_line):
        self.source, self.first_line = source, first_line
        self.raw = []           # the log lines of this battle, as logged
        self.mode = None        # (app version, length, crc)
        self.request = None     # dict of the PH3 REQUEST fields
        self.chunks = {}        # offset -> bytes
        self.conflicts = 0
        self.core = None        # (init, seed)
        self.events = []        # dicts of PH3 EVENT fields
        self.problems = []

    def data(self):
        size = max((o + len(c) for o, c in self.chunks.items()), default=0)
        have = bytearray(size)
        buf = bytearray(size)
        for o, c in self.chunks.items():
            buf[o:o + len(c)] = c
            for i in range(len(c)):
                have[o + i] = 1
        gaps = size - sum(have)
        return bytes(buf), gaps


def fields(text):
    return dict(re.findall(r'(\w+)=(\S+)', text))


def split(path):
    """The battles of one log, in order. A battle starts at PH3 MODE (or at a
    PH3 REQUEST / PH9 REQ 0000 that no MODE announced)."""
    battles, cur, stray = [], None, []
    for number, raw in enumerate(open(path, encoding='utf-8', errors='replace'), 1):
        at = raw.find(MARK)
        if at < 0:
            continue
        line = raw[at + len(MARK):].rstrip('\r\n ')
        m = re.match(r'PH3 MODE id=\d+ v\d+ app=[0-9a-f]+ v(\d+) request=(\d+) crc=([0-9a-f]+)', line)
        if m:
            cur = Battle(path, number)
            cur.mode = (int(m.group(1)), int(m.group(2)), int(m.group(3), 16))
            battles.append(cur)
        elif line.startswith('PH3 REQUEST format='):
            if cur is None or cur.request is not None:
                cur = Battle(path, number)
                cur.problems.append('PH3 REQUEST without a PH3 MODE before it')
                battles.append(cur)
            f = fields(line)
            cur.request = {'format': int(f['format']), 'rules': f['rules'], 'battle': int(f['battle'], 16),
                           'bytes': int(f['bytes'])}
        elif line.startswith('PH3 REQUEST'):  # "differs from MODE", "rejected (decode)"
            if cur is not None:
                cur.problems.append(line)
        elif line.startswith('PH9 REQ '):
            m = re.match(r'PH9 REQ ([0-9a-f]+) ([0-9a-f]*)$', line)
            if cur is None or not m or len(m.group(2)) % 2:
                stray.append(number)
                continue
            off, chunk = int(m.group(1), 16), bytes.fromhex(m.group(2))
            if off == 0 and cur.chunks:  # a second request in the same battle: a new, unannounced one
                cur = Battle(path, number)
                cur.problems.append('PH9 REQ 0000 without a PH3 MODE before it')
                battles.append(cur)
            if off in cur.chunks and cur.chunks[off] != chunk:
                cur.conflicts += 1
            cur.chunks[off] = chunk
        elif line.startswith('PH3 CORE init='):
            if cur is not None:
                m = re.match(r'PH3 CORE init=(-?\d+) .*seed=([0-9a-f]+)', line)
                cur.core = (int(m.group(1)), int(m.group(2), 16))
        elif line.startswith('PH3 EVENT '):
            if cur is not None:
                f = fields(line)
                u, t = f['pos'].split(':')
                cur.events.append({'turn': int(f['turn']), 'kind': int(f['kind']), 'user': int(f['user']),
                                   'target': int(f['target']), 'uslot': int(u), 'tslot': int(t),
                                   'stat': int(f['stat']), 'stage': int(f['stage']), 'item': int(f['ability'])})
        if cur is not None:
            cur.raw.append(raw if raw.endswith('\n') else raw + '\n')
    return battles, stray


def check_request(b, problems):
    data, gaps = b.data()
    if not b.chunks:
        problems.append('no PH9 request bytes (not a fixed-seed battle?)')
        return data
    if gaps or b.conflicts:
        problems.append('request bytes: %d missing, %d conflicting chunks' % (gaps, b.conflicts))
    crc = zlib.crc32(data) & 0xffffffff
    if b.request is None:
        problems.append('no PH3 REQUEST line')
    elif b.request['bytes'] != len(data):
        problems.append('PH3 REQUEST bytes=%d, PH9 bytes %d' % (b.request['bytes'], len(data)))
    if b.mode is None:
        problems.append('no PH3 MODE line')
    elif (b.mode[1], b.mode[2]) != (len(data), crc):
        problems.append('MODE length/CRC %d/%08x, request %d/%08x' % (b.mode[1], b.mode[2], len(data), crc))
    if data and b.mode and data[0] != b.mode[0]:
        problems.append('request version byte %d, MODE app version %d' % (data[0], b.mode[0]))
    if b.core is None:
        problems.append('no PH3 CORE line (the battle did not start)')
    return data


def item_uses(b, kinds, items):
    """[(turn, side, slot, item, [[stat, stage]...])] in log order, and the
    checked items' events that belong to no use."""
    stage, consumed = kinds['EV_STAGE'], kinds['EV_ITEM_CONSUMED']
    uses, pending, stray = [], {}, []
    item_kinds = range(kinds['EV_ITEM_HEAL'], consumed + 1)  # the field holds an ability id elsewhere
    for e in b.events:
        if e['item'] not in items or (e['kind'] != stage and e['kind'] not in item_kinds):
            continue
        key = (e['user'], e['uslot'], e['item'])
        if e['kind'] == stage:
            pending.setdefault(key, []).append([e['stat'], e['stage']])
        elif e['kind'] == consumed:
            uses.append((e['turn'], e['user'], e['uslot'], e['item'], pending.pop(key, [])))
        else:
            stray.append(e)
    stray += [{'stage-without-consumption': k} for k in pending]
    return uses, stray


def replay(b, tool, expect_refusal=None):
    """battle-replay on this battle alone (its own lines in a file of their own)."""
    with tempfile.NamedTemporaryFile('w', suffix='.log', delete=False) as f:
        f.writelines(b.raw)
        name = f.name
    try:
        cmd = [tool, name] + (['-expect-refusal', str(expect_refusal)] if expect_refusal is not None else [])
        p = subprocess.run(cmd, capture_output=True, text=True)
    finally:
        os.unlink(name)
    m = re.search(r'compared (\d+) lines \((\d+) logged\): (\d+) mismatches', p.stdout)
    compared = int(m.group(1)) if m else 0
    return p.returncode, compared, p.stdout


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('logs', nargs='+')
    ap.add_argument('--replay', required=True, help='the native battle-replay binary')
    ap.add_argument('--expected', help='Lab expectations (docs/verification/*.json)')
    ap.add_argument('--battles', type=int, help='without --expected: the number of battles the logs must hold')
    ap.add_argument('--core-header', default=CORE_H)
    ap.add_argument('-v', '--verbose', action='store_true')
    ap.add_argument('--dump-observed', metavar='JSON',
                    help='self-tests only: write what the logs hold in the --expected layout (never a reference)')
    a = ap.parse_args()
    kinds = event_kinds(a.core_header)
    expected = json.load(open(a.expected, encoding='utf-8')) if a.expected else None
    battles, failures, notes = [], [], []
    for path in a.logs:
        found, stray = split(path)
        battles += found
        if stray:
            failures.append('%s: %d PH9 lines outside a battle (lines %s)' % (path, len(stray), stray[:5]))
    if a.dump_observed:
        checked = [502, 579, 580]
        obs = {'source': 'OBSERVED from %s by --dump-observed: a self-test fixture, not a reference' % a.logs,
               'checked_items': checked, 'battles': {}, 'refused_on_gba': {}}
        for b in battles:
            uses, _ = item_uses(b, kinds, set(checked))
            data, _ = b.data()
            obs['battles']['L%d' % (b.request['battle'] & 0xff)] = {
                'format': b.request['format'], 'rules': b.request['rules'], 'bytes': len(data),
                'version': b.mode[0], 'uses': [{'turn': t, 'side': s, 'slot': p, 'item': i, 'stages': st}
                                               for t, s, p, i, st in uses]}
        json.dump(obs, open(a.dump_observed, 'w'), indent=1, sort_keys=True)
    seen, replayed_ok, compared_total, executed, refused_core = {}, 0, 0, 0, 0
    uses_total = {}
    for index, b in enumerate(battles, 1):
        problems = list(b.problems)
        check_request(b, problems)
        bid = b.request['battle'] if b.request else None
        lab = 'L%d' % (bid & 0xff) if bid is not None and bid >> 8 == 0x4C4142 else None
        name = '%s#%d %s' % (os.path.basename(b.source), index, lab or ('id=%08x' % bid if bid is not None else '?'))
        exp = None
        if lab:
            seen.setdefault(lab, []).append(name)
        if expected is not None:
            if lab in expected['refused_on_gba']:
                problems.append('refused on the GBA, but the GC got a request')
            elif lab not in expected['battles']:
                problems.append('not an expected Lab')
            else:
                exp = expected['battles'][lab]
        if exp and b.request:
            got = (b.request['format'], b.request['rules'], b.request['bytes'], b.mode[0] if b.mode else None)
            want = (exp['format'], exp['rules'], exp['bytes'], exp['version'])
            if got != want:
                problems.append('format/rules/bytes/version %s, expected %s' % (got, want))
        if exp is not None:
            uses, stray = item_uses(b, kinds, set(expected['checked_items']))
            want = [(u['turn'], u['side'], u['slot'], u['item'], u['stages']) for u in exp['uses']]
            got = [(t, s, p, i, st) for t, s, p, i, st in uses]
            if sorted(got) != sorted(want):
                problems.append('item uses %s, expected %s' % (got, want))
            elif got != want:
                notes.append('%s: item uses in another order than written: %s' % (name, got))
            if stray:
                problems.append('other events of the checked items: %s' % stray[:3])
            for _, _, _, i, _ in got:
                uses_total[i] = uses_total.get(i, 0) + 1
        if b.core is not None:
            if b.core[0] == 0:
                executed += 1
            else:
                refused_core += 1
        if b.chunks:
            rc, compared, out = replay(b, a.replay)
            compared_total += compared
            if rc != 0 or compared == 0:
                tail = [l for l in out.splitlines() if l.startswith(('  ', 'MISMATCH', 'battle'))][:6]
                problems.append('GC Native replay failed (rc=%d, %d compared): %s' % (rc, compared, ' | '.join(tail)))
            else:
                replayed_ok += 1
        status = 'ok' if not problems else 'FAIL'
        if problems or a.verbose:
            print('%-28s %s %s' % (name, status, '; '.join(problems)))
        if problems:
            failures.append(name)
    for lab, names in sorted(seen.items()):
        if len(names) > 1:
            failures.append('%s logged %d times: %s' % (lab, len(names), ', '.join(names)))
    if expected is not None:
        missing = sorted(set(expected['battles']) - set(seen), key=lambda s: int(s[1:]))
        if missing:
            failures.append('expected Labs with no battle in the logs: %s' % ' '.join(missing))
        planned = len(expected['battles'])
        refused = len(expected['refused_on_gba'])
        absent = sum(1 for l in expected['refused_on_gba'] if l not in seen)
        print('labs: planned %d, found %d, executed %d, refused by the core %d, GC Native passed %d; '
              'GBA refusals %d of %d sent nothing' % (planned, len(battles), executed, refused_core, replayed_ok,
                                                      absent, refused))
        print('item uses: %s (expected %s)' % (
            ' '.join('%d:%d' % kv for kv in sorted(uses_total.items())),
            ' '.join('%d:%d' % (i, sum(1 for e in expected['battles'].values() for u in e['uses'] if u['item'] == i))
                     for i in expected['checked_items'])))
    else:
        print('battles: found %d, executed %d, refused by the core %d, GC Native passed %d'
              % (len(battles), executed, refused_core, replayed_ok))
        if a.battles is not None and len(battles) != a.battles:
            failures.append('the logs hold %d battles, %d expected' % (len(battles), a.battles))
    print('lines compared: %d' % compared_total)
    for n in notes:
        print('note:', n)
    if not battles:
        failures.append('no battle in the logs')
    if failures:
        print('FAIL: %d problems' % len(failures))
        for f in failures:
            print('  ' + f)
        return 1
    print('PASS')
    return 0


if __name__ == '__main__':
    sys.exit(main())
