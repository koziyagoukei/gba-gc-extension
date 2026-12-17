#!/usr/bin/env python3
"""M4-B1d-0c old-output check (docs/b1d0-e1-spec.md 9).

Compares the request hashes printed by the Frontier test
test/battle/gc_e1_compat_hash.c in a build before E1 (BASE, frontier-gc-m4b1d0)
and in the E1 build (NEW):

  * every Frontier set, V11..V22: same hash, same built / item state;
  * every Frontier set, V23 at generation 1 (NEW) = V23 in BASE;
  * every Frontier set, V23 at generation 2 (NEW): a different hash is allowed
    only for a set with an E1 element (e1 bits != 0), listed;
  * every Lab fixture (its own version, generation 2 and 1) and every debug
    fixture: same hash; each case built twice in one run gave the same hash;
  * enough cases ran: 2,040 sets x 13 versions, all Labs, 104 debug fixtures.

  tools/e1_compat_diff.py BASE.txt NEW.txt [--sets 2040] [--labs 193]
Exit 0 only if every check holds.
"""
import argparse
import re
import sys

SET = re.compile(r"E1H set=(\d+) e1=(\d+) n=(\d+) b=(\d+) i=(\d+) h=([-\d,]+)")
G1 = re.compile(r"E1H_G1 set=(\d+) h=(-?\d+)")
LAB = re.compile(r"E1H_LAB lab=(\d+) det=(\d) b=(\d) h=(-?\d+)(?: g1=(-?\d+))?")
FIX = re.compile(r"E1H_FIX v=(\d+) f=(\d+) e=(\d+) det=(\d) b=(\d) h=(-?\d+)")
VERSIONS = list(range(11, 24))
E1_NAMES = {1: "HiddenPower", 2: "Return", 4: "Frustration", 8: "BeastBoost", 16: "CritAbility"}


def parse(path):
    sets, g1, labs, fixes = {}, {}, {}, {}
    with open(path, errors="replace") as f:
        for line in f:
            m = SET.search(line)
            if m:
                sid = int(m[1])
                if sid in sets:
                    raise SystemExit(f"{path}: set {sid} twice")
                hashes = [int(x) for x in m[6].split(",")]
                sets[sid] = dict(e1=int(m[2]), n=int(m[3]), b=m[4], i=m[5], h=hashes)
                continue
            m = G1.search(line)
            if m:
                g1[int(m[1])] = int(m[2])
                continue
            m = LAB.search(line)
            if m:
                labs[int(m[1])] = dict(det=int(m[2]), b=int(m[3]), h=int(m[4]),
                                       g1=int(m[5]) if m[5] is not None else None)
                continue
            m = FIX.search(line)
            if m:
                fixes[(int(m[1]), int(m[2]), int(m[3]))] = dict(det=int(m[4]), b=int(m[5]), h=int(m[6]))
    return sets, g1, labs, fixes


