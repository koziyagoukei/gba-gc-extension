#include "battle_internal.h"

#include <string.h>

uint32_t bc_next_random(Battle *b) {
    uint32_t x = b->rng;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
#ifdef BATTLE_TRACE_RNG  // test builds: how many draws, and between which events (tools/e8-tests.sh, e8-native-check.sh)
    battle_rng_drawn(b, x);
#endif
    return b->rng = x;
}

const char *battle_init_error_name(int error) {
    switch (error) {
    case BI_OK: return "ok";
    case BI_FORMAT: return "invalid format or active count";
    case BI_PARTY_SIZE: return "invalid roster or result policy";
    case BI_NO_PLAYER_MOVES: return "player has no supported move";
    case BI_NO_OPPONENT_MOVES: return "opponent has no supported move";
    case BI_BAD_TYPES: return "type data out of range";
    case BI_CONDITIONS: return "invalid V7 condition rules or status";
    case BI_UNSUPPORTED_ABILITY: return "strict rules: an ability is not simulated";
    case BI_UNSUPPORTED_MOVE: return "strict rules: a move is not simulated";
    case BI_ITEMS: return "V16: held items are not simulated (grounding)";
    case BI_UNSUPPORTED_ITEM: return "V17: a held item is not simulated and items are not normalised";
    case BI_ITEMS_NORMALIZED: return "strict rules: held items would be normalised";
    case BI_FAINTED_LEAD: return "a lead Pokemon has no HP";
    case BI_ROTATION_LIMITS: return "V24: an action limit in a Rotation battle";
    case BI_RECOVERY_FORMAT: return "V26: a recovery move in a Triple or Rotation battle";
    case BI_RECOVERY_TYPE: return "V26: a recovery move's type out of range";
    case BI_CALLED_SLOTS: return "V26: Sleep Talk may call itself, an empty slot or a charging move";
    }
    return "unknown";
}

bool bc_conditions_enabled(const Battle *b) {
    return b->request->version >= BATTLE_REQUEST_VERSION_CONDITIONS;
}

bool bc_has_type(const Battler *mon, uint8_t type) {
    return mon->types[0] == type || (mon->type_count == 2 && mon->types[1] == type);
}

unsigned bc_stage_scale(unsigned value, int stage, unsigned base) {
    if (stage < -6) stage = -6;
    if (stage > 6) stage = 6;
    return stage < 0 ? value * base / (base - stage) : value * (base + stage) / base;
}

uint8_t bc_status_kind(const Battle *b, const Battler *mon) {
    return bc_conditions_enabled(b) ? BATTLE_CONDITION_KIND(mon->status) : BST_NONE;
}

// V15: the holder's speed records (Swift Swim) between the stages and paralysis.
static unsigned speed(const Battle *b, const Battler *mon) {
    if (!bc_conditions_enabled(b)) return mon->speed;
    unsigned value = bc_stage_scale(mon->speed, mon->stat_stages[BSTAT_SPE], 2);
    value = bc_modify_speed(b, mon, value);
    if (bc_status_kind(b, mon) == BST_PARALYSIS)
        value /= b->request->conditions.paralysis_speed_divisor;
    return value ? value : 1;
}

bool battle_move_supported(const BattleRequest *r, const BattleMove *m) {
    if (m->unsupported || m->type >= r->type_count || m->accuracy > 100) return false;
    const uint8_t target = m->target & BTARGET_CLASS_MASK;
    if (target < BTARGET_SINGLE || target > BTARGET_SELF) return false;
    if (r->version >= BATTLE_REQUEST_VERSION_EFFECTS) return bc_effects_supported(r, m);
    if (!battle_effect_valid(m->effect, r->version)) return false;
    if (m->effect >= BME_STAGE_BASE) {
        if (m->category != BCAT_STATUS || m->power) return false;
        if (m->effect == BATTLE_STATUS_EFFECT(BST_FROSTBITE) && !(r->conditions.flags & BCR_FROSTBITE))
            return false;
        if (m->effect == BATTLE_STATUS_EFFECT(BST_FREEZE) && (r->conditions.flags & BCR_FROSTBITE))
            return false;
        return true;
    }
    if (m->effect != BME_HIT) {
        if (r->version < BATTLE_REQUEST_VERSION_DRAG || r->battle_type != BTYPE_TRAINER || target != BTARGET_SINGLE ||
            m->effect > (r->version >= BATTLE_REQUEST_VERSION_PIVOT ? BME_PIVOT : BME_FORCE_OUT_ON_HIT)) return false;
        if (m->effect == BME_FORCE_OUT) return m->category == BCAT_STATUS && !m->power;
    }
    return m->power && (m->category == BCAT_PHYSICAL || m->category == BCAT_SPECIAL);
}

static void load_battler(Battler *out, const BattleEntry *e) {
    const PokemonRecord *r = &e->record;
    memset(out, 0, sizeof(*out));
    out->entry = e;
    out->party_slot = r->slot;
    out->level = r->level;
    out->type_count = e->mon.type_count;
    out->types[0] = e->mon.types[0];
    out->types[1] = e->mon.types[1];
    out->hp = r->hp;
    out->max_hp = r->max_hp;
    out->attack = r->attack;
    out->defense = r->defense;
    out->sp_attack = r->sp_attack;
    out->sp_defense = r->sp_defense;
    out->speed = r->speed;
    out->status = r->status;
    out->sleep_start = BATTLE_CONDITION_COUNTER(r->status);
    for (unsigned i = 0; i < 4; ++i) {
        out->moves[i] = e->mon.moves[i];
        out->move_ids[i] = r->moves[i];
        out->pp[i] = r->pp[i];
        out->max_pp[i] = r->max_pp[i];
    }
    out->fainted = r->hp == 0;
    out->vol.charge_slot = BATTLE_SLOT_NONE;
    out->item_from = r->held_item ? e : NULL;  // V17: it starts with its own item
}

unsigned battle_formation_size(uint8_t format) {
    switch (format) {
    case BATTLE_FORMAT_SINGLE: return 1;
    case BATTLE_FORMAT_DOUBLE: return 2;
    case BATTLE_FORMAT_TRIPLE:
    case BATTLE_FORMAT_ROTATION: return 3;
    default: return 0;
    }
}

static bool field_position(const Battle *b, Position p) {
    return p.side < 2 && p.slot < b->sides[p.side].active_count;
}

static bool roster_battle(const Battle *b) {
    return b->request->version >= BATTLE_REQUEST_VERSION_ROSTER;
}

const Battler *battle_at(const Battle *b, Position p) {
    if (!field_position(b, p)) return NULL;
    const Side *s = &b->sides[p.side];
    const uint8_t index = s->active[p.slot];
    return index < s->count ? &s->battlers[index] : NULL;
}

Battler *bc_mutable_at(Battle *b, Position p) {
    if (!field_position(b, p)) return NULL;
    Side *s = &b->sides[p.side];
    const uint8_t index = s->active[p.slot];
    return index < s->count ? &s->battlers[index] : NULL;
}

static bool rotation_battle(const Battle *b) {
    return b->request->format == BATTLE_FORMAT_ROTATION;
}

Battler *battle_active(Battle *b, uint8_t side) {
    return bc_mutable_at(b, (Position){side, rotation_battle(b) ? BPOS_CENTER : 0});
}

uint8_t battle_rotation_slot(uint8_t rotation) {
    switch (rotation) {
    case BROT_KEEP: return BPOS_CENTER;
    case BROT_LEFT: return BPOS_LEFT;
    case BROT_RIGHT: return BPOS_RIGHT;
    default: return BATTLE_SLOT_NONE;
    }
}

uint8_t battle_rotation_origin(uint8_t rotation, uint8_t destination) {
    static const uint8_t origins[3][3] = {
        {BPOS_LEFT, BPOS_CENTER, BPOS_RIGHT},
        {BPOS_RIGHT, BPOS_LEFT, BPOS_CENTER},
        {BPOS_CENTER, BPOS_RIGHT, BPOS_LEFT},
    };
    return origins[rotation][destination];
}

bool battle_adjacent(const Battle *b, Position a, Position d) {
    static const uint8_t triple_neighbors[] = {0x3, 0x7, 0x6};
    if (!field_position(b, a) || !field_position(b, d) || (a.side == d.side && a.slot == d.slot)) return false;
    if (b->request->format == BATTLE_FORMAT_TRIPLE) return triple_neighbors[a.slot] & (1u << d.slot);
    if (rotation_battle(b)) return a.slot == BPOS_CENTER && d.slot == BPOS_CENTER;
    return true;
}

bool battle_in_range(const Battle *b, Position holder, Position other, uint8_t range) {
    if (!field_position(b, holder) || !field_position(b, other) || holder.side == other.side) return false;
    if (range == BRANGE_ADJACENT_FOES && b->request->format == BATTLE_FORMAT_TRIPLE)
        return battle_adjacent(b, holder, other);
    return true;
}

bool battle_can_shift(const Battle *b, Position p) {
    const Battler *x = battle_at(b, p);
    return b->request->format == BATTLE_FORMAT_TRIPLE && p.slot != BPOS_CENTER && x && !x->fainted;
}

