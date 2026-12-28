// The E8 Labs on the GC core alone (M4-B1k, docs/b1k-v26-dolphin.md), before and
// beside Dolphin: a preview, never a reference. Input: a Frontier test log with
// the Labs' requests (E8LAB, E8LABHEX: gc_e8_lab_export.c) and plans (E8LREF:
// gc_e8_lab_reference.c).
//
//   build/battle-e8labsim LOG > sim.log
//       every Lab from its own fixed seed (the battle id, as on the GameCube),
//       the player by the plan (Labs without one: the core's chooser, at most
//       TURN_LIMIT turns, then a forfeit), in the companion's line formats, so that
//       tools/dolphin_verify.py checks it like a Dolphin log.
//   build/battle-e8labsim LOG -draws LAB
//       turn 1 of the Lab with DRAW_SEEDS seeds: which slot Sleep Talk calls and
//       at which foe. Exit 1 unless the candidates, and the foes, come up equally
//       often (within 10%).
#define main logsim_main
#include "battle_logsim.c"
#undef main

#include "battle_internal.h"

enum { LABS = 64, TURNS = 16, TURN_LIMIT = 300, DRAW_SEEDS = 8000, SLEEP_TALK = 214 };
typedef struct {
    unsigned lab, length, got, turns;
    uint8_t bytes[4096], acts[TURNS][4], send[TURNS][4];
} Lab;
static Lab fixtures[LABS];
static unsigned lab_count;

static Lab *lab_at(unsigned n, bool create) {
    for (unsigned i = 0; i < lab_count; ++i)
        if (fixtures[i].lab == n) return &fixtures[i];
    if (!create || lab_count == LABS) return NULL;
    fixtures[lab_count].lab = n;
    return &fixtures[lab_count++];
}

static bool read_labs(const char *path) {
    static char line[2048];
    FILE *f = fopen(path, "r");
    if (!f) return false;
    while (fgets(line, sizeof line, f)) {
        unsigned n, a, b, v;
        char text[256];
        const char *p;
        Lab *l;
        if ((p = strstr(line, "E8LAB L")) && sscanf(p, "E8LAB L%u v=%u bytes=%u", &n, &a, &b) == 3) {
            if (!(l = lab_at(n, true)) || l->length || b > sizeof l->bytes) return false;
            l->length = b;
        } else if ((p = strstr(line, "E8LABHEX L")) && sscanf(p, "E8LABHEX L%u off=%u hex=%255s", &n, &a, text) == 3) {
            if (!(l = lab_at(n, false))) return false;
            for (unsigned i = 0; text[i] && text[i + 1] && a + i / 2 < sizeof l->bytes; i += 2, ++l->got) {
                sscanf(text + i, "%2x", &v);
                l->bytes[a + i / 2] = (uint8_t)v;
            }
        } else if ((p = strstr(line, "E8LREF lab=")) &&
                   sscanf(p, "E8LREF lab=%u seed=%u n=%u turns=%*u end=%*u plan=%255s", &n, &a, &b, text) == 4 && a == 0) {
            if (!(l = lab_at(n, true)) || !b || b > TURNS || strlen(text) != 12) return false;
            for (unsigned i = 0; i < 4; ++i) {
                sscanf(text + 2 * i, "%2x", &v);
                l->acts[b - 1][i] = (uint8_t)v;
                sscanf(text + 8 + i, "%1x", &v);
                l->send[b - 1][i] = (uint8_t)v;
            }
            if (l->turns < b) l->turns = b;
        }
    }
    fclose(f);
    // L327 has no reference: Sleep Talk three times, the other sleeper, three times more.
    Lab *loose = lab_at(327, false);
    if (loose && !loose->turns) loose->turns = 7, loose->acts[3][0] = 0x81;
    for (unsigned i = 0; i < lab_count; ++i)
        if (!fixtures[i].length || fixtures[i].got != fixtures[i].length) {
            fprintf(stderr, "L%u: request incomplete (%u of %u bytes)\n", fixtures[i].lab, fixtures[i].got, fixtures[i].length);
            return false;
        }
    return lab_count != 0;
}

static Battle b_;
static BattleRequest request_;
static EventLog log_;

// The plan's letter for the player's battler (gc_e8_lab_reference.c), as a command the core accepts.
static bool planned(const Lab *l, unsigned turn, Position user, Action *a) {
    const unsigned act = l->acts[turn - 1][2 * user.slot];
    *a = (Action){.kind = ACT_MOVE, .user = user, .move_slot = act & 0xf};
    if (act & 0x80) {
        *a = (Action){.kind = ACT_SWITCH, .user = user, .reserve = act & 0xf};
        return battle_validate_action(&b_, a);
    }
    if (act >> 4) {
        a->target.pos = (Position){(uint8_t)(((act >> 4) - 1) & 1), (uint8_t)(((act >> 4) - 1) >> 1)};
        return battle_validate_action(&b_, a);
    }
    for (uint8_t k = 0; k < 4; ++k) {
        a->target.pos = (Position){(uint8_t)(1 - (k & 1)), (uint8_t)(k >> 1)};
        if (battle_validate_action(&b_, a)) return true;
    }
    return false;
}

