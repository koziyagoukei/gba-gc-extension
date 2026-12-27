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
#     V24, V25 and V26 (development build) relabelled corpora, the e7, the e8 and
#     the e8sleep corpus follow the same rules.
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
    # The current battle_trace.c is compiled from inside the tree, so that its
    # #include "battle_core.h" finds that tree's header (a quoted include looks
    # in the source file's own folder first; built from the working tree, the
    # base core would be driven through the new struct layout).
    [ "$1" = . ] || cp gamecube/battle/battle_trace.c "$1/gamecube/battle/battle_trace.c"
    cc -std=c11 -O2 -I"$1/protocol" -I"$1/gamecube/battle" $srcs "$1/gamecube/battle/battle_trace.c" -o "$2"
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

# 1b. V24 (M4-B1d-b): every corpus above relabelled V24 must play exactly as
# V23 on the working tree (only the version field may differ); the e7 corpus
# runs on V24 only (V23 must refuse it), Rotation refuses every battle of it.
echo "== V24 relabelled corpora (= V23 of the working tree) and the e7 corpus"
for feature in "" terrain items17 items18 items19 lifeorb shellbell helmet hitstat; do
    label=v24-${feature:-default}
    set +e
    "$out/trace-head" ${feature:+-feature $feature} 24 > "$out/head-$label.raw" 2>&1; echo $? > "$out/head-$label.rc"
    set -e
    sed 's/^v=24 /v=23 /; s/ version=24 / version=23 /' "$out/head-$label.raw" > "$out/head-$label.txt"
    if [ -n "$feature" ]; then cp "$out/head-$feature-23.txt" "$out/base-$label.txt"; cp "$out/head-$feature-23.rc" "$out/base-$label.rc"
    else cp "$out/head-d23.txt" "$out/base-$label.txt"; cp "$out/head-d23.rc" "$out/base-$label.rc"; fi
    printf 'V24 as V23: '; check "$label" 23 "$feature"
done
set +e
"$out/trace-head" -feature e7 24 > "$out/head-e7.txt" 2>&1; echo $? > "$out/head-e7.rc"
set -e
python3 -I tools/trace_check.py "$out/head-e7.txt" "$out/head-e7.txt" --exit "$(cat "$out/head-e7.rc")" \
    --base-exit "$(cat "$out/head-e7.rc")" --version 24 --feature e7 --refused-format 4 || fail=1
if "$out/trace-head" -feature e7 23 > /dev/null 2>&1; then echo "e7: V23 was not refused"; fail=1; fi

# 1c. V25 (M4-B1g): the order of several switches chosen in one turn. No
# corpus chooses a switch (battle_choose_at never does), so every corpus,
# e7 included, relabelled V25 must play exactly as V24.
echo "== V25 relabelled corpora (= V24 of the working tree)"
for feature in "" terrain items17 items18 items19 lifeorb shellbell helmet hitstat e7; do
    label=v25-${feature:-default}
    set +e
    "$out/trace-head" ${feature:+-feature $feature} 25 > "$out/head-$label.raw" 2>&1; echo $? > "$out/head-$label.rc"
    set -e
    sed 's/^v=25 /v=24 /; s/ version=25 / version=24 /' "$out/head-$label.raw" > "$out/head-$label.txt"
    if [ "$feature" = e7 ]; then cp "$out/head-e7.txt" "$out/base-$label.txt"; cp "$out/head-e7.rc" "$out/base-$label.rc"
    else cp "$out/head-v24-${feature:-default}.raw" "$out/base-$label.txt"; cp "$out/head-v24-${feature:-default}.rc" "$out/base-$label.rc"; fi
    python3 -I tools/trace_check.py "$out/head-$label.txt" "$out/base-$label.txt" --exit "$(cat "$out/head-$label.rc")" \
        --base-exit "$(cat "$out/base-$label.rc")" --version 24 ${feature:+--feature "$feature"} \
        $([ "$feature" = e7 ] && echo --refused-format 4) || fail=1
done

# The same two versions against BASE's own V24 and V25 (M4-B1j).
echo "== V24 and V25 of BASE"
for v in 24 25; do
    if ! "$out/trace-base" "$v" 1 > /dev/null 2>&1; then echo "BASE has no V$v: not compared"; continue; fi
    for feature in "" terrain items17 items18 items19 lifeorb shellbell helmet hitstat e7; do
        label=b$v-${feature:-default}
        run "$label" ${feature:+-feature $feature} "$v"
        python3 -I tools/trace_check.py "$out/head-$label.txt" "$out/base-$label.txt" --exit "$(cat "$out/head-$label.rc")" \
            --base-exit "$(cat "$out/base-$label.rc")" --version "$v" ${feature:+--feature "$feature"} \
            $([ "$feature" = e7 ] && echo --refused-format 4) || fail=1
    done
done

# 1d. V26 (M4-B1i, in development): the build above is an ordinary one and must
# refuse it; a development build plays every corpus relabelled V26 exactly as
# V25. The e8 corpus (recovery moves beside the HP items) starts in Single and
# Double, is refused in Triple and Rotation, and plays the same twice.
echo "== V26: refused by an ordinary build; development build: relabelled corpora (= V25) and the e8 corpus"
if "$out/trace-head" 26 1 > /dev/null 2>&1 || "$out/trace-head" -feature e8 26 1 > /dev/null 2>&1; then
    echo "V26 was not refused by an ordinary build"; fail=1
else echo "ordinary build: V26 refused"; fi
cc -std=c11 -O2 -DBATTLE_DEVELOPMENT -Iprotocol -Igamecube/battle $P $(for f in $B; do echo gamecube/battle/$f; done) \
    gamecube/battle/battle_trace.c -o "$out/trace-dev"
