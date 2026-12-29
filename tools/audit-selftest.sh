#!/bin/bash
# Self-tests of the verification tools (M4-B1d-0a): each check must refuse a
# run that compares nothing or the wrong thing. Every case below damages a
# good run on purpose and expects the checker to FAIL; the good runs must
# PASS. A checker that passes a damaged run fails this script.
#
#   tools/audit-selftest.sh
#
# Covered: battle_trace output (trace_check.py): 0 battles, a short count, an
# early stop, a duplicated line, a line of another version, a result that
# differs, a feature that never acts, a non-zero exit. Dolphin logs
# (battle-replay, dolphin_verify.py; synthetic logs from battle-logsim): an
# invalid request byte (CRC), a request of the wrong length, a missing chunk,
# one battle missing, a battle logged twice, a changed event line, a log whose
# events were lost (0 compared), a refused start without -expect-refusal, the
# wrong expected refusal, a multi-battle log without -all, an expected value
# that differs; the E1 keys (M4-B1d-0d): an ability stage that differs, is
# extra or comes in another turn, a converted move or ability block that
# differs, a hit outside the rolls or of another effectiveness, an expected
# no-effect or ability damage that the log lacks, an unannounced unsupported
# entry, a core refusal of another kind or none. Frontier coverage logs (frontier_coverage_check.py): a missing
# chunk, a duplicated chunk, a short chunk, a total that differs, a missing
# set line. The E7 references (M4-B1e): a Frontier test source with a
# Test_MgbaPrintf conversion the runner lacks or PARAMETRIZE_LABEL in a battle
# test (frontier_test_lint.py); a reference log with no E7LREF line, no or a
# wrong turns= count, an empty field, a line twice, fewer or more lines than
# planned, a limit that never shows, no PP change, or a runner FAIL/INVALID
# (e7_lab_expected.py). The E8 cases (M4-B1h): a group that is not run, a case
# that plays no turn or compares less than planned, a refusal that writes
# nothing, a case that passes without the feature (e8-tests.sh). The E8 native
# check (M4-B1i): a state, a turn count, a request or a plan that differs, a
# state line missing or twice, no case at all (battle_e8native.c). ROM
# comparison (rom_compare.py): a byte outside the build stamp, two stamps or
# none, a stamp elsewhere than its symbol, another length. The E8 Labs
# (M4-B1k): a value that differs from Expansion's, calls Expansion did not make,
# HP events that drift from the battle, a reference with a line lost or twice.
set -uo pipefail
cd "$(dirname "$0")/.."
out=${TMPDIR:-/tmp}/gcx-audit-selftest
rm -rf "$out"
mkdir -p "$out"
P="protocol/wire.c protocol/message.c protocol/pkmn_protocol.c protocol/battle_protocol.c"
B="gamecube/battle/battle_core.c gamecube/battle/battle_effects.c gamecube/battle/battle_abilities.c
   gamecube/battle/battle_modifiers.c gamecube/battle/battle_field.c gamecube/battle/battle_items.c"
for t in trace replay logsim; do
    cc -std=c11 -O2 -Wall -Wextra -Werror -Iprotocol -Igamecube/battle $P $B "gamecube/battle/battle_$t.c" \
        -o "$out/$t" || { echo "build of battle_$t failed"; exit 1; }
done
passed=0 failed=0
ok() {  # $1 = name, $2 = expected (pass|fail), $3.. = command
    local name=$1 want=$2; shift 2
    "$@" > "$out/last.txt" 2>&1
    local rc=$? got=pass
    [ $rc -ne 0 ] && got=fail
    if [ "$got" = "$want" ]; then
        passed=$((passed + 1)); printf '  ok    %-52s (%s as expected)\n' "$name" "$want"
    else
        failed=$((failed + 1)); printf '  WRONG %-52s expected %s, got %s (rc=%d)\n' "$name" "$want" "$got" $rc
        sed 's/^/        /' "$out/last.txt" | head -8
    fi
}
tc() {  # trace_check on head file $1 against the good base, feature $2 ("" = default), version $3, exit $4
    python3 -I tools/trace_check.py "$1" "$out/base-$2.txt" --exit "${4:-0}" --base-exit 0 --version "$3" \
        ${2:+--feature "$2"} --seeds 30
}

echo "== battle_trace output (trace_check.py)"
"$out/trace" 23 30 > "$out/base-.txt"
"$out/trace" -feature hitstat 23 30 > "$out/base-hitstat.txt"
ok "default corpus V23, unchanged"            pass tc "$out/base-.txt" "" 23
ok "feature corpus hitstat V23, unchanged"     pass tc "$out/base-hitstat.txt" hitstat 23
"$out/trace" 23 0 > "$out/zero.txt"
ok "0 battles run"                             fail tc "$out/zero.txt" "" 23
grep -v '^f=2 s=7 ' "$out/base-.txt" > "$out/short.txt"
ok "one battle line missing (short count)"     fail tc "$out/short.txt" "" 23
grep -v '^battles=' "$out/base-.txt" > "$out/early.txt"
ok "no summary (stopped early)"                fail tc "$out/early.txt" "" 23
head -60 "$out/base-.txt" > "$out/cut.txt"
ok "cut after 60 lines"                        fail tc "$out/cut.txt" "" 23
{ head -1 "$out/base-.txt"; cat "$out/base-.txt"; } > "$out/dup.txt"
ok "a battle line twice"                       fail tc "$out/dup.txt" "" 23
sed '5s/^v=23 /v=22 /' "$out/base-hitstat.txt" > "$out/ver.txt"
ok "a line of another request version"         fail tc "$out/ver.txt" hitstat 23
sed -E '9s/events=[0-9a-f]+/events=deadbeef/' "$out/base-.txt" > "$out/diff.txt"
ok "one battle's events differ"                fail tc "$out/diff.txt" "" 23
sed -E 's/feat=[0-9]+/feat=0/; s/feature_events=[0-9]+/feature_events=0/' "$out/base-hitstat.txt" > "$out/nofeat.txt"
ok "feature never acts (and base never acts)"  fail tc "$out/nofeat.txt" hitstat 23
sed -E '/^v=23 f=3 /s/feat=[0-9]+/feat=0/' "$out/base-hitstat.txt" > "$out/nofeat3.txt"
ok "feature never acts in one format"          fail tc "$out/nofeat3.txt" hitstat 23
ok "exit code 1"                               fail tc "$out/base-.txt" "" 23 1
ok "feature forced into V22 is refused"        fail "$out/trace" -feature hitstat 22 30
# M4-B1d-b: the e7 corpus (V24), whose Rotation battles must all be refused
"$out/trace" -feature e7 24 30 > "$out/base-e7.txt"
tc7() { python3 -I tools/trace_check.py "$1" "$out/base-e7.txt" --exit 0 --base-exit 0 --version 24 --feature e7 \
            --seeds 30 ${2:+--refused-format "$2"}; }
