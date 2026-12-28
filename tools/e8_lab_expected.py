#!/usr/bin/env python3
"""Writes docs/verification/e8-lab-expected.json (M4-B1k, the E8 Labs L297-L329).

Written before Dolphin runs, from Frontier test logs only, never from GC output:
  - E8LAB (gc_e8_lab_export.c): each request's version, rules, length, CRC;
  - E8LREF, E8LMON, E8LPOS, E8LCALL (gc_e8_lab_reference.c): each plan played in
    Expansion, one state after each turn, and what Sleep Talk called and aimed at.
    Battles of the same Lab that differ in those calls become separate "outcomes";
    two with the same calls must agree in everything, or this tool stops: then the
    calls would not explain the difference;
  - L296's entry of switch-lab-expected.json, for L326 (the same battle at V26).
It stops, writing nothing, on a test runner failure, a Lab, turn, Pokemon or
battler without its line, a line twice, a turn count other than the plan's, a
plan in which Sleep Talk calls or misses other than designed, or an activation
(ACT below) that Expansion does not show.

  tools/e8_lab_expected.py FRONTIER_TEST.log docs/verification/e8-lab-expected.json
"""
import json
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from dolphin_e8 import REST, ROOST, SAP, SEED, SPLIT, TALK, WISH  # noqa: E402

SINGLE, DOUBLE = 1, 2
HARDEN, EARTHQUAKE, SNORE = 106, 89, 173
SEVEN = [ROOST, WISH, SPLIT, SAP, SEED, REST, TALK]
LOOSE, STRICT = 0x00b8, 0x03f8
MOVES = {ROOST: 'Roost', WISH: 'Wish', SPLIT: 'Pain Split', SAP: 'Strength Sap', SEED: 'Leech Seed', REST: 'Rest',
         TALK: 'Sleep Talk', HARDEN: 'Harden', EARTHQUAKE: 'Earthquake', SNORE: 'Snore'}

# Lab: (format, what it shows, the player's move slots by party member, turns with a reference, outcomes, other keys)
LABS = {}


def lab(n, case, slots, turns, fmt=SINGLE, outcomes=1, rules=STRICT, screen='', **checks):
    LABS[n] = dict(case=case, slots=slots, turns=turns, fmt=fmt, outcomes=outcomes, rules=rules, screen=screen, checks=checks)


def player(*moves):
    return {'player': list(moves), 'foe': []}


lab(297, 'Roost heals and grounds the user: Earthquake knocks it out; the next one heals twice; won',
    [[ROOST, HARDEN], [ROOST, HARDEN, EARTHQUAKE]], 6, seen=player(ROOST), screen='HP up, then knocked out in the same turn')
lab(298, 'Rest: full HP, two turns lost, the third acts; won', [[REST, EARTHQUAKE]], 4, seen=player(REST),
    screen='asleep, fast asleep twice, woke up, Earthquake')
lab(299, 'Wish: the Pokemon that came in gets half of the user\'s max HP; then the user itself; won',
    [[WISH, HARDEN], [HARDEN, EARTHQUAKE]], 8, seen=player(WISH), screen='whose HP bar rises at the end of turns 2 and 5')
lab(300, 'Pain Split: both HP bars to the average', [[SPLIT, EARTHQUAKE]], 3, seen=player(SPLIT), screen='both HP bars, turn 1')
lab(301, 'Strength Sap: heals by the foe\'s Attack, then by the lowered one', [[SAP, EARTHQUAKE]], 3, seen=player(SAP),
    screen='the heal and the Attack drop')
lab(302, 'Leech Seed: the seeder heals, then whoever took its place', [[SEED, HARDEN], [HARDEN, EARTHQUAKE]], 6,
    seen=player(SEED), screen='the foe loses, the Pokemon in the seeder\'s place gains (turn 3 on)')
lab(303, 'Sleep Talk calls Earthquake twice, PP its own; won', [[TALK, EARTHQUAKE], [HARDEN]], 2, seen=player(TALK),
    talk={'called': 2}, screen='Sleep Talk\'s name, then Earthquake\'s; PP of Sleep Talk only')
