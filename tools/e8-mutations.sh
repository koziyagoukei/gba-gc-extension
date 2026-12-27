#!/bin/bash
# Mutation check of the V26 recovery moves (M4-B1i and M4-B1j,
# docs/b1j-e8-second-half.md 7): each mutation breaks one rule in a copy of the
# tree, and tools/e8-tests.sh must then FAIL after running its cases. One it still passes, one that does not build, or one whose text is
# not found (the code moved) fails this script.
#
#   tools/e8-mutations.sh
set -uo pipefail
cd "$(dirname "$0")/.."
out=${TMPDIR:-/tmp}/gcx-e8-mutations
rm -rf "$out"; mkdir -p "$out"
planned=0
mutate() {  # $1 = name, $2 = file, $3 = old text, $4 = new text; prints the verdict
    local tree=$out/$1
    mkdir -p "$tree/tmp"; cp -r protocol gamecube tools "$tree/"
    if ! python3 -I - "$tree/$2" "$3" "$4" <<'PY'
import sys
p, old, new = sys.argv[1:4]
s = open(p).read()
if s.count(old) != 1:
    sys.exit(1)
open(p, "w").write(s.replace(old, new))
PY
    then echo "NOT APPLIED $1 (text not found once)"; return; fi
    if (cd "$tree" && TMPDIR="$tree/tmp" E8_DEBUG=1 ./tools/e8-tests.sh > "$out/$1.txt" 2>&1); then echo "MISSED $1"
    elif ! grep -q '^e8 combinations' "$out/$1.txt"; then echo "DID NOT RUN $1"
    else echo "caught $1: $(grep -oE '^  e8 [A-Z][0-9]+#|REFUSAL NOT HELD.*' "$out/$1.txt" | sort -u | tr -d '\n' | cut -c1-90)"; fi
    rm -rf "$tree"
}
job() { planned=$((planned + 1)); mutate "$@" & [ $((planned % 4)) = 0 ] && wait; }
E=gamecube/battle/battle_effects.c C=gamecube/battle/battle_core.c P=protocol/battle_protocol.c
{
# Rounding of the heals.
job heal-round-up $E 'c->healed = restore(c, target, (unsigned)mon->max_hp * num / den, EV_HEAL);' \
    'c->healed = restore(c, target, ((unsigned)mon->max_hp * num + den - 1) / den, EV_HEAL);'
job wish-round-up $E '->max_hp * e->arg0 / e->arg2)};' '->max_hp * e->arg0 + e->arg2 - 1) / e->arg2};'
job split-round-up $E 'battle_at(c->b, target)->hp) / 2u;' 'battle_at(c->b, target)->hp + 1u) / 2u;'
job seed-minimum $E 'if (!amount) amount = 1;
        bc_apply_damage' 'bc_apply_damage'
# Roost: the types never come back; not at a switch; the change without a heal.
job roost-no-restore $E '        if (v->recharge) --v->recharge;
        restore_types(mon);' '        if (v->recharge) --v->recharge;'
job roost-no-restore-out $E '    case VOL_FAINT:
        restore_types(mon);' '    case VOL_FAINT:'
job roost-unhealed $E 'if (!c->healed || !bc_has_type' 'if (!bc_has_type'
# Wish: the wrong position, the receiver's own max HP, no use-up, a second one accepted.
job wish-slot $E '&c->b->wish[c->user.side][c->user.slot];' '&c->b->wish[c->user.side][0];'
job wish-side $E '&c->b->wish[c->user.side][c->user.slot];' '&c->b->wish[1 - c->user.side][c->user.slot];'
job wish-receiver $E '.condition = BEFF_WISH}, w->amount, log);' '.condition = BEFF_WISH}, battle_at(b, p)->max_hp / 2u, log);'
job wish-twice $E '    if (w->turns) {
        fail(c, c->user);
        return true;
    }' ''
# Pain Split: no cap; an item (Shell Bell) answers it as a hit; its berry checks lost (the move end's own
# check is one of several after an action, so removing only that one changes no battle). A Wish
# that runs the holder's end-turn item again; Strength Sap as a drain.
job split-no-cap $C 'mon->hp = hp > mon->max_hp ? mon->max_hp : hp ? (uint16_t)hp : 1;' 'mon->hp = (uint16_t)hp;'
job split-is-a-hit $E '    bc_share_hp(c->b, (BattleEvent){.kind = EV_HP_SHARE, .user = c->user, .target = target, .move_id = c->id},
                average, c->log);' '    bc_share_hp(c->b, (BattleEvent){.kind = EV_HP_SHARE, .user = c->user, .target = target, .move_id = c->id},
                average, c->log);
    if (battle_at(c->b, c->user)->hp > average / 2u)
        bc_restore_hp(c->b, (BattleEvent){.kind = EV_ITEM_HEAL, .user = c->user, .target = c->user}, average / 8u, c->log);'
