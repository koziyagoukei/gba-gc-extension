// Move effect engine of the GameCube battle core.
//
// A move is a list of effect descriptors (battle_protocol.h, request V8/V9).
// Older requests carry one effect byte per move, translated into the same
// descriptors, so every version runs through these handlers.
//
// Order for one action (battle_core.c runs the action checks, this file the move):
//   0. Action checks in battle_core.c: recharge, sleep/freeze, flinch,
//      confusion (self-hit), paralysis. Any of them interrupts the action
//      and cancels a charging move.
//   1. A charging move's first turn spends PP, emits MOVE_USED and CHARGE
//      and ends; its second turn (a forced action) spends no PP.
//   2. PP is spent and MOVE_USED is emitted.
//   3. Targets are resolved for the format (Triple distance, Rotation front).
//   4. A self-only handler (Protect, Substitute) runs once on the user.
//   5. For every target in field order:
//        Protect -> semi-invulnerable -> substitute (status moves) ->
//        accuracy -> type immunity ->
//        damaging move: hits (a substitute takes them until it breaks;
//                       multi-hit stops when the target faints), then drain,
//                       then the remaining effects in list order (chance
//                       rolls per target; target effects need the Pokemon
//                       itself to have been hit and to be standing), then
//                       force-out / pivot;
//        status move:   the effects in list order; NO_EFFECT if none applied.
//   6. Recoil once, from the HP all targets (and substitutes) lost; recharge.
// V19 (docs/items.md 12.4): a single-hit move with several targets hits every
// target first, then runs each target's results (Sturdy / Focus Sash, its
// effects, contact abilities, item checks) in turn, as the reference does;
// earlier requests keep step 5 target by target. The item checks follow the
// reference's move end: per hit of a multi-hit move (the target's status,
// the user's, the target's HP), else per target (the target's status, the
// user's), then after the recoil the user's, the others' HP, and everyone's.
// Faint resolution, replacement and pivot prompts stay in battle_core.c.
// The rules come from the request; the code is an independent implementation.

#include "battle_internal.h"

#include <string.h>

bool bc_move_has_effect(const BattleMove *m, uint8_t kind) {
    for (unsigned i = 0; i < m->effect_count; ++i)
        if (m->effects[i].kind == kind) return true;
    return false;
}

static const BattleEffect *find_effect(const BattleMove *m, uint8_t kind) {
    for (unsigned i = 0; i < m->effect_count; ++i)
        if (m->effects[i].kind == kind) return &m->effects[i];
    return NULL;
}

static void add(BattleMove *m, BattleEffect e) {
    if (m->effect_count < BATTLE_MAX_EFFECTS) m->effects[m->effect_count++] = e;
}

void bc_translate_legacy_effects(BattleMove *m) {
    m->effect_count = 0;
    m->move_flags = 0;
    m->source_effect = 0;
    const uint8_t effect = m->effect;
    if (m->category != BCAT_STATUS && m->power)
        add(m, (BattleEffect){.kind = BEFF_DAMAGE, .arg0 = 1, .arg2 = 1});
    if (effect == BME_FORCE_OUT || effect == BME_FORCE_OUT_ON_HIT) {
        add(m, (BattleEffect){.kind = BEFF_FORCE_OUT});
    } else if (effect == BME_PIVOT) {
        add(m, (BattleEffect){.kind = BEFF_PIVOT});
    } else if (effect >= BME_STAGE_BASE && effect < BME_STATUS_BASE) {
        const int encoded = effect - BME_STAGE_BASE, offset = encoded % 12;
        add(m, (BattleEffect){.kind = BEFF_STAT, .arg0 = (uint8_t)(encoded / 12),
                              .arg1 = (int8_t)(offset < 6 ? offset - 6 : offset - 5)});
    } else if (effect == BME_REFRESH) {
        add(m, (BattleEffect){.kind = BEFF_CURE,
                              .arg0 = 1u << BST_POISON | 1u << BST_TOXIC | 1u << BST_BURN | 1u << BST_PARALYSIS});
    } else if (effect == BME_ELECTRIC_PARALYSIS) {
        add(m, (BattleEffect){.kind = BEFF_STATUS, .arg0 = BST_PARALYSIS, .flags = BEFL_TYPE_CHART});
    } else if (effect > BME_STATUS_BASE && effect <= BME_STATUS_BASE + BST_FROSTBITE) {
        add(m, (BattleEffect){.kind = BEFF_STATUS, .arg0 = effect - BME_STATUS_BASE});
    }
}

bool bc_effects_supported(const BattleRequest *r, const BattleMove *m) {
    if (!battle_move_effects_valid_for(m, r->version)) return false;
    const bool v9 = r->version >= BATTLE_REQUEST_VERSION_VOLATILES;
    if (!v9 && (m->move_flags & ~BMF_V8_MASK)) return false;
    const uint8_t target = m->target & BTARGET_CLASS_MASK;
    for (unsigned i = 0; i < m->effect_count; ++i) {
        const BattleEffect *e = &m->effects[i];
        if (!v9 && e->kind > BEFF_PROTECT) return false;
        if (r->version < BATTLE_REQUEST_VERSION_MODIFIERS && e->kind > BEFF_V12_LAST) return false;
        if (r->version < BATTLE_REQUEST_VERSION_TIMING && (e->flags & BEFL_TIMING_MASK)) return false;
        switch (e->kind) {
        case BEFF_STATUS:
            if (e->arg0 == BST_FROSTBITE && !(r->conditions.flags & BCR_FROSTBITE)) return false;
            if (e->arg0 == BST_FREEZE && (r->conditions.flags & BCR_FROSTBITE)) return false;
            break;
        case BEFF_FORCE_OUT:
        case BEFF_PIVOT:
            // Trainer battles only: the target must have a team to switch in.
            if (r->battle_type != BTYPE_TRAINER || target != BTARGET_SINGLE) return false;
            break;
        case BEFF_PROTECT:
        case BEFF_HEAL:
        case BEFF_SUBSTITUTE:
            if (target != BTARGET_SELF) return false;
            break;
        case BEFF_CHARGE:
            // The charging turn keeps one chosen target.
            if (target != BTARGET_SINGLE) return false;
            break;
        case BEFF_WEATHER:  // V15: a field move, used on no Pokemon (the user stands for the field)
        case BEFF_TERRAIN:  // V16
            if (target != BTARGET_SELF) return false;
            break;
        case BEFF_WEATHER_TYPE:
            if (e->arg2 >= r->type_count) return false;
            break;
        default:
            break;
        }
    }
    return true;
}

// ------------------------------------------------------------- volatile lifetime

// V26 Roost: the Pokemon's own types again. Everything reads Battler.types, so
// giving them back here ends every effect of the change at once.
static void restore_types(Battler *mon) {
    if (!mon->vol.roosted) return;
    mon->vol.roosted = false;
    mon->type_count = mon->entry->mon.type_count;
    mon->types[0] = mon->entry->mon.types[0];
    mon->types[1] = mon->entry->mon.types[1];
}

void bc_volatiles_on(Battler *mon, VolatileEvent event) {
    BattlerVolatiles *v = &mon->vol;
    switch (event) {
    case VOL_TURN_START:
        v->protected_turn = false;
        v->acted = false;
        v->entered = false;
        break;
    case VOL_TURN_END:
        v->flinched = false;
        if (v->recharge) --v->recharge;
        restore_types(mon);
        break;
    case VOL_SWITCH_OUT:  // normal switch, drag and pivot: everything leaves with the battler
    case VOL_FAINT:
        restore_types(mon);
        memset(v, 0, sizeof(*v));
        v->charge_slot = BATTLE_SLOT_NONE;
        break;
    case VOL_SHIFT:       // Triple Shift: same battler, same volatiles
    case VOL_ROTATE:      // Gen 5 rotation: no switch-out reset
        break;
    }
}

void bc_effects_reset_volatiles(Battler *mon) {
    bc_volatiles_on(mon, VOL_SWITCH_OUT);
}

