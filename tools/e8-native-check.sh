#!/bin/bash
# M4-B1i and M4-B1j GC Native check (docs/b1i-e8-first-half.md 7,
# b1j-e8-second-half.md 6): the V26 requests that
# the GBA exporter built (Frontier test/battle/gc_e8_native.c, run with
# `make check TESTS="GC E8 native"`, output saved to LOG) are run on this GC
# core. The plans are compared turn by turn with the Expansion states printed
# beside them; the battles of the newly strict sets are played by the GC's AI
# and checked for consistency and reproducibility.
#   tools/e8-native-check.sh LOG [MIN_CASES [MIN_SET_REQUESTS [BASE]]]
#   (default: 375 = 172 turns of the 53 plans of the first half, 194 turns of
#   the 52 plans of Rest and Sleep Talk, 8 refusals and 1 draw count; 59 set requests)
# With BASE (a commit), the V24 and V25 requests in LOG of sets with recovery
# moves are also played by this core and by BASE's, and must come out the same.
# With AI_BASE=commit, that commit's core first plays the same battles with the
# same seeds, so its AI can be compared (M4-B1l, docs/b1l-v26-official.md).
# SANITIZE=1 builds with ASan and UBSan.
set -euo pipefail
cd "$(dirname "$0")/.."
log=$1
min=${2:-375}
sets=${3:-59}
base=${4:-}
out=${TMPDIR:-/tmp}/gcx-e8-native
mkdir -p "$out"
P="protocol/wire.c protocol/message.c protocol/pkmn_protocol.c protocol/battle_protocol.c"
B="gamecube/battle/battle_core.c gamecube/battle/battle_effects.c gamecube/battle/battle_abilities.c
   gamecube/battle/battle_modifiers.c gamecube/battle/battle_field.c gamecube/battle/battle_items.c"
flags="-O2"
[ -n "${SANITIZE:-}" ] && flags="-O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all"
cc -std=c11 $flags -Wall -Wextra -Werror -DBATTLE_DEVELOPMENT -DBATTLE_TRACE_RNG -Iprotocol -Igamecube/battle $P $B \
    gamecube/battle/battle_e8native.c -o "$out/e8native"
if [ -n "${AI_BASE:-}" ]; then
    rm -rf "$out/ai-base"
    mkdir -p "$out/ai-base"
    git archive "$AI_BASE" protocol gamecube/battle | tar -x -C "$out/ai-base"
    # shellcheck disable=SC2086
    (cd "$out/ai-base" && cc -std=c11 $flags -DBATTLE_DEVELOPMENT -DBATTLE_TRACE_RNG -Iprotocol -Igamecube/battle $P $B \
        "$OLDPWD/gamecube/battle/battle_e8native.c" -o "$out/e8native-ai-base")
    echo "== the same battles with the core of $AI_BASE (it may fail)"
    tr -d '\r' < "$log" | "$out/e8native-ai-base" "$min" "$sets" | grep -E '^E8N_(TALK|MOVE|SUMMARY)|FAIL' || true
    echo "== this core"
fi
tr -d '\r' < "$log" | "$out/e8native" "$min" "$sets"
[ -n "$base" ] || exit 0

old="$out/base"
rm -rf "$old"
mkdir -p "$old"
git archive "$base" protocol gamecube/battle | tar -x -C "$old"
cc -std=c11 $flags -Wall -Wextra -Werror -Iprotocol -Igamecube/battle $P $B gamecube/battle/battle_e8old.c -o "$out/old-head"
# shellcheck disable=SC2086
(cd "$old" && cc -std=c11 $flags -Iprotocol -Igamecube/battle $P $B "$OLDPWD/gamecube/battle/battle_e8old.c" -o "$out/old-base")
"$out/old-head" < <(tr -d '\r' < "$log") > "$out/old-head.txt" || { tail -n 3 "$out/old-head.txt"; exit 1; }
"$out/old-base" < <(tr -d '\r' < "$log") > "$out/old-base.txt" || { tail -n 3 "$out/old-base.txt"; exit 1; }
if ! diff "$out/old-base.txt" "$out/old-head.txt" | head -n 20 || ! cmp -s "$out/old-base.txt" "$out/old-head.txt"; then
    echo "E8O V24/V25 requests: this core and $base differ FAIL"
    exit 1
fi
announced=$(tr -d '\r' < "$log" | sed -n 's/.*E8N_OLDREQUESTS .*count=\([0-9]*\).*/\1/p' | awk '{n += $1} END {print n + 0}')
read=$(sed -n 's/^E8O_SUMMARY requests=\([0-9]*\) not_built=\([0-9]*\) .*/\1 \2/p' "$out/old-head.txt" | awk '{print $1 + $2}')
echo "E8O V24/V25 requests, this core = $base: $(sed -n 's/^E8O_SUMMARY //p' "$out/old-head.txt") announced=$announced"
[ "$announced" -gt 0 ] && [ "$read" -eq "$announced" ] || { echo "E8O FAIL not every announced request was read"; exit 1; }
