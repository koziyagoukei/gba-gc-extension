#!/bin/bash
# What the GC's AI may pick (gamecube/battle/battle_ai_test.c, docs/b1l-v26-official.md).
#   [SANITIZE=1] tools/ai-tests.sh
set -e
cd "$(dirname "$0")/.."
B="protocol/wire.c protocol/message.c protocol/pkmn_protocol.c protocol/battle_protocol.c gamecube/battle/battle_core.c gamecube/battle/battle_effects.c gamecube/battle/battle_abilities.c gamecube/battle/battle_modifiers.c gamecube/battle/battle_field.c gamecube/battle/battle_items.c"
out=${TMPDIR:-/tmp}/battle_ai_test
# shellcheck disable=SC2086
cc -std=c11 -O1 -g -Wall -Wextra -Werror -DBATTLE_DEVELOPMENT ${SANITIZE:+-fsanitize=address,undefined -fno-sanitize-recover=all} \
    -Iprotocol -Igamecube/battle $B gamecube/battle/battle_ai_test.c -o "$out"
"$out" tools/testdata/e8-native-talk.txt