uint8_t battle_target_mask(const Battle *b, Position user, const BattleMove *m, uint8_t side) {
    if (side > 1 || !battle_at(b, user)) return 0;
    const uint8_t target = m->target & BTARGET_CLASS_MASK;
    if (target == BTARGET_SELF) return side == user.side ? 1u << user.slot : 0;
    if (side == user.side && target != BTARGET_ALL_ADJACENT) return 0;
    uint8_t mask = 0;
    for (uint8_t slot = 0; slot < b->sides[side].active_count; ++slot) {
        const Position p = {side, slot};
        const Battler *target_mon = battle_at(b, p);
        if ((p.side == user.side && p.slot == user.slot) || !target_mon || target_mon->fainted) continue;
        if (rotation_battle(b) && slot != BPOS_CENTER) continue;
        if ((m->target & BTARGET_IGNORE_DISTANCE) || battle_adjacent(b, user, p))
            mask |= 1u << slot;
    }
    return mask;
}

uint8_t battle_command_targets(const Battle *b, Position user, unsigned slot) {
    const Battler *x = battle_at(b, user);
    if (!x || x->fainted || slot >= 4 || !(battle_usable_moves(b, x) & (1u << slot))) return 0;
    const BattleMove *m = &x->moves[slot];
    const uint8_t target = m->target & BTARGET_CLASS_MASK;
    if (rotation_battle(b))
        return target == BTARGET_SELF ? BATTLE_TARGET_AUTO :
               (1u << BPOS_CENTER) | (target == BTARGET_SINGLE ? 0 : BATTLE_TARGET_AUTO);
    const uint8_t foes = battle_target_mask(b, user, m, 1 - user.side);
    if (target == BTARGET_SINGLE) return foes;
    return (foes || battle_target_mask(b, user, m, user.side)) ? foes | BATTLE_TARGET_AUTO : 0;
}

unsigned battle_collect_actors(const Battle *b, uint8_t side, Position *out) {
    if (rotation_battle(b)) {
        out[0] = (Position){side, BPOS_CENTER};
        return 1;
    }
    unsigned count = 0;
    for (uint8_t slot = 0; slot < b->sides[side].active_count; ++slot) {
        const Position pos = {side, slot};
        const Battler *mon = battle_at(b, pos);
        if (mon && !mon->fainted) out[count++] = pos;
    }
    return count;
}

bool battle_limits_enabled(const Battle *b) {
    return b->request->version >= BATTLE_REQUEST_VERSION_ACTION_LIMITS;
}

// One slot's limits in the reference's order (CheckMoveLimitations). Before
// V24 only an empty slot and no PP exist, so the rule is the one it always was.
static uint8_t slot_limits(const Battle *b, const Battler *x, unsigned slot, uint8_t item_limit) {
    const uint16_t id = x->move_ids[slot];
    const BattlerVolatiles *v = &x->vol;
    uint8_t limits = 0;
    if (!id) limits |= BLIM_EMPTY;
    if (!x->pp[slot]) limits |= BLIM_PP;
    if (!battle_limits_enabled(b) || !id) return limits;
    const bool status = x->moves[slot].category == BCAT_STATUS;
    if (v->disable_move && id == v->disable_move) limits |= BLIM_DISABLED;
    if (v->torment && id == v->last_move) limits |= BLIM_TORMENT;  // Struggle is in no slot
    if (v->taunt_turns && status) limits |= BLIM_TAUNT;
    if (v->encore_turns && id != v->encore_move) limits |= BLIM_ENCORE;
    if (item_limit == BIML_CHOICE_LOCK && v->choice_move && id != v->choice_move) limits |= BLIM_CHOICE;
    if (item_limit == BIML_NO_STATUS_MOVES && status) limits |= BLIM_ASSAULT_VEST;
    return limits;
}

// The slots the Pokemon may select (`limits`: each slot's BLIM_* reasons).
static uint8_t legal_slots(const Battle *b, const Battler *x, uint8_t limits[4]) {
    const uint8_t item_limit = battle_limits_enabled(b) ? bc_item_move_limit(b, x) : BIML_NONE;
    uint8_t legal = 0;
    for (unsigned i = 0; i < 4; ++i) {
        limits[i] = slot_limits(b, x, i, item_limit);
        if (!limits[i]) legal |= (uint8_t)(1u << i);
    }
    return legal;
}

// Struggle: nothing may be selected (V4 and later). The one definition, for
// battle_move_choice and battle_can_struggle alike.
static bool struggle_rule(const Battle *b, uint8_t legal, const uint8_t limits[4]) {
    (void)limits;
    return b->request->version >= BATTLE_REQUEST_VERSION_STRUGGLE && !legal;
}

BattleMoveChoice battle_move_choice(const Battle *b, const Battler *x) {
    BattleMoveChoice c = {0};
    if (!x) return c;
    c.legal = legal_slots(b, x, c.limits);
    for (unsigned i = 0; i < 4; ++i)
        if ((c.legal & (1u << i)) && battle_move_supported(b->request, &x->moves[i])) c.runnable |= (uint8_t)(1u << i);
    c.struggle = struggle_rule(b, c.legal, c.limits);
    return c;
}

uint8_t battle_usable_moves(const Battle *b, const Battler *x) {
    // Before V24 the only limits are an empty slot and no PP (slot_limits),
    // so this is battle_move_choice's `runnable`, without its per-slot table:
    // the old versions keep their old cost (docs/b1d-e7-design.md 17.6).
    if (x && !battle_limits_enabled(b)) {
        uint8_t mask = 0;
        for (unsigned i = 0; i < 4; ++i)
            if (x->move_ids[i] && x->pp[i] > 0 && battle_move_supported(b->request, &x->moves[i])) mask |= 1u << i;
        return mask;
    }
    return battle_move_choice(b, x).runnable;
}

bool bc_recovery_enabled(const Battle *b) { return b->request->version >= BATTLE_REQUEST_VERSION_RECOVERY; }

// V26 Sleep Talk: the slots it may call, as the reference draws them
// (GetSleepTalkMove): those of the record without the ones a limit forbids now.
// PP and a Choice lock do not count.
uint8_t bc_callable_slots(const Battle *b, const Battler *x, const BattleEffect *talk) {
    const uint8_t item_limit = bc_item_move_limit(b, x);
    uint8_t mask = 0;
    for (unsigned i = 0; i < 4; ++i)
        if ((talk->arg0 & (1u << i)) && !(slot_limits(b, x, i, item_limit) & ~(BLIM_PP | BLIM_CHOICE)))
            mask |= (uint8_t)(1u << i);
    return mask;
}

// Every slot Sleep Talk may call holds a move that is neither Sleep Talk nor a
// charging move (the reference calls none, so the engine never has to).
static bool called_slots_valid(const Battler *x, uint8_t slots) {
    for (unsigned i = 0; i < 4; ++i)
        if ((slots & (1u << i)) && (!x->move_ids[i] || bc_move_has_effect(&x->moves[i], BEFF_SLEEP_TALK) ||
                                    bc_move_has_effect(&x->moves[i], BEFF_CHARGE)))
            return false;
    return true;
}

// V26: the recovery moves have a reference in Single and Double only, and
// name types the decoder cannot check (it checks the bytes of one move).
static int recovery_check(const Battle *b) {
    const BattleRequest *r = b->request;
    const bool format = r->format == BATTLE_FORMAT_SINGLE || r->format == BATTLE_FORMAT_DOUBLE;
    for (uint8_t side = 0; side < 2; ++side)
        for (uint8_t i = 0; i < b->sides[side].count; ++i)
            for (unsigned m = 0; m < 4; ++m) {
                const BattleMove *move = &b->sides[side].battlers[i].moves[m];
                if (move->unsupported) continue;
                for (unsigned k = 0; k < move->effect_count; ++k) {
                    const BattleEffect *e = &move->effects[k];
                    if (e->kind <= BEFF_V24_LAST) continue;
                    if (!format) return BI_RECOVERY_FORMAT;
                    if (((e->kind == BEFF_ROOST || e->kind == BEFF_SEED) && e->arg0 >= r->type_count) ||
                        (e->kind == BEFF_ROOST && e->arg2 >= r->type_count))
                        return BI_RECOVERY_TYPE;
                    if (e->kind == BEFF_SLEEP_TALK && !called_slots_valid(&b->sides[side].battlers[i], e->arg0))
                        return BI_CALLED_SLOTS;
                }
            }
    return BI_OK;
}

