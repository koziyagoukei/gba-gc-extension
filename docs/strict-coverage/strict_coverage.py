#!/usr/bin/env python3
"""Strict-coverage blocker database for the 2,040 Battle Frontier sets (V23).

Input: the output of the Frontier test "GC strict blockers dump" (SBDB lines,
test/battle/gc_strict_blockers_dump.c on frontier branch
claude/project-thread-lqmset) and a Frontier checkout for the constant names.
Joins docs/item-mechanics/{frontier,items}.csv and
docs/ability-mechanics/abilities.csv, so names and tags come from the existing
catalogues rather than a second copy.

  python3 -I docs/strict-coverage/strict_coverage.py LOG FRONTIER_CHECKOUT OUTDIR

Writes OUTDIR/sets.jsonl, sets.csv, elements.csv, families.csv, combos.csv,
summary.json. Fails (exit 1) if the log is incomplete: not 17 chunks of 120,
not 2,040 distinct sets, a chunk total that differs from its lines, or an
inferred strict result that differs from the measured one.
"""
import csv, json, re, sys, collections, itertools, os

UNSUP = {1: "EFFECT", 2: "SECONDARY", 4: "PRIORITY", 8: "TARGET", 16: "STATUS_MOVE", 32: "MULTI_HIT",
         64: "OTHER", 128: "EMPTY"}
FGC = {0: "NOT_SENT", 1: "SIMULATED", 2: "OFF_ITEM", 3: "OFF_ABILITY"}
BACLASS = {0: "NONE", 1: "UNSUPPORTED", 2: "HOOKS"}
BICLASS = {0: "NONE", 1: "UNSUPPORTED", 2: "RECORDS", 9: "NOT_BUILT"}
EXPECTED = {"built": 1996, "items": 1195, "strictItems": 1195, "strictAll": 133}

