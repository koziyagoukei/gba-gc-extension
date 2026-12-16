#!/bin/bash
# Regression gate for the native checks whose result used to be read by eye
# (docs/strict-coverage/README.md, section 2). It fails, instead of passing,
# when a run compares nothing:
#
#  1. battle_trace: the current battle_trace.c is built against the core of
#     BASE and of the working tree, and run for every request version V11..V23.
#     Each run must exit 0, print exactly EXPECTED_BATTLES battle lines plus its
#     summary, start every battle (init=0), report damage events, and match
#     BASE byte for byte. A per-version table of battles, damage events and
#     comparisons is printed.
#  2. battle_test: the default suite must exit 0 and print each item suite's
#     summary with the case and refusal counts below (a suite that runs fewer
#     cases, or none, fails here even if it reports 0 failures).
#
#   tools/regression-audit.sh [BASE]      (BASE: a commit, default HEAD)
#
# Comparing HEAD with itself checks only the counts; name the commit before a
# change as BASE to compare the battles too.
set -euo pipefail
cd "$(dirname "$0")/.."
base=${1:-HEAD}
out=${TMPDIR:-/tmp}/gcx-regression-audit
rm -rf "$out"
mkdir -p "$out/base"
git archive "$base" protocol gamecube/battle | tar -x -C "$out/base"
P="protocol/wire.c protocol/message.c protocol/pkmn_protocol.c protocol/battle_protocol.c"
B="battle_core.c battle_effects.c battle_abilities.c battle_modifiers.c battle_field.c battle_items.c"
build_trace() {  # $1 = tree root, $2 = output
    local srcs=""
    for f in $P; do srcs="$srcs $1/$f"; done
    for f in $B; do [ -f "$1/gamecube/battle/$f" ] && srcs="$srcs $1/gamecube/battle/$f"; done
    cc -std=c11 -O2 -I"$1/protocol" -I"$1/gamecube/battle" $srcs gamecube/battle/battle_trace.c -o "$2"
}
build_trace "$out/base" "$out/trace-base"
build_trace . "$out/trace-head"

EXPECTED_BATTLES=1200
fail=0
printf '%-4s %8s %14s %10s %s\n' ver battles damage_events compared result
for v in $(seq 11 23); do
    for side in base head; do
        if ! "$out/trace-$side" "$v" > "$out/$side-$v.txt"; then
            echo "V$v: $side run failed (exit != 0): $(head -1 "$out/$side-$v.txt")"; fail=1
        fi
    done
    lines=$(grep -c '^f=' "$out/head-$v.txt" || true)
    started=$(grep -c ' init=0 ' "$out/head-$v.txt" || true)
    summary=$(grep '^battles=' "$out/head-$v.txt" || true)
    battles=$(sed -n 's/^battles=\([0-9]*\).*/\1/p' <<<"$summary")
    damage=$(sed -n 's/.*damage_events=\([0-9]*\).*/\1/p' <<<"$summary")
    result=ok
    [ "$lines" = "$EXPECTED_BATTLES" ] && [ "${battles:-0}" = "$EXPECTED_BATTLES" ] || { result="count $lines/${battles:-none}"; fail=1; }
    [ "$started" = "$EXPECTED_BATTLES" ] || { result="$result; refused $((lines - started))"; fail=1; }
    [ "${damage:-0}" -gt 0 ] || { result="$result; no damage"; fail=1; }
    cmp -s "$out/base-$v.txt" "$out/head-$v.txt" || { result="$result; differs from $base"; fail=1; }
    printf 'V%-3s %8s %14s %10s %s\n' "$v" "${battles:-0}" "${damage:-0}" "$lines" "$result"
done

gcc -std=c11 -O1 -g -Wall -Wextra -Werror -Iprotocol -Igamecube/battle -Igamecube/presentation $P \
    $(for f in $B; do echo gamecube/battle/$f; done) gamecube/battle/battle_test.c -o "$out/battle_test"
if ! "$out/battle_test" > "$out/battle_test.txt"; then echo "battle_test: exit != 0"; fail=1; fi
expect() {  # $1 = fixed text of the summary line that must appear
    if grep -qF -- "$1" "$out/battle_test.txt"; then echo "battle_test: $1"; else echo "battle_test: MISSING '$1'"; fail=1; fi
}
expect "v20 life orb: 14 cases, 14 started,"
expect "shell bell (V21): 17 cases, 17 started (0 refused at the start),"
expect "refusals 12 of 12 hold"
expect "rocky helmet (V22): 20 cases, 20 started (0 refused at the start),"
expect "refusals 3 of 3 hold"
expect "hit stat items (V23): 37 cases, 37 started (0 refused at the start),"
expect "refusals 30 of 30 hold, 30 start without their fault"
expect "battle tests passed"
[ "$fail" = 0 ] && echo "regression audit: PASS" || echo "regression audit: FAIL"
exit "$fail"
