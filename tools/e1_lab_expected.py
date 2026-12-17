#!/usr/bin/env python3
"""Writes docs/verification/e1-lab-expected.json (M4-B1d-0d, the E1 Labs L194-L249).

The expected values come from the fixtures' design (below, written from
PokeEm-expansion-CanuseJP-GC src/frontier_gc_battle.c sLabFixtures / sLabE1)
and from the Expansion references of test/battle/gc_e1_lab_reference.c
(E1LREF lines of a Frontier `make check` log), never from GC output. Only the
request length comes from the exporter test (gc_e1_lab_export.c, E1LAB lines),
as for the V23 Labs: Dolphin's request must then equal that build. The rules
are written here and must equal the exporter test's, or this tool stops.

  tools/e1_lab_expected.py FRONTIER_TEST.log docs/verification/e1-lab-expected.json
"""
import json
import re
import sys

SINGLE, DOUBLE = 1, 2
HP, RETURN, FRUSTRATION, SCRATCH, TACKLE, FROST_BREATH = 237, 216, 218, 10, 33, 524
VEEVEE, PAPOW = 688, 679
BEAST_BOOST, ROUGH_SKIN = 224, 24
NORMAL, FIGHTING, GROUND, GHOST, FIRE, DARK = 1, 2, 5, 8, 11, 18
PHYSICAL, SPECIAL = 1, 2
NONE, UNSUPPORTED, HOOKS = 0, 1, 2
KO_STAT = 25
ATK, DEF, SPA, SPD, SPE = 0, 1, 2, 3, 4
# RULE_*: 0xb8 = no gimmicks, no critical hits, supported moves only, fixed seed
BASE, STRICT, STRICT_ITEMS = 0xb8, 0x140, 0x200

# lab: (format, version, strict, strict items, case, checks)
LABS = {}


def lab(n, fmt, case, strict=True, version=23, strict_items=False, **checks):
    LABS[n] = (fmt, version, strict, strict_items, case, checks)


IGNORE_ITEMS = 0x02  # not strict, and an item the GC cannot run: every item off (L246: Normalium Z beside Knock Off)


def hit(move, eff, ref=None, user=(0, 0), target=(1, 0)):
    return {'user': list(user), 'target': list(target), 'move': move, 'eff': eff, 'ref': ref, 'first': True}


def bb(stat, stage, turn, side=0, slot=0):
    return {'turn': turn, 'side': side, 'slot': slot, 'ability': BEAST_BOOST, 'stat': stat, 'stage': stage}


def plain(move, type_, power, cat):
    return [move, type_, power, cat, 0]


def lead(moves=None, ability=None, side=0, i=0):
    e = {'side': side, 'i': i}
    if moves:
        e['moves'] = {str(k): v for k, v in moves.items()}
    if ability:
        e['ability'] = ability
    return e


KO = lambda stat: [BEAST_BOOST, HOOKS, 1, KO_STAT, stat, 1]
UNSUP_BB = [BEAST_BOOST, UNSUPPORTED, 0, 0, 0, 0]

# Hidden Power
lab(194, SINGLE, 'Hidden Power Fire (IVs), neutral', entries=[lead({0: plain(HP, FIRE, 60, SPECIAL)})], hits=[hit(HP, 4)])
lab(195, SINGLE, 'Hidden Power Fighting, x2', entries=[lead({0: plain(HP, FIGHTING, 60, SPECIAL)})], hits=[hit(HP, 8)])
lab(196, SINGLE, 'Hidden Power Fire from Charmander: STAB', entries=[lead({0: plain(HP, FIRE, 60, SPECIAL)})], hits=[hit(HP, 4)])
lab(197, SINGLE, 'Hidden Power Fire on Squirtle: resisted', entries=[lead({0: plain(HP, FIRE, 60, SPECIAL)})], hits=[hit(HP, 2)])
lab(198, SINGLE, 'Hidden Power Ghost on Snorlax: no effect', entries=[lead({0: plain(HP, GHOST, 60, SPECIAL)})],
    no_effect=[{'user': [0, 0], 'move': HP}])
lab(199, SINGLE, 'every IV 3 (a Frontier fixed IV): Hidden Power Dark', entries=[lead({0: plain(HP, DARK, 60, SPECIAL)})],
    hits=[hit(HP, 4)])