ok "e7 corpus V24, Rotation refused"           pass tc7 "$out/base-e7.txt" 4
ok "e7 corpus without --refused-format"        fail tc7 "$out/base-e7.txt"
sed -E '/^v=24 f=4 s=3 /s/init=[0-9]+/init=0/; /^v=24 f=4 s=3 /s/outcome=0/outcome=1/' "$out/base-e7.txt" > "$out/rot.txt"
ok "e7: one Rotation battle starts"            fail tc7 "$out/rot.txt" 4
sed -E '/^v=24 f=2 s=5 /s/init=0/init=13/' "$out/base-e7.txt" > "$out/dbl.txt"
ok "e7: a Double battle refused"               fail tc7 "$out/dbl.txt" 4
sed -E '/^v=24 f=1 /s/feat=[0-9]+/feat=0/' "$out/base-e7.txt" > "$out/e7nofeat.txt"
ok "e7: limits never act in Singles"           fail tc7 "$out/e7nofeat.txt" 4
ok "e7 forced into V23 is refused"             fail "$out/trace" -feature e7 23 30

echo "== Dolphin logs (battle-replay, dolphin_verify.py)"
"$out/logsim" 23 hitstat 1:3 2:4 3:5 4:6 > "$out/good.log" 2> /dev/null
"$out/logsim" 23 - 1:9:refuse > "$out/refused.log" 2> /dev/null
"$out/logsim" 23 hitstat 2:4 > "$out/one.log" 2> /dev/null
dv() { python3 -I tools/dolphin_verify.py --replay "$out/replay" "$@"; }
ok "4 synthetic battles, all formats"          pass dv "$out/good.log" --battles 4
ok "battle-replay -all on them"                pass "$out/replay" "$out/good.log" -all
ok "battle-replay on one battle"               pass "$out/replay" "$out/one.log"
ok "a log of 4 battles without -all/-battle"   fail "$out/replay" "$out/good.log"
ok "-battle 5 of 4"                            fail "$out/replay" "$out/good.log" -battle 5
# a request byte changed (the CRC no longer holds); the first PH9 line of battle 2
awk '/PH9 REQ 0040/ && !done { n++; if (n == 2) { sub(/REQ 0040 ../, "REQ 0040 ff"); done = 1 } } { print }' \
    "$out/good.log" > "$out/badbyte.log"
ok "a request byte changed: dolphin_verify"    fail dv "$out/badbyte.log" --battles 4
ok "a request byte changed: battle-replay"     fail "$out/replay" "$out/badbyte.log" -all
sed -E '0,/request=[0-9]+/s/request=([0-9]+)/request=1/' "$out/good.log" > "$out/badlen.log"
ok "MODE announces another length"             fail dv "$out/badlen.log" --battles 4
awk '/PH9 REQ 0020/ && !done { done = 1; next } { print }' "$out/good.log" > "$out/gap.log"
ok "a request chunk missing"                   fail "$out/replay" "$out/gap.log" -battle 1
awk '/PH3 MODE/ { n++ } n != 3 { print }' "$out/good.log" > "$out/missing.log"
ok "one battle missing (3 of 4)"               fail dv "$out/missing.log" --battles 4
cat "$out/good.log" "$out/one.log" > "$out/twice.log"
ok "a battle logged twice"                     fail dv "$out/twice.log" --battles 5
awk '/PH3 EVENT turn=1 kind=2 / && !done { sub(/amount=[0-9]+/, "amount=999"); done = 1 } { print }' \
    "$out/good.log" > "$out/event.log"
ok "one event line changed"                    fail dv "$out/event.log" --battles 4
grep -v 'PH3 EVENT\|PH8 STATE' "$out/one.log" > "$out/noevents.log"
ok "every event line lost (0 compared)"        fail "$out/replay" "$out/noevents.log"
ok "  ... dolphin_verify"                      fail dv "$out/noevents.log" --battles 1
ok "refused start, plain replay"               fail "$out/replay" "$out/refused.log"
ok "refused start, expected reason"            pass "$out/replay" "$out/refused.log" -expect-refusal BI_UNSUPPORTED_ABILITY
ok "refused start, another expected reason"    fail "$out/replay" "$out/refused.log" -expect-refusal BI_UNSUPPORTED_MOVE
ok "a battle that starts, expected refusal"    fail "$out/replay" "$out/one.log" -expect-refusal BI_UNSUPPORTED_ABILITY
ok "a refused battle among good ones"          fail dv "$out/good.log" "$out/refused.log" --battles 5
ok "an empty log"                              fail "$out/replay" /dev/null
dv "$out/good.log" --dump-observed "$out/observed.json" > /dev/null
ok "expected values (as observed)"             pass dv "$out/good.log" --expected "$out/observed.json"
python3 - "$out/observed.json" "$out/wrong.json" <<'EOF'
import json, sys
d = json.load(open(sys.argv[1]))
d['battles']['L4']['uses'][0]['stages'][0][1] += 1      # one stage the log did not reach
json.dump(d, open(sys.argv[2], 'w'))
EOF
ok "an expected stage that differs"            fail dv "$out/good.log" --expected "$out/wrong.json"
python3 - "$out/observed.json" "$out/extra.json" <<'EOF'
import json, sys
d = json.load(open(sys.argv[1]))
d['battles']['L7'] = dict(d['battles']['L3'])               # a Lab the log does not hold
json.dump(d, open(sys.argv[2], 'w'))
EOF
ok "an expected Lab missing from the log"      fail dv "$out/good.log" --expected "$out/extra.json"
python3 - "$out/observed.json" "$out/gba.json" <<'EOF'
import json, sys
d = json.load(open(sys.argv[1]))
d['refused_on_gba']['L5'] = d['battles'].pop('L5')          # refused on the GBA, yet a request came
json.dump(d, open(sys.argv[2], 'w'))
EOF
ok "a GBA refusal that sent a request"         fail dv "$out/good.log" --expected "$out/gba.json"

