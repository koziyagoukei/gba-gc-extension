// M4-B1g (docs/b1g-switch-order.md): the order of several switches chosen in
// one turn. The reference is Expansion's, measured by the Frontier tests
// test/battle/gc_switch_order_v25_reference.c and gc_switch_order_reference.c:
// the first switch is the lowest battler's (player left, opponent left, player
// right, opponent right), each later one the fastest of the rest by the
// outgoing Pokemon's Speed at that moment. Request V25, Single and Double.
// V24 and before keep the Speed order; Triple and Rotation (no reference in
// Expansion) keep it at V25 too.
// Built by tools/switch-order-tests.sh (-DGC_TEST_SWITCH_ORDER) and part of
// the default battle_test. A case prints FAIL and counts instead of stopping,
// so that a run on a core without the fix shows every difference.

enum { SO_V24 = BATTLE_REQUEST_VERSION_ACTION_LIMITS, SO_V25 = BATTLE_REQUEST_VERSION_SWITCH_ORDER };

static unsigned so_checks, so_failures;
static struct { const char *what; unsigned version, count, first; } so_failed[32];

static bool so_check(bool ok, const char *what, unsigned version, unsigned detail) {
    ++so_checks;
    if (ok) return true;
    ++so_failures;
    unsigned i = 0;
    while (i < 31 && so_failed[i].what && (strcmp(so_failed[i].what, what) || so_failed[i].version != version)) ++i;
    if (!so_failed[i].count++) {
        so_failed[i].what = what;
        so_failed[i].version = version;
        so_failed[i].first = detail;
    }
    return false;
}

typedef struct { uint8_t n, battler[4]; } SoOrder;  // battler = slot * 2 + side

static SoOrder so_withdrawals(const EventLog *log) {
    SoOrder o = {0};
    for (unsigned i = 0; i < log->count; ++i)
        if (log->events[i].kind == EV_WITHDRAW && o.n < 4)
            o.battler[o.n++] = (uint8_t)(log->events[i].target.slot * 2 + log->events[i].target.side);
    return o;
}

static bool so_is(const SoOrder *o, unsigned n, unsigned a, unsigned b, unsigned c, unsigned d) {
    const unsigned want[4] = {a, b, c, d};
    if (o->n != n) return false;
    for (unsigned i = 0; i < n; ++i)
        if (o->battler[i] != want[i]) return false;
    return true;
}

// Every active Pokemon has one reserve behind it (slot -> reserve active + slot).
// Speeds in battler order; the reserves' run against them.
static void so_request(BattleRequest *r, uint8_t format, uint8_t version, const uint16_t *speeds) {
    make_terrain(r, format);
    r->version = version;
    r->rules &= (uint16_t)~RULE_IGNORE_ITEMS;
    const unsigned active = r->active_per_side;
    for (unsigned side = 0; side < 2; ++side) {
        for (unsigned slot = 0; slot < active; ++slot) add_reserve(r, side);
        BattleEntry *e = side ? r->opponent : r->player;
        for (unsigned slot = 0; slot < active; ++slot) {
            e[slot].record.speed = speeds[slot * 2 + side];
            e[active + slot].record.speed = (uint16_t)(100 - speeds[slot * 2 + side]);
        }
    }
}

static Action so_switch(unsigned battler, unsigned active) {
    const uint8_t side = battler & 1, slot = (uint8_t)(battler / 2);
    return (Action){.kind = ACT_SWITCH, .user = {side, slot}, .reserve = (uint8_t)(active + slot)};
}

// The switches of `mask` (battler bits) and a move for everyone else, in
// battler order or reversed (the order of the commands decides nothing).
static unsigned so_actions(Action *out, unsigned battlers, unsigned mask, bool reversed) {
    for (unsigned k = 0; k < battlers; ++k) {
        const unsigned battler = reversed ? battlers - 1 - k : k;
        out[k] = mask & (1u << battler) ? so_switch(battler, battlers / 2)
                                        : move(battler & 1, (uint8_t)(battler / 2), 0);
    }
    return battlers;
}

