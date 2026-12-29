// M4-B1m investigation (docs/b1m-v26-migration-design.md): the requests the
// ordinary entries send today and the explicit V26 requests of the same
// Pokemon, as Frontier test/battle/gc_b1m_entry_requests.c prints them, read
// and played on this GC core. Nothing here is a verdict on the core.
//
//   tools/b1m-entry-compare.sh LOG
//
// For each battle id, kind A (now, or v12 for a team) and kind B (v26):
//   B1M_SENT   what one request carries: every Pokemon's ability class, item
//              class and the moves the GC cannot run
//   B1M_INIT   what battle_init answers
//   B1M_AI     the first command of both sides, asked of both battles in the
//              same start state with the same seed: how often it is the same
//   B1M_SAME   the commands of A given to B with the same seed, turn by turn:
//              how many battles have the same events to the end, and what the
//              first different event was
//   B1M_PLAY   each played by the GC's AI on both sides: results, turns
// Exit 1: a request cut short, nothing read, or a battle that did not run.

#include "battle_core.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { MAX_BYTES = 8192, MAX_REQUESTS = 1200, SEEDS = 200, TURNS = 60, KINDS = 4, EVENT_KINDS = 80 };
static const char *const kinds[KINDS] = {"now", "v12", "v26", "strict"};

typedef struct { unsigned id, kind, len, got; bool built; uint8_t *bytes; } Request;
static Request requests[MAX_REQUESTS];
static unsigned request_count, bad;
static unsigned first_diff[EVENT_KINDS + 1];

static Request *find(unsigned id, unsigned kind) {
    for (unsigned i = 0; i < request_count; ++i)
        if (requests[i].id == id && requests[i].kind == kind) return &requests[i];
    return NULL;
}
static unsigned kind_of(const char *line) {
    const char *p = strstr(line, "kind=");
    for (unsigned k = 0; p && k < KINDS; ++k) {
        const size_t n = strlen(kinds[k]);
        if (!strncmp(p + 5, kinds[k], n) && (p[5 + n] == ' ' || p[5 + n] == '\n')) return k;
    }
    return KINDS;
}
static bool load(const Request *r, BattleRequest *out) {
    if (!r || !r->built) return false;
    if (r->got == r->len && battle_request_decode(r->bytes, r->len, out)) return true;
    printf("B1M id=%u kind=%s FAIL not a whole request (%u of %u)\n", r->id, kinds[r->kind], r->got, r->len);
    ++bad;
    return false;
}

static void sent(const Request *r, const BattleRequest *q) {
    static const char *const ability[] = {"none", "UNSUPPORTED", "run"}, *const item[] = {"none", "UNSUPPORTED", "run"};
    for (unsigned side = 0; side < 2; ++side)
        for (unsigned k = 0; k < (side ? q->opponent_count : q->player_count); ++k) {
            const BattleEntry *e = side ? &q->opponent[k] : &q->player[k];
            printf("B1M_SENT id=%u kind=%s version=%u rules=%04x mon=%u/%u species=%u level=%u ability=%u:%s item=%u:%s moves=",
                   r->id, kinds[r->kind], q->version, q->rules, side, k, e->record.species, e->record.level, e->record.ability,
                   q->rules & RULE_IGNORE_ABILITIES ? "OFF" : ability[e->mon.ability.cls % 3], e->record.held_item,
                   q->rules & RULE_IGNORE_ITEMS ? (e->record.held_item ? "OFF" : "none") : item[e->mon.item.cls % 3]);
            for (unsigned m = 0; m < 4; ++m)
                if (e->record.moves[m])
                    printf("%s%u:%s", m ? "," : "", e->record.moves[m], battle_move_supported(q, &e->mon.moves[m]) ? "run" : "no");
            printf("\n");
        }
}

static unsigned commands(Battle *b, Action *actions) {
    Position at[BC_MAX_ACTIVE];
    unsigned n = 0;
    for (uint8_t side = 0; side < 2; ++side) {
        const unsigned actors = battle_collect_actors(b, side, at);
        for (unsigned k = 0; k < actors; ++k) battle_choose_at(b, at[k], &actions[n++]);
    }
    return n;
}
static bool same_action(const Action *a, const Action *b) {
    return a->kind == b->kind && a->user.side == b->user.side && a->user.slot == b->user.slot &&
           a->rotation == b->rotation && (a->kind != ACT_MOVE || (a->move_slot == b->move_slot &&
           !memcmp(&a->target, &b->target, sizeof a->target)));
}
// The next forced send-out (first Pokemon that can go), or none. A V6 to V26
// pivot of either side likewise.
static bool send_out(Battle *b, EventLog *log) {
    Position pos;
    if (b->outcome != OUTCOME_NONE) return false;
    if (battle_pending_pivot(b, &pos)) {
        const uint8_t mask = battle_switch_mask(b, pos);
        for (uint8_t i = 0; i < BATTLE_MAX_PER_SIDE; ++i)
            if ((mask >> i & 1) && battle_resume_pivot(b, i, log)) return true;
    } else if (battle_pending_replacement(b, &pos)) {
        for (uint8_t i = 0; i < BATTLE_MAX_PER_SIDE; ++i)
            if (battle_replace(b, pos, i, log)) return true;
    }
    return false;
}

