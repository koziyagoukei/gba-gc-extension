#include "animation.h"

#include <string.h>

void animation_init(BattleAnimation *a, const Battle *battle) {
    memset(a, 0, sizeof(*a));
    a->fade = 1;
    for (unsigned side = 0; side < 2; ++side) {
        const Side *s = &battle->sides[side];
        for (unsigned slot = 0; slot < s->active_count && slot < BC_MAX_ACTIVE; ++slot) {
            ActorFrame *frame = &a->actor[side][slot];
            const Battler *b = battle_at(battle, (Position){side, slot});
            frame->battler = b ? s->active[slot] : BATTLE_SLOT_NONE;
            if (!b) continue;
            frame->hp = b->hp;
            frame->max_hp = b->max_hp;
            if (battle->request->version >= BATTLE_REQUEST_VERSION_CONDITIONS)
                frame->condition = BATTLE_CONDITION_KIND(b->status);
            frame->volatiles = battle_volatile_flags(battle, (Position){side, slot}) & (uint8_t)~BVF_LOCKED;
        }
    }
}

static void add(BattleAnimation *a, AnimationStep step) {
    if (a->count < ANIMATION_STEPS) a->steps[a->count++] = step;
}

static void wait(BattleAnimation *a, unsigned frames) {
    add(a, (AnimationStep){.kind = ANIM_WAIT, .frames = frames});
}

static void message(BattleAnimation *a, SceneMessage msg, unsigned hold) {
    add(a, (AnimationStep){.kind = ANIM_MESSAGE, .message = msg});
    if (hold) wait(a, hold);
}

static void volatile_step(BattleAnimation *a, Position target, uint8_t set, uint8_t clear) {
    add(a, (AnimationStep){.kind = ANIM_VOLATILE, .target = target, .vol_set = set, .vol_clear = clear});
}

// The message, then the HP bar moves to the value the core reached (never computed here).
static void hp_message(BattleAnimation *a, MessageKind kind, const BattleEvent *e, int8_t direction) {
    message(a, (SceneMessage){.kind = kind, .subject = e->target, .stage = direction, .amount = e->amount}, 0);
    add(a, (AnimationStep){.kind = ANIM_HP, .target = e->target, .hp = e->hp_after});
    wait(a, 18);
}

static void reset_steps(BattleAnimation *a) {
    a->count = a->index = a->frame = 0;
    a->effect_visible = false;
}

void animation_intro(BattleAnimation *a, const BattleLayout *layout) {
    reset_steps(a);
    add(a, (AnimationStep){.kind = ANIM_FADE, .frames = 20});
    const bool single = layout->active_per_side == 1;
    message(a, (SceneMessage){.kind = MSG_INTRO}, single ? 80 : 38);
    for (int side = 1; side >= 0; --side)
        for (unsigned slot = 0; slot < layout->active_per_side; ++slot) {
            const Position pos = {side, slot};
            if (!a->actor[side][slot].max_hp) continue;
            message(a, (SceneMessage){.kind = MSG_ENTER, .subject = pos}, 0);
            add(a, (AnimationStep){.kind = ANIM_ENTER, .target = pos, .frames = 18});
            wait(a, single ? 40 : 6);
        }
}

