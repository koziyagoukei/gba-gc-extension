#!/bin/bash
# The hit stat item cases of battle_test.c (Weakness Policy, Kee Berry,
# Maranga Berry; the provisional request V23, docs/weakness-policy.md 14),
# written failing first in M4-B1c-3a. V23 does not exist yet, so today every
# case is refused at its start and the script exits 1 with "0 started"; the
# refusals hold. B1c-3b defines V23: then every case must start and pass, the
# refusals must still hold, and the script exits 0.
set -e
cd "$(dirname "$0")/.."
B="protocol/wire.c protocol/message.c protocol/pkmn_protocol.c protocol/battle_protocol.c gamecube/battle/battle_core.c gamecube/battle/battle_effects.c gamecube/battle/battle_abilities.c gamecube/battle/battle_modifiers.c gamecube/battle/battle_field.c gamecube/battle/battle_items.c"
out=${TMPDIR:-/tmp}/battle_test_hit_stat_items
gcc -std=c11 -O1 -g -Wall -Wextra -Werror -DGC_TEST_HIT_STAT_ITEMS -Iprotocol -Igamecube/battle -Igamecube/presentation $B gamecube/battle/battle_test.c -o "$out"
"$out"
