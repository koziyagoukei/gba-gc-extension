#!/usr/bin/env python3
"""Writes docs/verification/e7-lab-expected.json (M4-B1d-c, the E7 Labs L250-L284).

The expected values come from the fixtures' design (below, written from
PokeEm-expansion-CanuseJP-GC src/frontier_gc_battle.c sLabFixtures / sLabE1)
and from the Expansion references of test/battle/gc_e7_lab_reference.c
(E7LREF lines of a Frontier `make check` log), never from GC output:

  - "limits": after each planned turn of a Single Lab, what the next command
    screen offers each lead in Expansion (selectable-slot mask, Struggle, PP,
    Choice lock, Taunt timer, Torment, the Pokemon on the field). The GC's
    PH8 LIMITS line of that turn must hold the same values.
  - "hits": a damage Lab's first hit, within Expansion's 16 rolls.
  - "moves_used", "must_see", "must_not_see", "first_mover": what the plan
    was designed to show (the Expansion reference runs the same plan).

The request's version, rules and length come from the exporter test
(gc_e7_lab_export.c, E7LAB lines), as for the E1 Labs: Dolphin's request must
then equal that build. The rules written here must equal the exporter test's,
or this tool stops.

  tools/e7_lab_expected.py FRONTIER_TEST.log docs/verification/e7-lab-expected.json

M4-B1e hardening (a reference that ran no turn once printed the starting
state, and 0 comparisons passed): the tool stops, writing nothing, when
  - an E7LREF line does not parse (a field missing or empty) or comes twice;
  - a line's turns (Expansion's count of completed turns) is not its n, or is
    missing;
  - a Lab has more or fewer E7LREF lines than its plan (ref_turns x 2 sides);
  - a Lab's limit never shows in its lines (ACTIVATION below: the Choice
    lock, Taunt, Encore, Disable, Torment or the Assault Vest mask);
  - no PP of a Lab ever changes from one turn to the next;
  - a test runner result line of the "GC E7 Lab" tests is not PASS.
"""
import json
import re
import sys

SINGLE, DOUBLE, TRIPLE, ROTATION = 1, 2, 3, 4
SCRATCH, GROWL, TACKLE, WATER_GUN, ROAR, DISABLE = 10, 45, 33, 55, 46, 50
ENCORE, TORMENT, TAUNT, HARDEN = 227, 259, 269, 106
STRUGGLE = 0xFFFF  # the GC's EV_MOVE_USED for Struggle (BATTLE_MOVE_STRUGGLE; Expansion's MOVE_STRUGGLE is 165)
BLIM_DISABLED, BLIM_TAUNT = 0x04, 0x10
# RULE_*: 0xb8 = no gimmicks, no critical hits, supported moves only, fixed seed
BASE, STRICT, STRICT_ITEMS = 0xb8, 0x140, 0x200

LABS = {}

# The limit each Single reference Lab exists to show: it must be seen in the
# Lab's E7LREF lines (on either side). 'vest' = a slot with PP that is not
# selectable while no other limit is active. A limit that starts and ends in
# the same turn shows only by its cause: 'encore_used' = a lead's last move
# is Encore (L264: the encored move runs out of PP at once), 'struggle' = a
# lead is left with Struggle, 'switched' = a lead's party slot changes from
# one turn to the next (L267: Roar ends the lock in the turn it starts).
ACTIVATION = {
    250: ['choice'], 251: ['choice'], 252: ['choice'], 253: ['vest'], 254: ['taunt'], 255: ['encore'],
    256: ['disable'], 257: ['torment'], 258: ['choice', 'taunt'], 259: ['choice', 'disable'],
    260: ['choice', 'encore'], 261: ['choice', 'torment'], 262: ['encore', 'disable'], 263: ['encore', 'taunt'],
    264: ['encore_used', 'struggle'], 265: ['vest'], 266: ['encore'], 267: ['switched'], 268: ['taunt'],
}
BAD_RESULTS = ('FAIL', 'INVALID', 'ERROR', 'CRASH', 'TIMEOUT')