void animation_play(BattleAnimation *a, const BattleLayout *layout, const EventLog *log) {
    reset_steps(a);
    a->message = (SceneMessage){0};
    const bool single = layout->active_per_side == 1;
    for (unsigned i = 0; i < log->count && i < BC_MAX_EVENTS; ++i) {
        const BattleEvent *e = &log->events[i];
        if (e->kind <= EV_FAINT && !battle_layout_anchor(layout, e->target)) continue;
        switch (e->kind) {
        case EV_MOVE_USED:
            if (!battle_layout_anchor(layout, e->user)) break;
            // A charged move comes back into view as it is released.
            volatile_step(a, e->user, 0, BVF_CHARGING | BVF_SEMI_INVULNERABLE);
            message(a, (SceneMessage){.kind = MSG_MOVE, .subject = e->user, .move = e->move_id}, 0);
            if (battle_layout_anchor(layout, e->target))
                add(a, (AnimationStep){.kind = ANIM_ATTACK, .source = e->user, .target = e->target,
                                       .frames = single ? 16 : 10});
            wait(a, single ? 16 : 4);
            break;
        case EV_MISS:
            message(a, (SceneMessage){.kind = MSG_MISS, .subject = e->target}, 50);
            break;
        case EV_DAMAGE:
            add(a, (AnimationStep){.kind = ANIM_HIT, .target = e->target, .frames = single ? 28 : 16});
            add(a, (AnimationStep){.kind = ANIM_HP, .target = e->target, .hp = e->hp_after});
            if (e->effectiveness > 4) message(a, (SceneMessage){.kind = MSG_STRONG}, 50);
            else if (e->effectiveness < 4) message(a, (SceneMessage){.kind = MSG_WEAK}, 50);
            else wait(a, single ? 12 : 4);
            break;
        case EV_NO_EFFECT:
            message(a, (SceneMessage){.kind = MSG_IMMUNE, .subject = e->target}, 50);
            break;
        case EV_FAINT:
            volatile_step(a, e->target, 0, 0xff);
            add(a, (AnimationStep){.kind = ANIM_FAINT, .target = e->target, .frames = 24});
            message(a, (SceneMessage){.kind = MSG_FAINT, .subject = e->target}, 60);
            break;
        case EV_FORFEIT:
            message(a, (SceneMessage){.kind = MSG_CANCEL}, 40);
            break;
        case EV_NO_MOVES:
            message(a, (SceneMessage){.kind = MSG_NO_MOVES}, 30);
            break;
        case EV_SHIFT:
            // The message first, in the same tick as the swap: shown after it, the
            // previous message (a move's name) stood one frame beside the Pokemon
            // that had just moved into its user's slot (M4-B1d-0e).
            message(a, (SceneMessage){.kind = MSG_SHIFT, .subject = e->target}, 0);
            add(a, (AnimationStep){.kind = ANIM_SHIFT, .source = e->user, .target = e->target});
            wait(a, 22);
            break;
        case EV_ROTATE:
            add(a, (AnimationStep){.kind = ANIM_ROTATE, .target = e->target, .rotation = e->rotation});
            message(a, (SceneMessage){.kind = MSG_ROTATE, .subject = e->target}, 22);
            break;
        case EV_RECOIL:
            if (!battle_layout_anchor(layout, e->target)) break;
            message(a, (SceneMessage){.kind = MSG_RECOIL, .subject = e->target}, 0);
            add(a, (AnimationStep){.kind = ANIM_HP, .target = e->target, .hp = e->hp_after});
            wait(a, 18);
            break;
        case EV_DRAG_OUT:
        case EV_WITHDRAW:
            if (!battle_layout_anchor(layout, e->target)) break;
            message(a, (SceneMessage){.kind = e->kind == EV_DRAG_OUT ? MSG_DRAG_OUT : MSG_WITHDRAW,
                                      .subject = e->target}, 0);
            volatile_step(a, e->target, 0, 0xff);
            add(a, (AnimationStep){.kind = ANIM_WITHDRAW, .target = e->target, .frames = 18});
            break;
        case EV_SEND_OUT:
            if (!battle_layout_anchor(layout, e->target) || e->battler >= BATTLE_MAX_PER_SIDE) break;
            message(a, (SceneMessage){.kind = MSG_ENTER, .subject = e->target}, 0);
            add(a, (AnimationStep){.kind = ANIM_ENTER, .target = e->target, .frames = 18,
                                   .entrant = e->battler + 1, .hp = e->hp_after, .max_hp = e->amount,
                                   .condition = e->condition});
            wait(a, 22);
            break;
        case EV_STAGE:
            // V23: an item names itself in the event; a move or an ability leaves it 0.
            message(a, (SceneMessage){.kind = e->item ? MSG_ITEM_STAGE : MSG_STAGE, .subject = e->target,
                                      .stat = e->stat, .stage = e->stage, .item = e->item}, 30);
            break;
        case EV_STATUS:
        case EV_CURE:
            add(a, (AnimationStep){.kind = ANIM_CONDITION, .target = e->target,
                                   .condition = e->kind == EV_CURE ? BST_NONE : e->condition});
            message(a, (SceneMessage){.kind = e->kind == EV_CURE ? MSG_CURE : MSG_STATUS,
                                      .subject = e->target, .condition = e->condition}, 32);
            break;
        case EV_STATUS_BLOCK:
            message(a, (SceneMessage){.kind = MSG_STATUS_BLOCK, .subject = e->target,
                                      .condition = e->condition}, 32);
            break;
        case EV_RESIDUAL:
            if (e->condition == BEFF_SEED) {  // V26: Leech Seed takes its share
                if (!battle_layout_anchor(layout, e->target)) break;
                volatile_step(a, e->target, ACTOR_SEEDED, 0);
                hp_message(a, MSG_SEED_DAMAGE, e, -1);
                break;
            }
            message(a, (SceneMessage){.kind = MSG_RESIDUAL, .subject = e->target, .condition = e->condition}, 0);
            add(a, (AnimationStep){.kind = ANIM_HP, .target = e->target, .hp = e->hp_after});
            wait(a, 18);
            break;
        case EV_HEAL:
        case EV_DRAIN:
            if (!battle_layout_anchor(layout, e->target)) break;
            hp_message(a, e->condition == BEFF_WISH ? MSG_WISH_HEAL : e->condition == BEFF_SEED ? MSG_SEED_HEAL :
                          e->kind == EV_HEAL ? MSG_HEAL : MSG_DRAIN, e, 1);
            break;
        case EV_HP_SHARE:  // V26: one side of Pain Split; each has its own event, bar and message
            if (!battle_layout_anchor(layout, e->target)) break;
            hp_message(a, MSG_HP_SHARE, e, e->stage);
            break;
        case EV_PROTECT:
            message(a, (SceneMessage){.kind = MSG_PROTECT, .subject = e->user}, 32);
            break;
        case EV_PROTECTED:
            message(a, (SceneMessage){.kind = MSG_PROTECTED, .subject = e->target}, 32);
            break;
        case EV_FAIL:
            // V26: Sleep Talk drew a move the core cannot run: say so, with the move, not "it failed".
            if (e->condition == BEFF_SLEEP_TALK)
                message(a, (SceneMessage){.kind = MSG_CALL_UNSUPPORTED, .subject = e->user, .move = e->move_id}, 48);
            else
                message(a, (SceneMessage){.kind = MSG_FAIL, .subject = e->user}, 32);
            break;
        case EV_MULTI_HIT:
            message(a, (SceneMessage){.kind = MSG_MULTI_HIT, .subject = e->target, .stage = (int8_t)e->amount}, 30);
            break;
        case EV_FLINCH:
            message(a, (SceneMessage){.kind = MSG_FLINCH, .subject = e->user}, 32);
            break;
        case EV_CONFUSE:
            volatile_step(a, e->target, BVF_CONFUSED, 0);
            message(a, (SceneMessage){.kind = MSG_CONFUSE, .subject = e->target}, 32);
            break;
        case EV_CONFUSED:
            message(a, (SceneMessage){.kind = MSG_CONFUSED, .subject = e->user}, 24);
            break;
        case EV_CONFUSION_HIT:
            message(a, (SceneMessage){.kind = MSG_CONFUSION_HIT, .subject = e->target}, 0);
            add(a, (AnimationStep){.kind = ANIM_HIT, .target = e->target, .frames = single ? 28 : 16});
            add(a, (AnimationStep){.kind = ANIM_HP, .target = e->target, .hp = e->hp_after});
            wait(a, 18);
            break;
        case EV_CONFUSION_END:
            volatile_step(a, e->target, 0, BVF_CONFUSED);
            message(a, (SceneMessage){.kind = MSG_CONFUSION_END, .subject = e->target}, 32);
            break;
        case EV_SUBSTITUTE:
            message(a, (SceneMessage){.kind = MSG_SUBSTITUTE, .subject = e->target}, 0);
            add(a, (AnimationStep){.kind = ANIM_HP, .target = e->target, .hp = e->hp_after});
            volatile_step(a, e->target, BVF_SUBSTITUTE, 0);
            wait(a, 24);
            break;
        case EV_SUBSTITUTE_HIT:
            add(a, (AnimationStep){.kind = ANIM_HIT, .target = e->target, .frames = single ? 20 : 12});
            message(a, (SceneMessage){.kind = MSG_SUBSTITUTE_HIT, .subject = e->target}, 28);
            break;
        case EV_SUBSTITUTE_BREAK:
            volatile_step(a, e->target, 0, BVF_SUBSTITUTE);
            message(a, (SceneMessage){.kind = MSG_SUBSTITUTE_BREAK, .subject = e->target}, 32);
            break;
        case EV_CHARGE:
            message(a, (SceneMessage){.kind = MSG_CHARGE, .subject = e->user, .stage = (int8_t)e->condition}, 0);
            volatile_step(a, e->user, BVF_CHARGING | (e->condition ? BVF_SEMI_INVULNERABLE : 0), 0);
            wait(a, 32);
            break;
        case EV_CHARGE_END:
            volatile_step(a, e->user, 0, BVF_CHARGING | BVF_SEMI_INVULNERABLE);
            message(a, (SceneMessage){.kind = MSG_CHARGE_END, .subject = e->user}, 28);
            break;
        case EV_RECHARGE:
            message(a, (SceneMessage){.kind = MSG_RECHARGE, .subject = e->user}, 32);
            break;
        case EV_ABILITY:
        case EV_ABILITY_BLOCK:
            if (!battle_layout_anchor(layout, e->user)) break;
            message(a, (SceneMessage){.kind = e->kind == EV_ABILITY ? MSG_ABILITY : MSG_ABILITY_BLOCK,
                                      .subject = e->user, .ability = e->ability}, 36);
            break;
        case EV_ABILITY_DAMAGE:
            if (!battle_layout_anchor(layout, e->target)) break;
            message(a, (SceneMessage){.kind = MSG_ABILITY_DAMAGE, .subject = e->target, .ability = e->ability}, 0);
            add(a, (AnimationStep){.kind = ANIM_HP, .target = e->target, .hp = e->hp_after});
            wait(a, 18);
            break;
        case EV_ABILITY_UNSUPPORTED:
            message(a, (SceneMessage){.kind = MSG_ABILITY_UNSUPPORTED, .subject = e->user, .ability = e->ability,
                                      .battler = e->battler}, 60);
            break;
        case EV_WEATHER_START:
        case EV_WEATHER_CONTINUE:
        case EV_WEATHER_END:
            add(a, (AnimationStep){.kind = ANIM_WEATHER,
                                   .condition = e->kind == EV_WEATHER_END ? BWEATHER_NONE : e->condition});
            message(a, (SceneMessage){.kind = e->kind == EV_WEATHER_START ? MSG_WEATHER_START :
                                              e->kind == EV_WEATHER_END ? MSG_WEATHER_END : MSG_WEATHER_CONTINUE,
                                      .subject = e->user, .condition = e->condition}, 34);
            break;
        case EV_TERRAIN_START:
        case EV_TERRAIN_END:
            add(a, (AnimationStep){.kind = ANIM_TERRAIN,
                                   .condition = e->kind == EV_TERRAIN_END ? BTERRAIN_NONE : e->condition});
            message(a, (SceneMessage){.kind = e->kind == EV_TERRAIN_START ? MSG_TERRAIN_START : MSG_TERRAIN_END,
                                      .subject = e->user, .condition = e->condition}, 34);
            break;
        case EV_TERRAIN_HEAL:
            if (!battle_layout_anchor(layout, e->target)) break;
            message(a, (SceneMessage){.kind = MSG_TERRAIN_HEAL, .subject = e->target, .condition = e->condition}, 0);
            add(a, (AnimationStep){.kind = ANIM_HP, .target = e->target, .hp = e->hp_after});
            wait(a, 18);
            break;
        case EV_TERRAIN_BLOCK:
            message(a, (SceneMessage){.kind = MSG_TERRAIN_BLOCK, .subject = e->target, .condition = e->condition}, 32);
            break;
        case EV_ITEMS_NORMALIZED:
            message(a, (SceneMessage){.kind = MSG_ITEMS_NORMALIZED, .subject = e->user,
                                      .stage = (int8_t)(e->amount > 12 ? 12 : e->amount), .battler = e->battler}, 90);
            break;
        case EV_ITEM_HEAL:
        case EV_ITEM_DAMAGE:
            if (!battle_layout_anchor(layout, e->target)) break;
            // V22: user (the holder) is not target (the attacker): another Pokemon's item hurt it.
            message(a, (SceneMessage){.kind = e->kind == EV_ITEM_HEAL ? MSG_ITEM_HEAL :
                                              (e->user.side != e->target.side || e->user.slot != e->target.slot)
                                                  ? MSG_ITEM_CONTACT_DAMAGE : MSG_ITEM_DAMAGE,
                                      .subject = e->target, .item = e->item}, 0);
            if (e->kind == EV_ITEM_DAMAGE) add(a, (AnimationStep){.kind = ANIM_HIT, .target = e->target, .frames = 16});
            add(a, (AnimationStep){.kind = ANIM_HP, .target = e->target, .hp = e->hp_after});
            wait(a, 18);
            break;
        case EV_ITEM_CURE:  // V19: a status berry
            if (!battle_layout_anchor(layout, e->target)) break;
            if (e->condition == BATTLE_CURED_CONFUSION) volatile_step(a, e->target, 0, BVF_CONFUSED);
            else add(a, (AnimationStep){.kind = ANIM_CONDITION, .target = e->target, .condition = BST_NONE});
            message(a, (SceneMessage){.kind = MSG_ITEM_CURE, .subject = e->target, .condition = e->condition,
                                      .item = e->item}, 32);
            break;
        case EV_ITEM_ENDURE:  // V19: Focus Sash
            if (!battle_layout_anchor(layout, e->target)) break;
            message(a, (SceneMessage){.kind = MSG_ITEM_ENDURE, .subject = e->target, .item = e->item}, 32);
            break;
        case EV_ITEM_CONSUMED:  // V19: shown by the message of what it did
            break;
        case EV_LIMIT_START:  // V24: Taunt, Encore, Disable, Torment took hold
        case EV_LIMIT_END:
            if (!battle_layout_anchor(layout, e->target)) break;
            message(a, (SceneMessage){.kind = e->kind == EV_LIMIT_START ? MSG_LIMIT_START : MSG_LIMIT_END,
                                      .subject = e->target, .condition = e->condition, .move = e->limit_move,
                                      .stage = (int8_t)(e->amount > 99 ? 99 : e->amount)}, 40);
            break;
        case EV_MOVE_BLOCKED:  // V24: the chosen move did not run (no PP, disabled, taunted)
            if (!battle_layout_anchor(layout, e->user)) break;
            message(a, (SceneMessage){.kind = MSG_MOVE_BLOCKED, .subject = e->user, .condition = e->condition,
                                      .move = e->move_id}, 40);
            break;
        case EV_WEATHER_DAMAGE:
            if (!battle_layout_anchor(layout, e->target)) break;
            message(a, (SceneMessage){.kind = MSG_WEATHER_DAMAGE, .subject = e->target, .condition = e->condition}, 0);
            add(a, (AnimationStep){.kind = ANIM_HP, .target = e->target, .hp = e->hp_after});
            wait(a, 18);
            break;
        case EV_END:
            if (e->outcome == OUTCOME_WIN || e->outcome == OUTCOME_LOSE || e->outcome == OUTCOME_DRAW)
                message(a, (SceneMessage){.kind = MSG_RESULT, .outcome = e->outcome}, 30);
            break;
        }
    }
}

