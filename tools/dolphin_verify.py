#!/usr/bin/env python3
"""Checks the fixed-seed battles of Dolphin logs (M4-B1d-0a).

Each battle of each log is cut out on its own (from its PH3 MODE line to the
next battle), and then:

  1. the request: every PH9 byte present once (no gap, no conflicting chunk),
     its length equal to the PH3 REQUEST and PH3 MODE lines, its CRC-32 equal
     to MODE's, and the MODE app version equal to the expected request version;
  2. the Lab: the battle id is 0x4C414200 + n, Lab n (n below 0x1000: Labs
     past 255 since M4-B1d-c; L1-L255 keep their ids); each expected Lab appears
     exactly once (a missing Lab, a repeated one or an unknown one fails), a
     Lab refused on the GBA sends no request at all, the format, rules and
     request length are the ones written down from the references;
  3. expected values: the uses of the checked items (EV_ITEM_CONSUMED and the
     EV_STAGE lines that item made, by turn, side, position and stat) equal
     the written ones, and no other event of those items appears;
  4. GC Native: battle-replay replays the battle on its own and must pass
     (every line compared, none different; a refused start fails unless the
     Lab expects that refusal: "expect_refusal", a BI_* name);
  5. E1 (M4-B1d-0d, optional keys of a Lab): the decoded request's entries
     ("entries": ability block and converted moves, from battle-replay
     -entries), the first hit or every hit of a move ("hits": damage within
     the Expansion reference's 16 rolls, effectiveness), a hit with no effect
     ("no_effect"), an ability's damage ("ability_damage"), the stage events
     of the checked abilities ("ability_stages", exact and in order; no other
     one may appear) and the entries announced as not simulated at the start
     ("unsupported_at_start");
  6. E7 (M4-B1d-c, optional keys): what each V24 command screen offered,
     from the PH8 LIMITS lines ("limits": by turn, side and position the
     selectable-move mask, Struggle, PP and the limit fields, from the
     Expansion reference), the moves that ran ("moves_used", EV_MOVE_USED),
     events that must or must not appear ("must_see", "must_not_see": an
     EV_* name and event fields such as move, user, condition), the first
     move of a turn ("first_mover") and the number of turns ("turns");
  7. the order on the field (M4-B1g, optional key "field_order"): every
     withdrawal, drag-out, entry, weather and terrain start and Attack stage
     change of the battle, in log order, exact (field_order below; an entry
     "#?" matches any roster number: a drag-out picks at random).

  8. E8 (M4-B1k, optional keys "outcomes", "recovery", "seen", "talk"): what
     Expansion leaves after each planned turn, the seven recovery moves worked
     out again, the HP the events show; tools/dolphin_e8.py says how.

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
sys.path.insert(0, HERE)  # python3 -I leaves it out
import dolphin_e8  # noqa: E402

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
        self.limits = []        # dicts of PH8 LIMITS fields (V24)
        self.states = []        # dicts of PH8 STATE fields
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
                                   'stat': int(f['stat']), 'stage': int(f['stage']), 'item': int(f['ability']),
                                   'move': int(f.get('move', 0)), 'amount': int(f.get('amount', 0)),
                                   'hp_after': int(f.get('hp_after', 0)), 'eff': int(f.get('eff', 0)),
                                   'battler': int(f.get('battler', 0)), 'condition': int(f.get('condition', 0))})
        elif line.startswith('PH8 STATE '):
            if cur is not None:
                f = fields(line)
                hp, max_hp = f['hp'].split('/')
                cur.states.append({'turn': int(f['turn']), 'side': int(f['side']), 'entry': int(f['entry']), 'pos': int(f['pos']),
                                   'hp': int(hp), 'max_hp': int(max_hp), 'status': int(f['status'], 16),
                                   'stages': [int(x) for x in f['stages'].split(',')], 'fainted': line.endswith(' fainted')})
        elif line.startswith('PH8 LIMITS '):
            if cur is not None:
                f = fields(line)
                cur.limits.append({'turn': int(f['turn']), 'side': int(f['side']), 'pos': int(f['pos']),
                                   'entry': int(f['entry']), 'legal': int(f['legal'], 16),
                                   'struggle': int(f['struggle']), 'pp': [int(x) for x in f['pp'].split(',')],
                                   'last': int(f['last']), 'choice': int(f['choice']), 'taunt': int(f['taunt']),
                                   'encore': [int(x) for x in f['encore'].split('/')],
                                   'disable': [int(x) for x in f['disable'].split('/')],
                                   'torment': int(f['torment'])})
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


def replay(b, tool, expect_refusal=None, entries=False):
    """battle-replay on this battle alone (its own lines in a file of their own)."""
    with tempfile.NamedTemporaryFile('w', suffix='.log', delete=False) as f:
        f.writelines(b.raw)
        name = f.name
    try:
        cmd = [tool, name] + (['-expect-refusal', str(expect_refusal)] if expect_refusal is not None else [])
        cmd += ['-entries'] if entries else []
        p = subprocess.run(cmd, capture_output=True, text=True)
    finally:
        os.unlink(name)
    m = re.search(r'compared (\d+) lines \((\d+) logged\): (\d+) mismatches', p.stdout)
    compared = int(m.group(1)) if m else 0
    if expect_refusal is not None and p.returncode == 0 and 'expected refusal' in p.stdout:
        compared = -1  # a held refusal: nothing to compare, and nothing may be
    return p.returncode, compared, p.stdout


def decoded_entries(out):
    """{(side, i): {'ability': [source, cls, hooks, kind, arg0, arg1], 'moves': {slot: [move, type, power, cat, u]},
    'friendship': f, 'stats': [...]}} from battle-replay -entries."""
    entries = {}
    for line in out.splitlines():
        if line.startswith('ENTRY '):
            f = fields(line)
            entries[(int(f['side']), int(f['i']))] = {
                'ability': [int(f[k]) for k in ('ability', 'cls', 'hooks', 'kind', 'arg0', 'arg1')],
                'moves': {}, 'friendship': int(f['friendship']), 'stats': [int(x) for x in f['stats'].split(',')],
                'hp': int(f['hp'])}
        elif line.startswith('MOVE '):
            f = fields(line)
            e = entries.get((int(f['side']), int(f['i'])))
            if e is not None:
                e['moves'][int(f['slot'])] = [int(f[k]) for k in ('move', 'type', 'power', 'cat', 'u')]
    return entries


def ability_stages(b, kinds, abilities):
    """[(turn, side, slot, ability, stat, stage)]: each EV_STAGE right after an EV_ABILITY of a checked ability."""
    out, last = [], None
    for e in b.events:
        if e['kind'] == kinds['EV_ABILITY']:
            last = e if e['item'] in abilities else None
            continue
        if e['kind'] == kinds['EV_STAGE'] and last is not None and (e['user'], e['uslot']) == (last['user'], last['uslot']):
            out.append((e['turn'], e['user'], e['uslot'], last['item'], e['stat'], e['stage']))
            continue
        last = None
    return out


def observe_e1(b, kinds, entries, refusal):
    """A Lab's E1 keys as this log holds them (--dump-observed-e1: self-tests only)."""
    data, _ = b.data()
    obs = {'format': b.request['format'], 'rules': b.request['rules'], 'bytes': len(data),
           'version': b.mode[0] if b.mode else None, 'uses': []}
    if refusal:
        obs['expect_refusal'] = refusal
    obs['entries'] = [{'side': k[0], 'i': k[1], 'ability': e['ability'],
                       'moves': {str(m): v for m, v in sorted(e['moves'].items())}} for k, e in sorted(entries.items())]
    first = {}
    for e in b.events:
        if e['kind'] == kinds['EV_DAMAGE']:
            first.setdefault((e['user'], e['uslot'], e['target'], e['tslot'], e['move']), e)
    obs['hits'] = [{'user': [k[0], k[1]], 'target': [k[2], k[3]], 'move': k[4], 'damage': [e['amount']], 'eff': e['eff'],
                    'first': True} for k, e in sorted(first.items())]
    seen = sorted({e['item'] for e in b.events if e['kind'] == kinds['EV_ABILITY']})
    obs['checked_abilities'] = seen
    obs['ability_stages'] = [{'turn': t, 'side': s, 'slot': p, 'ability': ab, 'stat': st, 'stage': sg}
                             for t, s, p, ab, st, sg in ability_stages(b, kinds, set(seen))]
    obs['unsupported_at_start'] = sorted([e['user'], e['battler']] for e in b.events
                                         if e['kind'] == kinds['EV_ABILITY_UNSUPPORTED'])
    return obs