int battle_init(Battle *b, const BattleRequest *r, uint32_t seed) {
    memset(b, 0, sizeof(*b));
    b->request = r;
    b->rng = seed ? seed : 0x9e3779b9u;
    const unsigned active = battle_formation_size(r->format);
    if (!active || r->active_per_side != active ||
        r->version > BATTLE_REQUEST_VERSION_ACCEPTED)
        return BI_FORMAT;
    if (r->version >= BATTLE_REQUEST_VERSION_VOLATILES && !battle_volatile_rules_valid(&r->volatiles))
        return BI_CONDITIONS;
    if (r->version >= BATTLE_REQUEST_VERSION_WEATHER && !battle_field_rules_valid(&r->field, r->type_count))
        return BI_CONDITIONS;
    if (r->version >= BATTLE_REQUEST_VERSION_TERRAIN && !battle_terrain_rules_valid(&r->terrain, r->type_count))
        return BI_CONDITIONS;
    // V16: the grounded rule has no item input (Air Balloon, Iron Ball), so
    // items must be normalised away rather than silently not grounding anyone.
    // V17 carries the items (item blocks; bc_items_check below).
    if (r->version == BATTLE_REQUEST_VERSION_TERRAIN && !(r->rules & RULE_IGNORE_ITEMS)) return BI_ITEMS;
    if (!r->type_count || r->type_count > BATTLE_MAX_TYPES) return BI_BAD_TYPES;
    if (r->version >= BATTLE_REQUEST_VERSION_STRUGGLE &&
        (!r->struggle_power || r->struggle_accuracy > 100 ||
         (r->struggle_recoil != BSTRUGGLE_MAX_HP_FLOOR && r->struggle_recoil != BSTRUGGLE_MAX_HP_NEAREST)))
        return BI_FORMAT;
    if (bc_conditions_enabled(b) && ((r->rules & RULE_IGNORE_STATUS) ||
        !battle_condition_rules_valid(&r->conditions, r->type_count))) return BI_CONDITIONS;
    const bool roster = roster_battle(b);
    if (!r->player_count || !r->opponent_count || r->player_count > BATTLE_MAX_PER_SIDE ||
        r->opponent_count > BATTLE_MAX_PER_SIDE ||
        (!roster && (r->player_count != active || r->opponent_count != active)) ||
        ((roster || active > 1) && r->result_policy != RESULT_POLICY_DISPLAY_ONLY))
        return BI_PARTY_SIZE;
    for (unsigned side = 0; side < 2; ++side) {
        Side *s = &b->sides[side];
        const BattleEntry *entries = side ? r->opponent : r->player;
        s->count = side ? r->opponent_count : r->player_count;
        s->active_count = active;
        memset(s->active, BATTLE_SLOT_NONE, sizeof(s->active));
        unsigned sent = 0;
        for (unsigned i = 0; i < s->count; ++i) {
            load_battler(&s->battlers[i], &entries[i]);
            if (r->version < BATTLE_REQUEST_VERSION_EFFECTS)
                for (unsigned m = 0; m < 4; ++m) bc_translate_legacy_effects(&s->battlers[i].moves[m]);
            const Battler *x = &s->battlers[i];
            if (x->type_count < 1 || x->type_count > 2 || x->types[0] >= r->type_count ||
                (x->type_count == 2 && x->types[1] >= r->type_count)) return BI_BAD_TYPES;
            if (bc_conditions_enabled(b) && !battle_condition_valid(x->status, &r->conditions))
                return BI_CONDITIONS;
            if (x->party_slot == BATTLE_SLOT_NONE || x->hp > x->max_hp) return BI_PARTY_SIZE;
            for (unsigned j = 0; j < i; ++j)
                if (s->battlers[j].party_slot == x->party_slot) return BI_PARTY_SIZE;
            if (x->fainted) {
                if (!roster) return BI_FAINTED_LEAD;
                continue;
            }
            if (!roster && !battle_usable_moves(b, x)) return side ? BI_NO_OPPONENT_MOVES : BI_NO_PLAYER_MOVES;
            if (sent < active) {
                static const uint8_t rotation_order[] = {BPOS_CENTER, BPOS_LEFT, BPOS_RIGHT};
                const unsigned slot = roster && rotation_battle(b) ? rotation_order[sent] : sent;
                s->active[slot] = i;
                ++sent;
            }
        }
        if (!sent) return BI_FAINTED_LEAD;
    }
    // V17: an item the core cannot run stops the battle unless every item is
    // normalised away; under the strict rule normalising stops it too.
    const int items = bc_items_check(b);
    if (items != BI_OK) return items;
    // Strict rules: an ability the core cannot run would change the result.
    if (r->rules & RULE_STRICT_ABILITIES)
        for (uint8_t side = 0; side < 2; ++side)
            for (uint8_t i = 0; i < b->sides[side].count; ++i)
                if (bc_ability_unsupported(b, side, i)) return BI_UNSUPPORTED_ABILITY;
    // V15 strict moves: a known move the core cannot run would change the result too.
    if (r->rules & RULE_STRICT_MOVES)
        for (uint8_t side = 0; side < 2; ++side)
            for (uint8_t i = 0; i < b->sides[side].count; ++i) {
                const Battler *x = &b->sides[side].battlers[i];
                for (unsigned m = 0; m < 4; ++m)
                    if (x->move_ids[m] && x->moves[m].unsupported != UNSUP_EMPTY &&
                        !battle_move_supported(r, &x->moves[m]))
                        return BI_UNSUPPORTED_MOVE;
            }
    // V24: Rotation has no reference for the action limits (design 5.3 option A).
    if (battle_limits_enabled(b) && rotation_battle(b))
        for (uint8_t side = 0; side < 2; ++side)
            for (uint8_t i = 0; i < b->sides[side].count; ++i) {
                const Battler *x = &b->sides[side].battlers[i];
                if (bc_item_move_limit(b, x)) return BI_ROTATION_LIMITS;
                for (unsigned m = 0; m < 4; ++m)
                    if (x->move_ids[m] && battle_move_supported(r, &x->moves[m]) &&
                        bc_move_has_effect(&x->moves[m], BEFF_LIMIT))
                        return BI_ROTATION_LIMITS;
            }
    return bc_recovery_enabled(b) ? recovery_check(b) : BI_OK;
}

static const BattleMove struggle_target = {.target = BTARGET_SINGLE};

bool battle_can_struggle(const Battle *b, Position user) {
    if (b->request->version < BATTLE_REQUEST_VERSION_STRUGGLE) return false;
    const Battler *mon = battle_at(b, user);
    if (!mon || mon->fainted) return false;
    // A legal move which this engine cannot model is still a move (before V24:
    // any move with PP; V24: any move no limit stops).
    // Only `legal` decides, so the support check of battle_move_choice is
    // skipped here: the same rule at the old cost.
    uint8_t limits[4];
    if (!struggle_rule(b, legal_slots(b, mon, limits), limits)) return false;
    return rotation_battle(b) || battle_target_mask(b, user, &struggle_target, 1 - user.side) != 0;
}

bool battle_validate_action(const Battle *b, const Action *a) {
    if (a->kind == ACT_FORFEIT) return a->user.side == 0;
    if (a->kind == ACT_SHIFT) return a->rotation == BROT_KEEP && battle_can_shift(b, a->user);
    if (a->kind == ACT_SWITCH)
        return a->rotation == BROT_KEEP && a->reserve < BATTLE_MAX_PER_SIDE &&
               (battle_switch_mask(b, a->user) & (1u << a->reserve));
    if ((a->kind != ACT_MOVE && a->kind != ACT_STRUGGLE) || !field_position(b, a->user) || a->move_slot >= 4)
        return false;
    Position candidate = a->user;
    if (rotation_battle(b)) {
        if (a->user.slot != BPOS_CENTER) return false;
        candidate.slot = battle_rotation_slot(a->rotation);
    } else if (a->rotation != BROT_KEEP) {
        return false;
    }
    if (a->kind == ACT_STRUGGLE) return battle_can_struggle(b, candidate);
    const uint8_t mask = battle_command_targets(b, candidate, a->move_slot);
    if (!mask) return false;
    if (mask & BATTLE_TARGET_AUTO) return true;
    return a->target.pos.side == 1 - a->user.side && a->target.pos.slot < BC_MAX_ACTIVE &&
           (mask & (1u << a->target.pos.slot));
}

uint8_t bc_first_target(uint8_t mask) {
    for (uint8_t slot = 0; slot < BC_MAX_ACTIVE; ++slot)
        if (mask & (1u << slot)) return slot;
    return 0;
}

// V26, the AI only: a Pokemon awake now does not consider Sleep Talk while it
// can choose another move (docs/b1l-v26-official.md). Its status and moves alone
// decide: not the turns left to sleep, nor what the foe may do. What is legal
// does not change (battle_validate_action), and neither does the number of draws.
static unsigned drop_sleep_talk(const Battle *b, const Battler *mon, Action *choices, unsigned n) {
    if (!bc_recovery_enabled(b) || BATTLE_CONDITION_KIND(mon->status) == BST_SLEEP) return n;
    unsigned kept = 0;
    Action others[4];
    for (unsigned i = 0; i < n; ++i)
        if (!bc_move_has_effect(&mon->moves[choices[i].move_slot], BEFF_SLEEP_TALK)) others[kept++] = choices[i];
    if (!kept || kept == n) return n;
    memcpy(choices, others, kept * sizeof *others);
    return kept;
}

void battle_choose_at(Battle *b, Position user, Action *out) {
    if (battle_forced_action(b, user, out)) return;
    Action choices[4 * BC_MAX_ACTIVE];
    unsigned n = 0;
    const unsigned rotations = rotation_battle(b) ? 3 : 1;
    for (uint8_t rotation = 0; rotation < rotations; ++rotation) {
        const Position candidate = {user.side, rotation_battle(b) ? battle_rotation_slot(rotation) : user.slot};
        if (battle_can_struggle(b, candidate)) {
            choices[n++] = (Action){.kind = ACT_STRUGGLE, .user = user, .rotation = rotation};
            continue;
        }
        const unsigned first = n;
        for (unsigned m = 0; m < 4; ++m) {
            const uint8_t mask = battle_command_targets(b, candidate, m);
            if (!mask) continue;
            choices[n++] = (Action){.kind = ACT_MOVE, .user = user, .move_slot = m,
                .target = {{1 - user.side, bc_first_target(mask)}}, .rotation = rotation};
        }
        if (n > first) n = first + drop_sleep_talk(b, battle_at(b, candidate), choices + first, n - first);
    }
    *out = n ? choices[bc_next_random(b) % n] : (Action){.user = user};
    if (n && out->kind == ACT_MOVE && b->request->format != BATTLE_FORMAT_SINGLE) {
        const Position candidate = {user.side, rotation_battle(b) ? battle_rotation_slot(out->rotation) : user.slot};
        const uint8_t mask = battle_command_targets(b, candidate, out->move_slot) & 7u;
        uint8_t targets[BC_MAX_ACTIVE];
        unsigned count = 0;
        for (uint8_t slot = 0; slot < BC_MAX_ACTIVE; ++slot)
            if (mask & (1u << slot)) targets[count++] = slot;
        if (count > 1) out->target.pos.slot = targets[bc_next_random(b) % count];
    }
    if (!n && battle_can_shift(b, user)) out->kind = ACT_SHIFT;
}