static bool advance(BattleAnimation *a, const BattleLayout *layout, const AnimationStep *s, unsigned f) {
    ActorFrame *actor = &a->actor[s->target.side][s->target.slot];
    const float t = s->frames ? (float)(f + 1) / s->frames : 0;
    switch (s->kind) {
    case ANIM_MESSAGE: a->message = s->message; return true;
    case ANIM_WEATHER: a->weather = s->condition; return true;
    case ANIM_TERRAIN: a->terrain = s->condition; return true;
    case ANIM_WAIT: break;
    case ANIM_CONDITION: actor->condition = s->condition; return true;
    case ANIM_VOLATILE: actor->volatiles = (uint8_t)((actor->volatiles & ~s->vol_clear) | s->vol_set); return true;
    case ANIM_FADE: a->fade = 1 - t; break;
    case ANIM_ENTER:
        if (!f && s->entrant)
            *actor = (ActorFrame){.battler = s->entrant - 1, .hp = s->hp, .max_hp = s->max_hp,
                                  .condition = s->condition};
        actor->visible = true;
        actor->scale = t * (2 - t);
        break;
    case ANIM_ATTACK: {
        const BattlerAnchor *source = battle_layout_anchor(layout, s->source);
        const BattlerAnchor *target = battle_layout_anchor(layout, s->target);
        ActorFrame *user = &a->actor[s->source.side][s->source.slot];
        const float lunge = (t < 0.5f ? t : 1 - t) * 0.18f;
        user->offset = (ScreenPoint){
            (target->hit_center.x - source->attack_origin.x) * lunge,
            (target->hit_center.y - source->attack_origin.y) * lunge,
        };
        break;
    }
    case ANIM_HIT:
        // Any length of hit ends with the battler visible and in place.
        actor->blink = (f / 4) % 2 == 0 && f < 24 && f + 1 < s->frames;
        actor->offset.x = f < 24 && f + 1 < s->frames ? ((f / 2) % 2 ? 4 : -4) : 0;
        a->effect_visible = f < 12;
        a->effect = battle_layout_anchor(layout, s->target)->hit_center;
        break;
    case ANIM_HP: {
        // Drains toward the new value in either direction (damage or healing).
        float step = actor->max_hp / (layout->active_per_side == 1 ? 48.0f : 22.0f);
        if (step < 1) step = 1;
        if (actor->hp > s->hp + step) { actor->hp -= step; return false; }
        if (actor->hp + step < s->hp) { actor->hp += step; return false; }
        actor->hp = s->hp;
        return true;
    }
    case ANIM_WITHDRAW:
        actor->scale = 1 - t;
        if (t >= 1) actor->visible = false;
        break;
    case ANIM_FAINT:
        actor->drop = battle_layout_anchor(layout, s->target)->sprite_size * t;
        if (t >= 1) actor->visible = false;
        break;
    case ANIM_SHIFT: {
        ActorFrame *source = &a->actor[s->source.side][s->source.slot];
        const ActorFrame old = *actor;
        *actor = *source;
        *source = old;
        return true;
    }
    case ANIM_ROTATE: {
        ActorFrame *side = a->actor[s->target.side];
        ActorFrame old[BC_MAX_ACTIVE];
        memcpy(old, side, sizeof(old));
        for (uint8_t slot = 0; slot < BC_MAX_ACTIVE; ++slot)
            side[slot] = old[battle_rotation_origin(s->rotation, slot)];
        return true;
    }
    }
    return f + 1 >= s->frames;
}

