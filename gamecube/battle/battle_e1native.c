// M4-B1d-0c GC Native check (docs/b1d0-e1-spec.md 9): runs, on this GC core,
// the requests the GBA exporter built for the E1 cases of the Frontier test
// test/battle/gc_e1_native.c, and compares the result with the Expansion
// result printed beside each request. A test tool: no battle code changes.
//
//   build/battle-e1native MIN_CASES < frontier-test-output.txt
//
// Input lines (anywhere in a line; the test runner's prefixes are skipped):
//   E1N_REQ id=N built=B len=L        E1N_HEX id=N off=O hex=..
//   E1N_CASE id=N kind=dmg slot=S expect=D
//   E1N_CASE id=N kind=stage plan=a.b.c expect=s0,s1,s2,s3,s4
//   E1N_CASE id=N kind=refuse
// dmg: battle_damage of the player's lead, move slot S, on the foe's lead at
// the 100% roll (the Expansion case's fixed roll), no critical hit.
// stage: the turns of the plan (the lead's move slot each turn; every other
// Pokemon takes the core's own choice), then the lead's Atk..Speed stages.
// refuse: the strict request must not start (battle_init != BI_OK).
// Every case also needs a strict request that decodes. Exit 1 on any
// mismatch, a case without its request, or fewer than MIN_CASES cases.

#include "battle_core.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_REQUESTS 64
#define MAX_BYTES 8192

typedef struct {
    unsigned id, len, got;
    int built;
    uint8_t bytes[MAX_BYTES];
} Request;

static Request requests[MAX_REQUESTS];
static unsigned request_count;

static Request *find(unsigned id, int create) {
    for (unsigned i = 0; i < request_count; ++i)
        if (requests[i].id == id) return &requests[i];
    if (!create || request_count == MAX_REQUESTS) return NULL;
    memset(&requests[request_count], 0, sizeof requests[0]);
    requests[request_count].id = id;
    return &requests[request_count++];
}

static int field(const char *line, const char *key, unsigned *out) {
    const char *p = strstr(line, key);
    if (!p) return 0;
    *out = (unsigned)strtoul(p + strlen(key), NULL, 10);
    return 1;
}