lab(200, SINGLE, 'Normalize (unsupported) with Hidden Power, strict: refused by the core',
    entries=[lead({0: plain(HP, FIRE, 60, SPECIAL)}, [96, UNSUPPORTED, 0, 0, 0, 0])], expect_refusal='BI_UNSUPPORTED_ABILITY')
# Not strict: Normalize is not run (as before E1). The GC's hit is L194's (same stats, no STAB);
# E1LREF lab=201 is Expansion's own hit with Normalize (a difference only if it is another).
lab(201, SINGLE, 'the same, not strict: Normalize not run, Hidden Power stays Fire', strict=False,
    entries=[lead({0: plain(HP, FIRE, 60, SPECIAL)}, [96, UNSUPPORTED, 0, 0, 0, 0])], hits=[hit(HP, 4, ref=194)],
    unsupported_at_start=[[0, 0]])
# Return / Frustration
for n, move, f, power in [(202, RETURN, 255, 102), (203, RETURN, 0, 1), (204, FRUSTRATION, 0, 102), (205, FRUSTRATION, 255, 1),
                          (206, RETURN, 127, 50), (207, FRUSTRATION, 55, 80), (208, RETURN, 2, 1)]:
    lab(n, SINGLE, '%s, friendship %d: power %d' % ('Return' if move == RETURN else 'Frustration', f, power),
        entries=[dict(lead({0: plain(move, NORMAL, power, PHYSICAL)}), friendship=f)], hits=[hit(move, 4)])
lab(209, SINGLE, 'Return makes contact: Rough Skin takes 1/8 of the user\'s HP',
    entries=[dict(lead({0: plain(RETURN, NORMAL, 102, PHYSICAL)}), friendship=255)], hits=[hit(RETURN, 4)],
    ability_damage=[{'holder': [1, 0], 'target': [0, 0], 'ability': ROUGH_SKIN, 'ref': 'rough'}])
# Beast Boost
for n, stat, case in [(210, ATK, 'all equal: Attack'), (211, DEF, 'Defense = Sp. Atk: Defense'), (212, SPA, 'Sp. Atk = Sp. Def: Sp. Atk'),
                      (213, ATK, 'Attack = Speed: Attack'), (214, SPE, 'Speed one higher: Speed'), (215, SPD, 'Sp. Def highest')]:
    lab(n, SINGLE, 'Beast Boost, ' + case + '; the last knockout wins: nothing', entries=[lead(ability=KO(stat))],
        ability_stages=[bb(stat, 1, 1)], ref_stage=n)
lab(216, SINGLE, 'Swords Dance first: the raw Sp. Atk goes up, not the boosted Attack', entries=[lead(ability=KO(SPA))],
    ability_stages=[bb(SPA, 1, 2)], ref_stage=216, plan='T1 Swords Dance (slot 2), then Scratch (slot 1)')
lab(217, SINGLE, '+5 (Swords Dance x2, Meditate), a knockout: +6; at +6 nothing; the last one: nothing',
    entries=[lead(ability=KO(ATK))], ability_stages=[bb(ATK, 6, 4)], ref_stage=217,
    plan='Swords Dance, Swords Dance, Meditate, then Scratch')
lab(218, DOUBLE, 'Dazzling Gleam knocks out both foes: +2', entries=[lead(ability=KO(ATK))], ability_stages=[bb(ATK, 2, 1)],
    ref_stage=218)
lab(219, DOUBLE, '+5, then both foes: +6', entries=[lead(ability=KO(ATK))], ability_stages=[bb(ATK, 6, 4)], ref_stage=219,
    plan='Swords Dance, Swords Dance, Meditate, then Dazzling Gleam')
lab(220, DOUBLE, 'Earthquake knocks out two foes and the partner: +3', entries=[lead(ability=KO(ATK))],
    ability_stages=[bb(ATK, 3, 1)], ref_stage=220, plan='Earthquake; send in the third Pokemon')
# The gate
lab(221, SINGLE, 'Skill Swap in the foe\'s reserve, strict: refused by the core', entries=[lead(ability=UNSUP_BB)],
    expect_refusal='BI_UNSUPPORTED_ABILITY')
lab(222, SINGLE, 'the same, not strict: Beast Boost not run, no stage', strict=False, entries=[lead(ability=UNSUP_BB)],
    ability_stages=[], unsupported_at_start=[[0, 0]], ref_stage=222)
