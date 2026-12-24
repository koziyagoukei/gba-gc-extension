// M4-B1d-b GC Native check (docs/b1d-e7-design.md 17): runs, on this GC core,
// the requests the GBA exporter built (V24, generation 3, strict) for the E7
// cases of the Frontier test test/battle/gc_e7_native.c, and compares the
// result with the Expansion result printed beside each request. A test tool:
// no battle code changes.
//
//   build/battle-e7native MIN_CASES < frontier-test-output.txt
//
// Input lines (anywhere in a line; the test runner's prefixes are skipped):
//   E7N_EXP id=N built=B state=S gateBy=G version=V
//   E7N_REQ id=N built=B len=L        E7N_HEX id=N off=O hex=..
//   E7N_CASE id=N kind=dmg slot=S expect=D
//   E7N_CASE id=N kind=seq plan=PO.PO.. p=pp0,pp1,pp2,pp3,mask,atk,def o=... turns=T
//   E7N_CASE id=N kind=refuse
//   E7N_REQUESTS count=N              the number of requests the test built
// dmg: battle_damage of the player's lead, move slot S, on the foe's lead at
//      the 100% roll, no critical hit (the items' modifiers apply).
// seq: the turns of the plan. P / O: the lead's move slot (the command must
//      pass battle_validate_action, as the game accepted it), or F (the
//      core's own choice, battle_choose_at: Encore's move or Struggle). Then,
//      for each lead: the PP left, the slots it may select
//      (battle_move_choice.legal), Attack and Defense stages.
//      Before every selection the menu (battle_command_targets), the command
//      check (battle_validate_action), Struggle (battle_can_struggle) and the
//      AI (battle_choose_at, run on a copy) must agree with
//      battle_move_choice.
// refuse: the strict request must not start (battle_init != BI_OK).
// dmg and seq need a V24 request in which the exporter sent E7 (state 1).
// Exit 1 on any mismatch, a case without its request, fewer than MIN_CASES
// cases, or no action limit seen (no limit started, no move blocked, no
// Struggle, no choice lock). M4-B1e hardening, so that a reference that ran
// no turn cannot pass: a seq case must carry turns=T, T must be the plan's
// length and at least 1 (Expansion's count of completed turns); the test's
// E7N_REQUESTS count must be present and equal the requests read; a case or
// request id twice, or a test runner result line of a "GC E7 native" test
// that is not PASS (FAIL, INVALID, ERROR, CRASH, TIMEOUT, ASSUMPTION_FAIL),
// fails the run.

#include "battle_core.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_REQUESTS 128
#define MAX_BYTES 8192
#define E7_SENT 1  // FGC_E7_SENT