void battle_choose_ai(Battle *b, uint8_t side, Action *out) {
    battle_choose_at(b, (Position){side, rotation_battle(b) ? BPOS_CENTER : 0}, out);
}

uint8_t bc_effectiveness(const Battle *b, const Battler *a, uint8_t move_type, const Battler *d) {
    const uint8_t n = b->request->type_count;
    unsigned e = bc_ability_type_factor(b, a, move_type, d->types[0], b->request->type_chart[move_type * n + d->types[0]]);
    if (d->type_count == 2 && d->types[1] != d->types[0])
        e = e * bc_ability_type_factor(b, a, move_type, d->types[1], b->request->type_chart[move_type * n + d->types[1]]) / 4;
    return (uint8_t)e;
}

bool bc_battle_decided(const Battle *b) {
    for (unsigned side = 0; side < 2; ++side) {
        bool standing = false;
        for (unsigned i = 0; i < b->sides[side].count; ++i) standing |= !b->sides[side].battlers[i].fainted;
        if (!standing) return true;
    }
    return false;
}

bool bc_fixed_point(const Battle *b) { return b->request->version >= BATTLE_REQUEST_VERSION_FIXED_POINT; }

// The damage of one hit. V13 and earlier: integer steps, each floored, and
// the spread and semi-invulnerable factors applied by the caller after the
// damage minimum. V14 (docs/modifiers.md) follows the Gen 5+ formula: base
// damage, spread x0.75, random factor, same-type bonus, type, burn, then the
// final modifiers (semi-invulnerable x2 first), each a 4.12 factor rounded
// to the nearest integer (an exact half down). V15 adds the weather step
// between the spread and the random factor (docs/weather.md).
uint16_t bc_calculate_damage(const Battle *b, const Battler *a, const BattleMove *m, const Battler *d,
                             unsigned random_percent, bool typeless, unsigned flags, uint8_t *eff) {
    *eff = typeless ? 4 : bc_effectiveness(b, a, m->type, d);
    if (*eff == 0) return 0;
    const bool physical = m->category == BCAT_PHYSICAL;
    unsigned atk = physical ? a->attack : a->sp_attack;
    unsigned def = physical ? d->defense : d->sp_defense;
    if (bc_conditions_enabled(b)) {
        atk = bc_stage_scale(atk, a->stat_stages[physical ? BSTAT_ATK : BSTAT_SPA], 2);
        def = bc_stage_scale(def, d->stat_stages[physical ? BSTAT_DEF : BSTAT_SPD], 2);
    }
    // Modifiers of the move (V13) and of both abilities (V11+), per stage
    // (battle_modifiers.c): base power, power, attacking and defending stat.
    const bool fx = bc_fixed_point(b);
    ModContext c = {.b = b, .attacker = a, .defender = d, .move = m, .typeless = typeless,
                    .doubled = (flags & BCD_DOUBLED) != 0, .base_power = m->power};
    c.base_power = (unsigned)bc_modify(&c, BMOD_BASE_POWER, m->power);
    const unsigned power = (unsigned)bc_modify(&c, BMOD_POWER, c.base_power);
    atk = (unsigned)bc_modify(&c, BMOD_ATTACK, atk);
    def = (unsigned)bc_modify(&c, BMOD_DEFENSE, def);
    uint64_t dmg = ((2u * a->level / 5u + 2u) * (uint64_t)power * atk / (def ? def : 1)) / 50u + 2u;
    if (fx && (flags & BCD_SPREAD)) dmg = bc_fx_apply(3072u, dmg);
    // V15: the weather step, after the spread factor and before the random
    // factor, outside the modifier chains (the first field record that holds).
    if (bc_weather_rules(b)) dmg = bc_modify(&c, BMOD_WEATHER, dmg);
    dmg = dmg * random_percent / 100u;
    if (!typeless && (m->type == a->types[0] || (a->type_count == 2 && m->type == a->types[1]))) {
        const unsigned stab = bc_ability_stab(b, a);
        dmg = fx ? bc_fx_apply(bc_fx_percent(stab), dmg) : dmg * stab / 100u;
    }
    dmg = fx ? bc_fx_apply(*eff * 1024u, dmg) : dmg * *eff / 4u;
    if ((physical && bc_status_kind(b, a) == BST_BURN && !bc_ability_ignores_burn(b, a)) ||
        (!physical && bc_status_kind(b, a) == BST_FROSTBITE))
        dmg = fx ? bc_fx_apply(2048u, dmg) : dmg / 2;
    dmg = bc_modify(&c, BMOD_FINAL, dmg);
    if (dmg == 0) dmg = 1;
    return dmg > 0xffff ? 0xffff : (uint16_t)dmg;
}

uint16_t battle_damage(const Battle *b, const Battler *a, const BattleMove *m, const Battler *d,
                       unsigned random_percent, uint8_t *eff) {
    return bc_calculate_damage(b, a, m, d, random_percent, false, 0, eff);
}

void bc_emit(EventLog *log, BattleEvent ev) {
    if (log->count < BC_MAX_EVENTS) log->events[log->count++] = ev;
}

uint8_t battle_reserve_mask(const Battle *b, uint8_t side) {
    if (side >= 2 || !roster_battle(b) || b->outcome != OUTCOME_NONE) return 0;
    const Side *s = &b->sides[side];
    uint8_t mask = 0;
    for (unsigned i = 0; i < s->count; ++i)
        if (!s->battlers[i].fainted) mask |= 1u << i;
    for (unsigned pos = 0; pos < s->active_count; ++pos)
        if (s->active[pos] < s->count) mask &= ~(1u << s->active[pos]);
    return mask;
}

uint8_t battle_switch_mask(const Battle *b, Position p) {
    if (b->request->version < BATTLE_REQUEST_VERSION_SWITCH ||
        (rotation_battle(b) && p.slot != BPOS_CENTER)) return 0;
    const Battler *mon = battle_at(b, p);
    return mon && !mon->fainted ? battle_reserve_mask(b, p.side) : 0;
}

uint8_t battle_replacement_mask(const Battle *b, Position p) {
    if (!field_position(b, p) || battle_at(b, p)) return 0;
    return battle_reserve_mask(b, p.side);
}

bool battle_pending_replacement(const Battle *b, Position *position) {
    if (!roster_battle(b) || b->outcome != OUTCOME_NONE) return false;
    for (uint8_t side = 0; side < 2; ++side)
        for (uint8_t slot = 0; slot < b->sides[side].active_count; ++slot) {
            const Position p = {side, slot};
            if (!battle_replacement_mask(b, p)) continue;
            if (position) *position = p;
            return true;
        }
    return false;
}

static void place(Battle *b, Position p, uint8_t index, EventLog *log) {
    Side *side = &b->sides[p.side];
    Battler *mon = &side->battlers[index];
    side->active[p.slot] = index;
    mon->vol.entered = true;
    bc_emit(log, (BattleEvent){.kind = EV_SEND_OUT, .target = p, .battler = index,
                            .amount = mon->max_hp, .hp_after = mon->hp, .condition = bc_status_kind(b, mon)});
}

static void send_out(Battle *b, Position p, uint8_t index, EventLog *log) {
    place(b, p, index, log);
    bc_ability_on_entry(b, p, log);
    bc_item_on_entry(b, p, log);  // V19: after its entry abilities (FIRST_EVENT_BLOCK_ITEMS)
}

// Entry abilities of several Pokemon entering together, in speed order (a
// tie decided by a draw, as in turn order): the leads at the battle start
// and, from V15, the replacements of one round.
static void entries_by_speed(Battle *b, const uint8_t mask[2], EventLog *log) {
    Position order[BC_MAX_ACTIONS];
    uint32_t tie[BC_MAX_ACTIONS];
    unsigned count = 0;
    for (uint8_t side = 0; side < 2; ++side)
        for (uint8_t slot = 0; slot < b->sides[side].active_count; ++slot) {
            const Position p = {side, slot};
            const Battler *mon = battle_at(b, p);
            if (!(mask[side] & (1u << slot)) || !mon || mon->fainted) continue;
            const uint32_t t = bc_next_random(b);
            const unsigned s = speed(b, mon);
            unsigned j = count++;
            for (; j > 0; --j) {
                const unsigned os = speed(b, battle_at(b, order[j - 1]));
                if (s < os || (s == os && t <= tie[j - 1])) break;
                order[j] = order[j - 1];
                tie[j] = tie[j - 1];
            }
            order[j] = p;
            tie[j] = t;
        }
    // V19: each Pokemon's item right after its own entry abilities.
    for (unsigned i = 0; i < count; ++i) {
        bc_ability_on_entry(b, order[i], log);
        bc_item_on_entry(b, order[i], log);
    }
}

