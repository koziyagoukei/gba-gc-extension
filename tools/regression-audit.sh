#!/bin/bash
# Regression gate for the native checks whose result used to be read by eye
# (docs/strict-coverage/README.md, section 2). It fails, instead of passing,
# when a run compares nothing:
#
#  1. battle_trace: the current battle_trace.c is built against the core of
#     BASE and of the working tree. The default corpus runs for V11..V23 and
#     each feature corpus (terrain V16, items V17-V19, Life Orb V20, Shell Bell
#     V21, Rocky Helmet V22, hit stat items V23) from the version that brought
#     it to V23; a feature is never forced into an older version (the tool must
#     refuse it). tools/trace_check.py checks every run: exit code, planned,
#     started and completed battles, the compared count, the feature's events
#     (in total and per format), missing, duplicated or foreign lines, an
#     early stop, the request version, and byte equality with BASE.
#  2. battle_test: the default suite must exit 0 and print each item suite's
#     summary with the case and refusal counts below (a suite that runs fewer
#     cases, or none, fails here even if it reports 0 failures).
#  3. tools/audit-selftest.sh: the checkers must refuse runs damaged on
#     purpose (0 battles, short, cut, duplicated, a request byte, a lost
#     battle log, a changed line, a feature that never acts, ...).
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

fail=0
run() {  # $1 = label, $2.. = trace arguments; writes $out/{base,head}-$1.txt and their exit codes
    local label=$1; shift
    set +e
    "$out/trace-base" "$@" > "$out/base-$label.txt" 2>&1; echo $? > "$out/base-$label.rc"
    "$out/trace-head" "$@" > "$out/head-$label.txt" 2>&1; echo $? > "$out/head-$label.rc"
    set -e
}
check() {  # $1 = label, $2 = version, $3 = feature ("" for the default corpus)
    python3 -I tools/trace_check.py "$out/head-$1.txt" "$out/base-$1.txt" --exit "$(cat "$out/head-$1.rc")" \
        --base-exit "$(cat "$out/base-$1.rc")" --version "$2" ${3:+--feature "$3"} || fail=1
}
echo "== default corpus (V11..V23)"
for v in $(seq 11 23); do run "d$v" "$v"; check "d$v" "$v" ""; done
echo "== feature corpora (each from the version that brought it, never before)"
for spec in terrain:16 items17:17 items18:18 items19:19 lifeorb:20 shellbell:21 helmet:22 hitstat:23; do
    feature=${spec%%:*}; since=${spec##*:}
    for v in $(seq "$since" 23); do run "$feature-$v" -feature "$feature" "$v"; check "$feature-$v" "$v" "$feature"; done
    # the tool must refuse the version before the feature
    if "$out/trace-head" -feature "$feature" $((since - 1)) > /dev/null 2>&1; then
        echo "$feature: V$((since - 1)) was not refused"; fail=1
    fi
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
# 3. the checkers themselves: each must refuse a damaged run (tools/audit-selftest.sh)
if tools/audit-selftest.sh > "$out/selftest.txt" 2>&1; then tail -1 "$out/selftest.txt"
else cat "$out/selftest.txt"; echo "audit self-test: FAIL"; fail=1; fi
[ "$fail" = 0 ] && echo "regression audit: PASS" || echo "regression audit: FAIL"
exit "$fail"
