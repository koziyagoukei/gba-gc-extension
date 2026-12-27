"""The E8 checks of tools/dolphin_verify.py (M4-B1k, docs/b1k-v26-dolphin.md).

Keys of a Lab in docs/verification/e8-lab-expected.json:
  "outcomes": what Expansion leaves after each planned turn, one entry for each
      different line of Sleep Talk calls it was seen to draw:
      {"calls": [[turn, battler, move, target], ..], "turns": {"1": state, ..}}.
      The logged battle's own calls pick the entry: nothing is searched for and no
      seed is changed. A line of calls that Expansion's runs did not draw fails.
      Class A: a value the same in every outcome (fixed before Dolphin runs).
      Class B: one that depends on what was called, or at whom.
  "recovery": true: every event of the seven moves is worked out again from the
      HP, stats and rules (below) and compared; so are the HP the events show
      and the HP of the battle after each turn, for every Pokemon.
  "seen": {"player": [moves], "foe": [moves]}: moves that must have acted.
  "min_turns": a long battle must last so many.
  "talk": {"called": n, "failed": n, "not_simulated": n}: at least so many.

Class C (which moves may be drawn and how often) needs many battles: the
Expansion references N5 and E8LTARGET, and battle_e8labsim -draws on the GC core.
"""

KEYS = ('outcomes', 'recovery', 'seen', 'talk', 'min_turns')
ROOST, WISH, SPLIT, SAP, SEED, REST, TALK = 355, 273, 220, 631, 73, 156, 214
NAMES = {ROOST: 'roost', WISH: 'wish', SPLIT: 'pain_split', SAP: 'strength_sap', SEED: 'leech_seed', REST: 'rest',
         TALK: 'sleep_talk'}
AIMED = (SPLIT, SAP, SEED)          # single-target moves whose foe Sleep Talk draws
BEFF_SLEEP_TALK = 29                # EV_FAIL's condition: the drawn move is not simulated
BST_SLEEP = 5
GAME_STATUS = ((0x07, 5), (0x08, 1), (0x10, 3), (0x20, 6), (0x40, 4), (0x80, 2))  # status1 bits -> BST_*


def game_status(value):
    """(BST_* kind, sleep turns left) of the game's status1."""
    for bits, kind in GAME_STATUS:
        if value & bits:
            return kind, value & 7 if kind == BST_SLEEP else 0
    return 0, 0


def talks(b, kinds):
    """Every Sleep Talk used: dict(turn, battler, move called (0: none), target battler, result)."""
    out = []
    used, ev = kinds['EV_MOVE_USED'], b.events
    for i, e in enumerate(ev):
        if e['kind'] != used or e['move'] != TALK:
            continue
        t = {'turn': e['turn'], 'battler': e['user'] + 2 * e['uslot'], 'move': 0, 'target': None, 'result': 'failed'}
        n = ev[i + 1] if i + 1 < len(ev) else None
        if n and n['kind'] == used and (n['user'], n['uslot'], n['turn']) == (e['user'], e['uslot'], e['turn']):
            after = ev[i + 2] if i + 2 < len(ev) else None
            t.update(move=n['move'], target=n['target'] + 2 * n['tslot'], result='called')
            if after and after['kind'] == kinds['EV_FAIL']:
                t['result'] = 'not_simulated' if after['condition'] == BEFF_SLEEP_TALK else 'called_failed'
        out.append(t)
    return out


def played(b, kinds):
    """The turns played: the turn of a forfeit is not one."""
    given_up = {e['turn'] for e in b.events if e['kind'] == kinds['EV_FORFEIT']}
    return max((s['turn'] for s in b.states if s['turn'] not in given_up), default=0)


def by_turn(items, key='turn'):
    out = {}
    for x in items:
        out.setdefault(x[key], []).append(x)
    return out


def flat(turn):
    """One turn's state in Expansion as {name: value}, in the GC's terms."""
    out = {}
    for m in turn['mons']:
        who = 'mon %d:%d ' % (m['side'], m['slot'])
        kind, sleep = game_status(m['status'])
        out[who + 'hp'] = m['hp']
        out[who + 'status'] = kind
        out[who + 'sleep'] = sleep
    for p in turn['pos']:
        who = 'battler %d ' % p['b']
        out[who + 'slot'] = p['slot']
        if p['slot'] < 0:
            continue
        pp = [m['pp'] for m in turn['mons'] if (m['side'], m['slot']) == (p['b'] & 1, p['slot'])][0]
        out.update({who + 'pp': pp, who + 'atk': p['atk'], who + 'def': p['def'], who + 'last': p['last']})
        if not turn['end']:  # nothing is chosen after the battle
            out.update({who + 'sel': p['sel'], who + 'choice': p['choice'], who + 'taunt': p['taunt']})
    return out


