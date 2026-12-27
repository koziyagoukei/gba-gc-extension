#include <stdlib.h>

// ---------------------------------------------------------------- M4-B1h: E8 recovery and sleep (failing first)
//
// Included by battle_test.c under GC_TEST_E8 only (tools/e8-tests.sh); the
// default suite is unchanged. Written before request V26 existed
// (docs/b1h-e8-reference.md); M4-B1i made the first half run, M4-B1j the
// second. The expected values are the Expansion's, measured by the Frontier
// tests test/battle/gc_e8_recovery_reference.c and gc_e8_sleep_reference.c; the
// row names (R1 .. Z14, N1 .. N6) are theirs, and X rows are combinations with
// what the GC already runs.
//
// A case encodes a V25 request whose E8 moves are stand-ins (a status move that
// lowers accuracy, marked by its source effect), writes the V26 bytes over
// them, and plays the battle. A case passes only if
//   - the battle started and every turn asked for really advanced it, with
//     every command accepted;
//   - the E8 moves ran exactly the planned number of times (EV_MOVE_USED);
//   - exactly the planned number of comparisons was made, and all hold;
//   - every HP change is visible in the event log (the last HP event of a
//     Pokemon says the HP it has).
// A row passes only if it ran exactly its planned number of cases, so a case
// that is skipped, compares nothing or never uses its move is a failure.
//
// GC_TEST_E8_BASELINE plays the stand-ins themselves (V25, nothing patched):
// every battle must start, and no case may pass there unless it is
// marked as a guard, which shows that the comparisons need the feature.
//
// The first half (group 1: Roost, Wish, Pain Split, Strength Sap, Leech Seed)
// and the second (group 2: Rest, Sleep Talk) finish separately. Group 3 (C rows)
// was added with the second half (M4-B1j): Sleep Talk calling the first half's
// moves, a candidate the GC cannot run, the E7 limits, and the random numbers.
// E8 is complete only with all three (exit status 0 of the whole run).

enum {
    E8_V26 = 26,
    E8_BEFF_ROOST = 23,       // arg0 = the type it takes away (Flying), arg2 = what a Pokemon of that type alone becomes (Normal)
    E8_BEFF_REST = 24,        // arg2 = the sleep counter (3)
    E8_BEFF_WISH = 25,        // arg0 / arg2 = the part of the user's max HP (1 / 2), arg1 = turn ends until the heal (2)
    E8_BEFF_PAIN_SPLIT = 26,
    E8_BEFF_STAT_HEAL = 27,   // arg0 = the target's stat (BSTAT_ATK); then its BEFF_STAT -1
    E8_BEFF_SEED = 28,        // arg0 = the immune type (Grass), arg2 = the divisor of the seeded Pokemon's max HP (8)
    E8_BEFF_SLEEP_TALK = 29,  // arg0 = the slots it may call (bits 0..3)
    E8_FIRST = E8_BEFF_ROOST, E8_KINDS = 7,
    E8_SRC = 0xE800,          // stand-in source effect: E8_SRC | callable slots << 4 | index of the kind (0..6)
    // The Expansion's move ids, for the names of the events only.
    E8_ROOST = 355, E8_REST = 156, E8_WISH = 273, E8_SPLIT = 220, E8_SAP = 631, E8_SEED = 73, E8_TALK = 214,
    E8_HIT = 170,             // the ordinary moves of the cases: E8_HIT + slot
    E8_SEEDS = 256,           // battles of a random-number case
};
#define E8_EV_HP_SHARE ((EventKind)(EV_MOVE_BLOCKED + 1))  // V26: one side of Pain Split (amount, hp_after, stage = -1, 0, +1)

typedef struct { uint8_t b[BATTLE_EFFECT_BYTES]; } E8Eff;
static E8Eff e8_bytes(unsigned kind, uint8_t slots) {
    switch (kind) {
    case E8_BEFF_ROOST: return (E8Eff){{E8_BEFF_ROOST, BWHO_USER, 0, R_FLYING, 0, R_NORMAL, 0, 0}};
    case E8_BEFF_REST: return (E8Eff){{E8_BEFF_REST, BWHO_USER, 0, 0, 0, 3, 0, 0}};
    case E8_BEFF_WISH: return (E8Eff){{E8_BEFF_WISH, BWHO_USER, 0, 1, 2, 2, 0, 0}};
    case E8_BEFF_PAIN_SPLIT: return (E8Eff){{E8_BEFF_PAIN_SPLIT, BWHO_TARGET, 0, 0, 0, 0, 0, 0}};
    case E8_BEFF_STAT_HEAL: return (E8Eff){{E8_BEFF_STAT_HEAL, BWHO_USER, 0, BSTAT_ATK, 0, 0, 0, 0}};
    case E8_BEFF_SEED: return (E8Eff){{E8_BEFF_SEED, BWHO_TARGET, 0, R_GRASS, 0, 8, 0, 0}};
    default: return (E8Eff){{E8_BEFF_SLEEP_TALK, BWHO_USER, 0, slots, 0, 0, 0, 0}};
    }
}

// ---------------------------------------------------------------- stand-ins

static const BattleEffect E8_STAND_IN = {.kind = BEFF_STAT, .who = BWHO_TARGET, .arg0 = BSTAT_ACC, .arg1 = -1};
static BattleMove e8_mark(BattleMove m, unsigned kind, uint8_t slots) {
    m.source_effect = (uint16_t)(E8_SRC | slots << 4 | (kind - E8_FIRST));
    return m;
}
static BattleMove e8_simple(uint8_t target, uint8_t accuracy, unsigned kind, uint8_t slots) {
    BattleMove m = status_move(target, accuracy);
    push(&m, E8_STAND_IN);
    return e8_mark(m, kind, slots);
}
static BattleMove e8_roost(void) {
    BattleMove m = status_move(BTARGET_SELF, 0);
    push(&m, fx(BEFF_HEAL, BWHO_USER, 0, 1, 0, 2));
    push(&m, E8_STAND_IN);
    return e8_mark(m, E8_BEFF_ROOST, 0);
}
static BattleMove e8_sap(void) {
    BattleMove m = status_move(BTARGET_SINGLE, 100);
    push(&m, E8_STAND_IN);
    push(&m, fx(BEFF_STAT, BWHO_TARGET, 0, BSTAT_ATK, -1, 0));
    return e8_mark(m, E8_BEFF_STAT_HEAL, 0);
}
static BattleMove e8_rest(void) { return e8_simple(BTARGET_SELF, 0, E8_BEFF_REST, 0); }
static BattleMove e8_wish(void) { return e8_simple(BTARGET_SELF, 0, E8_BEFF_WISH, 0); }
static BattleMove e8_split(void) { return e8_simple(BTARGET_SINGLE, 0, E8_BEFF_PAIN_SPLIT, 0); }
static BattleMove e8_seed_acc(uint8_t accuracy) { return e8_simple(BTARGET_SINGLE, accuracy, E8_BEFF_SEED, 0); }
// Most cases need the seed to land: its accuracy (90) is measured in N3.
static BattleMove e8_seed(void) { return e8_seed_acc(0); }
static BattleMove e8_talk(uint8_t slots) {
    BattleMove m = e8_simple(BTARGET_SELF, 0, E8_BEFF_SLEEP_TALK, slots);
    m.move_flags |= BMF_NO_ENCORE;  // measured: Encore fails on it
    return m;
}
static uint16_t e8_id(const BattleMove *m) {
    static const uint16_t ids[E8_KINDS] = {E8_ROOST, E8_REST, E8_WISH, E8_SPLIT, E8_SAP, E8_SEED, E8_TALK};
    return (m->source_effect & 0xFF08) == E8_SRC && (m->source_effect & 7) < E8_KINDS ? ids[m->source_effect & 7] : 0;
}

// ------------------------------------------------------------------ patching

typedef struct {
    uint8_t version;
    bool bad;       // write `eff` instead of the descriptor of its kind
    unsigned kind;  // the kind it replaces
    E8Eff eff;
} E8Patch;
static unsigned e8_patched;

typedef enum { E8_STARTED, E8_NOT_ENCODED, E8_DECODE, E8_INIT } E8Start;
static int e8_init_error;  // battle_init's last answer
static E8Start e8_try(Battle *b, EventLog *log, const BattleRequest *r, const E8Patch *p, uint32_t seed) {
    static BattleRequest d;
    static uint8_t bytes[8192];
    const uint32_t n = battle_request_encode(r, bytes, sizeof bytes);
    if (!n) return E8_NOT_ENCODED;
#ifndef GC_TEST_E8_BASELINE
    const uint8_t stand_in[BATTLE_EFFECT_BYTES] = {E8_STAND_IN.kind, E8_STAND_IN.who, 0, E8_STAND_IN.arg0,
                                                   (uint8_t)E8_STAND_IN.arg1, 0, 0, 0};
    bytes[0] = p->version;
    for (uint32_t i = 0; i + BATTLE_MOVE_EFFECTS_HEADER <= n; ++i) {
        const uint16_t source = msg_get16(bytes + i + 2);
        const unsigned count = bytes[i], index = source & 7u;
        if ((source & 0xFF08) != E8_SRC || index >= E8_KINDS || !count || count > BATTLE_MAX_EFFECTS ||
            i + BATTLE_MOVE_EFFECTS_HEADER + count * BATTLE_EFFECT_BYTES > n)
            continue;
        for (unsigned k = 0; k < count; ++k) {
            uint8_t *e = bytes + i + BATTLE_MOVE_EFFECTS_HEADER + k * BATTLE_EFFECT_BYTES;
            if (memcmp(e, stand_in, sizeof stand_in)) continue;
            const E8Eff good = e8_bytes(E8_FIRST + index, (uint8_t)(source >> 4 & 0xf));
            memcpy(e, p->bad && p->kind == E8_FIRST + index ? p->eff.b : good.b, BATTLE_EFFECT_BYTES);
            ++e8_patched;
            break;
        }
    }
#else
    (void)p, (void)e8_bytes;
#endif
    if (!battle_request_decode(bytes, n, &d)) return E8_DECODE;
    e8_init_error = battle_init(b, &d, seed);
    if (e8_init_error != BI_OK) return E8_INIT;
    battle_begin(b, log);
    return E8_STARTED;
}

// ----------------------------------------------------------------- the plan

// Every row of docs/b1f-e8-design.md 14, the random-number rows and the
// combinations: its half and its number of cases on the GC. 0 cases: what the
// row measures is outside the GC (the reason is printed), never a pass.
typedef struct {
    const char *row;
    uint8_t group, cases;
    const char *outside;
    unsigned ran, passed, vacuous;
} E8Row;
static E8Row e8_rows[] = {
    {"R1", 1, 2, NULL, 0, 0, 0}, {"R2", 1, 2, NULL, 0, 0, 0}, {"R3", 1, 2, NULL, 0, 0, 0}, {"R4", 1, 1, NULL, 0, 0, 0},
    {"R5", 1, 1, NULL, 0, 0, 0}, {"R6", 1, 1, NULL, 0, 0, 0}, {"R7", 1, 4, NULL, 0, 0, 0}, {"R8", 1, 3, NULL, 0, 0, 0},
    {"R9", 1, 2, NULL, 0, 0, 0}, {"R10", 1, 4, NULL, 0, 0, 0},
    {"W1", 1, 1, NULL, 0, 0, 0}, {"W2", 1, 3, NULL, 0, 0, 0}, {"W3", 1, 1, NULL, 0, 0, 0}, {"W4", 1, 1, NULL, 0, 0, 0},
    {"W5", 1, 1, NULL, 0, 0, 0}, {"W6", 1, 1, NULL, 0, 0, 0}, {"W7", 1, 1, NULL, 0, 0, 0}, {"W8", 1, 2, NULL, 0, 0, 0},
    {"W9", 1, 1, NULL, 0, 0, 0},
    {"P1", 1, 5, NULL, 0, 0, 0}, {"P2", 1, 2, NULL, 0, 0, 0}, {"P3", 1, 3, NULL, 0, 0, 0}, {"P4", 1, 3, NULL, 0, 0, 0},
    {"P5", 1, 2, NULL, 0, 0, 0}, {"P6", 1, 5, NULL, 0, 0, 0}, {"P7", 1, 2, NULL, 0, 0, 0},
    {"S1", 1, 4, NULL, 0, 0, 0}, {"S2", 1, 2, NULL, 0, 0, 0}, {"S3", 1, 3, NULL, 0, 0, 0}, {"S4", 1, 1, NULL, 0, 0, 0},
    {"S5", 1, 3, NULL, 0, 0, 0},
    {"S6", 1, 0, "Contrary, Mirror Armor, Defiant, Sap Sipper, Liquid Ooze, Big Root: not run by the GC", 0, 0, 0},
    {"L1", 1, 6, NULL, 0, 0, 0}, {"L2", 1, 1, NULL, 0, 0, 0}, {"L3", 1, 2, NULL, 0, 0, 0}, {"L4", 1, 2, NULL, 0, 0, 0},
    {"L5", 1, 2, NULL, 0, 0, 0}, {"L6", 1, 3, NULL, 0, 0, 0}, {"L7", 1, 2, NULL, 0, 0, 0}, {"L8", 1, 2, NULL, 0, 0, 0},
    {"L9", 1, 1, NULL, 0, 0, 0}, {"L10", 1, 1, NULL, 0, 0, 0},
    {"L11", 1, 0, "Rapid Spin: not run by the GC", 0, 0, 0},
    {"N1", 1, 1, NULL, 0, 0, 0}, {"N2", 1, 1, NULL, 0, 0, 0}, {"N3", 1, 1, NULL, 0, 0, 0},
    {"X1", 1, 5, NULL, 0, 0, 0}, {"X2", 1, 3, NULL, 0, 0, 0}, {"X3", 1, 1, NULL, 0, 0, 0}, {"X4", 1, 1, NULL, 0, 0, 0},
    {"X5", 1, 3, NULL, 0, 0, 0},
    {"Z1", 2, 2, NULL, 0, 0, 0}, {"Z2", 2, 4, NULL, 0, 0, 0}, {"Z3", 2, 5, NULL, 0, 0, 0}, {"Z4", 2, 5, NULL, 0, 0, 0},
    {"Z5", 2, 2, NULL, 0, 0, 0}, {"Z6", 2, 3, NULL, 0, 0, 0}, {"Z7", 2, 2, NULL, 0, 0, 0}, {"Z8", 2, 2, NULL, 0, 0, 0},
    {"Z9", 2, 1, NULL, 0, 0, 0}, {"Z10", 2, 6, NULL, 0, 0, 0}, {"Z11", 2, 1, NULL, 0, 0, 0}, {"Z12", 2, 2, NULL, 0, 0, 0},
    {"Z13", 2, 10, NULL, 0, 0, 0}, {"Z14", 2, 5, NULL, 0, 0, 0},
    {"N4", 2, 1, NULL, 0, 0, 0}, {"N5", 2, 1, NULL, 0, 0, 0}, {"N6", 2, 1, NULL, 0, 0, 0},
    {"Y1", 2, 1, NULL, 0, 0, 0}, {"Y2", 2, 1, NULL, 0, 0, 0},
    {"C1", 3, 5, NULL, 0, 0, 0}, {"C2", 3, 3, NULL, 0, 0, 0}, {"C3", 3, 2, NULL, 0, 0, 0}, {"C4", 3, 10, NULL, 0, 0, 0},
    {"C5", 3, 8, NULL, 0, 0, 0}, {"C6", 3, 4, NULL, 0, 0, 0}, {"C7", 3, 2, NULL, 0, 0, 0}, {"C8", 3, 3, NULL, 0, 0, 0},
    {"C9", 3, 1, NULL, 0, 0, 0},
};
enum { E8_ROWS = sizeof e8_rows / sizeof *e8_rows };

// What a case is for (M4-B1i): a move's own rules, or the common base of the
// HP operations (rounding, bounds, end-of-turn order, items, faints, old
// features beside the new ones).
static const char *const e8_common_rows[] = {"R10", "W7", "W8", "P2", "P3", "P5", "P6", "L5", "L6", "L8", "L10",
                                             "N1", "X1", "X2", "X3", "X4"};
static bool e8_common(const char *row) {
    for (unsigned i = 0; i < sizeof e8_common_rows / sizeof *e8_common_rows; ++i)
        if (!strcmp(row, e8_common_rows[i])) return true;
    return false;
}

// The running case.
static struct {
    E8Row *row;
    unsigned index;
    unsigned battles, started;    // battles asked for and started
    unsigned turns, advanced;     // turns asked for and completed
    unsigned rejected;            // commands the core refused
    unsigned uses;                // EV_MOVE_USED of an E8 move
    unsigned checks, failed;
    unsigned hidden;              // HP changes the event log does not show
    bool guard;                   // what it checks holds without the feature too
} e8;
static unsigned e8_total_planned[4], e8_total_done[4], e8_total_started[4], e8_total_battles[4];
static bool e8_verbose(void) { return getenv("E8_DEBUG") != NULL; }

static bool e8_check_(const char *text, long got, long want) {
    ++e8.checks;
    if (got == want) return true;
    ++e8.failed;
    if (e8_verbose()) printf("  e8 %s#%u: %s = %ld, want %ld\n", e8.row->row, e8.index, text, got, want);
    return false;
}
#define E8_EQ(got, want) e8_check_(#got, (long)(got), (long)(want))
#define E8_OK(cond) e8_check_(#cond, (cond) != 0, 1)

static void e8_case(const char *row) {
    memset(&e8, 0, sizeof e8);
    for (unsigned i = 0; i < E8_ROWS; ++i)
        if (!strcmp(e8_rows[i].row, row)) e8.row = &e8_rows[i];
    assert(e8.row);  // a case of a row that is not planned
    e8.index = ++e8.row->ran;
}
// The end of a case: the comparisons and the uses of E8 moves it had to make.
static void e8_end(unsigned checks, unsigned uses) {
    const uint8_t g = e8.row->group;
    e8_total_planned[g] += checks;
    e8_total_done[g] += e8.checks;
    e8_total_battles[g] += e8.battles;
    e8_total_started[g] += e8.started;
    const bool ok = e8.battles && e8.started == e8.battles && e8.turns && e8.advanced == e8.turns && !e8.rejected &&
                    !e8.hidden && checks && e8.checks == checks && !e8.failed && e8.uses == uses;
    if (ok) ++e8.row->passed;
    if (ok && e8.guard) ++e8.row->vacuous;  // counted apart in the baseline
    if (!ok && e8_verbose())
        printf("  e8 %s#%u: %u/%u battles, %u/%u turns, %u rejected, %u/%u checks (%u failed), %u/%u uses, %u hidden\n",
               e8.row->row, e8.index, e8.started, e8.battles, e8.advanced, e8.turns, e8.rejected, e8.checks, checks,
               e8.failed, e8.uses, uses, e8.hidden);
}