def lab(n, fmt, case, plan, strict=True, version=24, strict_items=True, ref_turns=0, **checks):
    LABS[n] = dict(fmt=fmt, case=case, plan=plan, strict=strict, version=version, strict_items=strict_items,
                   ref_turns=ref_turns, checks=checks)


def used(turn, move, user=(0, 0)):
    return {'turn': turn, 'user': list(user), 'move': move}


def blocked(turn, condition, user=0, move=None):
    e = {'kind': 'EV_MOVE_BLOCKED', 'turn': turn, 'user': user, 'condition': condition}
    if move is not None:
        e['move'] = move
    return e


def hit(move, user=(0, 0), target=(1, 0)):
    return {'user': list(user), 'target': list(target), 'move': move, 'first': True}


# A plan: one entry per turn, what the player picks there and the keys the GBA
# gets (Dolphin's GBA window: A = Fight, then the move, then the target; the
# cursor never stops on a dimmed move; B in the move list goes back; A on the
# command screen when every move is dimmed is Struggle; START opens the party).
# After the last planned turn the player forfeits (B on the command screen).
def t(pick, keys='A,A,A', ui=None):
    d = {'pick': pick, 'keys': keys}
    if ui:
        d['ui'] = ui
    return d


SLOT2 = 'A,DOWN,A,A'
STRUGGLE_KEYS = 'A'
SWITCH = 'START,A,A'

lab(250, SINGLE, 'Choice Band: Scratch x1.5, then locked (Growl dimmed)', [
    t('Scratch'),
    t('Scratch', 'A,DOWN,B,A,DOWN,A,A', ui='DOWN cannot reach the dimmed Growl; B goes back to the command screen'),
], ref_turns=2, hits=[hit(SCRATCH)], moves_used=[used(1, SCRATCH), used(2, SCRATCH)])
lab(251, SINGLE, 'Choice Specs: Water Gun x1.5, then locked', [t('Water Gun'), t('Water Gun', 'A,DOWN,A,A')],
    ref_turns=2, hits=[hit(WATER_GUN)], moves_used=[used(1, WATER_GUN), used(2, WATER_GUN)])
lab(252, SINGLE, 'Choice Scarf: Speed 60 x1.5 outruns 80, then locked', [t('Scratch'), t('Scratch')],
    ref_turns=2, first_mover=[{'turn': 1, 'user': [0, 0]}, {'turn': 2, 'user': [0, 0]}])
lab(253, SINGLE, 'Assault Vest: Growl never selectable; the foe\'s Water Gun on Sp. Def x1.5', [
    t('Scratch', 'A,A,A', ui='the cursor starts on Scratch: Growl (slot 1) is dimmed from the first turn'),
    t('Scratch', 'A,UP,A,A', ui='UP cannot reach Growl')],
    ref_turns=2, hits=[hit(WATER_GUN, user=(1, 0), target=(0, 0))], moves_used=[used(1, SCRATCH), used(2, SCRATCH)],
    must_not_see=[{'kind': 'EV_MOVE_USED', 'user': 0, 'move': GROWL}])
lab(254, SINGLE, 'Taunt before the player acts: its Growl fails, Growl dimmed for 2 turns, then back', [
    t('Growl'), t('Scratch', SLOT2), t('Scratch', SLOT2), t('Growl')],
    ref_turns=4, must_see=[blocked(1, BLIM_TAUNT, move=GROWL)], moves_used=[used(4, GROWL)])
lab(255, SINGLE, 'Encore before the player acts: its Scratch is replaced by Growl', [
    t('Growl'), t('Scratch', SLOT2, ui='Scratch chosen before Encore: the screen names Growl'), t('Growl')],
    ref_turns=3, moves_used=[used(2, GROWL), used(3, GROWL)],
    must_not_see=[{'kind': 'EV_MOVE_USED', 'turn': 2, 'user': 0, 'move': SCRATCH}])