lab(223, SINGLE, 'the holder knows Power Trick: not run', strict=False, entries=[lead(ability=UNSUP_BB)], ability_stages=[],
    unsupported_at_start=[[0, 0]])
lab(224, SINGLE, 'the foe\'s Trace: not run', strict=False, entries=[lead(ability=UNSUP_BB)], ability_stages=[],
    unsupported_at_start=[[0, 0], [1, 0]], ref_stage=224)
lab(225, SINGLE, 'Neutralizing Gas in the foe\'s reserve: not run', strict=False, entries=[lead(ability=UNSUP_BB)],
    ability_stages=[], unsupported_at_start=[[0, 0], [1, 1]])
lab(226, DOUBLE, 'the partner knows Skill Swap: not run', strict=False, entries=[lead(ability=UNSUP_BB)], ability_stages=[],
    unsupported_at_start=[[0, 0]], ref_stage=226)
lab(227, SINGLE, 'the foe\'s Trace, strict: refused by the core', entries=[lead(ability=UNSUP_BB)],
    expect_refusal='BI_UNSUPPORTED_ABILITY')
# Critical-hit abilities (every GC request has RULE_NO_CRITICAL_HITS)
lab(228, SINGLE, 'Sniper: no effect, sent as NONE', entries=[lead(ability=[97, NONE, 0, 0, 0, 0])], hits=[hit(SCRATCH, 4)])
lab(229, SINGLE, 'Super Luck: NONE', entries=[lead(ability=[105, NONE, 0, 0, 0, 0])], hits=[hit(SCRATCH, 4)])
lab(230, SINGLE, 'the foe\'s Battle Armor: NONE', entries=[lead(ability=[4, NONE, 0, 0, 0, 0], side=1)], hits=[hit(SCRATCH, 2)])
lab(231, SINGLE, 'the foe\'s Shell Armor: NONE', entries=[lead(ability=[75, NONE, 0, 0, 0, 0], side=1)], hits=[hit(SCRATCH, 4)])
lab(232, SINGLE, 'Frost Breath (always critical) stays unsupported, strict: refused by the core',
    entries=[lead(ability=[97, NONE, 0, 0, 0, 0])], expect_refusal='BI_UNSUPPORTED_MOVE')
lab(233, SINGLE, 'the same, not strict: Frost Breath cannot be chosen, Scratch hits', strict=False,
    entries=[lead(ability=[97, NONE, 0, 0, 0, 0])], hits=[hit(SCRATCH, 4, ref=228)], unsupported_at_start=[])
# Request version and generation: the same Pokemon four ways
OFF = dict(entries=[lead(ability=[105, UNSUPPORTED, 0, 0, 0, 0]), lead(ability=UNSUP_BB, side=1)], ability_stages=[],
           unsupported_at_start=[[0, 0], [1, 0]])
lab(234, SINGLE, 'V22: E1 off (Hidden Power unsupported, Super Luck and Beast Boost not run)', strict=False, version=22,
    plan='Scratch (slot 2)', **OFF)
lab(235, SINGLE, 'V23 at exporter generation 1: E1 off, the B1c-3 output', strict=False, plan='Scratch (slot 2)', **OFF)
lab(236, SINGLE, 'V23 at generation 2: E1 on', strict=False,
    entries=[lead({0: plain(HP, FIRE, 60, SPECIAL)}, [105, NONE, 0, 0, 0, 0]), lead(ability=KO(ATK), side=1)],
    hits=[hit(HP, 2)], ability_stages=[bb(ATK, 1, None, side=1)], unsupported_at_start=[], plan='Hidden Power (slot 1)')
lab(237, SINGLE, 'V22, strict: refused by the core (Super Luck first)', version=22,
    entries=[lead(ability=[105, UNSUPPORTED, 0, 0, 0, 0])], expect_refusal='BI_UNSUPPORTED_ABILITY')
lab(238, SINGLE, 'Veevee Volley and Pika Papow stay unsupported; Tackle is used', strict=False,
    unsupported_moves={0: VEEVEE, 1: PAPOW}, plan='Tackle (slot 3)')
# Battle Frontier sets (CreateFacilityMon), strict abilities, moves and items
lab(239, SINGLE, 'set 0 Venusaur: Hidden Power Fire (TRAINER_PARTY_IVS(31, 30, 31, 30, 30, 31): HP Atk Def Spe SpA SpD)',
    strict_items=True, entries=[lead({3: plain(HP, FIRE, 60, SPECIAL)})], plan='Hidden Power (slot 4)')
