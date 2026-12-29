// M4-B1n (docs/b1n-rental-battle.md): the requests of the Cube Tester's rental
// battle, as Frontier test/battle/gc_rental_battle.c prints them (made by the
// code the reception runs), on this GC core; and the battles of
// gc_rental_native.c (the Expansion result) beside them. A test tool: no
// battle code changes. tools/rental-check.sh builds and runs it.
//
//   battle-b1n [-out FILE] < frontier-test-output.txt
//
// accept  Every one of the 360 battles (120 ordered choices of three out of
//         six, three foe teams) is there once, whole, V26 with every strict
//         rule, holds the Pokemon asked for in the order asked for, and starts
//         (BI_OK). Missing, twice, not built and refused are counted apart.
// refuse  The same request with one ability, one move or one item marked as
//         not simulated, on either side, does not start: BI_UNSUPPORTED_*.
// play    Each battle played by the GC's AI on both sides with PLAY_SEEDS
//         seeds to its end: results, and how often the limits and the recovery
//         moves took effect (a move in a team is not an effect).
// damage  B1N_DMG: the strongest and the weakest hit of Expansion are the
//         strongest and the weakest of DAMAGE_SEEDS seeds here.
// plans   B1N_PLAN: some seed gives, turn by turn, exactly the HP, status, item, PP,
//         stages and legal moves that Expansion left after 1, 2 .. turns.
// -out writes every request as "id hex" for tools/rental_log.py.
// Exit 1 on any failure, or when a part had nothing to check.

#include "battle_core.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { FIRST = 10000, IDS = 3000, MAX_BYTES = 8192, RENTALS = 6, TEAM = 3, FOES = 3, WANT = 360, PLAY_SEEDS = 50, TURNS = 200,
       DAMAGE_SEEDS = 600, PLAN_SEEDS = 6000000, MAX_DAMAGE = 1024, MAX_CUTS = 64,
       RULES = RULE_NO_GIMMICKS | RULE_NO_CRITICAL_HITS | RULE_SUPPORTED_MOVES_ONLY | RULE_STRICT_ABILITIES | RULE_STRICT_MOVES |
               RULE_STRICT_ITEMS };

typedef struct { unsigned seen, built, len, got; uint8_t *bytes; } Request;
static Request requests[IDS];
typedef struct { int seen, species, ability, item, moves[4]; } Set;
static Set rentals[RENTALS], foes[FOES][TEAM];
typedef struct { int side, user, foe, other, slot, move, roll, damage; } Damage;
static Damage damages[MAX_DAMAGE];
static unsigned damage_count;
typedef struct { int seen, hp, status, item, pp[4]; } MonState;
typedef struct { int seen, slot, legal, stages[5]; } PosState;
typedef struct { int id, req, turns, played; char acts[16]; MonState mon[2][TEAM]; PosState pos[2]; } Cut;
static Cut cuts[MAX_CUTS];
static unsigned cut_count;
static unsigned bad;

static BattleRequest q;
static Battle b;
static EventLog events;

static int number(const char *line, const char *key) {
    const char *p = strstr(line, key);
    return p ? (int)strtol(p + strlen(key), NULL, 10) : -9999;
}
static int numbers(const char *line, const char *key, int *out, int n) {
    const char *p = strstr(line, key);
    if (!p) return 0;
    p += strlen(key);
    for (int i = 0; i < n; ++i) {
        char *end;
        out[i] = (int)strtol(p, &end, 10);
        if (end == p) return 0;
        p = *end == ',' ? end + 1 : end;
    }
    return 1;
}
static Cut *cut_of(int id) {
    for (unsigned i = 0; i < cut_count; ++i)
        if (cuts[i].id == id) return &cuts[i];
    if (cut_count == MAX_CUTS) return NULL;
    cuts[cut_count].id = id;
    return &cuts[cut_count++];
}