lab(256, SINGLE, 'Disable before the player acts: its Growl fails, then Growl dimmed', [
    t('Growl'), t('Growl'), t('Scratch', 'A,A,A', ui='the cursor skips the disabled Growl')],
    ref_turns=3, must_see=[blocked(2, BLIM_DISABLED, move=GROWL)], moves_used=[used(3, SCRATCH)])
lab(257, SINGLE, 'Torment: Growl and Scratch by turns', [t('Growl'), t('Scratch', 'A,A,A'), t('Growl', 'A,A,A')],
    ref_turns=3, moves_used=[used(1, GROWL), used(2, SCRATCH), used(3, GROWL)])
lab(258, SINGLE, 'Choice + Taunt: locked on Growl and taunted: Struggle', [
    t('Growl'), t('Struggle', STRUGGLE_KEYS, ui='every move dimmed: A on the command screen is Struggle, no softlock')],
    ref_turns=2, moves_used=[used(1, GROWL), used(2, STRUGGLE)])
lab(259, SINGLE, 'Choice + Disable: the locked move disabled: Struggle', [t('Scratch'), t('Struggle', STRUGGLE_KEYS)],
    ref_turns=2, moves_used=[used(1, SCRATCH), used(2, STRUGGLE)])
lab(260, SINGLE, 'Choice + Encore on the same move', [t('Scratch'), t('Scratch')],
    ref_turns=2, moves_used=[used(1, SCRATCH), used(2, SCRATCH)])
lab(261, SINGLE, 'Choice + Torment: the locked move, then Struggle, then the locked move', [
    t('Scratch'), t('Struggle', STRUGGLE_KEYS), t('Scratch')],
    ref_turns=3, moves_used=[used(1, SCRATCH), used(2, STRUGGLE), used(3, SCRATCH)])
lab(262, SINGLE, 'Encore + Disable on the foe\'s only move: the foe\'s Growl fails, then Struggle', [
    t('Scratch', 'A,DOWN,DOWN,A,A'), t('Encore'), t('Disable', SLOT2), t('Scratch', 'A,DOWN,DOWN,A,A')],
    ref_turns=4, must_see=[blocked(3, BLIM_DISABLED, user=1, move=GROWL)], moves_used=[used(4, STRUGGLE, (1, 0))])
lab(263, SINGLE, 'Encore + Taunt on the foe\'s only status move: blocked, then Struggle', [
    t('Scratch', 'A,DOWN,DOWN,A,A'), t('Encore'), t('Taunt', SLOT2), t('Scratch', 'A,DOWN,DOWN,A,A')],
    ref_turns=4, must_see=[blocked(3, BLIM_TAUNT, user=1, move=GROWL)], moves_used=[used(4, STRUGGLE, (1, 0))])
lab(264, SINGLE, 'Encore while the foe\'s Growl runs out of PP: Encore ends, Struggle', [
    t('Scratch', SLOT2), t('Encore'), t('Scratch', SLOT2)],
    ref_turns=3, moves_used=[used(3, STRUGGLE, (1, 0))])
lab(265, SINGLE, 'Assault Vest with status moves only: Struggle from the first turn', [
    t('Struggle', STRUGGLE_KEYS, ui='both moves dimmed on the first command screen'), t('Struggle', STRUGGLE_KEYS)],
    ref_turns=2, moves_used=[used(1, STRUGGLE), used(2, STRUGGLE)])
lab(266, SINGLE, 'Assault Vest + Encore', [t('Scratch'), t('Scratch')],
    ref_turns=2, moves_used=[used(2, SCRATCH)])
lab(267, SINGLE, 'Roar takes the Choice holder out: the lock ends', [
    t('Scratch'), t('Scratch'), t('Growl', SLOT2, ui='Growl selectable again after the holder came back')],
    ref_turns=3, must_see=[{'kind': 'EV_DRAG_OUT', 'turn': 1}], moves_used=[used(3, GROWL)])