static bool so_start(Battle *b, const BattleRequest *r, uint32_t seed, EventLog *log) {
    const int init = battle_init(b, r, seed);
    if (!so_check(init == BI_OK, battle_init_error_name(init), r->version, 0)) return false;
    battle_begin(b, log);
    return true;
}

static void so_turn(const BattleRequest *r, uint32_t seed, unsigned mask, bool reversed, Battle *b, EventLog *log) {
    Action actions[4];
    if (!so_start(b, r, seed, log)) return;
    battle_run_turn(b, actions, so_actions(actions, r->active_per_side * 2, mask, reversed), log);
}

// The field and every Pokemon's state (field by field: a Battler points into its request).
static bool so_same_field(const Battle *a, const Battle *b) {
    if (a->rng != b->rng || a->turn != b->turn || a->outcome != b->outcome || battle_weather(a) != battle_weather(b) ||
        battle_terrain(a) != battle_terrain(b)) return false;
    for (unsigned side = 0; side < 2; ++side) {
        if (a->sides[side].count != b->sides[side].count ||
            memcmp(a->sides[side].active, b->sides[side].active, sizeof a->sides[side].active)) return false;
        for (unsigned i = 0; i < a->sides[side].count; ++i) {
            const Battler *x = &a->sides[side].battlers[i], *y = &b->sides[side].battlers[i];
            if (x->hp != y->hp || x->status != y->status || x->fainted != y->fainted || memcmp(x->pp, y->pp, sizeof x->pp) ||
                memcmp(x->stat_stages, y->stat_stages, sizeof x->stat_stages)) return false;
        }
    }
    return true;
}

// The reference rule, written on its own: V25 the first is the lowest battler
// and each next one a fastest of the rest; V24 each one a fastest of the rest.
static bool so_follows(const SoOrder *o, const uint16_t *speeds, unsigned mask, bool v25) {
    unsigned rest = mask;
    for (unsigned i = 0; i < o->n; ++i) {
        const unsigned got = o->battler[i];
        if (!(rest & (1u << got))) return false;
        for (unsigned other = 0; other < 4; ++other) {
            if (!(rest & (1u << other))) continue;
            if (v25 && i == 0 ? other < got : speeds[other] > speeds[got]) return false;
        }
        rest &= ~(1u << got);
    }
    return rest == 0;
}

// All speeds from four values, all sets of switchers. Plain Pokemon: whatever
// the order, the turn must end the same (HP, field, random numbers drawn).
static void so_exhaustive(void) {
    static BattleRequest r;
    static Battle b24, b25;
    static EventLog l24, l25;
    unsigned compared = 0, differ = 0;
    for (unsigned format = BATTLE_FORMAT_SINGLE; format <= BATTLE_FORMAT_DOUBLE; ++format) {
        const unsigned battlers = format == BATTLE_FORMAT_SINGLE ? 2 : 4;
        for (unsigned code = 0; code < (battlers == 2 ? 16u : 256u); ++code)
            for (unsigned mask = 1; mask < (1u << battlers); ++mask) {
                uint16_t speeds[4] = {0};
                for (unsigned i = 0; i < battlers; ++i) speeds[i] = (uint16_t)(10 + 10 * (code >> (2 * i) & 3));
                so_request(&r, (uint8_t)format, SO_V24, speeds);
                so_turn(&r, code * 16 + mask, mask, code & 1, &b24, &l24);
                r.version = SO_V25;
                so_turn(&r, code * 16 + mask, mask, code & 1, &b25, &l25);
                const SoOrder o24 = so_withdrawals(&l24), o25 = so_withdrawals(&l25);
                const unsigned id = format * 100000 + code * 16 + mask;
                so_check(so_follows(&o24, speeds, mask, false), "V24 keeps the Speed order", SO_V24, id);
                so_check(so_follows(&o25, speeds, mask, true), "battler order first, then Speed", SO_V25, id);
                so_check(so_same_field(&b24, &b25),
                         "plain Pokemon: the same field and random numbers", SO_V25, id);
                differ += memcmp(&o24, &o25, sizeof o24) != 0;
                ++compared;
            }
    }
    printf("switch order: %u turns compared, %u ordered differently from V24\n", compared, differ);
    so_check(compared == 16 * 3 + 256 * 15, "every turn ran", SO_V25, compared);
}