typedef struct {
    unsigned id, len, got, state, version;
    int built, exp;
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

// Totals over every case (the feature must be seen running).
static unsigned limit_starts, limit_ends, blocked, struggles, choice_locks, consistency_checks;

static void count_events(const EventLog *log) {
    for (unsigned i = 0; i < log->count; ++i) {
        limit_starts += log->events[i].kind == EV_LIMIT_START;
        limit_ends += log->events[i].kind == EV_LIMIT_END;
        blocked += log->events[i].kind == EV_MOVE_BLOCKED;
    }
}

// The four selection paths agree on `pos` (design 3.2: one rule).
static int consistent(unsigned id, unsigned turn, Position pos) {
    const Battler *mon = battle_at(&battle, pos);
    if (!mon || mon->fainted) return 1;
    const BattleMoveChoice c = battle_move_choice(&battle, mon);
    int ok = 1;
    for (unsigned m = 0; m < 4; ++m) {
        const int menu = battle_command_targets(&battle, pos, m) != 0;
        int command = 0;
        Action a = {.kind = ACT_MOVE, .user = pos, .move_slot = (uint8_t)m};
        for (uint8_t s = 0; s < 2 && !command; ++s)
            for (uint8_t slot = 0; slot < BC_MAX_ACTIVE && !command; ++slot) {
                a.target.pos = (Position){s, slot};
                command = battle_validate_action(&battle, &a);
            }
        const int legal = (c.runnable >> m) & 1;
        if (menu != legal || command != legal) {
            printf("E7N id=%u turn=%u side=%u slot=%u menu=%d command=%d choice=%d (legal %02x runnable %02x) MISMATCH\n",
                   id, turn, pos.side, m, menu, command, legal, c.legal, c.runnable);
            ok = 0;
        }
        if (c.limits[m] & BLIM_CHOICE) ++choice_locks;
    }
    const Action s = {.kind = ACT_STRUGGLE, .user = pos};
    if (battle_can_struggle(&battle, pos) != c.struggle || battle_validate_action(&battle, &s) != c.struggle) {
        printf("E7N id=%u turn=%u side=%u struggle=%d choice=%d MISMATCH\n", id, turn, pos.side,
               battle_can_struggle(&battle, pos), c.struggle);
        ok = 0;
    }
    // The AI, on a copy (its random number must not change the battle).
    static Battle copy;
    copy = battle;
    Action ai;
    battle_choose_at(&copy, pos, &ai);
    if (ai.kind == ACT_MOVE ? !((c.runnable >> ai.move_slot) & 1) : ai.kind == ACT_STRUGGLE ? !c.struggle : 0) {
        printf("E7N id=%u turn=%u side=%u ai kind=%d slot=%u not legal (runnable %02x)\n", id, turn, pos.side, ai.kind,
               ai.move_slot, c.runnable);
        ok = 0;
    }
    ++consistency_checks;
    return ok;
}

static int command(unsigned id, unsigned turn, Position pos, char how, Action *out) {
    if (how == 'F') {
        battle_choose_at(&battle, pos, out);
        struggles += out->kind == ACT_STRUGGLE;
        return out->kind == ACT_MOVE || out->kind == ACT_STRUGGLE;
    }
    Action a = {.kind = ACT_MOVE, .user = pos, .move_slot = (uint8_t)(how - '0')};
    for (uint8_t s = 0; s < BC_MAX_ACTIVE; ++s) {
        a.target.pos = (Position){(uint8_t)(1 - pos.side), s};
        if (battle_validate_action(&battle, &a)) {
            *out = a;
            return 1;
        }
        a.target.pos = (Position){pos.side, s};
        if (battle_validate_action(&battle, &a)) {
            *out = a;
            return 1;
        }
    }
    printf("E7N id=%u turn=%u side=%u slot=%c refused by the GC command check (the game accepted it)\n", id, turn,
           pos.side, how);
    return 0;
}

static int compare(unsigned id, const char *who, const Battler *mon, const int want[7]) {
    const BattleMoveChoice c = battle_move_choice(&battle, mon);
    const int got[7] = {mon->pp[0], mon->pp[1], mon->pp[2], mon->pp[3], c.legal, mon->stat_stages[BSTAT_ATK],
                        mon->stat_stages[BSTAT_DEF]};
    int ok = 1;
    for (unsigned k = 0; k < 7; ++k) ok &= got[k] == want[k];
    printf("E7N id=%u %s gc=%d,%d,%d,%d,%x,%d,%d expansion=%d,%d,%d,%d,%x,%d,%d %s\n", id, who, got[0], got[1], got[2],
           got[3], got[4], got[5], got[6], want[0], want[1], want[2], want[3], want[4], want[5], want[6],
           ok ? "PASS" : "FAIL");
    return ok;
}

static int run_case(const char *line) {
    unsigned id = 0, slot = 0, expect = 0;
    field(line, "id=", &id);
    const char *kind = strstr(line, "kind=");
    Request *r = find(id, 0);
    if (!kind) return 0;
    kind += 5;
    if (!r || !r->built || r->got != r->len || !battle_request_decode(r->bytes, r->len, &decoded)) {
        printf("E7N id=%u FAIL no complete request (built=%d len=%u got=%u)\n", id, r ? r->built : -1,
               r ? r->len : 0, r ? r->got : 0);
        return 0;
    }
    if (!(decoded.rules & RULE_STRICT_ABILITIES) || !(decoded.rules & RULE_STRICT_MOVES)) {
        printf("E7N id=%u FAIL request is not strict\n", id);
        return 0;
    }
    const int init = battle_init(&battle, &decoded, 1);
    if (!strncmp(kind, "refuse", 6)) {
        const int ok = init != BI_OK && r->exp && r->state != E7_SENT;
        printf("E7N id=%u kind=refuse version=%u state=%u init=%d (%s) %s\n", id, decoded.version, r->state, init,
               battle_init_error_name(init), ok ? "PASS" : "FAIL");
        return ok;
    }
    if (decoded.version != BATTLE_REQUEST_VERSION_ACTION_LIMITS || !r->exp || r->state != E7_SENT) {
        printf("E7N id=%u FAIL not a V24 request with E7 sent (version=%u state=%u)\n", id, decoded.version, r->state);
        return 0;
    }
    if (init != BI_OK) {
        printf("E7N id=%u FAIL strict battle_init=%d (%s)\n", id, init, battle_init_error_name(init));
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
        printf("E7N id=%u kind=dmg move=%u cat=%u item=%u foe_item=%u gc=%u expansion=%u %s\n", id,
               attacker->move_ids[slot], attacker->moves[slot].category, battle_held_item(attacker),
               battle_held_item(defender), got, expect, ok ? "PASS" : "FAIL");
        return ok;
    }
    if (!strncmp(kind, "seq", 3)) {
        int want_p[7], want_o[7];
        const char *p = strstr(line, "plan="), *wp = strstr(line, " p="), *wo = strstr(line, " o=");
        if (!p || !wp || !wo ||
            sscanf(wp + 3, "%d,%d,%d,%d,%d,%d,%d", &want_p[0], &want_p[1], &want_p[2], &want_p[3], &want_p[4],
                   &want_p[5], &want_p[6]) != 7 ||
            sscanf(wo + 3, "%d,%d,%d,%d,%d,%d,%d", &want_o[0], &want_o[1], &want_o[2], &want_o[3], &want_o[4],
                   &want_o[5], &want_o[6]) != 7) {
            printf("E7N id=%u FAIL bad case line\n", id);
            return 0;
        }
        log_.count = 0;
        battle_begin(&battle, &log_);
        count_events(&log_);
        p += 5;
        unsigned planned = 0, expansion_turns = 0;
        for (const char *q = p; q[0] && q[1] && q[0] != ' '; q += q[2] == '.' ? 3 : 2) ++planned;
        if (!field(line, " turns=", &expansion_turns) || planned == 0 || expansion_turns != planned) {
            printf("E7N id=%u FAIL the plan has %u turns, Expansion played %u (turns= %s)\n", id, planned,
                   expansion_turns, strstr(line, " turns=") ? "given" : "missing");
            return 0;
        }
        unsigned turns = 0;
        int ok = 1;
        const unsigned starts0 = limit_starts, blocked0 = blocked;
        while (p[0] && p[1] && p[0] != ' ' && battle.outcome == OUTCOME_NONE) {
            const Position lead = {0, 0}, foe = {1, 0};
            Action actions[2];
            ok &= consistent(id, turns + 1, lead);
            ok &= consistent(id, turns + 1, foe);
            if (!command(id, turns + 1, lead, p[0], &actions[0]) || !command(id, turns + 1, foe, p[1], &actions[1])) {
                ok = 0;
                break;
            }
            log_.count = 0;
            battle_run_turn(&battle, actions, 2, &log_);
            count_events(&log_);
            ++turns;
            p += 2;
            if (*p == '.') ++p;
        }
        if (turns != planned) {
            printf("E7N id=%u FAIL the GC played %u of %u turns\n", id, turns, planned);
            ok = 0;
        }
        if (battle.outcome != OUTCOME_NONE) {
            printf("E7N id=%u FAIL the battle ended after %u turns\n", id, turns);
            ok = 0;
        }
        printf("E7N id=%u kind=seq turns=%u limit_starts=%u blocked=%u\n", id, turns, limit_starts - starts0,
               blocked - blocked0);
        ok &= compare(id, "player", battle_at(&battle, (Position){0, 0}), want_p);
        ok &= compare(id, "foe", battle_at(&battle, (Position){1, 0}), want_o);
        return ok;
    }
    printf("E7N id=%u FAIL unknown kind\n", id);
    return 0;
}

int main(int argc, char **argv) {
    const unsigned min_cases = argc > 1 ? (unsigned)atoi(argv[1]) : 1;
    static char line[4096];
    static char cases[256][512];
    unsigned case_count = 0, announced = 0, duplicates = 0, bad_results = 0;
    int have_announced = 0;
    static const char *const bad[] = {"FAIL", "INVALID", "ERROR", "CRASH", "TIMEOUT"};
    while (fgets(line, sizeof line, stdin)) {
        const char *t;
        unsigned id = 0, v = 0;
        if (strstr(line, "GC E7 native") && !strstr(line, "E7N_"))
            for (unsigned k = 0; k < sizeof bad / sizeof bad[0]; ++k)
                if (strstr(line, bad[k])) {
                    printf("E7N FAIL test runner result: %s", line);
                    ++bad_results;
                    break;
                }
        if ((t = strstr(line, "E7N_REQUESTS "))) {
            have_announced = field(t, "count=", &announced);
        } else if ((t = strstr(line, "E7N_EXP "))) {
            field(t, "id=", &id);
            if (find(id, 0)) {
                printf("E7N id=%u FAIL request printed twice\n", id);
                ++duplicates;
            }
            Request *r = find(id, 1);
            if (!r) return 2;
            r->exp = 1;
            field(t, "state=", &r->state);
            field(t, "version=", &r->version);
        } else if ((t = strstr(line, "E7N_REQ "))) {
            field(t, "id=", &id);
            Request *r = find(id, 1);
            if (!r) return 2;
            field(t, "built=", &v);
            r->built = (int)v;
            field(t, "len=", &r->len);
        } else if ((t = strstr(line, "E7N_HEX "))) {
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
        } else if ((t = strstr(line, "E7N_CASE ")) && case_count < 256) {
            unsigned other = 0;
            field(t, "id=", &id);
            for (unsigned i = 0; i < case_count; ++i)
                if (field(cases[i], "id=", &other) && other == id) {
                    printf("E7N id=%u FAIL case printed twice\n", id);
                    ++duplicates;
                }
            strncpy(cases[case_count], t, sizeof cases[0] - 1);
            ++case_count;
        }
    }
    unsigned pass = 0;
    for (unsigned i = 0; i < case_count; ++i) pass += run_case(cases[i]) != 0;
    const int seen = limit_starts && limit_ends && blocked && struggles && choice_locks && consistency_checks;
    const int counted = have_announced && announced == request_count;
    if (!counted)
        printf("E7N FAIL E7N_REQUESTS %s%u, %u requests read\n", have_announced ? "count=" : "missing ",
               announced, request_count);
    const int ok = case_count >= min_cases && pass == case_count && seen && counted && !duplicates && !bad_results;
    printf("E7N_SUMMARY cases=%u pass=%u fail=%u min=%u requests=%u limit_starts=%u limit_ends=%u blocked=%u "
           "struggles=%u choice_locked_slots=%u consistency_checks=%u %s\n",
           case_count, pass, case_count - pass, min_cases, request_count, limit_starts, limit_ends, blocked, struggles,
           choice_locks, consistency_checks, ok ? "PASS" : "FAIL");
    return ok ? 0 : 1;
}