static V20Run e8_run;
// Every random number drawn in the last turn, by the number of events before it.
static unsigned e8_drawn[256], e8_draws;
void battle_rng_drawn(const Battle *b, uint32_t value) {
    (void)value;
    if (b == &e8_run.b && e8_draws < sizeof e8_drawn / sizeof *e8_drawn) e8_drawn[e8_draws++] = e8_run.log.count;
}
static bool e8_go_seed(const BattleRequest *r, uint32_t seed) {
    const E8Patch p = {.version = E8_V26};
    const unsigned before = e8_patched;
    ++e8.battles;
    if (e8_try(&e8_run.b, &e8_run.log, r, &p, seed) != E8_STARTED) return false;
#ifndef GC_TEST_E8_BASELINE
    if (e8_patched == before) return false;  // no E8 move was written: not an E8 battle
#else
    (void)before;
#endif
    ++e8.started;
    return true;
}
static bool e8_go(const BattleRequest *r) { return e8_go_seed(r, 7); }

// The HP events of the last call: the last one of each Pokemon on the field
// must say the HP it has. `before` is the HP before the call.
static bool e8_hp_event(const BattleEvent *e) {
    switch (e->kind) {
    case EV_DAMAGE: case EV_RECOIL: case EV_RESIDUAL: case EV_HEAL: case EV_DRAIN: case EV_CONFUSION_HIT:
    case EV_SUBSTITUTE: case EV_ABILITY_DAMAGE: case EV_WEATHER_DAMAGE: case EV_TERRAIN_HEAL: case EV_ITEM_HEAL:
    case EV_ITEM_DAMAGE: return true;
    default: return e->kind == E8_EV_HP_SHARE;
    }
}
static void e8_watch(const uint16_t before[2][BATTLE_MAX_PER_SIDE]) {
    const Battle *b = &e8_run.b;
    const EventLog *log = &e8_run.log;
    for (unsigned i = 0; i < log->count; ++i) {
        const BattleEvent *e = &log->events[i];
        if (e->kind != EV_MOVE_USED) continue;
        e8.uses += e->move_id == E8_ROOST || e->move_id == E8_REST || e->move_id == E8_WISH || e->move_id == E8_SPLIT ||
                   e->move_id == E8_SAP || e->move_id == E8_SEED || e->move_id == E8_TALK;
    }
    for (uint8_t side = 0; side < 2; ++side)
        for (unsigned k = 0; k < b->sides[side].count; ++k) {
            const Battler *mon = &b->sides[side].battlers[k];
            if (mon->hp > mon->max_hp) ++e8.hidden;
            if (mon->hp == before[side][k]) continue;
            bool shown = false;  // some event of this side ends at this HP
            for (unsigned i = 0; i < log->count && !shown; ++i)
                shown = e8_hp_event(&log->events[i]) && log->events[i].target.side == side &&
                        log->events[i].hp_after == mon->hp;
            if (!shown) ++e8.hidden;
        }
}
static void e8_hps(uint16_t out[2][BATTLE_MAX_PER_SIDE]) {
    memset(out, 0, 2 * BATTLE_MAX_PER_SIDE * sizeof(uint16_t));
    for (uint8_t side = 0; side < 2; ++side)
        for (unsigned k = 0; k < e8_run.b.sides[side].count; ++k) out[side][k] = e8_run.b.sides[side].battlers[k].hp;
}
// One turn. A position whose next action is forced (recharge) takes no command.
static void e8_turn_n(const Action *a, unsigned n) {
    Battle *b = &e8_run.b;
    uint16_t before[2][BATTLE_MAX_PER_SIDE];
    e8_hps(before);
    const unsigned turn = b->turn;
    ++e8.turns;
    for (unsigned i = 0; i < n; ++i) {
        Action forced;
        if (!battle_forced_action(b, a[i].user, &forced) && !battle_validate_action(b, &a[i])) ++e8.rejected;
    }
    e8_draws = 0;
    battle_run_turn(b, a, n, &e8_run.log);
    e8_watch(before);
    if (b->turn == turn + 1 || battle_pending_pivot(b, NULL)) ++e8.advanced;
}
static void e8_turn(Action p, Action o) { e8_turn_n((Action[]){p, o}, 2); }
static void e8_replace(uint8_t side, uint8_t slot, uint8_t reserve) {
    if (!battle_replace(&e8_run.b, (Position){side, slot}, reserve, &e8_run.log)) ++e8.rejected;
}

static const Position E8_P = {0, 0}, E8_O = {1, 0};
static Battler *e8_mon(uint8_t side, uint8_t slot) { return at_pos(&e8_run.b, side, slot); }
static unsigned e8_hp(uint8_t side, uint8_t slot) { return e8_mon(side, slot)->hp; }
static Action e8_use(uint8_t side, uint8_t slot) { return slot_move(side, 0, 0, slot); }
static Action e8_wait(uint8_t side) { return v19_wait(side, 0); }
static Action e8_switch(uint8_t side, uint8_t slot, uint8_t reserve) {
    return (Action){.kind = ACT_SWITCH, .user = {side, slot}, .reserve = reserve};
}
static unsigned e8_events(EventKind kind, uint16_t move_id) {
    unsigned n = 0;
    for (unsigned i = 0; i < e8_run.log.count; ++i)
        n += e8_run.log.events[i].kind == kind && (!move_id || e8_run.log.events[i].move_id == move_id);
    return n;
}
// The move ids a position ran in the last turn, in order.
static unsigned e8_ran(uint8_t side, uint8_t slot, unsigned nth) {
    for (unsigned i = 0; i < e8_run.log.count; ++i) {
        const BattleEvent *e = &e8_run.log.events[i];
        if (e->kind == EV_MOVE_USED && e->user.side == side && e->user.slot == slot && nth-- == 0) return e->move_id;
    }
    return 0;
}
// The nth HP change of the last turn, as side * 100000 + slot * 10000 + HP after it.
static long e8_hp_step(unsigned nth) {
    for (unsigned i = 0; i < e8_run.log.count; ++i) {
        const BattleEvent *e = &e8_run.log.events[i];
        if (e8_hp_event(e) && nth-- == 0) return e->target.side * 100000L + e->target.slot * 10000L + e->hp_after;
    }
    return -1;
}
#define E8_STEP(side, slot, hp) ((side) * 100000L + (slot) * 10000L + (hp))
static unsigned e8_sel(uint8_t side, uint8_t slot) {
    unsigned mask = 0;
    for (unsigned s = 0; s < 4; ++s)
        if (battle_command_targets(&e8_run.b, (Position){side, slot}, s)) mask |= 1u << s;
    return mask;
}
static unsigned e8_slp(uint8_t side) {  // the sleep counter, 0 = not asleep
    const uint32_t s = e8_mon(side, 0)->status;
    return BATTLE_CONDITION_KIND(s) == BST_SLEEP ? BATTLE_CONDITION_COUNTER(s) : 0;
}

// --------------------------------------------------------------- the battles

static const BattleItem E8_NONE;
static BattleMove e8_hit(uint16_t power, uint8_t type) { return ref_move(power, type, BCAT_PHYSICAL); }

// Slot 0 `first`, slot 1 the wait move; E8 moves get their ids.
static void e8_slot(BattleEntry *e, unsigned slot, BattleMove m) {
    const uint16_t id = e8_id(&m);
    set_move(e, slot, id ? id : (uint16_t)(E8_HIT + slot), m, 10);
}
static void e8_put(BattleEntry *e, uint16_t hp, uint16_t max_hp, uint16_t speed, BattleItem item, BattleMove first) {
    v19_mon(e, max_hp, hp, speed, item, first);
    e8_slot(e, 0, first);
}
static void e8_types(BattleEntry *e, uint8_t a, uint8_t b) {
    e->mon.type_count = a == b ? 1 : 2;
    e->mon.types[0] = a, e->mon.types[1] = b;
}
static void e8_status(BattleEntry *e, uint8_t kind, uint8_t counter) { e->record.status = BATTLE_CONDITION(kind, counter); }
static void e8_base(BattleRequest *r, uint8_t format) {
    make_consumable(r, format);
    r->version = BATTLE_REQUEST_VERSION_SWITCH_ORDER;
    r->rules |= RULE_NO_CRITICAL_HITS;
    uint8_t *chart = r->type_chart;
    chart[R_GROUND * r->type_count + R_FLYING] = 0;
    chart[R_GROUND * r->type_count + R_STEEL] = 8;
    chart[R_FIGHTING * r->type_count + R_FLYING] = 2;
    chart[R_FIGHTING * r->type_count + R_NORMAL] = 8;
    chart[R_GHOST * r->type_count + R_NORMAL] = 0;
    chart[R_NORMAL * r->type_count + R_GHOST] = 0;
    chart[R_GRASS * r->type_count + R_GRASS] = 2;
}
static void e8_single(BattleRequest *r, uint16_t php, uint16_t pmax, uint16_t pspeed, BattleMove pmove, uint16_t ohp,
                      uint16_t omax, uint16_t ospeed, BattleMove omove) {
    e8_base(r, BATTLE_FORMAT_SINGLE);
    e8_put(&r->player[0], php, pmax, pspeed, E8_NONE, pmove);
    e8_put(&r->opponent[0], ohp, omax, ospeed, E8_NONE, omove);
}
// Double: hp, max HP and speed in battler order (player left, opponent left, player right, opponent right).
static void e8_double(BattleRequest *r, const uint16_t v[4][3], const BattleMove m[4]) {
    e8_base(r, BATTLE_FORMAT_DOUBLE);
    for (unsigned k = 0; k < 4; ++k)
        e8_put(k & 1 ? &r->opponent[k / 2] : &r->player[k / 2], v[k][0], v[k][1], v[k][2], E8_NONE, m[k]);
}
static void e8_reserve(BattleRequest *r, uint8_t side, uint16_t hp, uint16_t max_hp) {
    add_reserve(r, side);
    BattleEntry *e = side ? &r->opponent[r->opponent_count - 1] : &r->player[r->player_count - 1];
    const uint8_t slot = e->record.slot;
    e8_put(e, hp, max_hp, 10, E8_NONE, wait_move());
    e->record.slot = slot;
}
static BattleMove e8_roar(void) {
    BattleMove m = status_move(BTARGET_SINGLE, 0);
    push(&m, fx(BEFF_FORCE_OUT, BWHO_TARGET, 0, 0, 0, 0));
    return m;
}
static BattleMove e8_guard_move(uint8_t kind) {  // Protect or Substitute
    BattleMove m = status_move(BTARGET_SELF, 0);
    push(&m, kind == BEFF_PROTECT ? fx(BEFF_PROTECT, BWHO_USER, 0, 3, 0, 0) : fx(BEFF_SUBSTITUTE, BWHO_USER, 0, 0, 0, 0));
    return m;
}
static BattleMove e8_limit(uint8_t kind) {  // the measured V24 limits
    static const uint8_t turns[] = {0, 4, 4, 4, 0};
    BattleMove m = status_move(BTARGET_SINGLE, 0);
    push(&m, fx(BEFF_LIMIT, BWHO_TARGET, 0, kind, kind == BLIMIT_TAUNT || kind == BLIMIT_ENCORE ? -1 : 0, turns[kind]));
    return m;
}
static BattleItem e8_band(void) {
    BattleItem it = {.cls = BICLASS_RECORDS, .count = 2, .source = 442};
    it.records[0].kind = BITEM_MODIFIER;
    it.records[0].mod.stage = ST(BMOD_ATTACK, BCAT_PHYSICAL);
    it.records[0].mod.percent = 150;
    it.records[1].kind = BITEM_MOVE_LIMIT;
    it.records[1].arg0 = BIML_CHOICE_LOCK;
    return it;
}
static BattleMove e8_sleep_move(void) { return v19_status(BST_SLEEP); }

// ============================================================ first half

