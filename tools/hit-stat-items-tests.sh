#!/bin/bash
# The hit stat item cases of battle_test.c (Weakness Policy, Kee Berry,
# Maranga Berry; request V23, docs/weakness-policy.md 14 and 15), written
# failing first in M4-B1c-3a when V23 did not exist. Every case must start and
# pass, every refusal must hold and start without its fault; then the script
# exits 0. The default battle_test runs them too.
set -e
cd "$(dirname "$0")/.."
B="protocol/wire.c protocol/message.c protocol/pkmn_protocol.c protocol/battle_protocol.c gamecube/battle/battle_core.c gamecube/battle/battle_effects.c gamecube/battle/battle_abilities.c gamecube/battle/battle_modifiers.c gamecube/battle/battle_field.c gamecube/battle/battle_items.c"
out=${TMPDIR:-/tmp}/battle_test_hit_stat_items
gcc -std=c11 -O1 -g -Wall -Wextra -Werror -DGC_TEST_HIT_STAT_ITEMS -Iprotocol -Igamecube/battle -Igamecube/presentation $B gamecube/battle/battle_test.c -o "$out"
"$out"
