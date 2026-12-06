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
- **Dolphin / JoyBus**: not run (M4-B1c-2c).