static void e8_roost_cases(BattleRequest *r) {
    // R1: Ground after Roost hits a dual type on the type left (Normal x1, Steel x2).
    static const uint8_t left[] = {R_NORMAL, R_STEEL};
    for (unsigned k = 0; k < 2; ++k) {
        e8_case("R1");
        e8_single(r, 300, 600, 100, e8_roost(), 500, 500, 10, e8_hit(100, R_GROUND));
        e8_types(&r->player[0], left[k], R_FLYING);
        if (e8_go(r)) {
            e8_turn(e8_use(0, 0), e8_use(1, 0));
            const BattleEvent *d = v20_nth(&e8_run.log, EV_DAMAGE, 0, 0);
            E8_EQ(d ? d->effectiveness : 0, k ? 8 : 4);
            E8_EQ(e8_events(EV_HEAL, E8_ROOST), 1);
            E8_OK(d && e8_hp(0, 0) == 600u - d->amount);
        }
        e8_end(3, 1);
    }
    // R2: Flying alone is Normal for the turn: Fighting x2, Ghost x0.
    for (unsigned k = 0; k < 2; ++k) {
        e8_case("R2");
        e8_single(r, 300, 600, 100, e8_roost(), 500, 500, 10, e8_hit(60, k ? R_GHOST : R_FIGHTING));
        e8_types(&r->player[0], R_FLYING, R_FLYING);
        if (e8_go(r)) {
            e8_turn(e8_use(0, 0), e8_use(1, 0));
            const BattleEvent *d = v20_nth(&e8_run.log, EV_DAMAGE, 0, 0);
            E8_EQ(d ? d->effectiveness : 0, k ? 0 : 8);
            E8_EQ(e8_hp(0, 0) == 600, k);
        }
        e8_end(2, 1);
    }
    // R3: Flying again after the turn, and before a slower Roost.
    e8_case("R3");
    e8_single(r, 300, 600, 100, e8_roost(), 500, 500, 10, e8_hit(100, R_GROUND));
    e8_types(&r->player[0], R_NORMAL, R_FLYING);
    if (e8_go(r)) {
        e8_turn(e8_use(0, 0), e8_wait(1));
        E8_EQ(e8_hp(0, 0), 600);
        e8_turn(e8_wait(0), e8_use(1, 0));
        E8_EQ(e8_hp(0, 0), 600);
        E8_EQ(e8_events(EV_NO_EFFECT, 0), 1);
        E8_EQ(e8_mon(0, 0)->type_count, 2);
        E8_EQ(e8_mon(0, 0)->stat_stages[BSTAT_ACC], 1);  // the wait move only: no stand-in left
    }
    e8_end(5, 1);
    e8_case("R3");
    e8_single(r, 300, 600, 10, e8_roost(), 500, 500, 100, e8_hit(100, R_GROUND));
    e8_types(&r->player[0], R_NORMAL, R_FLYING);
    if (e8_go(r)) {
        e8_turn(e8_use(0, 0), e8_use(1, 0));
        E8_EQ(e8_events(EV_NO_EFFECT, 0), 1);
        E8_EQ(e8_hp(0, 0), 600);
        E8_EQ(e8_mon(0, 0)->stat_stages[BSTAT_ACC], 0);
    }
    e8_end(3, 1);
    // R4: at full HP it fails, spends the PP and keeps the type.
    e8_case("R4");
    e8_single(r, 300, 300, 100, e8_roost(), 500, 500, 10, e8_hit(100, R_GROUND));
    e8_types(&r->player[0], R_NORMAL, R_FLYING);
    if (e8_go(r)) {
        e8_turn(e8_use(0, 0), e8_use(1, 0));
        E8_EQ(e8_events(EV_FAIL, E8_ROOST), 1);
        E8_EQ(e8_events(EV_NO_EFFECT, 0), 1);
        E8_EQ(e8_hp(0, 0), 300);
        E8_EQ(e8_mon(0, 0)->pp[0], 9);
        E8_EQ(e8_mon(0, 0)->stat_stages[BSTAT_ACC], 0);
    }
    e8_end(5, 1);
    // R5: Levitate still keeps the user off the ground.
    e8_case("R5");
    e8_single(r, 100, 600, 100, e8_roost(), 500, 500, 10, e8_hit(100, R_GROUND));
    e8_types(&r->player[0], R_DRAGON, R_FLYING);
    give(&r->player[0], T_LEVITATE);
    if (e8_go(r)) {
        e8_turn(e8_use(0, 0), e8_use(1, 0));
        E8_EQ(e8_hp(0, 0), 400);
        E8_EQ(e8_events(EV_DAMAGE, 0), 0);
        E8_EQ(e8_mon(0, 0)->stat_stages[BSTAT_ACC], 0);
    }
    e8_end(3, 1);
    // R6: Grassy Terrain heals it at the end of that turn only.
    e8_case("R6");
    e8_single(r, 100, 640, 1, e8_roost(), 500, 500, 10, terrain_move(BTERRAIN_GRASSY));
    e8_types(&r->player[0], R_NORMAL, R_FLYING);
    if (e8_go(r)) {
        e8_turn(e8_use(0, 0), e8_use(1, 0));
        E8_EQ(e8_hp(0, 0), 460);
        e8_turn(e8_wait(0), e8_wait(1));
        E8_EQ(e8_hp(0, 0), 460);
    }
    e8_end(2, 1);
    // R7: grounded for Electric (no sleep), Misty (Dragon halved); airborne again on the next turn (Psychic).
    e8_case("R7");
    {
        static const uint16_t v[4][3] = {{300, 600, 50}, {500, 500, 10}, {500, 500, 100}, {500, 500, 5}};
        e8_double(r, v, (BattleMove[]){e8_roost(), e8_sleep_move(), terrain_move(BTERRAIN_ELECTRIC), wait_move()});
        e8_types(&r->player[0], R_NORMAL, R_FLYING);
        if (e8_go(r)) {
            e8_turn_n((Action[]){move(0, 0, 0), move(1, 0, 0), move(0, 1, 0), v19_wait(1, 1)}, 4);
            E8_EQ(e8_mon(0, 0)->status, 0);
            E8_EQ(e8_events(EV_TERRAIN_BLOCK, 0), 1);
        }
        e8_end(2, 1);
    }
    e8_case("R7");
    {
        unsigned taken[2] = {0, 0};
        for (unsigned k = 0; k < 2; ++k) {  // the same hit with Roost (halved) and at full HP (Roost fails)
            static const uint16_t v[2][4][3] = {{{300, 600, 50}, {500, 500, 10}, {500, 500, 100}, {500, 500, 5}},
                                                {{600, 600, 50}, {500, 500, 10}, {500, 500, 100}, {500, 500, 5}}};
            e8_double(r, v[k], (BattleMove[]){e8_roost(), e8_hit(120, R_DRAGON), terrain_move(BTERRAIN_MISTY), wait_move()});
            e8_types(&r->player[0], R_NORMAL, R_FLYING);
            if (!e8_go(r)) continue;
            e8_turn_n((Action[]){move(0, 0, 0), move(1, 0, 0), move(0, 1, 0), v19_wait(1, 1)}, 4);
            taken[k] = 600 - e8_hp(0, 0);
        }
        if (e8.started == 2) {
            E8_OK(taken[0] > 0);
            E8_OK(taken[0] * 10 >= taken[1] * 4 && taken[0] * 10 <= taken[1] * 6);
        }
        e8_end(2, 2);
    }
    e8_case("R7");
    e8_single(r, 300, 600, 5, e8_roost(), 500, 500, 10, terrain_move(BTERRAIN_PSYCHIC));
    e8_types(&r->player[0], R_NORMAL, R_FLYING);
    e8_slot(&r->opponent[0], 2, t_priority(40, 1));
    if (e8_go(r)) {
        e8_turn(e8_use(0, 0), e8_use(1, 0));
        E8_EQ(e8_hp(0, 0), 600);
        E8_EQ(e8_mon(0, 0)->stat_stages[BSTAT_ACC], 0);
        e8_turn(e8_wait(0), e8_use(1, 2));
        E8_OK(e8_hp(0, 0) < 600);
    }
    e8_end(3, 1);
    // R7: with Roost failing (full HP) the user stays airborne: asleep on Electric Terrain.
    e8_case("R7");
    {
        static const uint16_t v[4][3] = {{600, 600, 50}, {500, 500, 10}, {500, 500, 100}, {500, 500, 5}};
        e8_double(r, v, (BattleMove[]){e8_roost(), e8_sleep_move(), terrain_move(BTERRAIN_ELECTRIC), wait_move()});
        e8_types(&r->player[0], R_NORMAL, R_FLYING);
        if (e8_go(r)) {
            e8_turn_n((Action[]){move(0, 0, 0), move(1, 0, 0), move(0, 1, 0), v19_wait(1, 1)}, 4);
            E8_OK(e8_slp(0) > 0);
            E8_EQ(e8_mon(0, 0)->stat_stages[BSTAT_ACC], 0);
        }
        e8_end(2, 1);
    }
    // R8: sand reads the type left: Steel and Rock immune, a Flying type alone (Normal) not.
    static const uint8_t sand[] = {R_STEEL, R_ROCK, R_FLYING};
    for (unsigned k = 0; k < 3; ++k) {
        e8_case("R8");
        e8_single(r, 100, 640, 1, e8_roost(), 500, 500, 10, weather_move(BWEATHER_SANDSTORM, 5));
        e8_types(&r->player[0], sand[k], R_FLYING);
        if (e8_go(r)) {
            e8_turn(e8_use(0, 0), e8_use(1, 0));
            E8_EQ(e8_hp(0, 0), k == 2 ? 380 : 420);
            E8_EQ(e8_mon(0, 0)->stat_stages[BSTAT_ACC], 0);
        }
        e8_end(2, 1);
    }
    // R9: dragged out on that turn, after Ground has hit it: the Pokemon that comes in, and the user when it is
    // back, are Flying.
    for (unsigned back = 0; back < 2; ++back) {
        e8_case("R9");
        static const uint16_t v[4][3] = {{300, 600, 100}, {500, 500, 10}, {500, 500, 20}, {500, 500, 50}};
        e8_double(r, v, (BattleMove[]){e8_roost(), e8_roar(), wait_move(), e8_hit(100, R_GROUND)});
        e8_types(&r->player[0], R_NORMAL, R_FLYING);
        e8_reserve(r, 0, 500, 500);
        e8_types(&r->player[2], R_NORMAL, R_FLYING);
        if (e8_go(r)) {
            e8_turn_n((Action[]){move(0, 0, 0), move(1, 0, 0), v19_wait(0, 1), move(1, 1, 0)}, 4);
            const unsigned left_with = e8_run.b.sides[0].battlers[0].hp;
            E8_OK(left_with < 600);
            E8_EQ(e8_hp(0, 0), 500);
            e8_turn_n((Action[]){back ? e8_switch(0, 0, 0) : v19_wait(0, 0), v19_wait(1, 0), v19_wait(0, 1),
                                 move(1, 1, 0)}, 4);
            E8_EQ(e8_hp(0, 0), back ? left_with : 500);
            E8_EQ(e8_events(EV_NO_EFFECT, 0), 1);
        }
        e8_end(4, 1);
    }
    // R10: half of the max HP rounded down, up to the max HP, at least 1.
    static const uint16_t v[][3] = {{100, 301, 250}, {200, 301, 301}, {300, 301, 301}, {1, 3, 2}};
    for (unsigned k = 0; k < 4; ++k) {
        e8_case("R10");
        e8_single(r, v[k][0], v[k][1], 100, e8_roost(), 500, 500, 10, wait_move());
        if (e8_go(r)) {
            e8_turn(e8_use(0, 0), e8_wait(1));
            const BattleEvent *h = v20_nth(&e8_run.log, EV_HEAL, 0, 0);
            E8_EQ(e8_hp(0, 0), v[k][2]);
            E8_EQ(h ? h->amount : 0, v[k][2] - v[k][0]);
            E8_EQ(e8_mon(0, 0)->stat_stages[BSTAT_ACC], 0);
        }
        e8_end(3, 1);
    }
}

static void e8_wish_cases(BattleRequest *r) {
    // W1: nothing on the turn of use, half the max HP at the end of the next one, once.
    e8_case("W1");
    e8_single(r, 100, 301, 100, e8_wish(), 500, 500, 10, wait_move());
    if (e8_go(r)) {
        static const uint16_t hp[] = {100, 250, 250, 250};
        for (unsigned t = 0; t < 4; ++t) {
            e8_turn(t ? e8_wait(0) : e8_use(0, 0), e8_wait(1));
            E8_EQ(e8_hp(0, 0), hp[t]);
            E8_EQ(e8_events(EV_HEAL, E8_WISH), t == 1);
        }
    }
    e8_end(8, 1);
    // W2: the replacement gets the user's amount, up to its own max HP.
    static const uint16_t w2[][3] = {{401, 300, 201}, {201, 500, 101}, {700, 300, 300}};
    for (unsigned k = 0; k < 3; ++k) {
        e8_case("W2");
        e8_single(r, w2[k][0], w2[k][0], 100, e8_wish(), 500, 500, 10, wait_move());
        e8_reserve(r, 0, 1, w2[k][1]);
        if (e8_go(r)) {
            e8_turn(e8_use(0, 0), e8_wait(1));
            e8_turn(e8_switch(0, 0, 1), e8_wait(1));
            E8_EQ(e8_hp(0, 0), w2[k][2]);
            E8_EQ(e8_run.b.sides[0].battlers[0].hp, w2[k][0]);
        }
        e8_end(2, 1);
    }
    // W3: a second one fails while the first waits (PP spent, no delay); it works again after the heal.
    e8_case("W3");
    e8_single(r, 1, 200, 100, e8_wish(), 500, 500, 10, wait_move());
    if (e8_go(r)) {
        static const uint16_t hp[] = {1, 101, 101, 200};
        static const uint8_t fails[] = {0, 1, 0, 0};
        for (unsigned t = 0; t < 4; ++t) {
            e8_turn(t < 3 ? e8_use(0, 0) : e8_wait(0), e8_wait(1));
            E8_EQ(e8_hp(0, 0), hp[t]);
            E8_EQ(e8_events(EV_FAIL, E8_WISH), fails[t]);
        }
        E8_EQ(e8_mon(0, 0)->pp[0], 7);
    }
    e8_end(9, 3);
    // W4: one per position, in Speed order.
    e8_case("W4");
    {
        static const uint16_t v[4][3] = {{1, 200, 10}, {1, 240, 20}, {1, 220, 30}, {1, 260, 40}};
        e8_double(r, v, (BattleMove[]){e8_wish(), e8_wish(), e8_wish(), e8_wish()});
        if (e8_go(r)) {
            e8_turn_n((Action[]){move(0, 0, 0), move(1, 0, 0), move(0, 1, 0), move(1, 1, 0)}, 4);
            E8_EQ(e8_hp_step(0), -1);
            e8_turn_n((Action[]){v19_wait(0, 0), v19_wait(1, 0), v19_wait(0, 1), v19_wait(1, 1)}, 4);
            E8_EQ(e8_hp_step(0), E8_STEP(1, 1, 131));
            E8_EQ(e8_hp_step(1), E8_STEP(0, 1, 111));
            E8_EQ(e8_hp_step(2), E8_STEP(1, 0, 121));
            E8_EQ(e8_hp_step(3), E8_STEP(0, 0, 101));
            E8_EQ(e8_hp_step(4), -1);
        }
        e8_end(6, 4);
    }
    // W5: it comes true after the user fainted, for the replacement.
    e8_case("W5");
    e8_single(r, 1, 400, 100, e8_wish(), 500, 500, 10, e8_hit(40, R_NORMAL));
    e8_reserve(r, 0, 1, 500);
    if (e8_go(r)) {
        e8_turn(e8_use(0, 0), e8_use(1, 0));
        E8_OK(e8_run.b.sides[0].battlers[0].fainted);
        e8_replace(0, 0, 1);
        e8_turn(e8_wait(0), e8_wait(1));
        E8_EQ(e8_hp(0, 0), 201);
    }
    e8_end(2, 1);
    // W6: lost if nobody stands there when it is due.
    e8_case("W6");
    e8_single(r, 1, 400, 100, e8_wish(), 500, 500, 10, e8_hit(40, R_NORMAL));
    e8_reserve(r, 0, 1, 500);
    if (e8_go(r)) {
        e8_turn(e8_use(0, 0), e8_wait(1));
        E8_EQ(e8_mon(0, 0)->stat_stages[BSTAT_ACC], 0);
        e8_turn(e8_wait(0), e8_use(1, 0));
        E8_EQ(e8_events(EV_HEAL, 0), 0);
        e8_replace(0, 0, 1);
        e8_turn(e8_wait(0), e8_wait(1));
        E8_EQ(e8_hp(0, 0), 1);
        e8_turn(e8_wait(0), e8_wait(1));
        E8_EQ(e8_hp(0, 0), 1);
    }
    e8_end(4, 1);
    // W7: used up at full HP; a later loss is not healed, and Wish works again.
    e8_case("W7");
    e8_single(r, 300, 300, 100, e8_wish(), 500, 500, 10, e8_hit(40, R_NORMAL));
    if (e8_go(r)) {
        e8_turn(e8_use(0, 0), e8_wait(1));
        E8_EQ(e8_events(EV_FAIL, 0), 0);
        e8_turn(e8_wait(0), e8_wait(1));
        E8_EQ(e8_events(EV_HEAL, 0), 0);
        e8_turn(e8_use(0, 0), e8_use(1, 0));
        const unsigned low = e8_hp(0, 0);
        E8_OK(low < 300);
        E8_EQ(e8_events(EV_FAIL, 0), 0);
        e8_turn(e8_wait(0), e8_wait(1));
        E8_EQ(e8_hp(0, 0), low + 150 > 300 ? 300 : low + 150);
    }
    e8_end(5, 2);
    // W8: weather, Wish, Leftovers, poison; and the weather may faint the Pokemon first.
    e8_case("W8");
    e8_single(r, 41, 160, 100, e8_wish(), 500, 500, 10, weather_move(BWEATHER_SANDSTORM, 5));
    hold(&r->player[0], I_LEFTOVERS18);
    e8_status(&r->player[0], BST_POISON, 0);
    if (e8_go(r)) {
        e8_turn(e8_use(0, 0), e8_wait(1));
        E8_EQ(e8_hp(0, 0), 31);
        e8_turn(e8_wait(0), e8_use(1, 0));
        static const uint16_t hp[] = {21, 101, 111, 91};
        unsigned n = 0;
        for (unsigned i = 0; i < 8 && n < 4; ++i) {  // the player's own steps (sand hits the foe too)
            const long step = e8_hp_step(i);
            if (step >= 100000) continue;
            E8_EQ(step, hp[n++]);
            if (step < 0) break;
        }
    }
    e8_end(5, 1);
    e8_case("W8");
    e8_single(r, 10, 160, 100, e8_wish(), 500, 500, 10, weather_move(BWEATHER_SANDSTORM, 5));
    e8_reserve(r, 0, 5, 320);
    if (e8_go(r)) {
        e8_turn(e8_use(0, 0), e8_wait(1));
        E8_EQ(e8_mon(0, 0)->stat_stages[BSTAT_ACC], 0);
        e8_turn(e8_wait(0), e8_use(1, 0));
        E8_OK(e8_run.b.sides[0].battlers[0].fainted);
        E8_EQ(e8_events(EV_HEAL, 0), 0);
        e8_replace(0, 0, 1);
        E8_EQ(e8_hp(0, 0), 5);
    }
    e8_end(4, 1);
    // W9: several switches in the due turn (the V25 order): whoever ends there is healed.
    e8_case("W9");
    {
        static const uint16_t v[4][3] = {{400, 400, 10}, {500, 500, 20}, {100, 300, 30}, {500, 500, 40}};
        e8_double(r, v, (BattleMove[]){e8_wish(), wait_move(), wait_move(), wait_move()});
        e8_reserve(r, 0, 1, 500);
        e8_reserve(r, 0, 2, 500);
        e8_reserve(r, 1, 300, 300);
        if (e8_go(r)) {
            e8_turn_n((Action[]){move(0, 0, 0), v19_wait(1, 0), v19_wait(0, 1), v19_wait(1, 1)}, 4);
            e8_turn_n((Action[]){e8_switch(0, 0, 2), e8_switch(1, 0, 2), e8_switch(0, 1, 3), v19_wait(1, 1)}, 4);
            E8_EQ(e8_hp(0, 0), 201);
            E8_EQ(e8_hp(0, 1), 2);
            E8_EQ(e8_events(EV_WITHDRAW, 0), 3);
        }
        e8_end(3, 1);
    }
}

static void e8_split_cases(BattleRequest *r) {
    // P1: both get the average, rounded down; the log shows both sides (up, down and unchanged).
    static const uint16_t p1[][2] = {{300, 100}, {100, 300}, {200, 200}, {200, 201}, {201, 200}};
    for (unsigned k = 0; k < 5; ++k) {
        e8_case("P1");
        e8_single(r, p1[k][0], 400, 100, e8_split(), p1[k][1], 400, 10, wait_move());
        if (e8_go(r)) {
            e8_turn(e8_use(0, 0), e8_wait(1));
            const unsigned want = (p1[k][0] + p1[k][1]) / 2u;
            E8_EQ(e8_hp(0, 0), want);
            E8_EQ(e8_hp(1, 0), want);
            E8_EQ(e8_hp_step(0), E8_STEP(0, 0, want));  // the user first, then the target
            E8_EQ(e8_hp_step(1), E8_STEP(1, 0, want));
            E8_EQ(e8_events(EV_DAMAGE, 0) + e8_events(EV_RESIDUAL, 0), 0);  // no hit, no residual
        }
        e8_end(5, 1);
    }
    // P2: a side is capped at its max HP; the other keeps the average.
    for (unsigned k = 0; k < 2; ++k) {
        e8_case("P2");
        const uint16_t a = k ? 100 : 400, b = k ? 400 : 100;
        e8_single(r, a, a, 100, e8_split(), b, b, 10, wait_move());
        if (e8_go(r)) {
            e8_turn(e8_use(0, 0), e8_wait(1));
            E8_EQ(e8_hp(0, 0), k ? 100 : 250);
            E8_EQ(e8_hp(1, 0), k ? 250 : 100);
        }
        e8_end(2, 1);
    }
    // P3: nobody faints.
    static const uint8_t p3[][2] = {{1, 1}, {1, 2}, {2, 1}};
    for (unsigned k = 0; k < 3; ++k) {
        e8_case("P3");
        e8_single(r, p3[k][0], 400, 100, e8_split(), p3[k][1], 400, 10, wait_move());
        if (e8_go(r)) {
            e8_turn(e8_use(0, 0), e8_wait(1));
            E8_EQ(e8_hp(0, 0), 1);
            E8_EQ(e8_hp(1, 0), 1);
            E8_EQ(e8_mon(1, 0)->stat_stages[BSTAT_ACC], 1);
        }
        e8_end(3, 1);
    }
    // P4: Substitute and Protect stop it (they stop any such move: guards), a Ghost type does not.
    for (unsigned k = 0; k < 3; ++k) {
        e8_case("P4");
        e8.guard = k < 2;
        e8_single(r, 100, 400, 10, e8_split(), 400, 400, 100,
                  k == 0 ? e8_guard_move(BEFF_SUBSTITUTE) : k == 1 ? e8_guard_move(BEFF_PROTECT) : wait_move());
        if (k == 2) e8_types(&r->opponent[0], R_GHOST, R_GHOST);
        if (e8_go(r)) {
            e8_turn(e8_use(0, 0), k == 2 ? e8_wait(1) : e8_use(1, 0));
            E8_EQ(e8_hp(0, 0), k == 2 ? 250 : 100);
            E8_EQ(e8_hp(1, 0), k == 0 ? 300 : k == 1 ? 400 : 250);
            E8_EQ(e8_events(EV_FAIL, E8_SPLIT), k == 0);
            E8_EQ(e8_events(EV_PROTECTED, E8_SPLIT), k == 1);
        }
        e8_end(4, 1);
    }
    // P5: a Sitrus Berry holder brought to half eats it at once, before the slower foe acts.
    for (unsigned user = 0; user < 2; ++user) {
        e8_case("P5");
        e8_single(r, user ? 290 : 10, 300, 100, e8_split(), user ? 10 : 290, 300, 10, wait_move());
        hold(user ? &r->player[0] : &r->opponent[0], I_SITRUS);
        if (e8_go(r)) {
            e8_turn(e8_use(0, 0), e8_wait(1));
            E8_EQ(e8_hp(0, 0), user ? 225 : 150);
            E8_EQ(e8_hp(1, 0), user ? 150 : 225);
            E8_EQ(e8_events(EV_ITEM_CONSUMED, 0), 1);
            bool eaten = false, before = false;
            for (unsigned i = 0; i < e8_run.log.count; ++i) {
                const BattleEvent *e = &e8_run.log.events[i];
                if (e->kind == EV_ITEM_CONSUMED) eaten = true;
                if (e->kind == EV_MOVE_USED && e->user.side == 1) before = eaten;
            }
            E8_OK(before);
        }
        e8_end(4, 1);
    }
    // P6: no item that answers a hit: Life Orb, Shell Bell; Rocky Helmet, Weakness Policy, Focus Sash.
    for (unsigned k = 0; k < 5; ++k) {
        e8_case("P6");
        const BattleItem item = k == 0 ? v20_life_orb() : k == 1 ? sb_shell_bell() : k == 2 ? rh_helmet() :
                                k == 3 ? hs_item(HS_WP) : (BattleItem)I_SASH;
        e8_single(r, 100, 400, 100, e8_split(), 400, 400, 10, wait_move());
        hold(k < 2 ? &r->player[0] : &r->opponent[0], item);
        if (e8_go(r)) {
            e8_turn(e8_use(0, 0), e8_wait(1));
            E8_EQ(e8_hp(0, 0), 250);
            E8_EQ(e8_hp(1, 0), 250);
            E8_EQ(e8_events(EV_ITEM_CONSUMED, 0) + e8_events(EV_ITEM_DAMAGE, 0) + e8_events(EV_ITEM_HEAL, 0), 0);
        }
        e8_end(3, 1);
    }
    // P7: with either foe (the ally as the target cannot be chosen on the GC).
    for (uint8_t t = 0; t < 2; ++t) {
        e8_case("P7");
        static const uint16_t v[4][3] = {{100, 400, 100}, {350, 400, 20}, {300, 400, 50}, {400, 400, 10}};
        e8_double(r, v, (BattleMove[]){e8_split(), wait_move(), wait_move(), wait_move()});
        if (e8_go(r)) {
            e8_turn_n((Action[]){move(0, 0, t), v19_wait(1, 0), v19_wait(0, 1), v19_wait(1, 1)}, 4);
            E8_EQ(e8_hp(0, 0), t ? 250 : 225);
            E8_EQ(e8_hp(1, 0), t ? 350 : 225);
            E8_EQ(e8_hp(1, 1), t ? 250 : 400);
            E8_EQ(e8_hp(0, 1), 300);
        }
        e8_end(4, 1);
    }
}

