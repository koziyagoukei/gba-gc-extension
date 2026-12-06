#!/bin/bash
# The Rocky Helmet cases of battle_test.c (request V22, docs/rocky-helmet.md
# section 10), written failing first in M4-B1c-2a, when every case was refused
# at its start. Since M4-B1c-2b (V22) they run in the default suite too; this
# script runs them alone and exits 0 when all 20 start and pass and the 3
# refusals hold.
set -e
cd "$(dirname "$0")/.."
B="protocol/wire.c protocol/message.c protocol/pkmn_protocol.c protocol/battle_protocol.c gamecube/battle/battle_core.c gamecube/battle/battle_effects.c gamecube/battle/battle_abilities.c gamecube/battle/battle_modifiers.c gamecube/battle/battle_field.c gamecube/battle/battle_items.c"
out=${TMPDIR:-/tmp}/battle_test_rocky_helmet
gcc -std=c11 -O1 -g -Wall -Wextra -Werror -DGC_TEST_ROCKY_HELMET -Iprotocol -Igamecube/battle -Igamecube/presentation $B gamecube/battle/battle_test.c -o "$out"
"$out"
