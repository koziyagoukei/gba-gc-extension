// Replays a fixed-seed battle from a Dolphin log on the native core
// (docs/rule-poc.md, docs/modifiers.md).
//
// The companion logs the request bytes of a RULE_FIXED_SEED battle
// ("PH9 REQ"), the player's commands ("MULTI ACTION", "ROSTER PLAYER") and
// every event and state line ("PH3 EVENT", "PH8 STATE"). This tool decodes
// the same bytes, seeds the core with the battle id, gives it the same
// commands in the companion's order (players, then the AI for the
// opponents) and compares its own event and state lines with the logged
// ones.
//
//   cc -std=c11 -O2 -Iprotocol -Igamecube/battle protocol/wire.c protocol/message.c protocol/pkmn_protocol.c
//      protocol/battle_protocol.c gamecube/battle/battle_core.c
//      gamecube/battle/battle_effects.c gamecube/battle/battle_abilities.c
//      gamecube/battle/battle_modifiers.c gamecube/battle/battle_field.c gamecube/battle/battle_items.c
//      gamecube/battle/battle_replay.c
//      -o build/battle-replay
//   build/battle-replay dolphin.log [-all | -battle K] [-expect-refusal ERROR] [-entries]
//                       [-print | -without | -without-items | -version N]
// A log may hold several fixed-seed battles (each starts at "PH9 REQ 0000").
// With one battle the tool replays it; with more it refuses unless -all
// (replay each, every one must pass) or -battle K (1-based) is given, so a
// log is never passed on its last battle alone. A battle fails when its
// request bytes have a gap or a conflicting chunk, its length or CRC-32
// differs from the logged MODE / REQUEST lines, the core refuses it, nothing
// is compared, or any line differs. -expect-refusal ERROR (a BI_* name or
// number) inverts the start: the battle passes only if the core refuses it
// with exactly that error and the log holds no event or state line.
// (M4-B1d-0a; before, a refused battle with no logged line returned 0.)
// -without removes every V13 modifier record first (same bytes otherwise,
// same seed and commands) and prints the damage events: the counterfactual.
// -without-items (V20) removes every held item's modifier record (Life Orb's
// final factor) and prints the damage events: the same hits without it.
// -version N relabels the request (V13 <-> V14 share the layout, so a V14
// run replays with the V13 arithmetic) and prints its damage events too.
// -entries (M4-B1d-0d) prints the decoded request first (REQUEST, ENTRY and
// MOVE lines: each entry's ability block and converted moves) for
// tools/dolphin_verify.py; it changes nothing else.
// -ai-before-b1l (docs/b1l-v26-official.md) is for a log of the core before the
// AI's Sleep Talk change: the opponents choose by the rule of that core (every
// legal move with the same odds, written out below), the rest is this core, so a
// battle that passes shows that only the choice changed. Each choice is also
// asked of this core's AI, and the first one that differs is printed.
// -lost (M4-B1n) is for a battle whose link was lost: the log stops at a prompt
// without a command, which otherwise is a forfeit. The lines up to there are compared.
// A rental battle has no fixed seed: tools/rental_log.py puts its bytes in the log first.

#include "battle_core.h"
#include "battle_internal.h"

#include "wire.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_LINES 20000
static char *expected[MAX_LINES];
static unsigned expected_count, compared, mismatches;
static bool print_all, without, without_items, print_entries;
static int relabel = -1;

typedef struct { unsigned turn, actor, kind, slot, target, rotation; } Command;
static Command commands[512];
static unsigned command_count, command_next;
typedef struct { unsigned pivot, pos, roster; } Roster;
static Roster rosters[64];
static unsigned roster_count, roster_next;
static uint8_t bytes[8192];
static unsigned byte_count;
static uint32_t seed;

// One fixed-seed battle of the log, as parsed.
typedef struct {
    uint8_t bytes[8192], have[8192];
    unsigned byte_count, conflicts;
    uint32_t seed, battle_id, mode_length, mode_crc, request_bytes;
    bool has_seed, has_mode, has_request;
    char **lines;
    unsigned line_count;
    Command *commands;
    unsigned command_count;
    Roster rosters[64];
    unsigned roster_count;
} LogBattle;
#define MAX_BATTLES 256
static LogBattle *battles[MAX_BATTLES];
static unsigned battle_count;
static uint32_t pending_mode_length, pending_mode_crc;
static bool pending_mode;