# Candidate feature groups (docs/strict-coverage/README.md section 6). Each
# names elements that one mechanism of the GC core or the exporter would
# unlock together. A name not blocking any set is ignored.
BUNDLES = [
    ("E1_exporter_only", "Exporter only: static power/type (Hidden Power, Return, Frustration), Beast Boost as KO_STAT of the static highest stat, crit-only abilities under RULE_NO_CRITICAL_HITS",
     "MOVE_HIDDEN_POWER MOVE_RETURN MOVE_FRUSTRATION ABILITY_BEAST_BOOST ABILITY_BATTLE_ARMOR ABILITY_SHELL_ARMOR ABILITY_SNIPER ABILITY_SUPER_LUCK"),
    ("E2_field_modifiers", "V15/V16 weather and terrain predicates: Quark Drive, Protosynthesis (field activation), Flower Gift; Booster Energy",
     "ABILITY_QUARK_DRIVE ABILITY_PROTOSYNTHESIS ABILITY_FLOWER_GIFT ITEM_BOOSTER_ENERGY"),
    ("E3_hit_triggers", "V22/V23 hit facts: abilities that raise stages when hit or absorb a type",
     "ABILITY_WEAK_ARMOR ABILITY_STAMINA ABILITY_JUSTIFIED ABILITY_RATTLED ABILITY_WATER_COMPACTION ABILITY_STEAM_ENGINE "
     "ABILITY_THERMAL_EXCHANGE ABILITY_ANGER_POINT ABILITY_ANGER_SHELL ABILITY_COTTON_DOWN ABILITY_SAP_SIPPER ABILITY_STORM_DRAIN "
     "ABILITY_LIGHTNING_ROD ABILITY_MOTOR_DRIVE ABILITY_WELL_BAKED_BODY ABILITY_EARTH_EATER ABILITY_DEFIANT ABILITY_COMPETITIVE"),
    ("E4_move_flag_modifiers", "V13 modifiers with a move-flag / effectiveness / full-HP predicate",
     "ABILITY_IRON_FIST ABILITY_STRONG_JAW ABILITY_TOUGH_CLAWS ABILITY_SHARPNESS ABILITY_RECKLESS ABILITY_MEGA_LAUNCHER ABILITY_PUNK_ROCK "
     "ABILITY_BULLETPROOF ABILITY_TINTED_LENS ABILITY_SOLID_ROCK ABILITY_FILTER ABILITY_PRISM_ARMOR ABILITY_MULTISCALE ABILITY_FLUFFY "
     "ABILITY_HEATPROOF ABILITY_ANALYTIC ABILITY_SHADOW_SHIELD"),
    ("E5_thaw_user", "one move flag: the user thaws (MoveThawsUser)",
     "MOVE_SCALD MOVE_FLARE_BLITZ MOVE_SACRED_FIRE MOVE_SCORCHING_SANDS MOVE_MATCHA_GOTCHA MOVE_STEAM_ERUPTION MOVE_PYRO_BALL MOVE_FLAME_WHEEL MOVE_FUSION_FLARE"),
    ("E6_damage_formula", "new damage-formula inputs: stat source, weight, stage-based power, effectiveness override, ignore stages",
     "MOVE_PSYSHOCK MOVE_SECRET_SWORD MOVE_BODY_PRESS MOVE_FOUL_PLAY MOVE_STORED_POWER MOVE_POWER_TRIP MOVE_FREEZE_DRY MOVE_FACADE "
     "MOVE_GRASS_KNOT MOVE_LOW_KICK MOVE_HEAVY_SLAM MOVE_HEAT_CRASH MOVE_DARKEST_LARIAT MOVE_SACRED_SWORD MOVE_CHIP_AWAY"),
    ("E7_action_limits", "B1d: legal-action re-evaluation (Choice items, Assault Vest) with Taunt and Encore",
     "ITEM_ASSAULT_VEST ITEM_CHOICE_SCARF ITEM_CHOICE_BAND ITEM_CHOICE_SPECS MOVE_TAUNT MOVE_ENCORE MOVE_DISABLE MOVE_TORMENT"),
    ("E7a_B1d_items_only", "B1d as written: Choice items and Assault Vest only",
     "ITEM_ASSAULT_VEST ITEM_CHOICE_SCARF ITEM_CHOICE_BAND ITEM_CHOICE_SPECS ITEM_QUICK_CLAW ITEM_CUSTAP_BERRY"),
    ("E8_self_heal", "healing and sleep moves on the existing HEAL/status records",
     "MOVE_ROOST MOVE_REST MOVE_SLEEP_TALK MOVE_WISH MOVE_PAIN_SPLIT MOVE_STRENGTH_SAP MOVE_LEECH_SEED"),
    ("E9_hazards", "side conditions: entry hazards, their removal and Heavy-Duty Boots",
     "MOVE_STEALTH_ROCK MOVE_SPIKES MOVE_TOXIC_SPIKES MOVE_STICKY_WEB MOVE_RAPID_SPIN MOVE_MORTAL_SPIN MOVE_DEFOG MOVE_COURT_CHANGE ITEM_HEAVY_DUTY_BOOTS"),
    ("E10_priority_peek", "the foe's chosen action and turn-one checks",
     "MOVE_SUCKER_PUNCH MOVE_THUNDERCLAP MOVE_FAKE_OUT MOVE_FIRST_IMPRESSION ABILITY_PRANKSTER"),
    ("E11_switch_out_pp", "switch-out hooks and PP pressure",
     "ABILITY_REGENERATOR ABILITY_NATURAL_CURE ABILITY_PRESSURE"),
]


def first_names(path, prefix):
    by_value = {}
    text = re.sub(r"/\*.*?\*/", "", open(path, encoding="utf-8").read(), flags=re.S)
    values, nxt = {}, 0
    for line in text.splitlines():
        line = line.split("//")[0].strip()
        m = re.match(r"([A-Z][A-Z0-9_]*)\s*(?:=\s*([^,]+))?,?\s*$", line) or \
            re.match(r"#define\s+([A-Z][A-Z0-9_]*)\s+\(?([\w\s+\-]+?)\)?\s*$", line)
        if not m:
            continue
        name, expr = m.group(1), m.group(2)
        if expr is None:
            value = nxt
        else:
            try:
                value = eval(re.sub(r"[A-Z_][A-Z0-9_]*", lambda t: repr(values.get(t.group(0))), expr.strip()))
            except Exception:
                continue
            if not isinstance(value, int):
                continue
        values.setdefault(name, value)
        if name.startswith(prefix):
            by_value.setdefault(value, name)
            nxt = value + 1
        elif expr is not None or line.endswith(","):
            nxt = value + 1
    return by_value