// The measured cases of the Expansion reference, by name.
static void so_measured(void) {
    static const struct { uint16_t speeds[4]; uint8_t mask, n, order[4]; } cases[] = {
        {{10, 20, 30, 40}, 15, 4, {0, 3, 2, 1}}, {{40, 30, 20, 10}, 15, 4, {0, 1, 2, 3}},
        {{10, 30, 40, 20}, 15, 4, {0, 2, 1, 3}}, {{10, 20, 30, 40}, 14, 3, {1, 3, 2}},
        {{10, 20, 30, 40}, 7, 3, {0, 2, 1}},     {{10, 20, 30, 40}, 3, 2, {0, 1}},
        {{10, 20, 30, 40}, 5, 2, {0, 2}},        {{10, 20, 30, 40}, 6, 2, {1, 2}},
        {{10, 20, 30, 40}, 10, 2, {1, 3}},       {{10, 20, 30, 40}, 12, 2, {2, 3}},
        {{40, 30, 20, 10}, 9, 2, {0, 3}},        {{10, 20, 30, 40}, 4, 1, {2}},
    };
    static const uint8_t weathers[4] = {BWEATHER_RAIN, BWEATHER_SUN, BWEATHER_SANDSTORM, BWEATHER_SNOW};
    static BattleRequest r;
    static Battle b;
    static EventLog log;
    for (unsigned i = 0; i < sizeof cases / sizeof *cases; ++i) {
        so_request(&r, BATTLE_FORMAT_DOUBLE, SO_V25, cases[i].speeds);
        give(&r.player[2], W_DRIZZLE);
        give(&r.opponent[2], W_DROUGHT);
        give(&r.player[3], W_SAND_STREAM);
        give(&r.opponent[3], W_SNOW_WARNING);
        so_turn(&r, 1, cases[i].mask, false, &b, &log);
        const SoOrder o = so_withdrawals(&log);
        so_check(so_is(&o, cases[i].n, cases[i].order[0], cases[i].order[1], cases[i].order[2], cases[i].order[3]),
                 "the measured order", SO_V25, i);
        so_check(battle_weather(&b) == weathers[cases[i].order[cases[i].n - 1]], "the last entrant's weather stays",
                 SO_V25, i);
    }
}

// Ties: the first switch is never drawn, the later ones are, evenly.
static void so_ties(void) {
    static BattleRequest r;
    static Battle b;
    static EventLog log;
    const uint16_t tied[4] = {10, 20, 5, 20}, all[4] = {20, 20, 20, 20};
    unsigned third_first = 0, moved = 0;
    so_request(&r, BATTLE_FORMAT_DOUBLE, SO_V25, tied);
    for (uint32_t seed = 1; seed <= 2000; ++seed) {
        so_turn(&r, seed * 7919u, 11, false, &b, &log);
        const SoOrder o = so_withdrawals(&log);
        moved += o.battler[0] != 0;
        third_first += o.battler[1] == 3;
    }
    so_check(moved == 0, "a later tie does not move the first switch", SO_V25, moved);
    so_check(third_first > 880 && third_first < 1120, "tied later switches come evenly", SO_V25, third_first);
    so_request(&r, BATTLE_FORMAT_DOUBLE, SO_V25, all);
    moved = 0;
    for (uint32_t seed = 1; seed <= 500; ++seed) {
        so_turn(&r, seed * 7919u, 6, false, &b, &log);
        const SoOrder o = so_withdrawals(&log);
        moved += !so_is(&o, 2, 1, 2, 0, 0);
    }
    so_check(moved == 0, "two tied switches: battler order, no draw", SO_V25, moved);
}

