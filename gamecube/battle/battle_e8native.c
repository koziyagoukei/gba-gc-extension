// M4-B1i GC Native check (docs/b1i-e8-first-half.md 7): runs, on this GC core
// built with BATTLE_DEVELOPMENT, the V26 requests the GBA exporter built
// (generation 4, strict) for the Frontier test test/battle/gc_e8_native.c. A
// test tool: no battle code changes. tools/e8-native-check.sh builds it.
//
//   build/battle-e8native MIN_CASES MIN_SET_REQUESTS < frontier-test-output.txt
//
// The input lines are described in gc_e8_native.c. What is checked:
// play   The plan's turns, with the commands the game accepted (each must pass
//        battle_validate_action), against the Expansion state after the last
//        of them: HP, major status, held item and PP of every Pokemon; and, of
//        every position, who stands there, its Attack and Defense stages, whom
//        its Leech Seed feeds, its pending Wish and its types. A plan of T
//        turns comes as T cases (1, 2, .. T turns), so every turn is compared.
//        Everything lands in an Expansion battle test, so the seed is the
//        first of 1..64 whose battle has no EV_MISS; nothing else in the plans
//        is random. The battle is then run again: same seed, same events and
//        same state.
// refuse The strict request must not start (battle_init != BI_OK), and every
//        such request must be refused for its moves.
// sets   Requests of newly strict Battle Frontier sets, played by the GC's own
//        AI with several seeds to the end (at most SET_TURNS turns), twice.
// Every HP event says the HP the Pokemon has (a shown HP bar that follows the
// events never differs from the battle), in the plans and the sets.
//
// Exit 1 on any mismatch, a case without its request or without its full set
// of state lines, a case or request twice, a turn count other than the plan's,
// fewer cases, plans' turns or set requests than asked, a request count other
// than announced, a move of the five without an effect in either half, or a
// test runner result line of a "GC E8 native" test that is not PASS.

#include "battle_core.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef BATTLE_DEVELOPMENT
#error "V26 is in development: build with -DBATTLE_DEVELOPMENT"
#endif

enum { MAX_REQUESTS = 512, MAX_BYTES = 8192, MAX_CASES = 1024, E7_SENT = 1 /* 0: no E7 element */, SET_SEEDS = 12, SET_TURNS = 200, SEEDS = 64 };

typedef struct {
    unsigned id, len, got, state, version;
    int built, exp;
    uint8_t bytes[MAX_BYTES];
} Request;
static Request requests[MAX_REQUESTS];
static unsigned request_count;

typedef struct { int seen, hp, status, item, pp[4]; } MonState;
typedef struct { int seen, slot, atk, def, seed, wish, type[2]; } PosState;
typedef struct {
    unsigned id, req, turns, end, want;
    int kind;  // 0 = only state lines so far, 1 = play, 2 = refuse
    char plan[128];
    MonState mon[2][BATTLE_MAX_PER_SIDE];
    PosState pos[4];
} Case;
static Case cases[MAX_CASES];
static unsigned case_count;

static Request *find(unsigned id, int create) {
    for (unsigned i = 0; i < request_count; ++i)
        if (requests[i].id == id) return &requests[i];
    if (!create || request_count == MAX_REQUESTS) return NULL;
    requests[request_count].id = id;
    return &requests[request_count++];
}
static Case *find_case(unsigned id) {
    for (unsigned i = 0; i < case_count; ++i)
        if (cases[i].id == id) return &cases[i];
    if (case_count == MAX_CASES) return NULL;
    cases[case_count].id = id;
    return &cases[case_count++];
}