static int read_input(void) {
    static char line[4096];
    while (fgets(line, sizeof line, stdin)) {
        const char *p = strstr(line, "B1N_");
        if (!p) continue;
        const int id = number(p, " id="), index = id - FIRST;
        if (!strncmp(p, "B1N_REQ ", 8)) {
            if (index < 0 || index >= IDS) return 0;
            Request *r = &requests[index];
            if (r->seen++) continue;  // counted
            r->built = number(p, " built=") == 1;
            r->len = (unsigned)number(p, " len=");
            if (r->len > MAX_BYTES) return 0;
            r->bytes = calloc(1, MAX_BYTES);
        } else if (!strncmp(p, "B1N_HEX ", 8)) {
            const char *h = strstr(p, "hex=");
            unsigned v;
            if (index < 0 || index >= IDS || !h) return 0;
            Request *r = &requests[index];
            if (r->seen != 1 || (unsigned)number(p, " off=") != r->got) continue;  // twice, or not whole: found below
            for (h += 4; r->got < r->len && sscanf(h, "%2x", &v) == 1; h += 2) r->bytes[r->got++] = (uint8_t)v;
        } else if (!strncmp(p, "B1N_SET ", 8)) {
            const int foe = number(p, " foe="), team = number(p, " team="), i = number(p, " index=");
            if (team < 0 || team >= FOES || i < 0 || i >= (foe ? TEAM : RENTALS)) return 0;
            Set *s = foe ? &foes[team][i] : &rentals[i];
            *s = (Set){1, number(p, " species="), number(p, " ability="), number(p, " item="), {0}};
            if (!numbers(p, " moves=", s->moves, 4)) return 0;
        } else if (!strncmp(p, "B1N_DMG ", 8)) {
            if (damage_count == MAX_DAMAGE) return 0;
            damages[damage_count++] = (Damage){number(p, " side="), number(p, " user="), number(p, " foe="), number(p, " other="),
                                               number(p, " slot="), number(p, " move="), number(p, " roll="), number(p, " damage=")};
        } else if (!strncmp(p, "B1N_MON ", 8) || !strncmp(p, "B1N_POS ", 8) || !strncmp(p, "B1N_PLAN ", 9)) {
            Cut *c = cut_of(id);
            const int side = number(p, " side="), slot = number(p, " slot=");
            if (!c) return 0;
            if (p[5] == 'L') {
                c->req = number(p, " req="), c->turns = number(p, " turns="), c->played = number(p, " played=");
                const char *a = strstr(p, " acts=");
                if (!a || sscanf(a, " acts=%15s", c->acts) != 1) return 0;
            } else if (side < 0 || side > 1 || slot < 0 || slot >= TEAM) {
                return 0;
            } else if (p[4] == 'M') {
                MonState *m = &c->mon[side][slot];
                *m = (MonState){1, number(p, " hp="), number(p, " status="), number(p, " item="), {0}};
                if (!numbers(p, " pp=", m->pp, 4)) return 0;
            } else {
                PosState *s = &c->pos[side];
                *s = (PosState){1, slot, number(p, " legal="), {0}};
                if (!numbers(p, " stages=", s->stages, 5)) return 0;
            }
        }
    }
    return 1;
}

static int decode(unsigned index) {
    const Request *r = &requests[index];
    return r->seen && r->built && r->len && r->got == r->len && battle_request_decode(r->bytes, r->len, &q);
}

// ----------------------------------------------------------------- accept

static int same_set(const BattleEntry *e, const Set *s) {
    int ok = s->seen && e->record.species == s->species && e->record.ability == s->ability && e->record.held_item == s->item &&
             e->record.level == 50;
    for (unsigned m = 0; m < 4; ++m) ok &= e->record.moves[m] == s->moves[m];
    return ok;
}