def bits(e1):
    return "+".join(name for bit, name in E1_NAMES.items() if e1 & bit) or "-"


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("base")
    ap.add_argument("new")
    ap.add_argument("--sets", type=int, default=2040)
    ap.add_argument("--labs", type=int, default=193)
    a = ap.parse_args()
    bs, _, bl, bf = parse(a.base)
    ns, ng1, nl, nf = parse(a.new)
    bad = []

    def need(cond, msg):
        if not cond:
            bad.append(msg)

    need(len(bs) == a.sets, f"base: {len(bs)} sets, want {a.sets}")
    need(len(ns) == a.sets, f"new: {len(ns)} sets, want {a.sets}")
    need(len(ng1) == a.sets, f"new: {len(ng1)} generation-1 lines, want {a.sets}")
    # Labs added after BASE (M4-B1d-0d: L194-) are new, not compared; every BASE Lab must be equal.
    need(len(bl) >= a.labs and len(nl) >= len(bl), f"labs: base {len(bl)}, new {len(nl)}, want >= {a.labs}")
    need(all(lab in nl for lab in bl), "labs: a BASE Lab is missing in new")
    need(len(bf) == 104 and len(nf) == 104, f"debug fixtures: base {len(bf)}, new {len(nf)}, want 104")

    old_same = old_diff = 0
    v23_same = v23_diff = 0
    v23_diff_sets = []
    state_changes = []
    for sid in sorted(set(bs) | set(ns)):
        b, n = bs.get(sid), ns.get(sid)
        if b is None or n is None:
            bad.append(f"set {sid}: missing in {'base' if b is None else 'new'}")
            continue
        need(b["e1"] == n["e1"], f"set {sid}: E1 bits differ")
        need(len(b["h"]) == 13 and n["n"] == 14, f"set {sid}: hash count base {len(b['h'])} new n={n['n']}")
        for k in range(12):  # V11..V22
            if b["h"][k] == n["h"][k] and b["b"][k] == n["b"][k] and b["i"][k] == n["i"][k]:
                old_same += 1
            else:
                old_diff += 1
                bad.append(f"set {sid} V{VERSIONS[k]}: old output changed")
        need(ng1.get(sid) == b["h"][12], f"set {sid}: V23 generation 1 differs from the base V23")
        if n["h"][12] == b["h"][12]:
            v23_same += 1
        else:
            v23_diff += 1
            v23_diff_sets.append(sid)
            if not n["e1"]:
                bad.append(f"set {sid}: V23 changed without an E1 element")
        if (b["b"][12], b["i"][12]) != (n["b"][12], n["i"][12]):
            state_changes.append((sid, b["b"][12] + b["i"][12], n["b"][12] + n["i"][12], bits(n["e1"])))

    lab_same = 0
    for lab, b in sorted(bl.items()):
        n = nl.get(lab)
        if n is None:
            bad.append(f"lab {lab}: missing in new")
            continue
        need(b["det"] == 1 and n["det"] == 1, f"lab {lab}: not repeatable")
        need(n["h"] == b["h"] and n["b"] == b["b"], f"lab {lab}: changed")
        need(n["g1"] == b["h"], f"lab {lab}: generation 1 differs")
        lab_same += n["h"] == b["h"]
    fix_same = 0
    for key, b in sorted(bf.items()):
        n = nf.get(key)
        if n is None:
            bad.append(f"fixture {key}: missing in new")
            continue
        need(b["det"] == 1 and n["det"] == 1, f"fixture {key}: not repeatable")
        need(n["h"] == b["h"] and n["b"] == b["b"], f"fixture {key}: changed")
        fix_same += n["h"] == b["h"]

    e1_sets = sum(1 for s in ns.values() if s["e1"])
    print(f"sets={len(ns)} V11-V22 compared={old_same + old_diff} same={old_same} changed={old_diff}")
    print(f"V23 generation 1 = base V23: {sum(1 for s in bs if ng1.get(s) == bs[s]['h'][12])}/{len(bs)}")
    print(f"V23 generation 2: same={v23_same} changed={v23_diff} (sets with an E1 element: {e1_sets})")
    by_kind = {}
    for sid in v23_diff_sets:
        by_kind[bits(ns[sid]["e1"])] = by_kind.get(bits(ns[sid]["e1"]), 0) + 1
    for k, v in sorted(by_kind.items()):
        print(f"  changed V23 by E1 element: {k}: {v}")
    print(f"V23 built/item state changes: {len(state_changes)}")
    for sid, before, after, kind in state_changes:
        print(f"  set {sid}: {before} -> {after} ({kind})")
    print(f"labs={len(nl)} (base {len(bl)}, new {len(nl) - len(bl)}) same={lab_same}; debug fixtures={len(nf)} same={fix_same}")
    print("changed V23 sets: " + ",".join(str(s) for s in v23_diff_sets))
    for msg in bad[:40]:
        print("FAIL " + msg)
    print(f"E1_COMPAT {'PASS' if not bad else 'FAIL'} problems={len(bad)}")
    return 0 if not bad else 1


if __name__ == "__main__":
    sys.exit(main())
