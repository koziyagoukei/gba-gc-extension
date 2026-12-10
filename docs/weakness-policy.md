# Weakness Policy and the hit stat items (M4-B1c-3)

**Status: sections 1-13 are the B1c-3 draft; the owner approved scope A,
V23 / `BITEM_STAGE` as provisional, the two timings and the event reuse for
B1c-3a. Section 14 is M4-B1c-3a: the Expansion references, the GC
failing-first cases and the gate and record recommendations (tests and
documents only: no GC code, no exporter code, no protocol constant).
Section 15 is M4-B1c-3b: request V23, the GC, the exporter and their
verification. Section 16 is M4-B1c-3c: the same over Dolphin and JoyBus.** A later section wins over an earlier one.

Branch: GC `milestone4b1c3` (this document, from `milestone4b1c2c` 7e0a095).
Frontier unchanged. Release 13 kept.

Baseline (the owner's, checked 2026-12-09): GC `milestone4b1c2c` =
7e0a095367 locally and on `origin`; Frontier `frontier-gc-m4b1c2c` =
779909d35d on remote `gc` (PokeEm-expansion-CanuseJP-GC) and checked out,
clean, in `decomps/pokeemerald-frontier-gc` (the checkout with the `gc`
remote; `decomps/pokeemerald-frontier-desktop` has no `gc` remote and is not
used). M4-B1c-2 (Rocky Helmet V22) is approved as complete.

The Expansion sources quoted are those of the Frontier GC branches
(`frontier-gc-m4b1c2b` 9da6509d0d; `frontier-gc-m4b1c2c` only added Lab
fixtures and a test). Behaviour marked "predicted" is read from the code and
has not been run; B1c-3a must measure it (section 9).

## 1. What the existing documents define

| Source | What it says about B1c-3 |
|---|---|
| [ITM-PLAN-002](item-mechanics/implementation-roadmap.md#itm-plan-002) (the roadmap) | B1c-3: **Weakness Policy and the simple hit stat berries that can be supported**. The real hit, effectiveness and move category, joined to the existing stat stage handling and consumption; both stages at their limit, the holder surviving. The resist berries (two steps around the damage) are separate. References: a weakness, an immunity, a substitute, Disguise, both / one stage at the limit, repeated hits |
| [ITM-PLAN-001](item-mechanics/implementation-roadmap.md#itm-plan-001) | Weakness Policy: 7 Frontier sets, at most 3 fully strict (blockers Autotomize, Body Press, Freeze-Dry...) |
| [frequency.csv](item-mechanics/frequency.csv) | Kee Berry 1 set (Exeggutor with Harvest: 0 retained), Maranga Berry 0; Snowball, Absorb Bulb, Cell Battery, Luminous Moss 0 |
| [activation-timing.md](item-mechanics/activation-timing.md), [item-dispatcher-design.md](item-dispatcher-design.md) | Weakness Policy: a hit on the Pokemon (not a substitute) with the super-effective flag, Attack and Sp. Atk +2 each; the type items read the move's type; Kee / Maranga the category and the stage |
| [open-questions.md](item-mechanics/open-questions.md) | Expansion's own Weakness Policy test: 1 / 1 (Disguise blocks it); the normal activation and the stage limits need new cases |

"Simple hit stat berries" is read here as **Kee Berry and Maranga Berry**
(the only berries that raise a stat when hit). The four type items
(Snowball, Absorb Bulb, Cell Battery, Luminous Moss) are **not in the
roadmap and not proposed**: they are only described (section 2.1) because
they share Weakness Policy's stage, and the V23 record leaves room for them
in a later version. Jaboca / Rowap (damage back, B1c-2's family), Enigma (a
heal on a super-effective hit) and the resist berries are not B1c-3.

## 2. The reference (this build's Expansion)

### 2.1 Weakness Policy and the type items

`MOVEEND_ITEM_EFFECTS_TARGET` (`MoveEndItemEffectsTarget`,
`src/battle_move_resolution.c` 3734), the stage of Rocky Helmet: after
`MOVEEND_ABILITIES`, per strike (`MoveEndMultihitMove` reruns the move end)
and per target of a spread move (`MOVEEND_NEXT_TARGET`), before
`MOVEEND_SHEER_FORCE` (so Sheer Force does not skip it).

| Point | Code |
|---|---|
| Who | the target (`battlerDef`); `ItemBattleEffects` (`src/battle_hold_effects.c` 1020) returns at once for a fainted holder (only Jaboca, Rowap, Rocky Helmet and Air Balloon are exempt) |
| Condition, Weakness Policy | `TryWeaknessPolicy` (228): `IsBattlerTurnDamaged(EXCLUDING_SUBSTITUTES)` and `moveResultFlags & MOVE_RESULT_HIGH_EFFECTIVENESS` (the type modifier > 1.0: super or extremely effective; `UpdateMoveResultFlags`, `src/battle_util.c` 8436) |
| Condition, type items | `TrySnowball` (Ice → Atk +1), `TryLuminousMoss` (Water → Sp. Def +1), `TryCellBattery` (Electric → Atk +1), `TryAbsorbBulb` (Water → Sp. Atk +1): the same damage check and `GetBattleMoveType(gCurrentMove)` (the type after -ate, Normalize, Liquid Voice: Expansion's own `Refrigerate activates Snowball`, `Liquid Voice activates Absorb Bulb`) |
| No effectiveness flag | fixed-damage moves clear the flags (`DoFixedDamageMoveCalc`, `src/battle_util.c` 8029); Disguise / Ice Face clear them and deal 0 (`src/battle_move_resolution.c` 3147); typeless Struggle is neutral |
| The change | `SetStatChange(ATK, 2)`, `SetStatChange(SPATK, 2)` queued in that order, then `BattleScript_ItemStatChange` (`data/battle_scripts_1.s` 192): item pop-up, `B_ANIM_HELD_ITEM_EFFECT`, `trybattlerstatchange BS_SCRIPTING, STAT_CHANGE_ITEM`, `removeitem` |
| Contrary / Simple | the item's change has no move (`cv.move = 0` in `Cmd_trybattlerstatchange`), so `AdjustStatStage` applies: Contrary negates, Simple doubles (`src/battle_stat_change.c` 782) |
| At +5 / +4 | `IncreaseStat` trims the step (+5 → +1, "rose"; +4 → +2) |
| At +6 | **predicted: still consumed.** Neither `TryWeaknessPolicy` nor the type items check the stage; `IncreaseStat` at +6 returns `STAT_CHANGE_WORKED` with the "won't go higher" script, and `removeitem` follows unconditionally. Both stats at +6: two "won't go higher" messages, the item gone |
| Opponents | a raise sets Opportunist / Mirror Herb on the other side (`IncreaseStat` 410) |
| The item | used up (`removeitem`): later strikes of the same move do not trigger it again |

### 2.2 Kee Berry and Maranga Berry

`MOVEEND_KEE_MARANGA_HP_THRESHOLD_ITEM_TARGET`
(`MoveEndKeeMarangaHpThresholdItemTarget`, 5519 in the table), **once per
move**, after every strike and target, after `MOVEEND_SHEER_FORCE`: each
battler but the attacker, in battler order, either its Kee / Maranga or its
HP threshold item. This is the point where the GC already runs the other
Pokemon's HP berries (`bc_items_after_action`, first pass; docs/items.md
section 13).

| Point | Code (`DamagedStatBoostBerryEffect`, 467) |
|---|---|
| Who | any battler but the attacker (an ally hit by a spread move too); alive; Unnerve / As One block a berry (`IsUnnerveBlocked`) |
| Condition | the stat below +6 (`CompareStat`, Contrary-aware) **before** anything happens: at +6 nothing, the berry kept; the move's category (`GetBattleMoveCategory`: Kee physical, Maranga special) and the holder damaged by it, a substitute excluded |
| The change | +1 (Ripen: +2, with its pop-up), `STAT_CHANGE_ITEM | STAT_CHANGE_CERTAIN`, `removeitem` |
| Sheer Force | `MoveEndSheerForce` jumps to `MOVEEND_ITEMS_EFFECTS_ALL` for a boosted move, past this stage: no berry (Expansion's own `Kee Berry doesn't trigger if the move was boosted by Sheer Force`) |
| Fling / Bug Bite | `overrideBerryRequirements` (moves the GC never runs) |

## 3. The GC today

- The exporter sends Weakness Policy and the type items as unsupported
  (`BICLASS_UNSUPPORTED`): every item off, strict refused. Kee and Maranga
  are berries outside `ResolveConsumable`: also unsupported.
- The GC has stat stages (`stat_stages`, `EV_STAGE`, ±6 clamp; move effects
  `apply_stat`, ability `stage_change`) and item consumption (`use_up`,
  `EV_ITEM_CONSUMED`, `item_used` history), but no item that changes a stage.
- `strike()` knows the strike's effectiveness (`ev.effectiveness`, quarters;
  typeless = 4) and whether the Pokemon itself was struck; the V19 deferred
  spread pass keeps it per target (`c->hit[][].effectiveness`). The V22
  contact-hit hook (`bc_item_contact_hit`, end of `hit_aftermath`) is the
  same reference stage as Weakness Policy.
- `bc_items_after_action` (the Kee / Maranga stage) receives `BcMoveEnd
  {origin, landed, lost}`, which has no per-target "struck" fact and no
  category.
- A stat at +6 changes silently in the GC (`apply_stat` returns false, no
  event); the reference prints "won't go higher".
- Contrary, Simple, Disguise, Ice Face, Opportunist, the -ate abilities,
  Normalize, Liquid Voice, Sheer Force, Protean, Libero, Forecast, Mimicry
  are not run by the GC (unsupported, inert outside strict).

## 3a. What V22 (Rocky Helmet) can give B1c-3

| V22 piece | Reuse | Why |
|---|---|---|
| `BITEM_HP` | **no** | an HP change; a stage change is another meaning (packing stat, delta and stage rule into `hp.divisor` / `pred` would change what V18-V22 records mean) |
| `BITIME_CONTACT_HIT` | **the code point yes, the timing no** | Weakness Policy and the type items run at the same reference stage, per strike, but on **any** damaging strike, not only contact; `CONTACT_HIT` keeps its contact meaning and a sibling timing is added |
| `BIHP_DAMAGE_ATTACKER` | no | nothing hurts the attacker |
| `EV_ITEM_DAMAGE` (user ≠ target) | no | the holder changes its own stages: user = target = holder; no two-Pokemon event is needed |
| `bc_item_contact_hit` | **yes, its place and preconditions** | called at the end of `hit_aftermath` and in the deferred spread pass, only after a strike on the Pokemon itself (not the substitute): exactly the reference's `IsBattlerTurnDamaged(EXCLUDING_SUBSTITUTES)`. Differences: the holder must be standing (the helmet fires for a fainted holder), the item is used up, and the strike's effectiveness must be passed in |
| multi-hit and spread | **yes** | per strike and per target as the helmet; `use_up` empties the holder, so later strikes see no item (the reference's `removeitem`) |
| order and faints | **yes** | after the contact abilities, as the helmet; a holder knocked out does nothing, so ABL-G04's faint notice position does not matter here |
| exporter rule B (`ContactHitGate`) | **the shape yes** | per holder, the Pokemon that can strike it (by format) and the holder's own copiers; the ability lists differ (section 6), so the gate becomes a table per record kind rather than a second copy of the loop |
| Kee / Maranga | `bc_items_after_action` first pass, `BcMoveEnd` (V20 / V21) | the reference stage the GC already runs for the other Pokemon's HP berries; `BcMoveEnd` needs who was struck and the category |
| `EV_STAGE`, `EV_ITEM_CONSUMED`, `use_up`, `item_used` history | **yes** | the effect and the consumption already exist (section 5) |

New in V23: one record kind (`BITEM_STAGE`) and two timings. No new event
kind is needed (section 5).

## 4. Proposed protocol V23 (provisional)

`BATTLE_REQUEST_VERSION_` / `BATTLE_APP_VERSION_HIT_STAT_ITEMS = 23`. One new
record kind, so V17-V22 records keep their meaning:

```
BITEM_STAGE = 7 (V23)
  0 u8 kind            BITEM_STAGE
  1 u8 timing          BITIME_TARGET_HIT = 7 (each strike that took HP from the holder itself;
                       MOVEEND_ITEM_EFFECTS_TARGET) or BITIME_MOVE_DAMAGED = 8 (once after a
                       move of another Pokemon that took HP from the holder itself;
                       MOVEEND_KEE_MARANGA_HP_THRESHOLD_ITEM_TARGET)
  2 u8 condition       BISTG_SUPER_EFFECTIVE = 1 (arg 0, TARGET_HIT only)
                       | BISTG_MOVE_CATEGORY = 2 (arg = BCAT_PHYSICAL / BCAT_SPECIAL, MOVE_DAMAGED only)
                       (a later version may add a move-type condition for the type items)
  3 u8 condition arg
  4 u8 stat mask       1 << BSTAT_* (Atk..Spe only; applied in BSTAT order)
  5 s8 delta           -6..6, not 0 (the same for every stat of the mask)
  6 u8 stage rule      BISTG_ALWAYS = 0 (acts and is used up at +6 too: Weakness Policy)
                       | BISTG_NEEDS_ROOM = 1 (nothing at the limit, item kept: Kee, Maranga)
  7 u8 flags           BIREC_CONSUMED (required)
```

| Item | Record |
|---|---|
| Weakness Policy | STAGE(TARGET_HIT, SUPER_EFFECTIVE, 0, ATK\|SPA, +2, ALWAYS, CONSUMED) |
| Kee / Maranga Berry | STAGE(MOVE_DAMAGED, MOVE_CATEGORY, physical / special, DEF / SPD, +1, NEEDS_ROOM, CONSUMED) |

| Point | Finding |
|---|---|
| Older versions | `battle_item_valid` refuses `BITEM_STAGE` and timings 7-8 before V23, a condition at the other timing, a missing `BIREC_CONSUMED`, an empty mask, delta 0. V1-V22 traces unchanged |
| Size | +8 bytes per holder (one record of four); the largest request (3,165 B) and the structs unchanged |
| Effectiveness | "super effective" = the strike's effectiveness > 4 quarters (> ×1), typeless never; the same value `strike()` already returns |
| Why one kind | Weakness Policy and the berries differ only in timing, condition and stage rule; one validator; the type items would fit later with one more condition |
| Why not `BITEM_HP` / `BITEM_CURE` | a stage change is neither; stuffing it into `hp.divisor` / `pred` would give V18-V22 bytes a second meaning |
| Alternative | reuse `BattlePredicate` for the condition (new `BPRED_SUPER_EFFECTIVE`, `BPRED_MOVE_CATEGORY`): one vocabulary, but predicates are shared with modifiers and abilities, so their validation would widen in every user. Not recommended |

## 5. Proposed GC hooks (provisional)

**TARGET_HIT** (`bc_item_target_hit`): at the end of `hit_aftermath`, after
`bc_item_contact_hit`, and at the same place of the deferred spread pass;
`hit_aftermath` gets the strike's effectiveness. V23, the holder **not
fainted** (unlike the helmet), the strike took HP from the Pokemon itself,
the condition holds. Then each stat of the mask in order (clamped at ±6;
only a change emits `EV_STAGE`), then `use_up` (always, even when no stage
moved).

**MOVE_DAMAGED** (`bc_item_move_damaged`): in `bc_items_after_action`'s first
pass, for each Pokemon but the user in the reference's battler order, before
its HP threshold check (one item: either acts). `BcMoveEnd` gains a
"struck" mask (the positions whose Pokemon itself lost HP to the move, in
both passes and in `execute_struggle`) and the move's category. Struggle is
physical and damages: a Kee holder hit by Struggle eats it (predicted).

**Events** (owner decision):

| Option | What | For | Against |
|---|---|---|---|
| **(a) recommended** | the existing `EV_STAGE` (user = target = holder, `move_id` 0, `.item` = the item id) per stat that changed, then the existing `EV_ITEM_CONSUMED` (condition = the timing) | no new kind; the V19 pattern (the effect event carries `.item`, then `EV_ITEM_CONSUMED`); no move or ability `EV_STAGE` sets the `ability` / `item` union today (`apply_stat`, `stage_change`), so a non-zero `.item` on `EV_STAGE` is unambiguous and V23-only | the presentation must read `.item` on `EV_STAGE` to name the item; at +6 / +6 only `EV_ITEM_CONSUMED` appears |
| (b) | a new `EV_ITEM_STAGE` announcing the item before the `EV_STAGE` events | the ability pattern (`EV_ABILITY` then `EV_STAGE`); the item is named even when nothing moves | one more kind for the replay, trace and presentation tools |

**The +6 message**: the reference shows "won't go higher" for each stat it
could not raise; the GC emits nothing. HP, stages and the item's consumption
match either way. Propose: no new event in B1c-3 (a presentation-only
difference, recorded), unless the owner wants a V23-only `EV_STAGE_LIMIT`.

## 6. Exporter gates (analysis; provisional, rule B shape)

As for Rocky Helmet, an ability the GC does not run that would change the
item's outcome turns every item off (strict: refused). Per holder, the
Pokemon that can strike it are rule B's set (the other side; in Double and
Triple also its own side).

| Who | Ability | Why | Items |
|---|---|---|---|
| holder | Contrary, Simple | the change negated / doubled | all |
| holder | Disguise, Ice Face | the strike deals 0 and clears the flags: no activation | Weakness Policy |
| holder | Color Change, Protean, Libero, Forecast, Mimicry, Zen Mode (types later), Tera Shell (not very effective at full HP) | the effectiveness of later hits | Weakness Policy only |
| holder | Trace, Imposter, Receiver, Power of Alchemy, Wandering Spirit | may gain any of the above | all |
| striker | Aerilate, Pixilate, Refrigerate, Galvanize, Normalize, Liquid Voice | the move's type, so its effectiveness | Weakness Policy |
| striker | Sheer Force | skips the Kee / Maranga stage | MOVE_DAMAGED |
| striker | Trace, Imposter, Wandering Spirit; Receiver, Power of Alchemy with partners | may gain the above | as above |
| other side of the holder | Opportunist | copies the raise | all |
| holder (Kee / Maranga) | Contrary changes the limit test (`CompareStat` is Contrary-aware) | covered by the Contrary row | — |
| already gated | Klutz, Ripen, Unnerve, As One, Harvest, Cud Chew (consumed berries), Symbiosis, Unburden | `ItemAbility` / `ConsumableItemAbility` | — |

Not gated (an inert ability's own difference, not the item's): abilities at
`MOVEEND_ABILITIES` that change stages first (Weak Armor, Stamina, Justified,
Anger Point...). Moves that change effectiveness or types (Freeze-Dry,
Flying Press, Thousand Arrows, Roost, Soak, Forest's Curse, Gravity...) and
fixed-damage moves must stay unsupported (never run); B1c-3a checks each
against `ResolveEffects` / `UnmodelledMoveFlags`.

Ability counts in the 2,040 sets (`frontier.csv`, the template ability,
`INFERRED`): Contrary 15, Simple 4, Disguise 3, Ice Face 6, Protean 8,
Libero 3, Forecast 12, Mimicry 3, copiers 10, Pixilate 3, Galvanize 2,
Opportunist 0. None of the 7 Weakness Policy holders (Sturdy, Hydration,
Shell Armor, Solid Rock, Stance Change, Weak Armor, Full Metal Body) carries
a holder gate. Striker gates for one holder in a Single 3-on-3: 15 / 2,040
sets per foe, about 2.2 % of battles (independent draws, as in
rocky-helmet.md 6).

### 6.1 The sets (`TEST_CONFIRMED`, measured 2026-12-09)

Measured with the exporter itself on `frontier-gc-m4b1c2c` (a temporary,
uncommitted test through `FrontierGcBattle_TestExport`, removed afterwards;
the checkout is clean): each holder set as the lead of a Single against a
plain Snorlax (Immunity, Tackle, no item), request V22, the set-up of
`gc_v20_coverage.c`. "If supported" is the same set holding nothing: the
upper bound for the item alone (its own gates of section 6 do not touch
these sets, so the bound is reached).

| | Weakness Policy | Kee Berry | Maranga Berry |
|---|---:|---:|---:|
| Sets holding it | 7 | 1 | 0 |
| Request built (non-strict) | 7 | 1 | — |
| Items simulated today (V22) | 0 (the policy turns every item off) | 0 | — |
| Strict items accepted today | 0 | 0 | — |
| Items simulated if supported | **7** | **0** (Harvest: `ItemAbility` turns every item off) | — |
| Strict items accepted if supported | **7** | 0 | — |
| Strict everything (items + abilities + moves) today / if supported | 0 / **0** | 0 / 0 | — |
| Every item off avoided | 7 sets | 0 | — |

Why strict everything stays 0 (measured per set: does the lead's ability
run, do all its moves run; the foe is supported): Golem 2 (ability runs, a
move does not), Lapras 1, Lapras 3, Aegislash 3, Armarouge 3 (neither),
Rhyperior 1 (moves run, Solid Rock does not), Solgaleo 1 (ability runs, a
move does not). The static upper bound of 3 in ITM-PLAN-001 counted move
effects only; with the abilities the measured figure is 0.

Building a request and starting a fully strict battle are different
things: all 7 build today; none can start fully strict before or after
B1c-3. For the whole roster this means at most +7 sets keeping their items
(and accepted with strict items) and no change in requests built or in fully
strict starts (130 in the last full count, M4-B1c-1b-fix2; the V22 roster
total was not re-measured here).

## 7. Stages and scope

| Stage | Work | Changes |
|---|---|---|
| B1c-3 (this) | the draft | documents |
| B1c-3a | Expansion references (section 9), failing-first native cases on provisional constants, the gate tally, the open checks | tests and documents |
| B1c-3b | request/APP V23, the hooks, the exporter records and gates, regression (V11-V22 traces, the earlier item tests, Frontier `make check` at -j8 against the 2,455 known failures, test by test) | GC core, protocol, exporter; V1-V22 unchanged |
| B1c-3c | Dolphin / JoyBus (Lab fixtures after L125) | Lab fixtures and documents |

Scope options for the owner (only roadmap items):

| Option | Items | Frontier gain (6.1) | Cost |
|---|---|---|---|
| **A (recommended: the roadmap row)** | Weakness Policy + Kee / Maranga | +7 sets keep their items (all Weakness Policy) | one record kind, two timings; `BcMoveEnd` gains who was struck and the category |
| B | Weakness Policy only | the same +7 | one timing; Kee / Maranga left for later (no Frontier set gains from them today) |

The four type items are outside the roadmap and not proposed (0 Frontier
sets).

## 8. Proposed completion conditions for B1c-3b

1. Every failing-first case starts and passes; its refusals hold.
2. V1-V22 unchanged: traces V11-V22, the V20-V22 item tests, the earlier gates.
3. The gates refuse (strict) or turn items off, with mutations.
4. Frontier `make check` (at -j8): no status change but the new tests.
5. Sizes measured (DOL, ROM, the largest request). Dolphin in B1c-3c.

## 9. Reference cases for B1c-3a (written and measured: section 14.1)

HP bars, item pop-ups, `B_ANIM_HELD_ITEM_EFFECT` / `_BERRY`, captured stages
and the held item; no English text (the build is Japanese).

| Case | Predicted |
|---|---|
| WP: super-effective hit (×2, ×4) | Atk +2, Sp. Atk +2, used up |
| WP: neutral, resisted, immune (no damage) | nothing |
| WP: a substitute takes the hit | nothing |
| WP: first strike breaks the substitute, the second hits (multi-hit) | fires on the second |
| WP: multi-hit, every strike super effective | once (used up after the first) |
| WP: the holder knocked out by the hit | nothing |
| WP: Sturdy holder at full HP | survives at 1, fires |
| WP: Disguise holder (Expansion's own case) | nothing; busted form fires |
| WP: Atk +5 / Sp. Atk 0; Atk +6 / Sp. Atk +6 | +1 and +2; **both +6: used up, no change** (to confirm) |
| WP: Contrary, Simple holder | −2 / −2; +4 / +4 |
| WP: fixed damage (Seismic Toss) on a weak type, Struggle | nothing |
| WP: spread move on two holders, one weak | the weak one only |
| WP: contact hit on a Rough Skin holder | Rough Skin, then the policy |
| WP vs Sheer Force attacker | fires |
| WP: Opportunist foe | the foe copies +2 / +2 |
| Kee: physical hit; special hit; status move | Def +1; nothing; nothing |
| Kee: multi-hit physical | once, after the last strike |
| Kee: at Def +6 | nothing, kept |
| Kee: Sheer Force attacker (Expansion's own case) | nothing |
| Kee: holder knocked out; a substitute | nothing |
| Kee: Struggle | Def +1 (predicted) |
| Kee vs the holder's partner hit (Expansion's own case) | only the hit Pokemon |
| Kee + another Pokemon's Sitrus in one spread | battler order |

GC failing-first cases (B1c-3a, `-DGC_TEST_HIT_STAT_ITEMS`): the same
outcomes where the GC can run them, plus Triple (adjacency) and Rotation
(the front) for the per-strike hook, and refusals of a V23 record in V22 /
V21 requests and of each invalid record field.

## 10. Risks to existing behaviour

| Risk | Where | Containment |
|---|---|---|
| A new call in `hit_aftermath` and the deferred pass | every damaging strike, V1-V22 | the hook returns at once below V23 and when the holder has no `BITEM_STAGE` record; V11-V22 fixed-seed traces must stay byte-identical |
| `hit_aftermath` / `BcMoveEnd` signatures | the V20-V22 after-move and contact-hit paths | the new fields are read only by V23 records; Life Orb, Shell Bell and Rocky Helmet tests unchanged |
| `EV_STAGE` with `.item` | presentation, replay, trace tools | only V23 emits it; older logs have `.item` 0 on `EV_STAGE` |
| The exporter | `ResolveItem`, `ResolveConsumable`, `CheckItems` | records only from roster V23; V17-V22 requests byte-identical (the M4-B1a+ legacy check and the V20-V22 Lab exports) |
| Kee / Maranga beside the other Pokemon's HP berries | `bc_items_after_action`, first pass | battler order as the reference; one item per Pokemon, so at most one of the two acts |
| Weakness Policy at +6 / +6 | the stage rule | measured in B1c-3a before the constant is fixed |

## 11. Known limits kept (not B1c-3 work)

ABL-G04 (the faint notice before the contact abilities; a fainted holder
does nothing here, so it does not touch B1c-3); Triple and Rotation have no
Expansion references (GC-only cases, as B1c-2); a single-target contact move
cannot be aimed at an ally in the GC; Mummy's unverified conditions; the
JoyBus ASSET_INFO timeout and its retry; no run on a physical GBA /
GameCube. Struggle's recoil order (V22 only) is unchanged.

## 12. Approvals needed before B1c-3a

1. Scope: A (Weakness Policy + Kee / Maranga, the roadmap) or B (Weakness
   Policy only).
2. Request/APP V23 with one record kind `BITEM_STAGE` = 7 and the timings
   `BITIME_TARGET_HIT` = 7 / `BITIME_MOVE_DAMAGED` = 8 (section 4).
3. Events: reuse `EV_STAGE` (with `.item`) and `EV_ITEM_CONSUMED`, no new
   kind (option a), or a new announce kind (option b).
4. The exporter gates of section 6, including those for abilities the GC
   does not run (Contrary, Simple, Disguise, Ice Face, the type changers,
   the -ate abilities, Sheer Force for the berries, Opportunist, copiers).
5. If the reference shows Weakness Policy is kept at +6 / +6, follow the
   reference (the stage rule changes, nothing else).
6. The +6 "won't go higher" message stays a presentation difference (no
   event) unless the owner wants one.

## 13. Open checks and findings

- **Weakness Policy at +6 / +6.** The code consumes it with no change. If
  the measurement differs, the record's stage rule follows the measurement.
- Whether `ResolveEffects` / `UnmodelledMoveFlags` refuse every move that
  changes effectiveness (Freeze-Dry and Flying Press are listed as blockers in
  frequency.csv; Thousand Arrows is refused since M4-B1a+).
- Sheer Force also skips the other Pokemon's HP berries at the Kee /
  Maranga stage (the same jump); the GC's V19 order for a Sheer Force move is
  not re-examined here (Sheer Force is not run by the GC).
- No Frontier set gains a fully strict start from B1c-3 (measured, 6.1):
  7 sets keep their items, none starts with every strict rule.

## 14. M4-B1c-3a: references, failing-first cases, gates (2026-12-09)

Approved by the owner before this stage: scope A (Weakness Policy, Kee
Berry, Maranga Berry; the four type items excluded), request/APP V23 with
`BITEM_STAGE` as provisional, `BITIME_TARGET_HIT` and `BITIME_MOVE_DAMAGED`
as two timings, `EV_STAGE` (with `.item`) and `EV_ITEM_CONSUMED` reused, the
+6 display difference accepted if the outcome and the consumption match,
the consumption at +6 following the measurement, and the gates of section 6
as provisional. **No V23 code**: no protocol constant, no GC hook and no
exporter change exist. Only tests and documents changed.

Branches: GC `milestone4b1c3a` (from `milestone4b1c3` 43dd707, the draft
over 7e0a095); Frontier `frontier-gc-m4b1c3a` (from `frontier-gc-m4b1c2c`
779909d35d; the tests are 3519e43324), pushed to remote `gc`.

| Added | Where |
|---|---|
| `test/battle/gc_weakness_policy_reference.c` (18 tests) | Frontier: Expansion's Weakness Policy, `WP_*` lines |
| `test/battle/gc_kee_maranga_reference.c` (13 tests) | Frontier: Expansion's Kee / Maranga Berry, `KM_*` lines |
| `test/battle/gc_weakness_policy_export.c` (2 tests) | Frontier: the exporter today (V17-V22) and the V22 coverage of the 2,040 sets |
| `test_v23_hit_stat_items` in `battle_test.c` under `GC_TEST_HIT_STAT_ITEMS`, `tools/hit-stat-items-tests.sh` | GC: 37 failing-first cases, 30 refusals |

### 14.1 Expansion references (measured)

Run with `make check -j8 TESTS="GC Weakness Policy reference"` and
`TESTS="GC Kee Maranga reference"`: 18 / 18 and 13 / 13 pass. Stages are
the captured `statStages` minus 6; items by id (Weakness Policy 502, Kee
579, Maranga 580); no English text (Japanese build).

| Weakness Policy case | Measured |
|---|---|
| ×2 (Snorlax, Karate Chop), ×4 (Bisharp) | Atk +2, Sp. Atk +2, used up (`WP_SE`) |
| neutral (Snorlax, Scratch), resisted (Golem), immune (Gengar, Karate Chop) | nothing, kept (`WP_NOT_SE`) |
| a super-effective hit on the holder's substitute | nothing, kept |
| the first strike breaks the substitute, the second hits | +2 / +2 once (`WP_SUB_BREAK`) |
| multi-hit, every strike super effective | once, after the first strike (`WP_MULTI`) |
| the holder knocked out by the hit | nothing |
| Sturdy holder at full HP survives at 1 | fires |
| Disguise (Mimikyu, Metal Claw); Ice Face physical (Eiscue, Karate Chop) | nothing, kept, HP 999 (`WP_BLOCK`) |
| Ice Face, special hit (Flamethrower: the face does not block) | fires |
| Atk +4 / +5 / +6, Sp. Atk 0 | Atk +6 (step trimmed to +2 / +1 / 0), Sp. Atk +2, used up (`WP_ONE_CAP`) |
| Atk +6 and Sp. Atk +6 | **used up**, no stage change, no stats animation (`WP_BOTH_CAP`) |
| Contrary; Simple holder | −2 / −2; +4 / +4; used up (`WP_ABILITY`) |
| Seismic Toss (Fighting) on Snorlax; Struggle | nothing, kept |
| Double: Twister over Dragonite and Snorlax | Dragonite fires, Snorlax keeps it (`WP_SPREAD`) |
| contact hit on a Rough Skin holder | Rough Skin first, then the policy |
| Sheer Force Nidoking's Ice Punch on Garchomp | fires (Sheer Force does not skip this stage) |
| Opportunist foe (Espathra) | the foe copies +2 / +2 (`WP_OPPORTUNIST`) |
| Justified (Crunch on Alakazam) | Atk +3, Sp. Atk +2; from Atk +5: Atk +6, Sp. Atk +2; used up (`WP_JUSTIFIED`) |
| Weak Armor holder | Def −1, Spe +2 (the ability), then Atk +2, Sp. Atk +2 (`WP_WEAK_ARMOR`) |

| Kee / Maranga case (each berry) | Measured |
|---|---|
| Kee: Scratch / Swift / Growl | Def +1, used up / nothing / nothing (`KM_CATEGORY`) |
| Maranga: Swift / Scratch / Growl | Sp. Def +1, used up / nothing / nothing |
| Double Hit; Water Shuriken (2 hits) | once, after the last strike (`KM_MULTI`) |
| the holder knocked out; a substitute takes the hit | nothing |
| at +6 (Iron Defense / Amnesia ×3) | **nothing, kept** (`KM_CAP`) |
| Contrary; Simple; Ripen (Applin) | −1; +2; +2; used up (`KM_ABILITY`) |
| Unnerve attacker | nothing, kept |
| Sheer Force: Fire Punch, Ember (boosted) / Scratch, Swift (not) | nothing, kept / +1, used up (`KM_SHEER_FORCE`) |
| Struggle | Kee +1, used up; Maranga kept (`KM_STRUGGLE`) |
| Double: the holder's partner hits it (Metal Claw / Water Gun) | +1, used up |
| Double: Rock Slide over a Kee holder and a Sitrus holder (HP 520 of 999), both placements | both act, one item each, battler order (`KM_SPREAD`: Kee holder 890, Def +1; Sitrus holder 660) |
| Disguise (Mimikyu) and Ice Face (Eiscue, physical): the hit blocked | **+1, used up**, HP 999 (`KM_BLOCK`) |
| Ice Face, special hit (not blocked) | +1, used up |
| Stamina holder: Def 0 / Def +5 | Def +2 (Stamina, then Kee), used up / Def +6 by Stamina, **Kee kept** (`KM_STAMINA`) |
| Weak Armor holder at Def +6 | Def +5 (Weak Armor), then Kee +1 → +6, **used up** (`KM_WEAK_ARMOR`) |

### 14.2 What differed from the draft

| Draft (section 9, "predicted") | Measured | Consequence |
|---|---|---|
| Disguise / Ice Face blocking the hit stop the berries too (section 9 listed only the policy; the B1c-3a reference was written predicting no berry for a block) | the berry is eaten and the stat raised: the blocked hit counts as the holder damaged for `DamagedStatBoostBerryEffect` | no Disguise / Ice Face gate for Kee / Maranga: the GC (no Disguise) eats the berry too |
| WP at +6 / +6: "used up, no change (to confirm)" | used up, nothing moves | `BISTG_ALWAYS` for the policy confirmed |
| Everything else in section 9 | as predicted | — |

Four first set-ups were the test's own errors, corrected before the
figures above: `EFFECT_NONE` is not a move effect of this build
(`EFFECT_PLACEHOLDER`); Struggle has to be in the moveset of a mon with
explicit moves; Swift hits both foes in a Double (a single-target move for
the partner case); Scratch and Swift do not touch the Ghost Mimikyu (Metal
Claw / Water Gun).

### 14.3 The +6 limit and consumption

| Item | At the limit | Rule |
|---|---|---|
| Weakness Policy | each stat raised as far as it goes (+2 trimmed at +4 / +5); at +6 that stat does nothing; **the item is used up even when both are +6** | `BISTG_ALWAYS` |
| Kee / Maranga | tested **before** anything happens: at +6 (−6 with Contrary) nothing, the berry kept | `BISTG_NEEDS_ROOM` |

The test is the stat at the moment the item acts, after any ability at
`MOVEEND_ABILITIES` has already moved it (14.4). At +6 / +6 the GC will emit
no `EV_STAGE` (the core never emits one for an unchanged stage) and only
`EV_ITEM_CONSUMED`; the reference shows the item's pop-up and "won't go
higher". HP, stages and consumption match; the missing message is the
accepted display difference.

### 14.4 Ability interactions

For each ability the GC does not run: does its absence change whether the
item acts, whether the limit is reached, the raise itself, whether the item
is used up, or later damage? "Own" = only the ability's own effect is
missing (the item behaves as the reference given the stages it sees);
"item" = the item's outcome itself changes, so a gate is needed.

| Ability (holder unless noted) | Weakness Policy | Kee | Maranga |
|---|---|---|---|
| Contrary, Simple | **item** (the raise negated / doubled) | **item** | **item** |
| Disguise, Ice Face (a blocked hit) | **item** (no activation in the reference, activation in the GC) | own (eaten either way) | own |
| Justified, Anger Point, Thermal Exchange, Berserk, Rattled, Steam Engine, Wind Rider | own: the policy is used up whatever the stage (`ALWAYS`); the final Atk differs by the ability's own raise | own (no Def / Sp. Def change) | own |
| Weak Armor | own (Def / Spe only) | **item**: at Def +6 the reference eats the berry (Weak Armor first lowers Def), the GC keeps it | own |
| Stamina, Water Compaction | own | **item**: at Def +5 / +4 the ability reaches +6 first and the reference keeps the berry, the GC eats it | own |
| Anger Shell | own | **item** (Def −1 first) | **item** (Sp. Def −1 first) |
| Cotton Down, Electromorphosis, Seed Sower, Sand Spit, Toxic Debris, Mummy... | own | own | own |
| Color Change, Protean, Libero (the holder's type for later hits) | **item** for later moves (effectiveness) | own | own |
| Tera Shell (not very effective at full HP) | **item** | own | own |
| Ripen | — | already gated (`ItemAbility`) | already gated |
| striker: Unnerve, As One | — | already gated (`ItemAbility`, every Pokemon) | already gated |
| striker: Sheer Force | own (the policy still fires, measured) | **item** (no berry after a boosted move) | **item** |
| striker: Normalize, Aerilate, Pixilate, Refrigerate, Galvanize, Liquid Voice | **item** (the move's type, so its effectiveness) | own (the category is unchanged) | own |
| striker: Mind's Eye (Normal / Fighting on a Ghost) | **item** (an immune hit becomes neutral or super effective on a dual type) | own | own |
| any Pokemon: Delta Stream (a Flying holder's weakness neutral) | **item** | own | own |
| foe: Opportunist; the item Mirror Herb | own: the foe's copy is missing; the policy itself behaves as the reference (Mirror Herb is an unsupported item: every item off already) | own | own |
| Sturdy (the GC runs it) | the holder survives at 1 and the policy fires, as the reference | as the reference | as the reference |

Moves: every move that changes the type, the category or the effectiveness
at run time (Freeze-Dry, Flying Press, Hidden Power, Weather Ball outside
its modelled weathers, Judgment, Shell Side Arm, Photon Geyser, Tera Blast,
Thousand Arrows, Soak, Forest's Curse, Roost) and every fixed-damage move
(Seismic Toss, Night Shade, Super Fang, Endeavor, Counter...) is outside the
exporter's effect whitelist (`ResolveEffects` returns `UNSUP_EFFECT`) or
refused by `UnmodelledMoveFlags`: the GC never runs it, so the difference is
the move's own. Seismic Toss would also eat a Kee Berry in the reference
(fixed damage has a category); with the move never run nothing changes.

### 14.5 Exporter gates: the recommendation for B1c-3b

Every "item" row of 14.4 turns every item off (strict items: refused),
`ITEMS_OFF_ABILITY` with the ability, as Rocky Helmet's rule B. Per holder:

| Gate | Holder (and its copiers) | Strikers |
|---|---|---|
| Weakness Policy | Contrary, Simple, Disguise, Ice Face, Color Change, Protean, Libero, Tera Shell | Normalize, Aerilate, Pixilate, Refrigerate, Galvanize, Liquid Voice, Mind's Eye |
| Kee Berry | Contrary, Simple, Weak Armor, Stamina, Water Compaction, Anger Shell | Sheer Force |
| Maranga Berry | Contrary, Simple, Anger Shell | Sheer Force |
| field (any Pokemon of the request) | Delta Stream with a Weakness Policy holder | — |
| copiers | holder: Trace, Imposter, Receiver, Power of Alchemy, Wandering Spirit (it may take any holder ability above) | Trace, Imposter, Wandering Spirit; Receiver, Power of Alchemy with partners (they may take a striker ability above) |

Strikers per format, as `ContactHitGate`: Single and Rotation every Pokemon
of the other side; Double and Triple also every other Pokemon of the
holder's own side (a partner's move on every adjacent Pokemon; the reference
measures the partner hit in a Double). Receiver and Power of Alchemy count
with partners (every format but Single). Checked against references: Single
and Double. Triple and Rotation have no Expansion reference: their strikers
are the GC's own specification (as B1c-2).

Not gated (each would over-normalise; all "own" in 14.4): Disguise / Ice
Face for the berries (measured: eaten either way), Sheer Force for the
policy (measured: fires), Justified, Anger Point and the other raises before
the policy, Opportunist (0 of the 2,040 sets), Weak Armor / Stamina for the
policy. Already gated and kept: Klutz, Ripen, Unnerve, As One, Harvest, Cud
Chew, Symbiosis, Unburden (`ItemAbility` / `ConsumableItemAbility`).

Unsafe acceptance checked: the copiers (an Imposter holder takes the foe's
Contrary; a Trace striker takes a foe's Pixilate), the move's type and
category at run time and fixed damage (all unsupported moves), Tera (no
gimmicks: `RULE_NO_GIMMICKS`), type-changing moves on the holder
(unsupported). Not checked: abilities changed by moves (Skill Swap,
Entrainment, Worry Seed: unsupported moves, never run).

In the 2,040 sets (14.8; abilities printed by the coverage test): the 7
Weakness Policy holders have Sturdy, Hydration, Shell Armor, Solid Rock,
Weak Armor, Stance Change and Full Metal Body, none of them a policy gate
(Weak Armor gates the Kee Berry only); the Kee holder has Harvest
(`ItemAbility`: every item off today and after B1c-3b).

### 14.6 The V23 record: generic or exact

| | Generic (any timing × condition × mask × delta × rule) | **Exact (recommended)** |
|---|---|---|
| Accepts | every combination the layout can hold: Kee's record on a special hit, a drop, Speed +1 at TARGET_HIT, `NEEDS_ROOM` for the policy... | only the two shapes the references verified: `STAGE(TARGET_HIT, SUPER_EFFECTIVE, 0, ATK|SPA, +2, ALWAYS, CONSUMED)` and `STAGE(MOVE_DAMAGED, CATEGORY, PHYSICAL → DEF / SPECIAL → SPD, +1, NEEDS_ROOM, CONSUMED)` |
| Risk | the GC runs combinations nobody measured (Contrary-aware limit for a drop, a mask of several stats with `NEEDS_ROOM`) | none known; a new item needs a reference and a validator line |
| Validator | ranges only | ranges plus the two shapes; one stage record per item, no other record beside it |

The failing-first refusals (14.7) encode the exact rule: every field out of
range and every unverified combination is refused.

### 14.7 GC failing-first (`tools/hit-stat-items-tests.sh`)

The cases write the provisional V23 bytes into an encoded V22 request (the
version byte and each holder's 8 record bytes, found by its item header and
a stand-in record) and run the GC's start path. **Today: 37 cases, 0
started (37 refused at the start: the decoder knows no V23), 37 effect
checks failed; refusals 30 of 30 hold; 77 holder blocks patched** (the
patcher found every holder, the reserves included). The script exits 1
today, as it must; ASan / UBSan clean.

| Must pass after B1c-3b (37 cases) | |
|---|---|
| Weakness Policy, Single | ×2 and ×4 (Atk then Sp. Atk `EV_STAGE` with `.item`, after `EV_DAMAGE`, then one `EV_ITEM_CONSUMED` condition 7); neutral, resisted, immune, Struggle: kept; substitute: kept; substitute broken then the holder; two strikes: once, between them; holder knocked out: nothing; Atk +4 / +5 / +6: Atk +6, Sp. Atk +2, used up; +6 / +6: no `EV_STAGE`, `EV_ITEM_CONSUMED` alone names it |
| Weakness Policy, Double | a spread move: the super-effective holder only |
| Kee and Maranga (each) | own category: +1 then `EV_ITEM_CONSUMED` condition 8; the other: kept; two strikes: once after the last; +6: kept; knocked out: nothing; substitute: kept; Struggle: Kee used, Maranga kept; Double partner's hit (every adjacent); Double spread over two holders, left first, after the second hit; Triple centre spread over three; Rotation front |

| Must stay refused (30) |
|---|
| a V23 record in a V22 and in a V21 request; timing 0, `BITIME_CONTACT_HIT`, 9, the policy at `MOVE_DAMAGED`, a berry at `TARGET_HIT`; condition 0 and 3; the policy's argument not 0; category status and 3; mask 0, with accuracy, bit 7; delta 0, +7, −7; no `BIREC_CONSUMED`; flag 2; stage rule 2; unverified: the policy with `NEEDS_ROOM`, a berry with `ALWAYS`, a berry +2, the policy Atk only, a berry Def and Sp. Def, Kee's record on special hits, a drop; two stage records; a stage record beside another |

The refusals hold today because nothing V23 exists; after B1c-3b each must
hold for its own field (B1c-3b checks the reason per case).

### 14.8 The V22 baseline of the 2,040 sets (measured)

`GC Weakness Policy export coverage` (17 chunks of 120, the set-up of
`gc_v20_coverage.c`: each set as the player's lead, level 50, IVs 31, against
a plain Snorlax, request V22). This is the V22 figure; the V20 / V21 counts
of earlier milestones are a different roster version and are not compared.

| V22, all 2,040 sets | Count |
|---|---:|
| Requests built (non-strict) | **1,996** |
| Items simulated | **1,188** |
| Strict items accepted | **1,188** |
| Strict everything accepted (items, abilities and moves run) | **133** |
| Weakness Policy / Kee / Maranga holders | 7 / 1 / 0 |

| B1c-3 gain | Measured upper bound (the holders holding nothing) | Expected with the 14.5 gates |
|---|---:|---:|
| Items simulated | +8 (7 + 1) | **+7** (the Kee holder has Harvest: off anyway) |
| Strict items accepted | +8 | **+7** |
| Strict everything | 0 | 0 |
| Requests built | 0 | 0 |

The "expected" column is an estimate from the gates of 14.5 and the
holders' abilities; it is measured when B1c-3b exists. Today every holder
is unsupported (V17-V22: `BICLASS_UNSUPPORTED`, every item off, strict
items refused; `GC Weakness Policy export: V17-V22 send the policy and the
hit berries as unsupported`).

### 14.9 Reusing the events

| Requirement | Found |
|---|---|
| an item's stage change is identified | `EV_STAGE` with `.item` ≠ 0 and `move_id` 0: no other emitter sets the union (`apply_stat` sets `move_id`; the ability's `stage_change` and Intimidate-like hooks leave it 0 and follow an `EV_ABILITY`) |
| not confused with a move's or an ability's | as above; Dolphin's `PH3 EVENT` already prints the union (`ability=`) and the replay compares every field |
| several stats never consume twice | one `EV_ITEM_CONSUMED` after all `EV_STAGE` of the record (the failing-first case "used up once") |
| consumption with no stage change | `EV_ITEM_CONSUMED` alone (+6 / +6) |
| the consumption alone names the item | `EV_ITEM_CONSUMED.item` and `condition` = `BITIME_TARGET_HIT` |
| replay and trace | no new kind; the trace hashes every field, so V23 traces will differ only where V23 records exist |
| presentation | `EV_STAGE` shows "Stat stage changed." without the item (`animation.c`), `EV_ITEM_CONSUMED` shows nothing: B1c-3b gives the item's stage change a message of its own (a presentation message kind, not an event) and decides the +6 / +6 display (the accepted difference) |

Reusing the two kinds is sound; the presentation needs work in B1c-3b.

### 14.10 Regression and binary identity

| Check | Result |
|---|---|
| GC default `battle_test` (-O2 -Werror) | pass; output byte for byte that of 7e0a095 |
| ASan / UBSan `battle_test`, presentation test (both builds) | pass |
| `tools/v20-tests.sh`, `shell-bell-tests.sh`, `rocky-helmet-tests.sh` | 14 / 14; 17 cases, refusals 12 / 12; 20 cases, 36 checks, refusals 3 / 3 |
| fixed-seed traces V11-V22 | byte for byte those of 7e0a095 (V11 "codec failed" in both, as before) |
| GC sources outside the test | unchanged from 7e0a095 (only `battle_test.c` under `GC_TEST_HIT_STAT_ITEMS`, the new script and documents): the DOL inputs are those of the release-13 DOL (365,632 B), not rebuilt |
| Frontier normal ROM | rebuilt: SHA-256 `037053f8…21df`, that of M4-B1c-2c (test files only) |
| Frontier `make check -j8` | 7,130 tests (c2c 7,097): PASS 4,214, FAILED 2,455 (the known failures, unchanged); compared test by test with the c2c log: 0 tests changed status, 33 new tests all PASS (18 + 13 references, 2 exporter) |

### 14.11 B1c-3b

B1c-3b can start after the owner's approval (14.12): the references fix
the behaviour, the failing-first cases and refusals exist, and the gates and
the record rule are measured or derived from measurements. Still to decide
there: the presentation message of 14.9, and Kee / Maranga beside another
Pokemon's HP berry in one spread move: the reference runs each battler's
one item in battler order (measured, `KM_SPREAD`); the GC already runs the
other Pokemon's HP berries in `bc_items_after_action`'s first pass, where
section 5 puts the berry hook, so B1c-3b adds a GC case with a Sitrus holder
and checks the event order against `KM_SPREAD`.

### 14.12 Approvals needed before B1c-3b

1. Fix V23 as provisional so far: `BITEM_STAGE` = 7, `BITIME_TARGET_HIT` =
   7, `BITIME_MOVE_DAMAGED` = 8, conditions 1 / 2, rules 0 / 1.
2. The exact record rule (14.6): only the two verified shapes, one stage
   record per item.
3. The gates of 14.5, and not gating the "own" rows (Disguise / Ice Face for
   the berries, Sheer Force for the policy, Opportunist).
4. The presentation: an item stage message, and the +6 / +6 case shown by
   the consumption alone (or no message).
5. Kee / Maranga beside another Pokemon's HP berry: the reference's battler
   order (one item per Pokemon).

## 15. M4-B1c-3b: implementation and verification (2026-12-10)

Branches: GC `milestone4b1c3b` (from `milestone4b1c3a` d3e9b54), Frontier
`frontier-gc-m4b1c3b` (from `frontier-gc-m4b1c3a` 3519e43324, remote `gc`).
The owner approved 14.12 and asked for four checks before the code (15.5).
Release 13 kept; no Lab fixture, not run in Dolphin (B1c-3c).

Implemented: Weakness Policy, Kee Berry, Maranga Berry. Nothing else: the
four type-reaction items and every other unsupported item stay
`BICLASS_UNSUPPORTED`.

### 15.1 Request V23

V23 is the V22 layout plus one record kind. Sizes, the 4-record limit and
the 3,165 B maximum are unchanged; a holder's item block grows from 4 to
12 B.

| Byte | `BITEM_STAGE` (7) | Weakness Policy | Kee Berry | Maranga Berry |
|---|---|---|---|---|
| 1 | timing | `BITIME_TARGET_HIT` (7) | `BITIME_MOVE_DAMAGED` (8) | 8 |
| 2 | condition | `BISTG_SUPER_EFFECTIVE` (1) | `BISTG_MOVE_CATEGORY` (2) | 2 |
| 3 | its argument | 0 | `BCAT_PHYSICAL` | `BCAT_SPECIAL` |
| 4 | stat mask | Atk and Sp. Atk | Def | Sp. Def |
| 5 | stages (s8) | +2 | +1 | +1 |
| 6 | rule | `BISTG_ALWAYS` (0) | `BISTG_NEEDS_ROOM` (1) | 1 |
| 7 | flags | `BIREC_CONSUMED` | `BIREC_CONSUMED` | `BIREC_CONSUMED` |

`item_stage_valid` accepts these three records and nothing else, from V23
only, as the item's only record. Over every value of six fields and the
useful range of the delta, `test_v23_wire` tries 8,355,840 records: 3 are
valid. Refused: another stat or mask, a drop, another amount, another
timing, a category paired with the other stat, the other rule, a missing or
extra flag, a second record, a V22 or older request.

### 15.2 Where the items act

| | Weakness Policy | Kee / Maranga Berry |
|---|---|---|
| Hook | `bc_item_target_hit`, the last step of `hit_aftermath` | `move_damaged`, in `bc_items_after_action` |
| Reference | `MOVEEND_ITEM_EFFECTS_TARGET` | `MOVEEND_KEE_MARANGA_HP_THRESHOLD_ITEM_TARGET` |
| How often | after each strike, until used up | once, after the whole move |
| Reads | that strike's matchup (quarters, above 4) | the move's facts for that Pokemon (15.3) and its category |
| At +6 | used up, whatever room there is | kept |
| Order | after Rough Skin / Iron Barbs, before the next strike; in the second pass of a spread move with the matchup kept from the first | Pokemon by Pokemon in the reference's order, each one's hit stat berry, then its HP; before Life Orb and Shell Bell |

Both need a holder that still stands. Struggle has no type, so it never
fires the policy; it is physical, so it feeds the Kee Berry. Neither asks
whether the attacker still stands.

### 15.3 What counts as "was hit"

The two conditions are not the same, so the move's end keeps the facts apart
per target position instead of one "was damaged" bit (`BcMoveEnd.target`,
`BcTargetHit`):

| Fact | Field | Read by |
|---|---|---|
| a strike hit the Pokemon itself (`damagedByAttack`), even for 0 HP | `body` | the berries |
| a strike hit its substitute | `substitute` | nothing yet |
| HP the Pokemon itself lost | `hp_lost` | nothing yet |
| which Pokemon was hit | `mon` | the berries: one that a forced switch brought in was not hit |
| fainted | `mon->fainted` (its own state) | both |
| category of the move that ran | `BcMoveEnd.category` | the berries |
| matchup of the strike | argument of `bc_item_target_hit` | the policy |

Measured against Expansion (`gc_hit_stat_gate_reference.c`) and run in the GC
(`test_v23_hit_facts`): a Sturdy holder with 1 max HP loses nothing and still
uses any of the three; a strike after the one that broke the substitute is a
hit, the one that broke it is not; a forced switch leaves both Pokemon's
berries alone; recoil and confusion are no hit.

**Where the GC agrees only because it does not run an ability.** In Expansion
a Disguise or Ice Face that blocks the damage stops the policy but not the
berries. The GC runs neither ability: its holder loses HP, `body` is true and
the berries are eaten, the same answer for another reason. If the GC ever
runs them, the block must set `body` and leave `hp_lost` at 0, and the policy
must look at the block. They are not part of this milestone.

### 15.4 Exporter gates (final)

`HitStatGate` runs after the older gates, once per holder. A hit turns every
item off (`ITEMS_OFF_ABILITY`); strict items refuse the battle.

| Item | Holder | Pokemon that can strike it |
|---|---|---|
| Weakness Policy | Contrary, Simple, Disguise, Ice Face, Color Change, Protean, Libero, **Forecast, Mimicry, Zen Mode**, Tera Shell, **Tera Shift** | Normalize, Aerilate, Pixilate, Refrigerate, Galvanize, **Dragonize**, Liquid Voice, Mind's Eye; **Mega Sol if it knows Weather Ball** |
| Kee Berry | Contrary, Simple, Weak Armor, Stamina, Water Compaction, Anger Shell | Sheer Force |
| Maranga Berry | Contrary, Simple, Anger Shell | Sheer Force |
| every one | Trace, Imposter, Receiver, Power of Alchemy, Wandering Spirit | Trace, Imposter, Wandering Spirit; Receiver and Power of Alchemy in every format but Single |

| Weakness Policy, any Pokemon of the battle, the holder included | |
|---|---|
| Delta Stream | always |
| **Primordial Sea, Desolate Land, Orichalcum Pulse, Sand Spit** | if a Pokemon that can strike the holder knows Weather Ball |

**Bold**: not in the recommendation of 14.5, added after new references
(below). Who can strike, as `ContactHitGate`: every Pokemon of the other
side, reserves and Rotation's back included; in Double and Triple also the
rest of the holder's own side.

The rule behind the lists: gate when a hit lands in both engines but the item
reads it differently. An ability that only stops or allows the hit, or moves
a stage at another time, is not listed: that battle differs with or without
the item.

Changes from 14.5, each measured in `gc_hit_stat_gate_reference.c` (16
tests):

| Added | Why |
|---|---|
| Forecast, Mimicry, Zen Mode (holder) | change its own types: a Castform in sun is weak to Water, a Mimicry holder on Electric Terrain no longer to Fighting, Galarian Zen Mode adds Fire |
| Tera Shift (holder) | enters as the form with Tera Shell |
| Dragonize, Mega Sol with Weather Ball (striker) | change the move's type |
| four weather abilities with Weather Ball | a weather the GC does not run gives Weather Ball another type |

Not gated: Scrappy (the GC runs it), Sheer Force for the policy (it fires),
Disguise and Ice Face for the berries (eaten either way), Justified, Anger
Point and other raises for the policy (used up at any stage), Opportunist.

### 15.5 The four checks made before the code

1. **Opportunist: no gate.** The holder's stages and the use are right; only
   the foe's copy is missing, as after any move that raises stages.
2. **Disguise / Ice Face beside a berry: no gate.** The use agrees (15.3).
   The HP differs by the block itself, with or without the berry.
3. **Stage abilities against the cap.** Only those that move the berry's own
   stat with the same hit, before the berry, change the decision: Stamina,
   Weak Armor and Water Compaction for Kee, Anger Shell for both. Measured:
   Water Compaction from +4 reaches +6 and the berry is kept; Anger Shell
   leaves +6 and the berry is eaten.
4. **Existing item gates.** `ItemAbility` (Klutz, Ripen, Unnerve, both As
   One, Harvest, Gluttony, Cheek Pouch, Unburden, Symbiosis and others)
   looks at every Pokemon in every version and applies to V23 as it is;
   `ConsumableItemAbility` (Cud Chew) covers the new berries. Neither was
   changed.

### 15.6 Events and screen

`EV_STAGE` with `item` set: `user` = `target` = the holder, the stat, the
stage reached. One event per stat that rose, then one `EV_ITEM_CONSUMED`
(`condition` = the timing, 7 or 8). `item` is 0 in a move's or an ability's
`EV_STAGE`. The screen shows `MSG_ITEM_STAGE`, "Its held item raised a
stat!", with the item, the stat and the stage; a presentation message, not a
new event.

With Attack and Sp. Atk both at +6 the policy gives `EV_ITEM_CONSUMED` alone
and the screen shows nothing, as it shows nothing for any other consumption
event. Accepted by the owner as a known display difference.

### 15.7 Tests

| Check | Result |
|---|---|
| the 37 failing-first cases | 37 started, 54 checks, 0 failed |
| the 30 refusals | 30 hold, and all 30 requests start once their one fault is removed |
| `test_v23_wire` | 3 valid records of 8,355,840; round trip; +8 B per holder |
| `test_v23_hit_facts` | 17 facts (15.3), a knocked-out Rotation front included |
| `test_v23_order` | 10 orders: Rough Skin, the berry beside HP berries, Life Orb and others |
| `test_v23_same_as_v22` | 120 V22 battles, 1,271 turns, relabelled V23: the same |
| `test_v23_random_formats` | 240 battles in four formats: 142 / 439 / 215 uses (policy / Kee / Maranga), 938 stage events |
| Expansion references | 31 of 14.1 and 16 new: all pass |
| `gc_hit_stat_v23_export.c` | 7 pass. Gate table: 8,160 checks over four formats and both sides, 0 wrong; every ability in the game on the holder and on a foe, 0 wrong; Weather Ball 576 checks; 57 moves that change a type, matchup, category or ability: all unsupported in four formats; V22 still sends the three as unsupported |
| Exporter bytes on GC Native | 5 requests (four of 1,021 B, one of 1,389 B) decode, re-encode to the same bytes and run: policy +2 / +2 and used; neutral hit, kept; Kee +1; Maranga +1; Rock Slide into Charizard (knocked out, policy kept) and a Snorlax (Kee eaten) |

Mutations, each alone, in a copy:

| Part | Mutants | Found |
|---|---:|---:|
| GC core, record rule, wire, screen | 44 | 43 |
| Exporter gate and records | 66 | 66 |

The one GC mutant that survives lets the move's user pass the berry's check:
a move never strikes its own user, so the behaviour is the same. The first
run had a second survivor, the berry's own "holder still stands" test. It
matters in Rotation, where the front stays in the order of checks after it
fainted. The code was right and had no test; `test_v23_hit_facts` now has it.
The exporter mutants go both ways: every ability left out of its list, one at
a time (42), and 24 that widen or narrow a rule (another item's list, the own
side always or never, Receiver in Single, Mega Sol or a weather without
Weather Ball, reserves ignored, the records sent in V22).

### 15.8 Regression

| Check | Result |
|---|---|
| GC Native -O2 -Werror, ASan / UBSan, presentation (both) | pass |
| `tools/v20-tests.sh`, `shell-bell-tests.sh`, `rocky-helmet-tests.sh`, `hit-stat-items-tests.sh` | exit 0 |
| fixed-seed traces V11-V22 | byte for byte those of d3e9b54 |
| Frontier `make check -j8` | 7,153 tests (B1c-3a 7,130): PASS 4,237 (+23, the new tests), FAILED 2,455, KNOWN_FAILING 19, TO_DO 419, EXPECT_FAILING 9, ASSUMPTION_FAIL 14; compared test by test, no test changed status |

### 15.9 The 2,040 sets

Set-up of 14.8: each `gBattleFrontierMons` set as the player's lead, level
50, IVs 31, in a Single against a plain Snorlax (Immunity, Tackle, no item);
V22 and V23 in the same run.

| | V22 | V23 | Change |
|---|---:|---:|---:|
| Requests built | 1,996 | 1,996 | 0 |
| Items simulated | 1,188 | 1,195 | +7 |
| Strict items accepted | 1,188 | 1,195 | +7 |
| Strict everything accepted | 133 | 133 | 0 |

The 7 are the Weakness Policy sets (91, 168, 170, 666, 998, 1616, 1914). The
one Kee Berry set (128) has Harvest, an existing gate. No set holds a Maranga
Berry. The opponent has no gated ability, so this is the gain without a
gating foe: 103 of the 2,040 sets carry a striker-side or field ability that
gates the policy, and 114 one that gates a berry, if they face a holder.

### 15.10 Size and speed

| | B1c-3a | B1c-3b | Change |
|---|---:|---:|---:|
| `companion.dol` (release 13) | 365,632 B | 367,648 B | +2,016 B |
| its ELF text / data / bss | 293,094 / 72,280 / 3,002,624 | 294,678 / 72,668 / 3,002,624 | +1,584 / +388 / 0 |
| ROM ELF text / data / bss | 25,742,114 / 644,724 / 260,580 | 25,744,198 / 644,724 / 260,580 | +2,084 / 0 / 0 |
| `pokeemerald.gba` (padded to 32 MiB) | 33,554,432 B, SHA-256 037053f8… | 33,554,432 B, SHA-256 5405b5a4… | 0 |
| ROM space in use | 26,386,844 B | 26,388,928 B | +2,084 |
| EWRAM / IWRAM, static | 232,052 / 28,532 B | 232,052 / 28,532 B | 0 / 0 |
| Request maximum | 3,165 B | 3,165 B | 0 |
| a holder's request | | +8 B per holder | |
| largest holder request in the 2,040 sets (set 1914, Single) | 1,061 B | 1,069 B | +8 |
| largest request of all 2,040 sets in V23 (no holder of the three) | | 1,109 B | |

Most events in one turn over 240 random battles (Single / Double / Triple /
Rotation): 16 / 24 / 41 / 16 with the three items, 14 / 22 / 37 / 18 in the
same battles without them, of `BC_MAX_EVENTS` 1,992.

On the GC `Battle` (4,228 B), `EventLog` and `BattleRequest` keep their size;
`BcMoveEnd`, on the stack, grows from 12 to 88 B and the move's context holds
the same per-target facts.

Time of `battle_run_turn` on the host (x86-64, -O2, 1,600 battles in four
formats, best of 9, two rounds): V22 battles 4.72 and 4.74 µs a turn before,
4.71 and 4.74 µs after. The same battles as V23: 4.86 and 4.82 µs. With every
Pokemon holding one of the three: 4.60 and 4.56 µs (other battles, fewer
turns). Not measured on a GameCube or in Dolphin.

### 15.11 Known differences and what is not verified

- The policy used up at +6 / +6 has no message (15.6).
- A holder's faint is announced at the hit (ABL-G04, unchanged).
- Triple and Rotation have no Expansion reference; there the GC is checked
  against its own rule only.
- A partner's single-target move cannot be aimed at an ally in the GC; a
  partner reaches a holder only with a move that hits every adjacent Pokemon.
- Mummy and Lingering Aroma are not gated, as for Rocky Helmet.
- Disguise, Ice Face and Opportunist are not run (15.3, 15.5).
- Not run in Dolphin or over JoyBus here (done in B1c-3c, section 16), nor on
  hardware.

## 16. M4-B1c-3c: V23 on the GBA → GC path (Dolphin, JoyBus)

Branches `milestone4b1c3c` (GC) and `frontier-gc-m4b1c3c` (Frontier, in
`PokeEm-expansion-CanuseJP-GC`: Lab fixtures, debug entries, tests). Release
13 and request/APP V23 kept. The battle core, the protocol and the exporter
are those of M4-B1c-3b; no battle feature or item was added. **One defect was
found and fixed, in the GC's screen only (16.5): the three items had no
name.** It changes the DOL, so every battle was run again on the fixed one;
the figures below are that final run's.

### 16.1 Environment

| | |
|---|---|
| Emulator | Dolphin 2609b, integrated mGBA on port 2, the M4-B1c-2c test profile with a copy of the Frontier save (profile restored afterwards) |
| Frontier ROM | SHA-256 `6dcb50464ee12331f4b2fda950cd9a14f1a2063e69590dd223d11b455d6ec100`, SHA-1 `93901de6c394226142561986ec30fff046c6df6b` |
| DOL | 367,648 B, SHA-256 `bd64763e5364de8d71a39868e9fad61c7ccaf03bb7b4d175a8d2708ce8675c43`, built from 14555fd (release 13). M4-B1c-3b's was `77281e2c4e3a3b9d…`, the same size |
| Versions | release 13, request/APP V23 (L163, L164: V22) |

Battles start from the debug menu → Utilities → **GC V23 Lab...** (L126-L193,
after the untouched L01-L125), with `RULE_FIXED_SEED` and battle id
`0x4C4142nn` as the seed. The GC logs every request byte (PH9 REQ), items,
events, states, actions and the result.

### 16.2 How a battle passes

Three independent checks, so that the GC and its native build being wrong in
the same way is not a pass:

1. **Expected values.** Which holder uses which item in which turn, the stat,
   the stage reached and the timing were written down from the Expansion
   references (sections 14 and 15) and the fixture, not from GC output. They
   are compared with the Dolphin log, and no other item event may appear.
2. **Request.** Length and CRC-32 equal MODE's; the decoded request equals
   the exporter test's build of the same fixture but for the trainer class
   and OT ids, which come from the running game.
3. **GC Native.** The battle is replayed from its own PH9 bytes, seed and
   commands; every event, state and result line must be equal.

All 56 battles pass all three (1,280 logged lines, 0 different). Together they
use the three items 44 times (Policy 22, Kee 10, Maranga 12) and a Sitrus
Berry 3 times. In the first run, on the older DOL, the player never turned in
L192; its key plan was corrected, and the final run turns Kee, Maranga and
Policy to the front.

Triple and Rotation have no Expansion reference. There check 1 is the rule of
the Single and Double references applied to those formats, so what is shown is
GC Native = Dolphin = that rule, not Expansion compatibility.

### 16.3 The battles

"foe 2" is the foe's second position. Policy, Kee, Maranga = the three items;
each entry is one `EV_ITEM_CONSUMED`, with the stages its `EV_STAGE` lines
reached.

| Lab | Format | Case | Used in Dolphin | Request (B) |
|---|---|---|---|---|
| L126 | Single | x2: +2 / +2, used up; the second x2 hit does nothing more | T1 foe 1 Policy: Atk to +2, SpA to +2 | 1021 |
| L127 | Single | x4 | T1 foe 1 Policy: Atk to +2, SpA to +2 | 1013 |
| L128 | Single | neutral, resisted and immune keep it; then x2 | T4 foe 1 Policy: Atk to +2, SpA to +2 | 1045 |
| L129 | Single | Attack at +6 already: Sp. Atk +2 only | T4 foe 1 Policy: SpA to +2 | 1029 |
| L130 | Single | Attack at +5 (Growl): trimmed to +6, Sp. Atk +2 | T4 foe 1 Policy: Atk to +6, SpA to +2 | 1037 |
| L131 | Single | both at +6 (Work Up): no stage, still used up | T7 foe 1 Policy: no stage | 1037 |
| L132 | Single | Double Kick: after the first strike, once | T1 foe 1 Policy: Atk to +2, SpA to +2 | 1021 |
| L133 | Single | the substitute takes a x2 hit: kept; Double Kick breaks it and hits: used | T3 foe 1 Policy: Atk to +2, SpA to +2 | 1021 |
| L134 | Single | the hit knocks the holder out: nothing | none | 1021 |
| L135 | Single | Sturdy leaves 1 HP: used | T1 foe 1 Policy: Atk to +2, SpA to +2 | 1013 |
| L136 | Single | Rough Skin knocks the attacker out first: still used | T1 foe 1 Policy: Atk to +2, SpA to +2 | 1013 |
| L137 | Single | Iron Barbs, then the policy | T1 foe 1 Policy: Atk to +2, SpA to +2 | 1013 |
| L138 | Single | the foe has 1 PP, then Struggles: kept | none | 1021 |
| L139 | Single | Struggle is physical: eaten | T2 own 1 Kee: Def to +1 | 1021 |
| L140 | Single | Struggle is physical: kept | none | 1021 |
| L141 | Single | a special hit keeps it, a physical one: Def +1, once | T2 foe 1 Kee: Def to +1 | 1021 |
| L142 | Single | a physical hit keeps it, a special one: Sp. Def +1, once | T2 foe 1 Maranga: SpD to +1 | 1021 |
| L143 | Single | Double Kick into Iron Barbs: eaten after both strikes | T1 foe 1 Kee: Def to +1 | 1013 |
| L144 | Single | Twin Beam (special): eaten after the last strike | T1 foe 1 Maranga: SpD to +1 | 1013 |
| L145 | Single | Def at +6 (Iron Defense): kept | none | 1021 |
| L146 | Single | Sp. Def at +6 (Amnesia): kept | none | 1021 |
| L147 | Single | a hit on the substitute keeps it; Double Kick breaks it and hits: eaten | T3 foe 1 Kee: Def to +1 | 1037 |
| L148 | Single | the same with Water Gun and Twin Beam | T4 foe 1 Maranga: SpD to +1 | 1029 |
| L149 | Single | the hit knocks the holder out: nothing | none | 1013 |
| L150 | Single | the same | none | 1013 |
| L151 | Single | Dragon Tail: neither the holder that left nor the one that came eats; Tackle: that one does | T2 foe 1 Kee: Def to +1 | 1397 |
| L152 | Single | Disguise is not run: the hit costs HP, the berry is eaten (Expansion: no HP, eaten) | T1 foe 1 Kee: Def to +1 | 1005 |
| L153 | Single | the boundary: the hit knocks the holder out here, Expansion's stands and eats | none | 1005 |
| L154 | Double | Surf into the partner (x2), a foe (x2) and a foe (neutral): per target | T1 own 2 Policy: Atk to +2, SpA to +2; T1 foe 1 Policy: Atk to +2, SpA to +2 | 1389 |
| L155 | Double | the partner and a foe eat Maranga, a foe keeps Kee | T1 own 2 Maranga: SpD to +1; T1 foe 2 Maranga: SpD to +1 | 1389 |
| L156 | Double | the partner and a foe eat Kee, a foe keeps Maranga | T1 foe 1 Kee: Def to +1; T1 own 2 Kee: Def to +1 | 1397 |
| L157 | Double | battler order: foe left Sitrus, partner Maranga, foe right Sitrus | T1 own 2 Maranga: SpD to +1 | 1389 |
| L158 | Double | Earthquake: each policy with its strike, then Kee, then the user's Life Orb | T1 own 2 Policy: Atk to +2, SpA to +2; T1 foe 2 Policy: Atk to +2, SpA to +2; T1 foe 1 Kee: Def to +1 | 1413 |
| L159 | Triple | both allies and three foes, five items | T1 foe 1 Policy: Atk to +2, SpA to +2; T1 own 1 Maranga: SpD to +1; T1 foe 2 Maranga: SpD to +1 | 1765 |
| L160 | Triple | out of reach (the far ally and foe): kept | T1 foe 1 Maranga: SpD to +1; T1 own 2 Maranga: SpD to +1; T1 foe 2 Maranga: SpD to +1 | 1765 |
| L161 | Rotation | Karate Chop into whichever holder is in front; the back keeps its items | T1 foe 2 Policy: Atk to +2, SpA to +2 | 1757 |
| L162 | Rotation | every front is knocked out: it keeps its item, and so does the next one | none | 1757 |
| L163 | Single | V22: unsupported: every item off | items off (`00ba`) | 1013 |
| L165 | Single | Stamina gates Kee only: accepted, Maranga eaten | T1 foe 1 Maranga: SpD to +1 | 1005 |
| L166 | Single | Weak Armor (holder) and Sheer Force (striker) gate the berries only: accepted, used | T1 foe 1 Policy: Atk to +2, SpA to +2 | 997 |
| L167 | Single | Orichalcum Pulse, and only the holder itself knows Weather Ball: accepted, used | T1 own 1 Policy: Atk to +2, SpA to +2 | 1061 |
| L168 | Single | Weather Ball in a sun the GC runs (Fire x2 on Ice): accepted, used | T1 own 1 Policy: Atk to +2, SpA to +2 | 1053 |
| L169 | Single | gate: the holder's Contrary | items off (`00ba`) | 1005 |
| L171 | Single | gate: the holder's Trace | items off (`00ba`) | 1005 |
| L174 | Single | gate: the holder's Protean | items off (`00ba`) | 1013 |
| L175 | Single | gate: the foe's Pixilate (it would turn Tackle into a x2 hit) | items off (`00ba`) | 1013 |
| L178 | Double | gate: the partner's Delta Stream; the Flying holder is hit by Rock Slide | items off (`00ba`) | 1373 |
| L180 | Double | gate: the partner's Primordial Sea, Weather Ball in the foe's reserve | items off (`00ba`) | 1765 |
| L181 | Single | gate: the foe's Sheer Force | items off (`00ba`) | 1005 |
| L183 | Single | gate: the holder's Weak Armor | items off (`00ba`) | 1005 |
| L185 | Single | gate: the holder's Water Compaction | items off (`00ba`) | 1005 |
| L188 | Single | existing gate: the holder's Harvest | items off (`00ba`) | 1005 |
| L190 | Rotation | gate: the foe's Receiver | items off (`00ba`) | 1725 |
| L191 | Triple | gate: the partner's Pixilate | items off (`00ba`) | 1749 |
| L192 | Rotation | the player turns Kee, Maranga and Policy to the front, each hit x2 by a physical move: Maranga is kept | T1 own 2 Kee: Def to +1; T3 own 2 Policy: Atk to +2, SpA to +2 | 1773 |
| L193 | Double | the front holder is knocked out with its berry; the reserve in its place uses its own policy | T2 foe 1 Policy: Atk to +2, SpA to +2 | 1757 |

Accepted battles carry `rules=02b8` (`RULE_STRICT_ITEMS`), normalised ones
`00ba` (`RULE_IGNORE_ITEMS`). A normalised battle keeps its item ids and
records in the request and has no stage or consumption event from an item.

### 16.4 Refusals on the GBA (strict items)

| Lab | Format | Gate | GBA text after "Strict items: " |
|---|---|---|---|
| L164 | Single, V22 | Kee Berry before V23 | not simulated: アッキのみ |
| L170 | Single | the holder's Simple | item ability: たんじゅん |
| L172 | Double | Imposter in the foe's reserve | item ability: かわりもの |
| L173 | Single | the holder's Color Change | item ability: へんしょく |
| L176 | Rotation | Refrigerate third on the foe's side | item ability: フリーズスキン |
| L177 | Triple | Delta Stream third on the foe's side | item ability: デルタストリーム |
| L179 | Single | Orichalcum Pulse with Weather Ball | item ability: ひひいろのこどう |
| L182 | Double | the partner's Sheer Force | item ability: ちからずく |
| L184 | Single | the holder's Stamina, Kee | item ability: じきゅうりょく |
| L186 | Single | the holder's Anger Shell | item ability: いかりのこうら |
| L187 | Single | the foe's Unnerve (older gate) | item ability: きんちょうかん |
| L189 | Single | the holder's Disguise, Policy | item ability: ばけのかわ |

Each text was read on the GBA screen, and the GC logged no line while it was
open: nothing was sent. These are representatives. All gates of 15.4 are
covered by the exporter tests (`gc_hit_stat_v23_export.c`,
`gc_hit_stat_gate_reference.c`); `gc_v23_lab_export.c` builds all 68 fixtures
through `Init` as a Dolphin run does.

### 16.5 The GC screen, and the defect found there

On the M4-B1c-3b DOL the message "Its held item raised a stat!" said **"Item
#502"** and "Item #580" where the item's name belongs. Before a battle the GC
fetches the names it may show; `build_plan` (`battle_view.c`) asked for the
name of an item with an HP, cure or endure record, and M4-B1c-3b had not added
`BITEM_STAGE`. The events, the item ids and the battle were right, which is
why no log comparison and no native test could see it.

The choice is now `animation_shows_item` (`presentation/animation.c`), next to
the messages it serves, and `presentation_test` checks it for every record
kind. On the fixed DOL: L126 names じゃくてんほけん for ATK +2
and SP. ATK +2, L143 アッキのみ (DEF +1) after both strikes and Iron Barbs, L157
タラプのみ (SP. DEF +1) between the two Sitrus Berries, each at its holder. L131
(+6 / +6) goes from "It's super effective!" to the next move with no item
message, as accepted.

Not changed: the plan holds 72 names and pictures. Four Pokemon a side with
everything need 64. Five or six a side, each with four different moves, a
shown ability and a shown item, could pass 72, and the last ones would show
as "Move #" or "Item #". That limit is older than V23.

The 12 refusals were run on the older DOL; they stop on the GBA and the GC
receives nothing, so the DOL takes no part.

Link figures (Dolphin, not hardware):

| 56 V23 battles | |
|---|---|
| CRC errors (GC / GBA), link lost, queue overflows | 0 / 0, 0, 0 |
| Timeouts | 2, both recovered by the first retry (L135 `ASSET_INFO`, 503 ms; L169 `ASSET_CHUNK`, 504 ms) |
| NACKs / retries | 39 / 41 (the known stale-frame recovery, `stale_drops` 36) |
| Longest SI transfer | 413 us |
| Request | 997-1,773 B (697-1,237 B on the wire), maximum 3,165 B |
| Peaks in a turn | 25 events, core 195 us, presentation 313 us |

The run on the older DOL had 3 timeouts, all recovered: `ASSET_INFO` (L191),
`ASSET_CHUNK` (L151) and `HELLO` (L159, before the session). So the known
timeout is not only `ASSET_INFO`: logs since M4-B1a show the same single lost
reply, after the same wait, for `HELLO`, `APP` and `ASSET_CHUNK` too. These
five all came before the battle's first turn, and the first retry answered
each one. (Among the older `APP` ones, one came after a battle had ended.)

### 16.6 The Disguise / Ice Face boundary

Section 15.5 left both abilities ungated beside a berry because the use
agrees. That holds only while the holder survives in both engines:

| | Expansion | GC (abilities not run) |
|---|---|---|
| the hit would leave the holder standing (L152) | no HP lost, berry eaten | HP lost, berry eaten |
| the hit would knock it out (L153) | stands, berry eaten | faints, berry kept |

The GC side is `test_v23_edges` and L152 / L153, the Expansion side
`gc_hit_stat_block_reference.c` (2 tests, 8 cases: at 1 HP a Disguise holder
keeps 1 HP and eats either berry, an Ice Face holder the Kee Berry; a special
hit on Ice Face, or the second of two strikes on a Disguise, knocks it out and
the berry stays). The difference starts at the blocked hit:
the same battle without the berry also ends with a fainted holder in one
engine and a standing one in the other. Given the holder's state, the berry
does the right thing in both, so this is the missing ability, not a V23 item
defect. No gate was added: it would turn every item off and still leave the
HP and the faint wrong. **Not guaranteed**: HP, faints, and so the use of any
item after a hit that a Disguise or Ice Face would block. No Battle Frontier
set pairs either ability with one of the berries. The policy stays gated
(15.4), since there the use itself differs while the holder stands (L189).
Opportunist is unchanged: only the foe's copied stages are missing.

### 16.7 The mutant left over from M4-B1c-3b

The one of 44 that no test found let the berry step include the attacker. In
every request the exporter can build, a damaging move never targets its own
user, so the attacker has no "was hit" fact and the mutant behaves the same.
A hand-made request whose damaging move targets its user does reach it: the
reference skips the attacker, and so must the GC. `test_v23_edges` runs that
request for both berries. With it 44 of 44 mutants are found.

### 16.8 Regression

| Check | Result |
|---|---|
| V20 / V21 Labs (20) and V22 Labs (22) in Dolphin, final DOL | battle lines (items, events, states, actions, results) identical to M4-B1c-2c's, 42 of 42; CRC errors 0, link lost 0, timeouts 3 (recovered), NACKs / retries 39 / 42. The strict refusals of L82-L125 were not run again in Dolphin; `GC V22 Lab export` covers V22's |
| GC Native | -O2 and ASan/UBSan `battle_test` pass with the same output, the presentation test (both builds); V20 14 cases, Shell Bell 17, Rocky Helmet 20, hit stat items 37 with 30 refusals: 0 failed; `battle_test` differs from M4-B1c-3b only by the new "v23 edges" line |
| Fixed-seed traces | V12-V23 byte for byte those of M4-B1c-3b; V11 see below |
| Frontier `make check -j8` | 7,156 tests: PASS 4,240 (+3, the new tests), FAILED 2,455, KNOWN_FAILING 19, TO_DO 419, EXPECT_FAILING 9, ASSUMPTION_FAIL 14; compared test by test with M4-B1c-3b, none changed status |

**Finding: the old "V11 trace" compared no battle.** `battle_trace.c` draws
abilities a V11 request cannot carry, so for V11 it stopped at its first
request ("codec failed", 27 bytes) and earlier milestones compared that line
with itself. The tool now keeps only what a V11 request can hold. It runs
1,200 V11 battles (18,317 damage events); their traces are byte for byte the
same on this core, on M4-B1c-3b's and on M4-B1c-3a's. V12-V22 were real
comparisons, and the tool's change leaves their output as it was. The corpus
holds no items in any version; items are covered by `battle_test` and the
`tools/*.sh` suites.

### 16.9 Sizes

| Item | M4-B1c-3b | M4-B1c-3c |
|---|---|---|
| Frontier ROM text / data / bss | 25,744,198 / 644,724 / 260,580 | 25,759,243 (+15,045: fixtures and debug entries) / 644,724 / 260,580 |
| ROM used (of 32 MiB) | 26,388,928 B | 26,403,968 B (+15,040) |
| EWRAM / IWRAM | 232,052 / 28,532 B | unchanged |
| DOL file | 367,648 B | 367,648 B |
| DOL text / data / bss | 294,678 / 72,668 / 3,002,624 | 294,718 (+40) / 72,664 (-4) / 3,002,624 (unchanged) |
| Request maximum | 3,165 B | unchanged; largest on the wire 1,773 B |

### 16.10 Known differences and what is not verified

- The policy used up at +6 / +6 has no message (accepted by the owner).
- Disguise, Ice Face and Opportunist: 16.6.
- A holder's faint is announced at the hit (ABL-G04, unchanged).
- Triple and Rotation: no Expansion reference (16.2).
- A partner's single-target move cannot be aimed at an ally in the GC.
- The gates in Dolphin are representatives, not the full list (16.4).
- Real hardware: not run. Every link and time figure here is Dolphin's.
