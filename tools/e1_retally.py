#!/usr/bin/env python3
"""M4-B1d-0c re-tally (docs/b1d0-e1-spec.md 10): the strict coverage of the
2,040 Frontier sets before and after E1, from two SBDB dumps of
test/battle/gc_strict_blockers_dump.c under the same conditions (V23, Single,
level 50, IVs 31, against Snorlax / Immunity / Tackle).

  tools/e1_retally.py BASE_SBDB NEW_SBDB [--predicted 29]

`sa` (strict everything) is measured by FrontierGcBattle_TestExport, so it
follows the exporter generation. The `u=` and `acls=` columns come from the
per-move and per-ability probes, which have no Pokemon and no battle: they
still show the E1 moves and abilities as unsupported, and are read here only
to name the blockers that remain.
Prints totals, every set that changed (with its E1 elements), sets that got
worse (must be none), E1 sets that stayed blocked with their other blockers,
and the gain per E1 element. Exit 1 if a set got worse, a set is missing, or
a changed set has no E1 element.
"""
import argparse
import re
import sys

E1_MOVES = {237: "HiddenPower", 216: "Return", 218: "Frustration"}
E1_ABILITIES = {224: "BeastBoost", 4: "BattleArmor", 75: "ShellArmor", 97: "Sniper", 105: "SuperLuck"}
LINE = re.compile(r"SBDB set=(\d+) (.*)")


def parse(path):
    sets = {}
    for line in open(path, errors="replace"):
        m = LINE.search(line)
        if not m:
            continue
        f = dict(re.findall(r"(\w+)=(\S+)", m[2]))
        sets[int(m[1])] = f
    return sets


def e1_of(f, moves_ids, ability_ids):
    moves = [int(x) for x in f["m"].split(",")]
    out = [moves_ids[m] for m in moves if m in moves_ids]
    ab = int(f["ab"])
    if ab in ability_ids:
        out.append(ability_ids[ab])
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("base")
    ap.add_argument("new")
    ap.add_argument("--predicted", type=int, default=29)
    ap.add_argument("--hp", type=int, default=237)
    ap.add_argument("--return-move", type=int, default=216)
    ap.add_argument("--frustration", type=int, default=218)
    ap.add_argument("--abilities", default="", help="NAME:ID,... (ability ids of this build)")
    a = ap.parse_args()
    moves_ids = {a.hp: "HiddenPower", a.return_move: "Return", a.frustration: "Frustration"}
    ability_ids = dict(E1_ABILITIES)
    if a.abilities:
        ability_ids = {int(x.split(":")[1]): x.split(":")[0] for x in a.abilities.split(",")}
    b, n = parse(a.base), parse(a.new)
    bad = []
    if len(b) != 2040 or len(n) != 2040:
        bad.append(f"sets: base {len(b)}, new {len(n)}, want 2040")
    tot = {k: [0, 0] for k in ("built", "si", "sa")}
    for sid in b:
        for k in tot:
            tot[k][0] += int(b[sid][k])
    for sid in n:
        for k in tot:
            tot[k][1] += int(n[sid][k])
    for k, (x, y) in tot.items():
        print(f"{k}: {x} -> {y} ({y - x:+d})")
    improved, worse, gain, newly_built = [], [], {}, []
    for sid in sorted(set(b) & set(n)):
        x, y = int(b[sid]["sa"]), int(n[sid]["sa"])
        changed = [k for k in ("built", "si", "ist", "iwhy", "icls") if b[sid][k] != n[sid][k]]
        if changed:
            # Allowed only for a set the exporter could not build before because
            # its only runnable moves are E1 moves (no move ran: NoMoves).
            if b[sid]["built"] == "0" and n[sid]["built"] == "1" and e1_of(n[sid], moves_ids, ability_ids):
                newly_built.append((sid, " ".join(f"{k} {b[sid][k]}->{n[sid][k]}" for k in changed)))
            else:
                bad.append(f"set {sid}: " + " ".join(f"{k} {b[sid][k]}->{n[sid][k]}" for k in changed))
        if y < x:
            worse.append(sid)
        if y > x:
            e1 = e1_of(n[sid], moves_ids, ability_ids)
            improved.append((sid, n[sid]["sp"], e1))
            if not e1:
                bad.append(f"set {sid}: improved without an E1 element")
            for name in e1:
                gain[name] = gain.get(name, 0) + 1
    print(f"newly built sets (E1 moves were their only runnable moves): {len(newly_built)}")
    for sid, what in newly_built:
        print(f"  set {sid}: {what}")
    print(f"improved sets: {len(improved)} (predicted at most {a.predicted})")
    for sid, sp, e1 in improved:
        print(f"  set {sid} species {sp}: {'+'.join(e1)}")
    print("gain per E1 element (a set with two counts for both): " +
          ", ".join(f"{k} {v}" for k, v in sorted(gain.items())))
    print(f"worse sets: {len(worse)} {worse[:20]}")
    if worse:
        bad.append(f"{len(worse)} sets got worse")
    still = []
    for sid in sorted(n):
        e1 = e1_of(n[sid], moves_ids, ability_ids)
        if e1 and int(n[sid]["sa"]) == 0:
            moves = [int(x) for x in n[sid]["m"].split(",")]
            u = [int(x) for x in n[sid]["u"].split(",")]
            other = [f"move{m}:u{v}" for m, v in zip(moves, u) if m and v and m not in moves_ids]
            ab = int(n[sid]["ab"])
            if int(n[sid]["acls"]) == 1 and ab not in ability_ids:
                other.append(f"ability{ab}")
            if ab == 224 and int(n[sid]["acls"]) == 1:
                other.append("BeastBoost(acls is the per-ability probe, before the battle gate)")
            if n[sid]["si"] == "0":
                other.append(f"item{n[sid]['it']}")
            if n[sid]["built"] == "0":
                other.append("not built")
            still.append((sid, e1, other))
    print(f"E1 sets still not strict-complete: {len(still)}")
    for sid, e1, other in still[:400]:
        print(f"  set {sid}: E1 {'+'.join(e1)}; other blockers {' '.join(other) or '(none found: check)'}")
    if len(improved) > a.predicted:
        print(f"NOTE more improved sets than predicted ({len(improved)} > {a.predicted})")
    for msg in bad[:40]:
        print("FAIL " + msg)
    print(f"E1_RETALLY {'PASS' if not bad else 'FAIL'}")
    return 0 if not bad else 1


if __name__ == "__main__":
    sys.exit(main())