lab(268, SINGLE, 'The player switches out of Taunt and back: Taunt ends', [
    t('Growl'), t('switch to 2', SWITCH), t('switch to 1', SWITCH), t('Growl')],
    ref_turns=4, must_see=[blocked(1, BLIM_TAUNT, move=GROWL)], moves_used=[used(4, GROWL)])
lab(269, DOUBLE, 'Double: Choice Band beside Growl, foes with Taunt and Encore (several commands a turn)', [
    t('1: Scratch, 2: Growl')] * 4)
lab(270, TRIPLE, 'Triple: Specs, plain and Assault Vest leads, foes with Taunt, Disable, Torment', [
    t('1: Water Gun, 2: Growl, 3: Scratch')] * 4)
lab(271, SINGLE, 'Oblivious closes the gate, strict: refused by the GC (Taunt not run)', [],
    expect_refusal='BI_UNSUPPORTED_MOVE')
# PH8 LIMITS "legal" is battle_move_choice's mask: the E7 limits only. A move the
# GC does not run is dimmed by battle_command_targets (the GBA screen), not there.
lab(272, SINGLE, 'the same, not strict: Taunt cannot be chosen', [t('Scratch', 'A,A,A', ui='Taunt dimmed')] * 2,
    strict=False, strict_items=False,
    must_not_see=[{'kind': 'EV_MOVE_USED', 'user': 0, 'move': TAUNT}])
lab(273, ROTATION, 'Rotation, strict: E7 never sent, refused by the GC', [], expect_refusal='BI_UNSUPPORTED_MOVE')
lab(274, ROTATION, 'Rotation, not strict: Taunt cannot be chosen', [t('Scratch', 'A,A,A', ui='Taunt dimmed')] * 2,
    strict=False, strict_items=False, must_not_see=[{'kind': 'EV_MOVE_USED', 'user': 0, 'move': TAUNT}])
lab(277, SINGLE, 'Mental Herb closes the gate, not strict: items off, no Choice lock', [
    t('Scratch'), t('Growl', SLOT2, ui='Growl selectable: no lock')], strict=False, strict_items=False,
    limits=[{'turn': 1, 'side': 0, 'pos': 0, 'legal': 3, 'choice': 0}], moves_used=[used(2, GROWL)])
SETS = {278: (491, 'Choice Band'), 279: (180, 'Choice Specs'), 280: (418, 'Choice Scarf'), 281: (279, 'Assault Vest'),
        282: (316, 'Taunt'), 283: (426, 'Encore'), 284: (25, 'Disable')}
for n, (s, what) in SETS.items():
    lab(n, SINGLE, 'Frontier set %d (%s), strict since E7' % (s, what),
        [t('the first selectable move', 'A,A,A')] * 8)

REFUSED_ON_GBA = {
    'L275': {'format': 'Single, V23, strict items', 'gate': 'Choice Band before V24',
             'text': 'Strict items: not simulated: (the item\'s name)'},
    'L276': {'format': 'Single, V24, not strict', 'gate': 'only Taunt, behind Oblivious',
             'text': 'Lead has no supported move.'},
}


def active(r, what):
    if what == 'encore_used':
        return r['last'] == ENCORE
    if what == 'choice':
        return r['choice'] != 0
    if what in ('encore', 'disable'):
        return r[what][0] != 0
    if what == 'vest':
        quiet = not (r['choice'] or r['taunt'] or r['encore'][0] or r['disable'][0] or r['torment'])
        with_pp = sum(1 << k for k, pp in enumerate(r['pp']) if pp)
        return quiet and (with_pp & ~r['legal']) != 0
    return r[what] != 0