lab(304, 'Rest over a burn: cured and asleep', [[REST, EARTHQUAKE]], 4, seen=player(REST), screen='the status label')
lab(305, 'Rest over poison; the waking turn acts (Pain Split); Rest again', [[REST, SPLIT, EARTHQUAKE]], 8,
    seen=player(REST, SPLIT), screen='woke up and acts on turn 4')
lab(306, 'Rest, out and back: the counter waited on the bench', [[REST, EARTHQUAKE], [HARDEN]], 8, seen=player(REST),
    screen='still asleep after coming back, wakes on turn 7')
lab(307, 'Rest fails three ways, counted apart: full HP (turn 1), Insomnia (3), Electric Terrain (5); works on turn 6',
    [[REST, HARDEN]] * 3, 8, seen=player(REST), screen='the three failure messages',
    must_see=[{'kind': 'EV_FAIL', 'turn': 1, 'user': 0, 'move': REST}, {'kind': 'EV_ABILITY_BLOCK', 'turn': 3},
              {'kind': 'EV_TERRAIN_BLOCK', 'turn': 5, 'user': 0}, {'kind': 'EV_STATUS', 'turn': 6, 'user': 0, 'move': REST}])
for n, m, k in ((308, ROOST, 2), (309, WISH, 2), (310, SPLIT, 3), (311, SAP, 3), (312, SEED, 1)):
    lab(n, 'Sleep Talk calls %s; awake on turn 4: fails' % MOVES[m], [[TALK, m]], 4, seen=player(m, TALK),
        talk={'called': k, 'failed': 1}, screen='Sleep Talk\'s name, then %s\'s' % MOVES[m])
lab(313, 'Sleep Talk: nothing to call (turn 1), a move without PP is called (3), asleep (5), awake (6)',
    [[TALK], [TALK, HARDEN], [TALK, HARDEN]], 6, seen=player(TALK), talk={'called': 2, 'failed': 2},
    screen='the failure message; 0 PP of the called move')
for n, item in ((314, 'Choice Band'), (315, 'Choice Specs'), (316, 'Choice Scarf')):
    lab(n, '%s: locked on Sleep Talk, which still calls Harden' % item, [[TALK, HARDEN]], 4, seen=player(TALK),
        talk={'called': 2, 'failed': 2}, screen='Harden dimmed from turn 2')
lab(317, 'Assault Vest: Sleep Talk cannot be chosen', [[TALK, EARTHQUAKE]], 4, screen='Sleep Talk dimmed from turn 1',
    must_not_see=[{'kind': 'EV_MOVE_USED', 'user': 0, 'move': TALK}])
lab(318, 'Taunt closes Sleep Talk after it was used', [[TALK, EARTHQUAKE]], 4, seen=player(TALK), talk={'called': 1},
    screen='Sleep Talk dimmed from turn 2')
lab(319, 'Encore fails on Sleep Talk (turn 1); awake, it holds the user on Harden and closes Sleep Talk', [[TALK, HARDEN]], 4,
    seen=player(TALK), talk={'called': 1}, screen='Encore fails on turn 1; Sleep Talk dimmed from turn 3')
lab(320, 'Disable closes Sleep Talk', [[TALK, HARDEN]], 5, seen=player(TALK), talk={'called': 1}, screen='Sleep Talk dimmed')
lab(321, 'Torment closes Sleep Talk until another move was used', [[TALK, HARDEN]], 5, seen=player(TALK), talk={'called': 1},
    screen='Sleep Talk dimmed on turn 2')
lab(322, 'Double: the foe that the called Pain Split takes is drawn', [[TALK, SPLIT], [HARDEN]], 3, fmt=DOUBLE, outcomes=8,
    seen=player(SPLIT, TALK), talk={'called': 3}, screen='the foe named or marked against the foe whose HP bar moves')