for feature in "" terrain items17 items18 items19 lifeorb shellbell helmet hitstat e7; do
    label=v26-${feature:-default}
    set +e
    "$out/trace-dev" ${feature:+-feature $feature} 26 > "$out/head-$label.raw" 2>&1; echo $? > "$out/head-$label.rc"
    set -e
    sed 's/^v=26 /v=25 /; s/ version=26 / version=25 /' "$out/head-$label.raw" > "$out/head-$label.txt"
    cp "$out/head-v25-${feature:-default}.raw" "$out/base-$label.txt"; cp "$out/head-v25-${feature:-default}.rc" "$out/base-$label.rc"
    printf 'V26 as V25: '
    python3 -I tools/trace_check.py "$out/head-$label.txt" "$out/base-$label.txt" --exit "$(cat "$out/head-$label.rc")" \
        --base-exit "$(cat "$out/base-$label.rc")" --version 25 ${feature:+--feature "$feature"} \
        $([ "$feature" = e7 ] && echo --refused-format 4) || fail=1
done
set +e
"$out/trace-dev" -feature e8 26 > "$out/head-e8.txt" 2>&1; echo $? > "$out/head-e8.rc"
"$out/trace-dev" -feature e8 26 > "$out/base-e8.txt" 2>&1; echo $? > "$out/base-e8.rc"
set -e
python3 -I tools/trace_check.py "$out/head-e8.txt" "$out/base-e8.txt" --exit "$(cat "$out/head-e8.rc")" \
    --base-exit "$(cat "$out/base-e8.rc")" --version 26 --feature e8 --refused-format 3,4 || fail=1
if "$out/trace-dev" -feature e8 25 > /dev/null 2>&1; then echo "e8: V25 was not refused"; fail=1; fi
# M4-B1j: Rest and Sleep Talk beside the action limits (e8sleep); and the first
# half's corpus against BASE, if BASE can play it.
set +e
"$out/trace-dev" -feature e8sleep 26 > "$out/head-e8s.txt" 2>&1; echo $? > "$out/head-e8s.rc"
"$out/trace-dev" -feature e8sleep 26 > "$out/base-e8s.txt" 2>&1; echo $? > "$out/base-e8s.rc"
set -e
python3 -I tools/trace_check.py "$out/head-e8s.txt" "$out/base-e8s.txt" --exit "$(cat "$out/head-e8s.rc")" \
    --base-exit "$(cat "$out/base-e8s.rc")" --version 26 --feature e8sleep --refused-format 3,4 || fail=1
if "$out/trace-dev" -feature e8sleep 25 > /dev/null 2>&1; then echo "e8sleep: V25 was not refused"; fail=1; fi
if grep -q 'case BEFF_SEED:' "$out/base/protocol/battle_protocol.c"; then
    cc -std=c11 -O2 -DBATTLE_DEVELOPMENT -I"$out/base/protocol" -I"$out/base/gamecube/battle" \
        $(for f in $P; do echo "$out/base/$f"; done) $(for f in $B; do echo "$out/base/gamecube/battle/$f"; done) \
        "$out/base/gamecube/battle/battle_trace.c" -o "$out/trace-dev-base"
    set +e
    "$out/trace-dev-base" -feature e8 26 > "$out/base-e8b.txt" 2>&1; echo $? > "$out/base-e8b.rc"
    set -e
    printf 'first half as BASE: '
    python3 -I tools/trace_check.py "$out/head-e8.txt" "$out/base-e8b.txt" --exit "$(cat "$out/head-e8.rc")" \
        --base-exit "$(cat "$out/base-e8b.rc")" --version 26 --feature e8 --refused-format 3,4 || fail=1
else echo "BASE has no recovery move: its V26 corpus is not compared"; fi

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
expect "switch order: 3888 turns compared, 1645 ordered differently from V24"
expect "switch order (V25): 24744 checks, 0 failed"
expect "battle tests passed"
# 2b. the V24 action-limit suite (tools/e7-tests.sh): every case starts and passes, every refusal holds
if tools/e7-tests.sh > "$out/e7.txt" 2>&1; then tail -1 "$out/e7.txt"
else tail -3 "$out/e7.txt"; echo "e7 tests: FAIL"; fail=1; fi
if ! grep -qF "121 cases, 121 started" "$out/e7.txt" || ! grep -qF "28 refusals, 28 held" "$out/e7.txt"; then
    echo "e7 tests: MISSING '121 cases, 121 started' / '28 refusals, 28 held'"; fail=1
fi
if E7_VERSION=25 tools/e7-tests.sh > "$out/e7-25.txt" 2>&1 && grep -qF "121 cases, 121 started" "$out/e7-25.txt" &&
   grep -qF "28 refusals, 28 held" "$out/e7-25.txt"; then echo "at V25: $(tail -1 "$out/e7-25.txt")"
else tail -3 "$out/e7-25.txt"; echo "e7 tests at V25: FAIL"; fail=1; fi
if E7_VERSION=26 tools/e7-tests.sh > "$out/e7-26.txt" 2>&1 && grep -qF "121 cases, 121 started" "$out/e7-26.txt" &&
   grep -qF "28 refusals, 28 held" "$out/e7-26.txt"; then echo "at V26 (development build): $(tail -1 "$out/e7-26.txt")"
else tail -3 "$out/e7-26.txt"; echo "e7 tests at V26: FAIL"; fail=1; fi
# 3. the checkers themselves: each must refuse a damaged run (tools/audit-selftest.sh)
if tools/audit-selftest.sh > "$out/selftest.txt" 2>&1; then tail -1 "$out/selftest.txt"
else cat "$out/selftest.txt"; echo "audit self-test: FAIL"; fail=1; fi
[ "$fail" = 0 ] && echo "regression audit: PASS" || echo "regression audit: FAIL"
exit "$fail"