echo "== E1 checks of Dolphin logs (M4-B1d-0d: dolphin_verify.py, battle-replay -entries)"
# Seeds 14 and 25 have an ability that raises a stage (two battles), seed 5
# an entry announced as not simulated at the start.
"$out/logsim" 23 - 1:14 1:25 1:5 > "$out/e1.log" 2> /dev/null
dv "$out/e1.log" --dump-observed-e1 "$out/e1.json" > /dev/null
ok "E1 expected values (as observed)"          pass dv "$out/e1.log" --expected "$out/e1.json"
e1wrong() {  # $1 = name of the damaged copy, $2 = a Python statement on d (the observed expectations)
    python3 - "$out/e1.json" "$out/$1" "$2" <<'EOF'
import json, sys
d = json.load(open(sys.argv[1]))
b = d['battles']
exec(sys.argv[3])
json.dump(d, open(sys.argv[2], 'w'))
EOF
}
e1wrong e1-stage.json "b['L14']['ability_stages'][0]['stage'] += 1"
ok "E1: an ability stage that differs"         fail dv "$out/e1.log" --expected "$out/e1-stage.json"
e1wrong e1-nostage.json "b['L25']['ability_stages'] = []"
ok "E1: an ability stage the log has extra"    fail dv "$out/e1.log" --expected "$out/e1-nostage.json"
e1wrong e1-turn.json "b['L25']['ability_stages'][0]['turn'] += 1"
ok "E1: an ability stage in another turn"      fail dv "$out/e1.log" --expected "$out/e1-turn.json"
e1wrong e1-power.json "m = b['L14']['entries'][0]['moves']; k = sorted(m)[0]; m[k][2] += 1"
ok "E1: a move power that differs"             fail dv "$out/e1.log" --expected "$out/e1-power.json"
e1wrong e1-ability.json "b['L5']['entries'][0]['ability'][1] ^= 1"
ok "E1: an ability class that differs"         fail dv "$out/e1.log" --expected "$out/e1-ability.json"
e1wrong e1-dmg.json "b['L14']['hits'][0]['damage'] = [b['L14']['hits'][0]['damage'][0] + 1]"
ok "E1: a first hit outside the rolls"         fail dv "$out/e1.log" --expected "$out/e1-dmg.json"
e1wrong e1-eff.json "b['L14']['hits'][0]['eff'] += 1"
ok "E1: an effectiveness that differs"         fail dv "$out/e1.log" --expected "$out/e1-eff.json"
e1wrong e1-noeff.json "h = b['L14']['hits'][0]; b['L14']['no_effect'] = [{'user': h['user'], 'move': h['move']}]"
ok "E1: no effect expected, the move hit"      fail dv "$out/e1.log" --expected "$out/e1-noeff.json"
e1wrong e1-abdmg.json "b['L14']['ability_damage'] = [{'holder': [1, 0], 'target': [0, 0], 'ability': 24, 'amount': 25}]"
ok "E1: ability damage that never came"        fail dv "$out/e1.log" --expected "$out/e1-abdmg.json"
e1wrong e1-unsup.json "b['L5']['unsupported_at_start'] = []"
ok "E1: an unannounced unsupported entry"      fail dv "$out/e1.log" --expected "$out/e1-unsup.json"
dv "$out/refused.log" --dump-observed-e1 "$out/e1r.json" > /dev/null
python3 - "$out/e1r.json" <<'EOF'
import json, sys
d = json.load(open(sys.argv[1]))
for b in d['battles'].values():
    b['expect_refusal'] = 'BI_UNSUPPORTED_ABILITY'
json.dump(d, open(sys.argv[1], 'w'))
EOF
ok "E1: the expected refusal by the core"      pass dv "$out/refused.log" --expected "$out/e1r.json"
sed 's/BI_UNSUPPORTED_ABILITY/BI_UNSUPPORTED_MOVE/' "$out/e1r.json" > "$out/e1r-move.json"
ok "E1: another refusal than expected"         fail dv "$out/refused.log" --expected "$out/e1r-move.json"
python3 - "$out/e1.json" "$out/e1-refuse.json" <<'EOF'
import json, sys
d = json.load(open(sys.argv[1]))
d['battles']['L14']['expect_refusal'] = 'BI_UNSUPPORTED_ABILITY'
json.dump(d, open(sys.argv[2], 'w'))
EOF
ok "E1: a refusal expected, the battle ran"    fail dv "$out/e1.log" --expected "$out/e1-refuse.json"