static int hexval(int c) {
    return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

static Battle battle;
static EventLog log_;
static BattleRequest decoded;

static void replace_all(Battle *b) {
    Position pending;
    while (battle_pending_replacement(b, &pending)) {
        const uint8_t mask = battle_replacement_mask(b, pending);
        uint8_t pick = 0;
        if (!mask) break;
        while (!(mask & (1u << pick))) ++pick;
        log_.count = 0;
        battle_replace(b, pending, pick, &log_);
    }
}

// The lead's move `slot` at the first foe that accepts it.
static void lead_action(const Battle *b, Position lead, unsigned slot, Action *out) {
    Action a = {.kind = ACT_MOVE, .user = lead, .move_slot = (uint8_t)slot};
    for (uint8_t s = 0; s < BC_MAX_ACTIVE; ++s) {
        a.target.pos = (Position){1, s};
        if (battle_validate_action(b, &a)) break;
    }
    *out = a;
}

static int run_case(const char *line) {
    unsigned id = 0, slot = 0, expect = 0;
    field(line, "id=", &id);
    const char *kind = strstr(line, "kind=");
    Request *r = find(id, 0);
    if (!kind) return 0;
    kind += 5;
    if (!r || !r->built || r->got != r->len || !battle_request_decode(r->bytes, r->len, &decoded)) {
        printf("E1N id=%u FAIL no complete request (built=%d len=%u got=%u)\n", id, r ? r->built : -1,
               r ? r->len : 0, r ? r->got : 0);
        return 0;
    }
    if (!(decoded.rules & RULE_STRICT_ABILITIES)) {
        printf("E1N id=%u FAIL request is not strict\n", id);
        return 0;
    }
    const int init = battle_init(&battle, &decoded, 1);
    if (!strncmp(kind, "refuse", 6)) {
        const int ok = init != BI_OK;
        printf("E1N id=%u kind=refuse init=%d (%s) %s\n", id, init, battle_init_error_name(init), ok ? "PASS" : "FAIL");
        return ok;
    }
    if (init != BI_OK) {
        printf("E1N id=%u FAIL strict battle_init=%d (%s)\n", id, init, battle_init_error_name(init));
        return 0;
    }
    if (!strncmp(kind, "dmg", 3)) {
        field(line, "slot=", &slot);
        field(line, "expect=", &expect);
        const Battler *attacker = battle_at(&battle, (Position){0, 0});
        const Battler *defender = battle_at(&battle, (Position){1, 0});
        uint8_t eff = 0;
        const unsigned got = battle_damage(&battle, attacker, &attacker->moves[slot], defender, 100, &eff);
        const int ok = got == expect;
        printf("E1N id=%u kind=dmg move=%u type=%u power=%u cat=%u ability=%u cls=%u eff=%u gc=%u expansion=%u %s\n", id,
               attacker->move_ids[slot], attacker->moves[slot].type, attacker->moves[slot].power,
               attacker->moves[slot].category, attacker->entry->mon.ability.source, attacker->entry->mon.ability.cls, eff,
               got, expect, ok ? "PASS" : "FAIL");
        return ok;
    }
    if (!strncmp(kind, "stage", 5)) {
        int want[5] = {0};
        const char *e = strstr(line, "expect=");
        const char *p = strstr(line, "plan=");
        if (!e || !p || sscanf(e + 7, "%d,%d,%d,%d,%d", &want[0], &want[1], &want[2], &want[3], &want[4]) != 5) return 0;
        log_.count = 0;
        battle_begin(&battle, &log_);
        p += 5;
        unsigned turns = 0;
        while (*p >= '0' && *p <= '9' && battle.outcome == OUTCOME_NONE) {
            const unsigned move_slot = (unsigned)(*p - '0');
            replace_all(&battle);
            Action actions[BC_MAX_ACTIONS];
            unsigned count = 0;
            for (uint8_t side = 0; side < 2; ++side) {
                Position actors[BC_MAX_ACTIVE];
                const unsigned k = battle_collect_actors(&battle, side, actors);
                for (unsigned i = 0; i < k; ++i) {
                    if (side == 0 && actors[i].slot == 0) lead_action(&battle, actors[i], move_slot, &actions[count++]);
                    else battle_choose_at(&battle, actors[i], &actions[count++]);
                }
            }
            log_.count = 0;
            battle_run_turn(&battle, actions, count, &log_);
            ++turns;
            ++p;
            if (*p == '.') ++p;
        }
        replace_all(&battle);
        const Battler *lead = battle_at(&battle, (Position){0, 0});
        int ok = 1;
        for (unsigned s = 0; s < 5; ++s) ok &= lead->stat_stages[s] == want[s];
        printf("E1N id=%u kind=stage turns=%u ability=%u cls=%u hook_stat=%u gc=%d,%d,%d,%d,%d expansion=%d,%d,%d,%d,%d %s\n",
               id, turns, lead->entry->mon.ability.source, lead->entry->mon.ability.cls,
               lead->entry->mon.ability.count ? lead->entry->mon.ability.hooks[0].arg0 : 255, lead->stat_stages[0],
               lead->stat_stages[1], lead->stat_stages[2], lead->stat_stages[3], lead->stat_stages[4], want[0], want[1],
               want[2], want[3], want[4], ok ? "PASS" : "FAIL");
        return ok;
    }
    printf("E1N id=%u FAIL unknown kind\n", id);
    return 0;
}

int main(int argc, char **argv) {
    const unsigned min_cases = argc > 1 ? (unsigned)atoi(argv[1]) : 1;
    static char line[4096];
    static char cases[256][512];
    unsigned case_count = 0;
    while (fgets(line, sizeof line, stdin)) {
        const char *t;
        unsigned id = 0, v = 0;
        if ((t = strstr(line, "E1N_REQ "))) {
            field(t, "id=", &id);
            Request *r = find(id, 1);
            if (!r) return 2;
            field(t, "built=", &v);
            r->built = (int)v;
            field(t, "len=", &r->len);
        } else if ((t = strstr(line, "E1N_HEX "))) {
            unsigned off = 0;
            field(t, "id=", &id);
            field(t, "off=", &off);
            Request *r = find(id, 0);
            const char *h = strstr(t, "hex=");
            if (!r || !h) continue;
            h += 4;
            for (unsigned k = 0; hexval(h[2 * k]) >= 0 && hexval(h[2 * k + 1]) >= 0 && off + k < MAX_BYTES; ++k) {
                r->bytes[off + k] = (uint8_t)(hexval(h[2 * k]) << 4 | hexval(h[2 * k + 1]));
                ++r->got;
            }
        } else if ((t = strstr(line, "E1N_CASE ")) && case_count < 256) {
            strncpy(cases[case_count], t, sizeof cases[0] - 1);
            ++case_count;
        }
    }
    unsigned pass = 0;
    for (unsigned i = 0; i < case_count; ++i) pass += run_case(cases[i]) != 0;
    const int ok = case_count >= min_cases && pass == case_count;
    printf("E1N_SUMMARY cases=%u pass=%u fail=%u min=%u requests=%u %s\n", case_count, pass, case_count - pass, min_cases,
           request_count, ok ? "PASS" : "FAIL");
    return ok ? 0 : 1;
}
