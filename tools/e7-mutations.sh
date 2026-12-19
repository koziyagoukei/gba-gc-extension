#!/bin/bash
# Mutation check of the V24 action limits (M4-B1d-b): each mutation below
# breaks one rule of docs/b1d-e7-design.md 14 in a copy of the core, and the
# E7 suite (tools/e7-tests.sh) must then FAIL. A mutation it still passes,
# or one whose text is not found (the code moved), fails this script.
#
#   tools/e7-mutations.sh
set -uo pipefail
cd "$(dirname "$0")/.."
out=${TMPDIR:-/tmp}/gcx-e7-mutations
rm -rf "$out"; mkdir -p "$out"
caught=0 missed=0
mutate() {  # $1 = name, $2 = file under gamecube/battle, $3 = python old text, $4 = new text
    local name=$1 file=$2
    rm -rf "$out/tree"; mkdir -p "$out/tree"
    cp -r protocol gamecube tools "$out/tree/"
    if ! python3 -I - "$out/tree/gamecube/battle/$file" "$3" "$4" <<'PY'
import sys
p, old, new = sys.argv[1], sys.argv[2], sys.argv[3]
s = open(p).read()
if s.count(old) != 1:
    sys.exit(1)
open(p, "w").write(s.replace(old, new))
PY
    then echo "  NOT APPLIED $name (text not found once in $file)"; missed=$((missed + 1)); return; fi
    if (cd "$out/tree" && TMPDIR="$out" ./tools/e7-tests.sh > "$out/$name.txt" 2>&1); then
        echo "  MISSED  $name: the E7 suite still passes"; missed=$((missed + 1))
    else
        echo "  caught  $name: $(grep -E 'failed|FAIL' "$out/$name.txt" | tail -1 | cut -c1-110)"; caught=$((caught + 1))
    fi
}
# 1. A selection-only limit (Choice, Assault Vest, Torment) applied again when the move runs.
mutate exec-limit battle_core.c \
  '    else if (reason == BLIM_TAUNT) blocked = v->taunt_turns && mon->moves[slot].category == BCAT_STATUS;' \
  '    else if (reason == BLIM_TAUNT) blocked = (v->taunt_turns && mon->moves[slot].category == BCAT_STATUS) ||
                                            (battle_move_choice(b, mon).limits[slot] & (BLIM_CHOICE | BLIM_ASSAULT_VEST | BLIM_TORMENT));'
# 2. Encore does not replace the chosen move.
mutate no-encore-redirect battle_core.c \
  '    *slot = v->encore_slot;
    const BattleMove *m = &mon->moves[*slot];' \
  '    return;
    const BattleMove *m = &mon->moves[*slot];'
# 3. The limits stay with a Pokemon that leaves the field.
mutate no-switch-clear battle_effects.c \
  '        memset(v, 0, sizeof(*v));
        v->charge_slot = BATTLE_SLOT_NONE;' \
  '        {
            const BattlerVolatiles keep = *v;
            memset(v, 0, sizeof(*v));
            v->charge_slot = BATTLE_SLOT_NONE;
            v->taunt_turns = keep.taunt_turns, v->torment = keep.torment, v->choice_move = keep.choice_move;
            v->encore_move = keep.encore_move, v->encore_slot = keep.encore_slot, v->encore_turns = keep.encore_turns;
            v->disable_move = keep.disable_move, v->disable_turns = keep.disable_turns;
        }'
# 4. PP. (a) A V24 move with no PP left can still be chosen; (b) Encore does
# not end when its move has run out; (c) Encore and Disable take hold of a
# last move with no PP left. The execution-time PP canceler (move_blocked,
# BLIM_PP) cannot be reached in V24: no supported move or ability takes PP
# between the choice and the move (no Spite, Pressure, Grudge), so removing it
# changes no battle; it stays as the reference's order (docs/b1d-e7-design.md 15).
mutate no-pp-choice battle_core.c \
  '    if (!x->pp[slot]) limits |= BLIM_PP;' \
  '    if (!x->pp[slot] && !battle_limits_enabled(b)) limits |= BLIM_PP;'
mutate no-pp-encore-end battle_effects.c \
  '} else if (--v->encore_turns == 0 || !mon->pp[v->encore_slot]) {' \
  '} else if (--v->encore_turns == 0) {'
mutate no-pp-limit-set battle_effects.c \
  '    const bool last = slot < 4 && mon->pp[slot];' \
  '    const bool last = slot < 4;'
# 5. Struggle only when every move is out of PP (not when the limits leave none).
mutate no-struggle battle_core.c \
  '    c.struggle = b->request->version >= BATTLE_REQUEST_VERSION_STRUGGLE && !c.legal;' \
  '    c.struggle = b->request->version >= BATTLE_REQUEST_VERSION_STRUGGLE && !c.legal &&
                 (c.limits[0] & ~(BLIM_EMPTY | BLIM_PP)) == 0 && (c.limits[1] & ~(BLIM_EMPTY | BLIM_PP)) == 0 &&
                 (c.limits[2] & ~(BLIM_EMPTY | BLIM_PP)) == 0 && (c.limits[3] & ~(BLIM_EMPTY | BLIM_PP)) == 0;'
echo "e7 mutations: $caught caught, $missed missed"
[ "$missed" = 0 ]
