# Weakness Policy and the hit stat items (M4-B1c-3)

**Status: DRAFT, not approved. Specification research and design only: no
GC code, no exporter code, no tests, no protocol constant has been added.**
Every version number, record layout, constant, event and gate below is a
proposal for the owner to approve or change before B1c-3a starts.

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

## 9. Reference cases for B1c-3a (to write; none exists yet)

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
