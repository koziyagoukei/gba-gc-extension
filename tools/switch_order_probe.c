// M4-B1f base audit (docs/b1f-e8-design.md 3): the order in which the GC
// core runs two switches of one turn, the entry abilities that follow, and
// the weather left, for the same-turn switch mismatch with Expansion
// (test/battle/gc_switch_order_reference.c on the Frontier side). It changes
// nothing in the core: it builds the requests with battle_test.c's helpers.
//   tools/switch-order-probe.sh
#define main battle_test_main
#include "../gamecube/battle/battle_test.c"
#undef main

static const char *kind_name(EventKind k) {
    switch (k) {
    case EV_WITHDRAW: return "WITHDRAW";
    case EV_SEND_OUT: return "SEND_OUT";
    case EV_ABILITY: return "ABILITY";
    case EV_WEATHER_START: return "WEATHER_START";
    case EV_STAGE: return "STAGE";
    case EV_MOVE_USED: return "MOVE";
    case EV_DAMAGE: return "DAMAGE";
    case EV_FAINT: return "FAINT";
    default: return NULL;
    }
}

static void dump(const char *what, const EventLog *log) {
    printf("  %s:", what);
    for (unsigned i = 0; i < log->count; ++i) {
        const char *n = kind_name(log->events[i].kind);
        if (!n) continue;
        // The ability event names its source ability (the side field of a
        // switch event is not the side), so the order is read from the ids.
        if (log->events[i].kind == EV_ABILITY) printf(" %s(ability=%u)", n, log->events[i].ability);
        else { if (log->events[i].kind == EV_WEATHER_START) printf(" %s(kind=%u,src=%u.%u)", n, log->events[i].condition, log->events[i].user.side, log->events[i].user.slot); else if (log->events[i].kind == EV_STAGE) printf(" %s(target=%u.%u)", n, log->events[i].target.side, log->events[i].target.slot); else if (log->events[i].kind == EV_SEND_OUT) printf(" %s(battler=%u)", n, log->events[i].battler); else printf(" %s", n); }
    }
    printf("\n");
}

static const char *weather_name(Battle *b) {
    switch (battle_weather(b)) {
    case BWEATHER_RAIN: return "rain";
    case BWEATHER_SUN: return "sun";
    case BWEATHER_NONE: return "none";
    default: return "other";
    }
}

// Both leads plain; each side's reserve sets a weather on entry (player
// Drizzle, foe Drought) or Intimidates. Speeds: the leads' and the reserves'.
static void voluntary(uint16_t version, unsigned ps, unsigned os, uint32_t seed, int intimidate) {
    static BattleRequest r;
    static Battle b;
    static EventLog log;
    make_weather(&r, BATTLE_FORMAT_SINGLE);
    r.version = version;
    add_reserve(&r, 0);
    add_reserve(&r, 1);
    r.player[0].record.speed = r.player[1].record.speed = ps;
    r.opponent[0].record.speed = r.opponent[1].record.speed = os;
    give(&r.player[1], intimidate ? INTIMIDATE : W_DRIZZLE);
    give(&r.opponent[1], intimidate ? INTIMIDATE : W_DROUGHT);
    const int init = battle_init(&b, &r, seed);
    if (init != BI_OK) {
        printf("voluntary v=%u init=%d (%s)\n", version, init, battle_init_error_name(init));
        return;
    }
    battle_begin(&b, &log);
    const Action ps_ = {.kind = ACT_SWITCH, .user = {0, 0}, .reserve = 1};
    const Action os_ = {.kind = ACT_SWITCH, .user = {1, 0}, .reserve = 1};
    run1(&b, ps_, os_, &log);
    printf("voluntary v=%u %s player=%u foe=%u seed=%u weather=%s\n", version, intimidate ? "intimidate" : "weather",
           ps, os, seed, weather_name(&b));
    dump("turn", &log);
}

// Both leads faint in one turn: both at 1 HP and poisoned, Ghost-type, their
// Normal moves have no effect; the poison KOs both at the end of the turn and
// both reserves enter as replacements.
static void forced(uint16_t version, unsigned ps, unsigned os, uint32_t seed) {
    static BattleRequest r;
    static Battle b;
    static EventLog log;
    make_weather(&r, BATTLE_FORMAT_SINGLE);
    r.version = version;
    add_reserve(&r, 0);
    add_reserve(&r, 1);
    r.player[0].record.speed = r.player[1].record.speed = ps;
    r.opponent[0].record.speed = r.opponent[1].record.speed = os;
    r.player[0].record.hp = r.opponent[0].record.hp = 1;
    r.player[0].record.status = r.opponent[0].record.status = BATTLE_CONDITION(BST_POISON, 0);
    BattleEntry *leads[2] = {&r.player[0], &r.opponent[0]};
    for (unsigned k = 0; k < 2; ++k) {
        leads[k]->mon.types[0] = leads[k]->mon.types[1] = R_GHOST;
        for (unsigned m = 0; m < 4; ++m) leads[k]->mon.moves[m].type = R_NORMAL;
    }
    give(&r.player[1], W_DRIZZLE);
    give(&r.opponent[1], W_DROUGHT);
    const int init = battle_init(&b, &r, seed);
    if (init != BI_OK) {
        printf("forced v=%u init=%d\n", version, init);
        return;
    }
    printf("forced v=%u player=%u foe=%u seed=%u\n", version, ps, os, seed);
    battle_begin(&b, &log);
    run1(&b, move(0, 0, 0), move(1, 0, 0), &log);
    dump("faint turn", &log);
    Position p;
    unsigned guard = 0;
    while (battle_pending_replacement(&b, &p) && guard++ < 4) {
        assert(battle_replace(&b, p, 1, &log));
        dump(p.side ? "replace foe" : "replace player", &log);
    }
    printf("  final weather=%s\n", weather_name(&b));
}

int main(void) {
    const uint16_t versions[] = {BATTLE_REQUEST_VERSION_WEATHER, BATTLE_REQUEST_VERSION_ACTION_LIMITS, BATTLE_REQUEST_VERSION_SWITCH_ORDER};
    for (unsigned v = 0; v < sizeof versions / sizeof *versions; ++v) {
        voluntary(versions[v], 100, 50, 1, 0);
        voluntary(versions[v], 1, 50, 1, 0);
        for (uint32_t seed = 1; seed <= 4; ++seed) voluntary(versions[v], 50, 50, seed, 0);
        voluntary(versions[v], 1, 50, 1, 1);
        forced(versions[v], 100, 50, 1);
        forced(versions[v], 1, 50, 1);
        for (uint32_t seed = 1; seed <= 2; ++seed) forced(versions[v], 50, 50, seed);
    }
    return 0;
}