void bc_effects_begin_turn(Battle *b) {
    for (unsigned side = 0; side < 2; ++side)
        for (unsigned i = 0; i < b->sides[side].count; ++i) bc_volatiles_on(&b->sides[side].battlers[i], VOL_TURN_START);
}

void bc_effects_end_turn(Battle *b) {
    for (unsigned side = 0; side < 2; ++side)
        for (unsigned i = 0; i < b->sides[side].count; ++i) bc_volatiles_on(&b->sides[side].battlers[i], VOL_TURN_END);
}

void bc_cancel_charge(Battle *b, Position user, EventLog *log) {
    Battler *mon = bc_mutable_at(b, user);
    if (!mon || mon->vol.charge_slot == BATTLE_SLOT_NONE) return;
    mon->vol.charge_slot = BATTLE_SLOT_NONE;
    mon->vol.semi_invulnerable = BSEMI_NONE;
    bc_emit(log, (BattleEvent){.kind = EV_CHARGE_END, .user = user, .target = user});
}

// ------------------------------------------------------------- action checks

bool bc_confusion_check(Battle *b, Position user, EventLog *log) {
    Battler *mon = bc_mutable_at(b, user);
    if (!mon->vol.confusion) return false;
    if (--mon->vol.confusion == 0) {
        bc_emit(log, (BattleEvent){.kind = EV_CONFUSION_END, .user = user, .target = user});
        return false;
    }
    bc_emit(log, (BattleEvent){.kind = EV_CONFUSED, .user = user, .target = user});
    const BattleVolatileRules *rules = &b->request->volatiles;
    if (bc_next_random(b) % 100u >= rules->confusion_hit_percent) return false;
    bool endured;
    // Typeless physical self-hit with the user's own stages; no random factor,
    // STAB or type; burn only if the rules say so. Substitutes do not take it.
    const unsigned atk = bc_stage_scale(mon->attack, mon->stat_stages[BSTAT_ATK], 2);
    const unsigned def = bc_stage_scale(mon->defense, mon->stat_stages[BSTAT_DEF], 2);
    unsigned damage = (2u * mon->level / 5u + 2u) * rules->confusion_power * atk / (def ? def : 1) / 50u + 2u;
    if ((rules->flags & BVR_CONFUSION_BURN) && bc_status_kind(b, mon) == BST_BURN) damage /= 2;
    if (!damage) damage = 1;
    // Sturdy also holds against the confusion self-hit (Gen 5 rule); so does
    // Focus Sash (V19: the reference's self-hit goes through the same step).
    bool sash = false;
    uint16_t amount = bc_ability_endure(b, user, (uint16_t)(damage > 0xffff ? 0xffff : damage), &endured);
    if (!endured) amount = bc_item_endure(b, user, amount, &sash);
    bc_apply_damage(b, (BattleEvent){.kind = EV_CONFUSION_HIT, .user = user, .target = user}, amount, log);
    if (endured) bc_ability_event(b, log, user, user, bc_ability(b, battle_at(b, user), BABIL_STURDY));
    if (sash) bc_item_endured(b, user, log);
    return true;
}

// ------------------------------------------------------------- handlers

typedef struct {
    Battle *b;
    EventLog *log;
    Position user;
    const BattleMove *move;
    uint16_t id;
    bool spread;
    unsigned lost;   // HP all targets and substitutes lost, for recoil
    bool landed;     // any target was hit
    bool pivot;
    uint8_t struck[2];  // roster indices whose Pokemon (not substitute) this move hit
    bool per_use_done;  // BETIME_PER_USE effects already ran for this use
    bool typeless;      // Struggle: no type chart, no thaw
    bool healed;        // V26: BEFF_HEAL gained HP (Roost changes the type only then)
    unsigned stat_heal; // V26 Strength Sap: what the user regains after the drop (0: nothing)
    bool deferred;      // V19 single-hit spread move: every target is hit first, results after
    bool recoil_first;  // V22 Struggle: its recoil comes with the hit, before the contact step
    bool recoiled;      // ... and has come
    struct {
        bool attempted, landed, struck, sturdy, sash;
        uint8_t effectiveness;
        unsigned lost;
    } hit[2][BC_MAX_ACTIVE];  // per target position, between the two passes of a deferred move
    BcTargetHit target[2][BC_MAX_ACTIVE];  // V23: what the move did to each target, for its end
} MoveContext;

static Position subject(const MoveContext *c, const BattleEffect *e, Position target) {
    return e->who == BWHO_USER ? c->user : target;
}

static bool same(Position a, Position b) { return a.side == b.side && a.slot == b.slot; }

// A chance roll (Serene Grace scales it; 100 or more always succeeds, still drawn).
static bool roll(MoveContext *c, const BattleEffect *e) {
    return !e->chance || bc_next_random(c->b) % 100u < bc_ability_chance(c->b, c->user, e->chance);
}

// An ability stopped an effect on another battler: shown for a certain
// effect (status moves, certain effects of a hit), silent for a chance.
static bool blocked(MoveContext *c, const BattleEffect *e, Position target, const BattleAbilityHook *a) {
    if (!a || same(target, c->user)) return false;
    if (!e->chance) bc_ability_block(c->b, c->log, target, c->user, a);
    return true;
}

static bool apply_stat(MoveContext *c, const BattleEffect *e, Position target) {
    Battler *mon = bc_mutable_at(c->b, target);
    if (e->arg1 < 0 && blocked(c, e, target, bc_ability_drop_immunity(c->b, target, e->arg0))) return !e->chance;
    int stage = mon->stat_stages[e->arg0] + e->arg1;
    if (stage < -6) stage = -6;
    if (stage > 6) stage = 6;
    if (stage == mon->stat_stages[e->arg0]) return false;
    mon->stat_stages[e->arg0] = (int8_t)stage;
    bc_emit(c->log, (BattleEvent){.kind = EV_STAGE, .user = c->user, .target = target, .move_id = c->id,
                                  .stat = e->arg0, .stage = (int8_t)stage});
    return true;
}

void bc_set_status(Battle *b, Position source, Position target, uint8_t kind, uint16_t move_id, EventLog *log) {
    Battler *mon = bc_mutable_at(b, target);
    const BattleConditionRules *rules = &b->request->conditions;
    const unsigned counter = kind == BST_SLEEP ?
        rules->sleep_min + bc_next_random(b) % (rules->sleep_max - rules->sleep_min + 1u) : 0;
    mon->status = BATTLE_CONDITION(kind, counter);
    mon->sleep_start = (uint8_t)counter;
    bc_emit(log, (BattleEvent){.kind = EV_STATUS, .user = source, .target = target, .move_id = move_id,
                               .condition = kind});
    bc_ability_status_set(b, source, target, kind, move_id, log);
    // V19: the holder's status berry, at once (after Synchronize gave the
    // status back, whose own berry has acted already).
    bc_item_status_check(b, target, log);
}

// V16: a terrain kept an effect off the Pokemon: shown for a certain effect,
// silent for a chance (as an ability's block).
static bool terrain_blocked(MoveContext *c, const BattleEffect *e, Position target, uint8_t terrain) {
    if (!e->chance)
        bc_emit(c->log, (BattleEvent){.kind = EV_TERRAIN_BLOCK, .user = c->user, .target = target, .move_id = c->id,
                                      .condition = terrain});
    return !e->chance;
}

// The reference's order (CanSetNonVolatileStatus): the status already there,
// the type, Electric Terrain for sleep, the target's ability, then Misty
// Terrain for any status.
static bool apply_status(MoveContext *c, const BattleEffect *e, Position target) {
    Battler *mon = bc_mutable_at(c->b, target);
    const BattleConditionRules *rules = &c->b->request->conditions;
    const uint8_t kind = e->arg0;
    uint8_t terrain;
    if (mon->status || bc_immune_to_status(rules, mon, kind) ||
        ((e->flags & BEFL_TYPE_CHART) && !bc_effectiveness(c->b, battle_at(c->b, c->user), c->move->type, mon)) ||
        ((kind == BST_FREEZE || kind == BST_FROSTBITE) && bc_weather_prevents_freeze(c->b)))
        return false;
    if (kind == BST_SLEEP && (terrain = bc_terrain_prevents(c->b, mon, BTKF_NO_SLEEP)))
        return terrain_blocked(c, e, target, terrain);
    if (blocked(c, e, target, bc_ability_status_immunity(c->b, target, kind))) return !e->chance;
    if ((terrain = bc_terrain_prevents(c->b, mon, BTKF_NO_STATUS))) return terrain_blocked(c, e, target, terrain);
    bc_set_status(c->b, c->user, target, kind, c->id, c->log);
    return true;
}