// V15: the replacements after a turn enter together; their entry abilities
// run once the last one is in, in speed order like the leads' (two weather
// setters: the slower one's weather stays). Earlier requests run each
// replacement's entry abilities at once, as before.
bool battle_replace(Battle *b, Position p, uint8_t index, EventLog *log) {
    if (index >= BATTLE_MAX_PER_SIDE || !(battle_replacement_mask(b, p) & (1u << index))) return false;
    log->count = 0;
    if (!bc_weather_rules(b)) {
        send_out(b, p, index, log);
        return true;
    }
    place(b, p, index, log);
    b->entry_pending[p.side] |= (uint8_t)(1u << p.slot);
    if (battle_pending_replacement(b, NULL)) return true;
    const uint8_t pending[2] = {b->entry_pending[0], b->entry_pending[1]};
    b->entry_pending[0] = b->entry_pending[1] = 0;
    entries_by_speed(b, pending, log);
    return true;
}

static void clear_fainted_positions(Battle *b) {
    if (!roster_battle(b)) return;
    for (uint8_t side = 0; side < 2; ++side)
        for (uint8_t slot = 0; slot < b->sides[side].active_count; ++slot) {
            const Battler *mon = battle_at(b, (Position){side, slot});
            if (mon && mon->fainted) b->sides[side].active[slot] = BATTLE_SLOT_NONE;
        }
}

static bool side_defeated(Battle *b, uint8_t side) {
    const Side *s = &b->sides[side];
    for (unsigned i = 0; i < s->count; ++i)
        if (!s->battlers[i].fainted) return false;
    return true;
}

static void finish(Battle *b, uint8_t outcome, EventLog *log) {
    b->outcome = outcome;
    bc_emit(log, (BattleEvent){.kind = EV_END, .outcome = outcome});
}

static Position locate(const Battle *b, uint8_t side, uint8_t battler) {
    const Side *s = &b->sides[side];
    for (uint8_t slot = 0; slot < s->active_count; ++slot)
        if (s->active[slot] == battler) return (Position){side, slot};
    return (Position){side, BATTLE_SLOT_NONE};
}

static void rotate(Battle *b, uint8_t side, uint8_t rotation, EventLog *log) {
    if (rotation == BROT_KEEP) return;
    uint8_t *slots = b->sides[side].active;
    uint8_t old[BC_MAX_ACTIVE];
    memcpy(old, slots, sizeof(old));
    for (uint8_t slot = 0; slot < BC_MAX_ACTIVE; ++slot) {
        slots[slot] = old[battle_rotation_origin(rotation, slot)];
        if (slots[slot] < BATTLE_MAX_PER_SIDE) bc_volatiles_on(&b->sides[side].battlers[slots[slot]], VOL_ROTATE);
    }
    bc_emit(log, (BattleEvent){.kind = EV_ROTATE, .user = {side, battle_rotation_slot(rotation)},
                            .target = {side, BPOS_CENTER}, .rotation = rotation});
}

static void shift(Battle *b, Position user, EventLog *log) {
    uint8_t *slots = b->sides[user.side].active;
    const uint8_t old = slots[user.slot];
    slots[user.slot] = slots[BPOS_CENTER];
    slots[BPOS_CENTER] = old;
    bc_emit(log, (BattleEvent){.kind = EV_SHIFT, .user = user, .target = {user.side, BPOS_CENTER}});
}

static void center_triple_finalists(Battle *b, EventLog *log) {
    if (!roster_battle(b) || b->request->format != BATTLE_FORMAT_TRIPLE) return;
    Position last[2];
    for (uint8_t side = 0; side < 2; ++side) {
        if (battle_reserve_mask(b, side)) return;
        Position active[BC_MAX_ACTIVE];
        if (battle_collect_actors(b, side, active) != 1) return;
        last[side] = active[0];
    }
    if (battle_adjacent(b, last[0], last[1])) return;
    shift(b, last[0], log);
    shift(b, last[1], log);
}

static unsigned action_rank(const Battle *b, ActionKind kind) {
    if (kind == ACT_SWITCH) return 2;
    if (kind == ACT_SHIFT && b->request->version < BATTLE_REQUEST_VERSION_PIVOT) return 1;
    return 0;
}

static bool acts_first(const Battle *b, const TurnAction *a, const TurnAction *d) {
    const unsigned ax = action_rank(b, a->action.kind), dx = action_rank(b, d->action.kind);
    if (ax != dx) return ax > dx;
    if (a->priority != d->priority) return a->priority > d->priority;
    if (a->speed != d->speed) return a->speed > d->speed;
    return a->tie > d->tie;
}

void bc_execute_switch(Battle *b, Position user, uint8_t index, EventKind reason, EventLog *log) {
    if (!(battle_switch_mask(b, user) & (1u << index))) return;
    Battler *outgoing = bc_mutable_at(b, user);
    const bool acted = outgoing->vol.acted;
    memset(outgoing->stat_stages, 0, sizeof(outgoing->stat_stages));
    bc_effects_reset_volatiles(outgoing);
    const uint8_t condition = bc_status_kind(b, outgoing);
    if (condition == BST_TOXIC) outgoing->status = BATTLE_CONDITION(BST_TOXIC, 0);
    if (condition == BST_SLEEP && (b->request->conditions.flags & BCR_SLEEP_RESET_ON_SWITCH))
        outgoing->status = BATTLE_CONDITION(BST_SLEEP, outgoing->sleep_start);
    bc_emit(log, (BattleEvent){.kind = reason, .target = user,
                            .battler = b->sides[user.side].active[user.slot]});
    send_out(b, user, index, log);
    // V24: the reference counts actions by position (HasBattlerActedThisTurn):
    // a Pokemon switched in by its own action (a switch, a pivot) has acted;
    // one dragged in takes over whether its position had acted.
    if (battle_limits_enabled(b)) b->sides[user.side].battlers[index].vol.acted = reason == EV_DRAG_OUT ? acted : true;
}

static uint8_t random_reserve(Battle *b, uint8_t mask) {
    uint8_t candidates[BATTLE_MAX_PER_SIDE];
    unsigned count = 0;
    for (uint8_t i = 0; i < BATTLE_MAX_PER_SIDE; ++i)
        if (mask & (1u << i)) candidates[count++] = i;
    return candidates[count > 1 ? bc_next_random(b) % count : 0];
}

bool bc_drag_out(Battle *b, Position target, EventLog *log) {
    const uint8_t mask = battle_switch_mask(b, target);
    if (!mask) return false;
    bc_execute_switch(b, target, random_reserve(b, mask), EV_DRAG_OUT, log);
    return true;
}

bool bc_sure_hit(const Battle *b, Position user, const BattleMove *move) {
    if (!bc_conditions_enabled(b)) return false;
    const bool toxic = move->effect == BATTLE_STATUS_EFFECT(BST_TOXIC) ||
        (move->category == BCAT_STATUS && move->effect_count == 1 && move->effects[0].kind == BEFF_STATUS &&
         move->effects[0].arg0 == BST_TOXIC);
    return toxic && (b->request->conditions.flags & BCR_POISON_TOXIC_ALWAYS_HITS) &&
           bc_has_type(battle_at(b, user), b->request->conditions.poison_type);
}

// V15 accuracy stages use the game's ratio table (hundredths, stage -6..+6),
// which differs from 3 / (3 + n) at -4 and -5.
static unsigned accuracy_stage(unsigned accuracy, int stage) {
    static const uint16_t ratio[13] = {33, 36, 43, 50, 60, 75, 100, 133, 166, 200, 233, 266, 300};
    if (stage < -6) stage = -6;
    if (stage > 6) stage = 6;
    return accuracy * ratio[stage + 6] / 100u;
}

bool bc_missed(Battle *b, Position user, Position target, const BattleMove *move) {
    if (!move->accuracy) return false;
    unsigned accuracy = move->accuracy;
    if (bc_conditions_enabled(b)) {
        const Battler *a = battle_at(b, user), *d = battle_at(b, target);
        if (bc_sure_hit(b, user, move) || bc_ability_sure_hit(b, user, target)) return false;
        // V15: a weather rule of the move replaces its accuracy before the stages (0: never misses).
        if (bc_weather_accuracy(b, move, &accuracy) && !accuracy) return false;
        const int evasion = bc_ability_ignores_evasion(b, user) ? 0 : d->stat_stages[BSTAT_EVA];
        const int stage = a->stat_stages[BSTAT_ACC] - evasion;
        accuracy = bc_weather_rules(b) ? accuracy_stage(accuracy, stage) : bc_stage_scale(accuracy, stage, 3);
        accuracy = bc_ability_accuracy(b, user, accuracy);
        accuracy = bc_modify_accuracy(b, a, move, d, accuracy);  // V15 records (Sand Veil)
    }
    return bc_next_random(b) % 100u >= accuracy;
}

void bc_cure_status(Battler *mon, BattleEvent ev, EventLog *log) {
    ev.kind = EV_CURE;
    ev.condition = BATTLE_CONDITION_KIND(mon->status);
    mon->status = BST_NONE;
    mon->sleep_start = 0;
    bc_emit(log, ev);
}