echo "== E7 checks of Dolphin logs (M4-B1d-c: PH8 LIMITS, dolphin_verify.py E7 keys)"
"$out/logsim" 24 e7 1:3 1:4 > "$out/e7.log" 2> /dev/null
dv "$out/e7.log" --dump-observed "$out/e7base.json" > /dev/null
e7exp() {  # $1 = name, $2 = a Python statement on b (the battles) and lim (each battle's PH8 LIMITS lines)
    python3 - "$out/e7.log" "$out/e7base.json" "$out/$1" "$2" <<'EOF2'
import json, re, sys
lim = {}
cur = None
for line in open(sys.argv[1]):
    m = re.search(r'PH3 REQUEST .*battle=([0-9a-f]+)', line)
    if m:
        cur = 'L%d' % (int(m.group(1), 16) - 0x4C414200)
    m = re.search(r'PH8 LIMITS turn=(\d+) side=(\d) pos=(\d) entry=(\d+) legal=([0-9a-f]+) struggle=(\d) .*pp=([\d,]+)', line)
    if m and cur:
        lim.setdefault(cur, []).append({'turn': int(m.group(1)), 'side': int(m.group(2)), 'pos': int(m.group(3)),
                                        'entry': int(m.group(4)), 'legal': int(m.group(5), 16),
                                        'struggle': int(m.group(6)), 'pp': [int(x) for x in m.group(7).split(',')]})
d = json.load(open(sys.argv[2]))
b = d['battles']
for k in b:
    b[k]['limits'] = lim.get(k, [])
exec(sys.argv[4])
json.dump(d, open(sys.argv[3], 'w'))
EOF2
}
e7exp e7.json "pass"
ok "E7: PH8 LIMITS logged for V24"             pass test -s "$out/e7.json" -a "$(grep -c 'PH8 LIMITS' "$out/e7.log")" -gt 0
ok "E7 limits as logged"                       pass dv "$out/e7.log" --expected "$out/e7.json"
e7exp e7-legal.json "b['L3']['limits'][0]['legal'] ^= 1"
ok "E7: a selectable mask that differs"        fail dv "$out/e7.log" --expected "$out/e7-legal.json"
e7exp e7-pp.json "b['L3']['limits'][0]['pp'][0] += 1"
ok "E7: a PP that differs"                     fail dv "$out/e7.log" --expected "$out/e7-pp.json"
e7exp e7-turn.json "b['L4']['limits'].append(dict(b['L4']['limits'][0], turn=999))"
ok "E7: a turn with no PH8 LIMITS"             fail dv "$out/e7.log" --expected "$out/e7-turn.json"
e7exp e7-must.json "b['L3']['must_see'] = [{'kind': 'EV_MOVE_BLOCKED', 'turn': 999}]"
ok "E7: an event that never came"              fail dv "$out/e7.log" --expected "$out/e7-must.json"
e7exp e7-mustnot.json "b['L3']['must_not_see'] = [{'kind': 'EV_MOVE_USED'}]"
ok "E7: an event that must not come"           fail dv "$out/e7.log" --expected "$out/e7-mustnot.json"
e7exp e7-used.json "b['L3']['moves_used'] = [{'turn': 1, 'user': [0, 0], 'move': 9999}]"
ok "E7: another move ran"                      fail dv "$out/e7.log" --expected "$out/e7-used.json"
"$out/logsim" 23 hitstat 2:4 > "$out/v23.log" 2> /dev/null
ok "V23 logs hold no PH8 LIMITS"               pass test "$(grep -c 'PH8 LIMITS' "$out/v23.log")" = 0
sed 's/PH8 LIMITS turn=1 side=0 pos=0 entry=0 legal=[0-9a-f]*/PH8 LIMITS turn=1 side=0 pos=0 entry=0 legal=0/' \
    "$out/e7.log" > "$out/e7-badlog.log"
ok "E7: a PH8 LIMITS line GC Native does not make" fail dv "$out/e7-badlog.log" --battles 2

echo "== the order on the field (M4-B1g: dolphin_verify.py field_order)"
order() {  # $1 = output, $2 = a Python statement on o, L3's observed order
    python3 -I -B - "$out/e7.log" "$out/e7base.json" "$out/$1" "$2" <<'EOF2'
import json, sys
sys.path.insert(0, 'tools')
import dolphin_verify as v
kinds = v.event_kinds(v.CORE_H)
o = v.field_order(v.split(sys.argv[1])[0][0], kinds)
assert len(o) >= 2 and any(' send ' in x for x in o), o
exec(sys.argv[4])
d = json.load(open(sys.argv[2]))
d['battles']['L3']['field_order'] = o
json.dump(d, open(sys.argv[3], 'w'))
EOF2
}
order o.json "pass"
ok "order as logged"                           pass dv "$out/e7.log" --expected "$out/o.json"
order o-any.json "k = [i for i, x in enumerate(o) if ' send ' in x][0]; o[k] = o[k].rsplit('#', 1)[0] + '#?'"
ok "order: any roster number (#?)"             pass dv "$out/e7.log" --expected "$out/o-any.json"
order o-swap.json "k = [i for i in range(len(o) - 1) if o[i] != o[i + 1]][0]; o[k], o[k + 1] = o[k + 1], o[k]"
ok "order: two entries the other way round"    fail dv "$out/e7.log" --expected "$out/o-swap.json"
order o-short.json "o.pop()"
ok "order: an event more than expected"        fail dv "$out/e7.log" --expected "$out/o-short.json"
order o-long.json "o.append('T99 withdraw 0:0')"
ok "order: an event that never came"           fail dv "$out/e7.log" --expected "$out/o-long.json"