// The later switches' Speed is read after the switch before.
static void so_speed_changes(void) {
    static BattleRequest r;
    static Battle b;
    static EventLog log;
    SoOrder o;
    const uint16_t speeds[4] = {10, 20, 5, 30};
    for (unsigned rain = 0; rain < 2; ++rain) {
        so_request(&r, BATTLE_FORMAT_DOUBLE, SO_V25, speeds);
        give(&r.opponent[0], W_SWIFT_SWIM);
        if (rain) give(&r.player[2], W_DRIZZLE);
        so_turn(&r, 1, 11, false, &b, &log);
        o = so_withdrawals(&log);
        so_check(rain ? so_is(&o, 3, 0, 1, 3, 0) : so_is(&o, 3, 0, 3, 1, 0), "Swift Swim after a switched-in Drizzle",
                 SO_V25, rain);
    }
    // Choice Scarf (20 -> 30) and paralysis (40 -> 20) against 25.
    for (unsigned k = 0; k < 4; ++k) {
        const uint16_t with[4] = {10, k < 2 ? 20 : 40, 5, 25};
        so_request(&r, BATTLE_FORMAT_DOUBLE, SO_V25, with);
        if (k == 1) {
            BattleItem scarf = {.cls = BICLASS_RECORDS, .count = 2, .source = 444};
            scarf.records[0] = (BattleItemRecord){.kind = BITEM_MODIFIER, .mod = modr(ST(BMOD_SPEED, 0), 150, 0, 0, 0, 0)};
            scarf.records[1] = (BattleItemRecord){.kind = BITEM_MOVE_LIMIT, .arg0 = BIML_CHOICE_LOCK};
            hold(&r.opponent[0], scarf);
        }
        if (k == 3) r.opponent[0].record.status = BATTLE_CONDITION(BST_PARALYSIS, 0);
        so_turn(&r, 1, 11, false, &b, &log);
        o = so_withdrawals(&log);
        so_check(k == 1 || k == 2 ? so_is(&o, 3, 0, 1, 3, 0) : so_is(&o, 3, 0, 3, 1, 0), "Choice Scarf and paralysis",
                 SO_V25, k);
    }
    // Rules that do not re-read the Speed during a turn (before Gen 8): battler order throughout.
    const uint16_t rising[4] = {10, 20, 30, 40};
    so_request(&r, BATTLE_FORMAT_DOUBLE, SO_V25, rising);
    r.conditions.flags &= (uint8_t)~BCR_DYNAMIC_SPEED;
    so_turn(&r, 1, 15, false, &b, &log);
    o = so_withdrawals(&log);
    so_check(so_is(&o, 4, 0, 1, 2, 3), "without BCR_DYNAMIC_SPEED: battler order", SO_V25, 0);
}