static bool apply_cure(MoveContext *c, const BattleEffect *e, Position target) {
    Battler *mon = bc_mutable_at(c->b, target);
    const uint8_t kind = bc_status_kind(c->b, mon);
    if (!kind || !(e->arg0 & (1u << kind))) return false;
    bc_cure_status(mon, (BattleEvent){.user = c->user, .target = target, .move_id = c->id}, c->log);
    return true;
}

static bool restore(MoveContext *c, Position target, unsigned amount, EventKind kind) {
    return bc_restore_hp(c->b, (BattleEvent){.kind = kind, .user = c->user, .target = target, .move_id = c->id},
                         amount, c->log) != 0;
}

static void fail(MoveContext *c, Position target) {
    bc_emit(c->log, (BattleEvent){.kind = EV_FAIL, .user = c->user, .target = target, .move_id = c->id});
}

static bool apply_heal(MoveContext *c, const BattleEffect *e, Position target) {
    const Battler *mon = battle_at(c->b, target);
    unsigned num = e->arg0, den = e->arg2;
    bc_weather_heal_fraction(c->b, c->move, &num, &den);  // V15 (Moonlight in sun)
    c->healed = restore(c, target, (unsigned)mon->max_hp * num / den, EV_HEAL);
    if (!c->healed) fail(c, target);
    return true;  // a failure message is the result
}

// V15: the shared weather change; the same weather again (or a locked one) fails.
static bool apply_weather(MoveContext *c, const BattleEffect *e) {
    if (bc_weather_set(c->b, c->user, FSRC_MOVE, e->arg0, e->arg2, c->log) != WEATHER_SET) fail(c, c->user);
    return true;  // a failure message is the result
}

// V16: the shared terrain change; the same terrain again fails.
static bool apply_terrain(MoveContext *c, const BattleEffect *e) {
    if (bc_terrain_set(c->b, c->user, FSRC_MOVE, e->arg0, e->arg2, c->log) != WEATHER_SET) fail(c, c->user);
    return true;
}

// CanBeConfused: already confused, Misty Terrain (V16), then Own Tempo.
static bool apply_confuse(MoveContext *c, const BattleEffect *e, Position target) {
    Battler *mon = bc_mutable_at(c->b, target);
    if (mon->vol.confusion) return false;
    const uint8_t terrain = bc_terrain_prevents(c->b, mon, BTKF_NO_CONFUSION);
    if (terrain) return terrain_blocked(c, e, target, terrain);
    if (blocked(c, e, target, bc_ability_volatile_immunity(c->b, target, BABIL_VOL_CONFUSION))) return !e->chance;
    const BattleVolatileRules *rules = &c->b->request->volatiles;
    mon->vol.confusion = (uint8_t)(rules->confusion_min +
                                   bc_next_random(c->b) % (rules->confusion_max - rules->confusion_min + 1u));
    bc_emit(c->log, (BattleEvent){.kind = EV_CONFUSE, .user = c->user, .target = target, .move_id = c->id});
    return true;
}

static bool apply_flinch(MoveContext *c, const BattleEffect *e, Position target) {
    Battler *mon = bc_mutable_at(c->b, target);
    // Only an action still to come this turn can be lost.
    if (mon->vol.acted || mon->vol.flinched) return false;
    if (blocked(c, e, target, bc_ability_volatile_immunity(c->b, target, BABIL_VOL_FLINCH))) return !e->chance;
    mon->vol.flinched = true;
    return true;
}

static bool apply_substitute(MoveContext *c, Position target) {
    Battler *mon = bc_mutable_at(c->b, target);
    unsigned cost = mon->max_hp / c->b->request->volatiles.substitute_divisor;
    if (!cost) cost = 1;
    if (mon->vol.substitute_hp || mon->hp <= cost) {
        fail(c, target);
        return true;
    }
    mon->hp = (uint16_t)(mon->hp - cost);
    mon->vol.substitute_hp = (uint16_t)cost;
    bc_emit(c->log, (BattleEvent){.kind = EV_SUBSTITUTE, .user = c->user, .target = target, .move_id = c->id,
                                  .amount = (uint16_t)cost, .hp_after = mon->hp});
    return true;
}

// V24 (Cmd_settaunt, Cmd_trysetencore, Cmd_disablelastusedattack,
// Cmd_settorment): the limit on the target, or a failure. The timer is the
// measured one, one less for Taunt and Encore if the target has not acted yet
// this turn. Encore and Disable take the target's last move that ran; it must
// still be in a slot with PP (Struggle never is), Encore not on a move it
// cannot hold (BMF_NO_ENCORE). None of the four refreshes itself.
static bool apply_limit(MoveContext *c, const BattleEffect *e, Position target) {
    Battler *mon = bc_mutable_at(c->b, target);
    BattlerVolatiles *v = &mon->vol;
    const uint8_t turns = (uint8_t)(e->arg2 + (v->acted ? 0 : e->arg1));
    unsigned slot = 0;
    while (slot < 4 && !(v->last_move && mon->move_ids[slot] == v->last_move)) ++slot;
    const bool last = slot < 4 && mon->pp[slot];
    uint16_t held = 0;
    bool set = false;
    switch (e->arg0) {
    case BLIMIT_TAUNT:
        if ((set = !v->taunt_turns)) v->taunt_turns = turns;
        break;
    case BLIMIT_ENCORE:
        if ((set = last && !v->encore_move && !(mon->moves[slot].move_flags & BMF_NO_ENCORE))) {
            held = v->encore_move = v->last_move;
            v->encore_slot = (uint8_t)slot;
            v->encore_turns = turns;
        }
        break;
    case BLIMIT_DISABLE:
        if ((set = last && !v->disable_move)) {
            held = v->disable_move = v->last_move;
            v->disable_turns = turns;
        }
        break;
    case BLIMIT_TORMENT:
        if ((set = !v->torment)) v->torment = true;
        break;
    default:
        break;
    }
    if (!set) {
        fail(c, target);
        return true;  // a failure message is the result
    }
    bc_emit(c->log, (BattleEvent){.kind = EV_LIMIT_START, .user = c->user, .target = target, .move_id = c->id,
                                  .condition = e->arg0, .amount = turns, .limit_move = held});
    return true;
}

// V24: the end-of-turn phases, each for every Pokemon in order
// (HandleEndTurnTaunt, _Torment, _Encore, _Disable). Torment from the move has
// no timer in the target build, so its phase changes nothing. Encore and
// Disable end silently if the move is no longer known; Encore also ends when
// its move has no PP left.
void bc_limits_end_turn(Battle *b, const Position *order, unsigned count, EventLog *log) {
    static const uint8_t phases[] = {BLIMIT_TAUNT, BLIMIT_TORMENT, BLIMIT_ENCORE, BLIMIT_DISABLE};
    for (unsigned p = 0; p < sizeof phases; ++p) {
        const uint8_t kind = phases[p];
        for (unsigned i = 0; i < count; ++i) {
            Battler *mon = bc_mutable_at(b, order[i]);
            if (!mon || mon->fainted) continue;
            BattlerVolatiles *v = &mon->vol;
            uint16_t held = 0;
            bool ended = false;
            if (kind == BLIMIT_TAUNT) {
                ended = v->taunt_turns && --v->taunt_turns == 0;
            } else if (kind == BLIMIT_ENCORE && v->encore_turns) {
                held = v->encore_move;
                if (v->encore_slot >= 4 || mon->move_ids[v->encore_slot] != v->encore_move) {
                    v->encore_move = 0, v->encore_turns = 0;
                } else if (--v->encore_turns == 0 || !mon->pp[v->encore_slot]) {
                    v->encore_move = 0, v->encore_turns = 0;
                    ended = true;
                }
            } else if (kind == BLIMIT_DISABLE && v->disable_turns) {
                held = v->disable_move;
                unsigned slot = 0;
                while (slot < 4 && mon->move_ids[slot] != v->disable_move) ++slot;
                if (slot == 4) v->disable_move = 0, v->disable_turns = 0;
                else if (--v->disable_turns == 0) v->disable_move = 0, ended = true;
            }
            if (ended)
                bc_emit(log, (BattleEvent){.kind = EV_LIMIT_END, .user = order[i], .target = order[i],
                                           .condition = kind, .limit_move = held});
        }
    }
}