static void e8_sap_cases(BattleRequest *r) {
    // S1: fails at -6; otherwise the Attack with its stage before the drop.
    static const struct { int8_t stage; uint16_t hp; int8_t after; } s1[] = {{-6, 1, -6}, {-5, 29, -6}, {6, 405, 5}, {0, 102, -1}};
    for (unsigned k = 0; k < 4; ++k) {
        e8_case("S1");
        e8_single(r, 1, 999, 100, e8_sap(), 500, 500, 10, wait_move());
        r->opponent[0].record.attack = 101;
        if (e8_go(r)) {
            e8_mon(1, 0)->stat_stages[BSTAT_ATK] = s1[k].stage;
            e8_turn(e8_use(0, 0), e8_wait(1));
            E8_EQ(e8_hp(0, 0), s1[k].hp);
            E8_EQ(e8_mon(1, 0)->stat_stages[BSTAT_ATK], s1[k].after);
            E8_EQ(e8_events(EV_FAIL, E8_SAP), k == 0);
            E8_EQ(e8_events(EV_HEAL, E8_SAP), k != 0);
        }
        e8_end(4, 1);
    }
    // S2: an ability that stops the drop does not stop the heal.
    for (unsigned k = 0; k < 2; ++k) {
        e8_case("S2");
        e8_single(r, 1, 400, 10, e8_sap(), 500, 500, 100, wait_move());
        r->opponent[0].record.attack = 100;
        const BattleAbility guard = k ? HYPER_CUTTER : CLEAR_BODY;
        give(&r->opponent[0], guard);
        if (e8_go(r)) {
            e8_turn(e8_use(0, 0), e8_wait(1));
            E8_EQ(e8_hp(0, 0), 101);
            E8_EQ(e8_mon(1, 0)->stat_stages[BSTAT_ATK], 0);
        }
        e8_end(2, 1);
    }
    // S3: nothing through Substitute, Protect or a miss (guards: any such move stops there).
    for (unsigned k = 0; k < 3; ++k) {
        e8_case("S3");
        e8.guard = true;
        e8_single(r, 1, 400, 10, e8_sap(), 400, 400, 100,
                  k == 0 ? e8_guard_move(BEFF_SUBSTITUTE) : k == 1 ? e8_guard_move(BEFF_PROTECT) : wait_move());
        if (k == 2) r->player[0].mon.moves[0].accuracy = 1;
        if (e8_go(r)) {
            e8_turn(e8_use(0, 0), k == 2 ? e8_wait(1) : e8_use(1, 0));
            E8_EQ(e8_hp(0, 0), 1);
            E8_EQ(e8_mon(1, 0)->stat_stages[BSTAT_ATK], 0);
            E8_EQ(e8_events(k == 0 ? EV_FAIL : k == 1 ? EV_PROTECTED : EV_MISS, E8_SAP), 1);
        }
        e8_end(3, 1);
    }
    // S4: from a user at full HP the drop still happens, and it does not fail.
    e8_case("S4");
    e8_single(r, 400, 400, 100, e8_sap(), 500, 500, 10, wait_move());
    if (e8_go(r)) {
        e8_turn(e8_use(0, 0), e8_wait(1));
        E8_EQ(e8_hp(0, 0), 400);
        E8_EQ(e8_mon(1, 0)->stat_stages[BSTAT_ATK], -1);
        E8_EQ(e8_events(EV_FAIL, 0), 0);
        E8_EQ(e8_mon(1, 0)->stat_stages[BSTAT_ACC], 1);
    }
    e8_end(4, 1);
    // S5: the stat itself: not burn, a Choice Band or Huge Power.
    for (unsigned k = 0; k < 3; ++k) {
        e8_case("S5");
        e8_single(r, 1, 400, 100, e8_sap(), 480, 480, 10, wait_move());
        r->opponent[0].record.attack = 100;
        if (k == 0) e8_status(&r->opponent[0], BST_BURN, 0);
        if (k == 1) hold(&r->opponent[0], e8_band());
        const BattleAbilityHook huge = hk(BABIL_ATTACK_MULT, BCAT_PHYSICAL, 0, 0, 0, 0, 200, 0);
        if (k == 2) give(&r->opponent[0], hooks(37, 1, &huge));
        if (e8_go(r)) {
            e8_turn(e8_use(0, 0), e8_wait(1));
            E8_EQ(e8_hp(0, 0), 101);
            E8_EQ(e8_mon(1, 0)->stat_stages[BSTAT_ATK], -1);
        }
        e8_end(2, 1);
    }
}

static void e8_seed_cases(BattleRequest *r) {
    // L1: not on Grass; Substitute, Protect and a miss stop it (guards); it lands; a second one fails.
    for (unsigned k = 0; k < 6; ++k) {
        e8_case("L1");
        e8.guard = k >= 1 && k <= 3;
        e8_single(r, 100, 400, 10, e8_seed_acc(k == 3 ? 1 : 0), 400, 400, 100,
                  k == 1 ? e8_guard_move(BEFF_SUBSTITUTE) : k == 2 ? e8_guard_move(BEFF_PROTECT) : wait_move());
        if (k == 0) e8_types(&r->opponent[0], R_POISON, R_GRASS);
        if (e8_go(r)) {
            e8_turn(e8_use(0, 0), k == 1 || k == 2 ? e8_use(1, 0) : e8_wait(1));
            if (k == 5) e8_turn(e8_use(0, 0), e8_wait(1));
            E8_EQ(e8_hp(0, 0), k == 4 ? 150 : k == 5 ? 200 : 100);
            E8_EQ(e8_hp(1, 0), k == 4 ? 350 : k == 5 ? 300 : k == 1 ? 300 : 400);
            E8_EQ(e8_events(EV_FAIL, E8_SEED), k == 1 || k == 5);
            E8_EQ(e8_events(EV_NO_EFFECT, E8_SEED), k == 0);
        }
        e8_end(4, k == 5 ? 2 : 1);
    }
    // L2: it heals whoever stands in the seeder's position.
    e8_case("L2");
    e8_single(r, 100, 400, 10, e8_seed(), 400, 400, 100, wait_move());
    e8_reserve(r, 0, 1, 400);
    if (e8_go(r)) {
        e8_turn(e8_use(0, 0), e8_wait(1));
        e8_turn(e8_switch(0, 0, 1), e8_wait(1));
        E8_EQ(e8_hp(0, 0), 51);
        E8_EQ(e8_hp(1, 0), 300);
        E8_EQ(e8_run.b.sides[0].battlers[0].hp, 150);
    }
    e8_end(3, 1);
    // L3: it pauses while that position is empty and goes on with the replacement; with nobody left, nothing.
    e8_case("L3");
    e8_single(r, 1, 400, 100, e8_seed(), 400, 400, 10, e8_hit(40, R_NORMAL));
    e8_reserve(r, 0, 10, 400);
    if (e8_go(r)) {
        e8_turn(e8_use(0, 0), e8_use(1, 0));
        E8_EQ(e8_hp(1, 0), 400);
        e8_replace(0, 0, 1);
        e8_turn(e8_wait(0), e8_wait(1));
        E8_EQ(e8_hp(0, 0), 60);
        E8_EQ(e8_hp(1, 0), 350);
    }
    e8_end(3, 1);
    e8_case("L3");
    {
        static const uint16_t v[4][3] = {{1, 400, 100}, {400, 400, 10}, {100, 400, 90}, {400, 400, 5}};
        e8_double(r, v, (BattleMove[]){e8_seed(), e8_hit(40, R_NORMAL), wait_move(), wait_move()});
        if (e8_go(r)) {
            e8_turn_n((Action[]){move(0, 0, 0), move(1, 0, 0), v19_wait(0, 1), v19_wait(1, 1)}, 4);
            E8_EQ(e8_mon(1, 0)->stat_stages[BSTAT_ACC], 0);
            e8_turn_n((Action[]){v19_wait(1, 0), v19_wait(0, 1), v19_wait(1, 1)}, 3);
            E8_EQ(e8_hp(0, 1), 100);
            E8_EQ(e8_hp(1, 0), 400);
        }
        e8_end(3, 1);
    }
    // L4: gone when the seeded Pokemon leaves, by a switch or by force.
    for (unsigned roar = 0; roar < 2; ++roar) {
        e8_case("L4");
        e8_single(r, 100, 400, 100, e8_seed(), 400, 400, 10, wait_move());
        e8_slot(&r->player[0], 2, e8_roar());
        e8_reserve(r, 1, 300, 300);
        if (e8_go(r)) {
            e8_turn(e8_use(0, 0), e8_wait(1));
            e8_turn(roar ? e8_use(0, 2) : e8_wait(0), roar ? e8_wait(1) : e8_switch(1, 0, 1));
            E8_EQ(e8_hp(1, 0), 300);
            e8_turn(e8_wait(0), e8_switch(1, 0, 0));
            E8_EQ(e8_hp(0, 0), 150);
            E8_EQ(e8_hp(1, 0), 350);
        }
        e8_end(3, 1);
    }
    // L5: a seeder at full HP, or short of it by less than the drain: the target loses the whole part.
    for (unsigned k = 0; k < 2; ++k) {
        e8_case("L5");
        e8_single(r, k ? 390 : 400, 400, 100, e8_seed(), 400, 400, 10, wait_move());
        if (e8_go(r)) {
            e8_turn(e8_use(0, 0), e8_wait(1));
            E8_EQ(e8_hp(0, 0), 400);
            E8_EQ(e8_hp(1, 0), 350);
            E8_EQ(e8_events(EV_DRAIN, 0), k);
        }
        e8_end(3, 1);
    }
    // L6: an eighth rounded down, at least 1; the seeder gets the same.
    static const uint16_t l6[][2] = {{7, 1}, {15, 1}, {207, 25}};
    for (unsigned k = 0; k < 3; ++k) {
        e8_case("L6");
        e8_single(r, 100, 400, 100, e8_seed(), l6[k][0], l6[k][0], 10, wait_move());
        if (e8_go(r)) {
            e8_turn(e8_use(0, 0), e8_wait(1));
            E8_EQ(e8_hp(0, 0), 100 + l6[k][1]);
            E8_EQ(e8_hp(1, 0), l6[k][0] - l6[k][1]);
        }
        e8_end(2, 1);
    }
    // L7: several drains, in the Speed order of the seeded Pokemon.
    for (unsigned fast = 0; fast < 2; ++fast) {
        e8_case("L7");
        const uint16_t v[4][3] = {{100, 400, fast ? 50 : 20}, {300, 320, 30}, {200, 400, 40}, {300, 480, 10}};
        e8_double(r, v, (BattleMove[]){e8_seed(), e8_seed(), e8_seed(), wait_move()});
        if (e8_go(r)) {
            e8_turn_n((Action[]){move(0, 0, 0), move(1, 0, 0), move(0, 1, 1), v19_wait(1, 1)}, 4);
            const long slow_steps[] = {E8_STEP(1, 0, 260), E8_STEP(0, 0, 140), E8_STEP(0, 0, 90), E8_STEP(1, 0, 310),
                                       E8_STEP(1, 1, 240), E8_STEP(0, 1, 260), -1};
            const long fast_steps[] = {E8_STEP(0, 0, 50), E8_STEP(1, 0, 320), E8_STEP(1, 0, 280), E8_STEP(0, 0, 90),
                                       E8_STEP(1, 1, 240), E8_STEP(0, 1, 260), -1};
            for (unsigned i = 0; i < 7; ++i) E8_EQ(e8_hp_step(i), fast ? fast_steps[i] : slow_steps[i]);
        }
        e8_end(7, 3);
    }
    // L8: Leftovers, the drain, then poison or burn.
    for (unsigned k = 0; k < 2; ++k) {
        e8_case("L8");
        e8_single(r, 100, 400, 100, e8_seed(), 100, 160, 10, wait_move());
        hold(&r->opponent[0], I_LEFTOVERS18);
        e8_status(&r->opponent[0], k ? BST_BURN : BST_POISON, 0);
        if (e8_go(r)) {
            e8_turn(e8_use(0, 0), e8_wait(1));
            E8_EQ(e8_hp_step(0), E8_STEP(1, 0, 110));
            E8_EQ(e8_hp_step(1), E8_STEP(1, 0, 90));
            E8_EQ(e8_hp_step(2), E8_STEP(0, 0, 120));
            E8_EQ(e8_hp_step(3), E8_STEP(1, 0, k ? 80 : 70));
            E8_EQ(e8_hp_step(4), -1);
        }
        e8_end(5, 1);
    }
    // L9: the drain that ends the battle still heals: the loss, the faint, the heal, the end.
    e8_case("L9");
    e8_single(r, 100, 400, 100, e8_seed(), 10, 160, 10, wait_move());
    if (e8_go(r)) {
        e8_turn(e8_use(0, 0), e8_wait(1));
        E8_EQ(e8_hp_step(0), E8_STEP(1, 0, 0));
        E8_EQ(e8_hp_step(1), E8_STEP(0, 0, 120));
        E8_EQ(e8_run.b.outcome, OUTCOME_WIN);
    }
    e8_end(3, 1);
    // L10: the seeded Pokemon's Sitrus Berry right after its loss, before the seeder's heal and the poison.
    e8_case("L10");
    e8_single(r, 100, 400, 100, e8_seed(), 90, 160, 10, wait_move());
    hold(&r->opponent[0], I_SITRUS);
    e8_status(&r->opponent[0], BST_POISON, 0);
    if (e8_go(r)) {
        e8_turn(e8_use(0, 0), e8_wait(1));
        E8_EQ(e8_hp_step(0), E8_STEP(1, 0, 70));
        E8_EQ(e8_hp_step(1), E8_STEP(1, 0, 110));
        E8_EQ(e8_hp_step(2), E8_STEP(0, 0, 120));
        E8_EQ(e8_hp_step(3), E8_STEP(1, 0, 90));
    }
    e8_end(4, 1);
}