def check_e1(b, exp, kinds, entries, problems):
    """The optional E1 keys of a Lab (module doc, 5)."""
    for want in exp.get('entries', []):
        got = entries.get((want['side'], want['i']))
        if got is None:
            problems.append('entry %d:%d not in the request' % (want['side'], want['i']))
            continue
        if 'ability' in want and got['ability'] != want['ability']:
            problems.append('entry %d:%d ability %s, expected %s' % (want['side'], want['i'], got['ability'], want['ability']))
        for slot, m in want.get('moves', {}).items():
            if got['moves'].get(int(slot)) != m:
                problems.append('entry %d:%d move slot %s %s, expected %s' % (want['side'], want['i'], slot,
                                                                            got['moves'].get(int(slot)), m))
        for slot, move in want.get('unsupported_moves', {}).items():
            m = got['moves'].get(int(slot))
            if m is None or m[0] != move or m[4] == 0:
                problems.append('entry %d:%d move slot %s %s, expected move %d unsupported' % (want['side'], want['i'], slot,
                                                                                            m, move))
        if 'friendship' in want and got['friendship'] != want['friendship']:
            problems.append('entry %d:%d friendship %d, expected %d' % (want['side'], want['i'], got['friendship'],
                                                                      want['friendship']))
        if 'stats' in want and got['stats'] != want['stats']:
            problems.append('entry %d:%d stats %s, expected %s' % (want['side'], want['i'], got['stats'], want['stats']))
    damage, no_effect = kinds['EV_DAMAGE'], kinds['EV_NO_EFFECT']
    for h in exp.get('hits', []):
        hits = [e for e in b.events if e['kind'] == damage and [e['user'], e['uslot']] == h['user']
                and [e['target'], e['tslot']] == h['target'] and e['move'] == h['move']]
        if not hits:
            problems.append('no hit of move %d from %s on %s' % (h['move'], h['user'], h['target']))
            continue
        for k, e in enumerate(hits[:1] if h.get('first', True) else hits):
            ok = e['amount'] in h['damage'] if e['hp_after'] else e['amount'] <= max(h['damage'])
            if not ok:
                problems.append('hit %d of move %d: %d damage (hp_after %d), Expansion %s' % (
                    k + 1, h['move'], e['amount'], e['hp_after'], h['damage']))
            if 'eff' in h and e['eff'] != h['eff']:
                problems.append('hit %d of move %d: effectiveness %d, expected %d' % (k + 1, h['move'], e['eff'], h['eff']))
    for n in exp.get('no_effect', []):
        none = [e for e in b.events if e['kind'] == no_effect and [e['user'], e['uslot']] == n['user'] and e['move'] == n['move']]
        hit = [e for e in b.events if e['kind'] == damage and [e['user'], e['uslot']] == n['user'] and e['move'] == n['move']]
        if not none or hit:
            problems.append('move %d from %s: %d no-effect, %d hits (expected no effect only)' % (
                n['move'], n['user'], len(none), len(hit)))
    for a in exp.get('ability_damage', []):
        got = [e['amount'] for e in b.events if e['kind'] == kinds['EV_ABILITY_DAMAGE'] and e['item'] == a['ability']
               and [e['user'], e['uslot']] == a['holder'] and [e['target'], e['tslot']] == a['target']]
        if not got or got[0] != a['amount']:
            problems.append('ability %d damage %s, expected %d' % (a['ability'], got[:3], a['amount']))
    if 'ability_stages' in exp:
        checked = set(exp.get('checked_abilities', [a['ability'] for a in exp['ability_stages']]))
        got = ability_stages(b, kinds, checked)
        want = [(a.get('turn'), a['side'], a['slot'], a['ability'], a['stat'], a['stage']) for a in exp['ability_stages']]
        same = len(got) == len(want) and all((w[0] is None or w[0] == g[0]) and w[1:] == g[1:] for g, w in zip(got, want))
        if not same:
            problems.append('ability stages %s, expected %s' % (got, want))
    if 'unsupported_at_start' in exp:
        got = sorted([e['user'], e['battler']] for e in b.events if e['kind'] == kinds['EV_ABILITY_UNSUPPORTED'])
        if got != sorted(exp['unsupported_at_start']):
            problems.append('not simulated at the start %s, expected %s' % (got, sorted(exp['unsupported_at_start'])))