// The field and the stages the order leaves behind, V24 (kept) and V25 (Expansion's).
static void so_entry_abilities(void) {
    static BattleRequest r;
    static Battle b;
    static EventLog log;
    static const uint16_t player_speeds[] = {100, 50, 1};
    for (unsigned k = 0; k < 3; ++k)
        for (unsigned v = SO_V24; v <= SO_V25; ++v) {
            const uint16_t speeds[4] = {player_speeds[k], 50};
            const bool foe_last = v == SO_V25 || k == 0;  // V24: the slower one's stays
            if (v == SO_V24 && k == 1) continue;          // a drawn tie
            so_request(&r, BATTLE_FORMAT_SINGLE, (uint8_t)v, speeds);
            give(&r.player[1], W_DRIZZLE);
            give(&r.opponent[1], W_DROUGHT);
            so_turn(&r, 5, 3, false, &b, &log);
            so_check(battle_weather(&b) == (foe_last ? BWEATHER_SUN : BWEATHER_RAIN), "Single: two weathers", v, k);
            give(&r.player[1], T_ELECTRIC_SURGE);
            give(&r.opponent[1], T_PSYCHIC_SURGE);
            so_turn(&r, 5, 3, false, &b, &log);
            so_check(battle_terrain(&b) == (foe_last ? BTERRAIN_PSYCHIC : BTERRAIN_ELECTRIC), "Single: two terrains", v, k);
            give(&r.player[1], INTIMIDATE);
            give(&r.opponent[1], INTIMIDATE);
            so_turn(&r, 5, 3, false, &b, &log);
            so_check(at_pos(&b, 0, 0)->stat_stages[BSTAT_ATK] == (foe_last ? -1 : 0) &&
                     at_pos(&b, 1, 0)->stat_stages[BSTAT_ATK] == (foe_last ? 0 : -1), "Single: two Intimidates", v, k);
        }
    for (unsigned v = SO_V24; v <= SO_V25; ++v) {
        // Double, four Intimidates: 0, 3, 2, 1 at V25; 3, 2, 1, 0 at V24.
        const uint16_t speeds[4] = {10, 20, 30, 40};
        static const int8_t want[2][4] = {{0, -1, -1, -2}, {-2, 0, -1, -1}};
        so_request(&r, BATTLE_FORMAT_DOUBLE, (uint8_t)v, speeds);
        for (unsigned i = 2; i < 4; ++i) {
            give(&r.player[i], INTIMIDATE_ADJ);
            give(&r.opponent[i], INTIMIDATE_ADJ);
        }
        so_turn(&r, 5, 15, false, &b, &log);
        for (unsigned battler = 0; battler < 4; ++battler)
            so_check(at_pos(&b, battler & 1, (uint8_t)(battler / 2))->stat_stages[BSTAT_ATK] == want[v == SO_V25][battler],
                     "Double: four Intimidates", v, battler);
        // The player's two alone (all the companion can run today: its AI never chooses a switch).
        const uint16_t slow_left[4] = {10, 20, 40, 30};
        so_request(&r, BATTLE_FORMAT_DOUBLE, (uint8_t)v, slow_left);
        give(&r.player[2], W_DRIZZLE);
        give(&r.player[3], W_DROUGHT);
        so_turn(&r, 5, 5, false, &b, &log);
        so_check(battle_weather(&b) == (v == SO_V25 ? BWEATHER_SUN : BWEATHER_RAIN), "Double: the player's two weathers", v, 0);
    }
}

static bool so_same_logs(const EventLog *a, const EventLog *b) {
    return a->count == b->count && !memcmp(a->events, b->events, a->count * sizeof(BattleEvent));
}

// What must not change: whatever is not two or more chosen switches of a
// Single or Double. The same battle at V24 and V25, event by event.
typedef enum { SO_ONE_SIDED, SO_PIVOT, SO_ROAR, SO_REPLACEMENTS, SO_CASES } SoCase;

