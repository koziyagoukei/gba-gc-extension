#!/usr/bin/env python3
"""Writes docs/verification/switch-lab-expected.json (M4-B1g, the switch Labs L285-L296).

The expected order on the field is written here from the Labs' design (Frontier
sLabFixtures / sLabReserves) and Expansion's rule, never from GC output. A
Frontier `make check` log must hold, or this tool stops and writes nothing:
  - one SWLAB line per Lab (gc_switch_lab_export.c: version, rules, length, CRC);
  - one SWLREF line per Lab with a reference (gc_switch_lab_reference.c, the same
    plan played in Expansion), whose weather, terrain and Attack stages equal
    what the order written here leaves behind;
  - no "GC switch" or "GC V25" test with another result than PASS.
L286 (V24) and L295 (Triple) have no reference: V24's order and the Speed
order kept for Triple are the GC's own rule, and marked so.

  tools/switch_lab_expected.py FRONTIER_TEST.log docs/verification/switch-lab-expected.json
"""
import json
import re
import sys

SINGLE, DOUBLE, TRIPLE = 1, 2, 3
SUN, RAIN, ELECTRIC, PSYCHIC = 1, 2, 1, 4
SCRATCH, GROWL, HARDEN, ROAR, U_TURN = 10, 45, 106, 46, 369
SWITCH, FIGHT = 'START,A (first reserve)', 'A,A (first move)'


def enter(turn, pos, roster, *then, leave='withdraw'):
    return ['T%d %s 0:%d' % (turn, leave, pos)] * bool(leave) + ['T%d send 0:%d #%s' % (turn, pos, roster)] + \
           ['T%d %s' % (turn, x) for x in then]


def weather(kind, pos):
    return 'weather %d by 0:%d' % (kind, pos)


def terrain(kind, pos):
    return 'terrain %d by 0:%d' % (kind, pos)


def first(turn, side, slot):
    return {'turn': turn, 'user': [side, slot]}


def used(turn, move, side, slot):
    return {'turn': turn, 'user': [side, slot], 'move': move}


BOTH = ['left: ' + SWITCH, 'right: ' + SWITCH]
LEFT_RIGHT = enter(1, 0, 2, weather(RAIN, 0)) + enter(1, 1, 3, weather(SUN, 1))
# Lab: format, version, reference in Expansion, what it shows, plan, order, other checks
LABS = {
    285: (DOUBLE, 25, True, 'left (Speed 50) and right (100) switch: left first, sun stays', [BOTH], LEFT_RIGHT, {}),
    286: (DOUBLE, 24, False, 'the same in V24: right first, rain stays', [BOTH],
          enter(1, 1, 3, weather(SUN, 1)) + enter(1, 0, 2, weather(RAIN, 0)), {}),
    287: (DOUBLE, 25, True, 'left faster: the same order in either version', [BOTH], LEFT_RIGHT, {}),
    288: (DOUBLE, 25, True, 'Electric Surge, then Psychic Surge', [BOTH],
          enter(1, 0, 2, terrain(ELECTRIC, 0)) + enter(1, 1, 3, terrain(PSYCHIC, 1)), {}),
    289: (DOUBLE, 25, True, 'two Intimidates', [BOTH],
          enter(1, 0, 2, 'atk 1:0 -1', 'atk 1:1 -1') + enter(1, 1, 3, 'atk 1:0 -2', 'atk 1:1 -2'), {}),
    290: (DOUBLE, 25, True, 'equal Speeds: left first', [BOTH], LEFT_RIGHT, {}),
    291: (DOUBLE, 25, True, 'one switch: its rain lets the Swift Swim foe move first',
          [['left: ' + SWITCH, 'right: ' + FIGHT]], enter(1, 0, 2, weather(RAIN, 0)), {'first_mover': [first(1, 1, 0)]}),
    292: (DOUBLE, 25, True, 'two replacements after faints: entry abilities by their own Speed (90 before 60)',
          [['left: ' + FIGHT, 'right: ' + FIGHT, 'replace left: A', 'replace right: A']],
          enter(1, 0, 2, leave='') + enter(1, 1, 3, weather(SUN, 1), weather(RAIN, 0), leave=''), {}),
    293: (SINGLE, 25, True, 'a pivot move', [[FIGHT, 'pivot: A']], enter(1, 0, 1, weather(RAIN, 0)),
          {'moves_used': [used(1, U_TURN, 0, 0)]}),
    294: (SINGLE, 25, True, 'a switch, then Roar takes the entrant out', [[SWITCH]],
          enter(1, 0, 1, weather(RAIN, 0)) + enter(1, 0, '?', leave='drag'), {'moves_used': [used(1, ROAR, 1, 0)]}),
    295: (TRIPLE, 25, False, 'Triple keeps the Speed order: right (100) first, rain stays',
          [['left: ' + SWITCH, 'center: ' + FIGHT, 'right: ' + SWITCH]],
          enter(1, 2, 4, weather(SUN, 2)) + enter(1, 0, 3, weather(RAIN, 0)), {}),
    296: (DOUBLE, 25, True, 'a Choice Scarf holder leaves and comes back: no lock',
          [['left: ' + FIGHT, 'right: ' + FIGHT], BOTH, ['left: ' + SWITCH, 'right: ' + FIGHT],
           ['left: the second move (Growl)', 'right: ' + FIGHT]],
          enter(2, 0, 2, weather(RAIN, 0)) + enter(2, 1, 3, weather(SUN, 1)) + enter(3, 0, 0) + ['T4 atk 1:0 -1', 'T4 atk 1:1 -1'],
          {'moves_used': [used(1, SCRATCH, 0, 0), used(4, GROWL, 0, 0)],
           'limits': [{'turn': 1, 'side': 0, 'pos': 0, 'choice': SCRATCH, 'legal': 1},
                      {'turn': 3, 'side': 0, 'pos': 0, 'choice': 0, 'legal': 3}]}),
}


