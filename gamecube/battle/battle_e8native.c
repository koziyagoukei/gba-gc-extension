// M4-B1i and M4-B1j GC Native check (docs/b1i-e8-first-half.md 7,
// b1j-e8-second-half.md 6): runs, on this GC core built with
// BATTLE_DEVELOPMENT and BATTLE_TRACE_RNG, the V26 requests the GBA exporter built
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
//        its Leech Seed feeds, its pending Wish, its types, how long it still
//        sleeps, its last move, the slots it may choose and the slots its Sleep
//        Talk may call. A plan of T turns comes as T cases (1, 2, .. T turns),
//        so every turn is compared.
//        Two things in the plans are random: whether a move lands (everything
//        does in an Expansion battle test) and what Sleep Talk calls. So the
//        seed is the first whose battle has no EV_MISS and calls, on every
//        turn, the move the game called (E8N_LIM res= of that turn's case; a called
//        move that failed must have failed in the game too). Of
//        two foes standing the game does not say which one it drew: there, and
//        only there, a state that differs asks for another seed too. The
//        battle is then run again: same seed, same events and same state.
//        Every Sleep Talk is written down (E8N_DRAW): the candidates when it
//        was used, the slot and move called, the number drawn, how many draws
//        it took, and which draw of the turn the first one was. The slot must
//        be the drawn number's, and the draws 1 (2 with a foe to pick), or 0
//        when it fails.
// draw   A request that is not strict, with a move the GC cannot run among the
//        candidates: over many seeds each candidate is drawn equally often, the
//        move the GC cannot run fails (EV_FAIL, condition BEFF_SLEEP_TALK), and
//        the battle goes on.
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
// than announced, a move of the seven without an effect in either half, or a
// test runner result line of a "GC E8 native" test that is not PASS.

#include "battle_internal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef BATTLE_DEVELOPMENT
#error "V26 is in development: build with -DBATTLE_DEVELOPMENT"
#endif
#ifndef BATTLE_TRACE_RNG
#error "build with -DBATTLE_TRACE_RNG: the draws of Sleep Talk are checked"
#endif

enum { MAX_REQUESTS = 1024, MAX_BYTES = 8192, MAX_CASES = 1024, E7_SENT = 1 /* 0: no E7 element */, SET_SEEDS = 12, SET_TURNS = 200, SEEDS = 50000,
       OLD_IDS = 30000 /* V24 and V25 requests: battle_e8old.c */, DRAW_SEEDS = 4000 };

typedef struct {
    unsigned id, len, got, state, version;
    int built, exp;
    uint8_t bytes[MAX_BYTES];
} Request;
static Request requests[MAX_REQUESTS];
static unsigned request_count;