// paralysis: false for the sleep/freeze check, true for the paralysis check.
// asleep_too: the move also runs asleep (V26 Sleep Talk): the counter goes down
// all the same, and a user it wakes is awake for the move.
static bool blocked_by_status(Battle *b, Position user, bool paralysis, bool asleep_too, EventLog *log) {
    Battler *mon = bc_mutable_at(b, user);
    const uint8_t kind = bc_status_kind(b, mon);
    if (paralysis != (kind == BST_PARALYSIS)) return false;
    const BattleConditionRules *rules = &b->request->conditions;
    const BattleEvent ev = {.kind = EV_STATUS_BLOCK, .user = user, .target = user, .condition = kind};
    if (kind == BST_SLEEP) {
        const unsigned remaining = BATTLE_CONDITION_COUNTER(mon->status) - 1;
        if (remaining) mon->status = BATTLE_CONDITION(kind, remaining);
        else {
            bc_cure_status(mon, ev, log);
            return false;
        }
        if (asleep_too) return false;
    } else if (kind == BST_FREEZE) {
        if (bc_next_random(b) % 100u < rules->thaw_percent) {
            bc_cure_status(mon, ev, log);
            return false;
        }
    } else if (kind != BST_PARALYSIS || bc_next_random(b) % rules->paralysis_block_divisor) {
        return false;
    }
    bc_emit(log, ev);
    return true;
}

bool bc_immune_to_status(const BattleConditionRules *rules, const Battler *mon, uint8_t kind) {
    switch (kind) {
    case BST_POISON:
    case BST_TOXIC: return bc_has_type(mon, rules->poison_type) || bc_has_type(mon, rules->steel_type);
    case BST_BURN: return bc_has_type(mon, rules->fire_type);
    case BST_PARALYSIS: return (rules->flags & BCR_ELECTRIC_IMMUNE) && bc_has_type(mon, rules->electric_type);
    case BST_FREEZE:
    case BST_FROSTBITE: return bc_has_type(mon, rules->ice_type);
    default: return false;
    }
}

void bc_apply_damage(Battle *b, BattleEvent ev, uint16_t damage, EventLog *log) {
    Battler *mon = bc_mutable_at(b, ev.target);
    mon->hp = damage >= mon->hp ? 0 : (uint16_t)(mon->hp - damage);
    ev.amount = damage;
    ev.hp_after = mon->hp;
    bc_emit(log, ev);
    if (!mon->hp) {
        mon->fainted = true;
        memset(mon->stat_stages, 0, sizeof(mon->stat_stages));
        bc_volatiles_on(mon, VOL_FAINT);
        bc_emit(log, (BattleEvent){.kind = EV_FAINT, .target = ev.target});
    }
}

unsigned bc_restore_hp(Battle *b, BattleEvent ev, unsigned amount, EventLog *log) {
    Battler *mon = bc_mutable_at(b, ev.target);
    if (mon->fainted || mon->hp >= mon->max_hp) return 0;
    const unsigned room = mon->max_hp - mon->hp;
    if (!amount) amount = 1;
    if (amount > room) amount = room;
    mon->hp = (uint16_t)(mon->hp + amount);
    ev.amount = (uint16_t)amount;
    ev.hp_after = mon->hp;
    bc_emit(log, ev);
    return amount;
}

void bc_share_hp(Battle *b, BattleEvent ev, unsigned hp, EventLog *log) {
    Battler *mon = bc_mutable_at(b, ev.target);
    const uint16_t before = mon->hp;
    mon->hp = hp > mon->max_hp ? mon->max_hp : hp ? (uint16_t)hp : 1;
    ev.stage = mon->hp > before ? 1 : mon->hp < before ? -1 : 0;
    ev.amount = mon->hp > before ? mon->hp - before : before - mon->hp;
    ev.hp_after = mon->hp;
    bc_emit(log, ev);
}

void bc_struggle_recoil(Battle *b, Position user, EventLog *log) {
    const unsigned max_hp = battle_at(b, user)->max_hp;
    const unsigned rounding = b->request->struggle_recoil == BSTRUGGLE_MAX_HP_NEAREST ? 2 : 0;
    const uint16_t recoil = (max_hp + rounding) / 4u;
    bc_apply_damage(b, (BattleEvent){.kind = EV_RECOIL, .user = user, .target = user}, recoil ? recoil : 1, log);
}

static void execute_struggle(Battle *b, Position user, EventLog *log) {
    const BattleRequest *rules = b->request;
    const Battler *origin = battle_at(b, user);
    const uint8_t foe = 1 - user.side;
    const uint8_t mask = battle_target_mask(b, user, &struggle_target, foe);
    uint8_t targets[BC_MAX_ACTIVE];
    unsigned count = 0;
    for (uint8_t slot = 0; slot < BC_MAX_ACTIVE; ++slot)
        if (mask & (1u << slot)) targets[count++] = slot;
    const Position target = {foe, count > 1 ? targets[bc_next_random(b) % count] : count ? targets[0] : 0};
    bc_emit(log, (BattleEvent){.kind = EV_MOVE_USED, .user = user, .target = target, .move_id = BATTLE_MOVE_STRUGGLE});
    if (battle_limits_enabled(b)) bc_mutable_at(b, user)->vol.last_move = BATTLE_MOVE_STRUGGLE;  // V24
    if (!count) {
        bc_emit(log, (BattleEvent){.kind = EV_NO_EFFECT, .user = user, .target = target, .move_id = BATTLE_MOVE_STRUGGLE});
        return;
    }
    // Struggle makes contact (V11 contact abilities; the flag means nothing earlier).
    const BattleMove move = {.power = rules->struggle_power, .category = BCAT_PHYSICAL,
                             .accuracy = rules->struggle_accuracy, .target = BTARGET_SINGLE,
                             .move_flags = BMF_CONTACT};
    // Protect, semi-invulnerable states and substitutes apply as to any hit;
    // the recoil follows only a hit that landed (a substitute hit counts).
    unsigned kos;
    BcMoveEnd end;
    bool recoiled;
    if (!bc_struggle_strike(b, user, target, &move, log, &kos, &end, &recoiled)) {
        bc_items_after_action(b, user, false, NULL, log);  // V19: the move end
        return;
    }
    // V11-V21: the recoil after the hit's results (contact abilities); V22 had it with the hit.
    if (!recoiled) bc_struggle_recoil(b, user, log);
    bc_items_actor_check(b, user, log);  // V19: after the recoil, before Moxie
    bc_ability_after_move(b, user, kos, log);  // Moxie, after recoil
    // V20 Life Orb, V21 Shell Bell (the HP the hit took / 8): after Struggle's own recoil.
    end.origin = origin;
    bc_items_after_action(b, user, true, &end, log);
}

BattleActionState battle_action_state(const Battle *b, Position p) {
    const Battler *mon = battle_at(b, p);
    if (!mon) return BAS_EMPTY;
    if (mon->fainted) return BAS_FAINTED;
    if (mon->vol.recharge) return BAS_RECHARGING;
    if (mon->vol.charge_slot != BATTLE_SLOT_NONE)
        return mon->vol.semi_invulnerable ? BAS_SEMI_INVULNERABLE : BAS_CHARGING;
    return BAS_READY;
}

bool battle_forced_action(const Battle *b, Position p, Action *out) {
    const BattleActionState state = battle_action_state(b, p);
    const Battler *mon = battle_at(b, p);
    if (state == BAS_RECHARGING) {
        *out = (Action){.kind = ACT_RECHARGE, .user = p};
        return true;
    }
    if (state == BAS_CHARGING || state == BAS_SEMI_INVULNERABLE) {
        *out = (Action){.kind = ACT_MOVE, .user = p, .move_slot = mon->vol.charge_slot,
                        .target = {mon->vol.charge_target}};
        return true;
    }
    return false;
}

uint8_t battle_volatile_flags(const Battle *b, Position p) {
    const Battler *mon = battle_at(b, p);
    if (!mon || mon->fainted) return 0;
    uint8_t flags = 0;
    if (mon->vol.confusion) flags |= BVF_CONFUSED;
    if (mon->vol.substitute_hp) flags |= BVF_SUBSTITUTE;
    if (mon->vol.charge_slot != BATTLE_SLOT_NONE) flags |= BVF_CHARGING;
    if (mon->vol.semi_invulnerable) flags |= BVF_SEMI_INVULNERABLE;
    if (mon->vol.recharge) flags |= BVF_RECHARGING;
    Action forced;
    if (battle_forced_action(b, p, &forced)) flags |= BVF_LOCKED;
    return flags;
}

bool battle_pending_pivot(const Battle *b, Position *position) {
    if (!b->resolution.waiting_for_pivot || b->outcome != OUTCOME_NONE) return false;
    if (position) *position = b->resolution.pivot;
    return true;
}

static void sort_actions(const Battle *b, TurnAction *order, unsigned first, unsigned count) {
    for (unsigned i = first + 1; i < count; ++i) {
        const TurnAction action = order[i];
        unsigned j = i;
        for (; j > first && acts_first(b, &action, &order[j - 1]); --j) order[j] = order[j - 1];
        order[j] = action;
    }
}

static bool dynamic_speed(const Battle *b) {
    return bc_conditions_enabled(b) && (b->request->conditions.flags & BCR_DYNAMIC_SPEED);
}

// The actions from `first` on, sorted again by the Speed their Pokemon have now.
static void resort_actions(Battle *b, TurnAction *order, unsigned first, unsigned count) {
    for (unsigned i = first; i < count; ++i)
        order[i].speed = speed(b, &b->sides[order[i].action.user.side].battlers[order[i].battler]);
    sort_actions(b, order, first, count);
}