static void so_unchanged_case(SoCase which, unsigned format, unsigned faster) {
    static BattleRequest r;
    static Battle b[2];
    static EventLog log[2][3];
    const uint16_t slow[4] = {10, 20, 15, 25}, fast[4] = {40, 20, 35, 25};
    const BattleAbility drizzle = W_DRIZZLE, drought = W_DROUGHT;
    unsigned entries[2] = {0};
    for (unsigned v = 0; v < 2; ++v) {
        so_request(&r, (uint8_t)format, (uint8_t)(SO_V24 + v), faster ? fast : slow);
        const unsigned active = r.active_per_side;
        for (unsigned i = 0; i < active; ++i) {
            give(&r.player[active + i], drizzle);
            give(&r.opponent[active + i], drought);
        }
        BattleMove m = damaging(which == SO_PIVOT ? 70 : 0, R_NORMAL, 100);
        if (which == SO_PIVOT) {
            push(&m, fx(BEFF_PIVOT, BWHO_TARGET, 0, 0, 0, 0));
            set_move(&r.player[0], 0, 369, m, 20);
        }
        if (which == SO_ROAR) {
            m = status_move(BTARGET_SINGLE, 0);
            m.priority = -6;
            push(&m, fx(BEFF_FORCE_OUT, BWHO_TARGET, 0, 0, 0, 0));
            set_move(&r.player[0], 0, 46, m, 20);
        }
        if (which == SO_REPLACEMENTS)
            for (unsigned i = 0; i < active; ++i) {
                BattleEntry *leads[2] = {&r.player[i], &r.opponent[i]};
                for (unsigned k = 0; k < 2; ++k) {
                    leads[k]->record.hp = 1;
                    leads[k]->record.status = BATTLE_CONDITION(BST_POISON, 0);
                    leads[k]->mon.types[0] = leads[k]->mon.types[1] = R_GHOST;
                }
            }
        for (unsigned k = 0; k < 3; ++k) log[v][k].count = 0;
        if (!so_start(&b[v], &r, 77, &log[v][0])) return;
        // One chosen switch (the foe's left) beside the moves, or none.
        Action actions[4];
        const unsigned mask = which == SO_REPLACEMENTS ? 0 : 2;
        battle_run_turn(&b[v], actions, so_actions(actions, active * 2, mask, false), &log[v][1]);
        entries[v] += event_count(&log[v][1], EV_SEND_OUT) + event_count(&log[v][1], EV_DRAG_OUT);
        Position p;
        if (battle_pending_pivot(&b[v], &p)) {
            battle_resume_pivot(&b[v], (uint8_t)active, &log[v][2]);
            entries[v] += event_count(&log[v][2], EV_SEND_OUT);
        }
        while (battle_pending_replacement(&b[v], &p)) {
            const uint8_t reserves = battle_replacement_mask(&b[v], p);
            uint8_t pick = 0;
            while (!(reserves & (1u << pick))) ++pick;
            battle_replace(&b[v], p, pick, &log[v][2]);
            ++entries[v];
        }
    }
    const unsigned id = which * 100 + format * 10 + faster;
    const unsigned least = which == SO_ONE_SIDED ? 1 : which == SO_REPLACEMENTS ? (format == BATTLE_FORMAT_SINGLE ? 2 : 4) : 2;
    so_check(entries[0] >= least, "the case ran its entries", SO_V24, id);
    bool same = so_same_field(&b[0], &b[1]);
    for (unsigned k = 0; k < 3; ++k) same = same && so_same_logs(&log[0][k], &log[1][k]);
    so_check(same, "one-sided switch, pivot, drag-out or replacements: as V24", SO_V25, id);
}