// V26 Roost: after its heal the user is without type arg0 until the end of the
// turn; a Pokemon of that type alone becomes type arg2.
static bool apply_roost(MoveContext *c, const BattleEffect *e, Position target) {
    Battler *mon = bc_mutable_at(c->b, target);
    if (!c->healed || !bc_has_type(mon, e->arg0)) return false;
    uint8_t left = e->arg2;
    for (unsigned i = 0; i < mon->type_count; ++i)
        if (mon->types[i] != e->arg0) left = mon->types[i];
    mon->types[0] = mon->types[1] = left;
    mon->type_count = 1;
    mon->vol.roosted = true;
    return true;
}

// V26 Rest. The reference's order: already asleep (only when Sleep Talk calls
// it), full HP, the user's own ability, then Electric and Misty Terrain; a
// failure changes nothing. Then sleep in place of any other status, nothing
// drawn, and the heal. The holder's status berry acts in the move's end.
static bool apply_rest(MoveContext *c, const BattleEffect *e) {
    Battler *mon = bc_mutable_at(c->b, c->user);
    const BattleAbilityHook *a;
    uint8_t terrain;
    if (bc_status_kind(c->b, mon) == BST_SLEEP || mon->hp >= mon->max_hp) {
        fail(c, c->user);
    } else if ((a = bc_ability_status_immunity(c->b, c->user, BST_SLEEP))) {
        bc_ability_block(c->b, c->log, c->user, c->user, a);
    } else if ((terrain = bc_terrain_prevents(c->b, mon, BTKF_NO_SLEEP)) ||
               (terrain = bc_terrain_prevents(c->b, mon, BTKF_NO_STATUS))) {
        terrain_blocked(c, e, c->user, terrain);
    } else {
        mon->status = BATTLE_CONDITION(BST_SLEEP, e->arg2);
        mon->sleep_start = e->arg2;
        bc_emit(c->log, (BattleEvent){.kind = EV_STATUS, .user = c->user, .target = c->user, .move_id = c->id,
                                      .condition = BST_SLEEP});
        restore(c, c->user, mon->max_hp, EV_HEAL);
    }
    return true;
}

// V26 Wish: for the user's position. One at a time: a second fails until the first is due.
static bool apply_wish(MoveContext *c, const BattleEffect *e) {
    BattleWish *w = &c->b->wish[c->user.side][c->user.slot];
    if (w->turns) {
        fail(c, c->user);
        return true;
    }
    *w = (BattleWish){.turns = (uint8_t)e->arg1, .move_id = c->id,
                      .amount = (uint16_t)((unsigned)battle_at(c->b, c->user)->max_hp * e->arg0 / e->arg2)};
    return true;
}

// V26 Pain Split: both get the average, rounded down (each up to its max HP).
// Not a hit: nothing that answers one is told of it; the move end's HP berry
// checks run as after any move.
static bool apply_pain_split(MoveContext *c, Position target) {
    const unsigned average = ((unsigned)battle_at(c->b, c->user)->hp + battle_at(c->b, target)->hp) / 2u;
    bc_share_hp(c->b, (BattleEvent){.kind = EV_HP_SHARE, .user = c->user, .target = c->user, .move_id = c->id},
                average, c->log);
    bc_share_hp(c->b, (BattleEvent){.kind = EV_HP_SHARE, .user = c->user, .target = target, .move_id = c->id},
                average, c->log);
    return true;
}

// V26 Strength Sap, before its drop: the stat itself with its stage, without
// status, items or abilities. At the lowest stage the move fails (the drop
// then changes nothing). The heal follows the drop (status_target), whether or
// not an ability kept the stat.
static bool apply_stat_heal(MoveContext *c, const BattleEffect *e, Position target) {
    const Battler *mon = battle_at(c->b, target);
    if (mon->stat_stages[e->arg0] <= -6) fail(c, target);
    else c->stat_heal = bc_stage_scale(mon->attack, mon->stat_stages[e->arg0], 2);
    return true;
}

// V26 Leech Seed: not on type arg0 (no effect), not twice (fails).
static bool apply_seed(MoveContext *c, const BattleEffect *e, Position target) {
    Battler *mon = bc_mutable_at(c->b, target);
    if (bc_has_type(mon, e->arg0)) return false;
    if (mon->vol.seed_divisor) {
        fail(c, target);
        return true;
    }
    mon->vol.seed_divisor = e->arg2;
    mon->vol.seed_source = c->user;
    mon->vol.seed_move = c->id;
    return true;
}

// Every position's Wish counts down; a due one is used up and heals whoever
// stands there, in Speed order (an empty position gets nothing).
void bc_wish_end_turn(Battle *b, const Position *order, unsigned count, EventLog *log) {
    bool due[2][BC_MAX_ACTIVE] = {{false}};
    for (uint8_t side = 0; side < 2; ++side)
        for (uint8_t slot = 0; slot < BC_MAX_ACTIVE; ++slot)
            due[side][slot] = b->wish[side][slot].turns && --b->wish[side][slot].turns == 0;
    for (unsigned i = 0; i < count; ++i) {
        const Position p = order[i];
        if (!due[p.side][p.slot]) continue;
        const BattleWish *w = &b->wish[p.side][p.slot];
        bc_restore_hp(b, (BattleEvent){.kind = EV_HEAL, .user = p, .target = p, .move_id = w->move_id,
                                        .condition = BEFF_WISH}, w->amount, log);
    }
}

// Each seeded Pokemon in Speed order: its loss (it may faint), its HP berry,
// then the heal of whoever stands in the seeder's position, by the whole part
// even if less HP was left. Nobody there: nothing happens this turn.
void bc_seed_end_turn(Battle *b, const Position *order, unsigned count, EventLog *log) {
    for (unsigned i = 0; i < count; ++i) {
        const Position p = order[i];
        const Battler *mon = battle_at(b, p);
        if (!mon || mon->fainted || !mon->vol.seed_divisor) continue;
        const Position source = mon->vol.seed_source;
        const uint16_t move_id = mon->vol.seed_move;  // a faint clears them
        const Battler *seeder = battle_at(b, source);
        if (!seeder || seeder->fainted) continue;
        unsigned amount = mon->max_hp / mon->vol.seed_divisor;
        if (!amount) amount = 1;
        bc_apply_damage(b, (BattleEvent){.kind = EV_RESIDUAL, .user = source, .target = p, .move_id = move_id,
                                          .condition = BEFF_SEED},
                        (uint16_t)amount, log);
        bc_item_hp_check(b, p, log);
        bc_restore_hp(b, (BattleEvent){.kind = EV_DRAIN, .user = source, .target = source, .move_id = move_id,
                                        .condition = BEFF_SEED}, amount, log);
    }
}

