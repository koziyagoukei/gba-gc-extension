#!/bin/bash
# M4-B1n, M4-B1p (docs/b1n-rental-battle.md, docs/b1p-rental-double.md): the 360
# Single and 360 Double rental battles that the Frontier build makes, on this GC
# core, and its rental battles in Expansion beside them.
#   make check TESTS="GC rental" > LOG     (Frontier)
#   tools/rental-check.sh LOG [REQUESTS]   (REQUESTS: written for tools/rental_log.py)
# SANITIZE=1 builds with ASan and UBSan.
set -euo pipefail
cd "$(dirname "$0")/.."
log=$1
out=${TMPDIR:-/tmp}/gcx-rental
mkdir -p "$out"
flags="-O2"
[ -n "${SANITIZE:-}" ] && flags="-O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all"
# shellcheck disable=SC2086
cc -std=c11 $flags -Wall -Wextra -Werror -Iprotocol -Igamecube/battle \
    protocol/wire.c protocol/message.c protocol/pkmn_protocol.c protocol/battle_protocol.c \
    gamecube/battle/battle_core.c gamecube/battle/battle_effects.c gamecube/battle/battle_abilities.c \
    gamecube/battle/battle_modifiers.c gamecube/battle/battle_field.c gamecube/battle/battle_items.c \
    gamecube/battle/battle_b1n.c -o "$out/b1n"
tr -d '\r' < "$log" | "$out/b1n" ${2:+-out "$2"}