static void accept(void) {
    unsigned present = 0, missing = 0, twice = 0, not_built = 0, broken = 0, other = 0, refused = 0, accepted = 0, stray = 0;
    for (unsigned index = 0; index < IDS; ++index) {
        const unsigned foe = index / 1000, d[TEAM] = {index / 100 % 10, index / 10 % 10, index % 10};
        const int wanted = d[0] < RENTALS && d[1] < RENTALS && d[2] < RENTALS && d[0] != d[1] && d[0] != d[2] && d[1] != d[2];
        const Request *r = &requests[index];
        if (!wanted) {
            stray += r->seen != 0;
            continue;
        }
        if (!r->seen) {
            ++missing;
            continue;
        }
        ++present;
        twice += r->seen > 1;
        if (!r->built) {
            ++not_built;
            continue;
        }
        if (!decode(index)) {
            ++broken;
            continue;
        }
        int ok = q.version == BATTLE_REQUEST_VERSION_RECOVERY && q.rules == RULES && q.format == BATTLE_FORMAT_SINGLE &&
                 q.player_count == TEAM && q.opponent_count == TEAM;
        for (unsigned i = 0; ok && i < TEAM; ++i) ok = same_set(&q.player[i], &rentals[d[i]]) && same_set(&q.opponent[i], &foes[foe][i]);
        other += !ok;
        const int init = battle_init(&b, &q, 1);
        if (init != BI_OK) {
            ++refused;
            printf("B1N id=%u refused %d (%s)\n", FIRST + index, init, battle_init_error_name(init));
        } else {
            accepted += ok;
        }
    }
    const int good = present == WANT && accepted == WANT && !twice && !stray;
    printf("B1N_ACCEPT want=%u present=%u missing=%u twice=%u stray=%u not_built=%u not_whole=%u not_as_asked=%u refused=%u accepted=%u %s\n",
           (unsigned)WANT, present, missing, twice, stray, not_built, broken, other, refused, accepted, good ? "PASS" : "FAIL");
    bad += !good;
}

// ----------------------------------------------------------------- refuse

static void refuse(void) {
    static const char *const what[] = {"ability", "move", "item"};
    static const int want[] = {BI_UNSUPPORTED_ABILITY, BI_UNSUPPORTED_MOVE, BI_UNSUPPORTED_ITEM};
    unsigned held = 0, tried = 0;
    for (unsigned side = 0; side < 2; ++side)
        for (unsigned i = 0; i < TEAM; ++i)
            for (unsigned w = 0; w < 3; ++w) {
                unsigned index = 0;
                while (index < IDS && !decode(index)) ++index;
                if (index == IDS) break;
                BattleMon *m = side ? &q.opponent[i].mon : &q.player[i].mon;
                if (w == 0) m->ability.cls = BACLASS_UNSUPPORTED, m->ability.count = 0;
                if (w == 1) m->moves[i].unsupported = 1;
                if (w == 2) m->item.cls = BICLASS_UNSUPPORTED, m->item.count = 0;
                const int init = battle_init(&b, &q, 1);
                ++tried;
                held += init == want[w];
                if (init != want[w]) printf("B1N refuse side=%u i=%u %s: %d (%s)\n", side, i, what[w], init, battle_init_error_name(init));
            }
    printf("B1N_REFUSE tried=%u held=%u %s\n", tried, held, tried == 18 && held == tried ? "PASS" : "FAIL");
    bad += tried != 18 || held != tried;
}

// ----------------------------------------------------------------- play

enum { ROOST = 355, PAIN_SPLIT = 220, LEECH_SEED = 73, REST = 156, SLEEP_TALK = 214, RECOVER = 105 };
enum { E_TAUNT, E_DISABLE, E_BLOCKED, E_LOCKED, E_ROOST, E_SPLIT, E_SEED, E_REST, E_TALK, E_BERRY, EFFECTS };
static const char *const effect_names[EFFECTS] = {"taunt", "disable", "blocked", "choice_locked", "roost", "pain_split", "leech_seed",
                                                  "rest", "sleep_talk_called", "item_used_up"};
static unsigned effects[EFFECTS];

