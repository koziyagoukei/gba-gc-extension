#include "animation.h"

#include <assert.h>
#include <stdio.h>

static void finish(BattleAnimation *animation, const BattleLayout *layout) {
    unsigned frame;
    for (frame = 0; frame < 400 && !animation_tick(animation, layout); ++frame) {}
    assert(frame < 400);
}

int main(void) {
    const BattleLayout *single = battle_layout_find(BATTLE_FORMAT_SINGLE);
    const Position player = {0, 0}, opponent = {1, 0};
    const BattlerAnchor *p = battle_layout_anchor(single, player), *o = battle_layout_anchor(single, opponent);
    assert(p && o && p->feet.x < o->feet.x);
    assert(!battle_layout_anchor(single, (Position){1, 1}));
    assert(!battle_layout_anchor(single, (Position){2, 0}));
    const BattleLayout *double_layout = battle_layout_find(BATTLE_FORMAT_DOUBLE);
    const BattleLayout *triple = battle_layout_find(BATTLE_FORMAT_TRIPLE);
    const BattleLayout *rotation = battle_layout_find(BATTLE_FORMAT_ROTATION);
    assert(double_layout->active_per_side == 2 && triple->active_per_side == 3);
    assert(rotation->anchors[0][BPOS_CENTER].feet.y > rotation->anchors[0][BPOS_LEFT].feet.y);
    assert(!battle_layout_anchor(double_layout, (Position){0, 2}));

    const BattleRequest request = {.version = BATTLE_REQUEST_VERSION_CONDITIONS};
    Battle b = {.request = &request};
    for (unsigned side = 0; side < 2; ++side) {
        b.sides[side].count = b.sides[side].active_count = 1;
        b.sides[side].battlers[0].hp = b.sides[side].battlers[0].max_hp = 60;
    }
    BattleAnimation anim;
    animation_init(&anim, &b);
    animation_intro(&anim, single);
    finish(&anim, single);
    assert(anim.actor[0][0].visible && anim.actor[1][0].visible && anim.fade == 0);

    BattleLayout moved = *single;
    moved.anchors[1][0].hit_center = (ScreenPoint){510, 85};
    const EventLog log = {{
        {.kind=EV_MOVE_USED, .user=player, .target=opponent, .move_id=7},
        {.kind=EV_DAMAGE, .user=player, .target=opponent, .hp_after=0, .amount=60, .effectiveness=4},
        {.kind=EV_FAINT, .target=opponent},
        {.kind=EV_END, .outcome=OUTCOME_WIN},
    }, 4};
    b.sides[1].battlers[0].hp = 0;
    b.sides[1].battlers[0].fainted = true;
    animation_play(&anim, &moved, &log);
    assert(anim.actor[1][0].hp == 60); // Presentation hasn't consumed the damage yet.
    unsigned i;
    for (i = 0; i < 100 && !anim.effect_visible; ++i) animation_tick(&anim, &moved);
    assert(anim.effect_visible && anim.effect.x == 510 && anim.effect.y == 85);
    assert(anim.actor[1][0].blink);
    finish(&anim, &moved);
    assert(!anim.effect_visible && !anim.actor[1][0].visible && anim.actor[1][0].hp == 0);
    assert(anim.actor[0][0].visible && anim.actor[0][0].hp == 60);
    assert(anim.message.kind == MSG_RESULT && anim.message.outcome == OUTCOME_WIN);
    assert(b.sides[1].battlers[0].hp == 0 && b.sides[1].battlers[0].fainted);
    for (unsigned side = 0; side < 2; ++side) {
        b.sides[side].count = b.sides[side].active_count = 3;
        for (unsigned slot = 0; slot < 3; ++slot) {
            b.sides[side].active[slot] = slot;
            b.sides[side].battlers[slot].hp = b.sides[side].battlers[slot].max_hp = 30 + slot;
        }
    }
    animation_init(&anim, &b);
    animation_intro(&anim, triple);
    finish(&anim, triple);
    const EventLog formation = {{
        {.kind = EV_SHIFT, .user = {0, BPOS_LEFT}, .target = {0, BPOS_CENTER}},
        {.kind = EV_ROTATE, .user = {1, BPOS_RIGHT}, .target = {1, BPOS_CENTER}, .rotation = BROT_RIGHT},
    }, 2};
    animation_play(&anim, triple, &formation);
    finish(&anim, triple);
    assert(anim.actor[0][BPOS_CENTER].battler == 0 && anim.actor[0][BPOS_CENTER].hp == 30);
    assert(anim.actor[1][BPOS_CENTER].battler == 2 && anim.actor[1][BPOS_CENTER].hp == 32);
    // M4-B1d-0e: a shift after a move: the frame that swaps the slots already shows the shift's
    // message, never the move's (whose name would stand beside the Pokemon moved into the slot).
    const EventLog move_then_shift = {{
        {.kind = EV_MOVE_USED, .user = {1, BPOS_LEFT}, .target = {0, BPOS_LEFT}, .move_id = 33},
        {.kind = EV_SHIFT, .user = {0, BPOS_CENTER}, .target = {0, BPOS_LEFT}},
    }, 2};
    animation_play(&anim, triple, &move_then_shift);
    bool swapped = false, used = false;
    for (unsigned i = 0; i < 400 && !animation_tick(&anim, triple); ++i) {
        used |= anim.message.kind == MSG_MOVE && anim.message.move == 33;
        if (!swapped && anim.actor[0][BPOS_LEFT].battler == 0) {
            swapped = true;
            assert(anim.message.kind == MSG_SHIFT);
        }
    }
    assert(used && swapped);
    animation_play(&anim, triple, &(EventLog){{move_then_shift.events[1]}, 1});  // back as before
    finish(&anim, triple);
    const EventLog entrant = {{
        {.kind = EV_WITHDRAW, .target = {0, BPOS_LEFT}, .battler = 1},
        {.kind = EV_SEND_OUT, .target = {0, BPOS_LEFT}, .battler = 3, .amount = 90, .hp_after = 65},
    }, 2};
    anim.actor[0][BPOS_LEFT].volatiles = BVF_SUBSTITUTE | BVF_CONFUSED;
    animation_play(&anim, triple, &entrant);
    for (unsigned i = 0; i < 18; ++i) animation_tick(&anim, triple);
    // The withdraw takes its 18 frames (badge clearing adds none) and drops the old badges.
    assert(!anim.actor[0][BPOS_LEFT].visible && anim.actor[0][BPOS_LEFT].battler == 1);
    assert(!anim.actor[0][BPOS_LEFT].volatiles);
    finish(&anim, triple);
    assert(anim.actor[0][BPOS_LEFT].visible && anim.actor[0][BPOS_LEFT].battler == 3);
    assert(!anim.actor[0][BPOS_LEFT].volatiles);
    assert(anim.actor[0][BPOS_LEFT].hp == 65 && anim.actor[0][BPOS_LEFT].max_hp == 90);
    // V9 badges: a substitute appears and breaks; a charge hides the sprite until the move is used.
    const EventLog volatiles = {{
        {.kind = EV_SUBSTITUTE, .user = {0, BPOS_LEFT}, .target = {0, BPOS_LEFT}, .amount = 22, .hp_after = 43},
        {.kind = EV_CHARGE, .user = {0, BPOS_CENTER}, .target = {0, BPOS_CENTER}, .condition = BSEMI_AIR},
    }, 2};
    animation_play(&anim, triple, &volatiles);
    finish(&anim, triple);
    assert(anim.actor[0][BPOS_LEFT].volatiles == BVF_SUBSTITUTE && anim.actor[0][BPOS_LEFT].hp == 43);
    assert(anim.actor[0][BPOS_CENTER].volatiles == (BVF_CHARGING | BVF_SEMI_INVULNERABLE));
    const EventLog release = {{
        {.kind = EV_MOVE_USED, .user = {0, BPOS_CENTER}, .target = {1, BPOS_CENTER}, .move_id = 19},
        {.kind = EV_SUBSTITUTE_HIT, .user = {1, BPOS_CENTER}, .target = {0, BPOS_LEFT}, .amount = 22},
        {.kind = EV_SUBSTITUTE_BREAK, .user = {1, BPOS_CENTER}, .target = {0, BPOS_LEFT}},
    }, 3};
    animation_play(&anim, triple, &release);
    finish(&anim, triple);
    assert(!anim.actor[0][BPOS_CENTER].volatiles && !anim.actor[0][BPOS_LEFT].volatiles);
    assert(anim.actor[0][BPOS_LEFT].visible && !anim.actor[0][BPOS_LEFT].blink && anim.actor[0][BPOS_LEFT].offset.x == 0);
    anim.actor[0][BPOS_LEFT].hp = 65;  // the status block below starts from the entrant's HP
    const EventLog condition = {{
        {.kind = EV_STATUS, .target = {0, BPOS_LEFT}, .condition = BST_BURN},
        {.kind = EV_RESIDUAL, .target = {0, BPOS_LEFT}, .condition = BST_BURN, .hp_after = 60},
    }, 2};
    animation_play(&anim, triple, &condition);
    assert(anim.actor[0][BPOS_LEFT].condition == BST_NONE && anim.actor[0][BPOS_LEFT].hp == 65);
    finish(&anim, triple);
    assert(anim.actor[0][BPOS_LEFT].condition == BST_BURN && anim.actor[0][BPOS_LEFT].hp == 60);
    const EventLog cure = {{ {.kind = EV_CURE, .target = {0, BPOS_LEFT}, .condition = BST_BURN} }, 1};
    animation_play(&anim, triple, &cure);
    finish(&anim, triple);
    assert(anim.actor[0][BPOS_LEFT].condition == BST_NONE);
    // V11 abilities: announcement with the ability id, Rough Skin damage, not-simulated notice.
    const EventLog abilities = {{
        {.kind = EV_ABILITY, .user = {1, BPOS_CENTER}, .target = {0, BPOS_LEFT}, .ability = 24},
        {.kind = EV_ABILITY_DAMAGE, .user = {1, BPOS_CENTER}, .target = {0, BPOS_LEFT}, .ability = 24,
         .amount = 11, .hp_after = 49},
        {.kind = EV_ABILITY_UNSUPPORTED, .user = {1, BATTLE_SLOT_NONE}, .battler = 4, .ability = 104},
    }, 3};
    animation_play(&anim, triple, &abilities);
    bool announced = false;
    for (unsigned i = 0; i < 400 && !animation_tick(&anim, triple); ++i)
        announced |= anim.message.kind == MSG_ABILITY && anim.message.ability == 24 &&
                     anim.message.subject.side == 1 && anim.message.subject.slot == BPOS_CENTER;
    assert(announced && anim.actor[0][BPOS_LEFT].hp == 49);
    assert(anim.message.kind == MSG_ABILITY_UNSUPPORTED && anim.message.ability == 104 && anim.message.battler == 4);
    // V17: the battle-start notice that every held item is off (3 held, 1 not simulated).
    const EventLog items = {{
        {.kind = EV_ITEMS_NORMALIZED, .user = {0, BATTLE_SLOT_NONE}, .target = {0, BATTLE_SLOT_NONE}, .amount = 3,
         .battler = 1},
    }, 1};
    animation_play(&anim, triple, &items);
    finish(&anim, triple);
    assert(anim.message.kind == MSG_ITEMS_NORMALIZED && anim.message.stage == 3 && anim.message.battler == 1);
    // V18: an item heal (Leftovers) and item damage (Black Sludge) with the item id and the HP bar.
    const EventLog item_hp = {{
        {.kind = EV_ITEM_HEAL, .user = {0, BPOS_LEFT}, .target = {0, BPOS_LEFT}, .amount = 3, .hp_after = 52,
         .item = 472},
        {.kind = EV_ITEM_DAMAGE, .user = {1, BPOS_RIGHT}, .target = {1, BPOS_RIGHT}, .amount = 20, .hp_after = 7,
         .item = 487},
    }, 2};
    animation_play(&anim, triple, &item_hp);
    bool healed = false;
    for (unsigned i = 0; i < 400 && !animation_tick(&anim, triple); ++i)
        healed |= anim.message.kind == MSG_ITEM_HEAL && anim.message.item == 472 && anim.message.subject.side == 0;
    assert(healed && anim.actor[0][BPOS_LEFT].hp == 52 && anim.actor[1][BPOS_RIGHT].hp == 7);
    assert(anim.message.kind == MSG_ITEM_DAMAGE && anim.message.item == 487 && anim.message.subject.slot == BPOS_RIGHT);
    // V22: the holder's item hurts the Pokemon that struck it (Rocky Helmet): user = the holder,
    // target = the attacker, whose HP bar and name the message shows with the holder's item.
    const EventLog helmet = {{
        {.kind = EV_ITEM_DAMAGE, .user = {1, BPOS_LEFT}, .target = {0, BPOS_CENTER}, .amount = 16, .hp_after = 30,
         .item = 496},
    }, 1};
    animation_play(&anim, triple, &helmet);
    bool contact = false, own = false;
    for (unsigned i = 0; i < 400 && !animation_tick(&anim, triple); ++i) {
        contact |= anim.message.kind == MSG_ITEM_CONTACT_DAMAGE && anim.message.item == 496 &&
                   anim.message.subject.side == 0 && anim.message.subject.slot == BPOS_CENTER;
        own |= anim.message.kind == MSG_ITEM_DAMAGE;
    }
    assert(contact && !own && anim.actor[0][BPOS_CENTER].hp == 30);
    // V23: a stage an item changed has its own message (item, stat, the stage reached);
    // a move's or an ability's keeps MSG_STAGE. At +6 / +6 only the use is in the log: no message.
    const EventLog item_stage = {{
        {.kind = EV_STAGE, .user = {0, BPOS_LEFT}, .target = {1, BPOS_CENTER}, .move_id = 14, .stat = BSTAT_ATK, .stage = 2},
        {.kind = EV_STAGE, .user = {1, BPOS_CENTER}, .target = {1, BPOS_CENTER}, .stat = BSTAT_ATK, .stage = 4, .item = 502},
        {.kind = EV_STAGE, .user = {1, BPOS_CENTER}, .target = {1, BPOS_CENTER}, .stat = BSTAT_SPA, .stage = 2, .item = 502},
        {.kind = EV_ITEM_CONSUMED, .user = {1, BPOS_CENTER}, .target = {1, BPOS_CENTER}, .condition = BITIME_TARGET_HIT,
         .item = 502},
    }, 4};
    animation_play(&anim, triple, &item_stage);
    unsigned plain = 0, atk = 0, spa = 0;
    for (unsigned i = 0; i < 400 && !animation_tick(&anim, triple); ++i) {
        const SceneMessage *m = &anim.message;
        plain += m->kind == MSG_STAGE && !m->item && m->stat == BSTAT_ATK && m->stage == 2;
        const bool own_item = m->kind == MSG_ITEM_STAGE && m->item == 502 && m->subject.side == 1 &&
                              m->subject.slot == BPOS_CENTER;
        atk += own_item && m->stat == BSTAT_ATK && m->stage == 4;
        spa += own_item && m->stat == BSTAT_SPA && m->stage == 2;
        assert(m->kind != MSG_ITEM_STAGE || own_item);
    }
    assert(plain && atk && spa);
    // M4-B1c-3c: the name in an item's message is fetched for every record kind with a message.
    for (unsigned kind = 0; kind <= BITEM_STAGE; ++kind) {
        const BattleItem held = {.cls = BICLASS_RECORDS, .count = 1, .records = {{.kind = kind}}};
        assert(animation_shows_item(&held) == (kind == BITEM_HP || kind == BITEM_CURE || kind == BITEM_ENDURE ||
                                               kind == BITEM_STAGE));
    }
    const BattleItem second = {.cls = BICLASS_RECORDS, .count = 2, .records = {{.kind = BITEM_MODIFIER}, {.kind = BITEM_STAGE}}};
    const BattleItem off = {.cls = BICLASS_UNSUPPORTED, .count = 1, .records = {{.kind = BITEM_STAGE}}};
    assert(animation_shows_item(&second) && !animation_shows_item(&off));
    const EventLog at_cap = {{item_stage.events[3]}, 1};
    animation_play(&anim, triple, &at_cap);
    for (unsigned i = 0; i < 400 && !animation_tick(&anim, triple); ++i) assert(anim.message.kind != MSG_ITEM_STAGE);
    // V19: a status berry clears the status icon, a confusion cure the confusion
    // mark; Focus Sash is a message; the use itself shows nothing more.
    const EventLog consumable = {{
        {.kind = EV_STATUS, .user = {1, BPOS_LEFT}, .target = {0, BPOS_LEFT}, .condition = BST_PARALYSIS},
        {.kind = EV_ITEM_CURE, .user = {0, BPOS_LEFT}, .target = {0, BPOS_LEFT}, .condition = BST_PARALYSIS,
         .item = 514},
        {.kind = EV_ITEM_CONSUMED, .user = {0, BPOS_LEFT}, .target = {0, BPOS_LEFT}, .condition = BITIME_STATUS,
         .item = 514},
        {.kind = EV_CONFUSE, .user = {0, BPOS_LEFT}, .target = {1, BPOS_RIGHT}},
        {.kind = EV_ITEM_CURE, .user = {1, BPOS_RIGHT}, .target = {1, BPOS_RIGHT},
         .condition = BATTLE_CURED_CONFUSION, .item = 522},
        {.kind = EV_ITEM_CONSUMED, .user = {1, BPOS_RIGHT}, .target = {1, BPOS_RIGHT}, .item = 522},
        {.kind = EV_ITEM_ENDURE, .user = {1, BPOS_CENTER}, .target = {1, BPOS_CENTER}, .item = 481},
        {.kind = EV_ITEM_CONSUMED, .user = {1, BPOS_CENTER}, .target = {1, BPOS_CENTER}, .item = 481},
    }, 8};
    animation_play(&anim, triple, &consumable);
    bool cured = false, unconfused = false;
    for (unsigned i = 0; i < 600 && !animation_tick(&anim, triple); ++i) {
        cured |= anim.message.kind == MSG_ITEM_CURE && anim.message.item == 514 &&
                 anim.message.condition == BST_PARALYSIS;
        unconfused |= anim.message.kind == MSG_ITEM_CURE && anim.message.condition == BATTLE_CURED_CONFUSION;
    }
    assert(cured && unconfused && anim.actor[0][BPOS_LEFT].condition == BST_NONE &&
           !(anim.actor[1][BPOS_RIGHT].volatiles & BVF_CONFUSED));
    assert(anim.message.kind == MSG_ITEM_ENDURE && anim.message.item == 481 && anim.message.subject.slot == BPOS_CENTER);
    // EV_ITEM_CONSUMED adds nothing: the log without it plays in as many frames.
    static EventLog bare;
    bare.count = 0;
    for (unsigned i = 0; i < consumable.count; ++i)
        if (consumable.events[i].kind != EV_ITEM_CONSUMED) bare.events[bare.count++] = consumable.events[i];
    unsigned with = 0, without = 0;
    animation_play(&anim, triple, &consumable);
    while (with < 2000 && !animation_tick(&anim, triple)) ++with;
    animation_play(&anim, triple, &bare);
    while (without < 2000 && !animation_tick(&anim, triple)) ++without;
    assert(bare.count == 5 && with > 0 && with < 2000 && with == without);
    // V24 (M4-B1d-b): a limit's start (the held move and its turns), its end, and a blocked
    // move each have a message on the Pokemon concerned; a position off the layout shows none.
    const EventLog limits = {{
        {.kind = EV_LIMIT_START, .user = {0, BPOS_LEFT}, .target = {1, BPOS_CENTER}, .move_id = 227,
         .condition = BLIMIT_ENCORE, .amount = 3, .limit_move = 33},
        {.kind = EV_MOVE_BLOCKED, .user = {1, BPOS_RIGHT}, .target = {1, BPOS_RIGHT}, .move_id = 14,
         .condition = BLIM_DISABLED},
        {.kind = EV_LIMIT_END, .user = {0, BPOS_LEFT}, .target = {0, BPOS_LEFT}, .condition = BLIMIT_TAUNT},
        {.kind = EV_LIMIT_START, .user = {0, 3}, .target = {1, 3}, .condition = BLIMIT_TORMENT},
    }, 4};
    animation_play(&anim, triple, &limits);
    bool encore = false, blocked = false, taunt_end = false;
    for (unsigned i = 0; i < 400 && !animation_tick(&anim, triple); ++i) {
        const SceneMessage *m = &anim.message;
        encore |= m->kind == MSG_LIMIT_START && m->condition == BLIMIT_ENCORE && m->move == 33 && m->stage == 3 &&
                  m->subject.side == 1 && m->subject.slot == BPOS_CENTER;
        blocked |= m->kind == MSG_MOVE_BLOCKED && m->condition == BLIM_DISABLED && m->move == 14 &&
                   m->subject.side == 1 && m->subject.slot == BPOS_RIGHT;
        taunt_end |= m->kind == MSG_LIMIT_END && m->condition == BLIMIT_TAUNT && !m->move && m->subject.side == 0;
        assert(m->kind != MSG_LIMIT_START || m->condition != BLIMIT_TORMENT);  // slot 3 is off the layout
    }
    assert(encore && blocked && taunt_end);
    // V26 (M4-B1i): a Wish, a Leech Seed and Pain Split have their own messages, by event and not by
    // guess; every bar ends at the core's HP. A poison residual and a plain heal keep theirs.
    const EventLog recovery = {{
        {.kind = EV_HP_SHARE, .user = {0, 0}, .target = {0, 0}, .move_id = 220, .amount = 25, .stage = 1, .hp_after = 45},
        {.kind = EV_HP_SHARE, .user = {0, 0}, .target = {1, 0}, .move_id = 220, .amount = 10, .stage = -1, .hp_after = 35},
        {.kind = EV_HEAL, .user = {0, 0}, .target = {0, 0}, .move_id = 273, .amount = 15, .hp_after = 60, .condition = BEFF_WISH},
        {.kind = EV_RESIDUAL, .user = {0, 0}, .target = {1, 0}, .move_id = 73, .amount = 7, .hp_after = 28, .condition = BEFF_SEED},
        {.kind = EV_DRAIN, .user = {0, 0}, .target = {0, 0}, .move_id = 73, .amount = 5, .hp_after = 59, .condition = BEFF_SEED},
        {.kind = EV_RESIDUAL, .user = {1, 0}, .target = {1, 0}, .amount = 3, .hp_after = 25, .condition = BST_POISON},
        {.kind = EV_HEAL, .user = {0, 0}, .target = {0, 0}, .move_id = 355, .amount = 1, .hp_after = 60},
    }, 7};
    static const struct { MessageKind kind; uint8_t side; int8_t stage; uint16_t amount; } shown[] = {
        {MSG_HP_SHARE, 0, 1, 25}, {MSG_HP_SHARE, 1, -1, 10}, {MSG_WISH_HEAL, 0, 1, 15}, {MSG_SEED_DAMAGE, 1, -1, 7},
        {MSG_SEED_HEAL, 0, 1, 5}, {MSG_RESIDUAL, 1, 0, 0}, {MSG_HEAL, 0, 1, 1}};
    anim.actor[1][0].volatiles = 0;
    animation_play(&anim, single, &recovery);
    unsigned at = 0;
    for (unsigned i = 0; i < 900; ++i) {
        const bool done = animation_tick(&anim, single);
        const SceneMessage *m = &anim.message;
        if (at + 1 < 7 && m->kind == shown[at + 1].kind && m->subject.side == shown[at + 1].side) ++at;
        assert(m->kind == shown[at].kind && m->subject.side == shown[at].side && m->stage == shown[at].stage);
        if (m->kind != MSG_RESIDUAL) assert(m->amount == shown[at].amount);
        if (done) break;
    }
    assert(at == 6 && anim.actor[0][0].hp == 60 && anim.actor[1][0].hp == 25);
    assert(anim.actor[1][0].volatiles & ACTOR_SEEDED);
    // The badge follows the core once the log has played; a request before V26 never has one.
    BattleRequest versioned = {.version = BATTLE_REQUEST_VERSION_RECOVERY, .format = BATTLE_FORMAT_SINGLE};
    Battle seeded = {.request = &versioned};
    for (unsigned side = 0; side < 2; ++side) {
        seeded.sides[side].count = seeded.sides[side].active_count = 1;
        seeded.sides[side].battlers[0].hp = seeded.sides[side].battlers[0].max_hp = 60;
    }
    seeded.sides[0].battlers[0].vol.seed_divisor = 8;
    animation_settle(&anim, &seeded);
    assert((anim.actor[0][0].volatiles & ACTOR_SEEDED) && !(anim.actor[1][0].volatiles & ACTOR_SEEDED));
    anim.actor[0][0].volatiles = 0;
    versioned.version = BATTLE_REQUEST_VERSION_SWITCH_ORDER;
    animation_settle(&anim, &seeded);
    assert(!anim.actor[0][0].volatiles);
    // V26 (M4-B1j): Sleep Talk and the move it calls are two move messages; one the core cannot run is
    // named, not "it failed"; Rest shows the sleep and then the heal.
    const EventLog sleep = {{
        {.kind = EV_MOVE_USED, .user = {0, 0}, .target = {0, 0}, .move_id = 214},
        {.kind = EV_MOVE_USED, .user = {0, 0}, .target = {1, 0}, .move_id = 33},
        {.kind = EV_MOVE_USED, .user = {1, 0}, .target = {1, 0}, .move_id = 214},
        {.kind = EV_MOVE_USED, .user = {1, 0}, .target = {1, 0}, .move_id = 118},
        {.kind = EV_FAIL, .user = {1, 0}, .target = {1, 0}, .move_id = 118, .condition = BEFF_SLEEP_TALK},
        {.kind = EV_FAIL, .user = {0, 0}, .target = {0, 0}, .move_id = 214},
        {.kind = EV_STATUS, .user = {0, 0}, .target = {0, 0}, .move_id = 156, .condition = BST_SLEEP},
        {.kind = EV_HEAL, .user = {0, 0}, .target = {0, 0}, .move_id = 156, .amount = 30, .hp_after = 60},
    }, 8};
    static const struct { MessageKind kind; uint8_t side; uint16_t move; } order[] = {
        {MSG_MOVE, 0, 214}, {MSG_MOVE, 0, 33}, {MSG_MOVE, 1, 214}, {MSG_MOVE, 1, 118}, {MSG_CALL_UNSUPPORTED, 1, 118},
        {MSG_FAIL, 0, 0}, {MSG_STATUS, 0, 0}, {MSG_HEAL, 0, 0}};
    animation_play(&anim, single, &sleep);
    at = 0;
    for (unsigned i = 0; i < 900; ++i) {
        const bool done = animation_tick(&anim, single);
        const SceneMessage *m = &anim.message;
        if (at + 1 < 8 && m->kind == order[at + 1].kind && m->move == order[at + 1].move && m->subject.side == order[at + 1].side) ++at;
        assert(m->kind == order[at].kind && m->subject.side == order[at].side && m->move == order[at].move);
        if (done) break;
    }
    assert(at == 7 && anim.actor[0][0].hp == 60);
    puts("presentation-test OK");
}