echo "== E7 reference hardening (M4-B1e: no turn, no limit, no comparison must not pass)"
lint() { python3 -I tools/frontier_test_lint.py . "$@"; }
L=tools/testdata/frontier-lint
ok "lint: a clean test source"                 pass lint "$L/good.c"
ok "lint: a %x / %u conversion"                fail lint "$L/bad-printf.c"
ok "lint: PARAMETRIZE_LABEL in a battle test"  fail lint "$L/bad-label.c"
R=tools/testdata/e7-lab-reference.txt
e7ref() { python3 -I tools/e7_lab_expected.py "$1" "$out/e7ref.json"; }
ok "E7 reference log builds the committed JSON" pass e7ref "$R"
ok "  ... byte for byte"                       pass cmp "$out/e7ref.json" docs/verification/e7-lab-expected.json
grep -v 'E7LREF ' "$R" > "$out/ref-none.log"
ok "E7 reference: no E7LREF line (0 compared)" fail e7ref "$out/ref-none.log"
sed -E 's/ turns=[0-9]+//' "$R" > "$out/ref-noturns.log"
ok "E7 reference: no turns= field"             fail e7ref "$out/ref-noturns.log"
sed -E '/E7LREF lab=254 n=3 /s/turns=3/turns=0/' "$R" > "$out/ref-0turn.log"
ok "E7 reference: a case that played no turn"  fail e7ref "$out/ref-0turn.log"
sed -E '/E7LREF lab=250 n=1 side=0 /s/sel=[0-9]+/sel=/' "$R" > "$out/ref-blank.log"
ok "E7 reference: an empty field (%x)"         fail e7ref "$out/ref-blank.log"
{ cat "$R"; grep -m1 'E7LREF lab=255 n=2 side=1 ' "$R"; } > "$out/ref-dup.log"
ok "E7 reference: a line twice"                fail e7ref "$out/ref-dup.log"
grep -v 'E7LREF lab=257 n=3 side=1 ' "$R" > "$out/ref-short.log"
ok "E7 reference: a line fewer than planned"   fail e7ref "$out/ref-short.log"
{ cat "$R"; grep -m1 'E7LREF lab=257 n=3 side=1 ' "$R" | sed 's/ n=3 / n=4 /; s/turns=3/turns=4/'; } > "$out/ref-extra.log"
ok "E7 reference: a turn past the plan"        fail e7ref "$out/ref-extra.log"
sed -E '/E7LREF lab=254 /s/taunt=[0-9]+/taunt=0/' "$R" > "$out/ref-notaunt.log"
ok "E7 reference: Taunt never shows (L254)"    fail e7ref "$out/ref-notaunt.log"
sed -E '/E7LREF lab=256 /s#dis=[0-9]+/#dis=0/#' "$R" > "$out/ref-nodis.log"
ok "E7 reference: Disable never shows (L256)"  fail e7ref "$out/ref-nodis.log"
sed -E '/E7LREF lab=267 /s/party=[0-9]+/party=0/' "$R" > "$out/ref-noswitch.log"
ok "E7 reference: no switch (L267)"            fail e7ref "$out/ref-noswitch.log"
sed -E '/E7LREF lab=252 /s/pp=[0-9,]+/pp=34,40,0,0/' "$R" > "$out/ref-nopp.log"
ok "E7 reference: no PP ever changes (L252)"   fail e7ref "$out/ref-nopp.log"
{ cat "$R"; printf '[3] GC E7 Lab reference: the Single Labs\x27 command screens turn by turn: \e[31mFAIL\e[0m\n'; } \
    > "$out/ref-fail.log"
ok "E7 reference: the runner says FAIL"        fail e7ref "$out/ref-fail.log"
{ cat "$R"; echo '[3] GC E7 Lab reference: the first hit of each damage Lab at every roll: INVALID'; } \
    > "$out/ref-invalid.log"
ok "E7 reference: the runner says INVALID"     fail e7ref "$out/ref-invalid.log"

echo "== Frontier coverage logs (frontier_coverage_check.py)"
python3 - "$out" <<'EOF'
import sys
out = sys.argv[1]
good = []
for c in range(17):
    good.append('COVER23 chunk=%d sets=120 v22=118/70/70/8 v23=118/70/70/8 holders=0' % c)
for s in range(2040):
    good.append('SBDB set=%d sp=1' % s)
open(out + '/cov-good.log', 'w').write('\n'.join(good) + '\n')
def write(name, lines): open(out + '/' + name, 'w').write('\n'.join(lines) + '\n')
write('cov-missing.log', [l for l in good if not l.startswith('COVER23 chunk=16 ')])
write('cov-dup.log', good + [good[3]])
write('cov-short.log', [l.replace('sets=120', 'sets=119') if l.startswith('COVER23 chunk=5 ') else l for l in good])
write('cov-set.log', [l for l in good if l != 'SBDB set=777 sp=1'])
EOF
fc() { python3 -I tools/frontier_coverage_check.py "$@"; }
T="--require COVER23 --expect COVER23:v23=2006/1190/1190/136"
ok "17 chunks, 2,040 sets"                     pass fc "$out/cov-good.log" $T
ok "chunk 16 missing"                          fail fc "$out/cov-missing.log" --require COVER23
ok "chunk 3 twice"                             fail fc "$out/cov-dup.log" --require COVER23
ok "chunk 5 short of a set"                    fail fc "$out/cov-short.log" --require COVER23
ok "set 777 missing"                           fail fc "$out/cov-set.log" --require COVER23
ok "totals differ from the expected"           fail fc "$out/cov-good.log" --expect COVER23:v23=1996/1195/1195/133
ok "required tag absent"                       fail fc "$out/cov-good.log" --require COVER22