LAB_BASE, LAB_SPAN = 0x4C414200, 0x1000  # Frontier LAB_BATTLE_ID: base + Lab (M4-B1d-c: Labs past 255)


def lab_of(bid):
    return 'L%d' % (bid - LAB_BASE) if bid is not None and 0 < bid - LAB_BASE < LAB_SPAN else None


def check_e7(b, exp, kinds, problems):
    """The optional E7 keys of a Lab (M4-B1d-c, module doc 6): the command screen
    each turn offered (PH8 LIMITS against the Expansion reference), the moves that
    ran, and the limit events."""
    for want in exp.get('limits', []):
        got = [l for l in b.limits if (l['turn'], l['side'], l['pos']) == (want['turn'], want['side'], want['pos'])]
        if not got:
            problems.append('no PH8 LIMITS for turn %d %d:%d' % (want['turn'], want['side'], want['pos']))
            continue
        g = got[0]
        for key in ('legal', 'struggle', 'pp', 'choice', 'taunt', 'torment', 'entry'):
            if key in want and g[key] != want[key]:
                problems.append('turn %d %d:%d %s %s, expected %s' % (want['turn'], want['side'], want['pos'], key,
                                                                      g[key], want[key]))
    used = kinds['EV_MOVE_USED']
    for want in exp.get('moves_used', []):
        got = [e['move'] for e in b.events if e['kind'] == used and e['turn'] == want['turn']
               and [e['user'], e['uslot']] == want['user']]
        if want['move'] not in got:
            problems.append('turn %d: %s used %s, expected move %d' % (want['turn'], want['user'], got, want['move']))
    for want in exp.get('must_see', []):
        k = kinds[want['kind']]
        got = [e for e in b.events if e['kind'] == k and all(e[f] == v for f, v in want.items() if f != 'kind')]
        if not got:
            problems.append('no %s with %s' % (want['kind'], {f: v for f, v in want.items() if f != 'kind'}))
    for want in exp.get('must_not_see', []):
        k = kinds[want['kind']]
        got = [e for e in b.events if e['kind'] == k and all(e[f] == v for f, v in want.items() if f != 'kind')]
        if got:
            problems.append('%d %s with %s, expected none' % (len(got), want['kind'],
                                                                {f: v for f, v in want.items() if f != 'kind'}))
    for want in exp.get('first_mover', []):
        got = [[e['user'], e['uslot']] for e in b.events if e['kind'] == used and e['turn'] == want['turn']]
        if not got or got[0] != want['user']:
            problems.append('turn %d: first mover %s, expected %s' % (want['turn'], got[:1], want['user']))
    if 'turns' in exp:
        last = max((e['turn'] for e in b.events), default=0)
        if last != exp['turns']:
            problems.append('%d turns, expected %d' % (last, exp['turns']))