// One effect of a status move or a secondary effect of a landed hit.
static bool apply(MoveContext *c, const BattleEffect *e, Position target) {
    const Position who = subject(c, e, target);
    const Battler *mon = battle_at(c->b, who);
    if (!mon || mon->fainted) return false;
    switch (e->kind) {
    case BEFF_STAT: return apply_stat(c, e, who);
    case BEFF_STATUS: return apply_status(c, e, who);
    case BEFF_CURE: return apply_cure(c, e, who);
    case BEFF_HEAL: return apply_heal(c, e, who);
    case BEFF_FORCE_OUT: return bc_drag_out(c->b, who, c->log);
    case BEFF_PIVOT: c->pivot = true; return true;
    case BEFF_CONFUSE: return apply_confuse(c, e, who);
    case BEFF_FLINCH: return apply_flinch(c, e, who);
    case BEFF_SUBSTITUTE: return apply_substitute(c, who);
    case BEFF_WEATHER: return apply_weather(c, e);
    case BEFF_TERRAIN: return apply_terrain(c, e);
    case BEFF_LIMIT: return apply_limit(c, e, who);
    case BEFF_ROOST: return apply_roost(c, e, who);
    case BEFF_REST: return apply_rest(c, e);
    case BEFF_WISH: return apply_wish(c, e);
    case BEFF_PAIN_SPLIT: return apply_pain_split(c, target);
    case BEFF_STAT_HEAL: return apply_stat_heal(c, e, target);
    case BEFF_SEED: return apply_seed(c, e, who);
    default: return false;  // passive kinds (modifiers, weather rules) act elsewhere
    }
}

static unsigned roll_hits(Battle *b, const BattleEffect *d) {
    if (d->arg0 == d->arg2) return d->arg0;
    switch (d->arg1) {
    case BHITS_2TO5_GEN5: {  // 35% / 35% / 15% / 15%
        const unsigned r = bc_next_random(b) % 20u;
        return r < 7 ? 2 : r < 14 ? 3 : r < 17 ? 4 : 5;
    }
    case BHITS_2TO5_GEN1: {  // 37.5% / 37.5% / 12.5% / 12.5%
        const unsigned r = bc_next_random(b) % 8u;
        return r < 3 ? 2 : r < 6 ? 3 : r < 7 ? 4 : 5;
    }
    default:
        return d->arg0 + bc_next_random(b) % (unsigned)(d->arg2 - d->arg0 + 1);
    }
}

static bool behind_substitute(const MoveContext *c, Position target) {
    return !same(target, c->user) && battle_at(c->b, target)->vol.substitute_hp &&
           !(c->move->move_flags & BMF_IGNORES_SUBSTITUTE) && !bc_ability_passes_substitute(c->b, c->user);
}

// Semi-invulnerable targets: only moves flagged for that state reach them.
static bool out_of_reach(const MoveContext *c, Position target) {
    if (same(target, c->user) || bc_sure_hit(c->b, c->user, c->move) || bc_ability_sure_hit(c->b, c->user, target))
        return false;
    switch (battle_at(c->b, target)->vol.semi_invulnerable) {
    case BSEMI_AIR: return !(c->move->move_flags & (BMF_HITS_AIRBORNE | BMF_DOUBLE_AIRBORNE));
    case BSEMI_UNDERGROUND: return !(c->move->move_flags & (BMF_HITS_UNDERGROUND | BMF_DOUBLE_UNDERGROUND));
    default: return false;
    }
}

static bool doubled(const MoveContext *c, const Battler *target) {
    return (target->vol.semi_invulnerable == BSEMI_AIR && (c->move->move_flags & BMF_DOUBLE_AIRBORNE)) ||
           (target->vol.semi_invulnerable == BSEMI_UNDERGROUND && (c->move->move_flags & BMF_DOUBLE_UNDERGROUND));
}

static unsigned timing_of(const BattleEffect *e) {
    const unsigned t = BATTLE_EFFECT_TIMING(e);
    return t == BETIME_DEFAULT ? BETIME_PER_TARGET : t;
}

// Secondary effects of a damaging move, i.e. everything except the kinds
// with fixed handling (damage, drain, recoil, recharge, charge, pivot, drag)
// and the passive V13 modifiers, which act inside the damage calculation.
static bool is_secondary(const BattleEffect *e) {
    switch (e->kind) {
    case BEFF_DAMAGE: case BEFF_DRAIN: case BEFF_RECOIL: case BEFF_RECHARGE:
    case BEFF_CHARGE: case BEFF_PIVOT: case BEFF_FORCE_OUT: case BEFF_MODIFIER:
    case BEFF_WEATHER_ACCURACY: case BEFF_WEATHER_TYPE: case BEFF_WEATHER_HEAL:
        return false;
    default:
        return true;
    }
}

// One secondary effect on its target: the target must have been struck and be
// standing; Shield Dust stops a chance effect before its roll.
static void secondary(MoveContext *c, const BattleEffect *e, Position target, bool struck) {
    if (e->who == BWHO_TARGET && (!struck || battle_at(c->b, target)->fainted)) return;
    if (e->who == BWHO_TARGET && e->chance && bc_ability_shields(c->b, target)) return;
    if (roll(c, e)) apply(c, e, target);
}

// Runs the secondary effects with one timing for one target (or for the
// user alone with AFTER_MOVE / PER_USE).
static void run_secondaries(MoveContext *c, unsigned timing, Position target, bool struck) {
    for (unsigned i = 0; i < c->move->effect_count; ++i) {
        const BattleEffect *e = &c->move->effects[i];
        if (is_secondary(e) && timing_of(e) == timing) secondary(c, e, target, struck);
    }
}

// V21 (M4-B1c-1b-fix, docs/shell-bell.md 12): the drain is the strike's own
// effect, before the contact abilities. The reference drains in the hit script
// (MOVE_EFFECT_ABSORB, HandleSetEffectAbsorb: this strike's moveDamage *
// percent / 100, at least 1, the attacker alive) and runs Rough Skin, Iron
// Barbs and the contact statuses later, at MOVEEND_ABILITIES. V20 and older
// keep the drain in the target's results, after the contact abilities.
static bool drain_per_strike(const MoveContext *c) {
    return c->b->request->version >= BATTLE_REQUEST_VERSION_AFTER_MOVE_HEAL;
}
static void strike_drain(MoveContext *c, unsigned taken) {
    if (!taken) return;
    for (unsigned i = 0; i < c->move->effect_count; ++i)
        if (c->move->effects[i].kind == BEFF_DRAIN) restore(c, c->user, taken * c->move->effects[i].arg0 / 100u, EV_DRAIN);
}

// V22 Struggle: its recoil (MOVE_EFFECT_RECOIL_HP_25 in the hit script) before the move end.
static void struggle_recoil(MoveContext *c) {
    if (!c->recoil_first || c->recoiled) return;
    c->recoiled = true;
    bc_struggle_recoil(c->b, c->user, c->log);
}

// What follows a hit on the Pokemon itself: Sturdy or Focus Sash (V19), the
// per-hit effects, V21 the strike's drain (`taken`, 0 before V21), V22
// Struggle's recoil, then contact abilities and the holder's contact-hit
// (V22) or target-hit (V23, with the strike's `effectiveness`) item
// (MOVEEND_ABILITIES, then MOVEEND_ITEM_EFFECTS_TARGET).
static void hit_aftermath(MoveContext *c, Position target, bool sturdy, bool sash, unsigned taken,
                          uint8_t effectiveness) {
    Battle *b = c->b;
    if (sturdy) bc_ability_event(b, c->log, target, target, bc_ability(b, battle_at(b, target), BABIL_STURDY));
    if (sash) bc_item_endured(b, target, c->log);
    run_secondaries(c, BETIME_PER_HIT, target, true);
    strike_drain(c, taken);
    struggle_recoil(c);
    bc_ability_contact(b, c->user, target, c->move, c->id, c->log);
    bc_item_contact_hit(b, c->user, target, c->move, c->log);
    bc_item_target_hit(b, target, effectiveness, c->log);
}

// A Fire hit thaws a frozen target (BCR_THAW_ON_FIRE_HIT); `ev` is the hit's event.
static void thaw(MoveContext *c, Position target, bool struck, BattleEvent ev) {
    const Battler *defender = battle_at(c->b, target);
    if (struck && !c->typeless && !defender->fainted && bc_status_kind(c->b, defender) == BST_FREEZE &&
        (c->b->request->conditions.flags & BCR_THAW_ON_FIRE_HIT) && c->move->type == c->b->request->conditions.fire_type)
        bc_cure_status(bc_mutable_at(c->b, target), ev, c->log);
}