static BattleRequest qa, qb;
static Battle a, b;
static EventLog la, lb;

// 0: the same events, else 1 + the kind of the first different one of B (or A).
static unsigned compare(void) {
    for (unsigned i = 0; i < la.count || i < lb.count; ++i) {
        if (i >= lb.count) return 1u + la.events[i].kind;
        if (i >= la.count) return 1u + lb.events[i].kind;
        const BattleEvent *x = &la.events[i], *y = &lb.events[i];
        if (x->kind != y->kind) return 1u + y->kind;
        if (x->amount != y->amount || x->hp_after != y->hp_after || x->move_id != y->move_id || x->condition != y->condition ||
            memcmp(&x->user, &y->user, sizeof x->user) || memcmp(&x->target, &y->target, sizeof x->target))
            return 1u + y->kind;
    }
    return 0;
}

static void same_commands(unsigned id, const char *ka, const char *kb) {
    unsigned same = 0, differs = 0, illegal = 0, first_turn = 0, asked = 0, agreed = 0, turns = 0;
    memset(first_diff, 0, sizeof first_diff);
    for (uint32_t seed = 1; seed <= SEEDS; ++seed) {
        if (battle_init(&a, &qa, seed) != BI_OK || battle_init(&b, &qb, seed) != BI_OK) return;
        unsigned diff = 0;
        bool stopped = false;
        la.count = lb.count = 0;
        battle_begin(&a, &la);
        battle_begin(&b, &lb);
        {   // the first commands, without touching either battle
            static Battle xa, xb;
            Action pa[BC_MAX_ACTIONS], pb[BC_MAX_ACTIONS];
            xa = a, xb = b, xb.rng = xa.rng;
            const unsigned na = commands(&xa, pa), nb = commands(&xb, pb);
            for (unsigned i = 0; i < na && i < nb; ++i) ++asked, agreed += same_action(&pa[i], &pb[i]);
        }
        // The notices at the start (what is not simulated) are not the battle: from here on only the turns.
        while (a.outcome == OUTCOME_NONE && a.turn < TURNS && !diff && !stopped) {
            Action actions[BC_MAX_ACTIONS];
            const unsigned n = commands(&a, actions);
            b.rng = a.rng;  // the choice drew from A only
            for (unsigned i = 0; i < n; ++i) {
                Action forced;
                stopped |= !battle_forced_action(&b, actions[i].user, &forced) && !battle_validate_action(&b, &actions[i]);
            }
            if (stopped) break;
            la.count = lb.count = 0;
            battle_run_turn(&a, actions, n, &la);
            battle_run_turn(&b, actions, n, &lb);
            ++turns;
            diff = compare();
            bool more = true;
            while (!diff && more) {
                la.count = lb.count = 0;
                more = send_out(&a, &la);
                if (send_out(&b, &lb) != more) diff = 1u + EV_SEND_OUT;
                else if (more) diff = compare();
            }
        }
        if (stopped) ++illegal, first_turn += a.turn + 1u;
        else if (diff) ++differs, first_turn += a.turn, ++first_diff[diff <= EVENT_KINDS ? diff : 0];
        else ++same;
    }
    printf("B1M_AI id=%u %s/%s seeds=%u commands=%u same=%u\n", id, ka, kb, (unsigned)SEEDS, asked, agreed);
    printf("B1M_SAME id=%u %s/%s seeds=%u same=%u differs=%u illegal=%u turns=%u mean_first_turn=%.1f first=", id, ka, kb,
           (unsigned)SEEDS, same, differs, illegal, turns, differs + illegal ? (double)first_turn / (differs + illegal) : 0.0);
    for (unsigned k = 1; k <= EVENT_KINDS; ++k)
        if (first_diff[k]) printf("%u:%u,", k - 1, first_diff[k]);
    printf("\n");
}