static void check(const char *line) {
    if (without) {  // the counterfactual: only its damage lines (-without-items: every line)
        if (without_items || strstr(line, " kind=2 ")) printf("%s\n", line);
        return;
    }
    if (print_all) printf("%s\n", line);
    if (compared >= expected_count || strcmp(expected[compared], line) != 0) {
        if (mismatches++ < 5)
            printf("MISMATCH at %u\n  log:    %s\n  native: %s\n", compared,
                   compared < expected_count ? expected[compared] : "(end)", line);
    }
    ++compared;
}

static void emit(const Battle *b, const EventLog *log, unsigned turn) {
    char line[512];
    for (unsigned i = 0; i < log->count; ++i) {
        const BattleEvent *e = &log->events[i];
        snprintf(line, sizeof line,
                 "PH3 EVENT turn=%u kind=%u user=%u target=%u move=%u amount=%u hp_after=%u eff=%u outcome=%u pos=%u:%u "
                 "rotation=%u battler=%u condition=%u stat=%u stage=%d ability=%u",
                 turn, e->kind, e->user.side, e->target.side, e->move_id, e->amount, e->hp_after, e->effectiveness,
                 e->outcome, e->user.slot, e->target.slot, e->rotation, e->battler, e->condition, e->stat, e->stage,
                 e->ability);
        check(line);
    }
    for (uint8_t side = 0; side < 2; ++side)
        for (uint8_t i = 0; i < b->sides[side].count; ++i) {
            const Battler *x = &b->sides[side].battlers[i];
            int pos = -1;
            for (uint8_t s = 0; s < b->sides[side].active_count; ++s)
                if (b->sides[side].active[s] == i) pos = s;
            snprintf(line, sizeof line,
                     "PH8 STATE turn=%u side=%u entry=%u pos=%d hp=%u/%u status=%04x stages=%d,%d,%d,%d,%d,%d,%d"
                     " sub=%u conf=%u state=%u%s", turn, side, i, pos, x->hp, x->max_hp, (unsigned)x->status,
                     x->stat_stages[0], x->stat_stages[1], x->stat_stages[2], x->stat_stages[3], x->stat_stages[4],
                     x->stat_stages[5], x->stat_stages[6], x->vol.substitute_hp, x->vol.confusion, x->vol.ability_state,
                     x->fainted ? " fainted" : "");
            check(line);
        }
    // V24: the action limits line (battle_view.c play_turn).
    if (battle_limits_enabled(b))
        for (uint8_t side = 0; side < 2; ++side)
            for (uint8_t s = 0; s < b->sides[side].active_count; ++s) {
                const Battler *x = battle_at(b, (Position){side, s});
                if (!x) continue;
                const BattleMoveChoice c = battle_move_choice(b, x);
                snprintf(line, sizeof line,
                         "PH8 LIMITS turn=%u side=%u pos=%u entry=%u legal=%x struggle=%u limits=%02x,%02x,%02x,%02x"
                         " pp=%u,%u,%u,%u last=%u choice=%u taunt=%u encore=%u/%u disable=%u/%u torment=%u", turn, side, s,
                         b->sides[side].active[s], c.legal, c.struggle, c.limits[0], c.limits[1], c.limits[2], c.limits[3], x->pp[0],
                         x->pp[1], x->pp[2], x->pp[3], x->vol.last_move, x->vol.choice_move, x->vol.taunt_turns,
                         x->vol.encore_move, x->vol.encore_turns, x->vol.disable_move, x->vol.disable_turns,
                         x->vol.torment);
                check(line);
            }
}

static void strip(char *s) {
    size_t n = strlen(s);
    while (n && (s[n - 1] == '\n' || s[n - 1] == '\r' || s[n - 1] == ' ')) s[--n] = 0;
}

