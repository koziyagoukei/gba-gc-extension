# Rocky Helmet (M4-B1c-2)

**Status: M4-B1c-2b done (request/APP V22 implemented, GC Native, Expansion
references and the exporter verified; section 12).** Sections 4-6 and 8 are
the B1c-2a proposals as the owner approved them (rule B, `EV_ITEM_DAMAGE`
reused, Struggle's recoil first in V22 only); section 12 records what was
built and measured. Dolphin / JoyBus is M4-B1c-2c and has not been run.

Branches: GC `milestone4b1c2` (the draft, 751aaac), `milestone4b1c2a` (the
references, `tools/rocky-helmet-tests.sh`, failing-first cases),
`milestone4b1c2b` (V22); Frontier `frontier-gc-m4b1c2a`
(`test/battle/gc_rocky_helmet_reference.c`,
`test/battle/gc_rocky_helmet_export.c`), `frontier-gc-m4b1c2b` (the
exporter record and gate, `test/battle/gc_rocky_helmet_v22_export.c`).
Release 13 kept.

## 1. What the existing documents define

| Source | What it says about B1c-2 |
|---|---|
| [ITM-PLAN-002](item-mechanics/implementation-roadmap.md#itm-plan-002) (the roadmap) | B1c-2: **Rocky Helmet as the first hit-side (defender) hook**: the hit's contact and HP facts, the moments around a faint, indirect damage from the target to the attacker, the gates for Protective Pads, Long Reach and the like, and the case where it fires although the holder fainted. References: the order against Rough Skin, a later strike that misses, a substitute, the holder or the attacker fainting, a spread contact move |
| [ITM-PLAN-001](item-mechanics/implementation-roadmap.md#itm-plan-001) | 73 Frontier sets hold Rocky Helmet; at most 7 could start fully strict |
| [ABL-B1C-03](ability-mechanics/damage-and-contact.md#abl-b1c-03-さめはだてつのトゲえんかく), [item-dispatcher-design.md](item-dispatcher-design.md), [activation-timing.md](item-mechanics/activation-timing.md) | the contact chain, Magic Guard, the holder-faint exception, max HP / 6, the item kept; changing ABL-G04 with it needs its own contract and version |
| [open-questions.md](item-mechanics/open-questions.md) | Expansion's own Rocky Helmet tests: 1/2 (English message); to be retaken without text |

The version, record, hook, gates, tests and completion conditions are
defined only by this document.

## 2. The reference (this build's Expansion)

`TryRockyHelmet` (`src/battle_hold_effects.c` 208) at
`MOVEEND_ITEM_EFFECTS_TARGET` (`src/battle_move_resolution.c` 3734), after
`MOVEEND_ABILITIES`: the holder damaged this turn (a substitute excluded),
the attacker alive, contact (`CanBattlerAvoidContactEffects`: Protective
Pads; `IsMoveMakingContact`: Long Reach, Punching Glove on punches, Shell
Side Arm by category), no Magic Guard on the attacker; the attacker's
non-Dynamax max HP / 6, at least 1 (`SetPassiveDamageAmount`); a fainted
holder still counts (`ItemBattleEffects` 1038); the item is kept. The move
end runs per target of a spread move, and a multi-hit move resets it per
strike (`MoveEndMultihitMove`), the next strike needing the attacker alive.

### 2.1 B1c-2a references (`TEST_CONFIRMED`, 22 of 22 pass)

`test/battle/gc_rocky_helmet_reference.c` (`GC Rocky Helmet reference`): HP
bars, item and ability pop-ups and captured values; the only texts matched
are the Japanese faint messages (as in ABL-G04). Each case states what the
code predicts; every measurement matched the prediction.

| Case | Predicted from the code | Measured |
|---|---|---|
| Amount (max HP 600, 605, 606, 12, 11, 5) | max HP / 6, at least 1 | 100, 100, 101, 2, 1, 1 |
| A move without contact (Ember) | nothing | nothing |
| Two strikes (Double Hit) | one per strike, between the strikes | 100, 100 (400 left) |
| A later strike that misses (Population Bomb, Lingering Aroma removes No Guard) | once | once (500 left) |
| Rough Skin / Iron Barbs on the holder | the ability (max HP / 8) first | 75, then 100 (425 left) |
| Rough Skin knocks the attacker out | no helmet | no helmet; the item kept |
| A hit on the holder's substitute | nothing | nothing |
| The first strike breaks the substitute, the second hits | once, after the second | once (500 left) |
| The holder knocked out by the hit | still fires | fires (500 left) |
| The helmet knocks the attacker out after strike 1 of 2 | the second strike does not come | 50 (all it had); the foe took one strike (949 left) |
| Protective Pads / Long Reach / Magic Guard on the attacker | nothing | nothing |
| Disguise takes the hit (Shadow Sneak) | still fires | fires (500 left) |
| Struggle | fires (contact) | recoil 150, **then** the helmet 100 |
| Struggle with Rough Skin | (measured) | recoil 150, Rough Skin 75, helmet 100 (275 left) |
| Double: the partner's contact hit on the holder | fires on the partner | 100 |
| Double: Breaking Swipe (spread, contact) into two holders | one per target | 100 + 100 (400 left) |
| Imposter / Trace copying Magic Guard from the holder | nothing | nothing (the copier has Magic Guard) |
| Mummy on the holder against a Magic Guard attacker | Mummy first, then the helmet | Mummy, then 100 |
| An Imposter holder that copied Klutz | nothing | nothing |
| Faints: the holder at 0 HP | the helmet, then the holder's faint | the helmet (16), then "相手の キバニアは 倒れた！" |
| Faints: Rough Skin, the helmet, then the holder | in that order | 12, 16, then the faint |
| Faints: both at 0 HP | the attacker's faint first (in the helmet's script), then the holder's | as predicted |

Not available in this build's test runner: Triple and Rotation battles
(no `TRIPLE_BATTLE_TEST`); those are GC-only cases (section 10).

## 3. The GC today (reproduced)

- The exporter has no record for Rocky Helmet: V17-V21 send it as an
  unsupported item (`BICLASS_UNSUPPORTED`, the id kept), so every item is
  off (`RULE_IGNORE_ITEMS`, both screens say so) and strict items refuse, on
  either side (`GC Rocky Helmet export: V17-V21 send it as unsupported`). Of
  the 73 Frontier holders, 71 build a V21 request; all 71 turn every item
  off for the helmet.
- The GC has no defender-side item hook. The per-strike path
  (`hit_aftermath`: Sturdy, Focus Sash, per-hit effects, the V21 drain, the
  contact abilities) and the V19 deferred spread pass are where it would go.
- Missing in the GC for B1c-2b: a contact-hit item timing; HP taken from the
  attacker by the holder's item; the attacker-alive and substitute checks per
  strike (they exist for the contact abilities); stopping a multi-hit move on
  the attacker's faint (exists: ABL-G04's test); the item event with two
  Pokemon (holder and attacker); the message for it.

## 4. Proposed protocol V22 (provisional) and its check

- `BATTLE_REQUEST_VERSION_` / `BATTLE_APP_VERSION_ON_HIT_ITEMS = 22`; one
  `BITEM_HP` record: timing `BITIME_CONTACT_HIT = 6`, op
  `BIHP_DAMAGE_ATTACKER = 5`, divisor 6, no predicate.

| Point | Finding |
|---|---|
| V20 / V21 records | unchanged: the layout is the same, the new timing and operation exist only from V22; the decoder and `battle_item_valid` must refuse them before V22 and the operation at any other timing. The failing-first refusals (V21 and V20 requests with the new record, the operation at the end-turn timing in V22) already hold and must keep holding |
| Request size | +8 bytes per holder (a 12-byte block against the 4 of an unsupported item); the maximum (3,165 B) and the structs do not change (one record of the four) |
| One event per strike | yes: the references fire once per strike and per target |
| The event shape | `EV_ITEM_DAMAGE` today means "the holder loses HP to its own item" (`user` = `target`, Life Orb, Black Sludge) and the GC screen shows it on `target` with "hurt by its held item". Two options: **(a)** keep the kind with `user` = the holder, `target` = the attacker (V18-V21 never emit `user` ≠ `target`, so their logs and traces do not change) and give the screen a second message for `user` ≠ `target`; **(b)** a new kind (`EV_ITEM_CONTACT_DAMAGE`), clearer but one more kind for the replay and trace tools. The failing-first cases use (a); undecided |
| Order against the contact abilities | after them, per strike (references: Rough Skin, Iron Barbs, Mummy) |
| The attacker's HP and faint | through `bc_apply_damage` on the attacker, as Rough Skin does; nothing when it is already at 0 |
| The faints | the reference announces the holder's faint after the helmet, and both: attacker first. The GC announces a target's faint at the hit (ABL-G04, before Rough Skin), so with V22 the holder's `EV_FAINT` would still come before the contact abilities and the helmet. HP and outcome match; only where the faint notice sits differs, as ABL-G04 today. Not changed in B1c-2 (it would change V11-V21) |
| Struggle | the reference runs Struggle's recoil **before** Rough Skin and the helmet; the GC runs Struggle's contact abilities before its recoil (`execute_struggle`), since V11. HP and outcome match (every step only takes HP and a faint stops the rest); the event order and which reaction knocks the attacker out differ. A hook in `hit_aftermath` would put the helmet before Struggle's recoil too. Options for B1c-2b: run Struggle's recoil before the contact step in V22 only (V11-V21 kept, as the V21 drain fix did), or record it as a known difference |
| Formats | Single, Double (partner hits, spread), Triple (adjacency), Rotation (the front): the per-strike path and the V19 deferred spread pass both need it, as the V21 drain did |
| Unsupported conditions | the exporter's gates (section 6); a V22 record in an older request is refused |

## 5. Proposed GC hook (provisional)

In `hit_aftermath` (`gamecube/battle/battle_effects.c` 496), after
`bc_ability_contact`, and in the deferred spread pass after the target's own
contact abilities: V22, the target holds a contact-hit record, the strike
took HP from it (not its substitute), the move makes contact, the attacker
alive: the attacker loses max HP / 6 (at least 1). A fainted holder still
counts. The Struggle option of section 4 decides where Struggle's recoil goes.

## 6. Exporter gates (analysis; provisional)

The GC runs neither Magic Guard nor Long Reach nor any ability copy, and
runs no move that changes abilities (Transform, Skill Swap, Role Play,
Entrainment, Doodle, Gastro Acid, Simple Beam, Worry Seed, Core Enforcer are
unsupported in every format: `GC Rocky Helmet export: ability-changing moves
are not run by the GC`). Protective Pads and Punching Glove are unsupported
items (every item off already). Shell Side Arm is exported with the
contact flag of its data; whether it is a supported move is to be checked in
B1c-2b.

What can change the helmet's outcome during a battle:

| Who | Ability | Effect | Why the GC cannot follow it |
|---|---|---|---|
| the attacker | Magic Guard | no helmet | not run |
| the attacker | Long Reach | no contact | not run (its contact moves are exported as contact) |
| the attacker | Trace, Imposter, Wandering Spirit; Receiver, Power of Alchemy (with a partner) | may gain Magic Guard or Long Reach | no copy is run |
| the holder | Trace, Imposter, Receiver, Power of Alchemy, Wandering Spirit | may gain Klutz (reference: an Imposter holder that copied Klutz does not use it) | no copy is run |
| the holder | Klutz | no item | already gated (`ItemAbility`) |
| either | Mummy, Lingering Aroma, Neutralizing Gas | remove or suppress Magic Guard / Long Reach | only matter beside those, which are gated |

Contact cannot be read from the attacker's moves: Struggle makes contact
(reference) and any Pokemon may have to use it, and Imposter takes the
target's moves. A rule "only gated Pokemon with a contact move" is
therefore **unsafe** and rejected (it would have cut the Magic Guard sets
from 8 to 1).

| Rule | Condition (every item off; strict items refuse) | Safe | Battles touched (estimate) |
|---|---|---|---|
| A (the draft) | a holder and any Pokemon in the battle with Magic Guard, Long Reach or a copier | yes | 5.0 % of 3-on-3 battles with one holder |
| **B (recommended)** | per holder: its own copier; or, among the Pokemon that can strike it (Single and Rotation: the other side; Double and Triple: both sides, since partners can strike), Magic Guard, Long Reach, Trace, Imposter, Wandering Spirit, plus Receiver and Power of Alchemy in Double and Triple | yes (the holder's own Magic Guard or Long Reach, and its partners' in a Single, cannot change the helmet) | 3.1 % in a Single 3-on-3 (the three foes only); as A in Double and Triple |
| C (rejected) | B, but only Pokemon with a contact move | no (Struggle, Imposter) | — |

Battle Frontier sets (`GC Rocky Helmet export tally`, 2,040 sets as built
for a facility battle): Magic Guard 8 (1 with a contact move), Long Reach 3,
copiers 10 (Imposter 3), Mummy / Lingering Aroma 6, Neutralizing Gas 4; 21
sets carry a gated ability (1.03 %). No Rocky Helmet holder has a gated
ability or Klutz. The estimates take the other Pokemon of a battle as
independent draws from the 2,040 sets (`INFERRED`; facility teams are not
uniform draws).

## 7. Stages

| Stage | Work | Changes |
|---|---|---|
| B1c-2a (done) | references, failing-first native cases, this analysis | tests and documents |
| B1c-2b | request/APP V22, the GC hook, the exporter record and gates; the event shape and the Struggle option decided first | GC core, protocol, exporter; V1-V21 unchanged |
| B1c-2c | Dolphin / JoyBus | Lab fixtures and documents |

## 8. Proposed completion conditions for B1c-2b

1. Every case of `tools/rocky-helmet-tests.sh` starts and passes, and its
   refusals hold.
2. V1-V21 unchanged: traces V11-V21, the V20 / V21 item tests, the
   M4-B1c-1b-fix2 gates.
3. The exporter's gates refuse (strict) or turn items off, with mutations.
4. Frontier `make check`: no status change but the new tests.
5. Sizes measured (DOL, ROM, the largest request).
6. Dolphin / JoyBus in B1c-2c.

## 9. Not B1c-2, and findings

- **Struggle's recoil order** (section 4): a difference of V11-V21 found
  here, not changed.
- The M4-B1c-1c L96 timeout: the known lost reply during `ASSET_INFO` before
  the battle (first attempt 503 ms, then the retry succeeds; `failures=0`;
  the same in M4-B1c-0c L76 and M4-B1c-1c L69). No battle effect.
- Result contract after a link loss, applying a result twice: last run in
  M4-B1c-0c; unchanged since.
- Strict starts (130 of 2,040 sets): mostly unsupported moves and abilities.
- Weakness Policy and the hit berries (B1c-3), Choice items and Assault
  Vest (B1d), item theft and swaps (B2).

## 10. Failing-first cases (`tools/rocky-helmet-tests.sh`)

`battle_test.c`, `GC_TEST_ROCKY_HELMET` only (the default build does not
compile them); provisional constants (V22, timing 6, operation 5, divisor 6,
item 496) until the protocol defines them. 20 cases: the six amounts, no
contact, two strikes, Rough Skin and Iron Barbs first, a Rough Skin
knock-out, a substitute, a broken substitute then a strike, a fainted holder,
the attacker knocked out mid move, Struggle (recoil first, as the
reference), a partner's hit and a spread in a Double, a Triple spread over
three holders, Rotation; and 3 refusals. Today: 20 cases, 0 started (all
refused at the start: V22 does not exist), the 3 refusals hold, exit 1.

M4-B1c-2b: the `GC_TEST_ROCKY_HELMET` guard and the provisional constants
are gone; the 20 cases run in the default suite on the real V22 constants
(20 started, 36 checks, 0 failed, refusals 3 of 3; the script exits 0).
Four set-ups that could not run in B1c-2a were corrected (section 12.4).

## 11. Verification of B1c-2a

| Check | Result |
|---|---|
| Expansion references | 22 / 22 (`GC Rocky Helmet reference`) |
| Exporter today | 3 / 3 (`GC Rocky Helmet export`) |
| Failing-first | 20 refused at the start, 3 / 3 refusals hold, exit 1 (as intended) |
| GC Native default build | -O2 -Werror, ASan/UBSan, presentation, `tools/v20-tests.sh`, `tools/shell-bell-tests.sh`: pass; traces V11-V21 equal to M4-B1c-1b (no core change) |
| Frontier | `GC Rocky Helmet` 25/25 (22 references, 3 exporter), `GC Imposter Life Orb` 11/11, Shell Bell references 34/34, contact drain 6/6, `GC V18` 45/45, `GC V19` 62/62, `GC V20` 39/39, `GC V21` 14/14 |
| Frontier `make check` | 7,090 tests: PASS 4,174 (+25, the new tests), FAILED 2,455, KNOWN_FAILING 19, TO_DO 419, EXPECT_FAILING 9, ASSUMPTION_FAIL 14; against M4-B1c-1c no test changed status (the 2,455 failures are the same tests) |
| Sizes | ROM byte for byte that of M4-B1c-1c (SHA-1 99ab58c1…; test files only); DOL unchanged (no core change) |

## 12. M4-B1c-2b: implementation and verification

Branches `milestone4b1c2b` (GC, from d200d82) and `frontier-gc-m4b1c2b`
(Frontier, from f14e945). Release 13, the message layer and the Lab
fixtures (L01-L83) are unchanged; only the test hooks build APP V22 requests.

### 12.1 Request/APP V22

- `BATTLE_REQUEST_VERSION_ON_HIT_ITEMS` = `BATTLE_APP_VERSION_ON_HIT_ITEMS`
  = 22 (LATEST); the V20 / V21 layout. New: timing `BITIME_CONTACT_HIT = 6`
  (`BITIME_COUNT` 7) and operation `BIHP_DAMAGE_ATTACKER = 5` (`BIHP_COUNT`
  6).
- `item_record_valid` (encoder, decoder and `battle_init`): the timing and
  the operation are valid only with each other, from V22, divisor 2..255,
  no predicate (kind `BPRED_NONE`, argument 0), not `BIREC_CONSUMED`;
  `battle_item_valid` refuses a second contact-hit record in one item.
  V20 / V21 requests with the record and V23 are refused (`test_v22_wire`,
  34 record edges).
- The record: `{BITEM_HP, timing 6, op 5, divisor 6, no predicate}`, 8 bytes;
  a holder's item block grows from 4 bytes (unsupported) to 12. The
  `BattleRequest` structs and `BATTLE_REQUEST_MAX_BYTES` (3,165 B) do not
  change.

### 12.2 The GC hook and the event (`EV_ITEM_DAMAGE` reused)

`bc_item_contact_hit` (`battle_items.c`) runs at the end of `hit_aftermath`
(`battle_effects.c`), after `bc_ability_contact`: the strike path of every
move and the V19 deferred spread pass both call it, so each strike of a
multi-hit move and each target of a spread move count, as
`MOVEEND_ITEM_EFFECTS_TARGET` after `MOVEEND_ABILITIES` does. Conditions:
V22, a contact move, the attacker is not the holder and has not fainted, the
holder's item has the record; `hit_aftermath` runs only for a strike that
took HP from the Pokemon itself (a substitute's hit does not reach it), and
a fainted holder still counts. The attacker loses `max HP / divisor`, at
least 1, through `bc_apply_damage` (its faint as for Rough Skin); a multi-hit
move stops on the attacker's faint by the existing check. The item is kept.

The event: `EV_ITEM_DAMAGE` with `user` = the holder, `target` = the
attacker, `item` = the holder's item, `amount` = the computed max HP / 6 and
`hp_after` = the attacker's HP after it (the convention of Life Orb and the
contact abilities: `amount` is not clipped to the HP left). The reuse was
checked before it was chosen:

| Point | Finding |
|---|---|
| Holder and damaged Pokemon | separate fields; V18-V21 never emit `user` ≠ `target` (traces V11-V21 unchanged) |
| Where the HP goes | `bc_apply_damage` applies it to `target` and emits `EV_FAINT` |
| What the screen shows | `animation.c`: `user` ≠ `target` gives the new `MSG_ITEM_CONTACT_DAMAGE` ("Hurt by the target's held item!") on the attacker, its hit and HP bar; `user` = `target` keeps `MSG_ITEM_DAMAGE` (`presentation_test`) |
| Encode / decode | events are not sent on the wire; PH3 `EVENT` log lines carry both positions |
| Native replay | `battle_replay` builds; traces equal |

No ambiguity was found, so no new event kind was added.

### 12.3 Struggle (V22 only)

`bc_struggle_recoil` (`battle_core.c`) is the old recoil code, extracted.
In V22 `bc_struggle_strike` sets `MoveContext.recoil_first`, and the recoil
runs in `hit_aftermath` after the per-hit effects and before the contact
step (the reference's `MOVE_EFFECT_RECOIL_HP_25` in the hit script), or right
after the strike when the hit landed on a substitute (no contact step);
`execute_struggle` then skips its own recoil. V22 order: the hit, the recoil,
Rough Skin / Iron Barbs, the helmet; a recoil knock-out stops both (the
attacker has fainted). V11-V21 keep the old order (contact abilities, then
the recoil): their traces are byte for byte those of B1c-2a and
`test_v22_struggle` checks both orders.

One consequence beyond the helmet: V19's check of the Struggler's own HP
berry (`bc_items_actor_check`, after the recoil) now comes after Rough Skin
too in V22, since the recoil moved before it (`v22 Struggle: the Struggler's
Sitrus after the recoil (V21 before)`). In the reference the attacker's
berry is checked at the move end, after the contact abilities, so this
matches it; V21 keeps its order.

### 12.4 The failing-first cases: four set-ups corrected

The B1c-2a cases had never run (V22 did not exist). Running them showed four
set-up errors; the expected behaviour (the reference) is unchanged:

| Case | B1c-2a set-up | Corrected |
|---|---|---|
| 9, the helmet knocks the attacker out mid move | expected `amount` 50 (the HP left) | `amount` 100 (max HP / 6) with `hp_after` 0: the GC's amount convention (12.2) |
| 11, Double, the partner's hit | a single-target contact move aimed at the ally | the GC cannot command a single-target move at an ally (`battle_action_valid`); the partner uses a contact move that hits every adjacent Pokemon, the holder among them (attacker 500 left) |
| 13, Triple spread over three holders | read the wrong battler for the check | reads `battle_at(..., {0, 1})` (300) |
| 14, Rotation | actions at slot 0 | the Rotation front is `BPOS_CENTER` |

Two cases of the new tests needed a set-up change for the same kind of
reason (the test type chart is neutral, so a Ghost immunity is written into
it; a Sitrus case sets the HP after the start, the berry being eaten on
entry otherwise).

### 12.5 Exporter (rule B)

`ResolveItem`: `HOLD_EFFECT_ROCKY_HELMET` gives the record from roster V22
(V17-V21 still send it unsupported, every item off). `CheckItems` then runs
`ContactHitGate` on the request: for each Pokemon holding a contact-hit
record,

| Who | Abilities that turn every item off (strict items refuse) |
|---|---|
| the holder | Trace, Imposter, Receiver, Power of Alchemy, Wandering Spirit (it could copy Klutz); Klutz itself by the existing item-ability gate |
| every Pokemon of the other side (all formats: any of them may come in or rotate to the front) | Magic Guard, Long Reach, Trace, Imposter, Wandering Spirit; Receiver and Power of Alchemy in every format but Single |
| every other Pokemon of the holder's side, Double and Triple (a partner's move that hits every adjacent Pokemon) | the same list |

Not gated: the holder's own Magic Guard or Long Reach, a Single's or a
Rotation's own side, Mummy, Lingering Aroma and Neutralizing Gas (they only
matter beside a gated ability). A Pokemon's moves are never read (Struggle
makes contact; Imposter takes the target's moves). Receiver and Power of
Alchemy are gated in Rotation too: the proposal named only Double and
Triple, and no reference covers Rotation, so the safe side was taken (they
need a fainted partner, which Rotation has). Protective Pads and Punching
Glove are unsupported items (every item off). The moves that change
abilities stay unsupported in V22, every format; Shell Side Arm is
unsupported in every format, so its category-dependent contact never
reaches the GC (`GC Rocky Helmet V22 export: ability-changing moves
unsupported; Shell Side Arm`).

Tests (`test/battle/gc_rocky_helmet_v22_export.c`, 6): 39 gate cases over
the four formats with three Pokemon a side (15 simulated, 24 off with the
expected ability; each case is also run strict, which must refuse exactly
the off ones), Protective Pads and Punching Glove, the record from V22 only
on either side with Life Orb and Shell Bell kept, the bytes of two battles
(12.6), the unsupported moves, and the tally. Mutations (each run alone,
the file restored after): dropping Magic Guard, dropping Long Reach, the own
side never or always counted, Receiver / Power of Alchemy never or always,
the holder's copier skipped, the gate not called: **8 of 8 fail the gate
test** (2 over-normalising, 6 unsafe).

Battle Frontier tally (2,040 sets as built for a facility battle, each
holder in a Single against a plain Snorlax): 73 hold Rocky Helmet; 71
build a request in V21 and in V22 (2 refused for other reasons, as in
B1c-2a); in V22 70 simulate their items (V21: 0) and 1 turns every item off
for its own Frisk (an existing item-ability gate); 70 start with strict
items. 21 sets carry a striker-gated ability (as section 6 counted). The
largest holder request: 1,069 B in V21, 1,077 B in V22 (+8).

### 12.6 GC Native on the exporter's bytes

The exporter's own requests (`RH22HEX`), decoded and run on the GC core:

- Single, Machamp (Tackle) into Ferrothorn (Iron Barbs, Rocky Helmet),
  1,021 B: hit 7, Iron Barbs 20 (165 / 8), then `EV_ITEM_DAMAGE` user =
  Ferrothorn, target = Machamp, 27 (165 / 6), Machamp 118 left.
- Double, Machamp's Breaking Swipe into Ferrothorn and a Snorlax both
  holding the helmet, 1,397 B: both hits, Iron Barbs 20, helmet 27, the
  Attack drop, the second holder's helmet 27, Machamp 91 left: one helmet
  per target.

### 12.7 Measurements

| Item | B1c-2a | B1c-2b | Delta |
|---|---|---|---|
| `companion.dol` (release 13) | 364,384 B | 365,632 B | +1,248 B |
| ROM (`pokeemerald.gba`) | 33,554,432 B (SHA-1 99ab58c1…) | 33,554,432 B (SHA-1 8cea7fa5…) | 0 (the file is padded); code +616 B |
| ELF text / data / bss | 25,733,026 / 644,724 / 260,580 | 25,733,642 / 644,724 / 260,580 | +616 / 0 / 0 |
| Request maximum | 3,165 B | 3,165 B | 0 |
| A helmet holder's request | +0 | +8 B per holder (a 12-byte item block) | +8 |
| Largest Frontier holder request (Single) | 1,069 B (V21) | 1,077 B (V22) | +8 |
| GC events per helmet firing | — | 1 (`EV_ITEM_DAMAGE`), plus `EV_FAINT` on a knock-out | |
| Most events in one turn, 240 random V22 battles (four formats, helmets, Rough Skin, contact single / spread / multi-hit moves) | — | 50 (Single 24, Double 46, Triple 50, Rotation 30); 51 in the same battles without the helmet | of `BC_MAX_EVENTS` 1,992 (unchanged) |

EWRAM / IWRAM: unchanged: the ELF data and bss are those of M4-B1c-2a byte for byte (`.ewram.sbss` 232,048 B, `.iwram.bss` 26,324 B, `.data.iwram` 2,204 B in M4-B1c-2b); the exporter builds the request in its existing heap buffer, 8 B more per holder. The GC's `MoveContext` gains two `bool`s on the
stack; `Battle` and `EventLog` do not change.

### 12.8 Verification

| Check | Result |
|---|---|
| GC Native, -O2 -Werror | battle tests pass: the 20 cases (36 checks, 0 failed, refusals 3 of 3), `test_v22_wire`, `test_v22_paths`, `test_v22_struggle`, `test_v22_formats` (Single, Double, Triple, Rotation), `test_v22_same_as_v21` (8 V21 battles relabelled V22: same events, HP and RNG), `test_v22_random_formats` (240 battles, 1,178 helmet events, 175 knock-outs) |
| ASan / UBSan | battle and presentation tests pass |
| Focused scripts | `tools/v20-tests.sh`, `tools/shell-bell-tests.sh`, `tools/rocky-helmet-tests.sh`: exit 0 |
| Fixed-seed traces | V11-V21 byte for byte those of B1c-2a (V11 reports "codec failed" in both, as before); V22 of the same corpus equals V21; the B1c-2a core refuses V22 |
| Expansion references | `GC Rocky Helmet`: 31 / 31 (the 22 references, the 3 B1c-2a exporter tests, the 6 new) |
| Exporter regression groups | `GC Rocky Helmet` 31/31, `GC Imposter Life Orb` 11/11, Shell Bell references 34/34, contact drain 6/6, `GC V18` 45/45, `GC V19` 62/62, `GC V20` 39/39, `GC V21` 14/14 (the same counts as M4-B1c-2a but the 6 new tests) |
| Exporter bytes on GC Native | 12.6 |
| Frontier `make check` | 7,096 tests: PASS 4,180 (+6, the new tests), FAILED 2,455, KNOWN_FAILING 19, TO_DO 419, EXPECT_FAILING 9, ASSUMPTION_FAIL 14; compared test by test with M4-B1c-2a, no test changed status (the 2,455 failures are the same, pre-existing tests) |

### 12.9 Known differences and what is not verified

- **Where the holder's faint is announced (ABL-G04)**: the GC announces it
  at the hit, before Rough Skin and the helmet; the reference after the
  helmet (both down: the attacker first). HP and outcome match. Not changed
  (it would change V11-V21).
- **A spread move's secondary effect against the contact step**: in the
  Double of 12.6 the GC gives the first target's helmet before its Attack
  drop (V19's deferred pass order, unchanged). No reference compares that
  order; HP matches.
- **A partner's single-target contact hit** (reference: fires) cannot be
  commanded in the GC; only a move that hits every adjacent Pokemon reaches
  the partner (case 11).
- **Rotation and Triple** have no Expansion reference (no
  `TRIPLE_BATTLE_TEST`); their GC behaviour is the per-strike rule.
- The B1c-2a findings stay: ITM-TIME-003 and ABL-G04 are unchanged.
- **Dolphin / JoyBus**: section 13 (M4-B1c-2c).

## 13. M4-B1c-2c: V22 on the GBA → GC path (Dolphin, JoyBus)

Branches `milestone4b1c2c` (GC, documentation only) and
`frontier-gc-m4b1c2c` (Frontier: Lab fixtures, debug entries, one exporter
test; in `PokeEm-expansion-CanuseJP-GC`, where the Frontier GC branches
moved on 2026-12-08). Release 13, request/APP V22, the GC battle code and
the DOL are those of M4-B1c-2b (`build/companion.dol` 365,632 B,
SHA-256 `a65872904df5f8b8…`). No defect was found; nothing in the
exporter, the protocol or the GC was changed. No battle feature was added.

### 13.1 Environment

Dolphin 2609b (integrated mGBA), the test profile, port 2 GBA (Integrated)
with the Frontier ROM of this branch (SHA-256
`037053f85426c4783217912bab6f7e715d831d4a5248e253693a85b6bc5421df`) and a
copy of the Frontier save; the profile's own save, ROM path and Dolphin.ini
were put back afterwards. Battles start from the debug menu → Utilities →
**GC V20-V22 Lab...** (the M4-B1c-1c list, renamed; L73-L98 keep their
places, L99-L125 follow), each with `RULE_FIXED_SEED` and battle id
`0x4C4142nn` (the GC's seed). The GC logs every request byte (PH9 REQ), its
items (PH12), events, states, actions and the result; the native
`battle_replay` replays a log from its PH9 bytes, seed and commands on the
same core. The Frontier fixtures gain one field, a starting PP for every
move (`LMIP`), so that an opponent runs out and Struggles (L110, L111).

### 13.2 The battles (L99-L112, L114, L115, L117, L118, L120-L122, L124)

H = Rocky Helmet. Machamp's max HP is 157 (helmet 26), Snorlax's 227 (37);
Rough Skin and Iron Barbs take 19 (max HP / 8). "Reference" names the
B1c-2a case of section 2.1 with the same rule.

| Lab | Format | Case | Dolphin (HP lost by the attacker, in order) | Reference |
|---|---|---|---|---|
| L99 | Single | both hold H, Tackle against Body Slam | 26 to Snorlax, 37 to Machamp each hit; turn 2 Machamp (the holder) faints to Body Slam and its helmet still takes 37 | amount; holder knocked out |
| L100 | Single | Tackle into Iron Barbs + H | 19, then 26, each turn | Iron Barbs first |
| L101 | Single | Tackle into Rough Skin + H | 19, then 26, each turn | Rough Skin first |
| L102 | Single | the attacker at 10 % into Rough Skin | Rough Skin 19 knocks it out; no helmet | Rough Skin knocks out |
| L103 | Single | Double Kick into H | 26 after each strike; turn 2 the holder faints to strike 2 and the helmet still fires | one per strike; holder knocked out |
| L104 | Single | Double Kick at 15 % | strike 1, helmet 26 knocks the attacker out, `MULTI_HIT` 1 | the second strike does not come |
| L105 | Single | the holder at 5 % knocked out by Tackle | the holder faints, then 26 | still fires |
| L106 | Single | H behind a substitute | turn 1 26; turn 2 Tackle on the substitute: nothing; turn 3 Double Kick: strike 1 breaks it (nothing), strike 2 hits, 26 | substitute; break then hit |
| L107 | Double | Breaking Swipe into Ferrothorn (Iron Barbs, H) and Snorlax (H) | Iron Barbs 19, helmet 26 (first target), helmet 26 (second), each turn | one per target |
| L108 | Triple | Breaking Swipe into two holders, Tackle into the third | 26 + 26 to the spread user, 26 to the Tackle user, each turn | (no Triple reference) |
| L109 | Rotation | Tackle into the front holder | 26 each turn | (no Rotation reference) |
| L110 | Single | the foe Struggles into Sharpedo (Rough Skin, H) | turn 2: damage, recoil 39, Rough Skin 19, helmet 26 | Struggle with Rough Skin: recoil, Rough Skin, helmet |
| L111 | Single | the same at 50 % | recoil 39 knocks the attacker out; nothing after | — |
| L115 | Single | Clefable (Magic Guard) holds H | 26 to the attacker each turn (Magic Guard on the holder does not matter) | — |
| L118 | Double | Snorlax (H) and Cofagrigus (Mummy, H) against Bite | 26 to each attacker from each holder | Mummy with the helmet (the GC runs no Mummy here: abilities not strict) |
| L121 | Rotation | a holder beside Clefable (Magic Guard) and Passimian (Receiver) | 26 each turn (strict items accepted) | (no Rotation reference) |
| L112 | Single | attacker with Magic Guard | every item off (`rules=00ba`); no item event | Magic Guard: nothing |
| L114 | Single | attacker with Protective Pads | every item off; no item event | Protective Pads: nothing |
| L117 | Double | Ditto (Imposter) in the foe's reserve | every item off; no item event | Imposter copying Magic Guard |
| L120 | Triple | a partner with Long Reach | every item off; no item event | Long Reach: nothing |
| L122 | Rotation | a foe with Receiver | every item off; no item event | — |
| L124 | Single, V21 | H in a V21 request | every item off (H unsupported before V22); no item event | — |

The rule-B accepts (L99-L111, L115, L118, L121) carry `rules=02b8`
(`RULE_STRICT_ITEMS`), the normalised ones `00ba` (`RULE_IGNORE_ITEMS`); the
GC logs each normalised holder with its id and, in V22, its record
(`item id=496 records records=1 (OFF: items normalised)`; V21: `unsupported
records=0`). Every helmet event is `EV_ITEM_DAMAGE` with the holder as user
and the attacker as target.

**On the GC screen** (L107 rerun with the GC picture saved every 0.1 s):
turn 1 shows Machamp's Breaking Swipe, "It's not very effective...",
Ferrothorn's Iron Barbs ("Ability activated!", then "Hurt by an ability!",
Machamp 157 → 138), "Hurt by the target's held item!" naming Machamp and
ゴツゴツメット (138 → 112), Ferrothorn's Attack −1, the second holder's
"Hurt by the target's held item!" (112 → 86), Snorlax's Attack −1. The HP
bar that falls is the attacker's, the message names the attacker and the
helmet, the item mark is drawn at the attacker, and each holder's helmet
comes before its own stage drop (the order of section 12.9). The battle
ends, the result reaches the GBA and the GBA returns to the field in every
run.

### 13.3 Refusals on the GBA (strict items)

| Lab | Format | Gate | GBA |
|---|---|---|---|
| L113 | Single | attacker Decidueye (Long Reach) | "Strict items: item ability: えんかく" |
| L116 | Double | the holder's partner Clefable (Magic Guard) | "… item ability: マジックガード" |
| L119 | Triple | the far foe Porygon2 (Trace) | "… item ability: トレース" |
| L123 | Rotation | the foe's third, Clefable (Magic Guard) | "… item ability: マジックガード" |
| L125 | Single, V21 | H in V21 | "Strict items: not simulated: ゴツゴツメット" |

None of the five sent anything: the GC logged no line while each was open
(no MODE, no request). `test/battle/gc_v22_lab_export.c` (`GC V22 Lab
export`) builds L99-L125 through `Init`, as a Dolphin run does, and checks
each verdict, refusal text, rule, item id and helmet record.

### 13.4 Requests on the wire and Dolphin against GC Native

Every request the GC received (22 of 22) has the length and CRC-32 the GBA
announced in MODE. Against the exporter test's build of the same fixture,
the decoded requests differ only in the trainer class and each record's OT
id (taken from the running game); version, rules, every entry, ability,
move and item block are equal (22 of 22). Each Dolphin battle was replayed
natively from its PH9 bytes, seed and commands: 0 differing lines in all 22
(events, states, results; outcome, turns and winner the same).

| Lab | Bytes | Wire | Time | Lab | Bytes | Wire | Time |
|---|---|---|---|---|---|---|---|
| L99 | 1,037 | 732 | 457 ms | L110 | 1,021 | 712 | 454 ms |
| L100 | 1,021 | 712 | 470 ms | L111 | 1,021 | 712 | 456 ms |
| L101-L105 | 1,021 | 709-712 | 438-488 ms | L112 | 1,013 | 703 | 487 ms |
| L106 | 1,029 | 724 | 456 ms | L114 | 1,021 | 713 | 455 ms |
| L107 | 1,397 | 977 | 526 ms | L115 | 1,013 | 703 | 437 ms |
| L108 | 1,773 | 1,233 | 614 ms | L117 | 1,741 | 1,189 | 558 ms |
| L109 | 1,757 | 1,211 | 595 ms | L118 | 1,405 | 987 | 527 ms |
| L120 | 1,749 | 1,204 | 595 ms | L121, L122 | 1,741 | 1,195-1,201 | 575-591 ms |
| L124 | 1,013 | 702 | 438 ms | | | | |

JoyBus over the 22 battles: CRC errors 0 / 0, link lost 0, GBA queue
overflows 0, timeouts 1 (L108, recovered), NACKs / retries 16 / 17 (the
known stale-frame recovery, `stale_drops` 15), longest SI transfer 413 us,
peaks 18 events in a turn, core 163 us, presentation 296 us. No crash or
stall. These are Dolphin figures, not hardware ones.

### 13.5 Regression

| Check | Result |
|---|---|
| V20 Lab L73-L81, L83 (Dolphin) | battle lines (items, events, states, actions, results) identical to M4-B1c-1c's run, 10 of 10; the requests differ only in the map's environment (9 / 8: the GBA stood on another map) |
| V20 / V21 Lab L84, L85, L88, L90, L92, L94-L98 (Dolphin: Imposter + Life Orb, Shell Bell, Magic Guard, Sheer Force, strict and not) | battle lines identical to M4-B1c-1c, 10 of 10; requests equal but the environment |
| Strict refusals L82, L86, L87, L89, L91, L93 (Dolphin) | refused on the GBA with the same texts (ぶきよう, かわりもの); no GC line |
| GC Native (no code change) | -O2 -Werror and ASan/UBSan `battle_test`, the presentation test (both builds), `tools/v20-tests.sh`, `tools/shell-bell-tests.sh` (17 cases, refusals 12 of 12), `tools/rocky-helmet-tests.sh` (20 cases, 36 checks, refusals 3 of 3), the replay build: pass; fixed-seed traces V11-V22 byte for byte those of M4-B1c-2b |
| Frontier groups | `GC Rocky Helmet` 31/31, `GC Imposter Life Orb` 11/11, Shell Bell references 34/34, contact drain 6/6, `GC V18` 45/45, `GC V19` 62/62, `GC V20` 39/39, `GC V21` 14/14, `GC V22` 1/1 (the new test, 27 fixtures) |
| Frontier `make check` (`-j8`, as M4-B1c-2b) | 7,097 tests: PASS 4,181 (+1, the new test), FAILED 2,455, KNOWN_FAILING 19, TO_DO 419, EXPECT_FAILING 9, ASSUMPTION_FAIL 14; compared test by test with M4-B1c-2b, no test changed status (the 2,455 failures are the same, pre-existing tests) |

A first full run at `-j4` (lower load beside Dolphin) gave FAILED 2,435:
20 fewer FLAKY AI tests, and two `Frontier music` tests (SELECT preview,
catalog redraw) failed there and passed at M4-B1c-2b. Run alone (`TESTS="Frontier
music"`, 68 of 68) and in the `-j8` run both pass: the failures depend on
which tests share a runner process, not on this change.

JoyBus over the 20 Dolphin regression battles above: CRC errors 0, link lost 0,
timeouts 2 (recovered), NACKs / retries 22 / 24 (`stale_drops` 21), longest
SI transfer 413 us, peaks 19 events, core 200 us, presentation 312 us.

### 13.6 Sizes

| Item | M4-B1c-2b | M4-B1c-2c |
|---|---|---|
| Frontier ROM text / data / bss | 25,733,642 / 644,724 / 260,580 | 25,742,114 (+8,472: fixtures and debug entries) / 644,724 / 260,580 |
| ROM used (of 32 MiB) | 26,378,372 B | 26,386,844 B; EWRAM and IWRAM unchanged |
| DOL | 365,632 B | unchanged (same SHA-256) |
| Request maximum | 3,165 B | unchanged |
| Largest request on the wire | — | 1,773 B (L108, Triple) |

### 13.7 Not verified, still open

- ABL-G04 shows in Dolphin as natively: when the hit knocks the holder out
  (L99 turn 2, L103 turn 2, L105) the GC announces the holder's faint
  before the helmet; the reference after. HP, outcome and winner match.
  Unchanged, as is ITM-TIME-003.
- Triple and Rotation have no Expansion reference: L108, L109, L120-L122
  show GC Native = Dolphin, not Expansion compatibility.
- A partner's single-target contact hit on a holder still cannot be
  commanded (section 12.9); L107 and L108 cover the spread move only.
- Mummy (L118) is not run by the GC (abilities not strict); the helmet
  fires on both holders, as the reference does after Mummy.
- In the first batch a 4-turn L100 (a lost forfeit press) swallowed the
  next two fixtures' inputs; L100-L103 were rerun alone and are the logs
  used here. GC screen text was checked on L107 only (captured frames).
- Real hardware: not run; every figure here is Dolphin's.