// N1 .. N3 and the combinations of the first half with what the GC runs already.
static void e8_first_combined(BattleRequest *r) {
    // N1: Roost, Wish and Pain Split draw nothing: the generator ends where the wait move leaves it, for every seed.
    e8_case("N1");
    {
        unsigned same = 0;
        for (unsigned k = 0; k < 3; ++k)
            for (uint32_t seed = 1; seed <= 8; ++seed) {
                uint32_t rng[2] = {0, 1};
                for (unsigned v = 0; v < 2; ++v) {
                    e8_single(r, 100, 400, 100, k == 0 ? e8_roost() : k == 1 ? e8_wish() : e8_split(), 300, 400, 10, wait_move());
                    if (!e8_go_seed(r, seed)) continue;
                    e8_turn(v ? e8_wait(0) : e8_use(0, 0), e8_wait(1));
                    rng[v] = e8_run.b.rng;
                    if (!v) E8_EQ(e8_hp(0, 0), k == 0 ? 300 : k == 1 ? 100 : 200);
                }
                same += rng[0] == rng[1];
            }
        if (e8.started) E8_EQ(same, 24);
        e8_end(25, 24);
    }
    // N2: Strength Sap lands at 100.
    e8_case("N2");
    {
        unsigned healed = 0;
        for (uint32_t seed = 1; seed <= E8_SEEDS; ++seed) {
            e8_single(r, 1, 400, 100, e8_sap(), 500, 500, 10, wait_move());
            if (!e8_go_seed(r, seed)) continue;
            e8_turn(e8_use(0, 0), e8_wait(1));
            healed += e8_hp(0, 0) > 1;
        }
        if (e8.started) E8_EQ(healed, E8_SEEDS);
        e8_end(1, E8_SEEDS);
    }
    // N3: Leech Seed lands 90 in 100 (four standard deviations either way); the drain never misses.
    e8_case("N3");
    {
        unsigned landed = 0, drains = 0;
        for (uint32_t seed = 1; seed <= E8_SEEDS; ++seed) {
            e8_single(r, 100, 400, 100, e8_seed_acc(90), 400, 400, 10, wait_move());
            if (!e8_go_seed(r, seed * 7919)) continue;
            e8_turn(e8_use(0, 0), e8_wait(1));
            const bool hit = !e8_events(EV_MISS, E8_SEED);
            landed += hit;
            drains += hit && e8_hp(1, 0) == 350;
            e8_turn(e8_wait(0), e8_wait(1));
            drains += hit && e8_hp(1, 0) == 300;
        }
        if (e8.started) {
            E8_OK(landed > 211 && landed < 250);
            E8_EQ(drains, 2 * landed);
        }
        e8_end(2, E8_SEEDS);
    }
    // X1: Taunt takes each of the five moves away and stops one already chosen (no PP). Guards.
    for (unsigned k = 0; k < 5; ++k) {
        e8_case("X1");
        e8.guard = true;
        e8_single(r, 100, 400, 10, k == 0 ? e8_roost() : k == 1 ? e8_wish() : k == 2 ? e8_split() : k == 3 ? e8_sap() : e8_seed(),
                  400, 400, 100, e8_limit(BLIMIT_TAUNT));
        e8_slot(&r->player[0], 2, e8_hit(40, R_NORMAL));
        if (e8_go(r)) {
            e8_turn(e8_use(0, 0), e8_use(1, 0));
            E8_EQ(e8_events(EV_MOVE_BLOCKED, 0), 1);
            E8_EQ(e8_mon(0, 0)->pp[0], 10);
            E8_EQ(e8_sel(0, 0), 4);
            E8_EQ(e8_hp(0, 0), 100);
        }
        e8_end(4, 0);
    }
    // X2: the Choice lock, Encore and Torment on Roost: the E7 rules, unchanged.
    for (unsigned k = 0; k < 3; ++k) {
        e8_case("X2");
        e8_single(r, 100, 800, 100, e8_roost(), 400, 400, 10,
                  k == 0 ? wait_move() : e8_limit(k == 1 ? BLIMIT_ENCORE : BLIMIT_TORMENT));
        if (k == 0) hold(&r->player[0], e8_band());
        if (e8_go(r)) {
            e8_turn(e8_use(0, 0), k ? e8_use(1, 0) : e8_wait(1));
            E8_EQ(e8_hp(0, 0), 500);
            E8_EQ(e8_sel(0, 0), k == 2 ? 2 : 1);
            E8_EQ(e8_mon(0, 0)->stat_stages[BSTAT_ACC], 0);
        }
        e8_end(3, 1);
    }
    // X3: a seeded Pokemon and the seeder switch in one turn (the V25 order): no drain, no heal.
    e8_case("X3");
    e8_single(r, 100, 400, 100, e8_seed(), 400, 400, 10, wait_move());
    e8_reserve(r, 0, 50, 400);
    e8_reserve(r, 1, 300, 300);
    if (e8_go(r)) {
        e8_turn(e8_use(0, 0), e8_wait(1));
        E8_EQ(e8_hp(1, 0), 350);
        e8_turn(e8_switch(0, 0, 1), e8_switch(1, 0, 1));
        E8_EQ(e8_hp(0, 0), 50);
        E8_EQ(e8_hp(1, 0), 300);
        E8_EQ(e8_hp_step(0), -1);
    }
    e8_end(4, 1);
    // X4: Wish for a seeded user, with Grassy Terrain: Wish, the terrain and the item of each Pokemon, the drain.
    e8_case("X4");
    e8_single(r, 160, 640, 100, e8_wish(), 160, 160, 10, e8_seed());
    e8_slot(&r->opponent[0], 2, terrain_move(BTERRAIN_GRASSY));
    hold(&r->player[0], I_LEFTOVERS18);
    if (e8_go(r)) {
        e8_turn(e8_use(0, 0), e8_use(1, 0));  // +40 item, -80 drain
        E8_EQ(e8_hp(0, 0), 120);
        e8_turn(e8_wait(0), e8_use(1, 2));
        E8_EQ(e8_hp_step(0), E8_STEP(0, 0, 440));
        E8_EQ(e8_hp_step(1), E8_STEP(0, 0, 480));
        E8_EQ(e8_hp_step(2), E8_STEP(0, 0, 520));
        E8_EQ(e8_hp_step(3), E8_STEP(0, 0, 440));
        E8_EQ(e8_hp_step(4), -1);
    }
    e8_end(6, 2);
    // X5: Infiltrator passes a substitute with the three moves it stops (measured: "GC E8 X5").
    for (unsigned k = 0; k < 3; ++k) {
        e8_case("X5");
        e8_single(r, 100, 400, 10, k == 0 ? e8_split() : k == 1 ? e8_sap() : e8_seed(), 400, 400, 100,
                  e8_guard_move(BEFF_SUBSTITUTE));
        const BattleAbility infiltrator = INFILTRATOR;
        give(&r->player[0], infiltrator);
        r->opponent[0].record.attack = 100;
        if (e8_go(r)) {
            e8_turn(e8_use(0, 0), e8_use(1, 0));
            E8_EQ(e8_hp(0, 0), k == 2 ? 150 : 200);
            E8_EQ(e8_hp(1, 0), k == 0 ? 200 : k == 1 ? 300 : 250);
            E8_EQ(e8_mon(1, 0)->vol.substitute_hp, 100);
        }
        e8_end(3, 1);
    }
}

// =========================================================== second half

static void e8_rest_cases(BattleRequest *r) {
    // Z1: Chesto and Lum Berry wake the user at once, and it acts on the next turn.
    for (unsigned k = 0; k < 2; ++k) {
        e8_case("Z1");
        e8_single(r, 100, 300, 100, e8_rest(), 500, 500, 10, wait_move());
        hold(&r->player[0], k ? (BattleItem)I_LUM : (BattleItem)I_CHESTO);
        if (e8_go(r)) {
            e8_turn(e8_use(0, 0), e8_wait(1));
            E8_EQ(e8_hp(0, 0), 300);
            E8_EQ(e8_mon(0, 0)->status, 0);
            E8_EQ(e8_events(EV_ITEM_CONSUMED, 0), 1);
            e8_turn(e8_wait(0), e8_wait(1));
            E8_EQ(e8_ran(0, 0, 0), 151);
        }
        e8_end(4, 1);
    }
    // Z2: it replaces any other status: asleep for 3, full HP, no residual damage; sleep first, then the heal.
    static const uint8_t z2[] = {BST_POISON, BST_TOXIC, BST_BURN, BST_PARALYSIS};
    for (unsigned k = 0; k < 4; ++k) {
        e8_case("Z2");
        e8_single(r, 100, 320, 100, e8_rest(), 500, 500, 10, wait_move());
        e8_status(&r->player[0], z2[k], z2[k] == BST_TOXIC ? 1 : 0);
        for (uint32_t seed = 1; seed <= 32; ++seed) {  // paralysis: the first seed whose user is not fully paralysed
            e8.battles = e8.started = e8.turns = e8.advanced = 0;
            if (!e8_go_seed(r, seed)) break;
            e8_turn(e8_use(0, 0), e8_wait(1));
            if (e8_ran(0, 0, 0)) break;
        }
        if (e8.started) {
            E8_EQ(e8_hp(0, 0), 320);
            E8_EQ(e8_slp(0), 3);
            E8_EQ(e8_events(EV_RESIDUAL, 0), 0);
            unsigned slept = 0, healed = 0;
            for (unsigned i = 0; i < e8_run.log.count; ++i) {
                if (e8_run.log.events[i].kind == EV_STATUS && e8_run.log.events[i].move_id == E8_REST) slept = i + 1;
                if (e8_run.log.events[i].kind == EV_HEAL && e8_run.log.events[i].move_id == E8_REST) healed = i + 1;
            }
            E8_OK(slept && healed && slept < healed);
        }
        e8_end(4, 1);
    }
    // Z3: a failure keeps HP and status and spends the PP: full HP (with poison; on Electric Terrain), Insomnia,
    // Vital Spirit, poisoned on Electric Terrain.
    static const struct { uint16_t hp; uint8_t status; bool electric; uint8_t ability; } z3[] = {
        {320, BST_POISON, false, 0}, {320, 0, true, 0}, {100, 0, false, 15}, {100, 0, false, 72}, {100, BST_POISON, true, 0}};
    for (unsigned k = 0; k < 5; ++k) {
        e8_case("Z3");
        e8_single(r, z3[k].hp, 320, 10, e8_rest(), 500, 500, 100, terrain_move(BTERRAIN_ELECTRIC));
        if (z3[k].status) e8_status(&r->player[0], z3[k].status, 0);
        if (z3[k].ability) {
            const BattleAbilityHook h = hk(BABIL_STATUS_IMMUNE, 1u << BST_SLEEP, 0, 0, 0, 0, 0, 0);
            give(&r->player[0], hooks(z3[k].ability, 1, &h));
        }
        if (e8_go(r)) {
            e8_turn(e8_use(0, 0), z3[k].electric ? e8_use(1, 0) : e8_wait(1));
            E8_EQ(e8_hp(0, 0), z3[k].hp - (z3[k].status ? 40 : 0));
            E8_EQ(BATTLE_CONDITION_KIND(e8_mon(0, 0)->status), z3[k].status);
            E8_EQ(e8_mon(0, 0)->pp[0], 9);
            E8_EQ(e8_events(EV_HEAL, 0), 0);
            E8_EQ(e8_events(EV_FAIL, E8_REST) + e8_events(EV_ABILITY_BLOCK, 0) + e8_events(EV_TERRAIN_BLOCK, 0), 1);
        }
        e8_end(5, 1);
    }
    // Z4: Electric and Misty Terrain stop a user on the ground only; Grassy does not.
    static const struct { uint8_t terrain; bool flying, works; } z4[] = {
        {BTERRAIN_ELECTRIC, false, false}, {BTERRAIN_MISTY, false, false}, {BTERRAIN_ELECTRIC, true, true},
        {BTERRAIN_MISTY, true, true}, {BTERRAIN_GRASSY, false, true}};
    for (unsigned k = 0; k < 5; ++k) {
        e8_case("Z4");
        e8_single(r, 100, 320, 10, e8_rest(), 500, 500, 100, terrain_move(z4[k].terrain));
        if (z4[k].flying) e8_types(&r->player[0], R_NORMAL, R_FLYING);
        if (e8_go(r)) {
            e8_turn(e8_use(0, 0), e8_use(1, 0));
            E8_EQ(e8_hp(0, 0), z4[k].works ? 320 : 100);
            E8_EQ(e8_slp(0), z4[k].works ? 3 : 0);
            E8_EQ(e8_mon(0, 0)->stat_stages[BSTAT_ACC], 0);
        }
        e8_end(3, 1);
    }
    // Z5: two turns asleep, acting on the third; the counter stays on the bench.
    e8_case("Z5");
    e8_single(r, 100, 320, 100, e8_rest(), 500, 500, 10, wait_move());
    if (e8_go(r)) {
        static const uint8_t slp[] = {3, 2, 1, 0};
        for (unsigned t = 0; t < 4; ++t) {
            e8_turn(t ? e8_wait(0) : e8_use(0, 0), e8_wait(1));
            E8_EQ(e8_slp(0), slp[t]);
            E8_EQ(e8_ran(0, 0, 0), t == 0 ? E8_REST : t == 3 ? 151 : 0);
        }
    }
    e8_end(8, 1);
    e8_case("Z5");
    e8_single(r, 100, 320, 100, e8_rest(), 500, 500, 10, wait_move());
    e8_reserve(r, 0, 300, 300);
    if (e8_go(r)) {
        e8_turn(e8_use(0, 0), e8_wait(1));
        e8_turn(e8_wait(0), e8_wait(1));
        e8_turn(e8_switch(0, 0, 1), e8_wait(1));
        e8_turn(e8_wait(0), e8_wait(1));
        e8_turn(e8_switch(0, 0, 0), e8_wait(1));
        E8_EQ(e8_slp(0), 2);
        E8_EQ(e8_hp(0, 0), 320);
    }
    e8_end(2, 1);
}

// A sleeping player (counter `left`) with Sleep Talk in slot 0 and `called` in slot 1 (nothing else).
static void e8_talker(BattleRequest *r, uint8_t left, BattleMove called, BattleMove foe) {
    e8_single(r, 100, 320, 100, e8_talk(2), 500, 500, 10, foe);
    if (left) e8_status(&r->player[0], BST_SLEEP, left);
    e8_slot(&r->player[0], 1, called);
}