// Every fixed-seed battle in the log, in order.
static bool parse(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    static char raw[4096];
    LogBattle *cur = NULL;
    while (fgets(raw, sizeof raw, f)) {
        char *p = strstr(raw, "OSREPORT]: ");
        if (!p) continue;
        p += 11;
        strip(p);
        unsigned at, a[6];
        char hex[80];
        if (sscanf(p, "PH3 MODE id=%*u v%*u app=%*x v%*u request=%u crc=%x", &a[0], &a[1]) == 2) {
            pending_mode = true;  // the MODE line comes before the battle's request bytes
            pending_mode_length = a[0];
            pending_mode_crc = a[1];
        } else if (sscanf(p, "PH9 REQ %x %70s", &at, hex) == 2) {
            // A new battle starts at offset 0, unless the PH3 REQUEST line just
            // before opened it (battle id and length) and it has no bytes yet.
            if (at == 0 && !(cur && cur->has_request && !cur->byte_count && !cur->has_seed)) {
                if (battle_count == MAX_BATTLES) break;
                cur = battles[battle_count++] = calloc(1, sizeof *cur);
                cur->lines = calloc(MAX_LINES, sizeof *cur->lines);
                cur->commands = calloc(512, sizeof *cur->commands);
                cur->has_mode = pending_mode;
                cur->mode_length = pending_mode_length;
                cur->mode_crc = pending_mode_crc;
                pending_mode = false;
            }
            if (!cur) continue;
            for (unsigned i = 0; hex[2 * i] && hex[2 * i + 1] && at + i < sizeof cur->bytes; ++i) {
                unsigned v;
                sscanf(hex + 2 * i, "%2x", &v);
                if (cur->have[at + i] && cur->bytes[at + i] != v) ++cur->conflicts;
                cur->bytes[at + i] = (uint8_t)v;
                cur->have[at + i] = 1;
                if (at + i + 1 > cur->byte_count) cur->byte_count = at + i + 1;
            }
        } else if (strncmp(p, "PH3 REQUEST ", 12) == 0) {
            // Belongs to the battle whose bytes follow; kept until "PH9 REQ 0000".
            const char *b = strstr(p, " battle="), *n = strstr(p, " bytes=");
            uint32_t id = 0, length = 0;
            if (b && n) {
                sscanf(b + 8, "%x", &id);
                sscanf(n + 7, "%u", &length);
                // Stored on the next battle created; the previous one is closed.
                cur = NULL;
                if (battle_count < MAX_BATTLES) {
                    LogBattle *next = calloc(1, sizeof *next);
                    next->lines = calloc(MAX_LINES, sizeof *next->lines);
                    next->commands = calloc(512, sizeof *next->commands);
                    next->battle_id = id;
                    next->request_bytes = length;
                    next->has_request = true;
                    next->has_mode = pending_mode;
                    next->mode_length = pending_mode_length;
                    next->mode_crc = pending_mode_crc;
                    pending_mode = false;
                    battles[battle_count++] = next;
                    cur = next;
                }
            }
        } else if (!cur) {
            continue;
        } else if (strncmp(p, "PH3 CORE init=", 14) == 0 && strstr(p, "seed=")) {
            sscanf(strstr(p, "seed=") + 5, "%x", &cur->seed);
            cur->has_seed = true;
        } else if (sscanf(p, "MULTI ACTION turn=%u actor=%u kind=%u move_slot=%u target=%u rotation=%u", &a[0], &a[1], &a[2],
                          &a[3], &a[4], &a[5]) == 6) {
            if (cur->command_count < 512) cur->commands[cur->command_count++] = (Command){a[0], a[1], a[2], a[3], a[4], a[5]};
        } else if (sscanf(p, "ROSTER PLAYER SEND OUT pos=%u roster=%u", &a[0], &a[1]) == 2) {
            if (cur->roster_count < 64) cur->rosters[cur->roster_count++] = (Roster){0, a[0], a[1]};
        } else if (sscanf(p, "ROSTER PLAYER PIVOT pos=%u roster=%u", &a[0], &a[1]) == 2) {
            if (cur->roster_count < 64) cur->rosters[cur->roster_count++] = (Roster){1, a[0], a[1]};
        } else if ((strncmp(p, "PH3 EVENT ", 10) == 0 || strncmp(p, "PH8 STATE ", 10) == 0 ||
                    strncmp(p, "PH8 LIMITS ", 11) == 0) && cur->line_count < MAX_LINES) {
            cur->lines[cur->line_count] = malloc(strlen(p) + 1);
            strcpy(cur->lines[cur->line_count++], p);
        }
    }
    fclose(f);
    // A REQUEST line whose battle logged no request bytes (not fixed-seed) is not a battle here.
    unsigned kept = 0;
    for (unsigned i = 0; i < battle_count; ++i)
        if (battles[i]->byte_count || !battles[i]->has_request) battles[kept++] = battles[i];
        else free(battles[i]);
    battle_count = kept;
    return true;
}