def field_order(b, kinds):
    """['T1 withdraw 0:0', 'T1 send 0:0 #2', 'T1 weather 2 by 0:0', 'T1 terrain 4 by 0:1', 'T1 atk 1:0 -1', ...]."""
    out = []
    for e in b.events:
        target, user = '%d:%d' % (e['target'], e['tslot']), '%d:%d' % (e['user'], e['uslot'])
        text = {kinds['EV_WITHDRAW']: 'withdraw ' + target, kinds['EV_DRAG_OUT']: 'drag ' + target,
                kinds['EV_SEND_OUT']: 'send %s #%d' % (target, e['battler']),
                kinds['EV_WEATHER_START']: 'weather %d by %s' % (e['condition'], user),
                kinds['EV_TERRAIN_START']: 'terrain %d by %s' % (e['condition'], user)}.get(e['kind'])
        if e['kind'] == kinds['EV_STAGE'] and e['stat'] == 0:  # BSTAT_ATK
            text = 'atk %s %d' % (target, e['stage'])
        if text:
            out.append('T%d %s' % (e['turn'], text))
    return out


def check_order(b, exp, kinds, problems):
    if 'field_order' not in exp:
        return
    got, want = field_order(b, kinds), exp['field_order']
    same = len(got) == len(want) and all(g == w or (w.endswith('#?') and g.rsplit('#', 1)[0] == w[:-2])
                                         for g, w in zip(got, want))
    if not same:
        problems.append('field order %s, expected %s' % (got, want))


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
    ap.add_argument('--dump-observed-e1', metavar='JSON',
                    help='self-tests only: the same with the E1 keys (entries, first hits, ability stages)')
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
            obs['battles'][lab_of(b.request['battle'])] = {
                'format': b.request['format'], 'rules': b.request['rules'], 'bytes': len(data),
                'version': b.mode[0], 'uses': [{'turn': t, 'side': s, 'slot': p, 'item': i, 'stages': st}
                                               for t, s, p, i, st in uses]}
        json.dump(obs, open(a.dump_observed, 'w'), indent=1, sort_keys=True)
    seen, replayed_ok, compared_total, executed, refused_core = {}, 0, 0, 0, 0
    summary = []
    observed_e1 = {}
    e8_total, e8_lines = {}, []
    uses_total = {}
    for index, b in enumerate(battles, 1):
        problems = list(b.problems)
        check_request(b, problems)
        bid = b.request['battle'] if b.request else None
        lab = lab_of(bid)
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
            refusal = exp.get('expect_refusal') if exp else None
            rc, compared, out = replay(b, a.replay, refusal, entries=True)
            compared_total += max(compared, 0)
            if rc != 0 or compared == 0:
                tail = [l for l in out.splitlines() if l.startswith(('  ', 'MISMATCH', 'battle'))][:6]
                problems.append('GC Native replay failed (rc=%d, %d compared): %s' % (rc, compared, ' | '.join(tail)))
            else:
                replayed_ok += 1
            if exp is not None:
                check_e1(b, exp, kinds, decoded_entries(out), problems)
                check_e7(b, exp, kinds, problems)
                check_order(b, exp, kinds, problems)
                if any(k in exp for k in dolphin_e8.KEYS):
                    tally = dict.fromkeys(('A', 'B', 'recovery', 'shown_hp'), 0)
                    if not exp.get('expect_refusal'):
                        dolphin_e8.check(b, exp, kinds, decoded_entries(out), problems, tally)
                        if not sum(tally.values()):
                            problems.append('E8: nothing compared')
                    for key, n in tally.items():
                        e8_total[key] = e8_total.get(key, 0) + n
                    e8_lines.append('%s %s' % (name, ' '.join('%s=%d' % kv for kv in tally.items())))
            if a.dump_observed_e1 and lab and b.request:
                observed_e1[lab] = observe_e1(b, kinds, decoded_entries(out), refusal)
            m = re.search(r'outcome=(\d+) turns=(\d+)', out)
            summary.append('%s outcome=%s turns=%s%s' % (name, m.group(1) if m else '-', m.group(2) if m else '-',
                                                         ' refused=%s' % refusal if refusal else ''))
        elif exp is not None and exp.get('expect_refusal'):
            problems.append('expected a refusal by the core, but no request')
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
        # Absent from the logs is all this tool can see: a GBA refusal also needs the GBA's own
        # evidence (its screen text), since a Lab that was never run is absent too (M4-B1d-0d).
        print('labs: planned %d, found %d, executed %d, refused by the core %d, GC Native passed %d; '
              'GBA refusals: %d of %d have no request in the logs (confirm each on the GBA screen)'
              % (planned, len(battles), executed, refused_core, replayed_ok, absent, refused))
        print('item uses: %s (expected %s)' % (
            ' '.join('%d:%d' % kv for kv in sorted(uses_total.items())),
            ' '.join('%d:%d' % (i, sum(1 for e in expected['battles'].values() for u in e['uses'] if u['item'] == i))
                     for i in expected['checked_items'])))
    else:
        print('battles: found %d, executed %d, refused by the core %d, GC Native passed %d'
              % (len(battles), executed, refused_core, replayed_ok))
        if a.battles is not None and len(battles) != a.battles:
            failures.append('the logs hold %d battles, %d expected' % (len(battles), a.battles))
    if e8_total:
        for line in e8_lines if a.verbose else []:
            print('e8:', line)
        print('E8 values compared: A (fixed) %d, B (after the logged calls) %d, worked out %d, shown HP %d; Sleep Talk: %s' % (
            e8_total['A'], e8_total['B'], e8_total['recovery'], e8_total['shown_hp'],
            ', '.join('%s %d' % (key[5:], n) for key, n in sorted(e8_total.items()) if key.startswith('talk_')) or 'none'))
    if a.dump_observed_e1:
        json.dump({'source': 'OBSERVED from %s by --dump-observed-e1: a self-test fixture, not a reference' % a.logs,
                   'checked_items': [], 'battles': observed_e1, 'refused_on_gba': {}},
                  open(a.dump_observed_e1, 'w'), indent=1, sort_keys=True)
    print('lines compared: %d' % compared_total)
    if a.verbose:
        for line in summary:
            print('summary:', line)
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