lab(240, SINGLE, 'set 880 Klinklang: Return, friendship 255', strict_items=True,
    entries=[dict(lead({3: plain(RETURN, NORMAL, 102, PHYSICAL)}), friendship=255)], plan='Return (slot 4)')
lab(241, SINGLE, 'set 880 in the Battle Factory: Frustration, friendship 0', strict_items=True,
    entries=[dict(lead({3: plain(FRUSTRATION, NORMAL, 102, PHYSICAL)}), friendship=0)], plan='Frustration (slot 4)')
lab(242, SINGLE, 'set 1174 Buzzwole: Beast Boost on its highest raw stat', strict_items=True, set_beast=True,
    plan='Close Combat (slot 1)')
lab(243, SINGLE, 'set 1208 Inteleon: Sniper NONE', strict_items=True, entries=[lead(ability=[97, NONE, 0, 0, 0, 0])])
lab(244, SINGLE, 'set 1132 Type: Null: Battle Armor NONE and Return', strict_items=True,
    entries=[dict(lead({1: plain(RETURN, NORMAL, 102, PHYSICAL)}, [4, NONE, 0, 0, 0, 0]), friendship=255)],
    plan='Return (slot 2)')
lab(245, SINGLE, 'set 159 Pinsir, not strict: built since E1, Frustration usable', strict=False,
    entries=[dict(lead({0: plain(FRUSTRATION, NORMAL, 102, PHYSICAL)}), friendship=0)])
lab(246, SINGLE, 'set 605 Ambipom, not strict: built since E1, Return usable; items normalised', strict=False, items_off=True,
    entries=[dict(lead({0: plain(RETURN, NORMAL, 102, PHYSICAL)}), friendship=255)])
lab(247, SINGLE, 'set 159, strict: refused by the core (Storm Throw and others)',
    entries=[lead({0: plain(FRUSTRATION, NORMAL, 102, PHYSICAL)})], expect_refusal='BI_UNSUPPORTED_MOVE')
REFUSED_ON_GBA = {
    'L248': {'format': 'Single, V22', 'gate': 'set 159: no move the GC runs before V23', 'text': 'Lead has no supported move.'},
    'L249': {'format': 'Single, V22', 'gate': 'set 605: the same', 'text': 'Lead has no supported move.'},
}