// A Lab without a plan (L323, L325): the slots in turn, slot 1 on turn 1, 2 on turn 2, the next
// open one if it is closed, at the first foe that can be chosen; Dolphin is driven the same way.
static bool cycled(unsigned turn, Position user, Action *a) {
    static Lab one;
    for (unsigned k = 0; k < 4; ++k) {
        one.acts[0][2 * user.slot] = (uint8_t)((turn - 1 + k) % 4);
        if (planned(&one, 1, user, a)) return true;
    }
    return false;
}

static bool run(const Lab *l) {
    if (!battle_request_decode(l->bytes, l->length, &request_)) return false;
    const uint32_t crc = ~wire_crc(UINT32_MAX, l->bytes, l->length);
    report("PH3 MODE id=1 v1 app=%04x v%u request=%u crc=%08x nonce=%08x\n", 0x4243u, request_.version, l->length, crc, l->lab);
    report("PH3 REQUEST format=%u rules=%04x trainer=%u class=%u env=%u policy=%u types=%u battle=%08x bytes=%u wire=%u us=%u\n",
           request_.format, request_.rules, request_.trainer_id, request_.trainer_class, request_.environment,
           request_.result_policy, request_.type_count, request_.battle_id, l->length, l->length, 1000u);
    for (unsigned at = 0; at < l->length; at += 32) {
        char hex[65] = "";
        for (unsigned i = at, k = 0; i < l->length && i < at + 32; ++i, k += 2) snprintf(hex + k, sizeof hex - k, "%02x", l->bytes[i]);
        report("PH9 REQ %04x %s\n", at, hex);
    }
    current = &request_;
    const int init = battle_init(&b_, &request_, request_.battle_id);
    report("PH3 CORE init=%d (%s) seed=%08x\n", init, battle_init_error_name(init), request_.battle_id);
    if (init != BI_OK) {
        report("BATTLE END outcome=unsupported\n");
        return true;
    }
    log_.count = 0;
    battle_begin(&b_, &log_);
    if (log_.count) log_turn(&b_, &log_, 0);
    const unsigned limit = l->turns ? l->turns : TURN_LIMIT;
    while (b_.outcome == OUTCOME_NONE) {
        Position pos;
        if (battle_pending_pivot(&b_, &pos)) return false;  // no Lab pivots
        if (battle_pending_replacement(&b_, &pos)) {
            const uint8_t mask = battle_replacement_mask(&b_, pos);
            uint8_t pick = 0;
            while (pick < 7 && !(mask & (1u << pick))) ++pick;
            if (pos.side == 0 && l->turns) pick = l->send[b_.turn - 1][2 * pos.slot];
            if (pos.side == 0) report("ROSTER PLAYER SEND OUT pos=%u roster=%u turn=%u\n", pos.slot, pick, b_.turn);
            log_.count = 0;
            if (!battle_replace(&b_, pos, pick, &log_)) return false;
            log_turn(&b_, &log_, b_.turn);
            continue;
        }
        const unsigned turn = b_.turn + 1u;
        Position actors[BC_MAX_ACTIVE];
        Action actions[BC_MAX_ACTIONS];
        unsigned k = 0, n = battle_collect_actors(&b_, 0, actors);
        if (turn > limit) {  // B on the command screen
            actions[k++] = (Action){.kind = ACT_FORFEIT, .user = {0, 0}};
        } else {
            for (unsigned i = 0; i < n; ++i) {
                static Battle scratch;  // the player's pick draws nothing from the battle
                Action forced, a;
                if (battle_forced_action(&b_, actors[i], &forced)) continue;
                scratch = b_;
                if (!l->turns && cycled(turn, actors[i], &a)) {
                } else if (!l->turns) battle_choose_at(&scratch, actors[i], &a);
                else if (!planned(l, turn, actors[i], &a)) {
                    fprintf(stderr, "L%u turn %u: the core refuses the planned action\n", l->lab, turn);
                    return false;
                }
                const unsigned target = a.kind == ACT_SWITCH ? a.reserve : a.target.pos.slot;
                report("MULTI ACTION turn=%u actor=%u kind=%u move_slot=%u target=%u rotation=%u\n", turn, actors[i].slot,
                       (unsigned)a.kind, a.move_slot, target, a.rotation);
                actions[k++] = (Action){.kind = a.kind, .user = {0, actors[i].slot}, .move_slot = a.move_slot,
                                        .target = {{1, (uint8_t)target}}, .rotation = a.rotation, .reserve = (uint8_t)target};
            }
            n = battle_collect_actors(&b_, 1, actors);
            for (unsigned i = 0; i < n; ++i) battle_choose_at(&b_, actors[i], &actions[k++]);
        }
        log_.count = 0;
        battle_run_turn(&b_, actions, k, &log_);
        log_turn(&b_, &log_, turn);
    }
    report("BATTLE END outcome=%u turns=%u\n", b_.outcome, b_.turn);
    return true;
}