// The BI_* names, in enum order (battle_core.h).
static const char *const init_names[] = {
    "OK", "FORMAT", "PARTY_SIZE", "NO_PLAYER_MOVES", "NO_OPPONENT_MOVES", "BAD_TYPES", "FAINTED_LEAD",
    "CONDITIONS", "UNSUPPORTED_ABILITY", "UNSUPPORTED_MOVE", "ITEMS", "UNSUPPORTED_ITEM", "ITEMS_NORMALIZED",
};
_Static_assert(BI_ITEMS_NORMALIZED == 12, "init_names follows the BI_* enum");

static int parse_error(const char *s) {
    char *end;
    const long v = strtol(s, &end, 0);
    if (*s && !*end) return v >= 1 && v < (long)(sizeof init_names / sizeof *init_names) ? (int)v : -1;
    if (strncmp(s, "BI_", 3) == 0) s += 3;
    for (int e = 1; e < (int)(sizeof init_names / sizeof *init_names); ++e)
        if (strcmp(init_names[e], s) == 0) return e;
    return -1;
}

static int expect_refusal = -1;
static bool ai_before;
static bool lost_link;  // -lost: the log stops where the link was lost

// battle_choose_at as it was before M4-B1l.
static void choose_before_b1l(Battle *b, Position user, Action *out) {
    if (battle_forced_action(b, user, out)) return;
    const uint8_t format = b->request->format;
    Action all[4 * BC_MAX_ACTIVE];
    unsigned n = 0;
    for (uint8_t k = 0; k < (format == BATTLE_FORMAT_ROTATION ? 3 : 1); ++k) {
        const Position from = {user.side, format == BATTLE_FORMAT_ROTATION ? battle_rotation_slot(k) : user.slot};
        if (battle_can_struggle(b, from)) {
            all[n++] = (Action){.kind = ACT_STRUGGLE, .user = user, .rotation = k};
            continue;
        }
        for (uint8_t m = 0; m < 4; ++m) {
            const uint8_t mask = battle_command_targets(b, from, m);
            if (mask) all[n++] = (Action){.kind = ACT_MOVE, .user = user, .move_slot = m,
                                          .target = {{1 - user.side, bc_first_target(mask)}}, .rotation = k};
        }
    }
    *out = n ? all[bc_next_random(b) % n] : (Action){.user = user};
    if (n && out->kind == ACT_MOVE && format != BATTLE_FORMAT_SINGLE) {
        const Position from = {user.side, format == BATTLE_FORMAT_ROTATION ? battle_rotation_slot(out->rotation) : user.slot};
        const uint8_t mask = battle_command_targets(b, from, out->move_slot) & 7u;
        unsigned count = 0;
        uint8_t slots[BC_MAX_ACTIVE];
        for (uint8_t s = 0; s < BC_MAX_ACTIVE; ++s)
            if (mask >> s & 1) slots[count++] = s;
        if (count > 1) out->target.pos.slot = slots[bc_next_random(b) % count];
    }
    if (!n && battle_can_shift(b, user)) out->kind = ACT_SHIFT;
}