lab(323, 'Double: all seven moves on both sides', [[REST, TALK, ROOST, WISH], [SPLIT, SAP, SEED, HARDEN]], 0, fmt=DOUBLE,
    seen={'player': SEVEN, 'foe': SEVEN}, screen='each HP bar against its Pokemon')
lab(324, 'Snore among the candidates, strict: refused', [[TALK, SNORE, HARDEN]], 0, expect_refusal='BI_UNSUPPORTED_MOVE',
    screen='the refusal text')
lab(325, 'a long battle, three Pokemon a side', [[REST, TALK, SAP, SEED], [ROOST, REST, TALK, 10], [WISH, SPLIT, REST, 10]], 0,
    seen=player(REST), min_turns=60, screen='every 20 turns: HP bars against the log; how it ends')
lab(326, 'L296 (the switch order, the Choice lock) at V26', [], 0, fmt=DOUBLE)
lab(327, 'the same as L324, not strict: Snore drawn is named and not simulated, Harden drawn runs', [[TALK, SNORE, HARDEN]] * 2, 0,
    rules=LOOSE, seen=player(TALK), talk={'called': 1, 'not_simulated': 1}, screen='Snore\'s name and "not simulated"')
lab(328, 'three moves to draw from: Roost, Wish, Harden', [[TALK, ROOST, WISH, HARDEN]], 3, outcomes=9, seen=player(TALK),
    talk={'called': 2}, screen='the called name each time')
lab(329, 'the foe\'s Sleep Talk calls Strength Sap (0 PP)', [[HARDEN]], 4, seen={'player': [], 'foe': [SAP, TALK]},
    talk={'called': 3, 'failed': 1}, screen='the foe\'s two names, its HP bar, the player\'s Attack drop')

MON = re.compile(r'E8LMON lab=(\d+) seed=(\d+) n=(\d+) side=(\d) slot=(\d) start=(\d+) hp=(\d+) max=(\d+) status=(\d+) item=(\d+) '
                 r'pp=(\d+),(\d+),(\d+),(\d+)\s*$')
POS = re.compile(r'E8LPOS lab=(\d+) seed=(\d+) n=(\d+) b=(\d) slot=(-?\d+) sel=(\d+) atk=(-?\d+) def=(-?\d+) seeded=(\d+) '
                 r'wish=(\d+) choice=(\d+) taunt=(\d+) last=(\d+) types=(\d+),(\d+)\s*$')
CALL = re.compile(r'E8LCALL lab=(\d+) seed=(\d+) n=(\d+) b=(\d) move=(\d+) target=(\d)\s*$')
REF = re.compile(r'E8LREF lab=(\d+) seed=(\d+) n=(\d+) turns=(\d+) end=(\d) plan=([0-9a-f]{8})([0-9a-f]{4})\s*$')
LAB = re.compile(r'E8LAB L(\d+) v=(\d+) bytes=(\d+) crc=(-?\d+) rules=(\d+) mons=(\d) unsup=(\d)\s*$')


def read(path, problems):
    export, turns = {}, {}
    for line in open(path, encoding='utf-8', errors='replace'):
        if 'GC E8 Lab' in line and re.search(r'\b(FAIL|INVALID|ERROR|CRASH|TIMEOUT)', line):
            problems.append('test runner: ' + line.strip())
        at = re.search(r'E8L(AB|MON|POS|CALL|REF) ', line)
        if not at:
            continue
        text = line[at.start():].rstrip()
        m = {'AB': LAB, 'MON': MON, 'POS': POS, 'CALL': CALL, 'REF': REF}[at.group(1)].match(text)
        if not m:
            problems.append('malformed line: ' + text)
            continue
        g = m.groups()
        if at.group(1) == 'AB':
            if int(g[0]) in export:
                problems.append('L%s: E8LAB twice' % g[0])
            export[int(g[0])] = {'version': int(g[1]), 'bytes': int(g[2]), 'crc': int(g[3]) & 0xffffffff, 'rules': int(g[4]),
                                 'mons': int(g[5]), 'unsupported': int(g[6])}
            continue
        t = turns.setdefault(tuple(int(x) for x in g[:3]), {'mons': [], 'pos': [], 'calls': [], 'ref': None, 'start': []})
        if at.group(1) == 'MON':
            v = [int(x) for x in g[3:]]
            t['mons'].append({'side': v[0], 'slot': v[1], 'hp': v[3], 'max': v[4], 'status': v[5], 'item': v[6], 'pp': v[7:]})
            t['start'].append(v[2])
        elif at.group(1) == 'POS':
            v = [int(x) for x in g[3:]]
            t['pos'].append(dict(zip(('b', 'slot', 'sel', 'atk', 'def', 'seeded', 'wish', 'choice', 'taunt', 'last'), v)))
        elif at.group(1) == 'CALL':
            t['calls'].append([int(g[2]), int(g[3]), int(g[4]), int(g[5])])
        else:
            if t['ref']:
                problems.append('L%s seed %s turn %s: E8LREF twice' % g[:3])
            t['ref'] = {'turns': int(g[3]), 'end': int(g[4]), 'acts': g[5], 'send': g[6]}
    return export, turns