bool animation_tick(BattleAnimation *a, const BattleLayout *layout) {
    while (a->index < a->count) {
        const AnimationStep *s = &a->steps[a->index];
        if (!advance(a, layout, s, a->frame++)) return false;
        a->frame = 0;
        ++a->index;
        // Messages and volatile badge changes are instant: they share the
        // tick of the step that follows instead of taking one of their own.
        if (s->kind != ANIM_MESSAGE && s->kind != ANIM_VOLATILE) return false;
    }
    return true;
}

void animation_settle(BattleAnimation *a, const Battle *battle) {
    if (!battle || battle->request->version < BATTLE_REQUEST_VERSION_RECOVERY) return;
    for (uint8_t side = 0; side < 2; ++side)
        for (uint8_t slot = 0; slot < battle->sides[side].active_count && slot < BC_MAX_ACTIVE; ++slot) {
            const Battler *b = battle_at(battle, (Position){side, slot});
            if (b && !b->fainted && b->vol.seed_divisor) a->actor[side][slot].volatiles |= ACTOR_SEEDED;
            else a->actor[side][slot].volatiles &= (uint8_t)~ACTOR_SEEDED;
        }
}

bool animation_shows_item(const BattleItem *item) {
    if (item->cls != BICLASS_RECORDS) return false;
    for (unsigned i = 0; i < item->count && i < BATTLE_MAX_ITEM_RECORDS; ++i)
        switch (item->records[i].kind) {
        case BITEM_HP:      // V18, V20-V22
        case BITEM_CURE:    // V19
        case BITEM_ENDURE:  // V19
        case BITEM_STAGE:   // V23 (missing until M4-B1c-3c: the screen said "Item #502")
            return true;
        default:
            break;
        }
    return false;
}
