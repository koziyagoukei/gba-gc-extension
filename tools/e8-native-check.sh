#!/bin/bash
# M4-B1i GC Native check (docs/b1i-e8-first-half.md 7): the V26 requests that
# the GBA exporter built (Frontier test/battle/gc_e8_native.c, run with
# `make check TESTS="GC E8 native"`, output saved to LOG) are run on this GC
# core. The plans are compared turn by turn with the Expansion states printed
# beside them; the battles of the newly strict sets are played by the GC's AI
# and checked for consistency and reproducibility.
#   tools/e8-native-check.sh LOG [MIN_CASES [MIN_SET_REQUESTS]]
#   (default: 176 = 172 turns of 53 plans and 4 refusals; 39 set requests)
# SANITIZE=1 builds with ASan and UBSan.
set -euo pipefail
cd "$(dirname "$0")/.."
log=$1
min=${2:-176}
sets=${3:-39}
out=${TMPDIR:-/tmp}/gcx-e8-native
mkdir -p "$out"
P="protocol/wire.c protocol/message.c protocol/pkmn_protocol.c protocol/battle_protocol.c"
B="gamecube/battle/battle_core.c gamecube/battle/battle_effects.c gamecube/battle/battle_abilities.c
   gamecube/battle/battle_modifiers.c gamecube/battle/battle_field.c gamecube/battle/battle_items.c"
flags="-O2"
[ -n "${SANITIZE:-}" ] && flags="-O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all"
cc -std=c11 $flags -Wall -Wextra -Werror -DBATTLE_DEVELOPMENT -Iprotocol -Igamecube/battle $P $B \
    gamecube/battle/battle_e8native.c -o "$out/e8native"
tr -d '\r' < "$log" | "$out/e8native" "$min" "$sets"