static int number(const char *line, const char *key, int *out) {
    const char *p = strstr(line, key);
    if (!p) return 0;
    *out = (int)strtol(p + strlen(key), NULL, 10);
    return 1;
}
static int field(const char *line, const char *key, unsigned *out) {
    int v;
    if (!number(line, key, &v) || v < 0) return 0;
    *out = (unsigned)v;
    return 1;
}
static int hexval(int c) {
    return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

// ------------------------------------------------------------- the five moves

enum { ROOST, WISH, SPLIT, SAP, SEED, MOVES };
static const char *const names[MOVES] = {"roost", "wish", "pain_split", "strength_sap", "leech_seed"};
static const uint16_t move_ids[MOVES] = {355, 273, 220, 631, 73};
typedef struct { unsigned used[MOVES], acted[MOVES], hp_events; } Seen;
static Seen in_plans, in_sets;

static void count_events(const EventLog *log, Seen *seen) {
    for (unsigned i = 0; i < log->count; ++i) {
        const BattleEvent *e = &log->events[i];
        for (unsigned m = 0; m < MOVES; ++m) {
            if (e->move_id != move_ids[m]) continue;
            seen->used[m] += e->kind == EV_MOVE_USED;
            // Its effect: the heal of Roost, Wish and Strength Sap, a share, a seed's drain.
            seen->acted[m] += m == SPLIT ? e->kind == EV_HP_SHARE : m == SEED ? e->kind == EV_RESIDUAL
                                                                              : e->kind == EV_HEAL || e->kind == EV_DRAIN;
        }
    }
}

// ------------------------------------------------------------- the HP events

static int hp_event(const BattleEvent *e) {
    switch (e->kind) {
    case EV_DAMAGE: case EV_RECOIL: case EV_RESIDUAL: case EV_HEAL: case EV_DRAIN: case EV_CONFUSION_HIT:
    case EV_SUBSTITUTE: case EV_ABILITY_DAMAGE: case EV_WEATHER_DAMAGE: case EV_TERRAIN_HEAL: case EV_ITEM_HEAL:
    case EV_ITEM_DAMAGE: case EV_HP_SHARE: return 1;
    default: return 0;
    }
}

typedef struct { uint16_t hp[2][BATTLE_MAX_PER_SIDE]; uint8_t at[2][BC_MAX_ACTIVE]; } Shown;
static void shown_from(Shown *s, const Battle *b) {
    memset(s, 0, sizeof *s);
    for (unsigned side = 0; side < 2; ++side) {
        for (unsigned k = 0; k < b->sides[side].count; ++k) s->hp[side][k] = b->sides[side].battlers[k].hp;
        for (unsigned k = 0; k < BC_MAX_ACTIVE; ++k) s->at[side][k] = b->sides[side].active[k];
    }
}
// Follows the events alone, as the HP bars do, and compares with the battle.
static int shown_ok(Shown *s, const EventLog *log, const Battle *b, Seen *seen, unsigned id) {
    for (unsigned i = 0; i < log->count; ++i) {
        const BattleEvent *e = &log->events[i];
        if (e->kind == EV_SEND_OUT) {
            if (e->target.slot < BC_MAX_ACTIVE) s->at[e->target.side][e->target.slot] = e->battler;
            continue;
        }
        if (!hp_event(e) || e->target.slot >= BC_MAX_ACTIVE) continue;
        const uint8_t who = s->at[e->target.side][e->target.slot];
        if (who >= BATTLE_MAX_PER_SIDE) continue;
        ++seen->hp_events;
        if (e->kind == EV_HP_SHARE) {
            const int before = s->hp[e->target.side][who], change = (int)e->hp_after - before;
            if (change != e->stage * (int)e->amount || (change > 0) - (change < 0) != e->stage) {
                printf("E8N id=%u share event stage=%d amount=%u hp %d -> %u FAIL\n", id, e->stage, e->amount, before,
                       e->hp_after);
                return 0;
            }
        }
        s->hp[e->target.side][who] = e->hp_after;
    }
    for (unsigned side = 0; side < 2; ++side)
        for (unsigned k = 0; k < b->sides[side].count; ++k)
            if (s->hp[side][k] != b->sides[side].battlers[k].hp || s->hp[side][k] > b->sides[side].battlers[k].max_hp) {
                printf("E8N id=%u side=%u slot=%u the events end at %u HP, the battle at %u/%u FAIL\n", id, side, k,
                       s->hp[side][k], b->sides[side].battlers[k].hp, b->sides[side].battlers[k].max_hp);
                return 0;
            }
    return 1;
}

static uint32_t mix(uint32_t h, uint32_t v) {
    for (unsigned i = 0; i < 4; ++i) h = (h ^ (v >> (8 * i) & 0xff)) * 16777619u;
    return h;
}
static uint32_t hash_events(uint32_t h, const EventLog *log) {
    for (unsigned i = 0; i < log->count; ++i) {
        const BattleEvent *e = &log->events[i];
        h = mix(h, (uint32_t)e->kind | (uint32_t)e->move_id << 16);
        h = mix(h, (uint32_t)e->amount | (uint32_t)e->hp_after << 16);
        h = mix(h, (uint32_t)(e->user.side | e->user.slot << 4 | e->target.side << 8 | e->target.slot << 12) |
                       (uint32_t)e->condition << 16 | (uint32_t)(uint8_t)e->stage << 24);
    }
    return h;
}
static uint32_t hash_state(uint32_t h, const Battle *b) {
    for (unsigned side = 0; side < 2; ++side) {
        for (unsigned k = 0; k < b->sides[side].count; ++k) {
            const Battler *m = &b->sides[side].battlers[k];
            h = mix(h, m->hp | (uint32_t)m->types[0] << 16 | (uint32_t)m->types[1] << 24);
            h = mix(h, m->status);
            for (unsigned p = 0; p < 4; ++p) h = mix(h, m->pp[p]);
            for (unsigned p = 0; p < BSTAT_COUNT; ++p) h = mix(h, (uint8_t)m->stat_stages[p]);
        }
        for (unsigned k = 0; k < BC_MAX_ACTIVE; ++k)
            h = mix(h, b->sides[side].active[k] | (uint32_t)b->wish[side][k].turns << 8 | (uint32_t)b->wish[side][k].amount << 16);
    }
    return mix(mix(h, b->rng), b->outcome);
}

static BattleRequest decoded;
static Battle battle;
static EventLog log_;

static int load(unsigned id, const char *what) {
    const Request *r = find(id, 0);
    if (!r || !r->built || !r->len || r->got != r->len || !battle_request_decode(r->bytes, r->len, &decoded)) {
        printf("E8N id=%u FAIL no complete request (%s, built=%d len=%u got=%u)\n", id, what, r ? r->built : -1,
               r ? r->len : 0, r ? r->got : 0);
        return 0;
    }
    if (!(decoded.rules & RULE_STRICT_ABILITIES) || !(decoded.rules & RULE_STRICT_MOVES)) {
        printf("E8N id=%u FAIL request is not strict\n", id);
        return 0;
    }
    return 1;
}
static int started(unsigned id, uint32_t seed) {
    const int init = battle_init(&battle, &decoded, seed);
    if (init != BI_OK) printf("E8N id=%u FAIL strict battle_init=%d (%s)\n", id, init, battle_init_error_name(init));
    return init == BI_OK;
}

// ----------------------------------------------------------------- the plans

typedef struct { int ok, missed; uint32_t hash; } Play;
static unsigned plan_turns, compared;

static int plan_action(unsigned id, unsigned turn, unsigned b, unsigned act, Action *a) {
    memset(a, 0, sizeof *a);
    a->user = (Position){(uint8_t)(b & 1), (uint8_t)(b >> 1)};
    if (act & 0x80) {
        a->kind = ACT_SWITCH;
        a->reserve = act & 0xf;
    } else {
        a->kind = ACT_MOVE;
        a->move_slot = act & 0xf;
        const unsigned t = act >> 4 ? (act >> 4) - 1 : (b ^ 1u) & 1u;
        a->target.pos = (Position){(uint8_t)(t & 1), (uint8_t)(t >> 1)};
        // No target named: the foe, or the user's own side.
        for (unsigned k = 0; !(act >> 4) && !battle_validate_action(&battle, a) && k < 4; ++k)
            a->target.pos = (Position){(uint8_t)((k ^ b ^ 1u) & 1), (uint8_t)(k >> 1)};
    }
    if (battle_validate_action(&battle, a)) return 1;
    printf("E8N id=%u turn=%u battler=%u act=%02x FAIL the GC command check refused it (the game accepted it)\n", id, turn, b,
           act);
    return 0;
}

// The log just written: the HP it shows, the five moves in it, the hash; whether a move missed.
static int follow(const Case *c, Shown *shown, Seen *seen, Play *r) {
    int missed = 0;
    for (unsigned i = 0; i < log_.count; ++i) missed |= log_.events[i].kind == EV_MISS;
    r->ok &= shown_ok(shown, &log_, &battle, seen, c->id);
    count_events(&log_, seen);
    r->hash = hash_events(r->hash, &log_);
    return missed;
}

static Play play(const Case *c, uint32_t seed, int quiet) {
    Play r = {1, 0, 2166136261u};
    Shown shown;
    Seen seen = {{0}, {0}, 0};
    const unsigned battlers = decoded.format == BATTLE_FORMAT_DOUBLE ? 4 : 2;
    if (!started(c->id, seed)) return (Play){0, 0, 0};
    shown_from(&shown, &battle);
    log_.count = 0;
    battle_begin(&battle, &log_);
    r.ok &= shown_ok(&shown, &log_, &battle, &seen, c->id);
    const char *p = c->plan;
    unsigned turns = 0;
    for (; strlen(p) >= 13 && p[12] == '.'; p += 13, ++turns) {
        Action actions[4];
        unsigned n = 0;
        if (battle.outcome != OUTCOME_NONE) {
            printf("E8N id=%u FAIL the battle ended after %u turns\n", c->id, turns);
            r.ok = 0;
            return r;
        }
        for (unsigned b = 0; b < 4; ++b) {
            const int hi = hexval(p[2 * b]), lo = hexval(p[2 * b + 1]);
            if (hi < 0 || lo < 0) return (Play){0, 0, 0};
            const unsigned act = (unsigned)(hi << 4 | lo);
            if (act == 0xff || b >= battlers) continue;
            if (!plan_action(c->id, turns + 1, b, act, &actions[n++])) return (Play){0, 0, 0};
        }
        log_.count = 0;
        battle_run_turn(&battle, actions, n, &log_);
        // battle_replace starts the log again: each part is followed apart.
        // A miss: not the battle the game played, nothing after it says anything.
        if (follow(c, &shown, &seen, &r)) {
            r.missed = 1;
            return r;
        }
        for (unsigned b = 0; b < 4; ++b) {
            const int who = hexval(p[8 + b]);
            if (who <= 0) continue;
            if (!battle_replace(&battle, (Position){(uint8_t)(b & 1), (uint8_t)(b >> 1)}, (uint8_t)who, &log_)) {
                printf("E8N id=%u turn=%u battler=%u FAIL the replacement %d was refused\n", c->id, turns + 1, b, who);
                r.ok = 0;
                continue;
            }
            follow(c, &shown, &seen, &r);
        }
        if (battle_pending_replacement(&battle, NULL) && battle.outcome == OUTCOME_NONE) {
            printf("E8N id=%u turn=%u FAIL the GC waits for a replacement the game did not ask for\n", c->id, turns + 1);
            r.ok = 0;
        }
    }
    r.hash = hash_state(r.hash, &battle);
    const int ended = battle.outcome != OUTCOME_NONE;
    // The game's counter does not count the turn that ends the battle in every case.
    if (*p || !turns || turns != c->want || !(c->turns == turns || (c->end && c->turns + 1 == turns)) || ended != (int)c->end) {
        printf("E8N id=%u FAIL the GC played %u turns (ended=%d), the plan has %u, Expansion played %u (ended=%u)\n", c->id,
               turns, ended, c->want, c->turns, c->end);
        r.ok = 0;
    }
    if (!quiet) {
        plan_turns += turns;
        in_plans.hp_events += seen.hp_events;
        for (unsigned m = 0; m < MOVES; ++m) in_plans.used[m] += seen.used[m], in_plans.acted[m] += seen.acted[m];
    }
    return r;
}

static int same(unsigned id, const char *who, unsigned a, unsigned b, const char *what, int gc, int expansion) {
    ++compared;
    if (gc == expansion) return 1;
    printf("E8N id=%u %s=%u/%u %s gc=%d expansion=%d FAIL\n", id, who, a, b, what, gc, expansion);
    return 0;
}
static int status_kind(int s) {  // the game's status1 bits -> BST_*
    return s & 7 ? BST_SLEEP : s & 8 ? BST_POISON : s & 16 ? BST_BURN : s & 32 ? BST_FREEZE : s & 64 ? BST_PARALYSIS
         : s & 128 ? BST_TOXIC : BST_NONE;
}
static int compare(const Case *c) {
    int ok = 1;
    for (unsigned side = 0; side < 2; ++side)
        for (unsigned k = 0; k < BATTLE_MAX_PER_SIDE; ++k) {
            const MonState *w = &c->mon[side][k];
            const int here = k < battle.sides[side].count;
            if (w->seen != here) {
                printf("E8N id=%u side=%u slot=%u state lines=%d, on the GC=%d FAIL\n", c->id, side, k, w->seen, here);
                ok = 0;
            }
            if (!w->seen || !here) continue;
            const Battler *m = &battle.sides[side].battlers[k];
            ok &= same(c->id, "mon", side, k, "hp", m->hp, w->hp);
            ok &= same(c->id, "mon", side, k, "status", m->fainted ? BST_NONE : BATTLE_CONDITION_KIND(m->status),
                       status_kind(w->status));
            ok &= same(c->id, "mon", side, k, "item", battle_held_item(m), w->item);
            for (unsigned p = 0; p < 4; ++p) ok &= same(c->id, "mon", side, k, "pp", m->move_ids[p] ? m->pp[p] : 0, w->pp[p]);
        }
    const unsigned battlers = decoded.format == BATTLE_FORMAT_DOUBLE ? 4 : 2;
    for (unsigned b = 0; b < 4; ++b) {
        const PosState *w = &c->pos[b];
        if (w->seen != (b < battlers)) {
            printf("E8N id=%u battler=%u state lines=%d FAIL\n", c->id, b, w->seen);
            ok = 0;
        }
        if (!w->seen || b >= battlers) continue;
        const Position pos = {(uint8_t)(b & 1), (uint8_t)(b >> 1)};
        const Battler *m = battle_at(&battle, pos);
        const int up = m && !m->fainted;
        ok &= same(c->id, "pos", b, 0, "slot", up ? (int)(m - battle.sides[pos.side].battlers) : -1, w->slot);
        ok &= same(c->id, "pos", b, 0, "wish", battle.wish[pos.side][pos.slot].turns, w->wish);
        if (!up || w->slot < 0) continue;
        ok &= same(c->id, "pos", b, 0, "atk", m->stat_stages[BSTAT_ATK], w->atk);
        ok &= same(c->id, "pos", b, 0, "def", m->stat_stages[BSTAT_DEF], w->def);
        ok &= same(c->id, "pos", b, 0, "seed",
                   m->vol.seed_divisor ? m->vol.seed_source.side + 2 * m->vol.seed_source.slot + 1 : 0, w->seed);
        ok &= same(c->id, "pos", b, 0, "type1", m->types[0], w->type[0]);
        ok &= same(c->id, "pos", b, 0, "type2", m->type_count > 1 ? m->types[1] : m->types[0], w->type[1]);
    }
    return ok;
}

static int run_case(const Case *c) {
    if (c->kind == 0) {
        printf("E8N id=%u FAIL state lines without a case\n", c->id);
        return 0;
    }
    if (!load(c->req, "case")) return 0;
    const Request *r = find(c->req, 0);
    if (c->kind == 2) {
        const int init = battle_init(&battle, &decoded, 1);
        const int ok = init == BI_UNSUPPORTED_MOVE;
        printf("E8N id=%u kind=refuse version=%u init=%d (%s) %s\n", c->id, decoded.version, init,
               battle_init_error_name(init), ok ? "PASS" : "FAIL");
        return ok;
    }
    if (decoded.version != BATTLE_REQUEST_VERSION_RECOVERY || !r->exp || r->state > E7_SENT) {
        printf("E8N id=%u FAIL not a V26 request, or its E7 gate is closed (version=%u state=%u)\n", c->id, decoded.version, r->state);
        return 0;
    }
    uint32_t seed = 0;
    Play first = {0, 1, 0};
    while (++seed <= SEEDS) {
        first = play(c, seed, 1);
        if (!first.ok || !first.missed) break;
    }
    if (first.missed || !first.ok) {
        printf("E8N id=%u FAIL seed=%u missed=%d\n", c->id, seed, first.missed);
        return 0;
    }
    const Play again = play(c, seed, 0);
    int ok = again.ok && again.hash == first.hash;
    if (again.hash != first.hash) printf("E8N id=%u FAIL seed %u gave two different battles\n", c->id, seed);
    ok &= compare(c);
    printf("E8N id=%u kind=play turns=%u seed=%u hash=%08x %s\n", c->id, c->want, seed, again.hash, ok ? "PASS" : "FAIL");
    return ok;
}

// ------------------------------------------------------------------ the sets

static unsigned set_battles, set_done, set_turns;

static uint32_t play_sets(unsigned id, uint32_t seed, Seen *seen, int *ok) {
    uint32_t h = 2166136261u;
    Shown shown;
    if (!started(id, seed)) {
        *ok = 0;
        return 0;
    }
    shown_from(&shown, &battle);
    log_.count = 0;
    battle_begin(&battle, &log_);
    h = hash_events(h, &log_);
    *ok &= shown_ok(&shown, &log_, &battle, seen, id);
    while (battle.outcome == OUTCOME_NONE && battle.turn < SET_TURNS && *ok) {
        Action actions[BC_MAX_ACTIONS];
        Position at[BC_MAX_ACTIVE];
        unsigned n = 0;
        const unsigned turn = battle.turn;
        for (uint8_t side = 0; side < 2; ++side) {
            const unsigned actors = battle_collect_actors(&battle, side, at);
            for (unsigned k = 0; k < actors; ++k) {
                battle_choose_at(&battle, at[k], &actions[n]);
                Action forced;
                if (!battle_forced_action(&battle, at[k], &forced) && !battle_validate_action(&battle, &actions[n])) {
                    printf("E8N id=%u turn=%u FAIL the AI chose an illegal action\n", id, turn + 1);
                    *ok = 0;
                }
                ++n;
            }
        }
        log_.count = 0;
        battle_run_turn(&battle, actions, n, &log_);
        h = hash_events(h, &log_);
        count_events(&log_, seen);
        *ok &= shown_ok(&shown, &log_, &battle, seen, id);
        if (battle.turn != turn + 1) {
            printf("E8N id=%u turn=%u FAIL the turn did not end\n", id, turn + 1);
            *ok = 0;
        }
    }
    return hash_state(h, &battle);
}

static int run_set(unsigned id) {
    int ok = 1;
    unsigned uses = 0;
    if (!load(id, "sets")) return 0;
    if (decoded.version != BATTLE_REQUEST_VERSION_RECOVERY) {
        printf("E8N id=%u FAIL sets not at V26 (version=%u)\n", id, decoded.version);
        return 0;
    }
    for (uint32_t seed = 1; seed <= SET_SEEDS && ok; ++seed) {
        Seen seen = {{0}, {0}, 0}, dummy = {{0}, {0}, 0};
        const uint32_t h = play_sets(id, seed, &seen, &ok);
        ++set_battles;
        set_turns += battle.turn;
        set_done += battle.outcome != OUTCOME_NONE;
        for (unsigned m = 0; m < MOVES; ++m)
            in_sets.used[m] += seen.used[m], in_sets.acted[m] += seen.acted[m], uses += seen.used[m];
        in_sets.hp_events += seen.hp_events;
        if (ok && play_sets(id, seed, &dummy, &ok) != h) {
            printf("E8N id=%u FAIL seed %u gave two different battles\n", id, seed);
            ok = 0;
        }
    }
    if (ok && !uses) {
        printf("E8N id=%u FAIL none of the five moves was used in %u battles\n", id, (unsigned)SET_SEEDS);
        ok = 0;
    }
    printf("E8N id=%u kind=sets format=%u moves_used=%u %s\n", id, decoded.format, uses, ok ? "PASS" : "FAIL");
    return ok;
}

// ------------------------------------------------------------------ the input

int main(int argc, char **argv) {
    const unsigned min_cases = argc > 1 ? (unsigned)atoi(argv[1]) : 1, min_sets = argc > 2 ? (unsigned)atoi(argv[2]) : 1;
    static char line[4096];
    static unsigned set_ids[MAX_REQUESTS];
    unsigned sets = 0, announced = 0, announced_sets = 0, chunks = 0, duplicates = 0, bad_results = 0, bad_lines = 0;
    int have_announced = 0;
    static const char *const bad[] = {"FAIL", "INVALID", "ERROR", "CRASH", "TIMEOUT"};
    while (fgets(line, sizeof line, stdin)) {
        const char *t;
        unsigned id = 0, a = 0, b = 0;
        if (strstr(line, "GC E8 native") && !strstr(line, "E8N_"))
            for (unsigned k = 0; k < sizeof bad / sizeof bad[0]; ++k)
                if (strstr(line, bad[k])) {
                    printf("E8N FAIL test runner result: %s", line);
                    ++bad_results;
                    break;
                }
        if (!(t = strstr(line, "E8N_"))) continue;
        if (!strncmp(t, "E8N_REQUESTS ", 13)) {
            have_announced = field(t, "count=", &announced);
        } else if (!strncmp(t, "E8N_SETREQUESTS ", 16)) {
            if (field(t, "count=", &a)) announced_sets += a, ++chunks;
        } else if (!strncmp(t, "E8N_EXP ", 8)) {
            field(t, "id=", &id);
            if (find(id, 0)) {
                printf("E8N id=%u FAIL request printed twice\n", id);
                ++duplicates;
            }
            Request *r = find(id, 1);
            if (!r) return 2;
            r->exp = 1;
            field(t, "state=", &r->state);
            field(t, "version=", &r->version);
            if (id >= 10000 && sets < MAX_REQUESTS) set_ids[sets++] = id;
        } else if (!strncmp(t, "E8N_REQ ", 8)) {
            field(t, "id=", &id);
            Request *r = find(id, 1);
            if (!r) return 2;
            field(t, "built=", &a);
            r->built = (int)a;
            field(t, "len=", &r->len);
        } else if (!strncmp(t, "E8N_HEX ", 8)) {
            field(t, "id=", &id);
            field(t, "off=", &a);
            Request *r = find(id, 0);
            const char *h = strstr(t, "hex=");
            if (!r || !h) {
                ++bad_lines;
                continue;
            }
            h += 4;
            for (unsigned k = 0; hexval(h[2 * k]) >= 0 && hexval(h[2 * k + 1]) >= 0 && a + k < MAX_BYTES; ++k) {
                r->bytes[a + k] = (uint8_t)(hexval(h[2 * k]) << 4 | hexval(h[2 * k + 1]));
                ++r->got;
            }
        } else if (!strncmp(t, "E8N_MON ", 8)) {
            Case *c = field(t, "id=", &id) ? find_case(id) : NULL;
            const char *pp = strstr(t, "pp=");
            if (!c || !pp || !field(t, "side=", &a) || !field(t, "slot=", &b) || a > 1 || b >= BATTLE_MAX_PER_SIDE) {
                ++bad_lines;
                continue;
            }
            MonState *m = &c->mon[a][b];
            duplicates += m->seen != 0;
            m->seen = number(t, "hp=", &m->hp) && number(t, "status=", &m->status) && number(t, "item=", &m->item) &&
                      sscanf(pp + 3, "%d,%d,%d,%d", &m->pp[0], &m->pp[1], &m->pp[2], &m->pp[3]) == 4;
            bad_lines += !m->seen;
        } else if (!strncmp(t, "E8N_POS ", 8)) {
            Case *c = field(t, "id=", &id) ? find_case(id) : NULL;
            const char *type = strstr(t, "type=");
            if (!c || !type || !field(t, " b=", &b) || b > 3) {
                ++bad_lines;
                continue;
            }
            PosState *p = &c->pos[b];
            duplicates += p->seen != 0;
            p->seen = number(t, "slot=", &p->slot) && number(t, "atk=", &p->atk) && number(t, "def=", &p->def) &&
                      number(t, "seed=", &p->seed) && number(t, "wish=", &p->wish) &&
                      sscanf(type + 5, "%d,%d", &p->type[0], &p->type[1]) == 2;
            bad_lines += !p->seen;
        } else if (!strncmp(t, "E8N_CASE ", 9)) {
            Case *c = field(t, "id=", &id) ? find_case(id) : NULL;
            const char *plan = strstr(t, "plan=");
            if (!c || !field(t, "req=", &c->req)) {
                ++bad_lines;
                continue;
            }
            if (c->kind) {
                printf("E8N id=%u FAIL case printed twice\n", id);
                ++duplicates;
            }
            if (strstr(t, "kind=refuse")) {
                c->kind = 2;
            } else if (strstr(t, "kind=play") && plan && field(t, "turns=", &c->turns) && field(t, "end=", &c->end) &&
                       field(t, "want=", &c->want) && sscanf(plan + 5, "%127[0-9a-f.]", c->plan) == 1) {
                c->kind = 1;
            } else {
                ++bad_lines;
            }
        }
    }
    unsigned pass = 0, set_pass = 0;
    for (unsigned i = 0; i < case_count; ++i) pass += run_case(&cases[i]) != 0;
    for (unsigned i = 0; i < sets; ++i) set_pass += run_set(set_ids[i]) != 0;
    int seen = 1;
    for (unsigned m = 0; m < MOVES; ++m) {
        printf("E8N_MOVE %s plans: used=%u acted=%u, sets: used=%u acted=%u\n", names[m], in_plans.used[m],
               in_plans.acted[m], in_sets.used[m], in_sets.acted[m]);
        seen &= in_plans.used[m] && in_plans.acted[m] && (!min_sets || (in_sets.used[m] && in_sets.acted[m]));
    }
    if (!seen) printf("E8N FAIL one of the five moves was not seen working\n");
    const int counted = have_announced && announced + announced_sets == request_count && announced_sets == sets;
    if (!counted)
        printf("E8N FAIL %s%u + %u of the sets announced, %u requests read (%u of the sets)\n",
               have_announced ? "count=" : "E8N_REQUESTS missing, ", announced, announced_sets, request_count, sets);
    const int ok = case_count >= min_cases && pass == case_count && sets >= min_sets && set_pass == sets && seen && counted &&
                   !duplicates && !bad_results && !bad_lines && compared && in_plans.hp_events;
    printf("E8N_SUMMARY cases=%u pass=%u fail=%u min=%u turns=%u compared=%u hp_events=%u requests=%u duplicates=%u "
           "bad_lines=%u sets=%u/%u min=%u set_battles=%u ended=%u set_turns=%u set_hp_events=%u %s\n",
           case_count, pass, case_count - pass, min_cases, plan_turns, compared, in_plans.hp_events, request_count, duplicates,
           bad_lines, set_pass, sets, min_sets, set_battles, set_done, set_turns, in_sets.hp_events, ok ? "PASS" : "FAIL");
    return ok ? 0 : 1;
}
