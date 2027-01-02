// M4-B1n, M4-B1p (docs/b1n-rental-battle.md, docs/b1p-rental-double.md): the
// requests of the Cube Tester's rental battles, Single and Double, as Frontier test/battle/gc_rental_battle.c prints them (made by the
// code the reception runs), on this GC core; and the battles of
// gc_rental_native.c and gc_rental_double.c (the Expansion result) beside them. A test tool: no
// battle code changes. tools/rental-check.sh builds and runs it.
//
//   battle-b1n [-out FILE] < frontier-test-output.txt
//
// Each format by itself (format=0 Single, 1 Double):
// accept  Every one of its 360 battles (120 ordered choices of three out of
//         six, three foe teams) is there once, whole, V26 with every strict
//         rule, holds the Pokemon asked for in the order asked for, and starts
//         (BI_OK). Missing, twice, not built and refused are counted apart.
// refuse  The same request with one ability, one move or one item marked as
//         not simulated, on either side, does not start: BI_UNSUPPORTED_*.
// play    Each battle played by the GC's AI on both sides with PLAY_SEEDS
//         seeds to its end: won, lost, drawn, at the turn limit and stopped
//         (a turn that did not pass) counted apart, and how often the limits,
//         the recovery moves and a spread move on the partner took effect (a
//         move in a team is not an effect).
// vest    Double: an Assault Vest holder given a status move cannot choose it,
//         and the command for it is refused; without the vest it can.
// damage  B1N_DMG: the strongest and the weakest hit of Expansion are the
//         strongest and the weakest of DAMAGE_SEEDS seeds here.
// plans   B1N_PLAN: some seed gives, turn by turn, exactly the HP, status, item, PP,
//         stages and legal moves that Expansion left after 1, 2 .. turns.
//         Double (B1P_PLAN): the same, every turn from the state before it
//         with its own seed, as four Pokemon take too many rolls for one.
// -out writes every request as "id hex" for tools/rental_log.py.
// Exit 1 on any failure, or when a part had nothing to check.

#include "battle_core.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { FIRST = 10000, IDS = 13000, SINGLE = 0, DOUBLE = 1, FORMATS = 2, IN_FORMAT = 3000, MAX_BYTES = 8192, RENTALS = 6, TEAM = 3, FOES = 3, WANT = 360, PLAY_SEEDS = 50, TURNS = 200,
       DAMAGE_SEEDS = 600, PLAN_SEEDS = 6000000, TURN_SEEDS = 60000000, MAX_DAMAGE = 1024, MAX_CUTS = 64, MAX_ACTS = 64,
       RULES = RULE_NO_GIMMICKS | RULE_NO_CRITICAL_HITS | RULE_SUPPORTED_MOVES_ONLY | RULE_STRICT_ABILITIES | RULE_STRICT_MOVES |
               RULE_STRICT_ITEMS };

typedef struct { unsigned seen, built, len, got; uint8_t *bytes; } Request;
static Request requests[IDS];
typedef struct { int seen, species, ability, item, moves[4]; } Set;
static Set rentals[FORMATS][RENTALS], foes[FORMATS][FOES][TEAM];
typedef struct { int side, user, foe, other, slot, move, roll, damage; } Damage;
static Damage damages[MAX_DAMAGE];
static unsigned damage_count;
typedef struct { int side, foe, user, partner, left, right, slot, move, at, roll, damage; } Damage2;
static Damage2 damages2[MAX_DAMAGE];
static unsigned damage2_count;
typedef struct { int seen, hp, status, item, pp[4]; } MonState;
typedef struct { int seen, stands, slot, legal, stages[5]; } PosState;
typedef struct { int id, req, turns, played; char acts[MAX_ACTS]; MonState mon[2][TEAM]; PosState pos[2][2]; } Cut;
static Cut cuts[FORMATS][MAX_CUTS];
static unsigned cut_count[FORMATS];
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
static Cut *cut_of(int format, int id) {
    for (unsigned i = 0; i < cut_count[format]; ++i)
        if (cuts[format][i].id == id) return &cuts[format][i];
    if (cut_count[format] == MAX_CUTS) return NULL;
    cuts[format][cut_count[format]].id = id;
    return &cuts[format][cut_count[format]++];
}