// Random battles: at most one chosen switch a turn (every format), and any
// number of them in Triple and Rotation: V25 is V24 to the last event.
// Single and Double with several must differ somewhere (or nothing was tested).
static void so_random(void) {
    static BattleRequest requests[2];  // one each: a Battle keeps its request
    static Battle b[2];
    static EventLog log[2];
    unsigned same[5] = {0}, differ[5] = {0}, several[5] = {0}, single_switches = 0;
    for (unsigned format = BATTLE_FORMAT_SINGLE; format <= BATTLE_FORMAT_ROTATION; ++format)
        for (unsigned many = 0; many < 2; ++many)
            for (uint32_t seed = 1; seed <= 120; ++seed) {
                uint16_t speeds[6];
                uint32_t rng = seed * 2654435761u + format * 97 + many;
#define SO_RND(n) ((rng = rng * 1664525u + 1013904223u, rng >> 16) % (n))
                for (unsigned i = 0; i < 6; ++i) speeds[i] = (uint16_t)(20 + 7 * SO_RND(8));
                for (unsigned v = 0; v < 2; ++v) {
                    BattleRequest *r = &requests[v];
                    so_request(r, (uint8_t)format, (uint8_t)(SO_V24 + v), speeds);
                    const BattleAbility abilities[] = {W_DRIZZLE, W_DROUGHT, INTIMIDATE_ADJ, T_ELECTRIC_SURGE, T_PSYCHIC_SURGE};
                    for (unsigned i = 0; i < 2u * r->active_per_side; ++i) {
                        give(&r->player[i], abilities[(seed + i) % 5]);
                        give(&r->opponent[i], abilities[(seed + 2 * i + 1) % 5]);
                    }
                    if (!so_start(&b[v], r, seed, &log[v])) return;
                }
                bool equal = so_same_logs(&log[0], &log[1]), had_several = false;
                for (unsigned turn = 0; turn < 12 && equal && b[0].outcome == OUTCOME_NONE; ++turn) {
                    Position p;
                    while (equal && battle_pending_replacement(&b[0], &p)) {
                        const uint8_t reserves = battle_replacement_mask(&b[0], p);
                        uint8_t pick = 0;
                        while (!(reserves & (1u << pick))) ++pick;
                        for (unsigned v = 0; v < 2; ++v) battle_replace(&b[v], p, pick, &log[v]);
                        equal = so_same_logs(&log[0], &log[1]);
                    }
                    if (!equal || b[0].outcome != OUTCOME_NONE) break;
                    Action actions[BC_MAX_ACTIONS];
                    unsigned n = 0, switches = 0;
                    uint8_t taken[2] = {0};
                    for (uint8_t side = 0; side < 2; ++side) {
                        Position actors[BC_MAX_ACTIVE];
                        const unsigned count = battle_collect_actors(&b[0], side, actors);
                        for (unsigned i = 0; i < count; ++i) {
                            const uint8_t reserves = battle_switch_mask(&b[0], actors[i]) & (uint8_t)~taken[side];
                            if (reserves && (many || !switches) && SO_RND(2)) {
                                uint8_t pick = 0;
                                while (!(reserves & (1u << pick))) ++pick;
                                taken[side] |= (uint8_t)(1u << pick);
                                actions[n++] = (Action){.kind = ACT_SWITCH, .user = actors[i], .reserve = pick};
                                ++switches;
                            } else {
                                Action a;
                                static Battle scratch;  // draws nothing from the battles
                                scratch = b[0];
                                battle_choose_at(&scratch, actors[i], &a);
                                actions[n++] = a;
                            }
                        }
                    }
                    had_several |= switches > 1;
                    single_switches += switches == 1;
                    for (unsigned v = 0; v < 2; ++v) battle_run_turn(&b[v], actions, n, &log[v]);
                    equal = so_same_logs(&log[0], &log[1]) && so_same_field(&b[0], &b[1]);
                }
#undef SO_RND
                if (!many || format >= BATTLE_FORMAT_TRIPLE)
                    so_check(equal, many ? "Triple and Rotation: as V24" : "one switch a turn: as V24", SO_V25,
                             format * 1000 + seed);
                if (many) {
                    several[format] += had_several;
                    if (equal) ++same[format];
                    else ++differ[format];
                }
            }
    printf("switch order: random battles with several switches a turn, equal/different from V24: Single %u/%u, Double %u/%u, "
           "Triple %u/%u, Rotation %u/%u; %u turns with one switch\n", same[1], differ[1], same[2], differ[2], same[3],
           differ[3], same[4], differ[4], single_switches);
    so_check(several[1] > 50 && several[2] > 50 && several[3] > 50 && several[4] > 50 && single_switches > 200,
             "the random battles hold switches", SO_V25, 0);
    so_check(differ[1] > 20 && differ[2] > 20, "Single and Double differ from V24 somewhere", SO_V25, 0);
}

static int test_v25_switch_order(void) {
    so_checks = so_failures = 0;
    so_exhaustive();
    so_measured();
    so_ties();
    so_speed_changes();
    so_entry_abilities();
    for (unsigned which = 0; which < SO_CASES; ++which)
        for (unsigned format = BATTLE_FORMAT_SINGLE; format <= BATTLE_FORMAT_DOUBLE; ++format)
            for (unsigned faster = 0; faster < 2; ++faster) so_unchanged_case((SoCase)which, format, faster);
    so_random();
    for (unsigned i = 0; i < 32 && so_failed[i].what; ++i)
        printf("FAIL switch order V%u: %s (%u times, first case %u)\n", so_failed[i].version, so_failed[i].what,
               so_failed[i].count, so_failed[i].first);
    printf("switch order (V25): %u checks, %u failed\n", so_checks, so_failures);
    return so_failures ? 1 : 0;
}