def read(path, problems):
    export, refused, ref, dmg = {}, {}, {}, {}
    for line in open(path, encoding='utf-8', errors='replace'):
        if ('GC E7 Lab' in line and 'E7LREF' not in line and 'E7LAB' not in line
                and any(w in line for w in BAD_RESULTS)):
            problems.append('test runner: ' + line.strip())
            continue
        m = re.search(r'E7LAB L(\d+) v=(\d+) bytes=(\d+) crc=(-?\d+) rules=(\d+) items=(\d+) e7=(\d+) by=(\d+)', line)
        if m:
            export[int(m.group(1))] = {'version': int(m.group(2)), 'bytes': int(m.group(3)),
                                       'crc': int(m.group(4)) & 0xffffffff, 'rules': int(m.group(5)),
                                       'e7': int(m.group(7)), 'by': int(m.group(8))}
            continue
        m = re.search(r'E7LAB L(\d+) refused (.*)$', line)
        if m:
            refused[int(m.group(1))] = m.group(2).strip()
            continue
        m = re.search(r'E7LREF lab=(\d+) n=(\d+) side=(\d) sel=(\d+) struggle=(\d) pp=(\d+,\d+,\d+,\d+) '
                      r'choiced=(\d+) taunt=(\d+) enc=(\d+)/(\d+) dis=(\d+)/(\d+) torment=(\d+) party=(\d+) '
                      r'last=(\d+)(?: turns=(\d+))?\s*$', line)
        if 'E7LREF ' in line and not m:
            problems.append('malformed E7LREF line: ' + line.strip())
            continue
        if m:
            g = m.groups()
            key = (int(g[0]), int(g[1]), int(g[2]))
            if key in ref:
                problems.append('L%d: E7LREF n=%d side=%d twice' % key)
            if g[15] is None:
                problems.append('L%d: E7LREF n=%d side=%d has no turns= (the battle\'s completed turns)' % key)
            elif int(g[15]) != key[1]:
                problems.append('L%d: E7LREF n=%d side=%d after %s completed turns' % (key + (g[15],)))
            ref[key] = {
                'legal': int(g[3]), 'struggle': int(g[4]), 'pp': [int(x) for x in g[5].split(',')],
                'choice': int(g[6]), 'taunt': int(g[7]), 'encore': [int(g[8]), int(g[9])],
                'disable': [int(g[10]), int(g[11])], 'torment': int(g[12]), 'entry': int(g[13]), 'last': int(g[14])}
            continue
        m = re.search(r'E7LREF_DMG lab=(\d+) roll=(\d+) dmg=(\d+)', line)
        if 'E7LREF_DMG' in line and not m:
            problems.append('malformed E7LREF_DMG line: ' + line.strip())
        if m:
            if int(m.group(2)) in dmg.get(int(m.group(1)), {}):
                problems.append('L%s: E7LREF_DMG roll=%s twice' % (m.group(1), m.group(2)))
            dmg.setdefault(int(m.group(1)), {})[int(m.group(2))] = int(m.group(3))
    return export, refused, ref, dmg


# The fields of an Expansion line the GC's PH8 LIMITS must equal. The Encore
# and Disable timers count differently (Expansion's timer falls at the end of
# the turn of the holder's own action) and are recorded, not compared.
COMPARED = ('legal', 'struggle', 'pp', 'choice', 'taunt', 'torment', 'entry')