def pick(n, c, ref, turn, party):
    """What the player does on one turn, in words (the keys follow from the screen: A chooses, B goes back)."""
    out = []
    for b in range(0, 2 * c['fmt'], 2):
        act = int(ref['acts'][2 * b:2 * b + 2], 16)
        who = {0: 'left: ', 2: 'right: '}[b] if c['fmt'] == DOUBLE else ''
        if act & 0x80:
            party[b] = act & 0xf
            out.append('%sswitch to party %d' % (who, party[b] + 1))
        else:
            out.append('%s%s (slot %d)' % (who, MOVES[c['slots'][party[b]][act & 0xf]], (act & 0xf) + 1))
        if ref['send'][b] != '0':
            party[b] = int(ref['send'][b])
            out.append('%ssend party %d' % (who, party[b] + 1))
    return out


def outcomes_of(n, c, turns, problems):
    out, plan = [], []
    seeds = sorted({k[1] for k in turns if k[0] == n})
    if not seeds:
        problems.append('L%d: no reference battle' % n)
    if any(k[0] == n and not 1 <= k[2] <= c['turns'] for k in turns):
        problems.append('L%d: a turn past the plan' % n)
    for seed in seeds:
        o, party = {'calls': [], 'turns': {}}, {0: 0, 2: 1}
        moved = False  # an HP that is not the one it started with
        for turn in range(1, c['turns'] + 1):
            t = turns.get((n, seed, turn))
            where = 'L%d seed %d turn %d' % (n, seed, turn)
            if not t or not t['ref']:
                problems.append(where + ': no E8LREF line')
                return [], []
            r, last = t['ref'], turn == c['turns']
            sides = [sorted(m['slot'] for m in t['mons'] if m['side'] == s) for s in (0, 1)]
            if sides[0] != list(range(len(c['slots']))) or sides[1] != sides[0] or \
                    [p['b'] for p in t['pos']] != list(range(2 * c['fmt'])):
                problems.append(where + ': a Pokemon or battler without its line, or twice')
            if r['turns'] != turn and not (r['end'] and r['turns'] + 1 == turn):
                problems.append('%s: Expansion played %d turns' % (where, r['turns']))
            if r['end'] and not last:
                problems.append(where + ': the battle ended before the plan')
            moved |= t['start'] != [m['hp'] for m in t['mons']]
            o['calls'] += t['calls']
            o['turns'][str(turn)] = {'mons': t['mons'], 'pos': t['pos'], 'end': r['end']}
            if seed == seeds[0]:
                plan.append({'pick': pick(n, c, r, turn, party)})
        if not moved and (n < 313 or n in (322, 329)) and n != 307:
            problems.append('L%d seed %d: no HP ever changes' % (n, seed))
        same = [x for x in out if x['calls'] == o['calls']]
        if not same:
            out.append(o)
        elif same[0] != o:
            problems.append('L%d seed %d: the same calls as another battle, another state' % (n, seed))
    if len(out) != c['outcomes']:
        problems.append('L%d: %d different lines of calls, designed %d' % (n, len(out), c['outcomes']))
    return sorted(out, key=lambda o: o['calls']), plan