static int read_input(void) {
    static char line[4096];
    while (fgets(line, sizeof line, stdin)) {
        const char *p = strstr(line, "B1N_"), *p2 = strstr(line, "B1P_");
        const int format = p ? SINGLE : DOUBLE;  // of the lines that compare with Expansion
        if (!p) p = p2;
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
            const int f = number(p, " format="), foe = number(p, " foe="), team = number(p, " team="), i = number(p, " index=");
            if (f < 0 || f >= FORMATS || team < 0 || team >= FOES || i < 0 || i >= (foe ? TEAM : RENTALS)) return 0;
            Set *s = foe ? &foes[f][team][i] : &rentals[f][i];
            *s = (Set){1, number(p, " species="), number(p, " ability="), number(p, " item="), {0}};
            if (!numbers(p, " moves=", s->moves, 4)) return 0;
        } else if (!strncmp(p, "B1N_DMG ", 8)) {
            if (damage_count == MAX_DAMAGE) return 0;
            damages[damage_count++] = (Damage){number(p, " side="), number(p, " user="), number(p, " foe="), number(p, " other="),
                                               number(p, " slot="), number(p, " move="), number(p, " roll="), number(p, " damage=")};
        } else if (!strncmp(p, "B1P_DMG ", 8)) {
            if (damage2_count == MAX_DAMAGE) return 0;
            damages2[damage2_count++] = (Damage2){number(p, " side="), number(p, " foe="), number(p, " user="), number(p, " partner="),
                                                  number(p, " left="), number(p, " right="), number(p, " slot="), number(p, " move="),
                                                  number(p, " at="), number(p, " roll="), number(p, " damage=")};
        } else if (!strncmp(p + 3, "_MON ", 5) || !strncmp(p + 3, "_POS ", 5) || !strncmp(p + 3, "_PLAN ", 6)) {
            Cut *c = cut_of(format, id);
            const int b4 = number(p, " b="), side = b4 >= 0 ? b4 & 1 : number(p, " side="), slot = number(p, " slot=");
            if (!c) return 0;
            if (p[5] == 'L') {
                c->req = number(p, " req="), c->turns = number(p, " turns="), c->played = number(p, " played=");
                const char *a = strstr(p, " acts=");
                if (!a || sscanf(a, " acts=%63s", c->acts) != 1) return 0;
            } else if (side < 0 || side > 1 || slot < 0 || slot >= TEAM) {
                return 0;
            } else if (p[4] == 'M') {
                MonState *m = &c->mon[side][slot];
                *m = (MonState){1, number(p, " hp="), number(p, " status="), number(p, " item="), {0}};
                if (!numbers(p, " pp=", m->pp, 4)) return 0;
            } else {
                PosState *s = &c->pos[side][b4 >= 0 ? b4 >> 1 & 1 : 0];
                *s = (PosState){1, b4 < 0 || number(p, " stands=") == 1, slot, number(p, " legal="), {0}};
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

static void accept(unsigned format) {
    unsigned present = 0, missing = 0, twice = 0, not_built = 0, broken = 0, other = 0, refused = 0, accepted = 0, stray = 0;
    for (unsigned index = format * 10000; index < format * 10000 + IN_FORMAT; ++index) {
        const unsigned foe = index / 1000 % 10, d[TEAM] = {index / 100 % 10, index / 10 % 10, index % 10};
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
        int ok = q.version == BATTLE_REQUEST_VERSION_RECOVERY && q.rules == RULES && q.format == (format ? BATTLE_FORMAT_DOUBLE : BATTLE_FORMAT_SINGLE) &&
                 q.active_per_side == 1 + format && q.player_count == TEAM && q.opponent_count == TEAM;
        for (unsigned i = 0; ok && i < TEAM; ++i) ok = same_set(&q.player[i], &rentals[format][d[i]]) && same_set(&q.opponent[i], &foes[format][foe][i]);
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
    printf("B1N_ACCEPT format=%u want=%u present=%u missing=%u twice=%u stray=%u not_built=%u not_whole=%u not_as_asked=%u refused=%u accepted=%u %s\n",
           format, (unsigned)WANT, present, missing, twice, stray, not_built, broken, other, refused, accepted, good ? "PASS" : "FAIL");
    bad += !good;
}

// ----------------------------------------------------------------- refuse

static void refuse(unsigned format) {
    static const char *const what[] = {"ability", "move", "item"};
    static const int want[] = {BI_UNSUPPORTED_ABILITY, BI_UNSUPPORTED_MOVE, BI_UNSUPPORTED_ITEM};
    unsigned held = 0, tried = 0;
    for (unsigned side = 0; side < 2; ++side)
        for (unsigned i = 0; i < TEAM; ++i)
            for (unsigned w = 0; w < 3; ++w) {
                unsigned index = format * 10000;
                const unsigned end = index + IN_FORMAT;
                while (index < end && !decode(index)) ++index;
                if (index == end) break;
                BattleMon *m = side ? &q.opponent[i].mon : &q.player[i].mon;
                if (w == 0) m->ability.cls = BACLASS_UNSUPPORTED, m->ability.count = 0;
                if (w == 1) m->moves[i].unsupported = 1;
                if (w == 2) m->item.cls = BICLASS_UNSUPPORTED, m->item.count = 0;
                const int init = battle_init(&b, &q, 1);
                ++tried;
                held += init == want[w];
                if (init != want[w]) printf("B1N refuse side=%u i=%u %s: %d (%s)\n", side, i, what[w], init, battle_init_error_name(init));
            }
    printf("B1N_REFUSE format=%u tried=%u held=%u %s\n", format, tried, held, tried == 18 && held == tried ? "PASS" : "FAIL");
    bad += tried != 18 || held != tried;
}

// ----------------------------------------------------------------- play

enum { WISH = 273, ROOST = 355, PAIN_SPLIT = 220, LEECH_SEED = 73, REST = 156, SLEEP_TALK = 214, RECOVER = 105 };
enum { E_TAUNT, E_DISABLE, E_BLOCKED, E_LOCKED, E_ROOST, E_SPLIT, E_SEED, E_REST, E_TALK, E_BERRY, E_WISH, E_PROTECTED, E_PARTNER,
       E_ALONE, EFFECTS };
static const char *const effect_names[EFFECTS] = {"taunt", "disable", "blocked", "choice_locked", "roost", "pain_split", "leech_seed",
                                                  "rest", "sleep_talk_called", "item_used_up", "wish", "protected", "partner_hit",
                                                  "one_place_empty"};
// What the teams of a format can do at all: each must have happened, the rest must not.
static const unsigned expected[FORMATS] = {(1u << (E_BERRY + 1)) - 1, ((1u << EFFECTS) - 1) & ~(1u << E_SPLIT | 1u << E_SEED)};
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
        effects[E_WISH] += e->kind == EV_HEAL && e->move_id == WISH;
        effects[E_PROTECTED] += e->kind == EV_PROTECTED;
        effects[E_PARTNER] += e->kind == EV_DAMAGE && e->user.side == e->target.side && e->user.slot != e->target.slot;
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
static void play(unsigned format) {
    unsigned results[8] = {0}, battles = 0, turns = 0, limit = 0, stopped = 0, by_foe[FOES][4] = {{0}}, unasked = 0;
    memset(effects, 0, sizeof effects);
    for (unsigned index = format * 10000; index < format * 10000 + IN_FORMAT; ++index) {
        if (!decode(index)) continue;
        for (uint32_t seed = 1; seed <= PLAY_SEEDS; ++seed) {
            int stuck = 0;
            if (battle_init(&b, &q, seed * 7919u + index) != BI_OK) break;
            ++battles;
            events.count = 0;
            battle_begin(&b, &events);
            while (b.outcome == OUTCOME_NONE && b.turn < TURNS && !stuck) {
                Action a[4];
                Position actors[2][BC_MAX_ACTIVE];
                unsigned n = 0, most = 0;
                const unsigned turn = b.turn;
                for (uint8_t side = 0; side < 2; ++side) {
                    const unsigned count = battle_collect_actors(&b, side, actors[side]);
                    for (unsigned k = 0; k < count && n < 4; ++k) {
                        const Battler *x = battle_at(&b, actors[side][k]);
                        effects[E_LOCKED] += x->vol.choice_move != 0;
                        battle_choose_at(&b, actors[side][k], &a[n]);
                        stuck |= a[n].kind == ACT_NONE;
                        ++n;
                    }
                    if (count > most) most = count;
                    effects[E_ALONE] += format == DOUBLE && count == 1;
                }
                if (stuck) break;
                events.count = 0;
                battle_run_turn(&b, a, n, &events);
                do count(), events.count = 0;
                while (send_out());
                stuck = b.outcome == OUTCOME_NONE && b.turn == turn;
            }
            stopped += stuck;
            limit += !stuck && b.outcome == OUTCOME_NONE;
            ++results[b.outcome & 7];
            if (b.outcome >= OUTCOME_WIN && b.outcome <= OUTCOME_DRAW)
                ++by_foe[index / 1000 % 10][b.outcome];
            turns += b.turn;
        }
    }
    int ok = battles == WANT * PLAY_SEEDS && !stopped && results[OUTCOME_WIN] + results[OUTCOME_LOSE] + results[OUTCOME_DRAW] + limit == battles;
    printf("B1N_EFFECTS format=%u", format);
    for (unsigned e = 0; e < EFFECTS; ++e) {
        printf(" %s=%u", effect_names[e], effects[e]);
        if (expected[format] >> e & 1) ok &= effects[e] != 0;
        else unasked += effects[e];
    }
    printf("\n");
    for (unsigned f = 0; f < FOES; ++f)
        printf("B1N_PLAY_TEAM format=%u team=%c win=%u lose=%u draw=%u\n", format, 'A' + (int)f, by_foe[f][OUTCOME_WIN],
               by_foe[f][OUTCOME_LOSE], by_foe[f][OUTCOME_DRAW]);
    if (format == SINGLE) ok &= !limit;  // as in M4-B1n
    printf("B1N_PLAY format=%u battles=%u win=%u lose=%u draw=%u turn_limit=%u stopped=%u not_expected=%u mean_turns=%.2f %s\n", format,
           battles, results[OUTCOME_WIN], results[OUTCOME_LOSE], results[OUTCOME_DRAW], limit, stopped, unasked,
           battles ? (double)turns / battles : 0, ok && !unasked ? "PASS" : "FAIL");
    bad += !ok || unasked;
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

static void damage2(void) {
    unsigned compared = 0, differ = 0, partner = 0, spread = 0;
    for (unsigned k = 0; k < damage2_count; ++k) {
        const Damage2 *d = &damages2[k];
        const int a = d->side ? d->left : d->user, c = d->side ? d->right : d->partner;    // rentals, left and right
        const int f0 = d->side ? d->user : d->left, f1 = d->side ? d->partner : d->right;  // foes
        int third = 0;
        while (third == a || third == c) ++third;
        if (!decode((unsigned)(10000 + d->foe * 1000 + a * 100 + c * 10 + third))) {
            ++differ;
            continue;
        }
        const BattleEntry first = q.opponent[f0], second = q.opponent[f1];
        q.opponent[0] = first, q.opponent[1] = second;
        q.player_count = q.opponent_count = 2;
        const uint8_t side = (uint8_t)d->side;
        for (unsigned s = 0; s < 2; ++s)
            for (unsigned i = 0; i < 2; ++i) {
                BattleEntry *e = s ? &q.opponent[i] : &q.player[i];
                e->record.speed = s == side && i == 0 ? 99 : 1;
                e->record.hp = e->record.max_hp = 999;
            }
        if ((side ? &q.opponent[0] : &q.player[0])->record.moves[d->slot] != d->move) {
            ++differ;
            continue;
        }
        const Position hit = d->at == 2 ? (Position){side, 1} : (Position){1 - side, (uint8_t)d->at};
        int low = 9999, high = -1;
        for (uint32_t seed = 1; seed <= DAMAGE_SEEDS; ++seed) {
            if (battle_init(&b, &q, seed * 2654435761u) != BI_OK) break;
            Action act[4];
            unsigned n = 0;
            events.count = 0;
            battle_begin(&b, &events);
            act[n++] = (Action){.kind = ACT_MOVE, .user = {side, 0}, .move_slot = (uint8_t)d->slot, .target = {{1 - side, 0}}};
            battle_choose_at(&b, (Position){side, 1}, &act[n++]);
            battle_choose_at(&b, (Position){1 - side, 0}, &act[n++]);
            battle_choose_at(&b, (Position){1 - side, 1}, &act[n++]);
            // Protect would be first; it is not what is measured.
            for (unsigned i = 1; i < 4; ++i)
                if (act[i].kind == ACT_MOVE && battle_at(&b, act[i].user)->moves[act[i].move_slot].priority > 0) act[i].move_slot ^= 1;
            events.count = 0;
            battle_run_turn(&b, act, n, &events);
            for (unsigned i = 0; i < events.count; ++i) {
                const BattleEvent *e = &events.events[i];
                if (e->kind == EV_MOVE_USED && (e->user.side != side || e->user.slot != 0)) break;
                if (e->kind != EV_DAMAGE || e->target.side != hit.side || e->target.slot != hit.slot) continue;
                if (e->amount < low) low = e->amount;
                if (e->amount > high) high = e->amount;
                break;
            }
        }
        const int here = high < 0 ? 0 : d->roll ? low : high;
        ++compared;
        partner += d->at == 2 && d->damage > 0;
        spread += d->at == 1 && d->damage > 0;
        if (here != d->damage) {
            ++differ;
            printf("B1P damage side=%d foe=%d user=%d partner=%d left=%d right=%d move=%d at=%d roll=%d expansion=%d gc=%d\n", d->side,
                   d->foe, d->user, d->partner, d->left, d->right, d->move, d->at, d->roll, d->damage, here);
        }
    }
    const int ok = compared && !differ && partner && spread;
    printf("B1P_DAMAGE lines=%u compared=%u differ=%u second_foe_hit=%u partner_hit=%u %s\n", damage2_count, compared, differ, spread,
           partner, ok ? "PASS" : "FAIL");
    bad += !ok;
}

// A control battle, not a rental one: Swampert (Assault Vest) gets Cresselia's Thunder Wave.
static void vest(void) {
    unsigned chosen = 0, turns = 0;
    int ok = decode(10000 + 130);  // Swampert, Cresselia, Zapdos against team A
    BattleEntry *e = &q.player[0];
    ok = ok && e->record.held_item == q.opponent[0].record.held_item;  // Granbull's vest: the two are the same item
    e->record.moves[3] = q.player[1].record.moves[2], e->mon.moves[3] = q.player[1].mon.moves[2];
    ok = ok && e->mon.moves[3].power == 0;
    const Action wave = {.kind = ACT_MOVE, .user = {0, 0}, .move_slot = 3, .target = {{1, 0}}};
    for (uint32_t seed = 1; ok && seed <= 200; ++seed) {
        ok = battle_init(&b, &q, seed) == BI_OK;
        events.count = 0;
        battle_begin(&b, &events);
        const BattleMoveChoice c = battle_move_choice(&b, battle_at(&b, (Position){0, 0}));
        ok = ok && !(c.legal & 8) && (c.limits[3] & BLIM_ASSAULT_VEST) && (c.legal & 7) == 7;
        ok = ok && !battle_command_targets(&b, (Position){0, 0}, 3) && !battle_validate_action(&b, &wave);
        for (unsigned k = 0; k < 20; ++k, ++turns) {
            Action a;
            battle_choose_at(&b, (Position){0, 0}, &a);
            chosen += a.kind == ACT_MOVE && a.move_slot == 3;
        }
    }
    ok = ok && !chosen;
    // Without the vest the same move can be chosen.
    const BattleEntry other = q.player[2];
    e->record.held_item = other.record.held_item, e->mon.item = other.mon.item;
    const int free_choice = battle_init(&b, &q, 1) == BI_OK && battle_command_targets(&b, (Position){0, 0}, 3) != 0 &&
                            battle_validate_action(&b, &wave);
    printf("B1P_VEST closed=%d ai_draws=%u ai_chose_it=%u without_vest_open=%d %s\n", ok, turns, chosen, free_choice,
           ok && free_choice ? "PASS" : "FAIL");
    bad += !ok || !free_choice;
}

// ----------------------------------------------------------------- plans

static int status_kind(int s) {  // the game's status1 bits -> BST_*
    return s & 7 ? BST_SLEEP : s & 8 ? BST_POISON : s & 16 ? BST_BURN : s & 32 ? BST_FREEZE : s & 64 ? BST_PARALYSIS
         : s & 128 ? BST_TOXIC : BST_NONE;
}
static unsigned checked;  // values compared
static int agrees(const Cut *c, int print, unsigned places) {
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
        for (unsigned place = 0; place < places; ++place) {
            const PosState *w = &c->pos[side][place];
            const Position at = {(uint8_t)side, (uint8_t)place};
            const Battler *m = battle_at(&b, at);
            const unsigned k = b.sides[side].active[place];
            static const uint8_t stats[5] = {BSTAT_ATK, BSTAT_DEF, BSTAT_SPA, BSTAT_SPD, BSTAT_SPE};
            int legal = 0;
            SAME("place", 1, w->seen);
            SAME("stands", m && !m->fainted, w->stands);
            if (!m || m->fainted || !w->stands) continue;
            for (unsigned s = 0; s < 4; ++s) legal |= (battle_command_targets(&b, at, s) != 0) << s;
            SAME("at", k, (unsigned)w->slot);
            SAME("legal", legal, w->legal);
            for (unsigned s = 0; s < 5; ++s) SAME("stage", m->stat_stages[stats[s]], w->stages[s]);
        }
    }
#undef SAME
    return ok;
}
static int hex(char c) { return c >= 'a' ? c - 'a' + 10 : c - '0'; }

static void plans(void) {
    unsigned plans_seen = 0, held = 0, turns = 0;
    for (unsigned i = 0; i < cut_count[SINGLE]; ++i) {
        const Cut *last = &cuts[SINGLE][i];
        for (unsigned k = 0; k < cut_count[SINGLE]; ++k)
            if (cuts[SINGLE][k].id / 100 == last->id / 100 && cuts[SINGLE][k].turns > last->turns) last = NULL, k = cut_count[SINGLE] - 1;
        if (!last) continue;  // a longer cut of the same plan does it
        ++plans_seen;
        const Cut *cut[8] = {0};
        int whole = last->turns > 0 && last->turns < 8 && last->req >= FIRST && last->req < FIRST + IDS && decode((unsigned)(last->req - FIRST));
        for (int t = 1; whole && t <= last->turns; ++t) {
            for (unsigned k = 0; k < cut_count[SINGLE]; ++k)
                if (cuts[SINGLE][k].id == last->id - last->turns + t) cut[t] = &cuts[SINGLE][k];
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
                if (!agrees(cut[t], 0, 1)) break;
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
            agrees(cut[best + 1], 1, 1);
        }
    }
    printf("B1N_PLANS plans=%u held=%u turns=%u values=%u %s\n", plans_seen, held, turns, checked,
           plans_seen && held == plans_seen ? "PASS" : "FAIL");
    bad += !plans_seen || held != plans_seen;
}

// One turn of a Double plan from `before`: who acts, then who is sent out. 0: not as the plan has it.
static int turn2(const Battle *before, uint32_t rng, const char *acts, int print) {
    Action a[4];
    unsigned n = 0;
    b = *before;
    b.rng = rng;
    for (unsigned k = 0; k < 4; ++k) {
        const int high = hex(acts[2 * k]), low = hex(acts[2 * k + 1]);
        const Position user = {k & 1, (uint8_t)(k >> 1)};
        if (high == 15) {
            const Battler *m = battle_at(&b, user);
            if (m && !m->fainted) return 0;
            continue;
        }
        a[n] = high >= 8 ? (Action){.kind = ACT_SWITCH, .user = user, .reserve = (uint8_t)low}
                         : (Action){.kind = ACT_MOVE, .user = user, .move_slot = (uint8_t)low,
                                    .target = {{high ? (high - 1) & 1 : 1 - user.side, high ? (uint8_t)((high - 1) >> 1) : 0}}};
        if (!battle_validate_action(&b, &a[n])) {
            if (print) printf("B1P battler %u: command %d.%d is not legal here\n", k, high, low);
            return 0;
        }
        ++n;
    }
    events.count = 0;
    battle_run_turn(&b, a, n, &events);
    unsigned sent = 0, want = 0;
    Position pos;
    for (unsigned k = 0; k < 4; ++k) want += acts[8 + k] != 'f';
    for (;;) {
        const int pivot = battle_pending_pivot(&b, &pos);
        if (!pivot && !battle_pending_replacement(&b, &pos)) break;
        const char who = acts[8 + pos.side + 2 * pos.slot];
        if (who == 'f' || !(pivot ? battle_resume_pivot(&b, (uint8_t)hex(who), &events) : battle_replace(&b, pos, (uint8_t)hex(who), &events))) {
            if (print) printf("B1P nobody planned for side %u place %u\n", pos.side, pos.slot);
            return 0;
        }
        ++sent;
    }
    return sent == want;
}

static void plans2(void) {
    unsigned plans_seen = 0, held = 0, turns = 0;
    checked = 0;
    for (unsigned i = 0; i < cut_count[DOUBLE]; ++i) {
        const Cut *last = &cuts[DOUBLE][i];
        int longer = 0;
        for (unsigned k = 0; k < cut_count[DOUBLE]; ++k)
            longer |= cuts[DOUBLE][k].id / 100 == last->id / 100 && cuts[DOUBLE][k].turns > last->turns;
        if (longer) continue;
        ++plans_seen;
        int good = last->turns > 0 && last->turns < 8 && last->req >= 20000 && last->req < 20000 + IN_FORMAT &&
                   decode((unsigned)(last->req - FIRST)) && battle_init(&b, &q, 1) == BI_OK;
        if (good) events.count = 0, battle_begin(&b, &events);
        int t = 1;
        printf("B1P_PLAN id=%d req=%d tries=", last->id - last->turns, last->req);
        for (; good && t <= last->turns; ++t) {
            const Cut *cut = NULL;
            for (unsigned k = 0; k < cut_count[DOUBLE]; ++k)
                if (cuts[DOUBLE][k].id == last->id - last->turns + t) cut = &cuts[DOUBLE][k];
            good = cut && cut->turns == t && cut->played == t && !strncmp(cut->acts, last->acts, 12u * (unsigned)t);
            if (!good) {
                printf(" turn %d has no whole case", t);
                break;
            }
            static Battle before, best;
            const char *acts = last->acts + 12 * (t - 1);
            uint32_t rng = 1;
            unsigned near = 0, tries = 0;
            before = b;
            for (good = 0; !good && tries < TURN_SEEDS; ++tries, rng = tries * 2654435761u + 1) {
                if (!turn2(&before, rng, acts, tries == 0)) continue;
                const unsigned was = checked;
                good = agrees(cut, 0, 2);
                if (!good && checked - was > near) near = checked - was, best = b;
            }
            printf("%s%u", t > 1 ? "," : "", tries);
            if (!good) {
                printf(" turn %d: no seed gives it, nearest:\n", t);
                if (near) b = best, agrees(cut, 1, 2);
                break;
            }
            ++turns;
        }
        held += (unsigned)good;
        printf(" turns=%d agree=%d %s\n", last->turns, t - 1, good ? "PASS" : "FAIL");
    }
    printf("B1P_PLANS plans=%u held=%u turns=%u %s\n", plans_seen, held, turns, plans_seen && held == plans_seen ? "PASS" : "FAIL");
    bad += !plans_seen || held != plans_seen;
}

int main(int argc, char **argv) {
    if (!read_input()) {
        printf("B1N FAIL a line that cannot be read\n");
        return 2;
    }
    for (unsigned format = 0; format < FORMATS; ++format) {
        accept(format);
        refuse(format);
        play(format);
    }
    damage();
    plans();
    damage2();
    vest();
    plans2();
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
