#!/bin/bash
# M4-B1m investigation (docs/b1m-v26-migration-design.md): the requests of the
# ordinary entries against the explicit V26 ones, on this GC core.
#   make check TESTS="GC B1m" > LOG   (Frontier test/battle/gc_b1m_entry_requests.c)
#   tools/b1m-entry-compare.sh LOG
# SANITIZE=1 builds with ASan and UBSan.
set -euo pipefail
cd "$(dirname "$0")/.."
log=$1
out=${TMPDIR:-/tmp}/gcx-b1m
mkdir -p "$out"
flags="-O2"
[ -n "${SANITIZE:-}" ] && flags="-O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all"
# shellcheck disable=SC2086
cc -std=c11 $flags -Wall -Wextra -Werror -Iprotocol -Igamecube/battle \
    protocol/wire.c protocol/message.c protocol/pkmn_protocol.c protocol/battle_protocol.c \
    gamecube/battle/battle_core.c gamecube/battle/battle_effects.c gamecube/battle/battle_abilities.c \
    gamecube/battle/battle_modifiers.c gamecube/battle/battle_field.c gamecube/battle/battle_items.c \
    gamecube/battle/battle_b1m.c -o "$out/b1m"
tr -d '\r' < "$log" | "$out/b1m"