static void count(void) {
    for (unsigned i = 0; i < events.count; ++i) {
        const BattleEvent *e = &events.events[i], *n = i + 1 < events.count ? e + 1 : NULL;
        effects[E_TAUNT] += e->kind == EV_LIMIT_START && e->condition == BLIMIT_TAUNT;
        effects[E_DISABLE] += e->kind == EV_LIMIT_START && e->condition == BLIMIT_DISABLE;
        effects[E_BLOCKED] += e->kind == EV_MOVE_BLOCKED;
        effects[E_ROOST] += e->kind == EV_HEAL && e->move_id == ROOST;
        effects[E_SPLIT] += e->kind == EV_HP_SHARE && e->stage;
        effects[E_SEED] += e->kind == EV_RESIDUAL && e->move_id == LEECH_SEED;
        effects[E_REST] += e->kind == EV_HEAL && e->move_id == REST;
        effects[E_TALK] += e->kind == EV_MOVE_USED && e->move_id == SLEEP_TALK && n && n->kind == EV_MOVE_USED &&
                           n->user.side == e->user.side;
        effects[E_BERRY] += e->kind == EV_ITEM_CONSUMED;
    }
}
static int send_out(void) {
    Position pos;
    if (b.outcome != OUTCOME_NONE) return 0;
    const int pivot = battle_pending_pivot(&b, &pos);
    if (!pivot && !battle_pending_replacement(&b, &pos)) return 0;
    for (uint8_t i = 0; i < TEAM; ++i)
        if (pivot ? (battle_switch_mask(&b, pos) >> i & 1) && battle_resume_pivot(&b, i, &events) : battle_replace(&b, pos, i, &events))
            return 1;
    return 0;
}
static void play(void) {
    unsigned results[8] = {0}, battles = 0, turns = 0, open = 0;
    for (unsigned index = 0; index < IDS; ++index) {
        if (!decode(index)) continue;
        for (uint32_t seed = 1; seed <= PLAY_SEEDS; ++seed) {
            if (battle_init(&b, &q, seed * 7919u + index) != BI_OK) break;
            ++battles;
            events.count = 0;
            battle_begin(&b, &events);
            while (b.outcome == OUTCOME_NONE && b.turn < TURNS) {
                Action a[2];
                const unsigned turn = b.turn;
                for (uint8_t side = 0; side < 2; ++side) {
                    const Battler *x = battle_at(&b, (Position){side, 0});
                    effects[E_LOCKED] += x->vol.choice_move != 0;
                    battle_choose_at(&b, (Position){side, 0}, &a[side]);
                }
                events.count = 0;
                battle_run_turn(&b, a, 2, &events);
                do count(), events.count = 0;
                while (send_out());
                if (b.outcome == OUTCOME_NONE && b.turn == turn) break;
            }
            open += b.outcome == OUTCOME_NONE;
            ++results[b.outcome & 7];
            turns += b.turn;
        }
    }
    int ok = battles == WANT * PLAY_SEEDS && !open;
    printf("B1N_EFFECTS");
    for (unsigned e = 0; e < EFFECTS; ++e) printf(" %s=%u", effect_names[e], effects[e]), ok &= effects[e] != 0;
    printf("\nB1N_PLAY battles=%u win=%u lose=%u draw=%u unfinished=%u mean_turns=%.2f %s\n", battles, results[OUTCOME_WIN],
           results[OUTCOME_LOSE], results[OUTCOME_DRAW], open, battles ? (double)turns / battles : 0, ok ? "PASS" : "FAIL");
    bad += !ok;
}

// ----------------------------------------------------------------- damage

static unsigned index_with(int foe, int rental) {
    return (unsigned)(foe * 1000 + rental * 100 + (rental == 0 ? 1 : 0) * 10 + (rental <= 1 ? 2 : 1));
}
static void damage(void) {
    unsigned compared = 0, differ = 0;
    for (unsigned k = 0; k < damage_count; ++k) {
        const Damage *d = &damages[k];
        const int rental = d->side ? d->other : d->user, foe = d->side ? d->user : d->other;
        if (!decode(index_with(d->foe, rental))) {
            ++differ;
            continue;
        }
        q.opponent[0] = q.opponent[foe];
        q.player_count = q.opponent_count = 1;
        BattleEntry *user = d->side ? &q.opponent[0] : &q.player[0], *other = d->side ? &q.player[0] : &q.opponent[0];
        user->record.speed = 999, other->record.speed = 1;
        user->record.hp = user->record.max_hp = other->record.hp = other->record.max_hp = 999;
        if (user->record.moves[d->slot] != d->move) {
            ++differ;
            continue;
        }
        int low = 9999, high = -1;
        for (uint32_t seed = 1; seed <= DAMAGE_SEEDS; ++seed) {
            if (battle_init(&b, &q, seed * 2654435761u) != BI_OK) break;
            Action a[2];
            events.count = 0;
            battle_begin(&b, &events);
            const uint8_t side = (uint8_t)d->side;
            a[0] = (Action){.kind = ACT_MOVE, .user = {side, 0}, .move_slot = (uint8_t)d->slot, .target = {{1 - side, 0}}};
            battle_choose_at(&b, (Position){1 - side, 0}, &a[1]);
            events.count = 0;
            battle_run_turn(&b, a, 2, &events);
            // The user's hit before the other has moved.
            for (unsigned i = 0; i < events.count; ++i) {
                const BattleEvent *e = &events.events[i];
                if (e->kind == EV_MOVE_USED && e->user.side != side) break;
                if (e->kind != EV_DAMAGE || e->user.side != side) continue;
                if (e->amount < low) low = e->amount;
                if (e->amount > high) high = e->amount;
                break;
            }
        }
        const int here = high < 0 ? 0 : d->roll ? low : high;
        ++compared;
        if (here != d->damage) {
            ++differ;
            printf("B1N damage side=%d user=%d foe=%d other=%d move=%d roll=%d expansion=%d gc=%d\n", d->side, d->user, d->foe,
                   d->other, d->move, d->roll, d->damage, here);
        }
    }
    printf("B1N_DAMAGE lines=%u compared=%u differ=%u %s\n", damage_count, compared, differ, compared && !differ ? "PASS" : "FAIL");
    bad += !compared || differ;
}