def jp_names(path_glob_files, key_prefix):
    names = {}
    for path in path_glob_files:
        cur = None
        for line in open(path, encoding="utf-8"):
            m = re.match(r"\s*\[(%s\w+)\]\s*=" % key_prefix, line)
            if m:
                cur = m.group(1)
                continue
            m = re.search(r"\.(?:name|speciesName)\s*=\s*(?:COMPOUND_STRING\(|_\()\s*\"(?:\{JPN\})?([^\"]*)\"", line)
            if m and cur and cur not in names:
                names[cur] = m.group(1)
    return names


def parse_log(path):
    sets, chunks, moves, abilities, tables = {}, {}, {}, {}, None
    for raw in open(path, encoding="utf-8", errors="replace"):
        i = raw.find("SBDB")
        if i < 0:
            continue
        line = raw[i:].strip()
        tag, _, rest = line.partition(" ")
        kv = dict(p.split("=", 1) for p in rest.split() if "=" in p)
        if tag == "SBDB":
            s = int(kv["set"])
            if s in sets:
                raise SystemExit("duplicate set %d" % s)
            row = {k: (list(map(int, v.split(","))) if "," in v else int(v)) for k, v in kv.items()}
            sets[s] = row
        elif tag == "SBDB_CHUNK":
            chunks[int(kv["chunk"])] = {k: int(v) for k, v in kv.items()}
        elif tag == "SBDB_MOVE":
            moves[int(kv["move"])] = {"effect": int(kv["effect"]), "u": list(map(int, kv["u"].split(",")))}
        elif tag == "SBDB_ABILITY":
            abilities[int(kv["ability"])] = {"cls": int(kv["cls"]), "hooks": int(kv["hooks"])}
        elif tag == "SBDB_TABLES":
            tables = {k: int(v) for k, v in kv.items()}
    return sets, chunks, moves, abilities, tables


def bits(u):
    return "+".join(n for b, n in UNSUP.items() if u & b) or "-"


