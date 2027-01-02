# Dolphin integrated mGBA test

1. Use [Dolphin 2609b](https://dolphin-emu.org/download/) or a newer build with integrated mGBA. Use a separate Dolphin user directory with `Dolphin.exe -u <test-profile>` if you want to keep your normal settings separate.
2. Under Controllers, select **GBA (Integrated)** on GameCube port **2**. Configure its ROM as `build/client.gba`. Do not select GBA (TCP).
3. Enable **OSReport EXI** and file logging at Notice level if you want machine-readable statistics. Then open `build/host.dol` in Dolphin. A graphics backend is required to see the sprite. Null is suitable for link-only runs.
4. The short exchange runs automatically and verifies zero, all ones and 0x1234A5C7. The test client disables JoyBus for 30 GBA frames once. The host detects that interruption, resets the link, repeats the handshake and displays `GC CONNECTED`.
5. With the default build, the host runs 10,000 PING/ACK exchanges, transfers and checks 1/4/16/64 KiB, then renders the original 64×64 test image. Check for `POC2 PASS`, `POC3 PASS` for 65,536 bytes, and `POC4 GX PASS`. Leave both windows open until the sprite appears.
6. To repeat with fault injection or a different interval, close the running DOL, rebuild with the desired flags, and reopen both new binaries. `-Faults` corrupts the CRC on one request and deliberately discards another valid ACK; expect one NACK, one timeout, two retries and one GBA duplicate.

Dolphin 2412 requires a valid GBA BIOS for this integrated path. In the tested 2609b build the ROM booted without an external BIOS despite a BIOS-not-found log entry. Neither the BIOS nor the emulator is part of this repository.

Log records use the emulated GC time base. The elapsed time displayed in a log timestamp or on a host stopwatch depends on emulation speed. Count a frame as delivered only after the expected reply passes CRC and content checks.

## Phase 2: pokeemerald-expansion GC Extension Mode

1. Build the ROM from the pokeemerald-expansion `gc-extension` branch and `build/companion.dol` here.
2. In Dolphin, set port 2 to **GBA (Integrated)** with that ROM and a save that has a party. Copy your save into the profile's `GBA/Saves/<rom name>-2.sav`; the mode never writes it.
3. Give GC pad 1 and the GBA different keyboard keys. Otherwise one key press reaches both devices. The reference test profile uses:
   - GBA: A = X, B = Z, Start = Enter, D-pad = T/F/G/H.
   - GC: A = M, Start = B, Z = D.
4. Use a graphics backend and start `companion.dol`. The TV shows `PROBE / Waiting for GBA`.
5. On the GBA, load the save, then open START > debug menu > Utilities and choose **GC Extension Mode** (the last entry). The GBA shows progress (`Sending party`, `Sending sprites n/m`), then `GC CONNECTED > PARTY`. The TV shows the party list and the slot details.
6. On the GBA, A opens the party list. Up/Down moves the cursor and the TV follows. A marks the selection (`SEL` on the TV). B goes back. B in the menu closes the session and returns to the field after `Party/bag/flags/vars unchanged.`.
7. Host controls: START ends the session (the GBA shows `The GameCube ended the session`, with A: reconnect, B: exit). A reconnects after an end. Z stops the link for 3 s; the GBA times out and the host reconnects automatically, using the cache.
8. Cancel checks: B on the GBA while it waits for the GC, or during `Sending sprites`, returns to the field. The host logs `LINK LOST` and keeps probing.

Machine-readable `PH2 ...` lines go to the OSReport log:

- `CAPS`
- `RECORD` with every field
- `ASSET` with key, size, CRC and time
- `READY` with totals and cache use
- `UI` for every GBA input change
- `DIGEST start/end` with match bits
- `BYE`


## Native GC presentation check

Use the unchanged Frontier test ROM and a copy of its save. Start `build/companion.dol` with Integrated GBA on port 2. On the field, use R+START → Utilities → the existing GC Extension / GC Battle debug entries. Check Link Plaza, party selection and the selected slot on TV, Single target highlighting, HP drain/faint, WIN/LOSE and cancellation. After exit check field input and the save copy's hash. See [measured results](presentation.md#regression).

For the SDK-free animation regression:

```sh
cc -std=c11 -Wall -Wextra -Werror -Iprotocol -Igamecube/battle \
  protocol/wire.c protocol/message.c protocol/pkmn_protocol.c protocol/battle_protocol.c \
  gamecube/battle/battle_{abilities,core,effects,field,items,modifiers}.c \
  gamecube/presentation/layout.c \
  gamecube/presentation/animation.c gamecube/presentation/presentation_test.c -o build/presentation-test
```


## Multi-format battle checks

Use a Frontier non-release ROM with the vendored battle protocol and a copy of a
save. In the GBA Utilities debug menu, choose **GC Double (test)**, **GC Triple
(test)** or **GC Rotation (test)**. The mode allocates test teams for both sides
and uses display-only results. See [multi-format mechanics and test cases](multiformat.md).

## Milestone 3.5 checks

The Cube Tester battles are the V9 volatile fixtures. The debug menu adds
**GC Double V8 (effects)** (the Milestone 3 fixtures) and **GC Double V9
(endurance)** (level-5 foes, non-damaging player moves, for 20+ turn runs;
end it with B to forfeit). During a battle, the GC pad's Z button makes the
host silent for 3 s to force a link loss; the battle restarts from its
request after the reconnect. Each session prints `DIAG` lines (link
counters, peaks, the GBA's PING counters and a ring buffer of anomalies)
at battle end, on a GC-side abort and on link loss.

## Release 4 (audit fixes)

Native: `protocol/wire_test.c` (every lost and duplicated word position),
`gamecube/battle/battle_test.c`, `gamecube/presentation/presentation_test.c`
and `gamecube/companion/asset_check_test.c`. The GBA connector is tested
natively too: `tools/connector-test.sh <pokeemerald checkout>` builds the
checkout's real `gc_companion_link.c` (IO registers as variables, the test
raises the serial IRQ per word) and `gc_companion_protocol.c` (RESULT
handling through the frame handler) with ASan and UBSan.

Dolphin: the Cube Tester battles are V10. Debug menu: **GC Double V8
(effects)**, **GC Double V9 (volatiles)** and **GC Double V10 (endurance)**.
To check the result contract, forfeit a battle and press GC Z (3 s
silence) on the result screen: after the reconnect the GC must report
"Battle already finished" and the GBA must return to the field.

## Milestone 4-A (release 5, abilities)

Native: `battle_test.c` adds `test_ability_*` (wire, damage modifiers,
immunity/absorb, accuracy, Sturdy, contact per hit, effect-level hooks,
entry, end of turn, not-simulated notices, and a 4-format random run of
every representative ability checking HP/stage invariants and the event
bound). Each hook was checked by mutation: removing or loosening it makes a
test fail. `presentation_test.c` checks the ability messages.

Dolphin: the Cube Tester battles are V11 (ability fixtures: Single
Intimidate vs Sturdy; Double Serene Grace, No Guard, Speed Boost vs
Levitate, Rough Skin, Own Tempo; Triple Technician, Huge Power, Compound
Eyes vs Limber, Water Absorb, Shield Dust; Rotation Clear Body, Immunity,
Infiltrator vs Static, Intimidate and Guts, which is shown as not
simulated). Debug menu: **GC Double V10 (endurance)** keeps V10, **GC
Double V11 (abilities)** runs the V11 fixtures against level-5 foes. The
Dolphin log prints each entry's descriptor as `PH8 ability ...` and the
ability id with each `PH3 EVENT`.

## Milestone 4-A2 (release 6)

Native: `battle_test.c` adds the V12 tests (wire, Triple range, Guts /
Marvel Scale / Adaptability equivalences, Moxie, Shed Skin, Flash Fire,
Scrappy, Synchronize, strict mode, and a 4-format same-seed determinism
run comparing two cores event by event). Each new hook and codec rule was
mutation-checked.

Dolphin: the Cube Tester battles are V12. Debug menu: **GC Double V11
(abilities)** and **GC Double V12 (abilities)** (level-5 foes), and **GC
Ability Lab...** with 20 fixed-seed fixtures (see
[abilities](abilities.md), "Ability lab"). A fixture replays exactly with
the same inputs: the log's `PH8 STATE` lines after each turn are the
core's state. Inputs per turn: A (fight), the move (DOWN to the next one),
A, then the target (RIGHT to the next legal foe) and A; spread and self
moves have no target step.

## V13 modifier PoC (release 7, [rule-poc](rule-poc.md))

Native: `battle_test.c` adds `test_v13_*`: record validity (every reserved
bit, unknown predicate and stage, packing, per-place rules), the wire
(round trip, malformed bytes, V12-labelled bytes refused, the encoder
refusing V13 records in V12), the largest V12 and V13 requests against
`BATTLE_REQUEST_MAX_BYTES` (fits exactly, one byte short is refused and
nothing is written), Hex and the custom ability against plain moves of the
expected power, one record used from a move and from an ability, order and
rounding inside each stage and the minimum rules, the V12 multiplier kinds
against the same rules written as records (1,296 cases), predicates that
never hold changing nothing (events, state and RNG), and a 4-format
same-seed determinism run.

V12 trace equivalence: `gamecube/battle/battle_trace.c` builds 1,200 V12
battles (every multiplier kind and unusual hook combinations, four
formats) and prints a hash per battle of the wire bytes, every event and
the final state and RNG. Build it against the tree before the change and
after it and compare the outputs (`cmp`); they must be identical.

Dolphin: Utilities → GC Ability Lab... L21–L25 are V13. A fixed-seed run
logs its request (`PH9 REQ`); `gamecube/battle/battle_replay.c` replays the
log on the native core and compares every `PH3 EVENT` / `PH8 STATE` line,
and `-without` replays the same bytes with the V13 records removed:

```sh
cc -std=c11 -O2 -Iprotocol -Igamecube/battle protocol/wire.c protocol/message.c \
  protocol/pkmn_protocol.c protocol/battle_protocol.c gamecube/battle/battle_core.c \
  gamecube/battle/battle_effects.c gamecube/battle/battle_abilities.c \
  gamecube/battle/battle_modifiers.c gamecube/battle/battle_field.c gamecube/battle/battle_items.c \
  gamecube/battle/battle_replay.c -o build/battle-replay
build/battle-replay .dolphin/Logs/dolphin.log
build/battle-replay .dolphin/Logs/dolphin.log -without
```

The same replay source builds against the M4-A2 tree (without
`battle_modifiers.c`), so a V12 fixture log can be checked on both cores.

## M4-P (release 8, [modifiers](modifiers.md))

Native: `battle_test.c` adds `test_v14_arithmetic`, `test_v14_order`,
`test_v14_battle`, `test_v14_union_decode` and
`test_v14_expansion_reference` (the GC's V14 values for eleven hits that
the Frontier's own test runner checks against Expansion). The
largest-request test covers V12 to V14.

Expansion reference (Frontier branch `frontier-gc-m4p`):

```sh
make check TESTS="GC V14 reference"
```

V12 / V13 trace equivalence as for the PoC (`battle_trace.c` against
`milestone4a2` and `battle-rule-poc`; arguments 12, 13 and 14).

Dolphin: Utilities -> GC Ability Lab... L26-L29 are V14 (Single, Double,
Triple, Rotation). `battle-replay <log> -version 13` replays a V14 run with
the V13 arithmetic (same bytes, seed and commands) and prints its damage.

## M4-W (release 9, [weather](weather.md))

Native: `battle_test.c` adds `test_v15_*` (wire and validation, weather
set / end / KEEP / start / lock, entry order and deferred replacements,
suppression, the weather damage step, accuracy, speed order, residuals,
moves in a weather, no freeze, strict moves, 240 random weather battles in
four formats run twice, and `test_v15_expansion_reference`).

Expansion reference (Frontier branch `frontier-gc-m4w`):

```sh
make check TESTS="GC V15 reference"
```

Trace: `battle_trace 15` plays the same corpus with weather added (field
rules, weather abilities and moves); 12 to 14 are unchanged and compare
with M4-P. Compile the trace main inside each tree when comparing trees
(its quoted includes resolve next to the source file).

Dolphin: Utilities -> GC Ability Lab... L30-L36 are V15 (L30 Single, L31
Double, L32 Triple, L33 Rotation, L34 strict refusal of primal weather, L35
= L32 with the Gen 5 weather rules and the same seed, L36 a battle-start
weather). The companion logs the field rules as `PH10` lines.

## M4-T (release 10, [terrain](terrain.md))

Native: `battle_test.c` adds `test_v16_*` (wire and validation, set /
same / replace / end / start, surges, the grounded rule, status / sleep /
confusion order, Psychic Terrain per target, damage records, Surge Surfer,
the orders the reference fixes, the item rule, 240 random terrain battles
in four formats run twice, and `test_v16_expansion_reference`).

Expansion reference (Frontier branch `frontier-gc-m4t`):

```sh
make check TESTS="GC V16 reference"
```

Trace: 12 to 15 are unchanged and compare with M4-W (`battle_trace 15`
total `efa20edd`).

Dolphin: Utilities -> GC Ability Lab... L37-L42 are V16 (L37 Single
Electric then Psychic, L38 Double Grassy, L39 Triple Misty, L40 Rotation
Psychic, L41 = L38 with the Gen 7 x1.5 terrain records and the same seed,
L42 strict refusal of Rising Voltage on the GBA). The companion logs the
terrain rules as `PH11` lines. Keys for the scripted runs: a move in the
second slot is `A,DOWN,A,A`; a spread move in a Double is `A,A` (no target).

## M4-B0 (release 11, [items](items.md))

Native: `battle_test.c` adds `test_v17_wire` (blocks, validation, V16
unchanged byte for byte, stage bit 6 gates, malformed bytes), `test_v17_init`
(V16 `BI_ITEMS`, `BI_UNSUPPORTED_ITEM`, normalisation and its notice, strict
`BI_ITEMS_NORMALIZED`, reserves, the item state model), `test_v17_power`
(type items, truncated Muscle Band / Wise Glasses, order after the abilities,
another GBA definition, Struggle, normalised), `test_v17_field_turns` (rocks,
Terrain Extender, surges, Drizzle, no-end / KEEP / start rules, same weather,
normalised), `test_v17_formats` (240 random battles with items in four
formats run twice; every normalised one is event for event the battle
without items) and `test_v17_expansion_reference`.

Expansion reference (Frontier branch `frontier-gc-m4b0`):

```sh
make check TESTS="GC V17 reference"
```

Trace: 12 to 16 are unchanged and compare with M4-T (`battle_trace 15` and
`16` total `efa20edd`).

Dolphin: Utilities -> GC Ability Lab... L43-L50 are V17 (L43 Single, L44
Double, L45 Triple, L46 Rotation, L47 = L43 with Leftovers: every item off,
same seed, L48 = L47 under strict item rules: refused on the GBA, L49 = L43
with the Gen 3 type item records, same seed, L50 Klutz: every item off). The
companion logs the items as `PH12` lines. The debug menu list holds up to 56
entries (`DEBUG_MAX_MENU_ITEMS`).

## M4-B1a (release 12, [items](items.md) section 10)

Native: `battle_test.c` adds `test_v18_wire` (the `BITEM_HP` record, every
byte checked, V17 refuses it, the V18 layout is V17's), `test_v18_init`
(in-memory validation, all-or-nothing normalisation with no end-of-turn item,
strict), `test_v18_end_turn_reference` (26 cases, the table of the Expansion
reference), `test_v18_state` (`item_from`, timings), `test_v18_positions`
(switch, Shift, Rotation), `test_v18_versions` (the V17 tie order kept) and
`test_v18_formats` (240 random battles with Leftovers and Black Sludge).

Expansion reference (Frontier branch `frontier-gc-m4b1a`):

```sh
make check TESTS="GC V18 reference"
```

Trace: 12 to 17 are unchanged and compare with M4-B0 (`battle_trace 17`
total `203feab5`).

Dolphin: Utilities -> GC Ability Lab... L51-L57 are V18 (L51 Single, L52
Double with Grassy Surge and a Black Sludge faint, L53 Triple, L54 Rotation,
L55 = L51 with Life Orb: every item off, same seed, L56 = L55 under strict
item rules: refused on the GBA, L57 Magic Guard with Black Sludge: every item
off). The debug menu list holds up to 64 entries (`DEBUG_MAX_MENU_ITEMS`).

## M4-B1a+ (release 12 kept, [items](items.md) section 11)

GC: no code change; the release-12 `companion.dol` of this branch is the
M4-B1a binary byte for byte. Native: `battle_test.c` adds
`test_v18_gimmick_items` (an audited Z-Crystal / Mega Stone as `BICLASS_NONE`
with its id: kept on the wire, held, inert, normalised and strict as in
items 11.6).

Frontier branch `frontier-gc-m4b1aplus`, `test/battle/gc_gimmick_item_reference.c`:

```sh
make check TESTS="GC V18 gimmick"   # this build's battles (Expansion facts)
make check TESTS="GC V18 export"    # the exporter: audit, conditions, move flags, fixtures, tally
```

`GC V18 export tally` prints one `TALLY` line per chunk of 120 Battle
Frontier sets; add them up for the coverage of items 11.9. The fixture tests
print `FIXTURE` lines (request CRC now and with the M4-B1a export).

Dolphin: Utilities -> GC Ability Lab... L58-L64 are V18 (L58 Single, L59
Double, L60 Triple, L61 Rotation with Z-Crystals and Mega Stones beside
Leftovers / Black Sludge, L62 = L58 with Life Orb: every item off, same seed,
L63 Ultranecrozium Z under strict item rules: refused on the GBA, L64 the
Red Orb beside a Z-Crystal: every item off). The Lab list is full at 64
entries (`DEBUG_MAX_MENU_ITEMS`).

## M4-B1b (release 13, [items](items.md) section 12)

Native: `battle_test.c` adds `test_v19_reference` and `test_v19_more` (the
Expansion facts of items 12.1 as GC battles: thresholds, amounts, every
check point, spread and multi-hit order, Focus Sash, switches), `test_v19_wire`
(records, flags, versions, refusals) and `test_v19_formats` (240 random
battles in four formats, run twice: identical events, state and RNG; the
normalised ones event for event the battle without items; every used-up
item checked against the battler state) and `test_v19_gaps` (the cases the
mutation run found missing: history, a fainted holder, the lost-turn and
per-target order, battler order across sides). `presentation_test.c` adds
the V19 messages and plays a log without `EV_ITEM_CONSUMED` in the same frames.

Frontier branch `frontier-gc-m4b1b`:

```sh
make check TESTS="GC V19 reference"   # this build's battles (Expansion facts), 41 tests
make check TESTS="GC V19 export"      # the exporter: records, unsupported berries, abilities, strict, tally
```

`GC V19 export tally` prints one `TALLY19` line per chunk of Battle Frontier
sets (V18 and V19 side by side); add them up for items 12.9.

Dolphin: Utilities -> GC Ability Lab... L65-L71 are V19 (L65 Single: Lum
against Thunder Wave, Sitrus after a hit, Focus Sash; L66 Double: a spread
hit, Oran, Chesto, Pecha, Focus Sash; L67 Triple: Rawst, Cheri, Persim; L68
Rotation: only the front; L69 = L65 with Life Orb: every item off, same
seed; L70 Cud Chew with Sitrus: every item off; L71 Figy Berry under strict
item rules: refused on the GBA). The Lab list holds 72 entries
(`DEBUG_MAX_MENU_ITEMS`).

ACT-002 repair (branches `milestone4b1b-act002`, `frontier-gc-m4b1b-act002`,
[items](items.md) 12.11): `battle_test.c` adds `test_v19_recharge`; the
Frontier file `test/battle/gc_recharge_item_reference.c` adds 6 tests under
the same prefix (`GC V19 reference`, 47 tests). Lab L72 (`V19 recharge
Sitrus`): Charizard (Solar Power, Sitrus Berry) uses Hyper Beam in sun; on
the recharge turn the GC shows the recharge, then the berry, then the foe's
move.

Ability audit fixes (branches `milestone4b1b-ability-fixes`,
`frontier-gc-m4b1b-ability-fixes`): `battle_test.c` adds `test_abl_g05`
(hook lists the codec refuses or keeps, per version; single contact hooks
with their RNG draws; the strict rule) and `test_abl_g04` (the contact
knock-out order). The Frontier files `test/battle/gc_contact_faint_reference.c`
(8 tests: Rough Skin with a target, an attacker or both knocked out, a
multi-hit move, a substitute, a miss, a Double) and
`test/battle/gc_ability_hooks_export.c` (2 tests: every exported ability for
V11-V19 passes the vendored validity check) use the same prefix (`GC V19
reference`, 57 tests). The faint messages are matched in Japanese (this
build's text): the name codes give `{JPN}{JPN}相手の {JPN}キバニアは 倒れた！`.
No new Lab fixture: the refused lists cannot be exported and the knock-out
order is unchanged.

M4-B1c-0a (branches `milestone4b1c0a`, `frontier-gc-m4b1c0a`, [items](items.md)
section 13): the Frontier file `test/battle/gc_life_orb_reference.c` adds 22
tests under `GC V20 reference: Life Orb` (no MESSAGE checks; the measured
damage is printed as `LO_*` lines). `battle_test.c` adds
`test_c0a_life_orb_arithmetic` to the V19 suite and keeps the request V20
cases in `test_v20_life_orb`, built only by `tools/v20-tests.sh`
(`-DGC_TEST_V20`); until the core implements V20 that script reports 14 of
14 checks failed and exits 1. No core, codec or exporter change. Frontier
`make check`: 6,983 tests, 4,067 PASS, 2,455 FAILED (no test changed status
against the ability fixes; the 22 additions pass). Native -O2/-Werror,
ASan/UBSan and presentation pass; traces V12-V19 and the release-13 DOL
(362,624 B) are byte for byte those of the ability fixes.

M4-B1c-0b (branches `milestone4b1c0b`, `frontier-gc-m4b1c0b`, [items](items.md)
section 14): request V20 and Life Orb. `battle_test.c` runs the saved V20
cases in the default suite (`test_v20_life_orb`: 14 cases, 14 started, 26
effect checks) and adds `test_v20_damage`, `test_v20_wire`, `test_v20_rules`
and `test_v20_paths`; `tools/v20-tests.sh` still runs the saved cases alone
(exit 0). Frontier: `test/battle/gc_life_orb_reference.c` (27 tests: Struggle,
the last foe and Moxie added) and `test/battle/gc_life_orb_export.c` (4 tests
under `GC V20 export`, with the Battle Frontier tally `TALLY20`). Frontier
`make check`: 6,992 tests, 4,076 PASS, 2,455 FAILED (no test changed status
against M4-B1c-0a; the ability-hook export test now covers V11-V20). GC
mutations 20 of 22 killed (2 equivalent), exporter mutations 3 of 3.

M4-B1c-0c (branches `milestone4b1c0c`, `frontier-gc-m4b1c0c`, [items](items.md)
section 15): request V20 on the GBA → GC path. The Frontier debug menu has
Utilities → GC V20 Lab... (L73-L83; the GC Ability Lab list L01-L72 is
unchanged). Each V20 Lab battle logs the request bytes (`PH9 REQ`), and
`battle_replay` replays them on the native core; `battle_replay
-without-items` replays the same battle without the held items' modifier
records (Life Orb's factor) for the counterfactual damage. Frontier tests:
`test/battle/gc_v20_lab_export.c` (L73-L83 built through `Init`),
`test/battle/gc_v20_lab_reference.c` (6 tests: the fixtures' damage at all
16 rolls, the Sitrus-before-Life-Orb order) and
`test/battle/gc_v20_coverage.c` (V19 and V20 coverage of the Battle
Frontier sets by indicator, `COVER` lines). `test_v20_paths` adds the order
of a foe's Sitrus Berry and the loss. Frontier `make check`: 7,000 tests: 4,084 PASS, 2,455 FAILED, 19 KNOWN_FAILING, 419 TO_DO, 9 EXPECT_FAILING, 14 ASSUMPTION_FAIL (no SKIP; -j8 as for M4-B1c-0b: 6,992 / 4,076 PASS / 2,455 FAILED); the 8 new tests pass and no other test changed status. A -j4 run gave 6,980 / 4,084 / 2,435: two Frontier music tests and one contest animation test change with the run order (they pass alone), not with this stage.
Dolphin: the V20 Lab twice (before and after the fix), L01-L72 on the final
DOL and ROM (the 67 fixtures that start a battle are line for line those of the ability fixes' run (requests, item and ability lines, events, states, actions and results; nonces and timings aside); the five GBA refusals (L42, L48, L56, L63, L71) refuse as before and send nothing to the GC), the result contract, a V19 DOL against a V20
GBA. GC mutations 27: 22 killed, 5 equivalent (the version gate and the holder identity check, as in M4-B1c-0b; the loss after the all-items pass or after the whole move end: nothing that pass checks can become due from the holder's own loss; the loss only with consumable items: V20 implies them).

M4-B1c-1a (branches `milestone4b1c1a`, `frontier-gc-m4b1c1a`, [Shell
Bell](shell-bell.md)): investigation only. Frontier
`test/battle/gc_shell_bell_reference.c` adds 34 tests under `GC Shell Bell
reference:` (no MESSAGE checks; the measured values are printed as `SB_*`
lines): 34/34 PASS, twice with identical values; each of nine wrong
expectations (divisor 4, no minimum, overkill counted, per-hit or
per-target rounding, the ally left out, the substitute uncapped, the berry
or the drain after the heal) makes its test fail. The existing
`hold_effect/shell_bell.c` gives 9 PASS and 6 English MESSAGE failures.
`battle_test.c` adds `test_c1a_lost` (default build, read-only: the move's
HP sum through a 100% recoil) and the Shell Bell cases under
`-DGC_TEST_SHELL_BELL` (`tools/shell-bell-tests.sh`: 17 cases, 0 started,
18 checks failed, 12 refusals hold, exit 18 until V21). No core change:
traces V11-V20 are those of M4-B1c-0c. Frontier `make check` (-j8): 7,034 tests, 4,118
PASS, 2,455 FAILED, 19 KNOWN_FAILING, 419 TO_DO, 9 EXPECT_FAILING, 14
ASSUMPTION_FAIL; the 34 new tests pass and no other test changed status
against M4-B1c-0c.

M4-B1c-1b (branches `milestone4b1c1b`, `frontier-gc-m4b1c1b`, [Shell
Bell](shell-bell.md) section 11): request/APP V21. `battle_test.c` runs the
17 failing-first Shell Bell cases in the default suite (17 started, 20 effect
checks, 0 failed, 12 refusals; `tools/shell-bell-tests.sh` exits 0) and adds
`test_v21_wire`, `test_v21_rules`, `test_v21_amounts` (every HP taken from 1
to 100, the cap), `test_v21_paths`, `test_v21_formats` (Single, Double,
Triple, Rotation) and `test_v21_life_orb` (V20 Life Orb paths equal in V21).
-O2 -Werror, ASan/UBSan and the presentation test pass; traces V11-V20 are
those of M4-B1c-1a and the corpus relabelled V21 is V20's. Frontier adds
`test/battle/gc_shell_bell_export.c` (7, `GC V21 export`) and
`test/battle/gc_v21_reference.c` (2, `GC V21 reference`); the 34 `GC Shell
Bell reference` tests: 34/34 PASS twice, the 75 measured `SB_*` values the same in both runs and the same as M4-B1c-1a's. Frontier `make check`: 7,043 tests, PASS 4,127 (+9), FAILED 2,455, KNOWN_FAILING 19, TO_DO 419, EXPECT_FAILING 9, ASSUMPTION_FAIL 14, no status changed against M4-B1c-1a. Not run in
Dolphin (M4-B1c-1c).

M4-B1c-1b-fix (branches `milestone4b1c1b-fix`, `frontier-gc-m4b1c1b-fix`,
[Shell Bell](shell-bell.md) section 12): `battle_test.c` adds
`test_fix_contact_drain` (the review's 322 and the reference's 324 from 1 HP,
Iron Barbs, Static, Life Orb, multi-hit, substitute, knock-out, cap, recoil,
Double spread, four formats; V20 order kept) and `test_fix_item_init`; one
V17 expectation now refuses a decoder-refused record. Frontier adds
`gc_contact_drain_reference.c` (6, `GC contact drain reference`) and
`gc_v21_fix_export.c` (4, `GC V21 fix export`). Expansion: Shell Bell 34/34, V21 references 2/2, Life Orb (`GC V20 reference`) 27/27, the new contact drain references 6/6, all `GC V21` exporter and reference tests 13/13. `make
check`: 7,053 tests: PASS 4,137 (+10, the new ones), FAILED 2,455, KNOWN_FAILING 19, TO_DO 419, EXPECT_FAILING 9, ASSUMPTION_FAIL 14; against M4-B1c-1b no test changed status. Traces V11-V21 unchanged.

M4-B1c-1b-fix2 (branches `milestone4b1c1b-fix2`, docs only, and
`frontier-gc-m4b1c1b-fix2`, [items](items.md) section 19): Frontier adds
`gc_imposter_life_orb_export.c` (8, `GC Imposter Life Orb export`: V20 / V21,
both sides, strict on / off, reserves and Triple / Rotation slots, the
controls, V17-V19, the Frontier tally) and `gc_imposter_life_orb_reference.c`
(3, `GC Imposter Life Orb reference`); `gc_v21_fix_export.c` drops Life Orb
from its "keeps its verdict" list. Expansion: the new Imposter Life Orb references 3/3 and exporter tests 8/8; Shell Bell 34/34, V21 references 2/2, Life Orb (`GC V20 reference`) 27/27, contact drain 6/6, every `GC V20` test 39/39 and `GC V21` test 13/13. `make check`: 7,064 tests: PASS 4,148 (+11: the new ones, and the renamed `GC V21 fix export` test), FAILED 2,455, KNOWN_FAILING 19, TO_DO 419, EXPECT_FAILING 9, ASSUMPTION_FAIL 14; against M4-B1c-1b-fix no test changed status (the 2,455 failures are the same tests).
Exporter mutations: 5 killed (no gate, i.e. the code before the fix; the loss read at the end of the turn; the loss read as a heal; Imposter off beside any HP record; the gate given to Color Change too). GC Native rerun (no GC code change): all pass,
traces V11-V21 unchanged.

M4-B1c-1c (branches `milestone4b1c1c`, docs only, and `frontier-gc-m4b1c1c`,
[items](items.md) section 20): Dolphin 2609b runs of the new Lab fixtures
L84-L98 (GC V20-V21 Lab...): 10 battles, each replayed natively from its PH9
bytes with 0 differing lines, and 5 strict refusals on the GBA with no GC
line; the V20 Lab L73-L83 and L62, L69, L72 again (battle lines identical to
M4-B1c-0c). Frontier adds `gc_v21_lab_export.c` (`GC V21 Lab export`);
`gc_v20_lab_export.c` now allows fixtures after L83. `GC V21 Lab export` 1/1, `GC Imposter Life Orb` 11/11, Shell Bell references 34/34, contact drain 6/6, every `GC V20` test 39/39, `GC V21` 14/14, `GC V18 export` 14/14 (L01-L57 byte for byte, L58- as designed). `make check`:
7,065 tests: PASS 4,149 (+1, the new test), FAILED 2,455, KNOWN_FAILING 19, TO_DO 419, EXPECT_FAILING 9, ASSUMPTION_FAIL 14; against M4-B1c-1b-fix2 no test changed status (the 2,455 failures are the same tests). GC Native unchanged (no code change), traces V11-V21 unchanged.

M4-B1c-2a (branches `milestone4b1c2a` and `frontier-gc-m4b1c2a`,
[Rocky Helmet](rocky-helmet.md)): references and failing-first cases only,
no implementation. Frontier adds `gc_rocky_helmet_reference.c` (22, `GC Rocky
Helmet reference`: amount and rounding, per strike, a later miss, Rough Skin
and Iron Barbs first, substitute, both faints, Protective Pads, Long Reach,
Magic Guard, Disguise, Struggle, Double partner and spread, ability copies)
and `gc_rocky_helmet_export.c` (3, `GC Rocky Helmet export`: unsupported in
V17-V21, ability-changing moves not run, the Frontier tally).
`tools/rocky-helmet-tests.sh` builds the 20 failing-first V22 cases of
`battle_test.c` (`GC_TEST_ROCKY_HELMET`): all refused at the start today, 3
refusals hold, exit 1. `GC Rocky Helmet` 25/25 (22 references, 3 exporter), `GC Imposter Life Orb` 11/11, Shell Bell references 34/34, contact drain 6/6, `GC V18` 45/45, `GC V19` 62/62, `GC V20` 39/39, `GC V21` 14/14. `make check`: 7,090 tests: PASS 4,174 (+25, the new tests), FAILED 2,455, KNOWN_FAILING 19, TO_DO 419, EXPECT_FAILING 9, ASSUMPTION_FAIL 14; against M4-B1c-1c no test changed status (the 2,455 failures are the same tests). GC Native default build
and traces V11-V21 unchanged.

M4-B1c-2b (branches `milestone4b1c2b`, `frontier-gc-m4b1c2b`, [Rocky
Helmet](rocky-helmet.md) section 12): request/APP V22. `battle_test.c` runs
the 20 failing-first Rocky Helmet cases in the default suite (20 started, 36
checks, 0 failed, refusals 3 of 3; `tools/rocky-helmet-tests.sh` exits 0;
four set-ups corrected, section 12.4) and adds `test_v22_wire`,
`test_v22_paths`, `test_v22_struggle`, `test_v22_formats` (Single, Double,
Triple, Rotation), `test_v22_same_as_v21` (8 V21 battles relabelled V22) and
`test_v22_random_formats` (240 battles, the event peak). -O2 -Werror,
ASan/UBSan and the presentation test (the V22 message) pass; traces V11-V21
are those of M4-B1c-2a and the corpus relabelled V22 is V21's. Frontier adds
`test/battle/gc_rocky_helmet_v22_export.c` (6: rule B in 39 cases over four
formats, strict and not; Protective Pads and Punching Glove; the record from
V22; the bytes run on GC Native; unsupported moves and Shell Side Arm; the
tally); 8 gate mutations all fail it. `GC Rocky Helmet` 31/31, `GC Imposter Life Orb` 11/11, Shell Bell references 34/34, contact drain 6/6, `GC V18` 45/45, `GC V19` 62/62, `GC V20` 39/39, `GC V21` 14/14 (the same counts as M4-B1c-2a but the 6 new tests). Frontier `make check`:
7,096 tests: PASS 4,180 (+6, the new tests), FAILED 2,455, KNOWN_FAILING 19, TO_DO 419, EXPECT_FAILING 9, ASSUMPTION_FAIL 14; compared test by test with M4-B1c-2a, no test changed status (the 2,455 failures are the same, pre-existing tests). Not run in Dolphin (M4-B1c-2c).

M4-B1c-2c (branches `milestone4b1c2c`, docs only, and `frontier-gc-m4b1c2c`
in `PokeEm-expansion-CanuseJP-GC`, [Rocky Helmet](rocky-helmet.md) section
13): Dolphin 2609b runs of the new Lab fixtures L99-L125 (GC V20-V22
Lab...): 22 battles in four formats, each request equal to the exporter's
(but the trainer class and OT ids) and each battle replayed natively from
its PH9 bytes with 0 differing lines; 5 strict refusals on the GBA with no
GC line; the GC screen checked on L107. The V20 / V21 Labs L73-L98 again:
20 battles with battle lines identical to M4-B1c-1c, 6 refusals as before.
Frontier adds `LMIP` (a starting PP for every move) and
`test/battle/gc_v22_lab_export.c` (`GC V22 Lab export`, 27 fixtures);
`gc_v21_lab_export.c` now allows fixtures after L98. `GC Rocky Helmet` 31/31, `GC Imposter Life Orb` 11/11, Shell Bell references 34/34, contact drain 6/6, `GC V18` 45/45, `GC V19` 62/62, `GC V20` 39/39, `GC V21` 14/14, `GC V22` 1/1. `make check -j8`:
7,097 tests: PASS 4,181 (+1, the new test), FAILED 2,455, KNOWN_FAILING 19, TO_DO 419, EXPECT_FAILING 9, ASSUMPTION_FAIL 14; against M4-B1c-2b no test changed status (a `-j4` run failed two `Frontier music` tests that pass alone and at `-j8`: runner-partition dependent). GC Native unchanged (no code change), traces V11-V22 unchanged.

M4-B1c-3a and M4-B1c-3b (branches `milestone4b1c3a` / `milestone4b1c3b`,
`frontier-gc-m4b1c3a` / `frontier-gc-m4b1c3b`, [Weakness
Policy](weakness-policy.md) sections 14 and 15): request/APP V23.
`battle_test.c` runs the 37 hit stat item cases and 30 refusals in the
default suite (54 checks, 0 failed; every refused request starts once its one
fault is removed; `tools/hit-stat-items-tests.sh` exits 0) and adds
`test_v23_wire`, `test_v23_hit_facts`, `test_v23_order`,
`test_v23_same_as_v22` (120 battles) and `test_v23_random_formats` (240
battles). -O2 -Werror, ASan/UBSan and the presentation test pass; traces
V11-V22 are those of M4-B1c-3a. Frontier adds
`test/battle/gc_hit_stat_gate_reference.c` (16, `GC hit stat gate reference`)
and `test/battle/gc_hit_stat_v23_export.c` (7, `GC hit stat V23 export`).
Mutations: GC 43 of 44 found (the other behaves the same), exporter 66 of 66.
Frontier `make check -j8`: 7,153 tests: PASS 4,237 (+23, the new tests),
FAILED 2,455, KNOWN_FAILING 19, TO_DO 419, EXPECT_FAILING 9, ASSUMPTION_FAIL
14; against M4-B1c-3a no test changed status. Not run in Dolphin (M4-B1c-3c).

M4-B1c-3c (branches `milestone4b1c3c`, `frontier-gc-m4b1c3c`, [Weakness
Policy](weakness-policy.md) section 16): V23 over Dolphin and JoyBus. Labs
L126-L193: 56 battles checked against values written from the references, the
exporter's request and a native replay (1,280 lines, 0 different); 12 strict
refusals. V20-V22 Labs again: 42 battles identical to M4-B1c-2c. The GC screen
was read too, which found the missing item names; `presentation_test` now
checks `animation_shows_item` for every record kind. `battle_test` adds
`test_v23_edges` (mutations 44 of 44 found); `battle_trace 11` now really runs
its 1,200 battles. Frontier adds `gc_v23_lab_export.c` (1) and
`gc_hit_stat_block_reference.c` (2). `make check -j8`: 7,156 tests, PASS 4,240
(+3), FAILED 2,455; no test changed status.

## M4-B1d-0 (verification hardening, [B1d-0](b1d0-e1-spec.md))

No battle, protocol or exporter change. Every check below fails, instead of
passing, when it compares nothing:

```sh
tools/regression-audit.sh BASE   # traces V11-V23 + feature corpora vs BASE, battle_test counts, self-tests
tools/audit-selftest.sh          # 74 cases (M4-B1d-c): damaged inputs refused, good ones accepted
# Dolphin logs: split per battle, Lab id, length/CRC, expected values, GC Native replay
cc -std=c11 -O2 -Iprotocol -Igamecube/battle protocol/wire.c protocol/message.c protocol/pkmn_protocol.c \
   protocol/battle_protocol.c gamecube/battle/battle_{core,effects,abilities,modifiers,field,items}.c \
   gamecube/battle/battle_replay.c -o build/battle-replay
python3 tools/dolphin_verify.py --replay build/battle-replay \
    --expected docs/verification/v23-lab-expected.json dolphin.log
build/battle-replay dolphin.log -all                    # every fixed-seed battle; -battle K for one
build/battle-replay one.log -expect-refusal BI_UNSUPPORTED_ABILITY
# Frontier coverage logs: 17 chunks x 120 sets, totals
python3 tools/frontier_coverage_check.py cover23.log --require COVER23 \
    --expect COVER23:v23=1996/1195/1195/133
```

`battle_trace -feature NAME [V] [seeds]` runs a corpus where the feature acts
(terrain V16, items17/18/19 V17-V19, lifeorb V20, shellbell V21, helmet V22,
hitstat V23) and refuses a version before it. `battle_logsim` writes the
synthetic logs the self-tests damage. Frontier adds
`test/battle/gc_e1_reference.c` (`GC E1 reference`) and
`test/battle/gc_strict_blockers_dump.c`.

## M4-B1d-0c (E1 in the exporter, [B1d-0 section 8](b1d0-e1-spec.md#8-b1d-0ce1のexporter実装2026-12-17))

Frontier (`frontier-gc-m4b1d0c`): `make check TESTS="GC E1"` runs the exporter tests
(`gc_e1_export.c`), the Expansion references, the native cases and the request
hashes. Then, here:

```sh
tools/e1-native-check.sh native.txt 30           # exporter requests on the GC core vs Expansion
tools/e1_compat_diff.py base-compat.txt new-compat.txt   # V11-V22, V23 generation 1, Labs unchanged
tools/e1_retally.py base-sbdb.txt new-sbdb.txt   # strict coverage before / after
tools/frontier_coverage_check.py cover23.txt --require COVER23E1 \
  --expect COVER23:v23=1996/1195/1195/133        # generation 1 keeps the B1c-3 totals
```

## M4-B1d-0d (E1 on the GBA → GC path, [B1d-0 section 10](b1d0-e1-spec.md))

Frontier (`frontier-gc-m4b1d0d`): the E1 Labs L194-L249 (debug menu → Utilities →
**GC E1 Lab...**), `gc_e1_lab_export.c` (each Lab's request as `Init` builds it:
E1LAB, E1LABHEX, E1LABENT, E1LABMOVE lines) and `gc_e1_lab_reference.c`
(Expansion values: E1LREF lines). From a `make check` log of those tests:

```sh
tools/e1_lab_expected.py check.log docs/verification/e1-lab-expected.json
python3 tools/dolphin_verify.py --replay build/battle-replay \
  --expected docs/verification/e1-lab-expected.json -v e1d-l*.log
```

`battle-replay -entries` prints the decoded request (REQUEST, ENTRY, MOVE lines);
`dolphin_verify.py` uses it for the E1 keys (entries, hits within the 16
Expansion rolls, no effect, ability damage, ability stages, entries not
simulated at the start, an expected core refusal). A Lab refused on the GBA is
only "absent from the logs" to the tool: confirm it on the GBA screen.
`tools/e1_compat_diff.py` accepts Labs added after BASE (every BASE Lab must be
equal); run the compat hash on its own (`TESTS="GC E1 compat hash"`): inside a
full `make check` the Lab and fixture hashes pick up state of earlier tests.

## M4-B1d-0e: move names on the battle screen

```sh
tools/scene-test.sh            # scene.c of the working tree
tools/scene-test.sh 077bdca    # scene.c before the fix: fails (no move name shown)
SANITIZE="-fsanitize=address,undefined" tools/scene-test.sh
SCENE_DEBUG=3:46 tools/scene-test.sh   # print one battle's events and panels
```

`gamecube/presentation/scene_test.c` plays battle_trace's corpus (V12, V23,
V23 hitstat, E1 move ids, low PP for Struggle, uncached labels) through the
real core, animation and scene.c; `render.h` and the label lookups are
recorders (`gamecube/presentation/test_stub/gccore.h` stands in for libogc).
It checks the message panel: one "Move used" per presented EV_MOVE_USED with
that move's label beside a Pokemon that knows it, no move label under another
message or on the choice screen, and every turn finishes; it fails if a case
(miss, no effect, multi-hit, spread, failure, status-only, Struggle,
flinch/recharge/blocked, a repeated move, each format) never happens. See
[presentation.md](presentation.md#move-name-display-m4-b1d-0e).

## M4-B1d-b: E7 action limits (V24, [design section 17](b1d-e7-design.md))

```sh
tools/e7-tests.sh                      # 121 failing-first cases + 28 refusals (must say 121 started, 28 held)
SANITIZE=1 tools/e7-tests.sh
tools/e7-mutations.sh                  # 7 mutations of the limits; every one must be caught
tools/regression-audit.sh caa6d9b      # 49 corpora identical, V24-relabelled = V23, e7 corpus (Rotation refused)
tools/scene-test.sh                    # also plays a V24 e7 corpus: limit messages with the move named
tools/e7-native-check.sh native.txt    # (M4-B1e: default 57 cases with the timelines) Frontier `make check TESTS="GC E7 native"` output on this core
```

Frontier side: `GC E7 reference` (40, Expansion behaviour), `GC E7 export`
(records, gate, old output), `GC E7 coverage` (2,040 sets, COVER24 lines:
V23 vs V24 generation 3, no set worse), `GC E7 native` (battles and the
exported requests). A check that compares nothing, fewer cases than planned,
or never sees a limit start, a blocked move, Struggle and a Choice lock fails.

## M4-B1d-c: E7 on the GBA → GC path ([design section 18](b1d-e7-design.md))

Frontier (`frontier-gc-m4b1d-c`): the E7 Labs L250-L284 (debug menu → Utilities →
**GC E7 Lab...**, just above GC E1 Lab...), `gc_e7_lab_export.c` (E7LAB,
E7LABHEX, E7LABENT, E7LABMOVE; refusals as `E7LAB Lnnn refused`) and
`gc_e7_lab_reference.c` (each Single Lab's plan in Expansion, E7LREF per turn
and side; E7LREF_DMG for L250, L251, L253). A Lab's battle id is now
`0x4C414200 + Lab` (L1-L255 keep their ids). Since V24 the GC logs
`PH8 LIMITS` after each turn (what the next command screen offers each active
Pokemon); battle-replay and battle-logsim make the same line.

```sh
tools/e7_lab_expected.py check.log docs/verification/e7-lab-expected.json
# M4-B1f: a full `make check` log and a `TESTS="GC E7 Lab"` log give the same JSON.
# (Before frontier-gc-m4b1f-design the request's environment byte came from the
# map earlier tests left behind; test exports now fix it to PLAIN, docs/b1f-e8-design.md 2.)
# The tool refuses a log with no turns, missing or extra E7LREF lines, or a limit that never shows.
python3 tools/frontier_test_lint.py FRONTIER_DIR   # Test_MgbaPrintf conversions, PARAMETRIZE_LABEL in battle tests
python3 tools/dolphin_verify.py --replay build/battle-replay \
  --expected docs/verification/e7-lab-expected.json -v e7f-l*.log
tools/audit-selftest.sh               # 92 cases since M4-B1e (18 for the E7 references)
```

`limits` in the JSON is Expansion's command screen per planned turn (selectable
mask, Struggle, PP, Choice lock, Taunt timer, Torment, the Pokemon on the
field); a Lab's `plan` gives the GBA keys per turn, then forfeit (B). PH8 LIMITS
`legal` is the E7 limit mask only: a move the GC does not run is dimmed by
`battle_command_targets`, not there. Struggle is move 65535 in GC logs.
Double/Triple Labs (L269, L270) are compared with GC Native only.

## M4-B1g: switch order, V25 ([design](b1g-switch-order.md))

```sh
tools/switch-order-tests.sh            # battle_switch_test.inc alone (also part of battle_test); SANITIZE as in e7-tests
tools/switch-order-mutations.sh        # 6 faults, each must fail the suite
E7_VERSION=25 tools/e7-tests.sh        # the E7 suite on V25
tools/regression-audit.sh 04dae82      # V11-V24 unchanged; V25-relabelled = V24 except the switch order
tools/switch_lab_expected.py check.log docs/verification/switch-lab-expected.json
```

Frontier (`frontier-gc-m4b1g`): `GC switch order` (Expansion references),
`gc_switch_lab_export.c` (SWLAB, SWLABHEX, COVER25, SWSET lines) and
`gc_switch_lab_reference.c` (SWLREF). Labs L285-L296: debug menu, Utilities,
**GC Switch Lab...**, just above GC E7 Lab.... The JSON's optional `field_order`
makes `dolphin_verify.py` compare the order in which Pokemon enter and leave.
Only the player switches by choice in a Lab; both sides at once is Native only.

## M4-B1h: E8 references, failing-first cases, ROM comparison ([E8 reference](b1h-e8-reference.md))

```sh
make check TESTS="GC E8"               # Frontier: rows R W P S L Z (57), N1-N6, X5, and the 5 older cases
tools/e8-tests.sh                      # GC, request V26: exit 1 until both halves are complete; E8_DEBUG=1 lists each case
E8_BASELINE=1 tools/e8-tests.sh        # exit 0: the battles are valid V25 battles and need the feature to pass
tools/audit-selftest.sh                # 111 cases: 5 for the E8 cases, 9 for the ROM comparison
```

`e8-tests.sh` exits 2 if a planned case did not run and 3 if a refusal does not
hold. "Reason proven" counts a refusal only when the same request with the
right bytes starts, so it is 0 while V26 does not exist.

### Comparing release ROMs

`src/gc_companion_pokemon.c` puts the build date and time (`sBuildStamp`, 20
characters) into the ROM. Two builds of one source differ there only.

1. Keep the SHA-256 of the file that was actually used (flashed, run in
   Dolphin, handed over). It names that file and nothing else.
2. Take the stamp's address from the same build: `arm-none-eabi-nm
   pokeemerald.elf | grep sBuildStamp`. It moves when the code changes.
3. `tools/rom_compare.py A.gba B.gba --symbol 0x085d9988` checks that each ROM
   has exactly one stamp, at that address, masks its 20 bytes and compares
   everything else. **Any other byte that differs is a failure to be explained,
   not part of the date.** If the addresses of A and B differ, the code differs.
4. Record both hashes: the file's and the masked one.

For verification and distribution, build the commit with its own date
([M4-B1i, section 9](b1i-e8-first-half.md)): Frontier
`tools/gc_reproducible_build.sh`, GC `tools/reproducible-dol.ps1`. By hand:

```sh
SOURCE_DATE_EPOCH=$(git log -1 --format=%ct) make -j8
tools/rom_compare.py A.gba B.gba --identical      # every byte, for two such builds
```

Since M4-B1i `make` recompiles the stamp when the variable changes; in older
commits delete `build/emerald/src/gc_companion_pokemon.o` first. Checked with arm-none-eabi-gcc 14.2.1 (WSL) only, two partial builds
and one from a clean object folder; another compiler may give other code.

## M4-B1i: E8, first half ([results](b1i-e8-first-half.md))

V26 was in development then. Since M4-B1l an ordinary build runs it, and these
scripts need no switch.

```sh
E8_HALF=1 tools/e8-tests.sh            # exit 0: the first half is complete, the second refused as planned
SANITIZE=1 E8_HALF=1 tools/e8-tests.sh
tools/e8-mutations.sh                  # 24 of 24 caught
tools/regression-audit.sh 5948aa4      # V11-V25 unchanged; an ordinary build refuses V26 (V27 since M4-B1l); the e8 corpus
tools/scene-test.sh                    # HP bars, messages and the SEED mark at V26
tools/audit-selftest.sh                # 129 cases, 15 of them for the native check

# Frontier (the test ELF needs baserom.gba)
make check TESTS="GC E8 export"
make check TESTS="GC E8 coverage"      # COVER26SET / COVER26 lines
make check TESTS="GC E8 native" > native.txt
tools/e8-native-check.sh native.txt    # GC, also with SANITIZE=1
```

(`E8_HALF` is gone since M4-B1j: both halves are implemented.)

## M4-B1j: E8, second half ([results](b1j-e8-second-half.md))

```sh
tools/e8-tests.sh                      # 162 cases, 45 refusals, 38 combinations; also with SANITIZE=1
tools/e8-mutations.sh                  # 52 of 52 caught
tools/regression-audit.sh 6d58238      # V11-V25 against BASE's own, both E8 corpora
tools/audit-selftest.sh                # 144 cases

# Frontier
make check TESTS="GC E8"               # references (Z, Y, N), export, coverage, native
make check TESTS="GC E8 native" > native.txt
tools/e8-native-check.sh native.txt 375 59 6d58238   # also with SANITIZE=1
```

The native check prints one `E8N_DRAW` line for every Sleep Talk of the plans
(candidates, slot, number drawn, how many draws, which draw of the turn). With
a commit as the last argument it also plays the V24 and V25 requests of sets
with recovery moves on that commit's core and wants the same battles.

## M4-B1k: V26 on Dolphin over JoyBus ([results](b1k-v26-dolphin.md))

```sh
# Frontier. Then the Labs needed a development ROM and companion-dev.dol; since release 14 see M4-B1l below.
make check TESTS="GC E8 Lab" > e8lab.txt         # requests and Expansion references of L297-L329
tools/gc_reproducible_build.sh --out DIR --baserom baserom.gba --reference build/reference -- GC_BATTLE_DEVELOPMENT=1

# GC
tools/e8_lab_expected.py e8lab.txt docs/verification/e8-lab-expected.json   # before Dolphin runs
tools/dolphin_verify.py --replay REPLAY LOG... --expected docs/verification/e8-lab-expected.json
tools/link_stats.py LOG...                       # JoyBus counters, lengths, events and times of each battle
```

REPLAY is `battle_replay.c`. `battle_e8labsim.c`
plays the same Labs without Dolphin (a preview; `-draws LAB` counts Sleep Talk's
draws). In a test, `PARAMETRIZE` reads the variable `i`: a loop around it must
not declare its own.

## M4-B1l: V26 official, release 14 ([results](b1l-v26-official.md))

```sh
# GC
tools/ai-tests.sh                      # 38 cases of what the AI may pick; also with SANITIZE=1
tools/ai-mutations.sh                  # 7 of 7 caught
tools/regression-audit.sh 9cf2c5c      # V11-V25 unchanged; an ordinary build takes V26 and refuses V27
tools/audit-selftest.sh                # 179 cases
AI_BASE=9cf2c5c tools/e8-native-check.sh native.txt 375 59 9cf2c5c   # 708 battles with the AI before and after
tools/reproducible-dol.ps1 -Out DIR -Release 14

# Frontier: no GC_BATTLE_DEVELOPMENT
tools/gc_reproducible_build.sh --out DIR --baserom baserom.gba --reference build/reference

# Dolphin: L297-L329 and the old Labs, with that ROM and companion.dol
tools/dolphin_verify.py --replay REPLAY LOG... --expected docs/verification/e8-lab-expected.json
REPLAY OLD_LOG -ai-before-b1l          # a log of M4-B1k or before: the foes choose by the old rule
```

The set battles fail if an awake Pokemon picks Sleep Talk with another move
open, or if that choice never came up. Coverage baseline, V26 at generation 4:
2,016 / 1,415 / 1,415 / 273, and 272 with every ability the game may draw. V25:
2,004 / 1,409 / 1,409 / 223.

## M4-B1m: what the ordinary entries send, against V26 ([design](b1m-v26-migration-design.md))

Frontier branch `frontier-gc-m4b1m-design`: `make check TESTS="GC B1m entries"`
(and `versions`, `party`, `teams`), log to a file, then
`tools/b1m-entry-compare.sh LOG`. Its `bad` counts tool errors, not battles that
differ. The runner cuts a test's output at 1 MiB: run the groups apart.

## M4-B1n: rental battle, V26 from the reception ([results](b1n-rental-battle.md))

```sh
# Frontier branch frontier-gc-m4b1n
make check TESTS="GC rental" > rental.log

# GC
tools/rental-check.sh rental.log requests.txt            # 360 accepted, 18 refused, 18,000 AI battles, damage, plans
python3 tools/rental_log.py requests.txt dolphin.log with-bytes.log   # put the request bytes back into a Dolphin log
battle-replay with-bytes.log -all                        # -battle K -lost for a battle whose link was cut
python3 tools/request_diff.py base.log new.log           # tool failures, differences and not comparable counted apart
```

The GC logs request bytes only for a fixed seed. `rental_log.py` looks for them
among the 360 requests and takes one only if its length and CRC-32 are the ones
the GBA announced.

## M4-B1o: asking before a forfeit, TV texts ([results](b1o-quit-prompt.md))

```sh
# Frontier branch frontier-gc-m4b1o
make check TESTS="GC quit prompt"                        # 7 tests

# GC
tools/scene-test.sh                                      # small texts at scale 1, inside their box, team places 1-6
```
