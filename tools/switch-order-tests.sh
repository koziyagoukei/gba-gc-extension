#!/bin/bash
# The order of several switches chosen in one turn (request V25,
# docs/b1g-switch-order.md), written failing first: on a core that accepts V25
# but runs the switches as V24 does, the V25 cases fail and the V24 ones hold.
#   [SANITIZE=1] tools/switch-order-tests.sh
set -e
cd "$(dirname "$0")/.."
B="protocol/wire.c protocol/message.c protocol/pkmn_protocol.c protocol/battle_protocol.c gamecube/battle/battle_core.c gamecube/battle/battle_effects.c gamecube/battle/battle_abilities.c gamecube/battle/battle_modifiers.c gamecube/battle/battle_field.c gamecube/battle/battle_items.c"
out=${TMPDIR:-/tmp}/battle_test_switch_order
gcc -std=c11 -O1 -g -Wall -Wextra -Werror -DGC_TEST_SWITCH_ORDER ${SANITIZE:+-fsanitize=address,undefined -fno-sanitize-recover=all} -Iprotocol -Igamecube/battle -Igamecube/presentation $B gamecube/battle/battle_test.c -o "$out"
"$out"