def main():
    log, frontier, outdir = sys.argv[1:4]
    here = os.path.dirname(os.path.abspath(__file__))
    docs = os.path.dirname(here)
    os.makedirs(outdir, exist_ok=True)
    sets, chunks, move_table, ability_table, tables = parse_log(log)

    problems = []
    if sorted(chunks) != list(range(17)) or any(c["sets"] != 120 for c in chunks.values()):
        problems.append("chunks: %s" % {k: v["sets"] for k, v in chunks.items()})
    if sorted(sets) != list(range(2040)):
        problems.append("sets: %d lines, missing %s" % (len(sets), sorted(set(range(2040)) - set(sets))[:10]))
    for c, v in chunks.items():
        rows = [sets[s] for s in range(c * 120, c * 120 + 120) if s in sets]
        mine = {"built": sum(r["built"] for r in rows), "items": sum(r["built"] and r["ist"] == 1 for r in rows),
                "strictItems": sum(r["si"] for r in rows), "strictAll": sum(r["sa"] for r in rows)}
        for k, val in mine.items():
            if v[k] != val:
                problems.append("chunk %d %s: line %d, rows %d" % (c, k, v[k], val))
    if not tables:
        problems.append("no SBDB_TABLES line")
    if problems:
        print("INCOMPLETE LOG:\n  " + "\n  ".join(problems))
        sys.exit(1)

    inc = os.path.join(frontier, "include", "constants")
    species_n = first_names(os.path.join(inc, "species.h"), "SPECIES_")
    move_n = first_names(os.path.join(inc, "moves.h"), "MOVE_")
    ability_n = first_names(os.path.join(inc, "abilities.h"), "ABILITY_")
    item_n = first_names(os.path.join(inc, "items.h"), "ITEM_")
    effect_n = first_names(os.path.join(inc, "battle_move_effects.h"), "EFFECT_")
    sp_dir = os.path.join(frontier, "src", "data", "pokemon", "species_info")
    species_ja = jp_names([os.path.join(sp_dir, f) for f in sorted(os.listdir(sp_dir)) if f.startswith("gen_")], "SPECIES_")
    move_ja = jp_names([os.path.join(frontier, "src", "data", "moves_info.h")], "MOVE_")
    for value, name in ((33, "MOVE_TACKLE"), (17, "ABILITY_IMMUNITY")):
        got = (move_n if name.startswith("MOVE") else ability_n).get(value)
        if got != name:
            raise SystemExit("name table check failed: %d -> %s, expected %s" % (value, got, name))

    def rd(path):
        with open(path, encoding="utf-8") as f:
            return list(csv.DictReader(f))
    item_rows = {r["item"]: r for r in rd(os.path.join(docs, "item-mechanics", "items.csv"))}
    ability_rows = {r["ability"]: r for r in rd(os.path.join(docs, "ability-mechanics", "abilities.csv"))}
    frontier_rows = rd(os.path.join(docs, "item-mechanics", "frontier.csv"))
    assert len(frontier_rows) == 2040

    # Abilities seen gating a simulated-capable item somewhere: when a set's own
    # item is unsupported, CheckItems stops there, so a gate of the same ability
    # is not measured for it; it is flagged as a possible (masked) gate.
    gating = collections.defaultdict(set)
    for r in sets.values():
        for ist, why in ((r["ist"], r["iwhy"]), (r["t_ist"], r["t_iwhy"])):
            if ist == 3:
                gating[why].add(r["it"])

    db = []
    for s in range(2040):
        r = sets[s]
        sp, ab, it = r["sp"], r["ab"], r["it"]
        ab_name, it_name = ability_n.get(ab, str(ab)), item_n.get(it, str(it))
        blockers, reasons, families = [], [], []
        for m, u in zip(r["m"], r["u"]):
            if m == 0:
                continue
            if u:
                name = move_n.get(m, str(m))
                eff = effect_n.get(move_table.get(m, {}).get("effect", -1), "?")
                blockers.append({"kind": "move", "id": name, "why": bits(u), "effect": eff})
                reasons.append("%s: UNSUP_%s (%s)" % (name, bits(u), eff))
                families.append("move-effect:" + eff)
        if r["acls"] == 1:
            blockers.append({"kind": "ability", "id": ab_name})
            reasons.append("%s: BACLASS_UNSUPPORTED" % ab_name)
            families.append("ability:" + (ability_rows.get(ab_name, {}).get("timing_family") or "?"))
        item_off = r["t_ist"] == 2 or r["ist"] == 2
        if it and item_off and (r["t_iwhy"] == it or r["iwhy"] == it):
            hold = item_rows.get(it_name, {}).get("hold_effect", "?")
            if r["t_icls"] == 0 and r["t_ist"] in (1, 3):
                # An audited Z-Crystal / Mega Stone, held with no effect once no
                # move of the battle uses held items (AcceptGimmickItems,
                # MoveUsesHeldItems): the set's own moves turn it off.
                blockers.append({"kind": "item+move", "id": "%s+held-item-move" % it_name, "hold_effect": hold})
                reasons.append("%s: gimmick item refused because a move uses held items (%s)" % (it_name, hold))
                families.append("gate:gimmick-item+held-item-move")
            else:
                blockers.append({"kind": "item", "id": it_name, "hold_effect": hold})
                reasons.append("%s: BICLASS_UNSUPPORTED (%s)" % (it_name, hold))
                families.append("item:" + hold)
            if ab in gating and ab != 0:
                blockers.append({"kind": "item+ability?", "id": "%s+%s" % (it_name, ab_name), "masked": True})
                reasons.append("possible gate %s once %s is supported (masked by OFF_ITEM)" % (ab_name, it_name))
        for ist, why in ((r["ist"], r["iwhy"]), (r["t_ist"], r["t_iwhy"])):
            if ist == 3:
                gate_name = ability_n.get(why, str(why))
                if not any(b["kind"] == "item+ability" for b in blockers):
                    kind = "item+ability" if why == ab else "item+foe-ability"
                    blockers.append({"kind": kind, "id": "%s+%s" % (it_name, gate_name),
                                     "move_dependent": r["ist"] != r["t_ist"]})
                    reasons.append("items off: %s gates %s" % (gate_name, it_name))
                    families.append("gate:" + gate_name)
        if not r["built"]:
            reasons.append("request refused: no supported move")
        hard = [b for b in blockers if not b.get("masked")]
        inferred_sa = int(not hard and r["built"] == 1)
        if inferred_sa != r["sa"]:
            raise SystemExit("set %d: inferred strictAll %d, measured %d: %s" % (s, inferred_sa, r["sa"], reasons))
        db.append({
            "set": s, "set_name": frontier_rows[s]["set"], "species": species_n.get(sp, str(sp)),
            "species_ja": species_ja.get(species_n.get(sp, ""), ""),
            "moves": [move_n.get(m, str(m)) for m in r["m"] if m],
            "moves_ja": [move_ja.get(move_n.get(m, ""), "") for m in r["m"] if m],
            "move_unsupported": [bits(u) for m, u in zip(r["m"], r["u"]) if m],
            "ability": ab_name, "ability_ja": ability_rows.get(ab_name, {}).get("ja", ""),
            "ability_class": BACLASS[r["acls"]],
            "item": it_name, "item_ja": item_rows.get(it_name, {}).get("ja", ""), "item_class": BICLASS[r["icls"]],
            "request_built": r["built"], "items_simulated": int(r["built"] and r["ist"] == 1),
            "item_state": FGC[r["ist"]], "strict_items": r["si"], "strict_everything": r["sa"],
            "without_item": {"strict_items": r["n_si"], "strict_everything": r["n_sa"]},
            "blockers": blockers, "reasons": reasons, "feature_families": sorted(set(families)),
            "evidence": "frontier test/battle/gc_strict_blockers_dump.c SBDB set=%d; src/frontier_gc_battle.c "
                        "ResolveMove/ResolveAbility/ResolveItem/CheckItems" % s,
        })

    totals = {"built": sum(d["request_built"] for d in db), "items": sum(d["items_simulated"] for d in db),
              "strictItems": sum(d["strict_items"] for d in db), "strictAll": sum(d["strict_everything"] for d in db)}

    with open(os.path.join(outdir, "sets.jsonl"), "w", encoding="utf-8") as f:
        for d in db:
            f.write(json.dumps(d, ensure_ascii=False) + "\n")
    with open(os.path.join(outdir, "sets.csv"), "w", encoding="utf-8", newline="") as f:
        w = csv.writer(f)
        w.writerow(["set", "set_name", "species", "species_ja", "moves", "move_unsupported", "ability", "ability_ja",
                    "ability_class", "item", "item_ja", "item_class", "request_built", "items_simulated", "item_state",
                    "strict_items", "strict_everything", "blocker_count", "blockers", "feature_families", "reasons"])
        for d in db:
            hard = [b for b in d["blockers"] if not b.get("masked")]
            w.writerow([d["set"], d["set_name"], d["species"], d["species_ja"], " ".join(d["moves"]),
                        " ".join(d["move_unsupported"]), d["ability"], d["ability_ja"], d["ability_class"], d["item"],
                        d["item_ja"], d["item_class"], d["request_built"], d["items_simulated"], d["item_state"],
                        d["strict_items"], d["strict_everything"], len(hard),
                        " ".join("%s:%s" % (b["kind"], b["id"]) for b in d["blockers"]),
                        " ".join(d["feature_families"]), " | ".join(d["reasons"])])

    # Element unlocks. A set is fully strict once every hard blocker is gone.
    def key(b):
        return "%s:%s" % (b["kind"], b["id"])
    set_keys = [set(key(b) for b in d["blockers"] if not b.get("masked")) for d in db]
    masked = [set(key(b) for b in d["blockers"] if b.get("masked")) for d in db]
    elem = collections.defaultdict(lambda: {"sets": 0, "only": 0, "with_others": 0, "items_gain": 0, "built_gain": 0})
    for d, ks, mk in zip(db, set_keys, masked):
        for k in ks:
            e = elem[k]
            e["sets"] += 1
            if ks == {k}:
                e["only"] += 1
                if any(m.startswith("item+ability?") for m in mk):
                    e.setdefault("only_but_masked_gate", 0)
                    e["only_but_masked_gate"] = e.get("only_but_masked_gate", 0) + 1
            else:
                e["with_others"] += 1
            if k.startswith("item:") and d["request_built"] and d["item_state"] == "OFF_ITEM" and not mk:
                e["items_gain"] += 1
            if k.startswith("move:") and not d["request_built"]:
                e["built_gain"] += 1
    with open(os.path.join(outdir, "elements.csv"), "w", encoding="utf-8", newline="") as f:
        w = csv.writer(f)
        w.writerow(["element", "ja", "detail", "sets_with_blocker", "only_blocker_strict_gain", "with_other_blockers",
                    "items_simulated_gain", "request_built_gain_upper", "only_but_masked_gate"])
        def ja(k):
            kind, _, ident = k.partition(":")
            if kind == "move":
                return move_ja.get(ident, "")
            if kind == "ability":
                return ability_rows.get(ident, {}).get("ja", "")
            if kind == "item":
                return item_rows.get(ident, {}).get("ja", "")
            return ""
        detail = {}
        for d in db:
            for b in d["blockers"]:
                detail[key(b)] = b.get("why", "") + ((" " + b["effect"]) if "effect" in b else "") + b.get("hold_effect", "")
        for k, e in sorted(elem.items(), key=lambda kv: (-kv[1]["only"], -kv[1]["sets"], kv[0])):
            w.writerow([k, ja(k), detail.get(k, ""), e["sets"], e["only"], e["with_others"], e["items_gain"],
                        e["built_gain"], e.get("only_but_masked_gate", 0)])

    # Families: every element of a family unlocked together (shared handler).
    fam_of = {}
    for d in db:
        for b in d["blockers"]:
            if b.get("masked"):
                continue
            if b["kind"] == "move" and b["effect"] == "EFFECT_HIT":
                fam_of[key(b)] = "move-hit-flags:" + b["why"]  # plain hits: grouped by what is missing
            elif b["kind"] == "move":
                fam_of[key(b)] = "move-effect:" + b["effect"]
            elif b["kind"] == "ability":
                fam_of[key(b)] = key(b)
            elif b["kind"] == "item":
                fam_of[key(b)] = "item-hold:" + b["hold_effect"]
            elif b["kind"] == "item+move":
                fam_of[key(b)] = "gate:gimmick-item+held-item-move"
            else:
                fam_of[key(b)] = "gate:" + key(b)
    fams = collections.defaultdict(set)
    for k, fam in fam_of.items():
        fams[fam].add(k)

    def gain(unlocked):
        return sum(1 for ks in set_keys if ks and ks <= unlocked)
    with open(os.path.join(outdir, "families.csv"), "w", encoding="utf-8", newline="") as f:
        w = csv.writer(f)
        w.writerow(["family", "elements", "sets_with_any", "strict_gain_alone", "members"])
        rows = []
        for fam, ks in fams.items():
            rows.append((fam, len(ks), sum(1 for x in set_keys if x & ks), gain(ks), " ".join(sorted(ks))))
        for row in sorted(rows, key=lambda r: (-r[3], -r[2])):
            w.writerow(row)

    # Greedy cover over families: the marginal gain of each step, no double count.
    unlocked, chosen, steps = set(), [], []
    base = gain(unlocked)
    for _ in range(25):
        best = max(fams.items(), key=lambda kv: (gain(unlocked | kv[1]) - base, -len(kv[1])))
        g = gain(unlocked | best[1]) - base
        if g <= 0:
            break
        unlocked |= best[1]
        base += g
        steps.append({"family": best[0], "elements": sorted(best[1]), "marginal": g, "cumulative": base})

    # Pairs of elements whose joint unlock gains more than the two alone.
    top = [k for k, _ in sorted(elem.items(), key=lambda kv: -kv[1]["sets"])[:60]]
    pairs = []
    for a, b in itertools.combinations(top, 2):
        joint = gain({a, b})
        extra = joint - elem[a]["only"] - elem[b]["only"]
        if extra > 0:
            pairs.append((a, b, joint, extra))
    pairs.sort(key=lambda p: (-p[3], -p[2]))
    with open(os.path.join(outdir, "combos.csv"), "w", encoding="utf-8", newline="") as f:
        w = csv.writer(f)
        w.writerow(["a", "b", "strict_gain_both", "gain_only_from_pair"])
        for p in pairs[:200]:
            w.writerow(p)

    # Bundles: the strict, items and request gains of each group alone, then a
    # greedy order over the groups (marginal gains, no double count).
    def items_gain(unlocked):
        n = 0
        for d, mk in zip(db, masked):
            if not d["request_built"] or d["item_state"] == "SIMULATED" or mk:
                continue
            item_keys = set(key(b) for b in d["blockers"] if b["kind"].startswith("item"))
            if item_keys and item_keys <= unlocked:
                n += 1
        return n
    def built_gain(unlocked):
        return sum(1 for d in db if not d["request_built"]
                   and any(b["kind"] == "move" and key(b) in unlocked for b in d["blockers"]))
    bundle_keys = {}
    for name, note, members in BUNDLES:
        ks = set()
        for m in members.split():
            ks |= {k for k in elem if k.split(":", 1)[1] == m}
        bundle_keys[name] = ks
    with open(os.path.join(outdir, "bundles.csv"), "w", encoding="utf-8", newline="") as f:
        w = csv.writer(f)
        w.writerow(["bundle", "note", "blocking_elements", "sets_touched", "strict_gain", "items_simulated_gain",
                    "request_built_gain", "members"])
        for name, note, members in BUNDLES:
            ks = bundle_keys[name]
            w.writerow([name, note, len(ks), sum(1 for x in set_keys if x & ks), gain(ks), items_gain(ks),
                        built_gain(ks), " ".join(sorted(ks))])
    order, cur, done = [], set(), set()
    names = [n for n, _, _ in BUNDLES if n != "E7a_B1d_items_only"]
    while len(done) < len(names):
        best = max((n for n in names if n not in done), key=lambda n: gain(cur | bundle_keys[n]) - gain(cur))
        before = gain(cur)
        cur |= bundle_keys[best]
        done.add(best)
        order.append({"bundle": best, "marginal": gain(cur) - before, "strict_total": totals["strictAll"] + gain(cur), "items_total": totals["items"] + items_gain(cur)})

    cats = collections.Counter()
    blocked_by_cat = collections.Counter()
    for d in db:
        kinds = set(b["kind"] for b in d["blockers"] if not b.get("masked"))
        for k in kinds:
            blocked_by_cat[k] += 1
        cats[tuple(sorted(kinds))] += 1
    hist = collections.Counter(len(k) for k in set_keys)
    summary = {
        "totals": totals, "expected": EXPECTED, "matches_expected": totals == EXPECTED,
        "chunks": len(chunks), "sets": len(db), "tables": tables,
        "sets_by_blocker_kind": dict(sorted(blocked_by_cat.items())), "blocker_kind_combinations": {"+".join(k) or "none": v for k, v in cats.most_common()},
        "blockers_per_set": dict(sorted(hist.items())), "distinct_elements": len(elem),
        "greedy_families": steps, "bundle_order": order, "masked_gate_sets": sum(1 for m in masked if m),
    }
    with open(os.path.join(outdir, "summary.json"), "w", encoding="utf-8") as f:
        json.dump(summary, f, ensure_ascii=False, indent=1)
    print(json.dumps({"totals": totals, "matches_expected": totals == EXPECTED, "elements": len(elem)}, ensure_ascii=False))


if __name__ == "__main__":
    main()