static void e8_talk_cases(BattleRequest *r) {
    const BattleMove scratch = e8_hit(40, R_NORMAL);
    // Z6: the counter goes down first: at 1 the user wakes and Sleep Talk fails; at 2 and 3 it works.
    for (uint8_t left = 1; left <= 3; ++left) {
        e8_case("Z6");
        e8_talker(r, left, scratch, wait_move());
        if (e8_go(r)) {
            e8_turn(e8_use(0, 0), e8_wait(1));
            E8_EQ(e8_slp(0), left - 1);
            E8_EQ(e8_hp(1, 0) < 500, left > 1);
            E8_EQ(e8_mon(0, 0)->pp[0], 9);
            E8_EQ(e8_events(EV_FAIL, E8_TALK), left == 1);
        }
        e8_end(4, 1);
    }
    // Z7: awake (healthy, burnt) it fails and spends the PP.
    for (unsigned k = 0; k < 2; ++k) {
        e8_case("Z7");
        e8_talker(r, 0, scratch, wait_move());
        if (k) e8_status(&r->player[0], BST_BURN, 0);
        if (e8_go(r)) {
            e8_turn(e8_use(0, 0), e8_wait(1));
            E8_EQ(e8_hp(1, 0), 500);
            E8_EQ(e8_mon(0, 0)->pp[0], 9);
            E8_EQ(e8_mon(0, 0)->pp[1], 10);
            E8_EQ(e8_events(EV_FAIL, E8_TALK), 1);
        }
        e8_end(4, 1);
    }
    // Z8: the called move keeps its PP and may have none; both moves are announced.
    for (unsigned k = 0; k < 2; ++k) {
        e8_case("Z8");
        e8_talker(r, 3, scratch, wait_move());
        if (k) r->player[0].record.pp[1] = 0;
        if (e8_go(r)) {
            e8_turn(e8_use(0, 0), e8_wait(1));
            E8_OK(e8_hp(1, 0) < 500);
            E8_EQ(e8_mon(0, 0)->pp[0], 9);
            E8_EQ(e8_mon(0, 0)->pp[1], k ? 0 : 10);
            E8_EQ(e8_ran(0, 0, 0), E8_TALK);
            E8_EQ(e8_ran(0, 0, 1), E8_HIT + 1);
        }
        e8_end(5, 1);
    }
    // Z9: a Choice item locks Sleep Talk, not the called move.
    e8_case("Z9");
    e8_talker(r, 3, scratch, wait_move());
    hold(&r->player[0], e8_band());
    if (e8_go(r)) {
        e8_turn(e8_use(0, 0), e8_wait(1));
        E8_OK(e8_hp(1, 0) < 500);
        E8_EQ(e8_sel(0, 0), 1);
        const unsigned first = e8_hp(1, 0);
        e8_turn(e8_use(0, 0), e8_wait(1));
        E8_OK(e8_hp(1, 0) < first);
        E8_EQ(e8_sel(0, 0), 1);
        E8_EQ(e8_mon(0, 0)->vol.choice_move, E8_TALK);
        E8_EQ(e8_mon(0, 0)->pp[0], 8);
    }
    e8_end(6, 2);
    // Z10: Disable and Torment on a move take it out of the calls (slot 1 of slots 1 and 2: only 2 is left).
    for (unsigned k = 0; k < 2; ++k) {
        e8_case("Z10");
        e8_single(r, 100, 320, 100, e8_talk(6), 500, 500, 10, e8_limit(k ? BLIMIT_TORMENT : BLIMIT_DISABLE));
        e8_slot(&r->player[0], 1, scratch);
        e8_slot(&r->player[0], 2, wait_move());
        e8_slot(&r->opponent[0], 2, e8_sleep_move());
        if (e8_go(r)) {
            unsigned disabled = 0, asleep = 0, called = 0;
            for (uint32_t seed = 1; seed <= 16; ++seed) {
                if (seed > 1 && !e8_go_seed(r, seed)) break;
                // Disable: on turn 1, then a turn on slot 2. Torment: slot 2, then slot 1 (forbidden afterwards).
                e8_turn(e8_use(0, k ? 2 : 1), e8_use(1, 0));
                e8_turn(e8_use(0, k ? 1 : 2), e8_use(1, 2));
                if (e8_slp(0) < 2) continue;  // it would wake up: another seed
                ++asleep;
                disabled += !(e8_sel(0, 0) & 2);
                e8_turn(e8_use(0, 0), e8_wait(1));
                called += e8_ran(0, 0, 1) == E8_HIT + 2;
            }
            E8_OK(asleep >= 6);
            E8_EQ(disabled, asleep);
            E8_EQ(called, asleep);
            E8_EQ(e8.uses, asleep);
            e8_end(4, asleep);
        } else {
            e8_end(4, 0);
        }
    }
    // Z10: under Torment Sleep Talk is the last move, not the one it called.
    e8_case("Z10");
    e8_talker(r, 4, scratch, e8_limit(BLIMIT_TORMENT));
    if (e8_go(r)) {
        e8_turn(e8_use(0, 0), e8_use(1, 0));
        E8_EQ(e8_sel(0, 0), 2);
        E8_OK(e8_hp(1, 0) < 500);
    }
    e8_end(2, 1);
    // Z10: Taunt stops a Sleep Talk already chosen (no PP; the counter went down) and takes it away. A guard.
    e8_case("Z10");
    e8_talker(r, 4, scratch, e8_limit(BLIMIT_TAUNT));
    r->opponent[0].record.speed = 200;
    if (e8_go(r)) {
        e8_turn(e8_use(0, 0), e8_use(1, 0));
        E8_EQ(e8_hp(1, 0), 500);
        E8_EQ(e8_mon(0, 0)->pp[0], 10);
        E8_EQ(e8_sel(0, 0), 2);
        E8_EQ(e8_slp(0), 3);
        E8_EQ(e8_events(EV_MOVE_BLOCKED, 0), 1);
    }
    e8_end(5, 0);
    // Z10: Encore fails on Sleep Talk; a Pokemon encored into another move cannot choose it.
    e8_case("Z10");
    e8_talker(r, 4, scratch, e8_limit(BLIMIT_ENCORE));
    if (e8_go(r)) {
        e8_turn(e8_use(0, 0), e8_use(1, 0));
        E8_EQ(e8_events(EV_FAIL, 0), 1);
        E8_EQ(e8_sel(0, 0), 3);
        E8_OK(e8_hp(1, 0) < 500);
    }
    e8_end(3, 1);
    e8_case("Z10");
    e8.guard = true;
    e8_talker(r, 0, scratch, e8_limit(BLIMIT_ENCORE));
    if (e8_go(r)) {
        e8_turn(e8_use(0, 1), e8_use(1, 0));
        E8_EQ(e8_sel(0, 0), 2);
        E8_OK(!battle_validate_action(&e8_run.b, &(Action){.kind = ACT_MOVE, .user = E8_P, .target = {E8_O}}));
    }
    e8_end(2, 0);
    // Z11: Sleep Talk is the last move, and Disable takes it.
    e8_case("Z11");
    e8_talker(r, 4, scratch, e8_limit(BLIMIT_DISABLE));
    if (e8_go(r)) {
        e8_turn(e8_use(0, 0), e8_use(1, 0));
        E8_EQ(e8_mon(0, 0)->vol.last_move, E8_TALK);
        E8_EQ(e8_mon(0, 0)->vol.disable_move, E8_TALK);
        E8_EQ(e8_sel(0, 0), 2);
        E8_OK(e8_hp(1, 0) < 500);
    }
    e8_end(4, 1);
    // Z12: nothing to call (no slot allowed; the only one disabled): it fails and spends the PP.
    for (unsigned k = 0; k < 2; ++k) {
        e8_case("Z12");
        e8_talker(r, k ? 0 : 4, scratch, e8_limit(BLIMIT_DISABLE));
        if (!k) e8_slot(&r->player[0], 0, e8_talk(0));
        e8_slot(&r->opponent[0], 2, e8_sleep_move());
        if (e8_go(r)) {
            bool ready = !k;
            for (uint32_t seed = 7; k && seed < 40 && !ready; ++seed) {  // a sleep of 2 turns or more
                if (seed > 7) {
                    e8.battles = e8.started = e8.turns = e8.advanced = 0;
                    if (!e8_go_seed(r, seed)) break;
                }
                e8_turn(e8_use(0, 1), e8_use(1, 0));
                const unsigned uses = e8.uses;
                e8_turn(e8_use(0, 0), e8_use(1, 2));  // awake: fails, then put to sleep
                e8.uses = uses;
                ready = e8_slp(0) >= 2;
            }
            const unsigned hp = e8_hp(1, 0), pp = e8_mon(0, 0)->pp[0];
            e8_turn(e8_use(0, 0), e8_wait(1));
            E8_OK(ready);
            E8_EQ(e8_hp(1, 0), hp);
            E8_EQ(e8_mon(0, 0)->pp[0], pp - 1);
            E8_EQ(e8_events(EV_FAIL, E8_TALK), 1);
            E8_EQ(e8_ran(0, 0, 1), 0);
        }
        e8_end(5, 1);
    }
    // Z13: a called priority move runs at Sleep Talk's place and priority: after the faster foe, and through
    // Psychic Terrain.
    for (unsigned k = 0; k < 2; ++k) {
        e8_case("Z13");
        e8_talker(r, 4, t_priority(80, 2), k ? terrain_move(BTERRAIN_PSYCHIC) : scratch);
        r->opponent[0].record.speed = 200;
        if (e8_go(r)) {
            e8_turn(e8_use(0, 0), e8_use(1, 0));
            const BattleEvent *first = NULL;
            for (unsigned i = 0; i < e8_run.log.count && !first; ++i)
                if (e8_run.log.events[i].kind == EV_MOVE_USED) first = &e8_run.log.events[i];
            E8_EQ(first ? first->user.side : 9, 1);
            E8_OK(e8_hp(1, 0) < 500);
            E8_EQ(e8_events(EV_TERRAIN_BLOCK, 0), 0);
        }
        e8_end(3, 1);
    }
    // Z13: a called Rest fails; two hits; a pivot; Roost (the first half's: this case needs both); Protect.
    for (unsigned k = 0; k < 5; ++k) {
        e8_case("Z13");
        BattleMove pivot = e8_hit(70, R_BUG);
        push(&pivot, fx(BEFF_PIVOT, BWHO_TARGET, 0, 0, 0, 0));
        e8_talker(r, 4, k == 0 ? e8_rest() : k == 1 ? v19_multi(40, 2) : k == 2 ? pivot : k == 3 ? e8_roost() :
                        e8_guard_move(BEFF_PROTECT), k == 4 ? scratch : wait_move());
        e8_reserve(r, 0, 77, 320);
        if (e8_go(r)) {
            e8_turn(e8_use(0, 0), k == 4 ? e8_use(1, 0) : e8_wait(1));
            if (k == 2 && (!battle_pending_pivot(&e8_run.b, NULL) || !battle_resume_pivot(&e8_run.b, 1, &e8_run.log))) ++e8.failed;
            E8_EQ(e8_hp(0, 0), k == 2 ? 77 : k == 3 ? 260 : 100);
            E8_EQ(e8_hp(1, 0) < 500, k == 1 || k == 2);
            E8_EQ(e8_events(EV_MULTI_HIT, 0), k == 1);
            E8_EQ(e8_events(EV_PROTECTED, 0), k == 4);
            E8_EQ(BATTLE_CONDITION_COUNTER(e8_run.b.sides[0].battlers[0].status), 3);
        }
        e8_end(5, k == 0 || k == 3 ? 2 : 1);
    }
    // Z13 in a Double: a spread move hits both foes; a single-target one takes either (one more draw).
    for (unsigned k = 0; k < 2; ++k) {
        e8_case("Z13");
        static const uint16_t v[4][3] = {{320, 320, 100}, {500, 500, 10}, {500, 500, 50}, {500, 500, 5}};
        unsigned left = 0, right = 0;
        const unsigned n = k ? E8_SEEDS : 1;
        for (uint32_t seed = 1; seed <= n; ++seed) {
            e8_double(r, v, (BattleMove[]){e8_talk(2), wait_move(), wait_move(), wait_move()});
            e8_status(&r->player[0], BST_SLEEP, 4);
            e8_slot(&r->player[0], 1, k ? scratch : v19_spread(40));
            if (!e8_go_seed(r, seed * 7919)) continue;
            e8_turn_n((Action[]){move(0, 0, 0), v19_wait(1, 0), v19_wait(0, 1), v19_wait(1, 1)}, 4);
            left += e8_hp(1, 0) < 500;
            right += e8_hp(1, 1) < 500;
        }
        if (e8.started) {
            E8_EQ(left + right, k ? E8_SEEDS : 2);
            E8_OK(k ? left > 96 && right > 96 : left == 1 && right == 1);
            E8_EQ(e8_hp(0, 1), 500);
        }
        e8_end(3, n);
    }
    // Z13: a called recharge move: the next turn is lost to it without a tick of the sleep counter, and Sleep Talk works on the one after.
    e8_case("Z13");
    {
        BattleMove beam = ref_move(40, R_NORMAL, BCAT_SPECIAL);
        push(&beam, fx(BEFF_RECHARGE, BWHO_USER, 0, 0, 0, 0));
        e8_talker(r, 4, beam, wait_move());
        if (e8_go(r)) {
            e8_turn(e8_use(0, 0), e8_wait(1));
            const unsigned hp = e8_hp(1, 0), slp = e8_slp(0);
            E8_OK(hp < 500);
            e8_turn(e8_use(0, 0), e8_wait(1));
            E8_EQ(e8_events(EV_RECHARGE, 0), 1);
            E8_EQ(e8_hp(1, 0), hp);
            E8_EQ(e8_slp(0), slp);
            e8_turn(e8_use(0, 0), e8_wait(1));
            E8_OK(e8_hp(1, 0) < hp);
            E8_EQ(e8_mon(0, 0)->pp[0], 8);
        }
        e8_end(6, 2);
    }
    // Z14: the called hit meets the items as usual: Life Orb, Rocky Helmet, Shell Bell, Weakness Policy, Focus Sash.
    for (unsigned k = 0; k < 5; ++k) {
        e8_case("Z14");
        BattleMove bite = e8_hit(60, R_FIGHTING);
        bite.move_flags |= BMF_CONTACT;
        e8_talker(r, 4, bite, wait_move());
        r->player[0].record.hp = 200, r->player[0].record.max_hp = 300;
        if (k == 4) r->opponent[0].record.hp = r->opponent[0].record.max_hp = 5;
        hold(k == 0 || k == 2 ? &r->player[0] : &r->opponent[0],
             k == 0 ? v20_life_orb() : k == 1 ? rh_helmet() : k == 2 ? sb_shell_bell() : k == 3 ? hs_item(HS_WP) :
                                                                                       (BattleItem)I_SASH);
        if (e8_go(r)) {
            e8_turn(e8_use(0, 0), e8_wait(1));
            const unsigned lost = 500 - e8_hp(1, 0);
            E8_EQ(e8_hp(0, 0), k == 0 ? 170 : k == 1 ? 150 : k == 2 ? 200 + lost / 8 : 200);
            E8_EQ(e8_mon(1, 0)->stat_stages[BSTAT_ATK], k == 3 ? 2 : 0);
            E8_EQ(e8_hp(1, 0) == 1, k == 4);
            E8_EQ(e8_ran(0, 0, 1), E8_HIT + 1);
        }
        e8_end(4, 1);
    }
}

static void e8_second_combined(BattleRequest *r) {
    // N4: Rest draws nothing and always lasts the same.
    e8_case("N4");
    {
        unsigned three = 0, same = 0;
        for (uint32_t seed = 1; seed <= 32; ++seed) {
            uint32_t rng[2] = {0, 1};
            for (unsigned v = 0; v < 2; ++v) {
                e8_single(r, 100, 320, 100, e8_rest(), 500, 500, 10, wait_move());
                if (!e8_go_seed(r, seed)) continue;
                e8_turn(v ? e8_wait(0) : e8_use(0, 0), e8_wait(1));
                rng[v] = e8_run.b.rng;
                if (!v) three += e8_slp(0) == 3;
            }
            same += rng[0] == rng[1];
        }
        if (e8.started) {
            E8_EQ(three, 32);
            E8_EQ(same, 32);
        }
        e8_end(2, 32);
    }
    // N5: each callable move equally often (1, 2 or 3 of them; four standard deviations).
    e8_case("N5");
    for (unsigned n = 1; n <= 3; ++n) {
        unsigned count[3] = {0};
        for (uint32_t seed = 1; seed <= E8_SEEDS; ++seed) {
            e8_single(r, 100, 320, 100, e8_talk((uint8_t)(((1u << n) - 1) << 1)), 500, 500, 10, wait_move());
            e8_status(&r->player[0], BST_SLEEP, 4);
            for (unsigned s = 1; s < 4; ++s) e8_slot(&r->player[0], s, wait_move());
            if (!e8_go_seed(r, seed * 7919)) continue;
            e8_turn(e8_use(0, 0), e8_wait(1));
            const unsigned slot = e8_ran(0, 0, 1) - E8_HIT - 1;
            if (slot < 3) ++count[slot];
        }
        if (e8.started) {
            E8_EQ(count[0] + count[1] + count[2], E8_SEEDS);
            E8_OK(n == 1 ? count[0] == E8_SEEDS : n == 2 ? count[0] > 96 && count[1] > 96 :
                                                         count[0] > 55 && count[1] > 55 && count[2] > 55);
        }
    }
    e8_end(6, 3 * E8_SEEDS);
    // N6: the called move rolls its own accuracy (50).
    e8_case("N6");
    {
        unsigned hits = 0;
        BattleMove half = e8_hit(40, R_NORMAL);
        half.accuracy = 50;
        for (uint32_t seed = 1; seed <= E8_SEEDS; ++seed) {
            e8_talker(r, 4, half, wait_move());
            if (!e8_go_seed(r, seed * 7919)) continue;
            e8_turn(e8_use(0, 0), e8_wait(1));
            hits += e8_hp(1, 0) < 500;
        }
        if (e8.started) E8_OK(hits > 96 && hits < 160);
        e8_end(1, E8_SEEDS);
    }
    // Y1: Rest then Sleep Talk, the pair of the Frontier sets: two calls, then awake (Sleep Talk fails).
    e8_case("Y1");
    e8_single(r, 100, 320, 100, e8_rest(), 500, 500, 10, wait_move());
    e8_slot(&r->player[0], 1, e8_talk(4));
    e8_slot(&r->player[0], 2, e8_hit(40, R_NORMAL));
    if (e8_go(r)) {
        e8_turn(e8_use(0, 0), e8_wait(1));
        unsigned hp = 500;
        for (unsigned t = 0; t < 3; ++t) {
            e8_turn(e8_use(0, 1), e8_wait(1));
            E8_EQ(e8_hp(1, 0) < hp, t < 2);
            E8_EQ(e8_events(EV_FAIL, E8_TALK), t == 2);
            hp = e8_hp(1, 0);
        }
        E8_EQ(e8_slp(0), 0);
    }
    e8_end(7, 4);
    // Y2: the AI's battles with all seven moves, in Singles and Doubles, both halves together: no stall, every
    // command accepted, HP within bounds and shown (e8_watch), and every one of the seven moves used.
    e8_case("Y2");
    {
        unsigned used[E8_KINDS] = {0}, ended = 0, bad = 0, shares = 0;
        static const uint16_t ids[E8_KINDS] = {E8_ROOST, E8_REST, E8_WISH, E8_SPLIT, E8_SAP, E8_SEED, E8_TALK};
        for (unsigned f = 0; f < 2; ++f)
            for (uint32_t seed = 1; seed <= 24; ++seed) {
                e8_base(r, f ? BATTLE_FORMAT_DOUBLE : BATTLE_FORMAT_SINGLE);
                for (uint8_t side = 0; side < 2; ++side) {
                    e8_reserve(r, side, 200, 200);
                    const unsigned count = side ? r->opponent_count : r->player_count;
                    for (unsigned i = 0; i < count; ++i) {
                        BattleEntry *e = side ? &r->opponent[i] : &r->player[i];
                        const uint8_t slot = e->record.slot;
                        const unsigned v = (seed + side + i) % 3;
                        e8_put(e, 120, 200, (uint16_t)(20 + (seed * 7 + i * 13 + side * 5) % 80), E8_NONE,
                               v == 0 ? e8_roost() : v == 1 ? e8_rest() : e8_split());
                        e->record.slot = slot;
                        e8_slot(e, 1, v == 0 ? e8_seed() : v == 1 ? e8_talk(4) : e8_wish());
                        e8_slot(e, 2, e8_hit(60, R_NORMAL));
                        if (v != 1) e8_slot(e, 3, e8_sap());
                    }
                }
                if (!e8_go_seed(r, seed)) continue;
                Battle *b = &e8_run.b;
                for (unsigned t = 0; t < 200 && b->outcome == OUTCOME_NONE; ++t) {
                    Action a[BC_MAX_ACTIONS];
                    unsigned n = 0;
                    for (uint8_t side = 0; side < 2; ++side) {
                        Position act[BATTLE_MAX_PER_SIDE];
                        const unsigned c = battle_collect_actors(b, side, act);
                        for (unsigned i = 0; i < c; ++i) {
                            if (battle_forced_action(b, act[i], &a[n])) { ++n; continue; }
                            // The planned moves in turn (the AI of today never picks some of them), else the AI.
                            const uint8_t slot = (uint8_t)((t + i + side) % 4);
                            a[n] = slot_move(side, act[i].slot, 0, slot);
                            for (uint8_t s = 0; s < 2 && !battle_validate_action(b, &a[n]); ++s) a[n].target.pos.slot = s;
                            if (!battle_validate_action(b, &a[n])) battle_choose_at(b, act[i], &a[n]);
                            ++n;
                        }
                    }
                    e8_turn_n(a, n);
                    for (unsigned k = 0; k < E8_KINDS; ++k) used[k] += e8_events(EV_MOVE_USED, ids[k]);
                    shares += e8_events(E8_EV_HP_SHARE, E8_SPLIT);
                    Position pending;
                    while (b->outcome == OUTCOME_NONE && battle_pending_replacement(b, &pending)) {
                        const uint8_t mask = battle_replacement_mask(b, pending);
                        uint8_t pick = 0;
                        while (pick < 8 && !(mask & (1u << pick))) ++pick;
                        if (pick == 8 || !battle_replace(b, pending, pick, &e8_run.log)) { ++bad; break; }
                    }
                }
                ended += b->outcome != OUTCOME_UNSUPPORTED;
            }
        if (e8.started) {
            E8_EQ(ended, 48);
            E8_EQ(bad, 0);
            unsigned kinds = 0;
            for (unsigned k = 0; k < E8_KINDS; ++k) kinds += used[k] > 0;
            E8_EQ(kinds, E8_KINDS);
            E8_OK(e8.uses > 100);
            E8_OK(shares > 0);
        }
        e8_end(5, e8.uses);
    }
}