echo "== E8 cases (e8-tests.sh, battle_e8_test.inc)"
e8_tree() {  # $1 = name, $2 = old text of the cases, $3 = new text: a copy with one fault
    local tree=$out/e8-$1
    mkdir -p "$tree/tmp"; cp -r protocol gamecube tools "$tree/"
    [ -z "$2" ] || python3 -I - "$tree/gamecube/battle/battle_e8_test.inc" "$2" "$3" <<'PY'
import sys
p, old, new = sys.argv[1:4]
s = open(p).read()
assert old in s, "the text of the fault is not there: " + old
open(p, "w").write(s.replace(old, new, 1))
PY
}
e8_rc() {  # $1 = tree, $2 = exit code wanted, $3 = text wanted, $4 = baseline or empty
    local rc=0
    (cd "$out/e8-$1" && TMPDIR=$PWD/tmp E8_BASELINE=$4 E8_DEBUG=1 ./tools/e8-tests.sh) > "$out/e8.txt" 2>&1 || rc=$?
    tail -5 "$out/e8.txt"
    [ $rc = "$2" ] && grep -q -- "$3" "$out/e8.txt"
}
e8_tree good "" ""
ok "E8 stand-ins: valid battles, nothing vacuous" pass e8_rc good 0 "every battle is valid" 1
e8_tree norow "    e8_seed_cases(&r);" "    (void)e8_seed_cases;"
ok "E8: a group of cases that does not run"    pass e8_rc norow 2 "PLAN NOT KEPT L1: 0 of 6" ""
e8_tree vacuous 'e8.guard = k < 2;' ''
ok "E8: a case that passes without its move"   pass e8_rc vacuous 1 "VACUOUS P4" 1
e8_tree noturn 'battle_run_turn(b, a, n, &e8_run.log);' ''
ok "E8: battles that play no turn never pass"  pass e8_rc noturn 0 "cases 0/107" 1
e8_tree nowrite 'memcpy(e, p->bad' 'if (0) memcpy(e, p->bad'
e8_nowrite() { sed -i 's/^            ++e8_patched;$//' "$out/e8-nowrite/gamecube/battle/battle_e8_test.inc"; e8_rc nowrite 3 "nothing written" ""; }
ok "E8: a refusal whose bytes were not written" pass e8_nowrite
# M4-B1j: the whole run passes, and only with every rule of both halves in place.
e8_engine() {  # $1 = tree, $2 = file, $3 = old text, $4 = new text, $5 = exit code, $6 = text
    e8_tree "$1" "" ""
    [ -z "$2" ] || python3 -I - "$out/e8-$1/$2" "$3" "$4" <<'PY' || return 1
import sys
p, old, new = sys.argv[1:4]
s = open(p).read()
if s.count(old) != 1: sys.exit("text not found once")
open(p, "w").write(s.replace(old, new))
PY
    e8_rc "$1" "$5" "$6" ""
}
ok "E8: both halves and the combinations"       pass e8_engine whole "" "" "" 0 "^e8: COMPLETE"
ok "E8: any bytes for Rest accepted"            pass e8_engine anyrest protocol/battle_protocol.c \
    '!e->arg0 && !e->arg1 && e->arg2 == 3;' '!e->arg0 && !e->arg1;' 3 "REFUSAL NOT HELD Rest: 2 turns"
ok "E8: a refusal for another reason"           pass e8_engine reason gamecube/battle/battle_core.c \
    'if (!format) return BI_RECOVERY_FORMAT;' 'if (!format) return BI_CONDITIONS;' 1 "reason proven 29/31"
ok "E8: Sleep Talk's slots refused for another" pass e8_engine slots gamecube/battle/battle_core.c \
    'return BI_CALLED_SLOTS;' 'return BI_CONDITIONS;' 1 "reason proven 11/14"
ok "E8: a combination that runs no battle"      pass e8_engine nocombi gamecube/battle/battle_e8_test.inc \
    '        if (!e8_go_seed(r, seed * 7919)) continue;
            e8_turn(e8_use(0, 0), e8_wait(1));
            bad +=' '        if (seed) continue;
            e8_turn(e8_use(0, 0), e8_wait(1));
            bad +=' 1 "e8 C2 .*1/3 cases pass"

echo "== ROM comparison (rom_compare.py)"
python3 -I - "$out" <<'EOF'
import random, sys
out = sys.argv[1]
random.seed(1)
base = bytearray(random.randrange(256) for _ in range(1 << 16))
def rom(name, stamp, at=0x5988, change=(), extra=b'', size=None):
    r = bytearray(base)
    r[at:at + 21] = stamp + b'\0'
    for i in change: r[i] ^= 1
    if extra: r[0x100:0x100 + len(extra)] = extra
    open(out + '/rom-' + name, 'wb').write(r[:size])
A, B = b'Dec 25 2026 02:23:23', b'Dec  5 2026 12:24:53'
rom('a', A); rom('b', B)
rom('byte', B, change=[0x5987]); rom('nul', B, change=[0x5988 + 20])
rom('two', B, extra=A + b'\0'); rom('none', b'x' * 20); rom('short', B, size=65000)
EOF
rc_() { python3 -I tools/rom_compare.py "$@"; }
ok "ROMs that differ by the stamp only"        pass rc_ "$out/rom-a" "$out/rom-b" --symbol 0x08005988
ok "a byte just before the stamp"              fail rc_ "$out/rom-a" "$out/rom-byte"
ok "the NUL after the stamp"                   fail rc_ "$out/rom-a" "$out/rom-nul"
ok "two stamps"                                fail rc_ "$out/rom-a" "$out/rom-two"
ok "no stamp"                                  fail rc_ "$out/rom-a" "$out/rom-none"
ok "the stamp is not where sBuildStamp is"     fail rc_ "$out/rom-a" "$out/rom-b" --symbol 0x08005990
ok "another length"                            fail rc_ "$out/rom-a" "$out/rom-short"
ok "--identical: stamps differ"                fail rc_ "$out/rom-a" "$out/rom-b" --identical
ok "--identical: the same bytes"               pass rc_ "$out/rom-a" "$out/rom-a" --identical