static void update_action_order(Battle *b) {
    if (dynamic_speed(b)) resort_actions(b, b->resolution.actions, b->resolution.next, b->resolution.count);
}

// V25 (docs/b1g-switch-order.md): the reference puts the switches chosen for a
// turn in battler order (player left, opponent left, player right, opponent
// right) and, with BCR_DYNAMIC_SPEED, sorts the ones still to come by Speed
// after each: the first is the lowest battler's, whatever its Speed. Only for
// the formats it has; Triple and Rotation keep the Speed order, as does V24.
static bool switches_by_battler(const Battle *b) {
    return b->request->version >= BATTLE_REQUEST_VERSION_SWITCH_ORDER &&
           (b->request->format == BATTLE_FORMAT_SINGLE || b->request->format == BATTLE_FORMAT_DOUBLE);
}

static unsigned battler_order(const TurnAction *a) {
    return a->action.user.slot * 2u + a->action.user.side;
}

// The chosen switches, order[0..count), each to its end (entry abilities
// included) before the next. Pivots, drag-outs and replacements never come here.
static void run_switches(Battle *b, TurnAction *order, unsigned count, EventLog *log) {
    const bool by_battler = switches_by_battler(b);
    if (by_battler)
        for (unsigned i = 1; i < count; ++i) {
            const TurnAction action = order[i];
            unsigned j = i;
            for (; j > 0 && battler_order(&action) < battler_order(&order[j - 1]); --j) order[j] = order[j - 1];
            order[j] = action;
        }
    for (unsigned i = 0; i < count; ++i) {
        const Action *action = &order[i].action;
        bc_execute_switch(b, action->user, action->reserve, EV_WITHDRAW, log);
        if (by_battler && dynamic_speed(b)) resort_actions(b, order, i + 1, count);
    }
}

static unsigned residual_damage(Battle *b, Battler *mon, uint8_t kind) {
    unsigned divisor = b->request->conditions.burn_residual_divisor;
    unsigned multiplier = 1;
    if (kind == BST_POISON) divisor = 8;
    if (kind == BST_TOXIC) {
        divisor = 16;
        multiplier = BATTLE_CONDITION_COUNTER(mon->status);
        if (multiplier < 15) ++multiplier;
        mon->status = BATTLE_CONDITION(kind, multiplier);
    }
    const unsigned base = mon->max_hp / divisor;
    return (base ? base : 1) * multiplier;
}

// The end-of-turn order: by speed, fastest first (SortBattlersBySpeed, a
// stable insertion sort). Up to V17 equal speeds keep the player's Pokemon
// first; from V18 they keep the reference's battler order, which alternates
// the sides slot by slot (player left, opponent left, player right ...).
static unsigned end_of_turn_order(const Battle *b, Position *order) {
    Position positions[2][BC_MAX_ACTIVE];
    unsigned active[2], candidates = 0, count = 0;
    Position candidate[BC_MAX_ACTIONS];
    for (uint8_t side = 0; side < 2; ++side) active[side] = battle_collect_actors(b, side, positions[side]);
    if (b->request->version >= BATTLE_REQUEST_VERSION_END_TURN_ITEMS) {
        for (uint8_t slot = 0; slot < BC_MAX_ACTIVE; ++slot)
            for (uint8_t side = 0; side < 2; ++side)
                for (unsigned i = 0; i < active[side]; ++i)
                    if (positions[side][i].slot == slot) candidate[candidates++] = positions[side][i];
    } else {
        for (uint8_t side = 0; side < 2; ++side)
            for (unsigned i = 0; i < active[side]; ++i) candidate[candidates++] = positions[side][i];
    }
    for (unsigned c = 0; c < candidates; ++c) {
        const Battler *mon = battle_at(b, candidate[c]);
        if (!mon || mon->fainted) continue;
        unsigned j = count++;
        for (; j > 0 && speed(b, mon) > speed(b, battle_at(b, order[j - 1])); --j)
            order[j] = order[j - 1];
        order[j] = candidate[c];
    }
    return count;
}

static void resolve_end_of_turn(Battle *b, EventLog *log) {
    if (!bc_conditions_enabled(b)) return;
    Position order[BC_MAX_ACTIONS];
    const unsigned count = end_of_turn_order(b, order);

    // V15: the weather first (countdown, then each Pokemon's weather residual).
    bc_weather_end_turn(b, order, count, log);
    if (bc_recovery_enabled(b)) bc_wish_end_turn(b, order, count, log);  // V26 (ENDTURN_WISH)
    // The reference's first block, Pokemon by Pokemon: its terrain heal (V16),
    // its status cure (Shed Skin), then its item (V18: Leftovers, Black
    // Sludge), all before the next Pokemon and before any status damage.
    for (unsigned i = 0; i < count; ++i) {
        bc_terrain_heal(b, order[i], log);
        bc_ability_end_turn_cure(b, order[i], log);
        bc_item_hp(b, order[i], BITIME_END_TURN, log);
    }
    if (bc_recovery_enabled(b)) bc_seed_end_turn(b, order, count, log);  // V26 (ENDTURN_LEECH_SEED)
    // Each effect group processes eligible battlers in speed order. Replacement
    // happens after the whole phase, including simultaneous losses on both sides.
    static const uint8_t groups[] = {BST_POISON, BST_BURN, BST_FROSTBITE};
    for (unsigned g = 0; g < sizeof(groups); ++g)
        for (unsigned i = 0; i < count; ++i) {
            Battler *mon = bc_mutable_at(b, order[i]);
            const uint8_t kind = bc_status_kind(b, mon);
            if (mon->fainted || (kind != groups[g] && !(kind == BST_TOXIC && groups[g] == BST_POISON))) continue;
            bc_apply_damage(b, (BattleEvent){.kind = EV_RESIDUAL, .user = order[i], .target = order[i],
                                         .condition = kind}, residual_damage(b, mon, kind), log);
            bc_item_hp_check(b, order[i], log);  // V19: at once (BattleScript_DoTurnDmg)
        }
    // V24: Taunt, Torment, Encore, Disable (ENDTURN_TAUNT .. ENDTURN_DISABLE), before the terrain.
    if (battle_limits_enabled(b)) bc_limits_end_turn(b, order, count, log);
    // V16: the terrain counts down after the status damage, before Speed Boost.
    bc_terrain_end_turn(b, log);
    // Then end-of-turn abilities (Speed Boost), in the same speed order.
    for (unsigned i = 0; i < count; ++i) bc_ability_end_turn(b, order[i], log);
}

// V24 (HandleAction_UseMove, Cmd_trysetencore): an encored Pokemon whose
// chosen move is not the encored one uses the encored move instead, at a
// random foe in its range (the reference picks a random target when Encore
// replaces a move). The second turn of a charging move is locked and stays.
static void encore_redirect(Battle *b, Position user, uint8_t *slot, Position *target) {
    const Battler *mon = battle_at(b, user);
    const BattlerVolatiles *v = &mon->vol;
    if (!v->encore_turns || v->charge_slot != BATTLE_SLOT_NONE || v->encore_slot >= 4 ||
        mon->move_ids[v->encore_slot] != v->encore_move || mon->move_ids[*slot] == v->encore_move)
        return;
    *slot = v->encore_slot;
    const BattleMove *m = &mon->moves[*slot];
    if ((m->target & BTARGET_CLASS_MASK) != BTARGET_SINGLE) return;
    const uint8_t foe = 1 - user.side, mask = battle_target_mask(b, user, m, foe);
    uint8_t slots[BC_MAX_ACTIVE];
    unsigned count = 0;
    for (uint8_t s = 0; s < BC_MAX_ACTIVE; ++s)
        if (mask & (1u << s)) slots[count++] = s;
    if (count) *target = (Position){foe, slots[count > 1 ? bc_next_random(b) % count : 0]};
}

// V24 cancelers: PP (not on the locked turn of a charging move), Disable (on
// any turn, a charging move's too) and Taunt (status moves). The move does
// not run, no PP is paid and the last move stays (the caller ends a charge).
static bool move_blocked(Battle *b, Position user, uint8_t slot, uint8_t reason, EventLog *log) {
    const Battler *mon = battle_at(b, user);
    const BattlerVolatiles *v = &mon->vol;
    const uint16_t id = mon->move_ids[slot];
    bool blocked = false;
    if (reason == BLIM_PP) blocked = !mon->pp[slot] && v->charge_slot == BATTLE_SLOT_NONE;
    else if (reason == BLIM_DISABLED) blocked = v->disable_move && id == v->disable_move;
    else if (reason == BLIM_TAUNT) blocked = v->taunt_turns && mon->moves[slot].category == BCAT_STATUS;
    if (blocked)
        bc_emit(log, (BattleEvent){.kind = EV_MOVE_BLOCKED, .user = user, .target = user, .move_id = id,
                                   .condition = reason});
    return blocked;
}

// V24 (CancelerChoiceLock): after the cancelers, a Choice item locks its
// holder to the move it is about to use, unless it is locked already.
static void choice_lock(Battle *b, Position user, uint8_t slot) {
    Battler *mon = bc_mutable_at(b, user);
    if (!mon->vol.choice_move && bc_item_move_limit(b, mon) == BIML_CHOICE_LOCK)
        mon->vol.choice_move = mon->move_ids[slot];
}