// ----------------------------------------------------------------- plans

static int status_kind(int s) {  // the game's status1 bits -> BST_*
    return s & 7 ? BST_SLEEP : s & 8 ? BST_POISON : s & 16 ? BST_BURN : s & 32 ? BST_FREEZE : s & 64 ? BST_PARALYSIS
         : s & 128 ? BST_TOXIC : BST_NONE;
}
static unsigned checked;  // values compared
static int agrees(const Cut *c, int print) {
    int ok = 1;
#define SAME(name, gc, expansion) do { ++checked; if ((gc) != (expansion)) { ok = 0; if (print) \
        printf("B1N plan %d side=%u slot=%u " name " gc=%d expansion=%d\n", c->id, side, k, (int)(gc), (int)(expansion)); } } while (0)
    for (unsigned side = 0; side < 2 && (ok || print); ++side) {
        for (unsigned k = 0; k < TEAM; ++k) {
            const MonState *w = &c->mon[side][k];
            const Battler *m = &b.sides[side].battlers[k];
            SAME("lines", 1, w->seen);
            SAME("hp", m->hp, w->hp);
            SAME("status", m->fainted ? BST_NONE : BATTLE_CONDITION_KIND(m->status), status_kind(w->status));
            SAME("sleep", !m->fainted && BATTLE_CONDITION_KIND(m->status) == BST_SLEEP ? BATTLE_CONDITION_COUNTER(m->status) : 0,
                 w->status & 7);
            SAME("item", battle_held_item(m), w->item);
            for (unsigned p = 0; p < 4; ++p) SAME("pp", m->pp[p], w->pp[p]);
        }
        const PosState *w = &c->pos[side];
        const Position at = {(uint8_t)side, 0};
        const Battler *m = battle_at(&b, at);
        const unsigned k = b.sides[side].active[0];
        static const uint8_t stats[5] = {BSTAT_ATK, BSTAT_DEF, BSTAT_SPA, BSTAT_SPD, BSTAT_SPE};
        int legal = 0;
        for (unsigned s = 0; s < 4; ++s) legal |= (battle_command_targets(&b, at, s) != 0) << s;
        SAME("at", k, (unsigned)w->slot);
        SAME("legal", legal, w->legal);
        for (unsigned s = 0; s < 5; ++s) SAME("stage", m->stat_stages[stats[s]], w->stages[s]);
    }
#undef SAME
    return ok;
}
static int hex(char c) { return c >= 'a' ? c - 'a' + 10 : c - '0'; }