# The E8 native check on one plan of a real log: three turns in Double.
N=tools/testdata/e8-native-reference.txt
cc -std=c11 -O2 -DBATTLE_TRACE_RNG -Iprotocol -Igamecube/battle $P $B gamecube/battle/battle_e8native.c -o "$out/e8native"
# The whole run also wants every move and the sets, so the case's own line decides.
e8n() { sed "$1" "$N" | "$out/e8native" 1 0 > "$out/e8n.txt"; grep -q "id=7453 kind=play .*PASS" "$out/e8n.txt" && ! grep -q "duplicates=[1-9]\|bad_lines=[1-9]" "$out/e8n.txt"; }
ok "E8 native: the plan as the game played it" pass e8n ""
ok "E8 native: another HP"                     fail e8n "s/hp=380/hp=379/"
ok "E8 native: another PP"                     fail e8n "s/pp=27,0/pp=26,0/"
ok "E8 native: another stat stage"             fail e8n "s/def=3 seed=3/def=2 seed=3/"
ok "E8 native: the seed feeds another"         fail e8n "s/def=3 seed=3/def=3 seed=1/"
ok "E8 native: a Wish pending"                 fail e8n "s/b=2 slot=1 atk=0 def=2 seed=0 wish=0/b=2 slot=1 atk=0 def=2 seed=0 wish=1/"
ok "E8 native: another type"                   fail e8n "/b=1 /s/type=1,1/type=1,3/"
ok "E8 native: a state line is missing"        fail e8n "/MON.*side=1 slot=1/d"
ok "E8 native: a state line twice"             fail e8n "/POS.*b=3/p"
ok "E8 native: no turn was played"             fail e8n "s/turns=3 end/turns=0 end/"
ok "E8 native: a turn is missing"              fail e8n "s/turns=3 end=0 want=3/turns=2 end=0 want=2/"
ok "E8 native: another order"                  fail e8n "s/plan=2010/plan=0110/"
ok "E8 native: the request is damaged"         fail e8n "/off=0 /s/hex=1a/hex=19/"
ok "E8 native: part of the request is lost"    fail e8n "/off=700 /d"
ok "E8 native: no case"                        fail e8n "/CASE/d"
ok "E8 native: no line of the limits"          fail e8n "/LIM.*b=1/d"
# Two turns of Sleep Talk with two candidates, locked in by a Choice item.
T=tools/testdata/e8-native-talk.txt
e8t() { sed "$1" "$T" | "$out/${2:-e8native}" 1 0 > "$out/e8t.txt"; grep -q "id=7892 kind=play .*PASS" "$out/e8t.txt" && ! grep -q "duplicates=[1-9]\|bad_lines=[1-9]" "$out/e8t.txt"; }
ok "E8 native: Sleep Talk as the game played it" pass e8t ""
ok "E8 native: it sleeps a turn longer"        fail e8t "/id=7892/s/status=1/status=2/"
ok "E8 native: a candidate is missing"         fail e8t "/id=7892/s/calls=6/calls=2/"
ok "E8 native: another slot can be chosen"     fail e8t "/id=7892/s/sel=1 calls=6/sel=3 calls=6/"
ok "E8 native: the called move is the last"    fail e8t "/id=7892/s/last=214/last=106/"
ok "E8 native: it called what it cannot"       fail e8t "/id=7892/s/last=214 res=106/last=214 res=33/"
ok "E8 native: it called another one"          fail e8t "/id=7891/s/last=214 res=106/last=214 res=14/"
ok "E8 native: the called move paid PP"        fail e8t "/id=7892/s/pp=8,30/pp=8,29/"
# The same with a core that draws once too often, or once more to redraw the slot.
for f in protocol gamecube/battle; do mkdir -p "$out/draw/$f"; cp "$f"/*.[ch] "$f"/*.inc "$out/draw/$f/" 2> /dev/null || true; done
sed -i 's/    const uint8_t called = slots\[bc_next_random(b) % count\];/    (void)bc_next_random(b);\n&/' "$out/draw/gamecube/battle/battle_effects.c"
cmp -s "$out/draw/gamecube/battle/battle_effects.c" gamecube/battle/battle_effects.c && { echo "the draw mutation does not apply"; exit 1; }
(cd "$out/draw" && cc -std=c11 -O2 -DBATTLE_TRACE_RNG -Iprotocol -Igamecube/battle $P $B gamecube/battle/battle_e8native.c -o "$out/e8draw")
ok "E8 native: one draw too many"              fail e8t "" e8draw
# The reader of older requests (battle_e8old.c); any request will do.
cc -std=c11 -O2 -Iprotocol -Igamecube/battle $P $B gamecube/battle/battle_e8old.c -o "$out/e8old"
e8o() { sed "s/id=7890/id=30001/;$1" "$T" | "$out/e8old" > "$out/e8o.txt"; }
ok "E8 older requests: played"                 pass e8o ""
ok "E8 older requests: cut short"              fail e8o "/off=1000 /d"
ok "E8 older requests: none was built"         fail e8o "/HEX/d;s/built=1 len=1037/built=0 len=0/"

echo "== the E8 Labs (M4-B1k: e8_lab_expected.py, dolphin_e8.py, battle_e8labsim.c)"
cc -std=c11 -O2 -Wall -Wextra -Werror -Wno-unused-function -Iprotocol -Igamecube/battle $P $B gamecube/battle/battle_e8labsim.c -o "$out/labsim"
cc -std=c11 -O2 -Iprotocol -Igamecube/battle $P $B gamecube/battle/battle_replay.c -o "$out/replay26"
S=tools/testdata/e8-lab-sample.py
dv8() { python3 -I tools/dolphin_verify.py --replay "$out/replay26" "$@"; }
e8x() { python3 -I "$S" expect "$1" "$2" "$out/e8x.json"; }
# The first Lab number whose own seed calls what Expansion called, and the first that does not.
good8= other8=
for n in $(seq 400 440); do
    python3 -I "$S" log "$n" > "$out/l8-$n.txt"
    "$out/labsim" "$out/l8-$n.txt" > "$out/l8-$n.log" 2> /dev/null
    e8x "$n" "$out/l8-$n.txt" > /dev/null || break
    if dv8 "$out/l8-$n.log" --expected "$out/e8x.json" > /dev/null; then good8=${good8:-$n}; else other8=${other8:-$n}; fi
    [ -n "$good8" ] && [ -n "$other8" ] && break
done
ok "E8 Lab: a seed with Expansion's calls, one without" pass test -n "$good8" -a -n "$other8"
L8=$out/l8-$good8
e8x "$good8" "$L8.txt" > /dev/null; cp "$out/e8x.json" "$out/e8.json"
ok "E8 Lab: as Expansion left it"              pass dv8 "$L8.log" --expected "$out/e8.json"
e8x "$other8" "$out/l8-$other8.txt" > /dev/null; cp "$out/e8x.json" "$out/e8o.json"
dv8 "$out/l8-$other8.log" --expected "$out/e8o.json" > "$out/e8o.txt"
ok "E8 Lab: other calls are not looked for"    pass grep -q "0 of Expansion's 1 outcomes" "$out/e8o.txt"
# A core of a release before 14 (its latest version is V25) refuses the battle.
for f in protocol gamecube/battle; do mkdir -p "$out/v25/$f"; cp "$f"/*.[ch] "$f"/*.inc "$out/v25/$f/" 2> /dev/null || true; done
sed -i 's/^#define BATTLE_REQUEST_VERSION_LATEST .*/#define BATTLE_REQUEST_VERSION_LATEST BATTLE_REQUEST_VERSION_SWITCH_ORDER/' "$out/v25/protocol/battle_protocol.h"
cmp -s "$out/v25/protocol/battle_protocol.h" protocol/battle_protocol.h && { echo "the V25 change does not apply"; exit 1; }
(cd "$out/v25" && cc -std=c11 -O2 -Iprotocol -Igamecube/battle $P $B gamecube/battle/battle_replay.c -o "$out/replay25")
ok "E8 Lab: a core that knows V25 at most"     fail python3 -I tools/dolphin_verify.py --replay "$out/replay25" "$L8.log" --expected "$out/e8.json"
"$out/replay26" "$L8.log" -ai-before-b1l > "$out/aib.txt"; aib=$?
ok "E8 Lab: the AI before M4-B1l, one-move foe" pass test "$aib" = 0 -a "$(grep -c "would choose otherwise 0 times" "$out/aib.txt")" = 1
e8j() {  # $1 = a Python statement on b, the Lab
    python3 -I - "$out/e8.json" "$out/e8m.json" "$1" <<'EOF2'
import json, sys
d = json.load(open(sys.argv[1]))
b = list(d['battles'].values())[0]
t = b['outcomes'][0]['turns']['2']
exec(sys.argv[3])
json.dump(d, open(sys.argv[2], 'w'))
EOF2
    dv8 "$L8.log" --expected "$out/e8m.json"
}
ok "E8 Lab: unchanged"                         pass e8j "pass"
ok "E8 Lab: another HP"                        fail e8j "t['mons'][0]['hp'] += 1"
ok "E8 Lab: it sleeps a turn longer"           fail e8j "t['mons'][0]['status'] += 1"
ok "E8 Lab: another PP"                        fail e8j "t['mons'][0]['pp'][0] += 1"
ok "E8 Lab: another slot can be chosen"        fail e8j "t['pos'][0]['sel'] = 3"
ok "E8 Lab: another last move"                 fail e8j "t['pos'][0]['last'] = 106"
ok "E8 Lab: another stat stage"                fail e8j "t['pos'][1]['def'] += 1"
ok "E8 Lab: more calls planned"                fail e8j "b['talk']['called'] = 3"
ok "E8 Lab: a move that never acted"           fail e8j "b['seen']['player'] = [156]"
ok "E8 Lab: too few turns"                     fail e8j "b['min_turns'] = 3"
ok "E8 Lab: a turn not played"                 fail e8j "b['outcomes'][0]['turns']['9'] = t"
sed 's/\(PH8 STATE turn=1 side=0 entry=0 pos=0 hp=\)[0-9]*/\1 99/;s/hp= 99/hp=99/' "$L8.log" > "$out/l8-hp.log"
dv8 "$out/l8-hp.log" --expected "$out/e8.json" > "$out/l8-hp.txt"
ok "E8 Lab: the shown HP drifts from the battle" pass grep -q "the events leave 0:0 at" "$out/l8-hp.txt"
e8r() { sed "$1" "$L8.txt" > "$out/l8r.txt"; e8x "$good8" "$out/l8r.txt"; }
ok "E8 reference: as printed"                  pass e8r ""
ok "E8 reference: a turn is missing"           fail e8r "/n=2 /d"
ok "E8 reference: a line twice"                fail e8r "/E8LMON.*n=1 side=0/p"
ok "E8 reference: a battler's line is missing" fail e8r "/E8LPOS.*n=1 b=1/d"
ok "E8 reference: no turn was played"          fail e8r "s/n=2 turns=2/n=2 turns=0/"
ok "E8 reference: fewer calls than designed"   fail e8r "/E8LCALL.*n=1/d"
ok "E8 reference: the same calls, another HP"  fail e8r "/E8L[MPCR].*seed=0/{p;s/seed=0/seed=1/;s/hp=300/hp=299/}"
ok "E8 reference: a runner failure"            fail e8r "1i GC E8 Lab reference: FAIL"
ok "E8 reference: a line cut short"            fail e8r "s/ last=214 types=1,1/ last=/"