static void continue_turn(Battle *b, EventLog *log) {
    TurnResolution *turn = &b->resolution;
    while (turn->next < turn->count) {
        update_action_order(b);
        const TurnAction *action = &turn->actions[turn->next++];
        const Position user = locate(b, action->action.user.side, action->battler);
        TurnAction *current = &turn->actions[turn->next - 1];
        const Battler *actor = battle_at(b, user);
        if (!actor || actor->fainted) {
            current->status = TA_SKIPPED;
            continue;
        }
        Battler *mon = bc_mutable_at(b, user);
        mon->vol.acted = true;
        if (action->action.kind == ACT_SHIFT) {
            if (battle_can_shift(b, user)) shift(b, user, log);
            current->status = TA_DONE;
            continue;
        }
        bool pivot = false;
        current->status = TA_INTERRUPTED;
        // V24: the chosen move after Encore (HandleAction_UseMove), then the
        // reference's cancelers that stop it: PP after sleep, Disable and Taunt
        // after the flinch (CANCELER_POWER_POINTS, _DISABLED, _TAUNTED).
        uint8_t slot = action->action.move_slot;
        Position target = action->action.target.pos;
        const bool limits = battle_limits_enabled(b) && action->action.kind == ACT_MOVE;
        if (limits) encore_redirect(b, user, &slot, &target);
        const bool asleep_too = limits && bc_recovery_enabled(b) && bc_move_has_effect(&mon->moves[slot], BEFF_SLEEP_TALK);
        if (mon->vol.recharge) {
            bc_emit(log, (BattleEvent){.kind = EV_RECHARGE, .user = user, .target = user});
            // ACT-002: BattleScript_MoveUsedMustRecharge ends with moveendall (V19).
            bc_items_after_action(b, user, false, NULL, log);
        } else if (blocked_by_status(b, user, false, asleep_too, log) ||
                   (limits && move_blocked(b, user, slot, BLIM_PP, log)) ||
                   (mon->vol.flinched && (bc_emit(log, (BattleEvent){.kind = EV_FLINCH, .user = user, .target = user}), true)) ||
                   (limits && (move_blocked(b, user, slot, BLIM_DISABLED, log) ||
                               move_blocked(b, user, slot, BLIM_TAUNT, log))) ||
                   bc_confusion_check(b, user, log) || blocked_by_status(b, user, true, false, log)) {
            // A lost action breaks a Protect chain and cancels a charging move.
            mon->vol.protect_uses = 0;
            bc_cancel_charge(b, user, log);
            bc_items_after_action(b, user, false, NULL, log);  // V19: the move end runs all the same
        } else if (action->action.kind == ACT_STRUGGLE) {
            mon->vol.protect_uses = 0;
            execute_struggle(b, user, log);
            current->status = TA_DONE;
        } else {
            if (limits) choice_lock(b, user, slot);
            pivot = bc_execute_move(b, user, slot, target, log);
            current->status = TA_DONE;
        }
        const bool player_lost = side_defeated(b, 0), foe_lost = side_defeated(b, 1);
        if (player_lost || foe_lost) {
            ++b->turn;
            clear_fainted_positions(b);
            finish(b, player_lost && foe_lost ? OUTCOME_DRAW : foe_lost ? OUTCOME_WIN : OUTCOME_LOSE, log);
            return;
        }
        const uint8_t reserves = pivot ? battle_switch_mask(b, user) : 0;
        if (!reserves) continue;
        if (user.side == 0) {
            turn->pivot = user;
            turn->waiting_for_pivot = true;
            return;
        }
        bc_execute_switch(b, user, random_reserve(b, reserves), EV_WITHDRAW, log);
    }
    resolve_end_of_turn(b, log);
    bc_effects_end_turn(b);
    ++b->turn;
    clear_fainted_positions(b);
    const bool player_lost = side_defeated(b, 0), foe_lost = side_defeated(b, 1);
    if (player_lost || foe_lost)
        finish(b, player_lost && foe_lost ? OUTCOME_DRAW : foe_lost ? OUTCOME_WIN : OUTCOME_LOSE, log);
    else
        center_triple_finalists(b, log);
}

bool battle_resume_pivot(Battle *b, uint8_t index, EventLog *log) {
    Position user;
    if (index >= BATTLE_MAX_PER_SIDE || !battle_pending_pivot(b, &user) ||
        !(battle_switch_mask(b, user) & (1u << index))) return false;
    log->count = 0;
    b->resolution.waiting_for_pivot = false;
    bc_execute_switch(b, user, index, EV_WITHDRAW, log);
    continue_turn(b, log);
    return true;
}

void battle_begin(Battle *b, EventLog *log) {
    log->count = 0;
    bc_items_begin_battle(b, log);  // V17: all items off by the rules, said before anything else
    if (!bc_abilities_enabled(b)) {
        bc_weather_begin(b, log);
        bc_terrain_begin(b, log);
        return;
    }
    bc_ability_begin_battle(b, log);
    // V15/V16: the battle-start weather and terrain of the rules, before the entry abilities.
    bc_weather_begin(b, log);
    bc_terrain_begin(b, log);
    // Leads' entry abilities in speed order; a tie is decided by a draw, as in turn order.
    const uint8_t all[2] = {0xff, 0xff};
    entries_by_speed(b, all, log);
}

void battle_run_turn(Battle *b, const Action *in, unsigned count, EventLog *log) {
    TurnAction *order = b->resolution.actions;
    uint8_t seen[2] = {0};
    uint8_t reserved[2] = {0};
    unsigned n = 0;
    log->count = 0;
    if (b->outcome != OUTCOME_NONE) return;
    // A turn refused while a pivot or replacement is pending changes nothing.
    if ((battle_pending_pivot(b, NULL) || battle_pending_replacement(b, NULL)) &&
        !(count == 1 && in[0].kind == ACT_FORFEIT && battle_validate_action(b, in))) return;
    bc_effects_begin_turn(b);
    for (unsigned i = 0; i < count && n < BC_MAX_ACTIONS; ++i) {
        const Action *a = &in[i];
        if (a->kind == ACT_FORFEIT && battle_validate_action(b, a)) {
            b->resolution.waiting_for_pivot = false;
            bc_emit(log, (BattleEvent){.kind = EV_FORFEIT, .user = a->user});
            finish(b, OUTCOME_CANCELLED, log);
            return;
        }
        if (a->kind == ACT_NONE && field_position(b, a->user)) {
            bc_emit(log, (BattleEvent){.kind = EV_NO_MOVES, .user = a->user});
            finish(b, OUTCOME_UNSUPPORTED, log);
            return;
        }
        Action forced;
        if (battle_forced_action(b, a->user, &forced)) continue;  // a locked position acts below
        if (!battle_validate_action(b, a) || (seen[a->user.side] & (1u << a->user.slot))) continue;
        if (a->kind == ACT_SWITCH) {
            const uint8_t bit = 1u << a->reserve;
            if (reserved[a->user.side] & bit) continue;
            reserved[a->user.side] |= bit;
        }
        seen[a->user.side] |= 1u << a->user.slot;
        const uint8_t slot = rotation_battle(b) ? battle_rotation_slot(a->rotation) : a->user.slot;
        const uint8_t index = b->sides[a->user.side].active[slot];
        const Battler *x = &b->sides[a->user.side].battlers[index];
        order[n++] = (TurnAction){*a, index, a->kind == ACT_MOVE ? x->moves[a->move_slot].priority : 0,
                                 speed(b, x), bc_next_random(b), TA_PENDING};
        // A move that picks its own targets ignores the command's target field:
        // store a canonical in-range one so nothing downstream sees a raw value.
        Action *queued = &order[n - 1].action;
        const Position mover = {a->user.side, slot};
        if (queued->kind == ACT_MOVE &&
            (battle_command_targets(b, mover, queued->move_slot) & BATTLE_TARGET_AUTO))
            queued->target.pos = (Position){(uint8_t)(1 - a->user.side), 0};
    }
    // Locked positions (charging, recharging) act without a command. In
    // Rotation only the front acts, and a locked front cannot rotate.
    for (uint8_t side = 0; side < 2 && n < BC_MAX_ACTIONS; ++side) {
        Position actors[BC_MAX_ACTIVE];
        const unsigned count = battle_collect_actors(b, side, actors);
        for (unsigned i = 0; i < count && n < BC_MAX_ACTIONS; ++i) {
            Action forced;
            if ((seen[side] & (1u << actors[i].slot)) || !battle_forced_action(b, actors[i], &forced)) continue;
            seen[side] |= 1u << actors[i].slot;
            const uint8_t index = b->sides[side].active[actors[i].slot];
            const Battler *x = &b->sides[side].battlers[index];
            order[n++] = (TurnAction){forced, index, forced.kind == ACT_MOVE ? x->moves[forced.move_slot].priority : 0,
                                     speed(b, x), bc_next_random(b), TA_PENDING};
        }
    }
    sort_actions(b, order, 0, n);
    unsigned first = 0;
    while (first < n && order[first].action.kind == ACT_SWITCH) ++first;
    run_switches(b, order, first, log);
    if (rotation_battle(b))
        for (unsigned i = first; i < n; ++i)
            rotate(b, order[i].action.user.side, order[i].action.rotation, log);
    b->resolution.next = first;
    b->resolution.count = n;
    continue_turn(b, log);
}