typedef struct { int seen, hp, status, item, pp[4]; } MonState;
typedef struct { int seen, slot, atk, def, seed, wish, type[2]; } PosState;
typedef struct { int seen, sel, calls, talk, last, res; } LimState;
typedef struct {
    unsigned id, req, turns, end, want, calls, bad;
    int kind;  // 0 = only state lines so far, 1 = play, 2 = refuse, 3 = draw
    char plan[128];
    MonState mon[2][BATTLE_MAX_PER_SIDE];
    PosState pos[4];
    LimState lim[4];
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
static Case *known_case(unsigned id) {
    for (unsigned i = 0; i < case_count; ++i)
        if (cases[i].id == id) return &cases[i];
    return NULL;
}
static Case *find_case(unsigned id) {
    Case *c = known_case(id);
    if (c) return c;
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

// ------------------------------------------------------------- the seven moves

enum { ROOST, WISH, SPLIT, SAP, SEED, REST, TALK, MOVES };
static const char *const names[MOVES] = {"roost", "wish", "pain_split", "strength_sap", "leech_seed", "rest", "sleep_talk"};
static const uint16_t move_ids[MOVES] = {355, 273, 220, 631, 73, 156, 214};
typedef struct { unsigned used[MOVES], acted[MOVES], hp_events; } Seen;
static Seen in_plans, in_sets;

// The move that the Sleep Talk of event `i` called (the event after it); 0: it failed.
static unsigned called_after(const EventLog *log, unsigned i) {
    const BattleEvent *e = &log->events[i], *n = e + 1;
    return i + 1 < log->count && n->kind == EV_MOVE_USED && n->user.side == e->user.side && n->user.slot == e->user.slot ? n->move_id : 0;
}

static void count_events(const EventLog *log, Seen *seen) {
    for (unsigned i = 0; i < log->count; ++i) {
        const BattleEvent *e = &log->events[i];
        for (unsigned m = 0; m < MOVES; ++m) {
            if (e->move_id != move_ids[m]) continue;
            seen->used[m] += e->kind == EV_MOVE_USED;
            // Its effect: the heal of Roost, Wish, Strength Sap and Rest, a share, a seed's drain, a call.
            seen->acted[m] += m == TALK ? e->kind == EV_MOVE_USED && called_after(log, i) != 0 : m == SPLIT ? e->kind == EV_HP_SHARE : m == SEED ? e->kind == EV_RESIDUAL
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

static int load(unsigned id, const char *what, int strict) {
    const Request *r = find(id, 0);
    if (!r || !r->built || !r->len || r->got != r->len || !battle_request_decode(r->bytes, r->len, &decoded)) {
        printf("E8N id=%u FAIL no complete request (%s, built=%d len=%u got=%u)\n", id, what, r ? r->built : -1,
               r ? r->len : 0, r ? r->got : 0);
        return 0;
    }
    if (((decoded.rules & RULE_STRICT_ABILITIES) != 0) != strict || ((decoded.rules & RULE_STRICT_MOVES) != 0) != strict) {
        printf("E8N id=%u FAIL request is %sstrict\n", id, strict ? "not " : "");
        return 0;
    }
    return 1;
}
static int started(unsigned id, uint32_t seed) {
    const int init = battle_init(&battle, &decoded, seed);
    if (init != BI_OK) printf("E8N id=%u FAIL strict battle_init=%d (%s)\n", id, init, battle_init_error_name(init));
    return init == BI_OK;
}

// ----------------------------------------------------- the draws of Sleep Talk

// Every draw of the turn being run: the number, the events before it, and what
// the Pokemon of the last event could call and aim at in that moment.
typedef struct { uint32_t value; unsigned events; uint8_t slots, foes; } Draw;
static Draw drawn[1024];
static unsigned draws;
static uint16_t last_before[2][BC_MAX_ACTIVE];  // vol.last_move at the start of the turn

static const BattleEffect *talk_record(const Battler *m) {
    for (unsigned s = 0; s < 4; ++s)
        for (unsigned i = 0; m->move_ids[s] && i < m->moves[s].effect_count; ++i)
            if (m->moves[s].effects[i].kind == BEFF_SLEEP_TALK) return &m->moves[s].effects[i];
    return NULL;
}
void battle_rng_drawn(const Battle *b, uint32_t value) {
    if (b != &battle || draws == sizeof drawn / sizeof *drawn) return;
    Draw *d = &drawn[draws++];
    *d = (Draw){value, log_.count, 0, 0};
    const BattleEvent *e = log_.count ? &log_.events[log_.count - 1] : NULL;
    if (!e || e->kind != EV_MOVE_USED || e->move_id != move_ids[TALK]) return;
    Battler m = *battle_at(b, e->user);
    m.vol.last_move = last_before[e->user.side][e->user.slot];  // Sleep Talk is the last move already; Torment asks before
    const BattleEffect *talk = talk_record(&m);
    d->slots = talk ? bc_callable_slots(b, &m, talk) : 0;
    for (uint8_t s = 0; s < BC_MAX_ACTIVE; ++s) {
        const Battler *foe = battle_at(b, (Position){(uint8_t)(1 - e->user.side), s});
        if (foe && !foe->fainted) d->foes |= (uint8_t)(1u << s);
    }
}
static unsigned bits(unsigned mask) {
    unsigned n = 0;
    for (; mask; mask &= mask - 1) ++n;
    return n;
}
static void turn_starts(void) {
    draws = 0;
    for (uint8_t side = 0; side < 2; ++side)
        for (uint8_t s = 0; s < BC_MAX_ACTIVE; ++s) {
            const Battler *m = battle_at(&battle, (Position){side, s});
            last_before[side][s] = m ? m->vol.last_move : 0;
        }
}

static unsigned talk_calls, talk_fails, talk_aimed, talk_draws, talk_unnamed, talk_by_count[5];

// The Sleep Talks of the turn just run, against the draws. *aimed: one of them picked a foe.
static int check_talks(unsigned id, unsigned turn, int print, int *aimed) {
    int ok = 1;
    for (unsigned i = 0; i < log_.count; ++i) {
        const BattleEvent *e = &log_.events[i];
        if (e->kind != EV_MOVE_USED || e->move_id != move_ids[TALK]) continue;
        const unsigned called = called_after(&log_, i);
        unsigned n = 0, first = 0;
        for (unsigned k = 0; k < draws; ++k)
            if (drawn[k].events == i + 1 && !n++) first = k;
        int slot = -1;
        unsigned want = 0;
        if (n) {
            unsigned pick = drawn[first].value % (bits(drawn[first].slots) ? bits(drawn[first].slots) : 1);
            for (int s = 0; s < 4 && slot < 0; ++s)
                if (drawn[first].slots >> s & 1 && !pick--) slot = s;
        }
        // Who stands there now may be another one; its party slot does not say. The event's
        // user acted this turn, so its moves are the plan's: found by the request.
        const BattleMove *m = NULL;
        for (unsigned k = 0; k < battle.sides[e->user.side].count && slot >= 0 && !m; ++k) {
            const Battler *x = &battle.sides[e->user.side].battlers[k];
            if (x->move_ids[slot] == called && talk_record(x)) m = &x->moves[slot];
        }
        if (called) want = 1u + (m && (m->target & BTARGET_CLASS_MASK) == BTARGET_SINGLE && bits(drawn[first].foes) > 1);
        if (n != want || (called && !m)) {
            printf("E8N id=%u turn=%u FAIL Sleep Talk took %u draws, not %u (called %u, drawn slot %d)\n", id, turn, n, want,
                   called, slot);
            ok = 0;
        }
        *aimed |= want == 2;
        if (!print) continue;
        talk_calls += called != 0, talk_fails += !called, talk_aimed += want == 2, talk_draws += n;
        talk_by_count[called ? bits(drawn[first].slots) : 0]++;
        printf("E8N_DRAW id=%u turn=%u user=%u candidates=%x slot=%d move=%u value=%08x draws=%u at=%u of=%u\n", id, turn,
               e->user.side + 2u * e->user.slot, called ? drawn[first].slots : 0, slot, called, called ? (unsigned)drawn[first].value : 0,
               n, called ? first + 1 : 0, draws);
    }
    return ok;
}
// Whether the Sleep Talks of the turn called what the game's did (the case of so many turns).
static int calls_agree(const Case *c, unsigned turn, int print) {
    const Case *t = known_case(c->req + turn);
    for (unsigned i = 0; i < log_.count; ++i) {
        const BattleEvent *e = &log_.events[i];
        if (e->kind != EV_MOVE_USED || e->move_id != move_ids[TALK]) continue;
        const unsigned called = called_after(&log_, i), b = e->user.side + 2u * e->user.slot;
        const int res = t && t->lim[b].seen ? t->lim[b].res : -1;
        // 0: another Pokemon stands there now. No call, or a called move that failed (Rest,
        // asleep): the move itself, or 0xFFFF, which does not say which one it was.
        const int fails = called && i + 2 < log_.count && log_.events[i + 2].kind == EV_FAIL;
        if (res == 0 || (fails && res == 0xffff)) talk_unnamed += print != 0;
        else if (called ? res != (int)called : res != move_ids[TALK] && res != 0xffff) return 0;
    }
    return 1;
}

// ----------------------------------------------------------------- the plans

typedef struct { int ok, missed, aimed; uint32_t hash; } Play;
static unsigned plan_turns, compared;
static int silent;  // compare() says nothing: another seed may still agree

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

// The log just written: the HP it shows, the seven moves in it, the hash; whether a move missed.
static int follow(const Case *c, Shown *shown, Seen *seen, Play *r) {
    int missed = 0;
    for (unsigned i = 0; i < log_.count; ++i) missed |= log_.events[i].kind == EV_MISS;
    r->ok &= shown_ok(shown, &log_, &battle, seen, c->id);
    count_events(&log_, seen);
    r->hash = hash_events(r->hash, &log_);
    return missed;
}

static Play play(const Case *c, uint32_t seed, int quiet) {
    Play r = {1, 0, 0, 2166136261u};
    Shown shown;
    Seen seen = {{0}, {0}, 0};
    const unsigned battlers = decoded.format == BATTLE_FORMAT_DOUBLE ? 4 : 2;
    if (!started(c->id, seed)) return (Play){0, 0, 0, 0};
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
            if (hi < 0 || lo < 0) return (Play){0, 0, 0, 0};
            const unsigned act = (unsigned)(hi << 4 | lo);
            if (act == 0xff || b >= battlers) continue;
            if (!plan_action(c->id, turns + 1, b, act, &actions[n++])) return (Play){0, 0, 0, 0};
        }
        log_.count = 0;
        turn_starts();
        battle_run_turn(&battle, actions, n, &log_);
        r.ok &= check_talks(c->id, turns + 1, !quiet && turns + 1 == c->want, &r.aimed);
        // battle_replace starts the log again: each part is followed apart.
        // A miss: not the battle the game played, nothing after it says anything.
        // Another move called than the game's: likewise.
        const int agree = calls_agree(c, turns + 1, !quiet && turns + 1 == c->want);
        if (follow(c, &shown, &seen, &r) || !agree) {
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
    compared += !silent;
    if (gc == expansion) return 1;
    if (silent) return 0;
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
            ok &= same(c->id, "mon", side, k, "sleep", !m->fainted && BATTLE_CONDITION_KIND(m->status) == BST_SLEEP ?
                       (int)BATTLE_CONDITION_COUNTER(m->status) : 0, w->status & 7);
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
        const LimState *l = &c->lim[b];
        const BattleEffect *talk = talk_record(m);
        if (!l->seen) {
            printf("E8N id=%u battler=%u no E8N_LIM line FAIL\n", c->id, b);
            ok = 0;
        } else {
            int sel = 0;
            for (unsigned k = 0; k < 4 && battle.outcome == OUTCOME_NONE; ++k)
                if (battle_command_targets(&battle, pos, k)) sel |= 1 << k;
            if (battle.outcome == OUTCOME_NONE) ok &= same(c->id, "pos", b, 0, "sel", sel, l->sel);
            ok &= same(c->id, "pos", b, 0, "calls", talk ? bc_callable_slots(&battle, m, talk) : 0, l->calls);
            ok &= same(c->id, "pos", b, 0, "last", m->vol.last_move, l->last);
        }
        ok &= same(c->id, "pos", b, 0, "type2", m->type_count > 1 ? m->types[1] : m->types[0], w->type[1]);
    }
    return ok;
}

static int run_draws(const Case *c) {
    unsigned count[4] = {0}, failed = 0;
    int ok = 1;
    for (uint32_t seed = 1; seed <= DRAW_SEEDS && ok; ++seed) {
        if (!started(c->id, seed)) return 0;
        log_.count = 0;
        battle_begin(&battle, &log_);
        Action a[2];
        int aimed = 0;
        ok &= plan_action(c->id, 1, 0, 0, &a[0]) && plan_action(c->id, 1, 1, 0, &a[1]);
        log_.count = 0;
        turn_starts();
        battle_run_turn(&battle, a, 2, &log_);
        ok &= check_talks(c->id, 1, 0, &aimed) && battle.outcome == OUTCOME_NONE && battle.turn == 1;
        unsigned at = 0;
        while (at < log_.count && !(log_.events[at].kind == EV_MOVE_USED && log_.events[at].move_id == move_ids[TALK])) ++at;
        const unsigned called = called_after(&log_, at);
        const Battler *m = battle_at(&battle, (Position){0, 0});
        for (unsigned s = 0; s < 4; ++s) {
            if (!called || m->move_ids[s] != called) continue;
            const BattleEvent *e = &log_.events[at + 2];
            const int fails = at + 2 < log_.count && e->kind == EV_FAIL && e->condition == BEFF_SLEEP_TALK;
            ++count[s];
            failed += fails != 0;
            ok &= fails == (int)(c->bad >> s & 1);
        }
    }
    unsigned total = 0;
    for (unsigned s = 0; s < 4; ++s) {
        const unsigned each = c->calls >> s & 1 ? DRAW_SEEDS / bits(c->calls) : 0;
        total += count[s];
        ok &= count[s] >= each - each / 10 && count[s] <= each + each / 10;
    }
    ok &= total == DRAW_SEEDS && failed;
    printf("E8N id=%u kind=draw seeds=%u slots=%u,%u,%u,%u not_simulated=%u %s\n", c->id, (unsigned)DRAW_SEEDS, count[0], count[1],
           count[2], count[3], failed, ok ? "PASS" : "FAIL");
    return ok;
}

static int run_case(const Case *c) {
    if (c->kind == 0) {
        printf("E8N id=%u FAIL state lines without a case\n", c->id);
        return 0;
    }
    if (!load(c->req, "case", c->kind != 3)) return 0;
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
    if (c->kind == 3) return run_draws(c);
    uint32_t seed = 0;
    Play first = {0, 1, 0, 0};
    while (++seed <= SEEDS) {
        first = play(c, seed, 1);
        if (!first.ok) break;
        if (first.missed) continue;
        silent = 1;
        const int agrees = compare(c);
        silent = 0;
        if (agrees || !first.aimed) break;
        first.missed = 1;  // the other foe was drawn, or a mismatch: then no seed agrees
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

// M4-B1k: why a Sleep Talk of the sets' AI did nothing. One row for each
// EV_MOVE_USED of Sleep Talk, the unit of both counts of "E8N_MOVE sleep_talk"
// (acted: those with a called move after it); the rows add up to `used`.
typedef enum { TALK_WORKED, TALK_CALLED_FAILED, TALK_NOT_SIMULATED, TALK_WOKE, TALK_NOTHING, TALK_LIMITED, TALK_AWAKE, TALK_UNKNOWN,
               TALK_CAUSES } TalkCause;
static const char *const talk_causes[TALK_CAUSES] = {
    "asleep, the called move worked", "asleep, the called move failed, missed or had no effect",
    "asleep, a move not simulated was drawn", "asleep when chosen, woke before moving", "asleep, it knows no move to call",
    "asleep, the action limits left no move to call",
    "awake when chosen and when used", "not known"};
// awake when chosen: another move could be chosen; only Sleep Talk was open (E7 limits, PP); taken by the core (forced)
static unsigned talk_why[TALK_CAUSES], talk_other[TALK_CAUSES], talk_only[TALK_CAUSES], talk_forced[TALK_CAUSES];
static unsigned talk_chosen, talk_unused, talk_blocked;
typedef struct { uint8_t talk, asleep, others, forced; } Choice;

// M4-B1l: the choices themselves, one for each Pokemon that knows Sleep Talk and chooses (forced actions
// apart), by its state then: may it choose Sleep Talk and another move? The AI must not pick it in row 0.
enum { OPEN_AWAKE, ONLY_AWAKE, OPEN_ASLEEP, ONLY_ASLEEP, OPEN_ROWS };
static const char *const open_names[OPEN_ROWS] = {"awake, another move open", "awake, only Sleep Talk open",
                                                  "asleep, another move open", "asleep, only Sleep Talk open"};
static unsigned open_seen[OPEN_ROWS], open_picked[OPEN_ROWS], open_forced, only_no_pp, only_limited;
static uint16_t battle_turns[MAX_REQUESTS * SET_SEEDS];

static void count_open(const Action *a, int forced) {  // before the turn runs
    const Battler *m = battle_at(&battle, a->user);
    unsigned talk = 0, others = 0;
    for (unsigned k = 0; m && k < 4; ++k)
        if (battle_command_targets(&battle, a->user, k)) ++*(m->move_ids[k] == move_ids[TALK] ? &talk : &others);
    if (!talk) return;
    const int picked = a->kind == ACT_MOVE && m->move_ids[a->move_slot] == move_ids[TALK];
    if (forced) {
        open_forced += picked;
        return;
    }
    const unsigned row = (BATTLE_CONDITION_KIND(m->status) == BST_SLEEP ? OPEN_ASLEEP : OPEN_AWAKE) + !others;
    ++open_seen[row], open_picked[row] += picked;
    if (others) return;
    unsigned with_pp = 0;  // why nothing else is open: no PP left, or a limit (E7)
    for (unsigned k = 0; k < 4; ++k) with_pp += m->move_ids[k] && m->move_ids[k] != move_ids[TALK] && m->pp[k];
    ++*(with_pp ? &only_limited : &only_no_pp);
}
static int by_turns(const void *a, const void *b_) { return *(const uint16_t *)a - *(const uint16_t *)b_; }

static Choice choice_of(const Action *a, int forced) {
    Choice c = {0, 0, 0, (uint8_t)forced};
    const Battler *m = battle_at(&battle, a->user);
    if (!m || a->kind != ACT_MOVE || m->move_ids[a->move_slot] != move_ids[TALK]) return c;
    c.talk = 1;
    c.asleep = BATTLE_CONDITION_KIND(m->status) == BST_SLEEP;
    for (unsigned k = 0; k < 4; ++k) c.others += k != a->move_slot && battle_command_targets(&battle, a->user, k) != 0;
    return c;
}

static void classify_talks(Choice chosen[2][BC_MAX_ACTIVE]) {
    for (unsigned i = 0; i < log_.count; ++i) {
        const BattleEvent *e = &log_.events[i];
        if (e->kind != EV_MOVE_USED || e->move_id != move_ids[TALK]) continue;
        Choice *c = &chosen[e->user.side][e->user.slot];
        TalkCause why = TALK_UNKNOWN;
        if (called_after(&log_, i)) {
            // The called move's own events, up to the next move or the end of the turn's moves.
            why = TALK_WORKED;
            if (i + 2 < log_.count) {
                const BattleEvent *n = &log_.events[i + 2];
                if (n->kind == EV_FAIL) why = n->condition == BEFF_SLEEP_TALK ? TALK_NOT_SIMULATED : TALK_CALLED_FAILED;
                else if (n->kind == EV_MISS || n->kind == EV_NO_EFFECT || n->kind == EV_PROTECTED) why = TALK_CALLED_FAILED;
            }
        } else if (c->talk) {
            int asleep = c->asleep;
            for (unsigned k = 0; k < i; ++k) {  // what changed since the choice
                const BattleEvent *n = &log_.events[k];
                if (n->target.side != e->user.side || n->target.slot != e->user.slot) continue;
                if (n->kind == EV_CURE && n->condition == BST_SLEEP) asleep = 0;
                if (n->kind == EV_STATUS && n->condition == BST_SLEEP) asleep = 1;
            }
            const Battler *m = battle_at(&battle, e->user);
            const BattleEffect *talk = m ? talk_record(m) : NULL;
            why = asleep ? (talk && talk->arg0 ? TALK_LIMITED : TALK_NOTHING) : c->asleep ? TALK_WOKE : TALK_AWAKE;
        }
        ++talk_why[why];
        if (c->talk) ++(c->forced ? talk_forced : c->others ? talk_other : talk_only)[why];
        talk_unused -= c->talk;
        c->talk = 0;
    }
    for (unsigned i = 0; i < log_.count; ++i) {  // chosen, stopped by Taunt, Disable or its PP
        const BattleEvent *e = &log_.events[i];
        if (e->kind == EV_MOVE_BLOCKED && e->move_id == move_ids[TALK] && chosen[e->user.side][e->user.slot].talk) ++talk_blocked;
    }
}

static uint32_t play_sets(unsigned id, uint32_t seed, Seen *seen, int *ok, int count_talks) {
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
        Choice chosen[2][BC_MAX_ACTIVE] = {{{0}}};
        for (uint8_t side = 0; side < 2; ++side) {
            const unsigned actors = battle_collect_actors(&battle, side, at);
            for (unsigned k = 0; k < actors; ++k) {
                battle_choose_at(&battle, at[k], &actions[n]);
                Action forced;
                if (!battle_forced_action(&battle, at[k], &forced) && !battle_validate_action(&battle, &actions[n])) {
                    printf("E8N id=%u turn=%u FAIL the AI chose an illegal action\n", id, turn + 1);
                    *ok = 0;
                }
                if (count_talks) {
                    Choice *c = &chosen[side][at[k].slot];
                    *c = choice_of(&actions[n], battle_forced_action(&battle, at[k], &forced));
                    talk_chosen += c->talk, talk_unused += c->talk;
                    count_open(&actions[n], c->forced || battle_forced_action(&battle, at[k], &forced));
                }
                ++n;
            }
        }
        log_.count = 0;
        battle_run_turn(&battle, actions, n, &log_);
        h = hash_events(h, &log_);
        count_events(&log_, seen);
        if (count_talks) classify_talks(chosen);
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
    if (!load(id, "sets", 1)) return 0;
    if (decoded.version != BATTLE_REQUEST_VERSION_RECOVERY) {
        printf("E8N id=%u FAIL sets not at V26 (version=%u)\n", id, decoded.version);
        return 0;
    }
    for (uint32_t seed = 1; seed <= SET_SEEDS && ok; ++seed) {
        Seen seen = {{0}, {0}, 0}, dummy = {{0}, {0}, 0};
        const uint32_t h = play_sets(id, seed, &seen, &ok, 1);
        battle_turns[set_battles++] = (uint16_t)battle.turn;
        set_turns += battle.turn;
        set_done += battle.outcome != OUTCOME_NONE;
        for (unsigned m = 0; m < MOVES; ++m)
            in_sets.used[m] += seen.used[m], in_sets.acted[m] += seen.acted[m], uses += seen.used[m];
        in_sets.hp_events += seen.hp_events;
        if (ok && play_sets(id, seed, &dummy, &ok, 0) != h) {
            printf("E8N id=%u FAIL seed %u gave two different battles\n", id, seed);
            ok = 0;
        }
    }
    if (ok && !uses) {
        printf("E8N id=%u FAIL none of the seven moves was used in %u battles\n", id, (unsigned)SET_SEEDS);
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
        if (field(t, "id=", &id) && id >= OLD_IDS) continue;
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
        } else if (!strncmp(t, "E8N_LIM ", 8)) {
            Case *c = field(t, "id=", &id) ? find_case(id) : NULL;
            if (!c || !field(t, " b=", &b) || b > 3) {
                ++bad_lines;
                continue;
            }
            LimState *l = &c->lim[b];
            duplicates += l->seen != 0;
            l->seen = number(t, "sel=", &l->sel) && number(t, "calls=", &l->calls) && number(t, "talk=", &l->talk) &&
                      number(t, "last=", &l->last) && number(t, "res=", &l->res);
            bad_lines += !l->seen;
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
            } else if (strstr(t, "kind=draw") && field(t, "calls=", &c->calls) && field(t, "bad=", &c->bad)) {
                c->kind = 3;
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
    printf("E8N_TALK calls=%u failed=%u draws=%u picked_foe=%u game_move_unknown=%u by_candidates=1:%u,2:%u,3:%u\n", talk_calls,
           talk_fails, talk_draws, talk_aimed, talk_unnamed, talk_by_count[1], talk_by_count[2], talk_by_count[3]);
    seen &= talk_fails && talk_aimed && talk_by_count[1] && talk_by_count[2] && talk_by_count[3] && talk_draws == talk_calls + talk_aimed;
    if (!seen) printf("E8N FAIL one of the seven moves was not seen working\n");
    const int counted = have_announced && announced + announced_sets == request_count && announced_sets == sets;
    if (!counted)
        printf("E8N FAIL %s%u + %u of the sets announced, %u requests read (%u of the sets)\n",
               have_announced ? "count=" : "E8N_REQUESTS missing, ", announced, announced_sets, request_count, sets);
    int ok = case_count >= min_cases && pass == case_count && sets >= min_sets && set_pass == sets && seen && counted &&
                   !duplicates && !bad_results && !bad_lines && compared && in_plans.hp_events;
    unsigned whys = 0;
    for (unsigned k = 0; k < TALK_CAUSES; ++k) {
        whys += talk_why[k];
        printf("E8N_TALK_AI %-60s %u (another move open %u, only Sleep Talk open %u, forced %u)\n", talk_causes[k], talk_why[k],
               talk_other[k], talk_only[k], talk_forced[k]);
    }
    printf("E8N_TALK_AI chosen=%u never_used=%u (blocked by a limit %u) used=%u classified=%u\n", talk_chosen, talk_unused,
           talk_blocked, in_sets.used[TALK], whys);
    ok &= whys == in_sets.used[TALK];
    for (unsigned k = 0; k < OPEN_ROWS; ++k)
        printf("E8N_TALK_CHOICE %-32s times=%u picked=%u\n", open_names[k], open_seen[k], open_picked[k]);
    printf("E8N_TALK_CHOICE only Sleep Talk open because the others have no PP %u, because of a limit %u\n", only_no_pp, only_limited);
    qsort(battle_turns, set_battles, sizeof *battle_turns, by_turns);
    printf("E8N_TALK_CHOICE forced=%u battles=%u ended=%u cut_off=%u turns min=%u median=%u p90=%u max=%u all=%u\n", open_forced,
           set_battles, set_done, set_battles - set_done, set_battles ? battle_turns[0] : 0u,
           set_battles ? battle_turns[set_battles / 2] : 0u, set_battles ? battle_turns[set_battles * 9 / 10] : 0u,
           set_battles ? battle_turns[set_battles - 1] : 0u, set_turns);
    if (min_sets && (!open_seen[OPEN_AWAKE] || open_picked[OPEN_AWAKE])) {
        printf("E8N FAIL awake with another move open: %u choices, Sleep Talk %u times (M4-B1l: some, and never)\n",
               open_seen[OPEN_AWAKE], open_picked[OPEN_AWAKE]);
        ok = 0;
    }
    printf("E8N_SUMMARY cases=%u pass=%u fail=%u min=%u turns=%u compared=%u hp_events=%u requests=%u duplicates=%u "
           "bad_lines=%u sets=%u/%u min=%u set_battles=%u ended=%u set_turns=%u set_hp_events=%u %s\n",
           case_count, pass, case_count - pass, min_cases, plan_turns, compared, in_plans.hp_events, request_count, duplicates,
           bad_lines, set_pass, sets, min_sets, set_battles, set_done, set_turns, in_sets.hp_events, ok ? "PASS" : "FAIL");
    return ok ? 0 : 1;
}