static unsigned ai_choices, ai_differ;
static void choose_foe(Battle *b, Position user, Action *out) {
    if (!ai_before) {
        battle_choose_at(b, user, out);
        return;
    }
    Battle now = *b;
    Action a;
    battle_choose_at(&now, user, &a);
    choose_before_b1l(b, user, out);
    ++ai_choices;
    if (a.kind == out->kind && a.move_slot == out->move_slot && a.target.pos.slot == out->target.pos.slot &&
        a.rotation == out->rotation && now.rng == b->rng) return;
    const Battler *x = battle_at(b, user);
    if (!ai_differ++)
        printf("  first choice that differs: turn=%u pos=%u status=%04x legal=%x pp=%u,%u,%u,%u before: kind=%u slot=%u move=%u"
               " target=%u, now: kind=%u slot=%u move=%u target=%u\n", b->turn + 1u, user.slot, (unsigned)x->status,
               battle_usable_moves(b, x), x->pp[0], x->pp[1], x->pp[2], x->pp[3], out->kind, out->move_slot,
               x->move_ids[out->move_slot], out->target.pos.slot, a.kind, a.move_slot, x->move_ids[a.move_slot], a.target.pos.slot);
}

// Replays one battle; returns 0 when it passes.
static int replay(const LogBattle *lb, unsigned index) {
    static BattleRequest r;
    static Battle b;
    static EventLog log;
    memcpy(bytes, lb->bytes, sizeof bytes);
    byte_count = lb->byte_count;
    seed = lb->seed;
    for (unsigned i = 0; i < lb->line_count; ++i) expected[i] = lb->lines[i];
    expected_count = lb->line_count;
    memcpy(commands, lb->commands, lb->command_count * sizeof *commands);
    command_count = lb->command_count;
    memcpy(rosters, lb->rosters, sizeof rosters);
    roster_count = lb->roster_count;
    compared = mismatches = command_next = roster_next = 0;
    ai_choices = ai_differ = 0;
    printf("battle %u: id=%08x ", index, lb->battle_id);
    unsigned gaps = 0;
    for (unsigned i = 0; i < byte_count; ++i) gaps += !lb->have[i];
    if (!byte_count || !lb->has_seed) {
        printf("no request bytes or no seed\n");
        return 1;
    }
    if (gaps || lb->conflicts) {
        printf("request bytes incomplete (%u missing, %u conflicting)\n", gaps, lb->conflicts);
        return 1;
    }
    const uint32_t crc = ~wire_crc(UINT32_MAX, bytes, byte_count);
    if ((lb->has_request && lb->request_bytes != byte_count) ||
        (lb->has_mode && (lb->mode_length != byte_count || lb->mode_crc != crc))) {
        printf("request length/CRC %u/%08x, logged REQUEST %u, MODE %u/%08x\n", byte_count, crc, lb->request_bytes,
               lb->mode_length, lb->mode_crc);
        return 1;
    }
    if (!battle_request_decode(bytes, byte_count, &r)) {
        printf("request (%u bytes) does not decode\n", byte_count);
        return 1;
    }
#ifdef BATTLE_REQUEST_VERSION_MODIFIERS  // (absent when built against a V12 tree)
    for (unsigned side = 0; without && !without_items && relabel < 0 && side < 2; ++side)  // -without only
        for (unsigned i = 0; i < (side ? r.opponent_count : r.player_count); ++i) {
            BattleMon *m = side ? &r.opponent[i].mon : &r.player[i].mon;
            for (unsigned k = 0; k < 4; ++k) {
                BattleMove *move = &m->moves[k];
                unsigned kept = 0;
                for (unsigned e = 0; e < move->effect_count; ++e)
                    if (move->effects[e].kind != BEFF_MODIFIER) move->effects[kept++] = move->effects[e];
                move->effect_count = (uint8_t)kept;
            }
            unsigned kept = 0;
            for (unsigned h = 0; h < m->ability.count; ++h)
                if (m->ability.hooks[h].kind != BABIL_MODIFIER) m->ability.hooks[kept++] = m->ability.hooks[h];
            if (m->ability.cls == BACLASS_HOOKS && !kept) m->ability.cls = BACLASS_NONE;
            m->ability.count = (uint8_t)kept;
        }
#endif
#ifdef BATTLE_REQUEST_VERSION_MOVE_ITEMS
    for (unsigned side = 0; without_items && side < 2; ++side)  // -without-items only
        for (unsigned i = 0; i < (side ? r.opponent_count : r.player_count); ++i) {
            BattleItem *it = side ? &r.opponent[i].mon.item : &r.player[i].mon.item;
            unsigned kept = 0;
            for (unsigned x = 0; x < it->count; ++x)
                if (it->records[x].kind != BITEM_MODIFIER) it->records[kept++] = it->records[x];
            it->count = (uint8_t)kept;
            if (it->cls == BICLASS_RECORDS && !kept) it->cls = BICLASS_NONE;
        }
#endif
    if (print_entries) {  // -entries (M4-B1d-0d): the request's entries as decoded, before the battle
        printf("REQUEST v=%u format=%u rules=%04x players=%u opponents=%u\n", r.version, r.format, (unsigned)r.rules,
               r.player_count, r.opponent_count);
        for (unsigned side = 0; side < 2; ++side)
            for (unsigned i = 0; i < (side ? r.opponent_count : r.player_count); ++i) {
                const BattleEntry *e = side ? &r.opponent[i] : &r.player[i];
                const BattleAbility *a = &e->mon.ability;
                printf("ENTRY side=%u i=%u species=%u ability=%u cls=%u hooks=%u kind=%u arg0=%u arg1=%d arg2=%u "
                       "friendship=%u stats=%u,%u,%u,%u,%u,%u hp=%u\n", side, i, e->record.species, a->source, a->cls, a->count,
                       a->count ? a->hooks[0].kind : 0, a->count ? a->hooks[0].arg0 : 0, a->count ? a->hooks[0].arg1 : 0,
                       a->count ? a->hooks[0].arg2 : 0, e->record.friendship, e->record.max_hp, e->record.attack,
                       e->record.defense, e->record.sp_attack, e->record.sp_defense, e->record.speed, e->record.hp);
                for (unsigned m = 0; m < 4; ++m)
                    if (e->record.moves[m])
                        printf("MOVE side=%u i=%u slot=%u move=%u type=%u power=%u cat=%u u=%u flags=%u effects=%u\n",
                               side, i, m, e->record.moves[m], e->mon.moves[m].type, e->mon.moves[m].power,
                               e->mon.moves[m].category, e->mon.moves[m].unsupported, e->mon.moves[m].move_flags,
                               e->mon.moves[m].effect_count);
            }
    }
    if (relabel >= 0) {
        r.version = (uint8_t)relabel;
        without = true;
    }
    const int init = battle_init(&b, &r, seed);
    printf("request v%u format=%u bytes=%u crc=%08x seed=%08x init=%d, %u logged lines, %u commands\n", r.version,
           r.format, byte_count, crc, seed, init, expected_count, command_count);
    if (expect_refusal >= 0) {
        const bool held = init == expect_refusal && !expected_count;
        printf("  expected refusal BI_%s: got init=%d (%s), %u logged lines: %s\n", init_names[expect_refusal], init,
               battle_init_error_name(init), expected_count, held ? "held" : "NOT held");
        return held ? 0 : 1;
    }
    if (init != BI_OK) {
        printf("  refused at the start (%s): fails without -expect-refusal\n", battle_init_error_name(init));
        return 1;
    }
    battle_begin(&b, &log);
    if (log.count) emit(&b, &log, 0);
    while (b.outcome == OUTCOME_NONE) {
        Position pos;
        const bool pivot = battle_pending_pivot(&b, &pos);
        if (pivot || battle_pending_replacement(&b, &pos)) {
            if (pos.side == 1) {
                for (uint8_t i = 0; i < BATTLE_MAX_PER_SIDE; ++i)
                    if (battle_replace(&b, pos, i, &log)) break;
                emit(&b, &log, b.turn);
                continue;
            }
            if (roster_next >= roster_count) break;
            const Roster *x = &rosters[roster_next++];
            const unsigned turn = b.turn + pivot;
            if (!(pivot ? battle_resume_pivot(&b, (uint8_t)x->roster, &log)
                        : battle_replace(&b, pos, (uint8_t)x->roster, &log)))
                break;
            emit(&b, &log, turn);
            continue;
        }
        const unsigned turn = b.turn + 1u;
        Position actors[BC_MAX_ACTIVE], players[BC_MAX_ACTIVE];
        unsigned n = battle_collect_actors(&b, 0, actors), count = 0;
        for (unsigned i = 0; i < n; ++i) {
            Action forced;
            if (!battle_forced_action(&b, actors[i], &forced)) players[count++] = actors[i];
        }
        Action actions[BC_MAX_ACTIONS];
        unsigned k = 0;
        bool forfeit = false;
        for (unsigned i = 0; i < count; ++i) {
            if (command_next >= command_count || commands[command_next].turn != turn) {
                if (lost_link) break;
                forfeit = true;  // no command logged: the player forfeited at this prompt
                actions[0] = (Action){.kind = ACT_FORFEIT, .user = players[i]};
                k = 1;
                break;
            }
            const Command *c = &commands[command_next++];
            actions[k++] = (Action){.kind = (ActionKind)c->kind, .user = {0, (uint8_t)c->actor},
                                    .move_slot = (uint8_t)c->slot, .target = {{1, (uint8_t)c->target}},
                                    .rotation = (uint8_t)c->rotation, .reserve = (uint8_t)c->target};
        }
        if (lost_link && k < count) break;  // -lost: nothing more was played
        if (!forfeit) {
            n = battle_collect_actors(&b, 1, actors);
            for (unsigned i = 0; i < n; ++i) choose_foe(&b, actors[i], &actions[k++]);
        }
        battle_run_turn(&b, actions, k, &log);
        emit(&b, &log, turn);
        if (forfeit) break;
    }
    printf("  compared %u lines (%u logged): %u mismatches; outcome=%u turns=%u rng=%08x\n", compared, expected_count,
           mismatches, b.outcome, b.turn, b.rng);
    if (ai_before)
        printf("  opponents' choices %u, this AI would choose otherwise %u times on this course\n", ai_choices, ai_differ);
    if (without) return 0;
    if (!compared || !expected_count) {
        printf("  nothing compared\n");
        return 1;
    }
    return mismatches || compared != expected_count;
}