def observed(b, turn, battlers):
    """The same names from the PH8 STATE and PH8 LIMITS lines, the last of the turn."""
    out = {}
    for s in b.states:
        if s['turn'] != turn:
            continue
        who = 'mon %d:%d ' % (s['side'], s['entry'])
        kind = 0 if s['fainted'] else s['status'] & 0xff
        out[who + 'hp'], out[who + 'status'] = s['hp'], kind
        out[who + 'sleep'] = s['status'] >> 8 & 0xff if kind == BST_SLEEP else 0
        if s['pos'] >= 0:
            who = 'battler %d ' % (s['side'] + 2 * s['pos'])
            out[who + 'slot'] = -1 if s['fainted'] else s['entry']
            out[who + 'atk'], out[who + 'def'] = s['stages'][0], s['stages'][1]
    for l in b.limits:
        if l['turn'] == turn:
            who = 'battler %d ' % (l['side'] + 2 * l['pos'])
            out.update({who + 'pp': l['pp'], who + 'sel': l['legal'], who + 'choice': l['choice'],
                        who + 'taunt': l['taunt'], who + 'last': l['last']})
    for n in range(battlers):
        out.setdefault('battler %d slot' % n, -1)
    return out


def check_outcomes(b, exp, kinds, problems, tally):
    outcomes = exp['outcomes']
    if any(e['kind'] == kinds['EV_MISS'] for e in b.events):
        problems.append('a move missed: Expansion\'s all landed, the plan is not comparable')
        return
    double = exp['format'] == 2
    calls = [[t['turn'], t['battler'], t['move'], t['target'] if double and t['move'] in AIMED else -1]
             for t in talks(b, kinds) if t['move']]
    picked = [o for o in outcomes
              if [c[:3] + [c[3] if double and c[2] in AIMED else -1] for c in o['calls']] == calls]
    if len(picked) != 1:
        problems.append('Sleep Talk calls %s: %d of Expansion\'s %d outcomes have them' % (calls, len(picked), len(outcomes)))
        return
    planned = sorted(int(t) for t in picked[0]['turns'])
    last = played(b, kinds)
    if last < planned[-1]:
        problems.append('%d turns logged, the plan has %d' % (last, planned[-1]))
    everywhere = {t: [flat(o['turns'][str(t)]) for o in outcomes] for t in planned}
    for t in planned:
        want = flat(picked[0]['turns'][str(t)])
        got = observed(b, t, 4 if double else 2)
        for name, value in sorted(want.items()):
            same = all(name in o and o[name] == value for o in everywhere[t])
            tally['A' if same else 'B'] += 1
            if got.get(name) != value:
                problems.append('turn %d %s: %s, Expansion %s' % (t, name, got.get(name), value))


def scaled(stat, stage):
    return stat * (2 + stage) // 2 if stage >= 0 else stat * 2 // (2 - stage)