static void play(unsigned id, unsigned kind, const BattleRequest *q) {
    unsigned results[8] = {0}, turns = 0, struggles = 0, events = 0, open = 0, longest = 0;
    unsigned moves = 0, failed = 0, ability = 0, item = 0;
    for (uint32_t seed = 1; seed <= SEEDS; ++seed) {
        const int init = battle_init(&a, q, seed);
        if (seed == 1) printf("B1M_INIT id=%u kind=%s init=%d (%s)\n", id, kinds[kind], init, battle_init_error_name(init));
        if (init != BI_OK) return;
        la.count = 0;
        battle_begin(&a, &la);
        while (a.outcome == OUTCOME_NONE && a.turn < TURNS) {
            Action actions[BC_MAX_ACTIONS];
            const unsigned n = commands(&a, actions), turn = a.turn;
            for (unsigned i = 0; i < n; ++i) struggles += actions[i].kind == ACT_STRUGGLE;
            la.count = 0;
            battle_run_turn(&a, actions, n, &la);
            do {
                for (unsigned i = 0; i < la.count; ++i) {
                    const unsigned k = la.events[i].kind;
                    ++events;
                    moves += k == EV_MOVE_USED, failed += k == EV_FAIL;
                    ability += k == EV_ABILITY || k == EV_ABILITY_BLOCK || k == EV_ABILITY_DAMAGE;
                    item += k == EV_ITEM_HEAL || k == EV_ITEM_DAMAGE || k == EV_ITEM_CURE || k == EV_ITEM_ENDURE || k == EV_ITEM_CONSUMED;
                }
                la.count = 0;
            } while (send_out(&a, &la));
            if (a.outcome == OUTCOME_NONE && a.turn == turn) {
                printf("B1M id=%u kind=%s seed=%u FAIL the turn did not end\n", id, kinds[kind], (unsigned)seed);
                ++bad;
                return;
            }
        }
        open += a.outcome == OUTCOME_NONE;
        ++results[a.outcome & 7];
        turns += a.turn;
        if (a.turn > longest) longest = a.turn;
    }
    printf("B1M_PLAY id=%u kind=%s seeds=%u win=%u lose=%u draw=%u unfinished=%u other=%u mean_turns=%.2f longest=%u moves=%u "
           "failed=%u struggles=%u ability_events=%u item_events=%u\n", id, kinds[kind], (unsigned)SEEDS, results[OUTCOME_WIN],
           results[OUTCOME_LOSE], results[OUTCOME_DRAW], open,
           (unsigned)SEEDS - results[OUTCOME_WIN] - results[OUTCOME_LOSE] - results[OUTCOME_DRAW] - open,
           (double)turns / SEEDS, longest, moves, failed, struggles, ability, item);
    if (!events) ++bad;
}

int main(void) {
    static char line[4096];
    unsigned built = 0, pairs = 0;
    while (fgets(line, sizeof line, stdin)) {
        const char *req = strstr(line, "B1M_REQ id="), *hex = strstr(line, "B1M_HEX id=");
        const unsigned kind = kind_of(line);
        if (req) {
            const char *l = strstr(req, " len=");
            if (kind == KINDS || !l || request_count == MAX_REQUESTS) return 2;
            Request *r = &requests[request_count++];
            r->id = (unsigned)atoi(req + 11), r->kind = kind, r->built = strstr(req, "built=1") != NULL;
            r->len = (unsigned)atoi(l + 5), r->bytes = r->built ? calloc(1, MAX_BYTES) : NULL;
            if (r->len > MAX_BYTES) return 2;
        } else if (hex) {
            Request *r = find((unsigned)atoi(hex + 11), kind);
            const char *h = strstr(hex, "hex="), *o = strstr(hex, "off=");
            unsigned v;
            if (!r || !h || !o || !r->bytes || (unsigned)atoi(o + 4) != r->got) return 2;
            for (h += 4; r->got < r->len && sscanf(h, "%2x", &v) == 1; h += 2) r->bytes[r->got++] = (uint8_t)v;
        }
    }
    for (unsigned i = 0; i < request_count; ++i) {
        const Request *r = &requests[i];
        static BattleRequest q;
        if (!load(r, &q)) {
            if (!r->built) printf("B1M_INIT id=%u kind=%s not built by the exporter\n", r->id, kinds[r->kind]);
            continue;
        }
        ++built;
        if (r->kind != 3) sent(r, &q);
        play(r->id, r->kind, &q);
    }
    for (unsigned i = 0; i < request_count; ++i) {
        const Request *r = &requests[i];
        if (r->kind > 1 || !load(r, &qa) || !load(find(r->id, 2), &qb)) continue;
        ++pairs;
        same_commands(r->id, kinds[r->kind], "v26");
    }
    printf("B1M_SUMMARY requests=%u built=%u pairs=%u bad=%u\n", request_count, built, pairs, bad);
    return built && pairs && !bad ? 0 : 1;
}