static void plans(void) {
    unsigned plans_seen = 0, held = 0, turns = 0;
    for (unsigned i = 0; i < cut_count; ++i) {
        const Cut *last = &cuts[i];
        for (unsigned k = 0; k < cut_count; ++k)
            if (cuts[k].id / 100 == last->id / 100 && cuts[k].turns > last->turns) last = NULL, k = cut_count - 1;
        if (!last) continue;  // a longer cut of the same plan does it
        ++plans_seen;
        const Cut *cut[8] = {0};
        int whole = last->turns > 0 && last->turns < 8 && last->req >= FIRST && last->req < FIRST + IDS && decode((unsigned)(last->req - FIRST));
        for (int t = 1; whole && t <= last->turns; ++t) {
            for (unsigned k = 0; k < cut_count; ++k)
                if (cuts[k].id == last->id - last->turns + t) cut[t] = &cuts[k];
            whole = cut[t] && cut[t]->turns == t && cut[t]->played == t && !strncmp(cut[t]->acts, last->acts, 2u * (unsigned)t);
        }
        if (!whole) {
            printf("B1N_PLAN id=%d FAIL not whole\n", last->id);
            continue;
        }
        uint32_t seed = 1;
        int best = 0, done = 0;
        uint32_t best_seed = 1;
        for (; seed <= PLAN_SEEDS && !done; ++seed) {
            battle_init(&b, &q, seed);
            events.count = 0;
            battle_begin(&b, &events);
            int t = 1;
            for (; t <= last->turns && b.outcome == OUTCOME_NONE; ++t) {
                Action a[2];
                int legal = 1;
                for (uint8_t side = 0; side < 2; ++side) {
                    const int act = hex(last->acts[2 * (t - 1) + side]);
                    a[side] = act >= 8 ? (Action){.kind = ACT_SWITCH, .user = {side, 0}, .reserve = (uint8_t)(act - 8)}
                                       : (Action){.kind = ACT_MOVE, .user = {side, 0}, .move_slot = (uint8_t)act, .target = {{1 - side, 0}}};
                    legal &= battle_validate_action(&b, &a[side]);
                }
                if (!legal) break;
                events.count = 0;
                battle_run_turn(&b, a, 2, &events);
                if (!agrees(cut[t], 0)) break;
            }
            if (t - 1 > best) best = t - 1, best_seed = seed;
            done = t > last->turns;
        }
        turns += (unsigned)best;
        held += (unsigned)done;
        printf("B1N_PLAN id=%d req=%d acts=%s turns=%d agree=%d seed=%u %s\n", last->id - last->turns, last->req, last->acts,
               last->turns, best, done ? seed - 1 : best_seed, done ? "PASS" : "FAIL");
        if (!done && best < last->turns) {  // the first turn that no seed gives, as this seed has it
            battle_init(&b, &q, best_seed);
            battle_begin(&b, &events);
            for (int t = 1; t <= best + 1; ++t) {
                Action a[2];
                for (uint8_t side = 0; side < 2; ++side) {
                    const int act = hex(last->acts[2 * (t - 1) + side]);
                    a[side] = act >= 8 ? (Action){.kind = ACT_SWITCH, .user = {side, 0}, .reserve = (uint8_t)(act - 8)}
                                       : (Action){.kind = ACT_MOVE, .user = {side, 0}, .move_slot = (uint8_t)act, .target = {{1 - side, 0}}};
                    if (!battle_validate_action(&b, &a[side])) printf("B1N plan turn %d side %u: act %d is not legal here\n", t, side, act);
                }
                events.count = 0;
                battle_run_turn(&b, a, 2, &events);
            }
            agrees(cut[best + 1], 1);
        }
    }
    printf("B1N_PLANS plans=%u held=%u turns=%u values=%u %s\n", plans_seen, held, turns, checked,
           plans_seen && held == plans_seen ? "PASS" : "FAIL");
    bad += !plans_seen || held != plans_seen;
}

int main(int argc, char **argv) {
    if (!read_input()) {
        printf("B1N FAIL a line that cannot be read\n");
        return 2;
    }
    accept();
    refuse();
    play();
    damage();
    plans();
    if (argc == 3 && !strcmp(argv[1], "-out")) {
        FILE *f = fopen(argv[2], "w");
        if (!f) return 2;
        for (unsigned i = 0; i < IDS; ++i) {
            if (!decode(i)) continue;
            fprintf(f, "%u ", FIRST + i);
            for (unsigned k = 0; k < requests[i].len; ++k) fprintf(f, "%02x", requests[i].bytes[k]);
            fprintf(f, "\n");
        }
        fclose(f);
    }
    printf("B1N_SUMMARY failed_parts=%u %s\n", bad, bad ? "FAIL" : "PASS");
    return bad ? 1 : 0;
}
