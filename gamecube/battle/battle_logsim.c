// Writes a synthetic Dolphin log of fixed-seed battles, in the companion's
// own line formats (gamecube/companion/host.c, battle_view.c), for the
// verification self-tests (tools/audit-selftest.sh, M4-B1d-0a).
//
// It is a test fixture, not a battle: the requests are battle_trace's corpus
// (same builder, same seeds), the player's commands come from the core's own
// chooser, and the event / state lines are what the core logs. The point is
// a log whose battles replay, so that the self-tests can damage it (drop a
// battle, duplicate one, cut it short, change a line, change a request byte)
// and check that battle-replay and tools/dolphin_verify.py refuse it.
//
//   build/battle-logsim VERSION FEATURE|- FORMAT:SEED [FORMAT:SEED...]
//   build/battle-logsim 23 hitstat 0:3 1:4 > sim.log
// A seed written FORMAT:SEED:refuse (one with an unsupported ability) makes
// a battle the core refuses at the start (BI_UNSUPPORTED_ABILITY): the log
// then holds its request and CORE line, and no event, like the companion's.

#define BATTLE_TRACE_NO_MAIN
#include "battle_trace.c"

#include "wire.h"

#include <stdarg.h>

static unsigned clock_ms, activations;

static void report(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void report(const char *fmt, ...) {
    va_list ap;
    clock_ms += 3;
    printf("%02u:%02u:%03u Core/HW/EXI_DeviceIPL.cpp:250 N[OSREPORT]: ", clock_ms / 60000 % 60,
           clock_ms / 1000 % 60, clock_ms % 1000);
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
}

static const BattleRequest *current;

static void log_turn(const Battle *b, const EventLog *log, unsigned turn) {
    if (feature) activations += feature_events(b, current, log);
    for (unsigned i = 0; i < log->count; ++i) {
        const BattleEvent *e = &log->events[i];
        report("PH3 EVENT turn=%u kind=%u user=%u target=%u move=%u amount=%u hp_after=%u eff=%u outcome=%u pos=%u:%u "
               "rotation=%u battler=%u condition=%u stat=%u stage=%d ability=%u\n",
               turn, e->kind, e->user.side, e->target.side, e->move_id, e->amount, e->hp_after, e->effectiveness,
               e->outcome, e->user.slot, e->target.slot, e->rotation, e->battler, e->condition, e->stat, e->stage,
               e->ability);
    }
    for (uint8_t side = 0; side < 2; ++side)
        for (uint8_t i = 0; i < b->sides[side].count; ++i) {
            const Battler *x = &b->sides[side].battlers[i];
            int pos = -1;
            for (uint8_t s = 0; s < b->sides[side].active_count; ++s)
                if (b->sides[side].active[s] == i) pos = s;
            report("PH8 STATE turn=%u side=%u entry=%u pos=%d hp=%u/%u status=%04x stages=%d,%d,%d,%d,%d,%d,%d"
                   " sub=%u conf=%u state=%u%s\n", turn, side, i, pos, x->hp, x->max_hp, (unsigned)x->status,
                   x->stat_stages[0], x->stat_stages[1], x->stat_stages[2], x->stat_stages[3], x->stat_stages[4],
                   x->stat_stages[5], x->stat_stages[6], x->vol.substitute_hp, x->vol.confusion, x->vol.ability_state,
                   x->fainted ? " fainted" : "");
        }
    // V24: the action limits line, as battle_view.c play_turn logs it (M4-B1d-c).
    if (battle_limits_enabled(b))
        for (uint8_t side = 0; side < 2; ++side)
            for (uint8_t s = 0; s < b->sides[side].active_count; ++s) {
                const Battler *x = battle_at(b, (Position){side, s});
                if (!x) continue;
                const BattleMoveChoice c = battle_move_choice(b, x);
                report("PH8 LIMITS turn=%u side=%u pos=%u entry=%u legal=%x struggle=%u limits=%02x,%02x,%02x,%02x"
                       " pp=%u,%u,%u,%u last=%u choice=%u taunt=%u encore=%u/%u disable=%u/%u torment=%u\n", turn, side,
                       s, b->sides[side].active[s], c.legal, c.struggle, c.limits[0], c.limits[1], c.limits[2],
                       c.limits[3], x->pp[0], x->pp[1], x->pp[2], x->pp[3], x->vol.last_move, x->vol.choice_move,
                       x->vol.taunt_turns, x->vol.encore_move, x->vol.encore_turns, x->vol.disable_move,
                       x->vol.disable_turns, x->vol.torment);
            }
}

static int simulate(uint8_t version, uint8_t format, uint32_t seed, bool refuse) {
    static BattleRequest r, decoded;
    static uint8_t data[8192];
    static Battle b;
    static EventLog log;
    build(&r, format, seed, version);
    r.rules |= RULE_FIXED_SEED;
    r.battle_id = 0x4C414200u | (seed & 0xff);  // "LAB" + number, as the Lab fixtures
    if (refuse) {  // an ability class the core does not simulate
        r.rules &= ~RULE_IGNORE_ABILITIES;
        r.rules |= RULE_STRICT_ABILITIES;
        r.player[0].mon.ability = (BattleAbility){.cls = BACLASS_UNSUPPORTED, .source = r.player[0].record.ability};
    }
    const uint32_t n = battle_request_encode(&r, data, sizeof data);
    if (!n || !battle_request_decode(data, n, &decoded)) {
        fprintf(stderr, "f=%u s=%u: codec failed\n", format, seed);
        return 1;
    }
    const uint32_t crc = ~wire_crc(UINT32_MAX, data, n);
    report("PH3 MODE id=1 v1 app=%04x v%u request=%u crc=%08x nonce=%08x\n", 0x4243u, version, n, crc, seed * 7919u);
    report("PH3 REQUEST format=%u rules=%04x trainer=%u class=%u env=%u policy=%u types=%u battle=%08x bytes=%u wire=%u "
           "us=%u\n", decoded.format, decoded.rules, decoded.trainer_id, decoded.trainer_class, decoded.environment,
           decoded.result_policy, decoded.type_count, decoded.battle_id, n, n, 1000u);
    for (unsigned at = 0; at < n; at += 32) {
        char hex[65];
        unsigned k = 0;
        for (unsigned i = at; i < n && i < at + 32; ++i, k += 2) snprintf(hex + k, sizeof hex - k, "%02x", data[i]);
        hex[k] = 0;
        report("PH9 REQ %04x %s\n", at, hex);
    }
    current = &decoded;
    const uint32_t battle_seed = decoded.battle_id;
    const int init = battle_init(&b, &decoded, battle_seed);
    report("PH3 CORE init=%d (%s) seed=%08x\n", init, battle_init_error_name(init), battle_seed);
    if (init != BI_OK) {
        report("BATTLE END outcome=unsupported\n");
        return 0;
    }
    log.count = 0;
    battle_begin(&b, &log);
    if (log.count) log_turn(&b, &log, 0);
    unsigned guard = 0;
    while (b.outcome == OUTCOME_NONE && ++guard < 400) {
        Position pos;
        const bool pivot = battle_pending_pivot(&b, &pos);
        if (pivot || battle_pending_replacement(&b, &pos)) {
            log.count = 0;
            if (pos.side == 1) {
                for (uint8_t i = 0; i < BATTLE_MAX_PER_SIDE; ++i)
                    if (battle_replace(&b, pos, i, &log)) break;
                log_turn(&b, &log, b.turn);
                continue;
            }
            const unsigned turn = b.turn + pivot;
            const uint8_t mask = battle_replacement_mask(&b, pos);
            uint8_t pick = 0;
            while (pick < 8 && !(mask & (1u << pick))) ++pick;
            report("ROSTER PLAYER %s pos=%u roster=%u turn=%u\n", pivot ? "PIVOT" : "SEND OUT", pos.slot, pick, turn);
            if (!(pivot ? battle_resume_pivot(&b, pick, &log) : battle_replace(&b, pos, pick, &log))) return 1;
            log_turn(&b, &log, turn);
            continue;
        }
        const unsigned turn = b.turn + 1u;
        Position actors[BC_MAX_ACTIVE];
        Action actions[BC_MAX_ACTIONS];
        unsigned k = 0, n_actors = battle_collect_actors(&b, 0, actors);
        for (unsigned i = 0; i < n_actors; ++i) {
            static Battle scratch;  // the player's pick must not draw from the battle's RNG
            Action forced, a;
            if (battle_forced_action(&b, actors[i], &forced)) continue;
            scratch = b;
            battle_choose_at(&scratch, actors[i], &a);
            const unsigned target = a.kind == ACT_SWITCH ? a.reserve : a.target.pos.slot;
            report("MULTI ACTION turn=%u actor=%u kind=%u move_slot=%u target=%u rotation=%u\n", turn, actors[i].slot,
                   (unsigned)a.kind, a.move_slot, target, a.rotation);
            // As the replay rebuilds it from the logged fields.
            actions[k++] = (Action){.kind = a.kind, .user = {0, actors[i].slot}, .move_slot = a.move_slot,
                                    .target = {{1, (uint8_t)target}}, .rotation = a.rotation,
                                    .reserve = (uint8_t)target};
        }
        n_actors = battle_collect_actors(&b, 1, actors);
        for (unsigned i = 0; i < n_actors; ++i) battle_choose_at(&b, actors[i], &actions[k++]);
        log.count = 0;
        battle_run_turn(&b, actions, k, &log);
        log_turn(&b, &log, turn);
    }
    report("BATTLE END outcome=%u turns=%u\n", b.outcome, b.turn);
    return 0;
}

int main(int argc, char **argv) {
    if (argc < 4) {
        fprintf(stderr, "usage: battle-logsim VERSION FEATURE|- FORMAT:SEED[:refuse] ...\n");
        return 2;
    }
    (void)hash_events;  // battle_trace's hashes: not used here
    (void)hash_state;
    const uint8_t version = (uint8_t)atoi(argv[1]);
    feature = F_NONE;
    if (strcmp(argv[2], "-") != 0) {
        for (feature = 1; feature < F_COUNT && strcmp(features[feature].name, argv[2]) != 0; ++feature) {}
        if (feature == F_COUNT || version < features[feature].since) {
            fprintf(stderr, "feature %s unknown or newer than V%u\n", argv[2], version);
            return 2;
        }
    }
    for (int i = 3; i < argc; ++i) {
        unsigned format, seed;
        char tail[16] = "";
        if (sscanf(argv[i], "%u:%u:%15s", &format, &seed, tail) < 2 || format < BATTLE_FORMAT_SINGLE ||
            format > BATTLE_FORMAT_ROTATION) {
            fprintf(stderr, "bad battle %s\n", argv[i]);
            return 2;
        }
        if (simulate(version, (uint8_t)format, seed, strcmp(tail, "refuse") == 0)) return 1;
    }
    fprintf(stderr, "logsim: %d battles, feature activations %u\n", argc - 3, activations);
    return 0;
}