// V19, between the hits of a multi-hit move (the reference's move end per
// hit): the target's status, the user's checks, then the target's HP.
static void per_hit_items(MoveContext *c, Position target) {
    if (!bc_items_consumable(c->b)) return;
    bc_item_status_check(c->b, target, c->log);
    bc_items_actor_check(c->b, c->user, c->log);
    bc_item_hp_check(c->b, target, c->log);
}

// Damage for one target. Returns the HP the target and its substitute lost;
// *struck tells whether the Pokemon itself took a hit.
static unsigned strike(MoveContext *c, const BattleEffect *damage, Position target, bool *landed, bool *struck) {
    Battle *b = c->b;
    BattleEvent ev = {.user = c->user, .target = target, .move_id = c->id};
    *landed = *struck = false;
    if (bc_missed(b, c->user, target, c->move)) {
        ev.kind = EV_MISS;
        bc_emit(c->log, ev);
        return 0;
    }
    unsigned lost = 0, hits = 0;
    BcTargetHit *record = &c->target[target.side][target.slot];
    record->mon = battle_at(b, target);
    unsigned total = damage->arg2 > 1 ? 0 : 1;  // multi-hit counts are rolled after the first damage roll
    const bool twice = doubled(c, battle_at(b, target));
    for (unsigned h = 0; ; ++h) {
        const Battler *defender = battle_at(b, target);
        const bool fx = bc_fixed_point(b);
        uint16_t amount = bc_calculate_damage(b, battle_at(b, c->user), c->move, defender,
                                              85u + bc_next_random(b) % 16u, c->typeless,
                                              (c->spread ? BCD_SPREAD : 0u) | (twice ? BCD_DOUBLED : 0u),
                                              &ev.effectiveness);
        if (!ev.effectiveness) {
            ev.kind = EV_NO_EFFECT;
            bc_emit(c->log, ev);
            return 0;
        }
        if (!total) total = roll_hits(b, damage);
        if (c->spread && !fx) {
            amount = (uint16_t)(amount * 3u / 4u);
            if (!amount) amount = 1;
        }
        if (twice && !fx) amount = (uint16_t)(amount > 0x7fff ? 0xffff : amount * 2u);
        ++hits;
        *landed = true;
        if (behind_substitute(c, target)) {
            Battler *mon = bc_mutable_at(b, target);
            const uint16_t taken = amount < mon->vol.substitute_hp ? amount : mon->vol.substitute_hp;
            mon->vol.substitute_hp = (uint16_t)(mon->vol.substitute_hp - taken);
            lost += taken;
            record->substitute = true;
            bc_emit(c->log, (BattleEvent){.kind = EV_SUBSTITUTE_HIT, .user = c->user, .target = target,
                                          .move_id = c->id, .amount = taken, .hp_after = mon->vol.substitute_hp,
                                          .effectiveness = ev.effectiveness});
            if (!mon->vol.substitute_hp)
                bc_emit(c->log, (BattleEvent){.kind = EV_SUBSTITUTE_BREAK, .user = c->user, .target = target,
                                              .move_id = c->id});
            if (drain_per_strike(c) && !c->deferred) strike_drain(c, taken);  // V21: what the substitute took
            if (!mon->vol.substitute_hp) {
                if (!(b->request->volatiles.flags & BVR_SUBSTITUTE_MULTI_HIT_CONTINUES)) {
                    if (damage->arg2 > 1) per_hit_items(c, target);
                    break;
                }
            }
        } else {
            const uint16_t before = defender->hp;
            bool endured, sash = false;
            amount = bc_ability_endure(b, target, amount, &endured);
            if (!endured) amount = bc_item_endure(b, target, amount, &sash);  // V19 Focus Sash, after Sturdy
            ev.kind = EV_DAMAGE;
            bc_apply_damage(b, ev, amount, c->log);
            const unsigned taken = before - battle_at(b, target)->hp;
            lost += taken;
            *struck = true;
            record->body = true;
            record->hp_lost += taken;
            if (c->deferred) {
                c->hit[target.side][target.slot].sturdy = endured;
                c->hit[target.side][target.slot].sash = sash;
            } else {
                hit_aftermath(c, target, endured, sash, drain_per_strike(c) ? taken : 0, ev.effectiveness);
            }
        }
        if (damage->arg2 > 1) per_hit_items(c, target);
        // A multi-hit move stops when the target or the user is down.
        if (h + 1 >= total || battle_at(b, target)->fainted || battle_at(b, c->user)->fainted) break;
    }
    if (total > 1)
        bc_emit(c->log, (BattleEvent){.kind = EV_MULTI_HIT, .user = c->user, .target = target, .move_id = c->id,
                                      .amount = (uint16_t)hits});
    if (!c->deferred) thaw(c, target, *struck, ev);
    else c->hit[target.side][target.slot].effectiveness = ev.effectiveness;
    return lost;
}

// The facts of a move for its end (the origin aside).
static void move_end(const MoveContext *c, BcMoveEnd *end) {
    *end = (BcMoveEnd){.landed = c->landed, .lost = c->lost, .category = c->move->category};
    memcpy(end->target, c->target, sizeof end->target);
}

static bool blocked_by_protect(MoveContext *c, Position target) {
    if (same(target, c->user)) return false;
    if (!battle_at(c->b, target)->vol.protected_turn || (c->move->move_flags & BMF_IGNORES_PROTECT)) return false;
    bc_emit(c->log, (BattleEvent){.kind = EV_PROTECTED, .user = c->user, .target = target, .move_id = c->id});
    return true;
}

static bool evaded(MoveContext *c, Position target) {
    if (!out_of_reach(c, target)) return false;
    bc_emit(c->log, (BattleEvent){.kind = EV_MISS, .user = c->user, .target = target, .move_id = c->id});
    return true;
}

// The hit on one target. V16: Psychic Terrain comes before Protect (the
// reference's target-failure order). Returns false if it never got there.
static bool damaging_hit(MoveContext *c, const BattleEffect *damage, Position target) {
    if (bc_terrain_blocks_move(c->b, c->user, target, c->move, c->id, c->log) ||
        blocked_by_protect(c, target) || evaded(c, target) ||
        bc_ability_blocks_move(c->b, c->user, target, c->move, c->typeless, c->id, c->log)) return false;
    bool landed, struck;
    const uint8_t index = c->b->sides[target.side].active[target.slot];
    const unsigned lost = strike(c, damage, target, &landed, &struck);
    if (struck) c->struck[target.side] |= (uint8_t)(1u << index);
    c->hit[target.side][target.slot].landed = landed;
    c->hit[target.side][target.slot].struck = struck;
    c->hit[target.side][target.slot].lost = lost;
    return true;
}

