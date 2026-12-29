#!/bin/bash
# Mutation check of tools/ai-tests.sh: each mutation breaks one rule of the AI's
# Sleep Talk filter in a copy of the tree, and the tests must then fail after
# running every case.   tools/ai-mutations.sh
set -uo pipefail
cd "$(dirname "$0")/.."
out=${TMPDIR:-/tmp}/gcx-ai-mutations
rm -rf "$out"; mkdir -p "$out"
planned=0 caught=0
mutate() {  # $1 = name, $2 = old text, $3 = new text (battle_core.c)
    local tree=$out/$1
    planned=$((planned + 1))
    mkdir -p "$tree/tmp"; cp -r protocol gamecube tools "$tree/"
    if ! python3 -I - "$tree/gamecube/battle/battle_core.c" "$2" "$3" <<'PY'
import sys
p, old, new = sys.argv[1:4]
s = open(p).read()
if s.count(old) != 1:
    sys.exit(1)
open(p, "w").write(s.replace(old, new))
PY
    then echo "NOT APPLIED $1 (text not found once)"; return; fi
    if (cd "$tree" && TMPDIR="$tree/tmp" ./tools/ai-tests.sh > "$out/$1.txt" 2>&1); then echo "MISSED $1"
    elif ! grep -q '^ai: ' "$out/$1.txt"; then echo "DID NOT RUN $1"
    else echo "caught $1: $(grep '^ai: ' "$out/$1.txt")"; caught=$((caught + 1)); fi
    rm -rf "$tree"
}
W='!bc_recovery_enabled(b) || BATTLE_CONDITION_KIND(mon->status) == BST_SLEEP'
mutate never-dropped 'if (!kept || kept == n) return n;' 'return n;'
mutate asleep-too "$W" '!bc_recovery_enabled(b)'
mutate looks-ahead "$W" '!bc_recovery_enabled(b) || (BATTLE_CONDITION_KIND(mon->status) == BST_SLEEP && BATTLE_CONDITION_COUNTER(mon->status) != 1)'
mutate only-healthy "$W" '!bc_recovery_enabled(b) || mon->status'
mutate only-move-dropped 'if (!kept || kept == n) return n;' 'if (kept == n) return n;'
mutate drawn-again '    *out = n ? choices[bc_next_random(b) % n]' '    if (n == 3) bc_next_random(b);
    *out = n ? choices[bc_next_random(b) % n]'
mutate illegal-instead 'if (!x || x->fainted || slot >= 4 || !(battle_usable_moves(b, x) & (1u << slot))) return 0;' \
    'if (!x || x->fainted || slot >= 4 || !(battle_usable_moves(b, x) & (1u << slot)) || (!x->status && x->move_ids[slot] == 214)) return 0;'
echo "ai mutations: $caught of $planned caught"
[ "$caught" -eq "$planned" ]