// The random numbers drawn right after Sleep Talk's own event and before the
// next one: the slot, and the foe of a single-target move.
static unsigned e8_talk_draws(void) {
    unsigned n = 0, at = 0;
    for (unsigned i = 0; i < e8_run.log.count && !at; ++i)
        if (e8_run.log.events[i].kind == EV_MOVE_USED && e8_run.log.events[i].move_id == E8_TALK) at = i + 1;
    for (unsigned i = 0; at && i < e8_draws; ++i) n += e8_drawn[i] == at;
    return n;
}
static BattleItem e8_limit_item(unsigned kind) {  // Choice Band, Specs, Scarf, Assault Vest
    BattleItem it = e8_band();
    if (kind == 1) it.records[0].mod.stage = ST(BMOD_ATTACK, BCAT_SPECIAL);
    if (kind == 2) it.records[0].mod.stage = ST(BMOD_SPEED, 0);
    if (kind == 3) it.records[0].mod.stage = ST(BMOD_DEFENSE, BCAT_SPECIAL) | BMODF_DEFENDER, it.records[1].arg0 = BIML_NO_STATUS_MOVES;
    return it;
}
static unsigned e8_candidates(void) {
    const Battler *mon = e8_mon(0, 0);
    for (unsigned i = 0; i < mon->moves[0].effect_count; ++i)
        if (mon->moves[0].effects[i].kind == E8_BEFF_SLEEP_TALK)
            return bc_callable_slots(&e8_run.b, mon, &mon->moves[0].effects[i]);
    return 0xff;
}
// The AI, the menu and the command check on slot 0 of the player: 3 = all allow it, 0 = none does.
static unsigned e8_talk_allowed(void) {
    Action a;
    bool ai = false;
    for (unsigned i = 0; i < 64 && !ai; ++i) {
        battle_choose_at(&e8_run.b, E8_P, &a);
        ai = a.kind == ACT_MOVE && a.move_slot == 0;
        if (!battle_validate_action(&e8_run.b, &a)) return 9;  // the AI's own choice must always be a legal one
    }
    a = e8_use(0, 0);
    return (e8_sel(0, 0) & 1) + (battle_validate_action(&e8_run.b, &a) ? 2 : 0) + (ai ? 4 : 0);
}

static void e8_combinations(BattleRequest *r) {
    const BattleMove scratch = e8_hit(40, R_NORMAL);
    // C1: the first half's moves called: the effect is the move's own, only Sleep Talk pays, once.
    for (unsigned k = 0; k < 5; ++k) {
        e8_case("C1");
        e8_talker(r, 4, k == 0 ? e8_wish() : k == 1 ? e8_split() : k == 2 ? e8_sap() : k == 3 ? e8_seed() : e8_roost(),
                  k == 4 ? e8_hit(40, R_GROUND) : wait_move());
        if (k == 4) e8_types(&r->player[0], R_FLYING, R_FLYING);
        e8_slot(&r->player[0], 3, wait_move());
        r->opponent[0].record.attack = 100;
        if (e8_go(r)) {
            e8_turn(e8_use(0, 0), k == 4 ? e8_use(1, 0) : e8_wait(1));
            const unsigned hp = e8_hp(0, 0);  // Roost: on the ground for the slower Ground move
            E8_OK(k == 4 ? hp > 100 && hp < 260 : hp == (k == 0 ? 100u : k == 1 ? 300u : k == 2 ? 200u : 162u));
            E8_EQ(e8_hp(1, 0), k == 1 ? 300 : k == 3 ? 438 : 500);
            E8_EQ(e8_mon(1, 0)->stat_stages[BSTAT_ATK], k == 2 ? -1 : 0);
            E8_EQ(e8_mon(0, 0)->pp[0], 9);
            E8_EQ(e8_mon(0, 0)->pp[1], 10);
            E8_EQ(e8_mon(0, 0)->vol.last_move, E8_TALK);
            if (k == 0) {  // the Wish comes at the end of the next turn; a second one called meanwhile fails
                e8_turn(e8_use(0, 0), e8_wait(1));
                E8_EQ(e8_events(EV_FAIL, E8_WISH), 1);
                E8_EQ(e8_hp(0, 0), 260);
                e8_turn(e8_use(0, 0), e8_wait(1));  // a new one: the last turn asleep
                E8_EQ(e8_events(EV_FAIL, 0), 0);
                E8_EQ(e8_hp(0, 0), 260);
                e8_turn(e8_use(0, 3), e8_wait(1));
                E8_EQ(e8_hp(0, 0), 320);
                E8_EQ(e8_mon(0, 0)->pp[0], 7);
                E8_EQ(e8_mon(0, 0)->pp[1], 10);
            } else if (k == 3) {  // seeded already: the called seed fails, the drain goes on
                e8_turn(e8_use(0, 0), e8_wait(1));
                E8_EQ(e8_hp(1, 0), 376);
                E8_EQ(e8_hp(0, 0), 224);
            }
        }
        e8_end(k == 0 ? 13 : k == 3 ? 8 : 6, k == 0 ? 6 : k == 3 ? 4 : 2);
    }
    // C2: a move the GC cannot run stays in the draw (non-strict): as often as the others, both names, then a
    // failure that names its reason. Alone, it is drawn every time. Strict moves refuse the Pokemon.
    for (unsigned k = 0; k < 2; ++k) {
        e8_case("C2");
        unsigned bad = 0, ran = 0, marked = 0, pp = 0, draws = 0;
        for (uint32_t seed = 1; seed <= E8_SEEDS; ++seed) {
            e8_single(r, 100, 320, 100, e8_talk(k ? 2 : 6), 500, 500, 10, wait_move());
            e8_status(&r->player[0], BST_SLEEP, 4);
            e8_slot(&r->player[0], 1, scratch);
            r->player[0].mon.moves[1].unsupported = 1;
            if (!k) e8_slot(&r->player[0], 2, scratch);
            r->rules &= (uint16_t)~RULE_STRICT_MOVES;
            if (!e8_go_seed(r, seed * 7919)) continue;
            e8_turn(e8_use(0, 0), e8_wait(1));
            bad += e8_ran(0, 0, 1) == E8_HIT + 1 && e8_hp(1, 0) == 500;
            ran += e8_ran(0, 0, 1) == E8_HIT + 2 && e8_hp(1, 0) < 500;
            for (unsigned i = 0; i < e8_run.log.count; ++i)
                marked += e8_run.log.events[i].kind == EV_FAIL && e8_run.log.events[i].move_id == E8_HIT + 1 &&
                          e8_run.log.events[i].condition == E8_BEFF_SLEEP_TALK;
            pp += e8_mon(0, 0)->pp[0] == 9 && e8_mon(0, 0)->pp[1] == 10;
            draws += e8_talk_draws() == 1;
        }
        if (e8.started) {
            E8_OK(k ? bad == E8_SEEDS : bad > 96 && ran > 96);
            E8_EQ(bad + ran, E8_SEEDS);
            E8_EQ(marked, bad);
            E8_EQ(pp, E8_SEEDS);
            E8_EQ(draws, E8_SEEDS);
        }
        e8_end(5, E8_SEEDS);
    }
    e8_case("C2");
    e8_talker(r, 4, scratch, wait_move());
    r->rules |= RULE_STRICT_MOVES;
    if (e8_go(r)) {  // the control starts; the same with the candidate unsupported does not
        static V20Run other;
        const E8Patch p = {.version = E8_V26};
        r->player[0].mon.moves[1].unsupported = 1;
        E8_EQ(e8_try(&other.b, &other.log, r, &p, 7), E8_INIT);
        E8_EQ(e8_init_error, BI_UNSUPPORTED_MOVE);
        e8_turn(e8_use(0, 0), e8_wait(1));
        E8_EQ(e8_ran(0, 0, 1), E8_HIT + 1);
    }
    e8_end(3, 1);
    // C3: Protect called turn after turn: the called move keeps the count; a Sleep Talk that fails ends it.
    for (unsigned k = 0; k < 2; ++k) {
        e8_case("C3");
        e8_talker(r, k ? 2 : 4, e8_guard_move(BEFF_PROTECT), scratch);
        if (e8_go(r)) {
            e8_turn(e8_use(0, 0), e8_use(1, 0));
            E8_EQ(e8_events(EV_PROTECTED, 0), 1);
            E8_EQ(e8_mon(0, 0)->vol.protect_uses, 1);
            if (k) {
                e8_turn(e8_use(0, 0), e8_use(1, 0));  // it wakes up: Sleep Talk fails
                E8_EQ(e8_mon(0, 0)->vol.protect_uses, 0);
            } else {
                e8_mon(0, 0)->vol.protect_uses = 0;  // so that the second one surely works
                e8_turn(e8_use(0, 0), e8_use(1, 0));
                E8_EQ(e8_mon(0, 0)->vol.protect_uses, 1);
            }
        }
        e8_end(3, 2);
    }
    // C4: the eight E7 limits on a sleeping Pokemon (Sleep Talk; an attack; a status move). Apart: whether Sleep Talk can
    // be chosen (`sel`: every slot of the menu), which slots it may call, and which it did call. The AI, the menu and the
    // command check agree on Sleep Talk (7 = all three allow it, 0 = none).
    static const struct { uint8_t item, sel, calls, uses; } c4[10] = {
        {1, 7, 6, 1}, {2, 7, 6, 1}, {3, 7, 6, 1},  // Choice Band, Specs, Scarf: free before a move
        {4, 2, 2, 0},                              // Assault Vest: no status move, called ones included
        {0, 2, 2, 0},                              // Taunt: as above
        {0, 2, 2, 0},                              // Encore into the attack
        {0, 5, 4, 1},                              // Disable on the attack
        {0, 5, 4, 1},                              // Torment after the attack
        {0, 6, 6, 0},                              // Disable on Sleep Talk
        {1, 2, 6, 0},                              // Choice Band locked into the attack: the lock is not asked of a called move
    };
    for (unsigned k = 0; k < 10; ++k) {
        e8_case("C4");
        e8_single(r, 100, 320, 100, e8_talk(6), 500, 500, 10, wait_move());
        e8_status(&r->player[0], BST_SLEEP, 4);
        e8_slot(&r->player[0], 1, scratch);
        e8_slot(&r->player[0], 2, wait_move());
        if (c4[k].item) hold(&r->player[0], e8_limit_item(c4[k].item - 1u));
        if (e8_go(r)) {
            BattlerVolatiles *v = &e8_mon(0, 0)->vol;
            if (k == 4) v->taunt_turns = 3;
            if (k == 5) v->encore_turns = 3, v->encore_move = E8_HIT + 1;
            if (k == 6) v->disable_turns = 3, v->disable_move = E8_HIT + 1;
            if (k == 7) v->torment = true, v->last_move = E8_HIT + 1;
            if (k == 8) v->disable_turns = 3, v->disable_move = E8_TALK;
            if (k == 9) v->choice_move = E8_HIT + 1;
            E8_EQ(e8_sel(0, 0), c4[k].sel);
            E8_EQ(e8_candidates(), c4[k].calls);
            E8_EQ(e8_talk_allowed(), c4[k].uses ? 7 : 0);
            const Action other = e8_use(0, c4[k].sel & 2 ? 1 : 2);
            e8_turn(c4[k].uses ? e8_use(0, 0) : other, e8_wait(1));
            const unsigned called = e8_ran(0, 0, 1);
            E8_EQ(called >= E8_HIT + 1 && called <= E8_HIT + 2 && (c4[k].calls >> (called - E8_HIT) & 1), c4[k].uses);
            E8_EQ(e8_mon(0, 0)->pp[0], 10 - c4[k].uses);
            E8_EQ(e8_slp(0), 3);
        }
        e8_end(6, c4[k].uses);
    }
    // C5: the random numbers of Sleep Talk: one for the slot (whatever the number of candidates), one more for the foe
    // of a single-target move with two standing, none when it fails; then the called move draws as when it is chosen.
    static const struct { uint8_t mask, left, foes, draws; bool spread; } c5[8] = {
        {2, 4, 1, 1, false}, {14, 4, 1, 1, false}, {2, 0, 1, 0, false}, {0, 4, 1, 0, false},
        {2, 4, 2, 2, false}, {2, 4, 2, 1, true}, {14, 4, 2, 2, false}, {2, 1, 1, 0, false}};
    for (unsigned k = 0; k < 8; ++k) {
        e8_case("C5");
        e8.guard = c5[k].left < 2 && c5[k].mask;  // awake: any move draws as little
        unsigned draws[2] = {0, 0};
        for (unsigned direct = 0; direct < 2; ++direct) {
            const BattleMove m = c5[k].spread ? v19_spread(40) : scratch;
            if (c5[k].foes == 2) {
                static const uint16_t v[4][3] = {{320, 320, 100}, {500, 500, 10}, {500, 500, 50}, {500, 500, 5}};
                e8_double(r, v, (BattleMove[]){e8_talk(c5[k].mask), wait_move(), wait_move(), wait_move()});
            } else {
                e8_single(r, 100, 320, 100, e8_talk(c5[k].mask), 500, 500, 10, wait_move());
            }
            for (unsigned s = 1; s < 4; ++s) e8_slot(&r->player[0], s, m);
            if (!direct && c5[k].left) e8_status(&r->player[0], BST_SLEEP, c5[k].left);
            if (!e8_go(r)) continue;
            const Action a[] = {e8_use(0, direct ? 1 : 0), v19_wait(1, 0), v19_wait(0, 1), v19_wait(1, 1)};
            e8_turn_n(a, c5[k].foes == 2 ? 4 : 2);
            draws[direct] = e8_draws;
            if (!direct) E8_EQ(e8_talk_draws(), c5[k].draws);
        }
        // The rest of the turn draws as much as with the same move chosen awake (nothing at all if Sleep Talk failed).
        const unsigned order = c5[k].foes == 2 ? 4 : 2;
        E8_EQ(draws[0], c5[k].draws ? draws[1] + c5[k].draws : order);
        E8_OK(draws[1] > order);
        e8_end(3, 1);
    }
    // C6: Rest with several reasons to fail: the first one in the reference's order says why. Full HP before the
    // ability; the ability before the terrain; called while asleep before all; nothing ever changes.
    for (unsigned k = 0; k < 4; ++k) {
        e8_case("C6");
        e8_single(r, k == 0 || k == 3 ? 320 : 100, 320, 10, k == 3 ? e8_talk(2) : e8_rest(), 500, 500, 100, terrain_move(BTERRAIN_ELECTRIC));
        if (k < 2) {
            const BattleAbilityHook h = hk(BABIL_STATUS_IMMUNE, 1u << BST_SLEEP, 0, 0, 0, 0, 0, 0);
            give(&r->player[0], hooks(15, 1, &h));
        }
        if (k == 2) e8_status(&r->player[0], BST_BURN, 0);
        if (k == 3) e8_slot(&r->player[0], 1, e8_rest()), e8_status(&r->player[0], BST_SLEEP, 3);
        if (e8_go(r)) {
            e8_turn(e8_use(0, 0), e8_use(1, 0));
            E8_EQ(e8_events(EV_FAIL, E8_REST), k == 0 || k == 3);
            E8_EQ(e8_events(EV_ABILITY_BLOCK, 0), k == 1);
            E8_EQ(e8_events(EV_TERRAIN_BLOCK, 0), k == 2);
            E8_EQ(e8_hp(0, 0), k == 0 || k == 3 ? 320 : k == 1 ? 100 : 80);
            E8_EQ(BATTLE_CONDITION_KIND(e8_mon(0, 0)->status), k == 2 ? BST_BURN : k == 3 ? BST_SLEEP : BST_NONE);
        }
        e8_end(5, k == 3 ? 2 : 1);
    }
    // C7: the sleep of another cause and Rest's are one state: the same counter, kept on the bench, down by one at each
    // turn the Pokemon would act; what differs is only where the counter starts.
    for (unsigned k = 0; k < 2; ++k) {
        e8_case("C7");
        e8.guard = k;  // no E8 move: the sleep the GC always had
        e8_single(r, 100, 320, 100, e8_rest(), 500, 500, 10, wait_move());
        e8_reserve(r, 0, 300, 300);
        if (k) e8_status(&r->player[0], BST_SLEEP, 3);
        if (e8_go(r)) {
            e8_turn(k ? e8_switch(0, 0, 1) : e8_use(0, 0), e8_wait(1));
            e8_turn(k ? e8_switch(0, 0, 0) : e8_switch(0, 0, 1), e8_wait(1));
            if (!k) e8_turn(e8_switch(0, 0, 0), e8_wait(1));
            E8_EQ(e8_slp(0), 3);
            static const uint8_t slp[] = {2, 1, 0, 0};
            for (unsigned t = 0; t < 4; ++t) {
                e8_turn(e8_wait(0), e8_wait(1));
                E8_EQ(e8_slp(0), slp[t]);
                E8_EQ(e8_ran(0, 0, 0), t >= 2 ? 151 : 0);
                E8_EQ(e8_mon(0, 0)->pp[1], t >= 2 ? 41 - (int)t : 40);
            }
            E8_EQ(e8_hp(0, 0), k ? 100 : 320);
        }
        e8_end(14, k ? 0 : 1);
    }
    // C8: a sleeper with nothing it may choose: Struggle is offered, sleep stops it, and every turn ends.
    for (unsigned k = 0; k < 3; ++k) {
        e8_case("C8");
        e8.guard = true;
        e8_single(r, 100, 320, 100, e8_talk(0), 500, 500, 10, wait_move());
        e8_slot(&r->player[0], 1, e8_rest());
        e8_status(&r->player[0], BST_SLEEP, 4);
        if (k == 1) hold(&r->player[0], e8_limit_item(3));
        if (e8_go(r)) {
            if (k == 0) e8_mon(0, 0)->vol.taunt_turns = 5;
            if (k == 2) e8_mon(0, 0)->pp[0] = e8_mon(0, 0)->pp[1] = 0;
            E8_EQ(e8_sel(0, 0), 0);
            E8_OK(battle_can_struggle(&e8_run.b, E8_P));
            for (unsigned t = 0; t < 4; ++t) {
                Action a;
                battle_choose_at(&e8_run.b, E8_P, &a);
                e8_turn(a, e8_wait(1));
                E8_EQ(a.kind, ACT_STRUGGLE);
                E8_EQ(e8_hp(1, 0) < 500, t == 3);
            }
        }
        e8_end(10, 0);
    }
    // C9: no call within a call: in the AI's battles every Sleep Talk runs at most one other move, never itself, and
    // pays one PP; the moves it calls pay none.
    e8_case("C9");
    {
        unsigned talks = 0, deeper = 0, wrong_pp = 0, called = 0;
        for (uint32_t seed = 1; seed <= 64; ++seed) {
            e8_single(r, 120, 320, 100, e8_talk(14), 500, 500, 10, e8_talk(12));
            e8_slot(&r->player[0], 1, e8_rest());
            e8_slot(&r->player[0], 2, scratch);
            e8_slot(&r->player[0], 3, e8_wish());
            e8_slot(&r->opponent[0], 1, e8_rest());
            e8_slot(&r->opponent[0], 2, scratch);
            e8_slot(&r->opponent[0], 3, e8_split());
            if (!e8_go_seed(r, seed)) continue;
            for (unsigned t = 0; t < 30 && e8_run.b.outcome == OUTCOME_NONE; ++t) {
                Action a[2];
                unsigned pp[2];
                for (uint8_t side = 0; side < 2; ++side) {
                    battle_choose_at(&e8_run.b, (Position){side, 0}, &a[side]);
                    pp[side] = 0;
                    for (unsigned s = 0; s < 4; ++s) pp[side] += e8_mon(side, 0)->pp[s];
                }
                e8_turn(a[0], a[1]);
                for (uint8_t side = 0; side < 2; ++side) {
                    if (!e8_mon(side, 0) || !e8_ran(side, 0, 0)) continue;
                    unsigned left = 0;
                    for (unsigned s = 0; s < 4; ++s) left += e8_mon(side, 0)->pp[s];
                    if (a[side].kind == ACT_MOVE) wrong_pp += left + 1 != pp[side];
                    const bool talk = e8_ran(side, 0, 0) == E8_TALK;
                    talks += talk;
                    called += talk && e8_ran(side, 0, 1);
                    deeper += e8_ran(side, 0, 1) == E8_TALK || e8_ran(side, 0, talk ? 2 : 1) != 0;
                }
            }
        }
        if (e8.started) {
            E8_OK(talks > 200 && called > 50);
            E8_EQ(deeper, 0);
            E8_EQ(wrong_pp, 0);
        }
        e8_end(3, e8.uses);
    }
}