// The results for one target after its hit.
static void damaging_results(MoveContext *c, const BattleEffect *damage, Position target) {
    const bool landed = c->hit[target.side][target.slot].landed, struck = c->hit[target.side][target.slot].struck;
    const unsigned lost = c->hit[target.side][target.slot].lost;
    // V21: a deferred (single-hit spread) target's drain before its contact abilities.
    const bool early_drain = c->deferred && landed && drain_per_strike(c);
    if (early_drain && !struck) strike_drain(c, lost);  // a substitute took it: no contact ability
    if (c->deferred && struck) {
        hit_aftermath(c, target, c->hit[target.side][target.slot].sturdy, c->hit[target.side][target.slot].sash,
                      early_drain ? lost : 0, c->hit[target.side][target.slot].effectiveness);
        thaw(c, target, struck, (BattleEvent){.kind = EV_DAMAGE, .user = c->user, .target = target, .move_id = c->id,
                                              .effectiveness = c->hit[target.side][target.slot].effectiveness});
    }
    if (!landed) return;
    c->landed = true;
    c->lost += lost;
    // In list order: drain, the per-target secondaries (the V8/V9 default),
    // pivot and drag. ON_DAMAGE secondaries need the Pokemon's own HP to drop.
    for (unsigned i = 0; i < c->move->effect_count; ++i) {
        const BattleEffect *e = &c->move->effects[i];
        switch (e->kind) {
        case BEFF_DRAIN:  // from the HP the target or its substitute lost (V21: per strike, done already)
            if (lost && !drain_per_strike(c)) restore(c, c->user, lost * e->arg0 / 100u, EV_DRAIN);
            break;
        case BEFF_PIVOT:
            apply(c, e, target);
            break;
        case BEFF_FORCE_OUT:
            if (struck) apply(c, e, target);
            break;
        default:
            if (!is_secondary(e)) break;
            if (timing_of(e) == BETIME_PER_TARGET || (timing_of(e) == BETIME_ON_DAMAGE && struck))
                secondary(c, e, target, struck);
            break;
        }
    }
    // Once per use, as soon as the move first lands (before later targets).
    if (!c->per_use_done) {
        c->per_use_done = true;
        run_secondaries(c, BETIME_PER_USE, c->user, true);
    }
    // V19, the target's move end (a multi-hit move had it per hit): its
    // status (confusion), then the user's checks.
    if (damage->arg2 == 1 && bc_items_consumable(c->b)) {
        bc_item_status_check(c->b, target, c->log);
        bc_items_actor_check(c->b, c->user, c->log);
    }
}

static void damaging_target(MoveContext *c, const BattleEffect *damage, Position target) {
    if (damaging_hit(c, damage, target)) damaging_results(c, damage, target);
}

static void status_target(MoveContext *c, Position target) {
    if (bc_terrain_blocks_move(c->b, c->user, target, c->move, c->id, c->log) ||
        blocked_by_protect(c, target) || evaded(c, target) ||
        bc_ability_blocks_move(c->b, c->user, target, c->move, false, c->id, c->log)) return;
    if (behind_substitute(c, target)) {
        fail(c, target);
        return;
    }
    BattleEvent ev = {.kind = EV_NO_EFFECT, .user = c->user, .target = target, .move_id = c->id};
    if (bc_missed(c->b, c->user, target, c->move)) {
        ev.kind = EV_MISS;
        bc_emit(c->log, ev);
        return;
    }
    bool applied = false;
    for (unsigned i = 0; i < c->move->effect_count; ++i) applied |= apply(c, &c->move->effects[i], target);
    if (c->stat_heal) restore(c, c->user, c->stat_heal, EV_HEAL);
    if (!applied) bc_emit(c->log, ev);
    // V19, the target's move end: its status (confusion), then the user's checks.
    if (bc_items_consumable(c->b)) {
        bc_item_status_check(c->b, target, c->log);
        bc_items_actor_check(c->b, c->user, c->log);
    }
}

static bool last_to_move(const Battle *b) {
    const TurnResolution *turn = &b->resolution;
    for (unsigned i = turn->next; i < turn->count; ++i) {
        const TurnAction *a = &turn->actions[i];
        const Battler *mon = &b->sides[a->action.user.side].battlers[a->battler];
        if (!mon->fainted) return false;
    }
    return true;
}

static void protect(MoveContext *c, const BattleEffect *e) {
    Battler *mon = bc_mutable_at(c->b, c->user);
    unsigned odds = 1;
    for (unsigned i = 0; i < mon->vol.protect_uses && i < 3; ++i) odds *= e->arg0;
    if (last_to_move(c->b) || (odds > 1 && bc_next_random(c->b) % odds)) {
        mon->vol.protect_uses = 0;
        fail(c, c->user);
        return;
    }
    ++mon->vol.protect_uses;
    mon->vol.protected_turn = true;
    bc_emit(c->log, (BattleEvent){.kind = EV_PROTECT, .user = c->user, .target = c->user, .move_id = c->id});
}

// Pokemon this move struck that are now down, except the user (Moxie's count).
static unsigned knocked_out(const MoveContext *c) {
    unsigned n = 0;
    const uint8_t self = c->b->sides[c->user.side].active[c->user.slot];
    for (uint8_t side = 0; side < 2; ++side)
        for (uint8_t i = 0; i < c->b->sides[side].count; ++i)
            if ((c->struck[side] & (1u << i)) && !(side == c->user.side && i == self) &&
                c->b->sides[side].battlers[i].fainted)
                ++n;
    return n;
}

bool bc_struggle_strike(Battle *b, Position user, Position target, const BattleMove *move, EventLog *log,
                        unsigned *kos, BcMoveEnd *end, bool *recoiled) {
    MoveContext c = {.b = b, .log = log, .user = user, .move = move, .id = BATTLE_MOVE_STRUGGLE, .typeless = true,
                     .recoil_first = b->request->version >= BATTLE_REQUEST_VERSION_ON_HIT_ITEMS};
    *kos = 0;
    *end = (BcMoveEnd){0};
    *recoiled = false;
    const BattleEffect damage = {.kind = BEFF_DAMAGE, .who = BWHO_TARGET, .arg0 = 1, .arg2 = 1};
    if (blocked_by_protect(&c, target) || evaded(&c, target)) return false;
    bool landed, struck;
    c.lost = strike(&c, &damage, target, &landed, &struck);  // V21: what Shell Bell heals from
    c.landed = landed;
    move_end(&c, end);
    if (landed) struggle_recoil(&c);  // V22: a hit on a substitute (no contact step) recoils here
    *recoiled = c.recoiled;
    if (struck && battle_at(b, target)->fainted) *kos = 1;
    if (landed && bc_items_consumable(b)) {  // V19, the target's move end
        bc_item_status_check(b, target, log);
        bc_items_actor_check(b, user, log);
    }
    return landed;
}

