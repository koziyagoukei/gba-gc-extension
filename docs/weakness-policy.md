# Weakness Policy and the hit stat items (M4-B1c-3)

**Status: DRAFT, not approved. Specification research and design only: no
GC code, no exporter code, no tests, no protocol constant has been added.**
Every version number, record layout, constant, event and gate below is a
proposal for the owner to approve or change before B1c-3a starts.

Branch: GC `milestone4b1c3` (this document, from `milestone4b1c2c` 7e0a095).
Frontier unchanged. Release 13 kept.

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
(Snowball, Absorb Bulb, Cell Battery, Luminous Moss) are not berries, but
they share Weakness Policy's timing and record (section 4), so they are
proposed as an optional part of the same version. Jaboca / Rowap (damage
back, B1c-2's family), Enigma (a heal on a super-effective hit) and the
resist berries are not B1c-3.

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
  2 u8 condition       BISTG_SUPER_EFFECTIVE = 1 (arg 0) | BISTG_MOVE_TYPE = 2 (arg = type)
                       | BISTG_MOVE_CATEGORY = 3 (arg = BCAT_PHYSICAL / BCAT_SPECIAL)
  3 u8 condition arg
  4 u8 stat mask       1 << BSTAT_* (Atk..Spe only; applied in BSTAT order)
  5 s8 delta           -6..6, not 0 (the same for every stat of the mask)
  6 u8 stage rule      BISTG_ALWAYS = 0 (acts and is used up at +6 too: Weakness Policy,
                       type items) | BISTG_NEEDS_ROOM = 1 (nothing at the limit: Kee, Maranga)
  7 u8 flags           BIREC_CONSUMED (required)
```

| Item | Record |
|---|---|
| Weakness Policy | STAGE(TARGET_HIT, SUPER_EFFECTIVE, 0, ATK\|SPA, +2, ALWAYS, CONSUMED) |
| Snowball / Cell Battery | STAGE(TARGET_HIT, MOVE_TYPE, Ice / Electric, ATK, +1, ALWAYS, CONSUMED) |
| Absorb Bulb / Luminous Moss | STAGE(TARGET_HIT, MOVE_TYPE, Water, SPA / SPD, +1, ALWAYS, CONSUMED) |
| Kee / Maranga Berry | STAGE(MOVE_DAMAGED, MOVE_CATEGORY, physical / special, DEF / SPD, +1, NEEDS_ROOM, CONSUMED) |

| Point | Finding |
|---|---|
| Older versions | `battle_item_valid` refuses `BITEM_STAGE` and timings 7-8 before V23, `BISTG_SUPER_EFFECTIVE` at `MOVE_DAMAGED`, a missing `BIREC_CONSUMED`, an empty mask, delta 0. V1-V22 traces unchanged |
| Size | +8 bytes per holder (one record of four); the largest request (3,165 B) and the structs unchanged |
| Effectiveness | "super effective" = the strike's effectiveness > 4 quarters (> ×1), typeless never; the same value `strike()` already returns |
| Why one kind | the type items and the berries differ only in timing, condition and stage rule; a record per item family would triple the validation |
| Alternative | reuse `BattlePredicate` for the condition (new `BPRED_SUPER_EFFECTIVE`, `BPRED_MOVE_CATEGORY`): one vocabulary, but predicates are shared with modifiers and abilities, so their validation would widen in every user. Not recommended |

## 5. Proposed GC hooks (provisional)

**TARGET_HIT** (`bc_item_target_hit`): at the end of `hit_aftermath`, after
`bc_item_contact_hit`, and at the same place of the deferred spread pass;
`hit_aftermath` gets the strike's effectiveness. V23, the holder **not
fainted** (unlike the helmet), the strike took HP from the Pokemon itself,
the condition holds. Then: the item event, each stat of the mask in order
(clamped at ±6; only a change emits `EV_STAGE`), then `use_up` (always, even
when no stage moved).

**MOVE_DAMAGED** (`bc_item_move_damaged`): in `bc_items_after_action`'s first
pass, for each Pokemon but the user in the reference's battler order, before
its HP threshold check (one item: either acts). `BcMoveEnd` gains a
"struck" mask (the positions whose Pokemon itself lost HP to the move, in
both passes and in `execute_struggle`) and the move's category. Struggle is
physical and damages: a Kee holder hit by Struggle eats it (predicted).

**Events** (owner decision):

| Option | What | For | Against |
|---|---|---|---|
| **(a) recommended** | new `EV_ITEM_STAGE` (user = target = holder, `.item`) announcing the item, then the existing `EV_STAGE` (user = holder) per change, then `EV_ITEM_CONSUMED` | the ability pattern (`bc_ability_event` then `EV_STAGE`); old kinds keep their meaning | one more kind for replay / trace tools |
| (b) | `EV_STAGE` with `.item` set and no announce | no new kind | `EV_STAGE` from a move or ability today carries `move_id` / ability; a mixed meaning |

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
| holder | Disguise, Ice Face | the strike deals 0 and clears the flags: no activation | TARGET_HIT |
| holder | Color Change, Protean, Libero, Forecast, Mimicry, Zen Mode (types later), Tera Shell (not very effective at full HP) | the effectiveness of later hits | Weakness Policy only |
| holder | Trace, Imposter, Receiver, Power of Alchemy, Wandering Spirit | may gain any of the above | all |
| striker | Aerilate, Pixilate, Refrigerate, Galvanize, Normalize, Liquid Voice | the move's type: effectiveness and the type items | TARGET_HIT |
| striker | Sheer Force | skips the Kee / Maranga stage | MOVE_DAMAGED |
| striker | Trace, Imposter, Wandering Spirit; Receiver, Power of Alchemy with partners | may gain the above | as above |
| other side of the holder | Opportunist | copies the raise | all |
| already gated | Klutz, Ripen, Unnerve, As One, Harvest, Cud Chew (consumed berries), Symbiosis, Unburden | `ItemAbility` / `ConsumableItemAbility` | — |

Not gated (an inert ability's own difference, not the item's): abilities at
`MOVEEND_ABILITIES` that change stages first (Weak Armor, Stamina, Justified,
Anger Point...). Moves that change effectiveness or types (Freeze-Dry,
Flying Press, Thousand Arrows, Roost, Soak, Forest's Curse, Gravity...) and
fixed-damage moves must stay unsupported (never run); B1c-3a checks each
against `ResolveEffects` / `UnmodelledMoveFlags`.

Frontier sets (`frontier.csv`, the template ability, `INFERRED`): Contrary 15,
Simple 4, Disguise 3, Ice Face 6, Protean 8, Libero 3, Forecast 12, Mimicry 3,
copiers 10, Pixilate 3, Galvanize 2, Opportunist 0. None of the 7 Weakness
Policy holders (Sturdy, Hydration, Shell Armor, Solid Rock, Stance Change,
Weak Armor, Full Metal Body) carries a holder gate. Striker gates for one
holder in a Single 3-on-3: 15 / 2,040 sets per foe, about 2.2 % of battles
(independent draws, as in rocky-helmet.md 6).

## 7. Stages and scope

| Stage | Work | Changes |
|---|---|---|
| B1c-3 (this) | the draft | documents |
| B1c-3a | Expansion references (section 9), failing-first native cases on provisional constants, the gate tally, the open checks | tests and documents |
| B1c-3b | request/APP V23, the hooks, the exporter records and gates | GC core, protocol, exporter; V1-V22 unchanged |
| B1c-3c | Dolphin / JoyBus (Lab fixtures after L125) | Lab fixtures and documents |

Scope options for the owner:

| Option | Items | Frontier value | Cost |
|---|---|---|---|
| **A (recommended)** | Weakness Policy + Kee / Maranga (the roadmap) + the four type items | WP 7 sets; Kee 0 retained; type items 0 | one record kind, two timings; the type items add only the MOVE_TYPE condition and the striker type gate |
| B | Weakness Policy + Kee / Maranga | as A | as A without MOVE_TYPE |
| C | Weakness Policy only | as A for Frontier | one timing; Kee / Maranga's `BcMoveEnd` change deferred |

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
| WP: Rocky Helmet order check (holder of the policy, attacker contact, Rough Skin) | Rough Skin, then the policy |
| WP vs Sheer Force attacker | fires |
| WP: Opportunist foe | the foe copies +2 / +2 |
| Type items: Snowball (Ice), Absorb Bulb (Water), at +6 | +1, used up; at +6 used up (to confirm) |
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

## 10. Open checks and findings

- **Weakness Policy at +6 / +6.** The code consumes it with no change. If
  the measurement differs, the record's stage rule follows the measurement.
- Whether `ResolveEffects` / `UnmodelledMoveFlags` refuse every move that
  changes effectiveness (Freeze-Dry and Flying Press are listed as blockers in
  frequency.csv; Thousand Arrows is refused since M4-B1a+).
- Sheer Force also skips the other Pokemon's HP berries at the Kee /
  Maranga stage (the same jump); the GC's V19 order for a Sheer Force move is
  not re-examined here (Sheer Force is not run by the GC).
- No Frontier set gains a strict start from B1c-3 alone: Weakness Policy's
  strict upper bound stays 3 (move blockers), Kee's 0 (Harvest).