def shown_in_expansion(n, c, outcomes, problems):
    """The reference must show what the Lab is for: calls, limits, sleep, the HP of the seven moves."""
    want = c['checks'].get('talk', {}).get('called', 0)
    for o in outcomes:
        turns = [o['turns'][str(t)] for t in range(1, c['turns'] + 1)]
        if len(o['calls']) < want:
            problems.append('L%d: Expansion called %d moves, designed %d' % (n, len(o['calls']), want))
        sel = {t['pos'][0]['sel'] for t in turns if not t['end']}
        if n in range(314, 322) and not any(s != 3 for s in sel):
            problems.append('L%d: the limit never closes a move in Expansion (%s)' % (n, sorted(sel)))
        if REST in c['checks'].get('seen', {}).get('player', []) and not any(m['status'] & 7 for t in turns for m in t['mons']):
            problems.append('L%d: nobody sleeps' % n)


def main():
    if len(sys.argv) != 3:
        print(__doc__)
        return 2
    problems, battles = [], {}
    export, turns = read(sys.argv[1], problems)
    for n in sorted({k[0] for k in turns} | set(export)):
        if n not in LABS:
            problems.append('L%d: not a designed Lab' % n)
    for n, c in sorted(LABS.items()):
        e = export.get(n)
        if e is None:
            problems.append('L%d: no E8LAB line' % n)
            continue
        if e['version'] != 26 or (e['rules'] & ~0x02) != c['rules'] and n != 326:
            problems.append('L%d: version %d rules %04x, designed 26 %04x' % (n, e['version'], e['rules'], c['rules']))
        b = {'case': c['case'], 'format': c['fmt'], 'version': e['version'], 'rules': '%04x' % e['rules'], 'bytes': e['bytes'],
             'crc': '%08x' % e['crc'], 'uses': [], 'screen': c['screen']}
        b.update(c['checks'])
        if n == 326:
            old = json.load(open(os.path.join(HERE, '..', 'docs', 'verification', 'switch-lab-expected.json'),
                                 encoding='utf-8'))['battles']['L296']
            b = dict(old, version=26, crc=b['crc'], case=c['case'], screen='as L296')
            if (old['bytes'], old['rules']) != (e['bytes'], '%04x' % e['rules']):
                problems.append('L326: length or rules other than L296\'s')
        elif n != 324:
            b['recovery'] = True
        if c['turns']:
            b['outcomes'], b['plan'] = outcomes_of(n, c, turns, problems)
            shown_in_expansion(n, c, b['outcomes'], problems)
        elif n not in (324, 326) and any(k[0] == n for k in turns):
            problems.append('L%d: reference lines of a Lab without a plan' % n)
        b['reference'] = 'Expansion, %d turns' % c['turns'] if c['turns'] else 'L296' if n == 326 else 'the rules only'
        battles['L%d' % n] = b
    if problems:
        print('FAIL: %d problems' % len(problems))
        for p in problems:
            print('  ' + p)
        return 1
    doc = {'source': 'M4-B1k: tools/e8_lab_expected.py, from gc_e8_lab_export.c and gc_e8_lab_reference.c (Expansion), '
                     'not from GC output', 'battle_id_base': '0x4C414200', 'checked_items': [], 'battles': battles,
           'refused_on_gba': {}}
    json.dump(doc, open(sys.argv[2], 'w', encoding='utf-8'), indent=1, sort_keys=True, ensure_ascii=False)
    print('wrote %s: %d Labs, %d with an Expansion reference, %d outcomes, %d turns' % (
        sys.argv[2], len(battles), sum(1 for c in LABS.values() if c['turns']),
        sum(len(b.get('outcomes', [])) for b in battles.values()),
        sum(len(o['turns']) for b in battles.values() for o in b.get('outcomes', []))))
    return 0


if __name__ == '__main__':
    sys.exit(main())
