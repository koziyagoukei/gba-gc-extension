# Rocky Helmet (M4-B1c-2): specification draft

**Status: DRAFT, not approved.** Nothing in this document is implemented.
The roadmap names B1c-2 but gives no request version, record format,
allowed changes or completion conditions; this draft proposes them, with the
sources they rest on, for the owner to accept, change or reject. Until then
no code, test or protocol change is made for B1c-2.

Branch `milestone4b1c2` (this document only), based on M4-B1c-1c
(`f22761b`); Frontier unchanged (`frontier-gc-m4b1c1c`, `f4119975d0`).

## 1. What the existing documents define

| Source | What it says about B1c-2 |
|---|---|
| [ITM-PLAN-002](item-mechanics/implementation-roadmap.md#itm-plan-002) (the roadmap) | B1c-2: **Rocky Helmet as the first hit-side (defender) hook**. Needs the hit's contact and HP facts, the moments just before and after a faint, indirect damage from the target to the attacker, the gates for Protective Pads, Long Reach and the like, and keeps the case where it fires although the holder fainted. References to compare: the order against Rough Skin, a later strike that misses, a substitute, the holder or the attacker fainting, a spread contact move |
| [ITM-PLAN-001](item-mechanics/implementation-roadmap.md#itm-plan-001) | 73 Frontier sets hold Rocky Helmet; 72 if item abilities are excluded; 7 at most could start fully strict (Stealth Rock, Body Press, Frisk block the rest) |
| [ABL-B1C-03](ability-mechanics/damage-and-contact.md#abl-b1c-03-さめはだてつのトゲえんかく) | the contact chain (Rough Skin, Iron Barbs, Long Reach, Magic Guard) and that the helmet re-checks contact at the item stage and does not fire if an earlier reaction already knocked the attacker out |
| [item-dispatcher-design.md](item-dispatcher-design.md) (Rocky Helmet row) | per real hit: the target's current item, contact, the attacker after the abilities; Rough Skin, Iron Barbs, simultaneous faints, a holder at 0 HP, substitute, Long Reach, contact protection, Magic Guard; changing ABL-G04 with it needs its own contract and version |
| [activation-timing.md](item-mechanics/activation-timing.md) | after the target is hit; the attacker's non-Dynamax max HP / 6; in the holder-faint exceptions; the item stays |
| [open-questions.md](item-mechanics/open-questions.md) | Expansion's own Rocky Helmet tests: 1/2 pass (the later-miss case matches an English message); references must be taken again without text |

Not defined anywhere: the request/APP version, the record, the GC's hook
point and event order, the exporter's gates, the test set, sizes, and the
completion conditions. Sections 3-8 propose them.

## 2. The reference (this build's Expansion, `SOURCE_CONFIRMED`)

| Point | This build |
|---|---|
| Where | `MOVEEND_ITEM_EFFECTS_TARGET` (`MoveEndItemEffectsTarget`, timing `IsOnTargetHitActivation`, `src/battle_move_resolution.c` 3734), after `MOVEEND_ABILITIES` (Rough Skin, Iron Barbs) and before the attacker's items (`MOVEEND_ITEM_EFFECTS_ATTACKER_1`) |
| Per strike | the move end before `MOVEEND_NEXT_TARGET` runs per target of a spread move; a multi-hit move resets the move end for every strike (`MoveEndMultihitMove`, `moveendState = 0`), and the next strike needs the attacker alive |
| Conditions (`TryRockyHelmet`, `src/battle_hold_effects.c` 208) | the holder took damage this turn, a substitute's excluded (`IsBattlerTurnDamaged(…, EXCLUDING_SUBSTITUTES)`); the attacker alive; contact (`CanBattlerAvoidContactEffects`: Protective Pads on the attacker, or the move does not make contact, e.g. Long Reach); not the attacker's Magic Guard |
| Holder fainted | still fires (`ItemBattleEffects` lets Rocky Helmet through for a fainted holder, 1038) |
| Amount | the attacker's non-Dynamax max HP / 6, at least 1 (`SetPassiveDamageAmount`) |
| After | `BattleScript_RockyHelmetActivates`: the item pop-up, then the attacker's HP, "hurt by" message, `tryfaintmon`; the item is kept |

To confirm with language-free reference tests before anything is built (2a,
section 3): the order against Rough Skin on the same strike, both ending
the attacker, the later strike that misses, a holder knocked out by the
strike, Disguise, and an ally's contact move in a Double.

## 3. Proposed stages (the pattern of B1c-0 and B1c-1)

| Stage | Work | Changes |
|---|---|---|
| **B1c-2a** | specification, language-free Expansion references (HP bars, item pop-ups, captured values), failing-first native cases, the V22 design; no implementation | tests and documents only |
| B1c-2b | request/APP V22, the GC hook, the exporter record and gates | GC core + protocol + exporter, V1-V21 unchanged |
| B1c-2c | Dolphin / JoyBus on the release DOL and the Frontier ROM | Lab fixtures and documents |

## 4. Proposed protocol (B1c-2b)

- `BATTLE_REQUEST_VERSION_` / `BATTLE_APP_VERSION_ON_HIT_ITEMS = 22`.
- One record, the existing `BITEM_HP` layout: timing `BITIME_CONTACT_HIT = 6`
  (new: after a strike the holder took, the contact abilities first), op
  `BIHP_DAMAGE_ATTACKER = 5` (new: the attacker's max HP / divisor, at least
  1), divisor 6, predicate none. A Rocky Helmet block is 4 + 8 = 12 bytes
  against 4 for an unsupported item; the request maximum (3,165 B) and the
  structs do not change (one record of the existing four).
- The decoder and `battle_item_valid` refuse the new timing and operation
  before V22, and the operation at any other timing; V21 and older requests
  are read as now.

## 5. Proposed GC hook (B1c-2b)

- In `hit_aftermath` (`gamecube/battle/battle_effects.c` 496), after
  `bc_ability_contact`, for each strike and each target: if the request is
  V22, the target holds a contact-hit record, the strike took HP from it
  (not its substitute), the move makes contact and the attacker is alive,
  take max HP / 6 (at least 1) from the attacker as one `EV_ITEM_DAMAGE`
  (user = holder, target = attacker, item id). Holder at 0 HP: still.
- The attacker knocked out ends a multi-hit move as the reference does
  (checked by the references first).
- ABL-G04 (the target's `EV_FAINT` before Rough Skin) is not changed by
  B1c-2: HP and outcome must match; where the faint notice sits stays the
  known difference, recorded.

## 6. Proposed exporter gates (B1c-2b)

The GC runs neither Magic Guard nor Long Reach nor the ability copiers. A
battle with a Rocky Helmet holder turns every item off (strict items:
refused) when any Pokemon in it has Magic Guard, Long Reach, or an ability
that could copy one (Trace, Receiver, Power of Alchemy, Wandering Spirit,
Imposter). Protective Pads is already an unsupported item (every item off).
Moves that take or swap items stay unsupported (B2).

## 7. Proposed tests

The roadmap's cases first: the order against Rough Skin (and Iron Barbs), a
later strike that misses, a substitute, the holder fainting, the attacker
fainting (by Rough Skin before the helmet: no helmet; by the helmet: the
multi-hit move ends), a spread contact move. Then: non-contact moves,
Magic Guard, Long Reach and Protective Pads (gated), a 0-damage hit, an
ally's contact hit in a Double, Rotation identity, Struggle (contact), and
the four formats. Each Expansion reference is language-free; each native
case is failing first until V22; exporter mutations cover each gate.

## 8. Proposed completion conditions (B1c-2b)

1. Every B1c-2a reference reproduced natively in V22, HP and order.
2. V1-V21 unchanged: fixed-seed traces V11-V21, the V20 / V21 item tests,
   the M4-B1c-1b-fix2 gates.
3. The exporter's gates refuse (strict) or turn items off, with mutations.
4. Frontier `make check`: no status change but the new tests.
5. Sizes measured: DOL, ROM, the largest request.
6. Dolphin / JoyBus in B1c-2c.

## 9. Not B1c-2 (follow-ups)

The roadmap does not put these in B1c-2; they are listed for a decision,
not added to its scope:

- JoyBus timeouts and retries: the one timeout in each of M4-B1c-0c L76,
  M4-B1c-1c L96 and L69 is the known lost reply during `ASSET_INFO` before
  the battle (first attempt 503 ms, the 500 ms reply timeout; the retry
  succeeds in about 30 ms; `failures=0`). No battle effect; the root cause
  of the lost GBA word is still open (known since M3.5).
- The result contract after a link loss, and applying a result twice: last
  run in M4-B1c-0c (L80); the path has not changed since.
- Why strict starts stay low (130 of 2,040 sets in V20/V21): mostly
  unsupported moves and abilities (ITM-PLAN-001), a separate coverage task.
- Native / Dolphin agreement is checked in each Dolphin stage (B1c-2c).
- Weakness Policy and the simple hit berries (B1c-3), Choice items and
  Assault Vest (B1d), item theft and swaps (B2).
