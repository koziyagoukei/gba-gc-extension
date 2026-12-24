#!/bin/bash
# M4-B1d-b GC Native check (docs/b1d-e7-design.md 17): the requests that the
# GBA exporter built for the E7 cases (Frontier test/battle/gc_e7_native.c,
# run with `make check TESTS="GC E7 native"`, output saved to LOG) are run on
# this GC core and compared with the Expansion results printed beside them.
#   tools/e7-native-check.sh LOG [MIN_CASES]     (MIN_CASES: default 57: 16 seq,
#   7 dmg, 2 refusals and, since M4-B1e, the 32 Encore/Disable timeline cases)
set -euo pipefail
cd "$(dirname "$0")/.."
log=$1
min=${2:-57}
out=${TMPDIR:-/tmp}/gcx-e7-native
mkdir -p "$out"
P="protocol/wire.c protocol/message.c protocol/pkmn_protocol.c protocol/battle_protocol.c"
B="gamecube/battle/battle_core.c gamecube/battle/battle_effects.c gamecube/battle/battle_abilities.c
   gamecube/battle/battle_modifiers.c gamecube/battle/battle_field.c gamecube/battle/battle_items.c"
cc -std=c11 -O2 -Wall -Wextra -Werror -Iprotocol -Igamecube/battle $P $B gamecube/battle/battle_e7native.c \
    -o "$out/e7native"
tr -d '\r' < "$log" | "$out/e7native" "$min"