// ============================================================== refusals

static unsigned e8_refusals[4], e8_held[4], e8_proven[4];

// A request V26 must not accept. It holds if the battle does not start; its
// reason is proven only if the same request with the right bytes starts (the
// control) and the refusal comes from the stage it is meant for.
// `why`: the core's error it must stop with (0: the decoder refuses).
static void e8_refuse(uint8_t group, const char *name, const BattleRequest *bad, const E8Patch *p, E8Start stage,
                      int why, const BattleRequest *good) {
    static V20Run run;
    const E8Patch right = {.version = E8_V26};
    ++e8_refusals[group];
#ifdef GC_TEST_E8_BASELINE
    (void)name, (void)bad, (void)p, (void)stage, (void)why;
    if (e8_try(&run.b, &run.log, good, &right, 7) == E8_STARTED) ++e8_held[group];  // the control is a valid battle
    else printf("  e8 CONTROL NOT VALID %s\n", name);
#else
    const unsigned before = e8_patched;
    const E8Start got = e8_try(&run.b, &run.log, bad, p, 7);
    const int error = got == E8_INIT ? e8_init_error : 0;
    const bool written = e8_patched > before;
    const bool control = e8_try(&run.b, &run.log, good, &right, 7) == E8_STARTED;
    if (got != E8_STARTED && got != E8_NOT_ENCODED && written) ++e8_held[group];
    else printf("  e8 REFUSAL NOT HELD %s%s\n", name, written ? "" : " (nothing written)");
    if (got == stage && error == why && written && control) ++e8_proven[group];
    else if (e8_verbose()) printf("  e8 reason not proven: %s (stage %d, error %d, control %s)\n", name, got, error, control ? "starts" : "refused");
#endif
}

static void e8_refusal_cases(BattleRequest *r) {
    static BattleRequest good;
    static const struct { uint8_t kind; const char *name; E8Eff eff; } bad[] = {
        {E8_BEFF_ROOST, "Roost: a type out of range", {{E8_BEFF_ROOST, BWHO_USER, 0, 0xfe, 0, R_NORMAL, 0, 0}}},
        {E8_BEFF_ROOST, "Roost: becomes the type it loses", {{E8_BEFF_ROOST, BWHO_USER, 0, R_FLYING, 0, R_FLYING, 0, 0}}},
        {E8_BEFF_ROOST, "Roost: on the target", {{E8_BEFF_ROOST, BWHO_TARGET, 0, R_FLYING, 0, R_NORMAL, 0, 0}}},
        {E8_BEFF_ROOST, "Roost: arg1", {{E8_BEFF_ROOST, BWHO_USER, 0, R_FLYING, 1, R_NORMAL, 0, 0}}},
        {E8_BEFF_WISH, "Wish: 3 turn ends", {{E8_BEFF_WISH, BWHO_USER, 0, 1, 3, 2, 0, 0}}},
        {E8_BEFF_WISH, "Wish: 0 turn ends", {{E8_BEFF_WISH, BWHO_USER, 0, 1, 0, 2, 0, 0}}},
        {E8_BEFF_WISH, "Wish: a third", {{E8_BEFF_WISH, BWHO_USER, 0, 1, 2, 3, 0, 0}}},
        {E8_BEFF_WISH, "Wish: flags", {{E8_BEFF_WISH, BWHO_USER, 0, 1, 2, 2, BEFL_TYPE_CHART, 0}}},
        {E8_BEFF_PAIN_SPLIT, "Pain Split: arg0", {{E8_BEFF_PAIN_SPLIT, BWHO_TARGET, 0, 1, 0, 0, 0, 0}}},
        {E8_BEFF_PAIN_SPLIT, "Pain Split: on the user", {{E8_BEFF_PAIN_SPLIT, BWHO_USER, 0, 0, 0, 0, 0, 0}}},
        {E8_BEFF_PAIN_SPLIT, "Pain Split: a chance", {{E8_BEFF_PAIN_SPLIT, BWHO_TARGET, 50, 0, 0, 0, 0, 0}}},
        {E8_BEFF_STAT_HEAL, "Strength Sap: another stat than its drop", {{E8_BEFF_STAT_HEAL, BWHO_USER, 0, BSTAT_DEF, 0, 0, 0, 0}}},
        {E8_BEFF_STAT_HEAL, "Strength Sap: no such stat", {{E8_BEFF_STAT_HEAL, BWHO_USER, 0, BSTAT_COUNT, 0, 0, 0, 0}}},
        {E8_BEFF_STAT_HEAL, "Strength Sap: arg2", {{E8_BEFF_STAT_HEAL, BWHO_USER, 0, BSTAT_ATK, 0, 1, 0, 0}}},
        {E8_BEFF_SEED, "Leech Seed: a sixteenth", {{E8_BEFF_SEED, BWHO_TARGET, 0, R_GRASS, 0, 16, 0, 0}}},
        {E8_BEFF_SEED, "Leech Seed: divisor 0", {{E8_BEFF_SEED, BWHO_TARGET, 0, R_GRASS, 0, 0, 0, 0}}},
        {E8_BEFF_SEED, "Leech Seed: a type out of range", {{E8_BEFF_SEED, BWHO_TARGET, 0, 0xfe, 0, 8, 0, 0}}},
        {E8_BEFF_SEED, "Leech Seed: the reserved byte", {{E8_BEFF_SEED, BWHO_TARGET, 0, R_GRASS, 0, 8, 0, 1}}},
        {E8_BEFF_REST, "Rest: 2 turns", {{E8_BEFF_REST, BWHO_USER, 0, 0, 0, 2, 0, 0}}},
        {E8_BEFF_REST, "Rest: 0 turns", {{E8_BEFF_REST, BWHO_USER, 0, 0, 0, 0, 0, 0}}},
        {E8_BEFF_REST, "Rest: on the target", {{E8_BEFF_REST, BWHO_TARGET, 0, 0, 0, 3, 0, 0}}},
        {E8_BEFF_SLEEP_TALK, "Sleep Talk: a fifth slot", {{E8_BEFF_SLEEP_TALK, BWHO_USER, 0, 0x12, 0, 0, 0, 0}}},
        {E8_BEFF_SLEEP_TALK, "Sleep Talk: arg1", {{E8_BEFF_SLEEP_TALK, BWHO_USER, 0, 2, 1, 0, 0, 0}}},
    };
    for (unsigned k = 0; k < sizeof bad / sizeof *bad; ++k) {
        const uint8_t kind = bad[k].kind;
        const bool second = kind == E8_BEFF_REST || kind == E8_BEFF_SLEEP_TALK;
        e8_single(r, 100, 400, 100, kind == E8_BEFF_ROOST ? e8_roost() : kind == E8_BEFF_WISH ? e8_wish() :
                  kind == E8_BEFF_PAIN_SPLIT ? e8_split() : kind == E8_BEFF_STAT_HEAL ? e8_sap() :
                  kind == E8_BEFF_SEED ? e8_seed() : kind == E8_BEFF_REST ? e8_rest() : e8_talk(2),
                  400, 400, 10, wait_move());
        const E8Patch p = {.version = E8_V26, .bad = true, .kind = kind, .eff = bad[k].eff};
        // A type out of range needs the request's type count: the core's check, as BEFF_WEATHER_TYPE.
        e8_refuse(second ? 2 : 1, bad[k].name, r, &p, bad[k].eff.b[3] == 0xfe ? E8_INIT : E8_DECODE,
                  bad[k].eff.b[3] == 0xfe ? BI_RECOVERY_TYPE : 0, r);
    }
    // E8 bytes in V25: refused, as V25 has no such kind. One per move.
    for (unsigned kind = E8_FIRST; kind < E8_FIRST + E8_KINDS; ++kind) {
        const E8Patch p = {.version = 25};
        e8_single(r, 100, 400, 100, kind == E8_BEFF_ROOST ? e8_roost() : kind == E8_BEFF_WISH ? e8_wish() :
                  kind == E8_BEFF_PAIN_SPLIT ? e8_split() : kind == E8_BEFF_STAT_HEAL ? e8_sap() :
                  kind == E8_BEFF_SEED ? e8_seed() : kind == E8_BEFF_REST ? e8_rest() : e8_talk(2),
                  400, 400, 10, wait_move());
        e8_refuse(kind == E8_BEFF_REST || kind == E8_BEFF_SLEEP_TALK ? 2 : 1, "an E8 kind in V25", r, &p, E8_DECODE, 0, r);
    }
    const E8Patch right = {.version = E8_V26};
    // Roost without its heal; Strength Sap without its drop, or with another; two effects where one is allowed.
    e8_single(&good, 100, 400, 100, e8_roost(), 400, 400, 10, wait_move());
    *r = good;
    r->player[0].mon.moves[0].effects[0] = fx(BEFF_STAT, BWHO_TARGET, 0, BSTAT_ATK, 1, 0);
    e8_refuse(1, "Roost without its heal", r, &right, E8_DECODE, 0, &good);
    e8_single(&good, 100, 400, 100, e8_sap(), 400, 400, 10, wait_move());
    *r = good;
    r->player[0].mon.moves[0].effect_count = 1;
    r->player[0].mon.moves[0].effects[1] = (BattleEffect){0};
    e8_refuse(1, "Strength Sap without its drop", r, &right, E8_DECODE, 0, &good);
    *r = good;
    r->player[0].mon.moves[0].effects[1].arg1 = -2;
    e8_refuse(1, "Strength Sap with a drop of 2", r, &right, E8_DECODE, 0, &good);
    // The wrong target class.
    static const struct { uint8_t kind, target; } cls[] = {
        {E8_BEFF_WISH, BTARGET_SINGLE}, {E8_BEFF_PAIN_SPLIT, BTARGET_ALL_FOES}, {E8_BEFF_SEED, BTARGET_ALL_FOES},
        {E8_BEFF_REST, BTARGET_SINGLE}, {E8_BEFF_SLEEP_TALK, BTARGET_SINGLE}};
    for (unsigned k = 0; k < sizeof cls / sizeof *cls; ++k) {
        const uint8_t kind = cls[k].kind;
        e8_single(&good, 100, 400, 100, kind == E8_BEFF_WISH ? e8_wish() : kind == E8_BEFF_PAIN_SPLIT ? e8_split() :
                  kind == E8_BEFF_SEED ? e8_seed() : kind == E8_BEFF_REST ? e8_rest() : e8_talk(2), 400, 400, 10, wait_move());
        *r = good;
        r->player[0].mon.moves[0].target = cls[k].target;
        e8_refuse(kind == E8_BEFF_REST || kind == E8_BEFF_SLEEP_TALK ? 2 : 1, "the wrong target class", r, &right, E8_DECODE, 0, &good);
    }
    // Sleep Talk calling itself, an empty slot or a charging move: the core sees the Pokemon's moves.
    e8_single(&good, 100, 400, 100, e8_talk(2), 400, 400, 10, wait_move());
    for (unsigned k = 0; k < 3; ++k) {
        *r = good;
        e8_slot(&r->player[0], 0, e8_talk(k == 0 ? 3 : k == 1 ? 10 : 2));
        if (k == 2) e8_slot(&r->player[0], 1, charge_move(80, BSEMI_NONE));
        e8_refuse(2, k == 0 ? "Sleep Talk calls itself" : k == 1 ? "Sleep Talk calls an empty slot" :
                                                                  "Sleep Talk calls a charging move", r, &right, E8_INIT, BI_CALLED_SLOTS, &good);
    }
    // Triple and Rotation: no reference. The exporter writes no E8 record there, and the core takes none.
    for (unsigned k = 0; k < 4; ++k) {
        const bool second = k >= 2;
        const BattleMove m = second ? e8_rest() : e8_wish();
        e8_single(&good, 100, 400, 100, m, 400, 400, 10, wait_move());
        e8_base(r, k & 1 ? BATTLE_FORMAT_ROTATION : BATTLE_FORMAT_TRIPLE);
        for (unsigned i = 0; i < 3; ++i) {
            e8_put(&r->player[i], 100, 400, (uint16_t)(50 + i), E8_NONE, i ? wait_move() : m);
            e8_put(&r->opponent[i], 400, 400, (uint16_t)(10 + i), E8_NONE, wait_move());
        }
        e8_refuse(second ? 2 : 1, k & 1 ? "an E8 move in a Rotation" : "an E8 move in a Triple", r, &right, E8_INIT, BI_RECOVERY_FORMAT, &good);
    }
}

// ================================================================ the run

static int test_v26_e8(void) {
    static BattleRequest r;
    e8_roost_cases(&r);
    e8_wish_cases(&r);
    e8_split_cases(&r);
    e8_sap_cases(&r);
    e8_seed_cases(&r);
    e8_first_combined(&r);
    e8_rest_cases(&r);
    e8_talk_cases(&r);
    e8_second_combined(&r);
    e8_combinations(&r);
    e8_refusal_cases(&r);

    static const char *const half[] = {"", "first half (Roost, Wish, Pain Split, Strength Sap, Leech Seed)",
                                       "second half (Rest, Sleep Talk)", "combinations (both halves, E7, random numbers)"};
    bool plan_kept = true, all = true, baseline = true;
    for (uint8_t g = 1; g <= 3; ++g) {
        unsigned rows = 0, rows_passed = 0, cases = 0, passed = 0, outside = 0, vacuous = 0;
        for (unsigned i = 0; i < E8_ROWS; ++i) {
            const E8Row *w = &e8_rows[i];
            if (w->group != g) continue;
            if (w->ran != w->cases) {
                plan_kept = false;
                printf("  e8 PLAN NOT KEPT %s: %u of %u cases ran\n", w->row, w->ran, w->cases);
            }
            if (!w->cases) {
                ++outside;
                printf("  e8 %s outside the GC: %s\n", w->row, w->outside);
                continue;
            }
            ++rows;
            rows_passed += w->passed == w->cases;
            cases += w->cases, passed += w->passed, vacuous += w->vacuous;
            if (e8_verbose() || (w->passed && w->passed < w->cases))
                printf("  e8 %-3s %u/%u cases pass\n", w->row, w->passed, w->cases);
#ifdef GC_TEST_E8_BASELINE
            if (w->passed > w->vacuous) printf("  e8 VACUOUS %s: %u cases pass without the feature\n", w->row, w->passed - w->vacuous);
#endif
        }
        unsigned common = 0, common_passed = 0;
        for (unsigned i = 0; i < E8_ROWS; ++i)
            if (e8_rows[i].group == g && e8_common(e8_rows[i].row)) common += e8_rows[i].cases, common_passed += e8_rows[i].passed;
        const bool done = rows_passed == rows && e8_total_done[g] == e8_total_planned[g] &&
                          e8_held[g] == e8_refusals[g] && e8_proven[g] == e8_refusals[g];
        printf("e8 %s: %s\n", half[g], done ? "COMPLETE" : "NOT COMPLETE");
        printf("   rows %u/%u (outside the GC: %u), cases %u/%u, battles started %u/%u, comparisons %u/%u\n", rows_passed,
               rows, outside, passed, cases, e8_total_started[g], e8_total_battles[g], e8_total_done[g], e8_total_planned[g]);
#ifdef GC_TEST_E8_BASELINE
        printf("   refusal controls valid %u/%u\n", e8_held[g], e8_refusals[g]);
#else
        printf("   refusals held %u/%u, reason proven %u/%u\n", e8_held[g], e8_refusals[g], e8_proven[g], e8_refusals[g]);
#endif
        if (common) printf("   of these cases: common HP base %u/%u, the moves' own %u/%u\n", common_passed, common,
                           passed - common_passed, cases - common);
        all = all && done;
        baseline = baseline && e8_total_started[g] == e8_total_battles[g] && passed == vacuous && e8_held[g] == e8_refusals[g];
    }
#ifdef GC_TEST_E8_BASELINE
    printf("e8 baseline: %s\n", plan_kept && baseline ? "every battle is valid, no case passes without the feature (guards apart)" : "FAILED");
    return plan_kept && baseline ? 0 : 1;
#else
    (void)baseline;
    if (!plan_kept) return 2;
    if (e8_held[1] != e8_refusals[1] || e8_held[2] != e8_refusals[2]) return 3;
    printf("e8: %s\n", all ? "COMPLETE" : "NOT COMPLETE (V26 must not be the latest version, nor the exporter's default)");
    return all ? 0 : 1;
#endif
}