def main():
    if len(sys.argv) != 3:
        print(__doc__)
        return 2
    problems, battles = [], {}
    export, refused, ref, dmg = read(sys.argv[1], problems)
    out = sys.argv[2]
    for (n, turn, side) in sorted(ref):
        if n not in LABS or not 1 <= turn <= LABS[n]['ref_turns']:
            problems.append('L%d: E7LREF n=%d side=%d is not in the plan' % (n, turn, side))
    for n, c in sorted(LABS.items()):
        if not c['ref_turns']:
            continue
        lines = [ref[k] for k in sorted(ref) if k[0] == n]
        if len(lines) != 2 * c['ref_turns']:
            problems.append('L%d: %d E7LREF lines, the plan has %d' % (n, len(lines), 2 * c['ref_turns']))
        sides = [[ref[(n, t, s)] for t in range(1, c['ref_turns'] + 1) if (n, t, s) in ref] for s in (0, 1)]
        for what in ACTIVATION.get(n, []):
            if what == 'switched':
                seen = any(a['entry'] != b['entry'] for side in sides for a, b in zip(side, side[1:]))
            else:
                seen = any(active(r, what) for r in lines)
            if not seen:
                problems.append('L%d: the %s limit never shows in Expansion' % (n, what))
        if not any(a['pp'] != b['pp'] for side in sides for a, b in zip(side, side[1:])):
            problems.append('L%d: no PP changed from one turn to the next' % n)
    if set(ACTIVATION) != {n for n, c in LABS.items() if c['ref_turns']}:
        problems.append('ACTIVATION does not name every reference Lab')
    for n, c in sorted(LABS.items()):
        e = export.get(n)
        if e is None:
            problems.append('L%d: no E7LAB line (refused on the GBA? %s)' % (n, refused.get(n)))
            continue
        rules = BASE | (STRICT if c['strict'] else 0) | (STRICT_ITEMS if c['strict_items'] else 0)
        if e['version'] != c['version']:
            problems.append('L%d: exporter version %d, designed %d' % (n, e['version'], c['version']))
        if e['rules'] & ~0x02 != rules:
            problems.append('L%d: exporter rules %04x, designed %04x' % (n, e['rules'], rules))
        b = {'case': c['case'], 'format': c['fmt'], 'version': e['version'], 'rules': '%04x' % e['rules'],
             'bytes': e['bytes'], 'crc': '%08x' % e['crc'], 'e7_state': e['e7'], 'e7_gate_by': e['by'],
             'uses': [], 'plan': c['plan']}
        checks = dict(c['checks'])
        if 'hits' in checks:
            hits = []
            for h in checks.pop('hits'):
                rolls = dmg.get(n, {})
                if len(rolls) != 16:
                    problems.append('L%d: no 16 Expansion rolls' % n)
                    continue
                hits.append(dict(h, damage=sorted(set(rolls.values())), reference='E7LREF_DMG lab=%d' % n))
            b['hits'] = hits
        limits = list(checks.pop('limits', []))
        for turn in range(1, c['ref_turns'] + 1):
            for side in (0, 1):
                r = ref.get((n, turn, side))
                if r is None:
                    problems.append('L%d: no E7LREF n=%d side=%d' % (n, turn, side))
                    continue
                want = {'turn': turn, 'side': side, 'pos': 0}
                want.update({k: r[k] for k in COMPARED})
                want['expansion'] = {k: r[k] for k in ('encore', 'disable', 'last')}
                limits.append(want)
        if limits:
            b['limits'] = limits
        b.update(checks)
        battles['L%d' % n] = b
    for name in REFUSED_ON_GBA:
        n = int(name[1:])
        if n not in refused:
            problems.append('%s: designed as a GBA refusal, but the exporter test built it' % name)
        else:
            REFUSED_ON_GBA[name]['exporter_text'] = refused[n]
    doc = {
        'source': 'M4-B1d-c: the fixtures\' design (tools/e7_lab_expected.py) and the Expansion references '
                  '(test/battle/gc_e7_lab_reference.c), not GC output; bytes from gc_e7_lab_export.c',
        'battle_id_base': '0x4C414200',
        'checked_items': [],
        'rules': {'00b8': 'not strict', '00ba': 'not strict, items normalised', '01f8': 'strict abilities and moves',
                  '03f8': 'strict abilities, moves and items'},
        'battles': battles,
        'refused_on_gba': REFUSED_ON_GBA,
    }
    if problems:
        print('FAIL: %d problems' % len(problems))
        for p in problems:
            print('  ' + p)
        return 1
    json.dump(doc, open(out, 'w', encoding='utf-8'), indent=1, sort_keys=True, ensure_ascii=False)
    print('wrote %s: %d Labs, %d GBA refusals' % (out, len(battles), len(REFUSED_ON_GBA)))
    return 0


if __name__ == '__main__':
    sys.exit(main())