static bool even(const char *what, const unsigned *count, unsigned n) {
    unsigned total = 0, kinds = 0;
    bool ok = true;
    for (unsigned i = 0; i < n; ++i) total += count[i], kinds += count[i] != 0;
    for (unsigned i = 0; i < n; ++i)
        ok &= !count[i] || (count[i] * kinds * 10u >= total * 9u && count[i] * kinds * 10u <= total * 11u);
    printf("E8LSIM %s", what);
    for (unsigned i = 0; i < n; ++i) printf(" %u", count[i]);
    printf(" of %u%s\n", total, ok && total ? "" : " FAIL");
    return ok && total;
}

static int draw(const Lab *l) {
    unsigned slot[4] = {0}, foe[2] = {0}, aimed = 0;
    if (!battle_request_decode(l->bytes, l->length, &request_)) {
        fprintf(stderr, "L%u: request not read\n", l->lab);
        return 1;
    }
    for (uint32_t seed = 1; seed <= DRAW_SEEDS; ++seed) {
        Position actors[BC_MAX_ACTIVE];
        Action actions[BC_MAX_ACTIONS];
        unsigned k = 0;
        const int init = battle_init(&b_, &request_, seed);
        if (init != BI_OK) {
            fprintf(stderr, "L%u seed %u: init %s\n", l->lab, (unsigned)seed, battle_init_error_name(init));
            return 1;
        }
        log_.count = 0;
        battle_begin(&b_, &log_);
        for (uint8_t side = 0; side < 2; ++side) {
            const unsigned n = battle_collect_actors(&b_, side, actors);
            for (unsigned i = 0; i < n; ++i, ++k)
                if (side) battle_choose_at(&b_, actors[i], &actions[k]);
                else if (!planned(l, 1, actors[i], &actions[k])) {
                    fprintf(stderr, "L%u seed %u: the core refuses the first move\n", l->lab, (unsigned)seed);
                    return 1;
                }
        }
        const Battler user = *battle_at(&b_, (Position){0, 0});
        log_.count = 0;
        battle_run_turn(&b_, actions, k, &log_);
        for (unsigned i = 0; i + 1 < log_.count; ++i) {
            const BattleEvent *e = &log_.events[i];
            if (e->kind != EV_MOVE_USED || e->move_id != SLEEP_TALK || e->user.side || e->user.slot) continue;
            for (unsigned s = 0; s < 4; ++s) {
                if (e[1].kind != EV_MOVE_USED || user.move_ids[s] != e[1].move_id) continue;
                ++slot[s];
                if ((user.moves[s].target & BTARGET_CLASS_MASK) == BTARGET_SINGLE && e[1].target.side == 1)
                    ++foe[e[1].target.slot & 1], ++aimed;
            }
        }
    }
    printf("E8LSIM L%u, %u seeds\n", l->lab, (unsigned)DRAW_SEEDS);
    const bool slots = even("called, by slot:", slot, 4);
    const bool foes = !aimed || request_.format == BATTLE_FORMAT_SINGLE || even("aimed at, left and right foe:", foe, 2);
    return slots && foes ? 0 : 1;
}

int main(int argc, char **argv) {
    (void)logsim_main;
    if (argc < 2 || !read_labs(argv[1])) {
        fprintf(stderr, "usage: battle-e8labsim LOG [-draws LAB]\n");
        return 2;
    }
    if (argc == 4 && strcmp(argv[2], "-draws") == 0) {
        const Lab *l = lab_at((unsigned)atoi(argv[3]), false);
        if (!l) return 2;
        static Lab one;
        one = *l;
        if (!one.turns) one.turns = 1;  // no plan (L327): the first move, which is Sleep Talk
        return draw(&one);
    }
    for (unsigned i = 0; i < lab_count; ++i)
        if (!run(&fixtures[i])) {
            fprintf(stderr, "L%u: cannot be played\n", fixtures[i].lab);
            return 1;
        }
    fprintf(stderr, "e8labsim: %u Labs\n", lab_count);
    return 0;
}
