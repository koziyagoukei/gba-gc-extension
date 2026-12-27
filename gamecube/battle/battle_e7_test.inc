#include <stdlib.h>

// ---------------------------------------------------------------- M4-B1d-a: E7 action limits (failing first)
//
// Included by battle_test.c under GC_TEST_E7 only (tools/e7-tests.sh); the
// default suite is unchanged. The cases of docs/b1d-e7-design.md 13 for the
// request V24 (docs/b1d-e7-design.md 14): Choice Band, Choice Specs, Choice
// Scarf, Assault Vest (item records) and Taunt, Encore, Disable, Torment (move
// effects). V24 does not exist yet: each case encodes a V23 request with
// stand-ins, writes the V24 bytes over them (the version byte, the limit
// moves' descriptors and flags, the items' records) and expects the GC to
// start the battle and behave as the Expansion references measured
// (Frontier test/battle/gc_e7_reference.c, the E7REF lines). Today every case
// is refused at its start (the decoder knows no V24): that is what M4-B1d-a
// records. The refusal cases (bad V24 bytes, E7 bytes in V23, Rotation) must
// hold today and after B1d-b.
//
// What B1d-b must make true: every case starts, every check passes, every
// refusal holds, and the default battle_test, the trace corpora (V11..V23)
// and the old exporter output stay byte-identical.
//
// The checks use only what exists today: the command targets of a slot (0 =
// cannot be selected), Struggle, battle_validate_action, the events, PP and
// HP. No new state field or event is named, so B1d-b is free in how it holds
// the limits.

enum {
#ifdef GC_TEST_E7_VERSION
    E7_V24 = GC_TEST_E7_VERSION,  // a later version (E7_VERSION=25 tools/e7-tests.sh): the limits stay the same
#else
    E7_V24 = 24,
#endif
    E7_BEFF_LIMIT = 22,          // BEFF_COUNT today
    E7_LIMIT_TAUNT = 1, E7_LIMIT_ENCORE = 2, E7_LIMIT_DISABLE = 3, E7_LIMIT_TORMENT = 4,
    E7_BMF_NO_ENCORE = 0x80,     // V24 move flag bit 7: Encore fails on this move
    E7_BITEM_MOVE_LIMIT = 8,     // BITEM_COUNT today
    E7_BIML_CHOICE_LOCK = 1, E7_BIML_NO_STATUS = 2,
    E7_BAND = 442, E7_SPECS = 443, E7_SCARF = 444, E7_VEST = 503,  // the Frontier build's item ids
    E7_SRC = 0xE700,             // stand-in source effect of a limit move: E7_SRC + kind
};

// ------------------------------------------------------------- the V24 bytes

typedef struct { uint8_t b[BATTLE_EFFECT_BYTES]; } E7Eff;
typedef struct { uint8_t b[BATTLE_ITEM_RECORD_BYTES]; } E7Rec;

// The only accepted limit descriptors (docs/b1d-e7-design.md 14.2): arg0 the
// limit, arg2 the timer it starts with, arg1 the change when the target has
// not acted yet this turn.
static E7Eff e7_limit_bytes(uint8_t kind) {
    static const uint8_t turns[] = {0, 4, 4, 4, 0};  // Torment 0: until a switch (measured)
    static const int8_t unacted[] = {0, -1, -1, 0, 0};
    return (E7Eff){{E7_BEFF_LIMIT, BWHO_TARGET, 0, kind, (uint8_t)unacted[kind], turns[kind], 0, 0}};
}
// The only accepted item record pairs (14.3).
static void e7_item_bytes(uint16_t item, E7Rec out[2]) {
    uint8_t stage = 0, limit = E7_BIML_CHOICE_LOCK;
    switch (item) {
    case E7_BAND: stage = ST(BMOD_ATTACK, BCAT_PHYSICAL); break;
    case E7_SPECS: stage = ST(BMOD_ATTACK, BCAT_SPECIAL); break;
    case E7_SCARF: stage = ST(BMOD_SPEED, 0); break;
    default: stage = ST(BMOD_DEFENSE, BCAT_SPECIAL) | BMODF_DEFENDER, limit = E7_BIML_NO_STATUS; break;
    }
    out[0] = (E7Rec){{BITEM_MODIFIER, stage, 150, 0, 0, 0, 0, 0}};
    out[1] = (E7Rec){{E7_BITEM_MOVE_LIMIT, limit, 0, 0, 0, 0, 0, 0}};
}

// ---------------------------------------------------------------- stand-ins

// A limit move as V23 can carry it: a single-target status move lowering the
// target's accuracy, marked by its source effect.
static BattleMove e7_limit_move(uint8_t kind) {
    BattleMove m = status_move(BTARGET_SINGLE, 0);
    push(&m, fx(BEFF_STAT, BWHO_TARGET, 0, BSTAT_ACC, -1, 0));
    m.source_effect = (uint16_t)(E7_SRC + kind);
    return m;
}
// An item as V23 can carry it: two Leftovers records under the item's id.
static BattleItem e7_item(uint16_t source) {
    BattleItem it = {.cls = BICLASS_RECORDS, .count = 2, .source = source};
    for (unsigned i = 0; i < 2; ++i) {
        it.records[i].kind = BITEM_HP;
        it.records[i].hp.timing = BITIME_END_TURN;
        it.records[i].hp.op = BIHP_HEAL;
        it.records[i].hp.divisor = 16;
    }
    return it;
}

// ------------------------------------------------------------------ patching

typedef struct {
    uint8_t version;
    // Moves: patched by source effect (E7_SRC + kind); `eff` overrides the descriptor, `flags` the move flags.
    bool bad_eff[5];
    E7Eff eff[5];
    uint8_t extra_flags[5];
    // Items: patched by source id; `rec` overrides the records.
    bool bad_rec;
    uint16_t bad_item;
    E7Rec rec[2];
} E7Patch;
static E7Patch e7_patch(void) { return (E7Patch){.version = E7_V24, .extra_flags = {0, 0, E7_BMF_NO_ENCORE, 0, 0}}; }

static unsigned e7_cases, e7_started, e7_checks, e7_failed, e7_refusals, e7_refusals_held, e7_moves_patched,
    e7_items_patched;