def left_behind(order):
    """(rain, sun, terrain, [the foes' Attack stages]) after `order`."""
    kind = {'weather': 0, 'terrain': 0}
    atk = {'1:0': 0, '1:1': 0}
    for x in order:
        w = x.split()
        if w[1] in kind:
            kind[w[1]] = int(w[2])
        elif w[1] == 'atk':
            atk[w[2]] = int(w[3])
    return kind['weather'] == RAIN, kind['weather'] == SUN, kind['terrain'], [atk['1:0'], atk['1:1']]


def main():
    if len(sys.argv) != 3:
        print(__doc__)
        return 2
    problems, export, ref = [], {}, {}
    for line in open(sys.argv[1], encoding='utf-8', errors='replace'):
        if re.search(r'GC (switch|V25)', line) and re.search(r'\b(FAIL|INVALID|TIMEOUT|CRASH|TO_DO|ERROR)\b', line):
            problems.append('test runner: ' + line.strip())
        m = re.search(r'SWLAB L(\d+) v=(\d+) bytes=(\d+) crc=(-?\d+) rules=(\d+) mons=(\d+)', line)
        if m:
            if int(m.group(1)) in export:
                problems.append('L%s: SWLAB twice' % m.group(1))
            export[int(m.group(1))] = [int(x) for x in m.groups()[1:]]
        m = re.search(r'SWLREF lab=(\d+) rain=(\d) sun=(\d) terrain=(\d) atk=(-?\d+),(-?\d+),(-?\d+),(-?\d+)', line)
        if m:
            if int(m.group(1)) in ref:
                problems.append('L%s: SWLREF twice' % m.group(1))
            ref[int(m.group(1))] = [int(x) for x in m.groups()[1:]]
    battles = {}
    for n, (fmt, version, reference, case, plan, order, checks) in sorted(LABS.items()):
        e, r = export.get(n), ref.get(n)
        if e is None:
            problems.append('L%d: no SWLAB line' % n)
            continue
        if e[0] != version:
            problems.append('L%d: exporter version %d, designed %d' % (n, e[0], version))
        if reference != (r is not None):
            problems.append('L%d: SWLREF line %s' % (n, 'missing' if reference else 'not expected'))
        elif reference:
            rain, sun, ground, atk = left_behind(order)
            if [rain, sun, ground] != [bool(r[0]), bool(r[1]), r[2]] or atk != [r[4], r[6]]:
                problems.append('L%d: Expansion leaves %s, the order written here %s' % (n, r, [rain, sun, ground, atk]))
        battles['L%d' % n] = dict(checks, case=case, format=fmt, version=version, rules='%04x' % e[3], bytes=e[1],
                                  crc='%08x' % (e[2] & 0xffffffff), uses=[], plan=plan, field_order=order,
                                  reference='Expansion' if reference else 'none (the GC\'s own rule)')
    if set(ref) - set(LABS) or set(export) - set(LABS):
        problems.append('Labs not designed here: %s' % sorted((set(ref) | set(export)) - set(LABS)))
    if problems:
        print('FAIL: nothing written')
        for p in problems:
            print('  ' + p)
        return 1
    json.dump({'source': 'M4-B1g: tools/switch_lab_expected.py (the Labs\' design), checked against the Expansion references '
                         'of test/battle/gc_switch_lab_reference.c, not GC output; bytes from gc_switch_lab_export.c',
               'battle_id_base': '0x4C414200', 'checked_items': [], 'refused_on_gba': {}, 'battles': battles},
              open(sys.argv[2], 'w', encoding='utf-8', newline='\n'), indent=1, sort_keys=True, ensure_ascii=False)
    print('%d Labs, %d with an Expansion reference' % (len(battles), len(ref)))
    return 0


if __name__ == '__main__':
    sys.exit(main())