// `caller`: V26 Sleep Talk, which called this move (NULL: chosen). A called move
// pays no PP, is not the last move, and has the priority of its caller.
static bool execute_move(Battle *b, Position user, uint8_t slot, const BattleMove *caller, Position selected,
                         EventLog *log, bool *checked, BcMoveEnd *end) {
    Battler *a = bc_mutable_at(b, user);
    const BattleMove *m = &a->moves[slot];
    // V15: a move whose type follows the weather (Weather Ball) is that type for
    // the whole use: type chart, same-type bonus, abilities and modifiers.
    BattleMove typed;
    const uint8_t type = bc_weather_move_type(b, m);
    if (type != m->type) {
        typed = *m;
        typed.type = type;
        m = &typed;
    }
    if (caller && m->priority != caller->priority) {
        if (m != &typed) typed = *m;
        typed.priority = caller->priority;
        m = &typed;
    }
    const uint16_t id = a->move_ids[slot];
    const uint8_t foe = 1 - user.side;
    const BattleEffect *charge = find_effect(m, BEFF_CHARGE);
    const bool releasing = charge && a->vol.charge_slot == slot;
    if (!bc_move_has_effect(m, BEFF_PROTECT)) a->vol.protect_uses = 0;
    if (selected.side > 1 || selected.slot >= BC_MAX_ACTIVE) selected = (Position){foe, 0};  // defensive
    if (releasing) {  // second turn: the stored target, no PP
        selected = a->vol.charge_target;
        a->vol.charge_slot = BATTLE_SLOT_NONE;
        a->vol.semi_invulnerable = BSEMI_NONE;
    }
    uint8_t targets[2] = {battle_target_mask(b, user, m, 0), battle_target_mask(b, user, m, 1)};
    if ((m->target & BTARGET_CLASS_MASK) == BTARGET_SINGLE) {
        const uint8_t chosen = 1u << selected.slot;
        if (targets[foe]) targets[foe] &= targets[foe] & chosen ? chosen : 1u << bc_first_target(targets[foe]);
    }
    unsigned count = 0;
    Position first = {foe, selected.slot};
    for (uint8_t side = 0; side < 2; ++side)
        for (uint8_t s = 0; s < BC_MAX_ACTIVE; ++s)
            if (targets[side] & (1u << s))
                if (count++ == 0) first = (Position){side, s};
    if (!releasing && !caller) --a->pp[slot];
    bc_emit(log, (BattleEvent){.kind = EV_MOVE_USED, .user = user, .target = first, .move_id = id});
    if (battle_limits_enabled(b) && !caller) a->vol.last_move = id;  // V24: recorded with the PP (gLastMoves)
    // First turn: charge (and maybe leave the field), unless the weather lets the
    // move act at once (V15: Solar Beam in sun).
    if (charge && !releasing && !bc_weather_skips_charge(b, charge)) {
        a->vol.charge_slot = slot;
        a->vol.charge_target = first;
        a->vol.semi_invulnerable = charge->arg0;
        bc_emit(log, (BattleEvent){.kind = EV_CHARGE, .user = user, .target = user, .move_id = id,
                                   .condition = charge->arg0});
        return false;
    }
    if (!count) {
        bc_emit(log, (BattleEvent){.kind = EV_NO_EFFECT, .user = user, .target = first, .move_id = id});
        return false;
    }
    MoveContext c = {.b = b, .log = log, .user = user, .move = m, .id = id};
    const BattleEffect *damage = find_effect(m, BEFF_DAMAGE), *recoil = find_effect(m, BEFF_RECOIL);
    if (find_effect(m, BEFF_PROTECT)) {
        protect(&c, find_effect(m, BEFF_PROTECT));
        return false;
    }
    if (find_effect(m, BEFF_SUBSTITUTE)) {
        apply_substitute(&c, user);
        return false;
    }
    c.spread = damage && count > 1;
    // V19: a single-hit spread move hits every target, then gives each one's results.
    c.deferred = c.spread && damage->arg2 == 1 && b->request->version >= BATTLE_REQUEST_VERSION_CONSUMABLE_ITEMS;
    bool all_fainted = true;
    for (uint8_t side = 0; side < 2; ++side)
        for (uint8_t s = 0; s < BC_MAX_ACTIVE; ++s) {
            if (!(targets[side] & (1u << s))) continue;
            const Position target = {side, s};
            const Battler *mon = battle_at(b, target);
            if (!mon || (mon->fainted && !same(target, user))) continue;
            if (c.deferred) c.hit[side][s].attempted = damaging_hit(&c, damage, target);
            else if (damage) damaging_target(&c, damage, target);
            else status_target(&c, target);
            if (!c.deferred && !battle_at(b, target)->fainted) all_fainted = false;
        }
    if (c.deferred)
        for (uint8_t side = 0; side < 2; ++side)
            for (uint8_t s = 0; s < BC_MAX_ACTIVE; ++s) {
                if (!(targets[side] & (1u << s)) || !c.hit[side][s].attempted) continue;
                damaging_results(&c, damage, (Position){side, s});
            }
    if (c.deferred)
        for (uint8_t side = 0; side < 2; ++side)
            for (uint8_t s = 0; s < BC_MAX_ACTIVE; ++s)
                if ((targets[side] & (1u << s)) && battle_at(b, (Position){side, s}) &&
                    !battle_at(b, (Position){side, s})->fainted)
                    all_fainted = false;
    // Once after all targets (e.g. a spread move lowering the user's Defense).
    if (damage && c.landed) run_secondaries(&c, BETIME_AFTER_MOVE, user, true);
    if (recoil && c.lost && !battle_at(b, user)->fainted && !bc_ability_no_recoil(b, user)) {
        const unsigned amount = c.lost * recoil->arg0 / 100u;
        bc_apply_damage(b, (BattleEvent){.kind = EV_RECOIL, .user = user, .target = user, .move_id = id},
                        (uint16_t)(amount ? amount : 1), log);
    }
    // V19: the user's item checks after its recoil (MOVEEND_ITEM_EFFECTS_ATTACKER_2), before Moxie.
    if (bc_items_consumable(b)) {
        bc_items_actor_check(b, user, log);
        *checked = true;
    }
    if (damage) bc_ability_after_move(b, user, knocked_out(&c), log);  // Moxie, after recoil
    // V20 Life Orb (landed), V21 Shell Bell (lost): in the move end, after the other Pokemon's HP berries.
    move_end(&c, end);
    end->origin = a;
    if (c.landed && find_effect(m, BEFF_RECHARGE) && !battle_at(b, user)->fainted &&
        !(all_fainted && (b->request->volatiles.flags & BVR_RECHARGE_SKIP_ON_KO)))
        bc_mutable_at(b, user)->vol.recharge = 2;  // blocks the next turn, ticks down at turn ends
    return c.pivot;
}

// V26 Sleep Talk (CancelerCallSubmove, GetSleepTalkMove). Its own part: the PP
// and the last move are its own; awake, or with nothing to call, it fails.
// Otherwise one draw picks the slot (each as likely) and, for a single-target
// move with two foes to take, a second one the foe; then the called move runs
// once, as any move. Which slots may be called is asked before Sleep Talk is
// the last move (Torment looks at the move before it). A move this engine
// cannot run stays in the draw, as in the reference: drawn, it fails, and the
// event says why (EV_FAIL, condition BEFF_SLEEP_TALK). Strict moves refuse such
// a Pokemon before the battle.
static bool sleep_talk(Battle *b, Position user, uint8_t slot, const BattleEffect *talk, EventLog *log, bool *checked,
                       BcMoveEnd *end) {
    Battler *a = bc_mutable_at(b, user);
    const uint8_t mask = bc_status_kind(b, a) == BST_SLEEP ? bc_callable_slots(b, a, talk) : 0;
    const uint16_t id = a->move_ids[slot];
    --a->pp[slot];
    bc_emit(log, (BattleEvent){.kind = EV_MOVE_USED, .user = user, .target = user, .move_id = id});
    a->vol.last_move = id;
    if (!mask) {
        a->vol.protect_uses = 0;
        bc_emit(log, (BattleEvent){.kind = EV_FAIL, .user = user, .target = user, .move_id = id});
        return false;
    }
    uint8_t slots[4];
    unsigned count = 0;
    for (uint8_t i = 0; i < 4; ++i)
        if (mask & (1u << i)) slots[count++] = i;
    const uint8_t called = slots[bc_next_random(b) % count];
    const BattleMove *m = &a->moves[called];
    if (!battle_move_supported(b->request, m)) {
        a->vol.protect_uses = 0;
        bc_emit(log, (BattleEvent){.kind = EV_MOVE_USED, .user = user, .target = user, .move_id = a->move_ids[called]});
        bc_emit(log, (BattleEvent){.kind = EV_FAIL, .user = user, .target = user, .move_id = a->move_ids[called],
                                   .condition = BEFF_SLEEP_TALK});
        return false;
    }
    const uint8_t foe = 1 - user.side;
    Position target = {foe, 0};
    if ((m->target & BTARGET_CLASS_MASK) == BTARGET_SINGLE) {
        const uint8_t foes = battle_target_mask(b, user, m, foe);
        uint8_t stand[BC_MAX_ACTIVE];
        count = 0;
        for (uint8_t s = 0; s < BC_MAX_ACTIVE; ++s)
            if (foes & (1u << s)) stand[count++] = s;
        if (count) target.slot = stand[count > 1 ? bc_next_random(b) % count : 0];
    }
    return execute_move(b, user, called, &a->moves[slot], target, log, checked, end);
}

// Every path of a move ends with the reference's move end (V19 item checks;
// nothing earlier).
bool bc_execute_move(Battle *b, Position user, uint8_t slot, Position selected, EventLog *log) {
    bool checked = false;
    BcMoveEnd end = {0};  // no origin: the move ended early (charge, Protect, no target ...)
    const BattleEffect *talk = find_effect(&battle_at(b, user)->moves[slot], BEFF_SLEEP_TALK);
    const bool pivot = talk ? sleep_talk(b, user, slot, talk, log, &checked, &end) :
                              execute_move(b, user, slot, NULL, selected, log, &checked, &end);
    bc_items_after_action(b, user, checked, &end, log);  // before the pivot's switch
    return pivot;
}