job split-no-berry $C '    bc_emit(log, ev);
}

void bc_struggle_recoil' '    bc_emit(log, ev);
    if (mon->hp <= mon->max_hp / 2u) mon->item_from = NULL;
}

void bc_struggle_recoil'
job wish-is-a-berry $E '.condition = BEFF_WISH}, w->amount, log);' '.condition = BEFF_WISH}, w->amount, log);
        bc_item_hp(b, p, BITIME_END_TURN, log);'
job sap-is-a-drain $E 'restore(c, c->user, c->stat_heal, EV_HEAL);' 'restore(c, c->user, c->stat_heal, EV_DRAIN);'
# Strength Sap: the stat after the drop; no failure at the lowest stage.
job sap-after-drop $E 'bc_stage_scale(mon->attack, mon->stat_stages[e->arg0], 2)' 'bc_stage_scale(mon->attack, mon->stat_stages[e->arg0] - 1, 2)'
job sap-no-fail $E 'if (mon->stat_stages[e->arg0] <= -6) fail(c, target);
    else c->stat_heal' 'c->stat_heal'
# Leech Seed: stays after a switch; follows nobody; no berry after its loss; before the first block.
job seed-kept $E '        restore_types(mon);
        memset(v, 0, sizeof(*v));
        v->charge_slot = BATTLE_SLOT_NONE;' '        restore_types(mon);
        const BattlerVolatiles was = *v;
        memset(v, 0, sizeof(*v));
        v->charge_slot = BATTLE_SLOT_NONE;
        v->seed_divisor = was.seed_divisor, v->seed_source = was.seed_source, v->seed_move = was.seed_move;'
job seed-no-berry $E '        bc_item_hp_check(b, p, log);
        bc_restore_hp' '        bc_restore_hp'
job seed-no-seeder $E '        if (!seeder || seeder->fainted) continue;' '        if (!seeder) continue;'
job seed-order $C '    if (bc_recovery_enabled(b)) bc_seed_end_turn(b, order, count, log);  // V26 (ENDTURN_LEECH_SEED)
' ''
# Rest: the reasons to fail in another order or left out; the sleep a turn off; the status or the heal lost.
job rest-ability-first $E '    if (bc_status_kind(c->b, mon) == BST_SLEEP || mon->hp >= mon->max_hp) {
        fail(c, c->user);
    } else if ((a = bc_ability_status_immunity(c->b, c->user, BST_SLEEP))) {
        bc_ability_block(c->b, c->log, c->user, c->user, a);
    }' '    if ((a = bc_ability_status_immunity(c->b, c->user, BST_SLEEP))) {
        bc_ability_block(c->b, c->log, c->user, c->user, a);
    } else if (bc_status_kind(c->b, mon) == BST_SLEEP || mon->hp >= mon->max_hp) {
        fail(c, c->user);
    }'
job rest-asleep $E 'if (bc_status_kind(c->b, mon) == BST_SLEEP || mon->hp >= mon->max_hp) {' 'if (mon->hp >= mon->max_hp) {'
job rest-full-hp $E 'if (bc_status_kind(c->b, mon) == BST_SLEEP || mon->hp >= mon->max_hp) {' 'if (bc_status_kind(c->b, mon) == BST_SLEEP) {'
job rest-misty $E '    } else if ((terrain = bc_terrain_prevents(c->b, mon, BTKF_NO_SLEEP)) ||
               (terrain = bc_terrain_prevents(c->b, mon, BTKF_NO_STATUS))) {' \
    '    } else if ((terrain = bc_terrain_prevents(c->b, mon, BTKF_NO_SLEEP))) {'
job rest-one-short $E 'mon->status = BATTLE_CONDITION(BST_SLEEP, e->arg2);' 'mon->status = BATTLE_CONDITION(BST_SLEEP, e->arg2 - 1);'
job rest-one-long $E 'mon->status = BATTLE_CONDITION(BST_SLEEP, e->arg2);' 'mon->status = BATTLE_CONDITION(BST_SLEEP, e->arg2 + 1);'
job rest-random $E 'mon->status = BATTLE_CONDITION(BST_SLEEP, e->arg2);' 'mon->status = BATTLE_CONDITION(BST_SLEEP, 2 + bc_next_random(c->b) % 3u);'
job rest-heal-first $E '                                      .condition = BST_SLEEP});
        restore(c, c->user, mon->max_hp, EV_HEAL);' '                                      .condition = BST_SLEEP});
        const BattleEvent slept = c->log->events[--c->log->count];
        restore(c, c->user, mon->max_hp, EV_HEAL);
        bc_emit(c->log, slept);'
