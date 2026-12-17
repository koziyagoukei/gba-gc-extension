#!/bin/bash
# M4-B1d-0c GC Native check (docs/b1d0-e1-spec.md 9): the requests that the
# GBA exporter built for the E1 cases (Frontier test/battle/gc_e1_native.c,
# run with `make check TESTS="GC E1 native"`, output saved to LOG) are run on
# this GC core and compared with the Expansion results printed beside them.
#   tools/e1-native-check.sh LOG [MIN_CASES]     (MIN_CASES: default 30)
set -euo pipefail
cd "$(dirname "$0")/.."
log=$1
min=${2:-30}
out=${TMPDIR:-/tmp}/gcx-e1-native
mkdir -p "$out"
P="protocol/wire.c protocol/message.c protocol/pkmn_protocol.c protocol/battle_protocol.c"
B="gamecube/battle/battle_core.c gamecube/battle/battle_effects.c gamecube/battle/battle_abilities.c
   gamecube/battle/battle_modifiers.c gamecube/battle/battle_field.c gamecube/battle/battle_items.c"
cc -std=c11 -O2 -Wall -Wextra -Werror -Iprotocol -Igamecube/battle $P $B gamecube/battle/battle_e1native.c \
    -o "$out/e1native"
tr -d '\r' < "$log" | "$out/e1native" "$min"