echo "== the link's counters (link_stats.py)"
cat > "$out/link.log" <<'EOF2'
DIAG link sent=5 received=5 crc=0 bad_headers=0 nacks=2 retries=2 timeouts=0 duplicates=0
PH3 REQUEST format=1 battle=4c414329 bytes=1037 wire=1037 us=9
PH3 EVENT turn=1 kind=0
PH3 RESULT outcome=1 turns=1 player_hp=1/2 pp=1,2,3,4 battle=4c414329 status=1
DIAG battle end session=1 battle=4c414329 requests=30 failures=0 last_good_ms=1 seq=9
DIAG link sent=40 received=40 crc=0 bad_headers=0 nacks=3 retries=3 timeouts=0 duplicates=0
DIAG peaks request_us=1 idle_us=1 core_us=1 present_us=1 events=1 steps=1 events_full=0 anim_full=0
DIAG gba resets=0 overflows=0 crc=0 duplicates=0 (last PING)
EOF2
ls_() { sed "$1" "$out/link.log" > "$out/link2.log"; python3 -I tools/link_stats.py "$out/link2.log"; }
one_nack() { ls_ "" | grep -q "L297: .*nacks=1 retries=1 \[recovered\]"; }
ok "link: a fault that a resend put right"     pass one_nack
ok "link: as logged"                           pass ls_ ""
ok "link: a request that failed"               fail ls_ "s/failures=0/failures=1/"
ok "link: the GBA's queue overflowed"          fail ls_ "s/overflows=0/overflows=1/"
ok "link: the event log was full"              fail ls_ "s/events_full=0/events_full=1/"
ok "link: the battle did not end"              fail ls_ "/PH3 RESULT/d"
ok "link: no counters"                         fail ls_ "/DIAG link/d"
ok "link: nothing from the GBA"                  fail ls_ "/DIAG gba/d"
ok "link: no battle"                           fail ls_ "/PH3 REQUEST/d"

echo "self-test: $passed as expected, $failed wrong"
[ "$failed" = 0 ]
