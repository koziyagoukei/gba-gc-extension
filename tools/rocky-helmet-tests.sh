#!/bin/bash
# The Rocky Helmet cases of battle_test.c (proposed request V22,
# docs/rocky-helmet.md section 10), written failing first in M4-B1c-2a; the
# default build leaves them out. Before the core implements V22 every V22 case
# is refused at its start and this script exits 1; the refusals already hold.
set -e
cd "$(dirname "$0")/.."
B="protocol/wire.c protocol/message.c protocol/pkmn_protocol.c protocol/battle_protocol.c gamecube/battle/battle_core.c gamecube/battle/battle_effects.c gamecube/battle/battle_abilities.c gamecube/battle/battle_modifiers.c gamecube/battle/battle_field.c gamecube/battle/battle_items.c"
out=${TMPDIR:-/tmp}/battle_test_rocky_helmet
gcc -std=c11 -O1 -g -Wall -Wextra -Werror -DGC_TEST_ROCKY_HELMET -Iprotocol -Igamecube/battle -Igamecube/presentation $B gamecube/battle/battle_test.c -o "$out"
"$out"