#define E7_CHECK(name, cond)                                                    \
    do {                                                                        \
        ++e7_checks;                                                            \
        if (!(cond)) {                                                          \
            ++e7_failed;                                                        \
            printf("  e7 FAIL %-52s %s\n", name, #cond);                        \
        }                                                                       \
    } while (0)

// Encodes `r` (V23 with stand-ins), writes the V24 bytes and runs the GC's
// start path. Returns whether the battle started.
static bool e7_try(Battle *b, EventLog *log, const BattleRequest *r, const E7Patch *p, uint32_t seed) {
    static BattleRequest d;
    static uint8_t bytes[8192];
    const uint32_t n = battle_request_encode(r, bytes, sizeof bytes);
    if (!n) return false;
#ifdef GC_TEST_E7_BASELINE
    // The stand-in request alone (V23, nothing patched): every case must start,
    // which shows the battles themselves are valid before V24 exists.
    (void)p;
    if (!battle_request_decode(bytes, n, &d)) {
        if (getenv("E7_DEBUG")) printf("  e7 baseline: decode refused\n");
        return false;
    }
    const int err = battle_init(b, &d, seed);
    if (err != BI_OK) {
        if (getenv("E7_DEBUG")) printf("  e7 baseline: %s\n", battle_init_error_name(err));
        return false;
    }
    battle_begin(b, log);
    return true;
#endif
    bytes[0] = p->version;
    const BattleEffect stand_in = fx(BEFF_STAT, BWHO_TARGET, 0, BSTAT_ACC, -1, 0);
    const uint8_t first[BATTLE_EFFECT_BYTES] = {stand_in.kind, stand_in.who, stand_in.chance, stand_in.arg0,
                                                (uint8_t)stand_in.arg1, stand_in.arg2, stand_in.flags, 0};
    for (uint8_t kind = 1; kind <= 4; ++kind) {
        uint8_t head[BATTLE_MOVE_EFFECTS_HEADER] = {0, 0, 0, 0};  // byte 0, the effect count, is not compared
        msg_put16(head + 2, (uint16_t)(E7_SRC + kind));
        const E7Eff eff = p->bad_eff[kind] ? p->eff[kind] : e7_limit_bytes(kind);
        for (uint32_t i = 0; i + sizeof head + BATTLE_EFFECT_BYTES <= n; ++i) {
            const unsigned count = bytes[i];
            if (!count || count > BATTLE_MAX_EFFECTS || memcmp(bytes + i + 1, head + 1, sizeof head - 1)) continue;
            for (unsigned k = 0; k < count && i + sizeof head + (k + 1) * BATTLE_EFFECT_BYTES <= n; ++k) {
                uint8_t *d = bytes + i + sizeof head + k * BATTLE_EFFECT_BYTES;
                if (memcmp(d, first, sizeof first)) continue;
                bytes[i + 1] |= p->extra_flags[kind];
                memcpy(d, eff.b, BATTLE_EFFECT_BYTES);
                ++e7_moves_patched;
                break;
            }
        }
    }
    static const uint16_t items[] = {E7_BAND, E7_SPECS, E7_SCARF, E7_VEST};
    const uint8_t heal[8] = {BITEM_HP, BITIME_END_TURN, BIHP_HEAL, 16, 0, 0, 0, 0};
    for (unsigned k = 0; k < 4; ++k) {
        uint8_t head[BATTLE_ITEM_HEADER_BYTES] = {BICLASS_RECORDS, 2, 0, 0};
        msg_put16(head + 2, items[k]);
        E7Rec rec[2];
        e7_item_bytes(items[k], rec);
        if (p->bad_rec && p->bad_item == items[k]) rec[0] = p->rec[0], rec[1] = p->rec[1];
        for (uint32_t i = 0; i + sizeof head + 2 * BATTLE_ITEM_RECORD_BYTES <= n; ++i) {
            if (memcmp(bytes + i, head, sizeof head) || memcmp(bytes + i + sizeof head, heal, sizeof heal) ||
                memcmp(bytes + i + sizeof head + 8, heal, sizeof heal))
                continue;
            memcpy(bytes + i + sizeof head, rec[0].b, BATTLE_ITEM_RECORD_BYTES);
            memcpy(bytes + i + sizeof head + 8, rec[1].b, BATTLE_ITEM_RECORD_BYTES);
            ++e7_items_patched;
        }
    }
    if (!battle_request_decode(bytes, n, &d) || battle_init(b, &d, seed) != BI_OK) return false;
    battle_begin(b, log);
    return true;
}
static bool e7_start(V20Run *run, const BattleRequest *r) {
    const E7Patch p = e7_patch();
    ++e7_cases;
    run->started = e7_try(&run->b, &run->log, r, &p, 7);
    if (!run->started) {
        E7_CHECK("the request starts", false);
        if (getenv("E7_DEBUG")) printf("  e7 case %u did not start\n", e7_cases);
        return false;
    }
    ++e7_started;
    return true;
}
// A refusal: holds when the GC does not start the battle.
static void e7_refuse(const char *name, const BattleRequest *r, const E7Patch *p) {
    static V20Run run;
    const unsigned before = e7_moves_patched + e7_items_patched;
    ++e7_refusals;
    const bool started = e7_try(&run.b, &run.log, r, p, 7);
    // A refusal proves something only if its bytes were written.
    if (!started && e7_moves_patched + e7_items_patched > before) ++e7_refusals_held;
    else printf("  e7 REFUSAL NOT HELD %s%s\n", name, started ? "" : " (nothing patched)");
}

// -------------------------------------------------------------- the battles

// Single: the player (ids 150..153) and the opponent (ids 160..161).
//   player:   slot 0 a physical 40 hit (Scratch), slot 1 the wait move (a status
//             move, Celebrate), slot 2 a special 40 hit (Ember), slot 3 `p3` or empty
//   opponent: slot 0 `foe` (a limit move or a hit), slot 1 the wait move
static void e7_single(BattleRequest *r, uint16_t pspeed, BattleItem pitem, uint16_t ospeed, BattleItem oitem,
                      BattleMove foe) {
    make_consumable(r, BATTLE_FORMAT_SINGLE);
    r->version = BATTLE_REQUEST_VERSION_HIT_STAT_ITEMS;
    v19_mon(&r->player[0], 600, 600, pspeed, pitem, ref_move(40, R_NORMAL, BCAT_PHYSICAL));
    set_move(&r->player[0], 2, 152, ref_move(40, R_FIRE, BCAT_SPECIAL), 30);
    v19_mon(&r->opponent[0], 999, 999, ospeed, oitem, foe);
    r->player[0].record.moves[1] = 151;
}
static void e7_slot3(BattleRequest *r, BattleMove m, uint8_t pp) { set_move(&r->player[0], 3, 153, m, pp); }
static void e7_empty(BattleEntry *e, unsigned slot) {
    e->mon.moves[slot] = (BattleMove){.unsupported = UNSUP_EMPTY};
    e->record.moves[slot] = 0;
    e->record.pp[slot] = e->record.max_pp[slot] = 0;
}

static const Position E7_P = {0, 0}, E7_O = {1, 0};
static Action e7_use(uint8_t side, uint8_t slot) { return slot_move(side, 0, 0, slot); }
static Action e7_struggle(uint8_t side) { return (Action){.kind = ACT_STRUGGLE, .user = {side, 0}}; }
static Action e7_switch(uint8_t side, uint8_t reserve) {
    return (Action){.kind = ACT_SWITCH, .user = {side, 0}, .reserve = reserve};
}
static void e7_turn(V20Run *run, Action p, Action o) {
    run->log.count = 0;
    battle_run_turn(&run->b, (Action[]){p, o}, 2, &run->log);
}
// Selectable slots of a position (bit i = slot i), as the UI, the AI and the command check see them.
static uint8_t e7_sel(const Battle *b, Position p) {
    uint8_t mask = 0;
    for (unsigned s = 0; s < 4; ++s)
        if (battle_command_targets(b, p, s)) mask |= (uint8_t)(1u << s);
    return mask;
}
// The move a position ran this turn (EV_MOVE_USED), 0 if none.
static uint16_t e7_ran(const EventLog *log, Position p) {
    for (unsigned i = 0; i < log->count; ++i)
        if (log->events[i].kind == EV_MOVE_USED && log->events[i].user.side == p.side &&
            log->events[i].user.slot == p.slot)
            return log->events[i].move_id;
    return 0;
}
static uint8_t e7_pp(Battle *b, Position p, unsigned slot) { return battle_at(b, p)->pp[slot]; }
// B1d-b: the events of the V24 limits exist now; how many of `kind` the last turn logged.
static unsigned e7_events(const EventLog *log, EventKind kind) {
    unsigned n = 0;
    for (unsigned i = 0; i < log->count; ++i) n += log->events[i].kind == kind;
    return n;
}
// Selection is consistent: the AI's choice is a valid command, and a position
// always has something to do (a move, Struggle, or a forced action). B1d-b: in
// a Triple a Pokemon with no foe in its range also has Shift (the core's rule
// before V24 too: a far side position shifts to the center).
static void e7_invariants(Battle *b, const char *name) {
    for (uint8_t side = 0; side < 2; ++side) {
        Position act[BATTLE_MAX_PER_SIDE];
        const unsigned n = battle_collect_actors(b, side, act);
        for (unsigned i = 0; i < n; ++i) {
            Action forced, ai;
            if (battle_forced_action(b, act[i], &forced)) continue;
            E7_CHECK(name, e7_sel(b, act[i]) || battle_can_struggle(b, act[i]) || battle_can_shift(b, act[i]));
            battle_choose_at(b, act[i], &ai);
            E7_CHECK(name, battle_validate_action(b, &ai));
        }
    }
}

#define E7_STRUGGLE_ONLY(b, p) (e7_sel(b, p) == 0 && battle_can_struggle(b, p))

static int test_v24_e7(void) {
    static BattleRequest r;
    static V20Run run;
    const BattleItem none = {0};

    // ================================================================ Choice items
    // 1. The first move locks the holder (E7REF choice-lock): Band, Specs, Scarf; the
    //    other slots cannot be selected, a command for them is refused, the AI keeps to it.
    static const uint16_t choice[] = {E7_BAND, E7_SPECS, E7_SCARF};
    for (unsigned k = 0; k < 3; ++k) {
        e7_single(&r, 100, e7_item(choice[k]), 30, none, wait_move());
        if (e7_start(&run, &r)) {
            e7_turn(&run, e7_use(0, 0), e7_use(1, 1));
            E7_CHECK("choice: locked on slot 0", e7_sel(&run.b, E7_P) == 0x1);
            E7_CHECK("choice: slot 2 refused", !battle_validate_action(&run.b, &(Action){.kind = ACT_MOVE, .user = E7_P,
                                                                               .move_slot = 2, .target = {E7_O}}));
            E7_CHECK("choice: the foe is free", e7_sel(&run.b, E7_O) == 0x3);
            e7_invariants(&run.b, "choice: invariants");
            e7_turn(&run, e7_use(0, 0), e7_use(1, 1));
            E7_CHECK("choice: the locked move runs", e7_ran(&run.log, E7_P) == 150);
        }
    }
    // 2. A move with no effect still locks (choice-lock, outcome 2).
    e7_single(&r, 100, e7_item(E7_BAND), 30, none, wait_move());
    r.opponent[0].mon.types[0] = r.opponent[0].mon.types[1] = R_GHOST;
    r.type_chart[R_NORMAL * r.type_count + R_GHOST] = 0;
    if (e7_start(&run, &r)) {
        e7_turn(&run, e7_use(0, 0), e7_use(1, 1));
        E7_CHECK("choice: no effect still locks", e7_sel(&run.b, E7_P) == 0x1);
    }
    // 3. A turn lost before the move (flinch) sets no lock (choice-no-lock 0).
    BattleMove fake_out = ref_move(40, R_NORMAL, BCAT_PHYSICAL);
    push(&fake_out, fx(BEFF_FLINCH, BWHO_TARGET, 0, 0, 0, 0));
    e7_single(&r, 30, e7_item(E7_SCARF), 999, none, fake_out);
    if (e7_start(&run, &r)) {
        e7_turn(&run, e7_use(0, 0), e7_use(1, 0));
        E7_CHECK("choice: flinched, no lock", !e7_ran(&run.log, E7_P) && e7_sel(&run.b, E7_P) == 0x7);
    }
    // 4. Switching out and back clears the lock (choice-switch 0).
    e7_single(&r, 100, e7_item(E7_BAND), 30, none, wait_move());
    add_reserve(&r, 0);
    if (e7_start(&run, &r)) {
        e7_turn(&run, e7_use(0, 0), e7_use(1, 1));
        e7_turn(&run, e7_switch(0, 1), e7_use(1, 1));
        e7_turn(&run, e7_switch(0, 0), e7_use(1, 1));
        E7_CHECK("choice: cleared by switching", e7_sel(&run.b, E7_P) == 0x7);
    }
    // 5. The locked move out of PP: Struggle; the lock stays (choice-pp0).
    e7_single(&r, 100, e7_item(E7_BAND), 30, none, wait_move());
    r.player[0].record.pp[0] = 1;
    if (e7_start(&run, &r)) {
        e7_turn(&run, e7_use(0, 0), e7_use(1, 1));
        E7_CHECK("choice pp0: Struggle", E7_STRUGGLE_ONLY(&run.b, E7_P));
        e7_turn(&run, e7_struggle(0), e7_use(1, 1));
        E7_CHECK("choice pp0: still Struggle", E7_STRUGGLE_ONLY(&run.b, E7_P));
        e7_invariants(&run.b, "choice pp0: invariants");
    }
    // 6. The modifiers, apart from the lock (choice-mod, vest-mod): Band x1.5 physical only,
    //    Specs x1.5 special only, the Vest x1.5 Sp. Def only. Each is compared with the same
    //    battle where an ability record gives the same factor (V23, starts today).
    //    B1d-b: the foe uses a damaging move (slot 0) after the player in the Vest case, as in
    //    the reference (vest-mod): the Vest holder cannot select the wait move, and a refused
    //    command would leave one draw of the turn order out and change the damage roll.
    static const struct { uint16_t item; uint8_t stage_kind, category; bool defender; } mods[] = {
        {E7_BAND, BABIL_ATTACK_MULT, BCAT_PHYSICAL, false},
        {E7_SPECS, BABIL_ATTACK_MULT, BCAT_SPECIAL, false},
        {E7_VEST, BABIL_DEFENSE_MULT, BCAT_SPECIAL, true},
    };
    for (unsigned k = 0; k < 3; ++k)
        for (unsigned slot = 0; slot < 3; slot += 2) {
            uint16_t with_item = 0, with_ability = 0, plain = 0;
            for (unsigned v = 0; v < 3; ++v) {
                e7_single(&r, 100, none, 30, none, mods[k].defender ? ref_move(40, R_NORMAL, BCAT_PHYSICAL) : wait_move());
                r.rules |= RULE_NO_CRITICAL_HITS | RULE_FIXED_SEED;
                BattleEntry *holder = mods[k].defender ? &r.opponent[0] : &r.player[0];
                const BattleAbilityHook h = hk(mods[k].stage_kind, mods[k].category, 0, 0, 0, 0, 150, 0);
                if (v == 1) give(holder, hooks(900, 1, &h));
                if (v == 2) hold(holder, e7_item(mods[k].item));
                static V20Run m;
                if (v == 2 ? !e7_start(&m, &r) : !v20_start(&m, &r, 7)) continue;
                e7_turn(&m, e7_use(0, (uint8_t)slot), e7_use(1, mods[k].defender ? 0 : 1));
                const BattleEvent *d = v20_nth(&m.log, EV_DAMAGE, 1, 0);
                const uint16_t dmg = d ? d->amount : 0;
                if (v == 0) plain = dmg;
                else if (v == 1) with_ability = dmg;
                else with_item = dmg;
            }
            const bool own = (slot == 0) == (mods[k].category == BCAT_PHYSICAL);
            E7_CHECK("modifier: same as the ability's factor", plain && with_item &&
                     with_item == (own ? with_ability : plain));
        }
    // 7. Choice Scarf in the turn order (scarf-order, scarf-stage): x150/100 floored after the
    //    stages, before paralysis.
    static const struct { uint16_t spe, foe; bool para; int8_t stage; bool first; } order[] = {
        {100, 149, false, 0, true}, {100, 151, false, 0, false}, {101, 150, false, 0, true}, {101, 152, false, 0, false},
        {100, 74, true, 0, true},   {100, 76, true, 0, false},   {101, 74, true, 0, true},   {101, 76, true, 0, false},
        {100, 224, false, 1, true}, {100, 226, false, 1, false},
    };
    for (unsigned k = 0; k < sizeof order / sizeof *order; ++k) {
        e7_single(&r, order[k].spe, e7_item(E7_SCARF), order[k].foe, none, ref_move(40, R_NORMAL, BCAT_PHYSICAL));
        if (order[k].para) r.player[0].record.status = BATTLE_CONDITION(BST_PARALYSIS, 0);
        if (e7_start(&run, &r)) {
            at_pos(&run.b, 0, 0)->stat_stages[BSTAT_SPE] = order[k].stage;
            for (unsigned t = 0; t < 8; ++t) {  // a paralysed holder may lose its turn: look for one that ran
                e7_turn(&run, e7_use(0, 0), e7_use(1, 0));
                const BattleEvent *p = NULL, *o = NULL;
                for (unsigned i = 0; i < run.log.count; ++i) {
                    const BattleEvent *e = &run.log.events[i];
                    if (e->kind != EV_MOVE_USED) continue;
                    if (e->user.side == 0 && !p) p = e;
                    if (e->user.side == 1 && !o) o = e;
                }
                if (!p || !o) continue;
                E7_CHECK("scarf: turn order", (p < o) == order[k].first);
                break;
            }
        }
    }

    // ================================================================ Assault Vest
    // 8. Status moves cannot be selected; with only status moves, Struggle (vest-select).
    e7_single(&r, 100, e7_item(E7_VEST), 30, none, wait_move());
    if (e7_start(&run, &r)) {
        E7_CHECK("vest: status slot out", e7_sel(&run.b, E7_P) == 0x5);
        e7_invariants(&run.b, "vest: invariants");
    }
    e7_single(&r, 100, e7_item(E7_VEST), 30, none, wait_move());
    set_move(&r.player[0], 0, 150, wait_move(), 40);
    e7_empty(&r.player[0], 2);
    if (e7_start(&run, &r)) {
        E7_CHECK("vest: only status, Struggle", E7_STRUGGLE_ONLY(&run.b, E7_P));
        e7_turn(&run, e7_struggle(0), e7_use(1, 1));
        E7_CHECK("vest: Struggle ran", e7_ran(&run.log, E7_P) != 0);
    }

    // ================================================================ Taunt
    // 9. Before the target acts: its chosen status move fails without PP; 2 more turns
    //    without status moves, free on the 4th (taunt-before).
    e7_single(&r, 30, none, 100, none, e7_limit_move(E7_LIMIT_TAUNT));
    if (e7_start(&run, &r)) {
        e7_turn(&run, e7_use(0, 1), e7_use(1, 0));
        E7_CHECK("taunt before: the status move failed", !e7_ran(&run.log, E7_P) && e7_pp(&run.b, E7_P, 1) == 40);
        static const uint8_t sel[] = {0x5, 0x5, 0x7};
        for (unsigned t = 0; t < 3; ++t) {
            E7_CHECK("taunt before: selection", e7_sel(&run.b, E7_P) == sel[t]);
            if (t < 2) e7_turn(&run, e7_use(0, 0), e7_use(1, 1));
        }
        e7_invariants(&run.b, "taunt: invariants");
    }
    // 10. After the target acted: 3 turns without status moves (taunt-after).
    e7_single(&r, 100, none, 30, none, e7_limit_move(E7_LIMIT_TAUNT));
    if (e7_start(&run, &r)) {
        e7_turn(&run, e7_use(0, 0), e7_use(1, 0));
        static const uint8_t sel[] = {0x5, 0x5, 0x5, 0x7};
        for (unsigned t = 0; t < 4; ++t) {
            E7_CHECK("taunt after: selection", e7_sel(&run.b, E7_P) == sel[t]);
            if (t < 3) e7_turn(&run, e7_use(0, 0), e7_use(1, 1));
        }
    }
    // 11. A second Taunt fails and does not refresh (taunt-again).
    e7_single(&r, 100, none, 30, none, e7_limit_move(E7_LIMIT_TAUNT));
    if (e7_start(&run, &r)) {
        e7_turn(&run, e7_use(0, 0), e7_use(1, 0));
        e7_turn(&run, e7_use(0, 0), e7_use(1, 0));
        e7_turn(&run, e7_use(0, 0), e7_use(1, 1));
        e7_turn(&run, e7_use(0, 0), e7_use(1, 1));
        E7_CHECK("taunt again: no refresh", e7_sel(&run.b, E7_P) == 0x7);
    }
    // 12. The timer runs while the target sleeps (taunt-sleep).
    e7_single(&r, 30, none, 100, none, e7_limit_move(E7_LIMIT_TAUNT));
    r.player[0].record.status = BATTLE_CONDITION(BST_SLEEP, 3);
    if (e7_start(&run, &r)) {
        for (unsigned t = 0; t < 3; ++t) e7_turn(&run, e7_use(0, 0), e7_use(1, t ? 1 : 0));
        E7_CHECK("taunt sleep: ended", e7_sel(&run.b, E7_P) == 0x7);
    }

    // ================================================================ Encore
    // 13. Before the target acts: the chosen move is replaced (the encored slot pays),
    //     3 forced turns in all (encore-before).
    e7_single(&r, 30, none, 100, none, e7_limit_move(E7_LIMIT_ENCORE));
    if (e7_start(&run, &r)) {
        e7_turn(&run, e7_use(0, 1), e7_use(1, 1));
        e7_turn(&run, e7_use(0, 0), e7_use(1, 0));
        E7_CHECK("encore before: replaced", e7_ran(&run.log, E7_P) == 151 && e7_pp(&run.b, E7_P, 0) == 40 &&
                 e7_pp(&run.b, E7_P, 1) == 38);
        static const uint8_t sel[] = {0x2, 0x2, 0x7};
        for (unsigned t = 0; t < 3; ++t) {
            E7_CHECK("encore before: selection", e7_sel(&run.b, E7_P) == sel[t]);
            if (t < 2) e7_turn(&run, e7_use(0, 1), e7_use(1, 1));
        }
        e7_invariants(&run.b, "encore: invariants");
    }
    // 14. After the target acted: 3 more forced turns (encore-after).
    e7_single(&r, 100, none, 30, none, e7_limit_move(E7_LIMIT_ENCORE));
    if (e7_start(&run, &r)) {
        e7_turn(&run, e7_use(0, 1), e7_use(1, 0));
        static const uint8_t sel[] = {0x2, 0x2, 0x2, 0x7};
        for (unsigned t = 0; t < 4; ++t) {
            E7_CHECK("encore after: selection", e7_sel(&run.b, E7_P) == sel[t]);
            if (t < 3) e7_turn(&run, e7_use(0, 1), e7_use(1, 1));
        }
    }
    // 15. Encore and PP (encore-pp, encore-pp-out): ends at the end of the turn its move
    //     reaches 0 PP; fails on a last move with 0 PP; fails with no last move.
    e7_single(&r, 100, none, 30, none, e7_limit_move(E7_LIMIT_ENCORE));
    r.player[0].record.pp[0] = 2;
    if (e7_start(&run, &r)) {
        e7_turn(&run, e7_use(0, 0), e7_use(1, 0));
        E7_CHECK("encore pp: encored", e7_sel(&run.b, E7_P) == 0x1);
        e7_turn(&run, e7_use(0, 0), e7_use(1, 1));
        E7_CHECK("encore pp: ended at 0 PP", e7_pp(&run.b, E7_P, 0) == 0 && e7_sel(&run.b, E7_P) == 0x6);
    }
    e7_single(&r, 100, none, 30, none, e7_limit_move(E7_LIMIT_ENCORE));
    r.player[0].record.pp[0] = 1;
    if (e7_start(&run, &r)) {
        e7_turn(&run, e7_use(0, 0), e7_use(1, 0));
        E7_CHECK("encore pp: fails on 0 PP", e7_sel(&run.b, E7_P) == 0x6);
        // B1d-b: it fails (no limit starts and none ends), not a limit that ends at once.
        E7_CHECK("encore pp: no start on 0 PP", !e7_events(&run.log, EV_LIMIT_START) && !e7_events(&run.log, EV_LIMIT_END) &&
                 e7_events(&run.log, EV_FAIL) == 1);
    }
    e7_single(&r, 30, none, 100, none, e7_limit_move(E7_LIMIT_ENCORE));
    if (e7_start(&run, &r)) {
        e7_turn(&run, e7_use(0, 0), e7_use(1, 0));
        E7_CHECK("encore: fails with no last move", e7_sel(&run.b, E7_P) == 0x7);
    }
    // 16. A move with BMF_NO_ENCORE (Encore itself) cannot be encored.
    e7_single(&r, 100, none, 30, none, e7_limit_move(E7_LIMIT_ENCORE));
    e7_slot3(&r, e7_limit_move(E7_LIMIT_ENCORE), 5);
    if (e7_start(&run, &r)) {
        e7_turn(&run, e7_use(0, 3), e7_use(1, 0));
        E7_CHECK("encore: not on Encore", e7_sel(&run.b, E7_P) == 0xf);
    }
    // 17. The last move is the last one that ran: a flinched turn keeps the earlier one
    //     (encore-lost-turn 0).
    BattleMove flinch = ref_move(10, R_NORMAL, BCAT_PHYSICAL);
    push(&flinch, fx(BEFF_FLINCH, BWHO_TARGET, 0, 0, 0, 0));
    e7_single(&r, 30, none, 100, none, flinch);
    set_move(&r.opponent[0], 2, 162, e7_limit_move(E7_LIMIT_ENCORE), 5);
    if (e7_start(&run, &r)) {
        e7_turn(&run, e7_use(0, 1), e7_use(1, 1));
        e7_turn(&run, e7_use(0, 0), e7_use(1, 0));
        e7_turn(&run, e7_use(0, 0), e7_use(1, 2));
        E7_CHECK("encore after a flinch: the earlier move", e7_ran(&run.log, E7_P) == 151 &&
                 e7_pp(&run.b, E7_P, 0) == 40 && e7_sel(&run.b, E7_P) == 0x2);
    }

    // ================================================================ Disable
    // 18. Before the target acts: the chosen move fails without PP; 4 on the timer
    //     (disable-before): blocked turns 2..5, free on turn 6.
    e7_single(&r, 30, none, 100, none, e7_limit_move(E7_LIMIT_DISABLE));
    if (e7_start(&run, &r)) {
        e7_turn(&run, e7_use(0, 0), e7_use(1, 1));
        e7_turn(&run, e7_use(0, 0), e7_use(1, 0));
        E7_CHECK("disable before: failed, no PP", !e7_ran(&run.log, E7_P) && e7_pp(&run.b, E7_P, 0) == 39);
        static const uint8_t sel[] = {0x6, 0x6, 0x6, 0x7};
        for (unsigned t = 0; t < 4; ++t) {
            E7_CHECK("disable before: selection", e7_sel(&run.b, E7_P) == sel[t]);
            if (t < 3) e7_turn(&run, e7_use(0, 1), e7_use(1, 1));
        }
        e7_invariants(&run.b, "disable: invariants");
    }
    // 19. After the target acted: 3 blocked turns (disable-after).
    e7_single(&r, 100, none, 30, none, e7_limit_move(E7_LIMIT_DISABLE));
    if (e7_start(&run, &r)) {
        e7_turn(&run, e7_use(0, 0), e7_use(1, 0));
        static const uint8_t sel[] = {0x6, 0x6, 0x6, 0x7};
        for (unsigned t = 0; t < 4; ++t) {
            E7_CHECK("disable after: selection", e7_sel(&run.b, E7_P) == sel[t]);
            if (t < 3) e7_turn(&run, e7_use(0, 1), e7_use(1, 1));
        }
    }
    // 20. Disable fails: no last move, last move at 0 PP, a move already disabled (disable-fail).
    for (unsigned k = 0; k < 3; ++k) {
        e7_single(&r, k == 0 ? 30 : 100, none, k == 0 ? 100 : 30, none, e7_limit_move(E7_LIMIT_DISABLE));
        if (k == 1) r.player[0].record.pp[0] = 1;
        if (e7_start(&run, &r)) {
            e7_turn(&run, e7_use(0, 0), e7_use(1, 0));
            if (k == 2) e7_turn(&run, e7_use(0, 1), e7_use(1, 0));
            static const uint8_t want[] = {0x7, 0x6, 0x6};
            E7_CHECK("disable fails", e7_sel(&run.b, E7_P) == want[k]);
            // B1d-b: the failing Disable starts nothing (k = 1: its last move has no PP).
            E7_CHECK("disable fails: no start", !e7_events(&run.log, EV_LIMIT_START) && e7_events(&run.log, EV_FAIL) == 1);
        }
    }

    // ================================================================ Torment
    // 21. No end until a switch (the move sets no timer in the target build);
    //     the last move that ran cannot be selected (torment-timer, n = 1..6).
    e7_single(&r, 100, none, 30, none, e7_limit_move(E7_LIMIT_TORMENT));
    if (e7_start(&run, &r)) {
        e7_turn(&run, e7_use(0, 0), e7_use(1, 0));
        E7_CHECK("torment: after slot 0", e7_sel(&run.b, E7_P) == 0x6);
        e7_turn(&run, e7_use(0, 1), e7_use(1, 1));
        E7_CHECK("torment: after slot 1", e7_sel(&run.b, E7_P) == 0x5);
        e7_turn(&run, e7_use(0, 0), e7_use(1, 1));
        E7_CHECK("torment: still on after 3 turns", e7_sel(&run.b, E7_P) == 0x6);
        e7_turn(&run, e7_use(0, 1), e7_use(1, 1));
        e7_turn(&run, e7_use(0, 0), e7_use(1, 1));
        e7_turn(&run, e7_use(0, 1), e7_use(1, 1));
        E7_CHECK("torment: still on after 6 turns", e7_sel(&run.b, E7_P) == 0x5);
        e7_invariants(&run.b, "torment: invariants");
    }
    // 22. Set mid-turn, the chosen repeat still runs (torment-midturn).
    e7_single(&r, 30, none, 100, none, e7_limit_move(E7_LIMIT_TORMENT));
    if (e7_start(&run, &r)) {
        e7_turn(&run, e7_use(0, 0), e7_use(1, 1));
        e7_turn(&run, e7_use(0, 0), e7_use(1, 0));
        E7_CHECK("torment mid-turn: the repeat ran", e7_ran(&run.log, E7_P) == 150 && e7_pp(&run.b, E7_P, 0) == 38);
    }
    // 23. One move: Struggle, then the move again (torment-single-move).
    e7_single(&r, 100, none, 30, none, e7_limit_move(E7_LIMIT_TORMENT));
    for (unsigned s = 1; s < 3; ++s) e7_empty(&r.player[0], s);
    if (e7_start(&run, &r)) {
        e7_turn(&run, e7_use(0, 0), e7_use(1, 0));
        E7_CHECK("torment one move: Struggle", E7_STRUGGLE_ONLY(&run.b, E7_P));
        e7_turn(&run, e7_struggle(0), e7_use(1, 1));
        E7_CHECK("torment one move: the move again", e7_sel(&run.b, E7_P) == 0x1);
    }

    // ================================================================ Combinations
    // 24. Choice + Taunt / Disable / Torment on the locked move (choice+taunt, +disable, +torment).
    for (unsigned k = 0; k < 3; ++k) {
        static const uint8_t kinds[] = {E7_LIMIT_TAUNT, E7_LIMIT_DISABLE, E7_LIMIT_TORMENT};
        e7_single(&r, 100, e7_item(E7_SCARF), 30, none, e7_limit_move(kinds[k]));
        if (e7_start(&run, &r)) {
            const uint8_t locked = k == 0 ? 1 : 0;  // Taunt: locked on the status move
            e7_turn(&run, e7_use(0, locked), e7_use(1, 0));
            E7_CHECK("choice + limit: Struggle", E7_STRUGGLE_ONLY(&run.b, E7_P));
            e7_invariants(&run.b, "choice + limit: invariants");
            e7_turn(&run, e7_struggle(0), e7_use(1, 1));
            if (k == 2) E7_CHECK("choice + torment: the locked move again", e7_sel(&run.b, E7_P) == 0x1);
            else E7_CHECK("choice + taunt/disable: Struggle", E7_STRUGGLE_ONLY(&run.b, E7_P));
            if (k == 2) {
                e7_turn(&run, e7_use(0, 0), e7_use(1, 1));
                E7_CHECK("choice + torment: Struggle again (no end)", E7_STRUGGLE_ONLY(&run.b, E7_P));
            } else {
                e7_turn(&run, e7_struggle(0), e7_use(1, 1));
                e7_turn(&run, e7_struggle(0), e7_use(1, 1));
                E7_CHECK("choice + taunt/disable: the locked move after", e7_sel(&run.b, E7_P) == (1u << locked));
            }
        }
    }
    // 25. A status move chosen under a lock-to-be, taunted before it runs: no lock (choice-no-lock 3).
    e7_single(&r, 30, e7_item(E7_SCARF), 100, none, e7_limit_move(E7_LIMIT_TAUNT));
    if (e7_start(&run, &r)) {
        e7_turn(&run, e7_use(0, 1), e7_use(1, 0));
        E7_CHECK("choice + taunt mid-turn: no lock", e7_sel(&run.b, E7_P) == 0x5);
    }
    // 26. Choice + Encore (choice+encore): the same slot; Encore of Struggle fails.
    e7_single(&r, 100, e7_item(E7_BAND), 30, none, e7_limit_move(E7_LIMIT_ENCORE));
    if (e7_start(&run, &r)) {
        e7_turn(&run, e7_use(0, 0), e7_use(1, 0));
        E7_CHECK("choice + encore: slot 0", e7_sel(&run.b, E7_P) == 0x1);
    }
    e7_single(&r, 100, e7_item(E7_BAND), 30, none, e7_limit_move(E7_LIMIT_ENCORE));
    r.player[0].record.pp[0] = 1;
    if (e7_start(&run, &r)) {
        e7_turn(&run, e7_use(0, 0), e7_use(1, 1));
        e7_turn(&run, e7_struggle(0), e7_use(1, 0));
        E7_CHECK("choice + encore: Encore of Struggle fails", E7_STRUGGLE_ONLY(&run.b, E7_P));
    }
    // 27. Encore + Disable on the encored move: Struggle until Encore ends (encore+disable).
    e7_single(&r, 100, none, 30, none, e7_limit_move(E7_LIMIT_ENCORE));
    set_move(&r.opponent[0], 2, 162, e7_limit_move(E7_LIMIT_DISABLE), 5);
    if (e7_start(&run, &r)) {
        e7_turn(&run, e7_use(0, 0), e7_use(1, 0));
        e7_turn(&run, e7_use(0, 0), e7_use(1, 2));
        E7_CHECK("encore + disable: Struggle", E7_STRUGGLE_ONLY(&run.b, E7_P));
        e7_invariants(&run.b, "encore + disable: invariants");
        e7_turn(&run, e7_struggle(0), e7_use(1, 1));
        e7_turn(&run, e7_struggle(0), e7_use(1, 1));
        E7_CHECK("encore + disable: Encore over, Disable left", e7_sel(&run.b, E7_P) == 0x6);
    }
    // 28. Encore + Taunt on an encored status move (encore+taunt).
    e7_single(&r, 100, none, 30, none, e7_limit_move(E7_LIMIT_ENCORE));
    set_move(&r.opponent[0], 2, 162, e7_limit_move(E7_LIMIT_TAUNT), 5);
    if (e7_start(&run, &r)) {
        e7_turn(&run, e7_use(0, 1), e7_use(1, 0));
        e7_turn(&run, e7_use(0, 1), e7_use(1, 2));
        E7_CHECK("encore + taunt: Struggle", E7_STRUGGLE_ONLY(&run.b, E7_P));
        e7_turn(&run, e7_struggle(0), e7_use(1, 1));
        e7_turn(&run, e7_struggle(0), e7_use(1, 1));
        E7_CHECK("encore + taunt: Encore over, Taunt left", e7_sel(&run.b, E7_P) == 0x5);
    }
    // 29. Vest + Encore on a damaging move: replaced as usual (vest+encore 0).
    e7_single(&r, 30, e7_item(E7_VEST), 100, none, e7_limit_move(E7_LIMIT_ENCORE));
    if (e7_start(&run, &r)) {
        e7_turn(&run, e7_use(0, 0), e7_use(1, 1));
        e7_turn(&run, e7_use(0, 2), e7_use(1, 0));
        E7_CHECK("vest + encore: replaced", e7_ran(&run.log, E7_P) == 150 && e7_pp(&run.b, E7_P, 2) == 30 &&
                 e7_sel(&run.b, E7_P) == 0x1);
    }

    // ================================================================ Switching, recharge, charge
    // 30. Switching out and back clears Taunt, Encore, Disable, Torment (switch-clears);
    //     a forced switch (drag) clears Taunt (roar-clears).
    for (uint8_t kind = 1; kind <= 4; ++kind) {
        e7_single(&r, 100, none, 30, none, e7_limit_move(kind));
        add_reserve(&r, 0);
        if (e7_start(&run, &r)) {
            e7_turn(&run, e7_use(0, 0), e7_use(1, 0));
            e7_turn(&run, e7_switch(0, 1), e7_use(1, 1));
            e7_turn(&run, e7_switch(0, 0), e7_use(1, 1));
            E7_CHECK("switch clears the limit", e7_sel(&run.b, E7_P) == 0x7);
        }
    }
    BattleMove roar = status_move(BTARGET_SINGLE, 0);
    push(&roar, fx(BEFF_FORCE_OUT, BWHO_TARGET, 0, 0, 0, 0));
    e7_single(&r, 100, none, 30, none, e7_limit_move(E7_LIMIT_TAUNT));
    set_move(&r.opponent[0], 2, 162, roar, 5);
    add_reserve(&r, 0);
    if (e7_start(&run, &r)) {
        e7_turn(&run, e7_use(0, 0), e7_use(1, 0));
        e7_turn(&run, e7_use(0, 0), e7_use(1, 2));
        e7_turn(&run, e7_switch(0, 0), e7_use(1, 1));
        E7_CHECK("drag clears Taunt", e7_sel(&run.b, E7_P) == 0x7);
    }
    // 31. Choice with a recharge move and a charge move: the lock is the move (choice-recharge, -charge).
    BattleMove beam = ref_move(150, R_NORMAL, BCAT_SPECIAL);
    push(&beam, fx(BEFF_RECHARGE, BWHO_USER, 0, 0, 0, 0));
    BattleMove wind = ref_move(80, R_NORMAL, BCAT_SPECIAL);
    wind.effects[1] = wind.effects[0];
    wind.effects[0] = fx(BEFF_CHARGE, BWHO_USER, 0, BSEMI_NONE, 0, 0);
    wind.effect_count = 2;
    for (unsigned k = 0; k < 2; ++k) {
        e7_single(&r, 100, e7_item(E7_SPECS), 30, none, wait_move());
        set_move(&r.player[0], 0, 150, k ? wind : beam, 5);
        if (e7_start(&run, &r)) {
            e7_turn(&run, e7_use(0, 0), e7_use(1, 1));
            Action forced;
            E7_CHECK("choice + recharge/charge: forced turn", battle_forced_action(&run.b, E7_P, &forced));
            e7_turn(&run, forced, e7_use(1, 1));
            E7_CHECK("choice + recharge/charge: locked, one PP", e7_sel(&run.b, E7_P) == 0x1 &&
                     e7_pp(&run.b, E7_P, 0) == 4);
        }
    }

    // ================================================================ Double
    // 32. Taunt limits its target only; a Choice lock is the holder's only (taunt-double, choice-double).
    make_consumable(&r, BATTLE_FORMAT_DOUBLE);
    r.version = BATTLE_REQUEST_VERSION_HIT_STAT_ITEMS;
    v19_mon(&r.player[0], 600, 600, 100, e7_item(E7_SCARF), ref_move(40, R_NORMAL, BCAT_PHYSICAL));
    v19_mon(&r.player[1], 600, 600, 90, none, ref_move(40, R_NORMAL, BCAT_PHYSICAL));
    v19_mon(&r.opponent[0], 999, 999, 30, none, e7_limit_move(E7_LIMIT_TAUNT));
    v19_mon(&r.opponent[1], 999, 999, 20, none, wait_move());
    if (e7_start(&run, &r)) {
        const Action a[] = {move(0, 0, 0), slot_move(0, 1, 0, 0), move(1, 0, 0), v19_wait(1, 1)};
        battle_run_turn(&run.b, a, 4, &run.log);
        E7_CHECK("double: lock and Taunt on the left only", e7_sel(&run.b, (Position){0, 0}) == 0x1 &&
                 e7_sel(&run.b, (Position){0, 1}) == 0x3);
        e7_invariants(&run.b, "double: invariants");
    }

    // ================================================================ Random battles
    // 33. Every format but Rotation, every E7 element at once, AI on both sides: the
    //     selection invariants hold every turn, and no battle stalls.
    static const uint8_t formats[] = {BATTLE_FORMAT_SINGLE, BATTLE_FORMAT_DOUBLE, BATTLE_FORMAT_TRIPLE};
    for (unsigned f = 0; f < 3; ++f)
        for (uint32_t seed = 1; seed <= 20; ++seed) {
            make_consumable(&r, formats[f]);
            r.version = BATTLE_REQUEST_VERSION_HIT_STAT_ITEMS;
            static const uint16_t held[] = {E7_BAND, E7_SPECS, E7_SCARF, E7_VEST, 0, 0};
            const unsigned per = battle_formation_size(formats[f]);
            for (unsigned side = 0; side < 2; ++side)
                for (unsigned i = 0; i < per; ++i) {
                    BattleEntry *e = side ? &r.opponent[i] : &r.player[i];
                    const uint16_t item = held[(seed + side * 3 + i) % 6];
                    v19_mon(e, 300, 300, (uint16_t)(20 + (seed * 7 + i * 13 + side * 5) % 80),
                            item ? e7_item(item) : none, ref_move(40, R_NORMAL, BCAT_PHYSICAL));
                    set_move(e, 2, 152, e7_limit_move((uint8_t)(1 + (seed + i + side) % 4)), 8);
                    set_move(e, 3, 153, ref_move(30, R_FIRE, BCAT_SPECIAL), 8);
                }
            ++e7_cases;
            const E7Patch p = e7_patch();
            if (!e7_try(&run.b, &run.log, &r, &p, seed)) {
                E7_CHECK("random: the request starts", false);
                continue;
            }
            ++e7_started;
            for (unsigned t = 0; t < 60 && run.b.outcome == OUTCOME_NONE; ++t) {
                e7_invariants(&run.b, "random: invariants");
                Action actions[BC_MAX_ACTIONS];
                unsigned n = 0;
                for (uint8_t side = 0; side < 2; ++side) {
                    Position act[BATTLE_MAX_PER_SIDE];
                    const unsigned c = battle_collect_actors(&run.b, side, act);
                    for (unsigned i = 0; i < c; ++i) {
                        if (!battle_forced_action(&run.b, act[i], &actions[n])) battle_choose_at(&run.b, act[i], &actions[n]);
                        ++n;
                    }
                }
                run.log.count = 0;
                battle_run_turn(&run.b, actions, n, &run.log);
                Position pending;
                while (run.b.outcome == OUTCOME_NONE && battle_pending_replacement(&run.b, &pending)) {
                    const uint8_t mask = battle_replacement_mask(&run.b, pending);
                    uint8_t pick = 0;
                    while (pick < 8 && !(mask & (1u << pick))) ++pick;
                    if (pick == 8 || !battle_replace(&run.b, pending, pick, &run.log)) break;
                }
            }
            E7_CHECK("random: no unsupported end", run.b.outcome != OUTCOME_UNSUPPORTED);
        }

    // ================================================================ Refusals
    // These hold today (no V24) and must hold after B1d-b.
    E7Patch p;
    // R1. E7 bytes under V23: refused (a V23 decoder never reads them).
    e7_single(&r, 100, e7_item(E7_BAND), 30, none, e7_limit_move(E7_LIMIT_TAUNT));
    p = e7_patch(), p.version = 23;
    e7_refuse("V23 with BEFF_LIMIT and BITEM_MOVE_LIMIT", &r, &p);
    // R2. Unknown limit kind, a timer other than the measured one, a wrong unacted change,
    //     a non-target `who`, a chance, flags.
    static const E7Eff bad_eff[] = {
        {{E7_BEFF_LIMIT, BWHO_TARGET, 0, 5, 0, 4, 0, 0}},           // kind 5
        {{E7_BEFF_LIMIT, BWHO_TARGET, 0, 0, 0, 4, 0, 0}},           // kind 0
        {{E7_BEFF_LIMIT, BWHO_TARGET, 0, E7_LIMIT_TAUNT, 0xff, 5, 0, 0}},   // Taunt 5 turns
        {{E7_BEFF_LIMIT, BWHO_TARGET, 0, E7_LIMIT_TAUNT, 0, 4, 0, 0}},      // Taunt without the unacted -1
        {{E7_BEFF_LIMIT, BWHO_TARGET, 0, E7_LIMIT_TORMENT, 0xff, 0, 0, 0}}, // Torment with -1
        {{E7_BEFF_LIMIT, BWHO_TARGET, 0, E7_LIMIT_TORMENT, 0, 3, 0, 0}},    // Torment with 3 turns (not this build)
        {{E7_BEFF_LIMIT, BWHO_USER, 0, E7_LIMIT_TAUNT, 0xff, 4, 0, 0}},     // on the user
        {{E7_BEFF_LIMIT, BWHO_TARGET, 50, E7_LIMIT_TAUNT, 0xff, 4, 0, 0}},  // a chance
        {{E7_BEFF_LIMIT, BWHO_TARGET, 0, E7_LIMIT_TAUNT, 0xff, 4, BEFL_TYPE_CHART, 0}},
        {{E7_BEFF_LIMIT, BWHO_TARGET, 0, E7_LIMIT_TAUNT, 0xff, 4, 0, 1}},   // reserved byte
    };
    for (unsigned k = 0; k < sizeof bad_eff / sizeof *bad_eff; ++k) {
        e7_single(&r, 100, none, 30, none, e7_limit_move(E7_LIMIT_TAUNT));
        p = e7_patch();
        p.bad_eff[E7_LIMIT_TAUNT] = true, p.eff[E7_LIMIT_TAUNT] = bad_eff[k];
        e7_refuse("bad BEFF_LIMIT descriptor", &r, &p);
    }
    // R3. A limit on a damaging move, with another effect, or not single-target.
    {
        BattleMove m = ref_move(40, R_NORMAL, BCAT_PHYSICAL);
        push(&m, fx(BEFF_STAT, BWHO_TARGET, 0, BSTAT_ACC, -1, 0));
        m.source_effect = E7_SRC + E7_LIMIT_TAUNT;
        e7_single(&r, 100, none, 30, none, m);
        p = e7_patch();
        e7_refuse("BEFF_LIMIT on a damaging move", &r, &p);
        BattleMove two = e7_limit_move(E7_LIMIT_TAUNT);
        push(&two, fx(BEFF_STAT, BWHO_TARGET, 0, BSTAT_EVA, -1, 0));
        e7_single(&r, 100, none, 30, none, two);
        e7_refuse("BEFF_LIMIT with another effect", &r, &p);
        BattleMove all = e7_limit_move(E7_LIMIT_TAUNT);
        all.target = BTARGET_ALL_FOES;
        e7_single(&r, 100, none, 30, none, all);
        e7_refuse("BEFF_LIMIT on a spread move", &r, &p);
    }
    // R4. Item records other than the four verified pairs.
    static const E7Rec bad_rec[][2] = {
        {{{BITEM_MODIFIER, ST(BMOD_ATTACK, 0), 150, 0, 0, 0, 0, 0}}, {{E7_BITEM_MOVE_LIMIT, E7_BIML_CHOICE_LOCK, 0, 0, 0, 0, 0, 0}}},
        {{{BITEM_MODIFIER, ST(BMOD_ATTACK, BCAT_PHYSICAL), 151, 0, 0, 0, 0, 0}}, {{E7_BITEM_MOVE_LIMIT, E7_BIML_CHOICE_LOCK, 0, 0, 0, 0, 0, 0}}},
        {{{BITEM_MODIFIER, ST(BMOD_ATTACK, BCAT_PHYSICAL), 150, 0, BPRED_HP_AT_MOST, 2, 0, 0}}, {{E7_BITEM_MOVE_LIMIT, E7_BIML_CHOICE_LOCK, 0, 0, 0, 0, 0, 0}}},
        {{{BITEM_MODIFIER, ST(BMOD_SPEED, BCAT_PHYSICAL), 150, 0, 0, 0, 0, 0}}, {{E7_BITEM_MOVE_LIMIT, E7_BIML_CHOICE_LOCK, 0, 0, 0, 0, 0, 0}}},
        {{{BITEM_MODIFIER, ST(BMOD_DEFENSE, BCAT_SPECIAL), 150, 0, 0, 0, 0, 0}}, {{E7_BITEM_MOVE_LIMIT, E7_BIML_NO_STATUS, 0, 0, 0, 0, 0, 0}}},
        {{{BITEM_MODIFIER, ST(BMOD_ATTACK, BCAT_PHYSICAL), 150, 0, 0, 0, 0, 0}}, {{E7_BITEM_MOVE_LIMIT, 3, 0, 0, 0, 0, 0, 0}}},
        {{{BITEM_MODIFIER, ST(BMOD_ATTACK, BCAT_PHYSICAL), 150, 0, 0, 0, 0, 0}}, {{E7_BITEM_MOVE_LIMIT, E7_BIML_CHOICE_LOCK, 1, 0, 0, 0, 0, 0}}},
        {{{BITEM_MODIFIER, ST(BMOD_ATTACK, BCAT_PHYSICAL), 150, 0, 0, 0, 0, 0}}, {{E7_BITEM_MOVE_LIMIT, E7_BIML_NO_STATUS, 0, 0, 0, 0, 0, 0}}},
        {{{E7_BITEM_MOVE_LIMIT, E7_BIML_CHOICE_LOCK, 0, 0, 0, 0, 0, 0}}, {{E7_BITEM_MOVE_LIMIT, E7_BIML_CHOICE_LOCK, 0, 0, 0, 0, 0, 0}}},
        {{{E7_BITEM_MOVE_LIMIT, E7_BIML_CHOICE_LOCK, 0, 0, 0, 0, 0, 0}}, {{BITEM_MODIFIER, ST(BMOD_ATTACK, BCAT_PHYSICAL), 150, 0, 0, 0, 0, 0}}},
    };
    for (unsigned k = 0; k < sizeof bad_rec / sizeof *bad_rec; ++k) {
        e7_single(&r, 100, e7_item(E7_BAND), 30, none, wait_move());
        p = e7_patch();
        p.bad_rec = true, p.bad_item = E7_BAND, p.rec[0] = bad_rec[k][0], p.rec[1] = bad_rec[k][1];
        e7_refuse("bad E7 item records", &r, &p);
    }
    // R5. Rotation with an E7 element (design 5.3 option A): refused, strict or not.
    for (unsigned k = 0; k < 2; ++k) {
        make_consumable(&r, BATTLE_FORMAT_ROTATION);
        r.version = BATTLE_REQUEST_VERSION_HIT_STAT_ITEMS;
        for (unsigned i = 0; i < 3; ++i) {
            v19_mon(&r.player[i], 600, 600, 50, none, ref_move(40, R_NORMAL, BCAT_PHYSICAL));
            v19_mon(&r.opponent[i], 600, 600, 40, none, ref_move(40, R_NORMAL, BCAT_PHYSICAL));
        }
        if (k) hold(&r.player[0], e7_item(E7_SCARF));
        else set_move(&r.opponent[1], 2, 162, e7_limit_move(E7_LIMIT_ENCORE), 5);
        p = e7_patch();
        e7_refuse(k ? "Rotation with a Choice item" : "Rotation with a limit move", &r, &p);
    }
    // R6. A version the GC does not know.
    e7_single(&r, 100, none, 30, none, e7_limit_move(E7_LIMIT_TAUNT));
    p = e7_patch(), p.version = BATTLE_REQUEST_VERSION_ACCEPTED + 1;
    e7_refuse("the version after the accepted ones", &r, &p);
    // R7. The V24 move flag bit 7 under V23.
    e7_single(&r, 100, none, 30, none, wait_move());
    e7_slot3(&r, e7_limit_move(E7_LIMIT_ENCORE), 5);
    p = e7_patch(), p.version = 23, p.bad_eff[E7_LIMIT_ENCORE] = true;
    p.eff[E7_LIMIT_ENCORE] = (E7Eff){{BEFF_STAT, BWHO_TARGET, 0, BSTAT_ACC, 0xff, 0, 0, 0}};
    e7_refuse("V23 with move flag bit 7", &r, &p);

    printf("v24 E7 (failing first): %u cases, %u started, %u checks, %u failed; %u refusals, %u held; "
           "%u moves and %u items patched\n", e7_cases, e7_started, e7_checks, e7_failed, e7_refusals,
           e7_refusals_held, e7_moves_patched, e7_items_patched);
    // A patch that matched nothing would make a case or a refusal prove nothing.
    if (!e7_moves_patched || !e7_items_patched) return 2;
    if (e7_refusals_held != e7_refusals) return 3;
    return e7_started == e7_cases && !e7_failed ? 0 : 1;
}