int main(int argc, char **argv) {
    int which = 0;  // 0: the only battle; -1: all; K: the K-th
    if (argc < 2 || !parse(argv[1])) {
        fprintf(stderr, "usage: battle-replay dolphin.log [-all | -battle K] [-expect-refusal ERROR] [-entries] [-print | -without | "
                        "-without-items | -version N] [-ai-before-b1l] [-lost]\n");
        return 2;
    }
    for (int i = 2; i < argc; ++i) {
        if (strcmp(argv[i], "-all") == 0) which = -1;
        else if (strcmp(argv[i], "-battle") == 0 && i + 1 < argc) which = atoi(argv[++i]);
        else if (strcmp(argv[i], "-expect-refusal") == 0 && i + 1 < argc) {
            expect_refusal = parse_error(argv[++i]);
            if (expect_refusal < 0) {
                fprintf(stderr, "unknown error %s\n", argv[i]);
                return 2;
            }
        } else if (strcmp(argv[i], "-print") == 0) print_all = true;
        else if (strcmp(argv[i], "-ai-before-b1l") == 0) ai_before = true;
        else if (strcmp(argv[i], "-lost") == 0) lost_link = true;
        else if (strcmp(argv[i], "-entries") == 0) print_entries = true;
        else if (strcmp(argv[i], "-without") == 0) without = true;
        else if (strcmp(argv[i], "-without-items") == 0) without = without_items = true;
        else if (strcmp(argv[i], "-version") == 0 && i + 1 < argc) {
            relabel = atoi(argv[++i]);
            without = true;  // a counterfactual: print its damage lines, do not compare
        } else {
            fprintf(stderr, "unknown option %s\n", argv[i]);
            return 2;
        }
    }
    printf("log: %u fixed-seed battles\n", battle_count);
    if (!battle_count) {
        printf("no battle to replay\n");
        return 1;
    }
    if (which == 0 && battle_count > 1) {
        printf("the log holds %u battles: give -all or -battle K\n", battle_count);
        return 1;
    }
    if (which > 0 && (unsigned)which > battle_count) {
        printf("no battle %d\n", which);
        return 1;
    }
    unsigned failed = 0, run = 0;
    for (unsigned i = 0; i < battle_count; ++i) {
        if (which > 0 && (unsigned)which != i + 1) continue;
        ++run;
        failed += replay(battles[i], i + 1) != 0;
    }
    printf("replayed %u, passed %u, failed %u\n", run, run - failed, failed);
    return failed || !run;
}
