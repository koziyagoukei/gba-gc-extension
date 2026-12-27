#!/bin/bash
# Move-name display check (M4-B1d-0e): gamecube/presentation/scene_test.c
# plays battle_trace's corpus through the real core, animation and scene.c
# (render.h and the labels replaced by recorders) and checks the message panel.
#
#   tools/scene-test.sh          scene.c of the working tree
#   tools/scene-test.sh BASE     scene.c of commit BASE (the rest unchanged), e.g. to show the bug
set -euo pipefail
cd "$(dirname "$0")/.."
out=${TMPDIR:-/tmp}/gcx-scene-test
rm -rf "$out"; mkdir -p "$out"
scene=gamecube/presentation/scene.c
if [ $# -gt 0 ]; then git show "$1:$scene" > "$out/scene.c"; scene=$out/scene.c; fi
P="protocol/wire.c protocol/message.c protocol/pkmn_protocol.c protocol/battle_protocol.c"
B=""
for f in battle_core.c battle_effects.c battle_abilities.c battle_modifiers.c battle_field.c battle_items.c; do
    B="$B gamecube/battle/$f"
done
cc -std=c11 -O1 -g -Wall -Wextra -Werror -Wno-unused-function -DBATTLE_DEVELOPMENT -Iprotocol -Igamecube/battle -Igamecube/presentation \
    -Igamecube/presentation/test_stub -Igamecube/companion ${SANITIZE:-} $P $B gamecube/presentation/layout.c \
    gamecube/presentation/animation.c "$scene" gamecube/presentation/scene_test.c -o "$out/scene-test"
"$out/scene-test"
