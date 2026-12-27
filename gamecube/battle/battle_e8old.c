// M4-B1j (docs/b1j-e8-second-half.md 7): the V24 and V25 requests of sets with
// recovery moves, as the GBA exporter builds them for battles today
// (generation 3; Frontier test/battle/gc_e8_native.c, ids from 30000), played
// by this GC core's own AI. It prints what happened, nothing is judged here:
// tools/e8-native-check.sh builds it with this core and with an older one and
// compares the two outputs.
//
//   build/battle-e8old < frontier-test-output.txt
//
//   E8O id=N version=V init=E               the request was refused (battle_init)
//   E8O id=N version=V seed=S turns=T outcome=O events=N hash=H
//   E8O_SUMMARY requests=N not_built=N refused=N battles=N turns=N
//     not_built: the exporter made none (built=0, a strict request it refuses itself)
// Exit 1: no request, a request cut short, or no battle played.

#include "battle_core.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { FIRST_ID = 30000, MAX_BYTES = 8192, SEEDS = 4, TURNS = 100 };

static BattleRequest request;
static Battle battle;
static EventLog events;
static unsigned not_built, refused, battles, turns, bad;

static uint32_t mix(uint32_t h, uint32_t v) {
    for (unsigned i = 0; i < 4; ++i) h = (h ^ (v >> (8 * i) & 0xff)) * 16777619u;
    return h;
}
static uint32_t follow(uint32_t h, unsigned *count) {
    *count += events.count;
    for (unsigned i = 0; i < events.count; ++i) {
        const BattleEvent *e = &events.events[i];
        h = mix(h, (uint32_t)e->kind | (uint32_t)e->move_id << 16);
        h = mix(h, (uint32_t)e->amount | (uint32_t)e->hp_after << 16);
        h = mix(h, (uint32_t)(e->user.side | e->user.slot << 4 | e->target.side << 8 | e->target.slot << 12) |
                       (uint32_t)e->condition << 16 | (uint32_t)(uint8_t)e->stage << 24);
    }
    for (unsigned side = 0; side < 2; ++side)
        for (unsigned k = 0; k < battle.sides[side].count; ++k) {
            const Battler *m = &battle.sides[side].battlers[k];
            h = mix(mix(h, m->hp), m->status);
            for (unsigned p = 0; p < 4; ++p) h = mix(h, m->pp[p]);
        }
    return mix(h, battle.rng);
}

static void run(unsigned id, const uint8_t *bytes, unsigned len) {
    if (!battle_request_decode(bytes, len, &request)) {
        printf("E8O id=%u FAIL not a request\n", id);
        ++bad;
        return;
    }
    for (uint32_t seed = 1; seed <= SEEDS; ++seed) {
        const int init = battle_init(&battle, &request, seed);
        if (init != BI_OK) {
            printf("E8O id=%u version=%u init=%d\n", id, request.version, init);
            ++refused;
            return;
        }
        unsigned count = 0;
        uint32_t h = 2166136261u;
        events.count = 0;
        battle_begin(&battle, &events);
        h = follow(h, &count);
        for (unsigned t = 0; t < TURNS && battle.outcome == OUTCOME_NONE; ++t) {
            Action actions[BC_MAX_ACTIONS];
            Position at[BC_MAX_ACTIVE];
            unsigned n = 0;
            for (uint8_t side = 0; side < 2; ++side) {
                const unsigned actors = battle_collect_actors(&battle, side, at);
                for (unsigned k = 0; k < actors; ++k) battle_choose_at(&battle, at[k], &actions[n++]);
            }
            events.count = 0;
            battle_run_turn(&battle, actions, n, &events);
            h = follow(h, &count);
        }
        ++battles;
        turns += battle.turn;
        printf("E8O id=%u version=%u seed=%u turns=%u outcome=%u events=%u hash=%08x\n", id, request.version, (unsigned)seed,
               (unsigned)battle.turn, (unsigned)battle.outcome, count, (unsigned)h);
    }
}

int main(void) {
    static char line[4096];
    static uint8_t bytes[MAX_BYTES];
    unsigned id = 0, len = 0, got = 0, requests = 0;
    while (fgets(line, sizeof line, stdin)) {
        const char *req = strstr(line, "E8N_REQ id="), *hex = strstr(line, "E8N_HEX id=");
        if (req) {
            const char *l = strstr(req, "len=");
            if (id >= FIRST_ID && got != len) ++bad;  // the one before was cut short
            id = (unsigned)atoi(req + 11);
            len = l ? (unsigned)atoi(l + 4) : 0;
            got = 0;
            if (id < FIRST_ID) continue;
            if (strstr(req, "built=0")) ++not_built, len = 0;
            else if (!len || len > MAX_BYTES) ++bad;
        } else if (hex && (unsigned)atoi(hex + 11) == id && id >= FIRST_ID) {
            const char *h = strstr(hex, "hex=");
            unsigned v;
            for (h = h ? h + 4 : ""; got < len && got < MAX_BYTES && sscanf(h, "%2x", &v) == 1; h += 2) bytes[got++] = (uint8_t)v;
            if (got == len) {
                ++requests;
                run(id, bytes, len);
            }
        }
    }
    if (id >= FIRST_ID && got != len) ++bad;
    printf("E8O_SUMMARY requests=%u not_built=%u refused=%u battles=%u turns=%u\n", requests, not_built, refused, battles, turns);
    return requests && battles && !bad ? 0 : 1;
}
