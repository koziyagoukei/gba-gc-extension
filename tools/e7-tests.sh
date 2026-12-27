#!/bin/bash
# The E7 action-limit cases (Choice Band / Specs / Scarf, Assault Vest, Taunt,
# Encore, Disable, Torment; the request V24, docs/b1d-e7-design.md 13 and 14),
# written failing first in M4-B1d-a, when V24 does not exist. Today every case
# is refused at its start: the script prints "0 started" and exits 1, and
# every refusal holds (exit 3 if one does not, 2 if a patch matched nothing).
# After B1d-b every case must start and pass and every refusal must still
# hold; then the script exits 0. The default battle_test does not build them.
# E7_BASELINE=1 runs the stand-in V23 requests unpatched: every case must
# start (the battles are valid); its checks are not meaningful there.
# E7_VERSION=25 writes that request version instead of V24 (M4-B1g: V25 keeps
# every limit of V24).
set -e
cd "$(dirname "$0")/.."
B="protocol/wire.c protocol/message.c protocol/pkmn_protocol.c protocol/battle_protocol.c gamecube/battle/battle_core.c gamecube/battle/battle_effects.c gamecube/battle/battle_abilities.c gamecube/battle/battle_modifiers.c gamecube/battle/battle_field.c gamecube/battle/battle_items.c"
out=${TMPDIR:-/tmp}/battle_test_e7${E7_VERSION:-}
gcc -std=c11 -O1 -g -Wall -Wextra -Werror -DGC_TEST_E7 ${E7_BASELINE:+-DGC_TEST_E7_BASELINE} ${E7_VERSION:+-DGC_TEST_E7_VERSION=$E7_VERSION} $([ "${E7_VERSION:-0}" -gt 25 ] && echo -DBATTLE_DEVELOPMENT) ${SANITIZE:+-fsanitize=address,undefined -fno-sanitize-recover=all} -Iprotocol -Igamecube/battle -Igamecube/presentation $B gamecube/battle/battle_test.c -o "$out"
"$out"