# Sleep Talk: a candidate lost (one the GC cannot run, any), a draw too many, before it or for a lone foe; the PP
# paid twice or by the called move; the counter one turn off, awake use, no tick; the last move the called one.
job talk-drops-unsupported $C '        if ((talk->arg0 & (1u << i)) && !(slot_limits' \
    '        if ((talk->arg0 & (1u << i)) && battle_move_supported(b->request, &x->moves[i]) && !(slot_limits'
job talk-drops-last $E 'const uint8_t called = slots[bc_next_random(b) % count];' 'const uint8_t called = slots[bc_next_random(b) % (count > 1 ? count - 1 : 1)];'
job talk-extra-draw $E 'const uint8_t called = slots[bc_next_random(b) % count];' 'bc_next_random(b);
    const uint8_t called = slots[bc_next_random(b) % count];'
job talk-no-draw-alone $E 'const uint8_t called = slots[bc_next_random(b) % count];' 'const uint8_t called = slots[count > 1 ? bc_next_random(b) % count : 0];'
job talk-draw-late $E 'const uint8_t called = slots[bc_next_random(b) % count];' 'bc_emit(log, (BattleEvent){.kind = EV_FLINCH, .user = user, .target = user});
    const uint8_t called = slots[bc_next_random(b) % count];'
job talk-draws-one-foe $E 'stand[count > 1 ? bc_next_random(b) % count : 0]' 'stand[bc_next_random(b) % count]'
job talk-first-foe $E 'stand[count > 1 ? bc_next_random(b) % count : 0]' 'stand[0]'
job talk-double-pp $E '    const uint8_t foe = 1 - user.side;
    Position target = {foe, 0};' '    --a->pp[slot];
    const uint8_t foe = 1 - user.side;
    Position target = {foe, 0};'
job talk-called-pp $E 'if (!releasing && !caller) --a->pp[slot];' 'if (!releasing && a->pp[slot]) --a->pp[slot];'
job talk-wakes-late $C '        if (asleep_too) return false;
    } else if (kind == BST_FREEZE)' '        if (asleep_too) { mon->status = BATTLE_CONDITION(BST_SLEEP, BATTLE_CONDITION_COUNTER(mon->status) + 1u); return false; }
    } else if (kind == BST_FREEZE)'
job talk-awake $E 'bc_status_kind(b, a) == BST_SLEEP ? bc_callable_slots(b, a, talk) : 0;' 'bc_callable_slots(b, a, talk);'
job talk-last-is-called $E 'if (battle_limits_enabled(b) && !caller) a->vol.last_move' 'if (battle_limits_enabled(b)) a->vol.last_move'
job talk-own-priority $E 'if (caller && m->priority != caller->priority) {' 'if (0) {'
job talk-asks-pp $C '& ~(BLIM_PP | BLIM_CHOICE)))' '& ~BLIM_CHOICE))'
job talk-asks-choice $C '& ~(BLIM_PP | BLIM_CHOICE)))' '& ~BLIM_PP))'
job talk-ignores-limits $C '& ~(BLIM_PP | BLIM_CHOICE)))' '& 0))'
job talk-torment-late $E '    const uint8_t mask = bc_status_kind(b, a) == BST_SLEEP ?' '    a->vol.last_move = a->move_ids[slot];
    const uint8_t mask = bc_status_kind(b, a) == BST_SLEEP ?'
job talk-silent-failure $E '                                   .condition = BEFF_SLEEP_TALK});' '                                   });'
job talk-keeps-protect $E '    if (!mask) {
        a->vol.protect_uses = 0;' '    if (!mask) {'
job talk-charging $C 'bc_move_has_effect(&x->moves[i], BEFF_CHARGE)))' '0))'
# V26 in an older version, and a format without a reference.
job leak-v25 $P 'if (version < BATTLE_REQUEST_VERSION_RECOVERY || !recovery_valid(m, i)) return false;' \
    'if (!recovery_valid(m, i)) return false;'
job rotation-gate $C 'if (!format) return BI_RECOVERY_FORMAT;' '(void)format;'
wait
echo "planned $planned" > "$out/planned"
} | tee "$out/verdicts"
planned=$(sed 's/planned //' "$out/planned")
caught=$(grep -c '^caught' "$out/verdicts")
echo "e8 mutations: $caught of $planned caught"
[ "$caught" = "$planned" ] && [ "$planned" -gt 0 ]
