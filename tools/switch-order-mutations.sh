#!/bin/bash
# Mutation check of the V25 switch order (M4-B1g, docs/b1g-switch-order.md):
# each mutation breaks one rule in a copy of the core, and
# tools/switch-order-tests.sh must then FAIL. One it still passes, or one whose
# text is not found (the code moved), fails this script.
#
#   tools/switch-order-mutations.sh
set -uo pipefail
cd "$(dirname "$0")/.."
out=${TMPDIR:-/tmp}/gcx-switch-order-mutations
rm -rf "$out"; mkdir -p "$out"
mutate() {  # $1 = name, $2 = old text of battle_core.c, $3 = new text; prints the verdict
    local tree=$out/$1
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
    if (cd "$tree" && TMPDIR="$tree/tmp" ./tools/switch-order-tests.sh > "$out/$1.txt" 2>&1); then echo "MISSED $1"
    # a mutant that does not build proves nothing
    elif ! grep -q '^switch order (V25): ' "$out/$1.txt"; then echo "DID NOT RUN $1"
    else echo "caught $1: $(tail -1 "$out/$1.txt")"; fi
}
{
mutate version-gate 'return b->request->version >= BATTLE_REQUEST_VERSION_SWITCH_ORDER &&' 'return' &
mutate format-gate '(b->request->format == BATTLE_FORMAT_SINGLE || b->request->format == BATTLE_FORMAT_DOUBLE);' 'true;' &
mutate no-resort 'if (by_battler && dynamic_speed(b)) resort_actions(b, order, i + 1, count);' '' &
wait
mutate rules-flag 'if (by_battler && dynamic_speed(b)) resort_actions(b, order, i + 1, count);' \
                  'if (by_battler) resort_actions(b, order, i + 1, count);' &
mutate stale-speed 'if (by_battler && dynamic_speed(b)) resort_actions(b, order, i + 1, count);' \
                   'if (by_battler && dynamic_speed(b)) sort_actions(b, order, i + 1, count);' &
mutate side-by-side 'return a->action.user.slot * 2u + a->action.user.side;' 'return a->action.user.side * 2u + a->action.user.slot;' &
wait
} | tee "$out/verdicts"
caught=$(grep -c '^caught' "$out/verdicts")
echo "switch order mutations: $caught of 6 caught"
[ "$caught" = 6 ]