def check_recovery(b, kinds, entries, problems, tally):
    """Works the seven moves out again (docs/b1h-e8-reference.md 2). Returns {side: moves that acted}."""
    k, acted, turn = kinds, {0: set(), 1: set()}, 0
    hp = {who: e['hp'] for who, e in entries.items()}
    top = {who: e['stats'][0] for who, e in entries.items()}
    attack = {who: e['stats'][1] for who, e in entries.items()}
    at = {(s, i): i for s in (0, 1) for i in range({1: 1, 2: 2}.get(b.request['format'], 3))}
    stage, wish = {}, {}          # (side, entry) -> Attack stage; position -> (turn used, HP)
    rested = sap = average = drain = None
    hp_kinds = {k['EV_' + n] for n in (
        'DAMAGE', 'RECOIL', 'RESIDUAL', 'HEAL', 'DRAIN', 'CONFUSION_HIT', 'SUBSTITUTE', 'ABILITY_DAMAGE', 'WEATHER_DAMAGE',
        'TERRAIN_HEAL', 'ITEM_HEAL', 'ITEM_DAMAGE', 'HP_SHARE')}

    def want(what, got, value):
        tally['recovery'] += 1
        if got != value:
            problems.append('turn %d %s: %s, worked out %s' % (turn, what, got, value))

    for turn, events in sorted(by_turn(b.events).items()):
        for i, e in enumerate(events):
            t, u = (e['target'], e['tslot']), (e['user'], e['uslot'])
            m, after = e['move'], events[i + 1] if i + 1 < len(events) else None
            if e['kind'] == k['EV_SEND_OUT']:
                at[t] = e['battler']
                stage[(t[0], at[t])] = 0
            elif e['kind'] == k['EV_MOVE_USED']:
                rested = sap = average = None
                if m == WISH and not (after and after['kind'] == k['EV_FAIL']):
                    wish[u] = (turn, top[(u[0], at[u])] // 2)
            if t not in at:
                continue
            who = (t[0], at[t])
            if e['kind'] == k['EV_STAGE'] and e['stat'] == 0:
                if m == SAP:
                    sap = scaled(attack[who], stage.get(who, 0))
                stage[who] = e['stage']
            if e['kind'] == k['EV_STATUS'] and m == REST:
                rested = who if e['condition'] == BST_SLEEP else None
            if e['kind'] not in hp_kinds:
                continue
            before = hp[who]

            def healed(amount):
                return None if amount is None else min(top[who], before + amount)

            if m == ROOST and e['kind'] == k['EV_HEAL']:
                want('Roost', e['hp_after'], healed(top[who] // 2))
                acted[t[0]].add(m)
            elif m == REST and e['kind'] == k['EV_HEAL']:
                want('Rest', (e['hp_after'], rested), (top[who], who))
                acted[t[0]].add(m)
            elif m == WISH and e['kind'] == k['EV_HEAL']:
                used, amount = wish.pop(t, (None, None))
                want('Wish', (e['hp_after'], turn), (healed(amount), used + 1 if used else None))
                acted[t[0]].add(m)
            elif m == SPLIT and e['kind'] == k['EV_HP_SHARE']:
                if t == u and after and after['kind'] == e['kind']:
                    other = (after['target'], after['tslot'])
                    average = (before + hp[(other[0], at[other])]) // 2
                want('Pain Split', e['hp_after'], None if average is None else max(1, min(top[who], average)))
                acted[u[0]].add(m)
            elif m == SAP and e['kind'] == k['EV_HEAL']:
                want('Strength Sap', e['hp_after'], healed(sap))
                acted[t[0]].add(m)
            elif m == SEED and e['kind'] == k['EV_RESIDUAL']:
                drain = max(1, top[who] // 8)
                want('Leech Seed', e['hp_after'], max(0, before - drain))
                acted[u[0]].add(m)
            elif m == SEED and e['kind'] == k['EV_DRAIN']:
                want('Leech Seed\'s heal', e['hp_after'], healed(drain))
            hp[who] = e['hp_after']
        for s in [s for s in b.states if s['turn'] == turn][-len(entries):]:
            tally['shown_hp'] += 1
            who = (s['side'], s['entry'])
            if hp[who] != s['hp']:
                problems.append('turn %d: the events leave %d:%d at %d HP, the battle at %d' % ((turn,) + who + (hp[who], s['hp'])))
                hp[who] = s['hp']
    return acted


def check(b, exp, kinds, entries, problems, tally):
    if 'outcomes' in exp:
        check_outcomes(b, exp, kinds, problems, tally)
    acted = None
    if exp.get('recovery'):
        acted = check_recovery(b, kinds, entries, problems, tally)
    last = played(b, kinds)
    if last < exp.get('min_turns', 0):
        problems.append('%d turns, at least %d planned' % (last, exp['min_turns']))
    all_talks = talks(b, kinds)
    for t in all_talks:
        tally['talk_' + t['result']] = tally.get('talk_' + t['result'], 0) + 1
        if t['result'] == 'called' and t['move'] == TALK:
            problems.append('turn %d: Sleep Talk called itself' % t['turn'])
    for side, moves in enumerate((exp.get('seen', {}).get('player', []), exp.get('seen', {}).get('foe', []))):
        for m in moves:
            ok = m in acted[side] if m != TALK else any(t['battler'] & 1 == side and t['move'] for t in all_talks)
            if not ok:
                problems.append('%s of the %s never acted' % (NAMES[m], ('player', 'foe')[side]))
    for result, least in exp.get('talk', {}).items():
        got = sum(1 for t in all_talks if t['result'] == result)
        if got < least:
            problems.append('Sleep Talk %s %d times, at least %d planned' % (result, got, least))
