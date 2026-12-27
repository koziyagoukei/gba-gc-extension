#!/bin/bash
# The E8 cases (Roost, Wish, Pain Split, Strength Sap, Leech Seed; Rest, Sleep
# Talk; the request V26, docs/b1h-e8-reference.md), written failing first in
# M4-B1h. M4-B1i implements the first half; the second is refused and says NOT
# COMPLETE, so the script exits 1. It exits 0 only when both halves are
# complete: every planned case ran and passed, every planned comparison was
# made, and every refusal holds for the reason it is meant for.
# Exit 2: the plan was not kept (a case did not run). Exit 3: a refusal does
# not hold. The default battle_test does not build these cases.
#   [SANITIZE=1] [E8_DEBUG=1] tools/e8-tests.sh
# E8_HALF=1: exit 0 when the first half is complete and the second is still
# refused as a whole (no battle starts, no case passes).
# E8_BASELINE=1 plays the V25 stand-ins: exit 0 if every battle is valid and no
# case (guards apart) passes without the feature.
set -e
cd "$(dirname "$0")/.."
B="protocol/wire.c protocol/message.c protocol/pkmn_protocol.c protocol/battle_protocol.c gamecube/battle/battle_core.c gamecube/battle/battle_effects.c gamecube/battle/battle_abilities.c gamecube/battle/battle_modifiers.c gamecube/battle/battle_field.c gamecube/battle/battle_items.c"
out=${TMPDIR:-/tmp}/battle_test_e8${E8_BASELINE:+_baseline}
gcc -std=c11 -O1 -g -Wall -Wextra -Werror -DGC_TEST_E8 -DBATTLE_DEVELOPMENT ${E8_BASELINE:+-DGC_TEST_E8_BASELINE} ${SANITIZE:+-fsanitize=address,undefined -fno-sanitize-recover=all} -Iprotocol -Igamecube/battle -Igamecube/presentation $B gamecube/battle/battle_test.c -o "$out"
"$out"