def main():
    log, out = sys.argv[1], sys.argv[2]
    text = open(log, encoding='utf-8', errors='replace').read()
    built = {int(m.group(1)): m.groupdict() for m in re.finditer(
        r'E1LAB L(\d+) v=(?P<v>\d+) bytes=(?P<bytes>\d+) crc=(?P<crc>-?\d+) rules=(?P<rules>\d+)', text)}
    refused = {int(n) for n in re.findall(r'E1LAB L(\d+) refused', text)}
    dmg = {}
    for n, roll, d in re.findall(r'E1LREF_DMG lab=(\d+) roll=(\d+) dmg=(\d+)', text):
        dmg.setdefault(int(n), {})[int(roll)] = int(d)
    rough = {int(n): int(d) for n, d in re.findall(r'E1LREF_ROUGH lab=(\d+) dmg=(\d+)', text)}
    noeffect = {int(n) for n in re.findall(r'E1LREF_NOEFFECT lab=(\d+)', text)}
    stages = {int(n): [int(x) for x in s.split(',')] for n, s in re.findall(r'E1LREF_STAGE lab=(\d+) stages=(\S+)', text)}
    ents = {}
    for m in re.finditer(r'E1LABENT L(\d+) side=(\d+) i=(\d+) .*?stats=(\S+)', text):
        ents[(int(m.group(1)), int(m.group(2)), int(m.group(3)))] = [int(x) for x in m.group(4).split(',')]
    problems, battles = [], {}
    for n, (fmt, version, strict, strict_items, case, c) in sorted(LABS.items()):
        if n not in built:
            problems.append('L%d: no E1LAB line in %s' % (n, log))
            continue
        rules = BASE | (STRICT if strict else 0) | (STRICT_ITEMS if strict_items else 0) | (IGNORE_ITEMS if c.get('items_off') else 0)
        if int(built[n]['rules']) != rules or int(built[n]['v']) != version:
            problems.append('L%d: exporter test rules %04x v%s, designed %04x v%d' % (
                n, int(built[n]['rules']), built[n]['v'], rules, version))
        b = {'format': fmt, 'rules': '%04x' % rules, 'bytes': int(built[n]['bytes']), 'version': version, 'case': case,
             'uses': []}
        if 'plan' in c:
            b['plan'] = c['plan']
        for k in ('entries', 'no_effect', 'unsupported_at_start', 'expect_refusal'):
            if k in c:
                b[k] = c[k]
        if 'unsupported_moves' in c:
            b['entries'] = [{'side': 0, 'i': 0, 'unsupported_moves': {str(k): v for k, v in c['unsupported_moves'].items()}}]
        if 'hits' in c:
            b['hits'] = []
            for h in c['hits']:
                ref = h['ref'] or n
                if ref not in dmg or len(dmg[ref]) != 16:
                    problems.append('L%d: no 16 Expansion rolls for lab %d' % (n, ref))
                    continue
                h = dict(h, damage=sorted(set(dmg[ref].values())))
                h['reference'] = 'E1LREF_DMG lab=%d' % ref
                del h['ref']
                b['hits'].append(h)
        if n == 198 and n not in noeffect:
            problems.append('L198: the Expansion reference did not give "no effect"')
        if 'ability_damage' in c:
            if n not in rough:
                problems.append('L%d: no E1LREF_ROUGH' % n)
            else:
                b['ability_damage'] = [dict({k: v for k, v in a.items() if k != 'ref'}, amount=rough[n])
                                       for a in c['ability_damage']]
        if 'ability_stages' in c:
            b['checked_abilities'] = [BEAST_BOOST]
            b['ability_stages'] = c['ability_stages']
        if c.get('set_beast'):
            st = ents.get((n, 0, 0))
            if st is None:
                problems.append('L%d: no record stats' % n)
            else:
                # The record's raw stats (data, not the exporter's choice), Expansion's GetHighestStatId.
                atk, def_, spe, spa, spd = st[1], st[2], st[5], st[3], st[4]
                order = [(atk, ATK), (def_, DEF), (spa, SPA), (spd, SPD)]
                best = order[0]
                for v in order[1:]:
                    if v[0] > best[0]:
                        best = v
                stat = SPE if spe > best[0] else best[1]
                b['entries'] = [lead(ability=KO(stat))]
                b['checked_abilities'] = [BEAST_BOOST]
                b['ability_stages'] = [bb(stat, 1, None)]
                b['raw_stats'] = st
        if 'ref_stage' in c:
            r = stages.get(c['ref_stage'])
            if r is None:
                problems.append('L%d: no E1LREF_STAGE' % n)
            else:
                b['expansion_stages'] = r
                want = [0] * 5
                for s in c['ability_stages']:
                    want[s['stat']] = s['stage']
                # Expansion's end stages: E1 Labs equal; the non-strict gate Labs are the known difference.
                if n in (222, 224, 226):
                    b['known_difference'] = 'Expansion raises the stage (%s); the GC does not run Beast Boost here' % r
                else:
                    if n == 216:
                        want[ATK] = 2  # Swords Dance
                    if r != want:
                        problems.append('L%d: Expansion stages %s, designed %s' % (n, r, want))
        if n == 201 and 201 in dmg:
            # This build's Normalize leaves Hidden Power's type alone: then the GC's hit is Expansion's too.
            exp201, gc201 = sorted(set(dmg[201].values())), sorted(set(dmg.get(194, {}).values()))
            b['expansion_hit'] = exp201
            if exp201 != gc201:
                b['known_difference'] = 'Expansion with Normalize: %s' % exp201
        battles['L%d' % n] = b
    for name in REFUSED_ON_GBA:
        if int(name[1:]) not in refused:
            problems.append('%s: the exporter test built it; designed as a GBA refusal' % name)
    doc = {
        'source': 'M4-B1d-0d: the fixtures\' design (tools/e1_lab_expected.py) and the Expansion references '
                  '(test/battle/gc_e1_lab_reference.c), not GC output; bytes from gc_e1_lab_export.c',
        'battle_id_base': '0x4C414200',
        'checked_items': [502, 579, 580],
        'rules': {'00b8': 'not strict', '00ba': 'not strict, items normalised', '01f8': 'strict abilities and moves', '03f8': 'strict abilities, moves and items'},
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
