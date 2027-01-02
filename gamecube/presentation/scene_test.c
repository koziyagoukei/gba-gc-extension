// Move-name display check for the battle scene (M4-B1d-0e).
//
// The scene draws through render.h and the asset labels; this test replaces
// both with recorders (no GX), plays battle_trace's corpus through the real
// core, the real animation and the real scene.c, draws every frame, and reads
// back what the message panel showed. For each EV_MOVE_USED the animation
// presents (user and target on screen, as animation.c filters them), the
// panel must show one "Move used" message whose second column is that
// move's label (or "Struggle"), next to the name of a Pokemon that knows the
// move; no other message may show a move label, and every turn must finish.
//
//   tools/scene-test.sh [BASE]   (BASE: build scene.c from that commit, to show the failure)
//
// The core and the animation are only read: the test checks what is drawn,
// never the battle (the corpora's battles are battle_trace's, unchanged).

#define BATTLE_TRACE_NO_MAIN
#include "../battle/battle_trace.c"

#include "animation.h"
#include "assets.h"
#include "scene.h"
#include "../companion/render.h"

#include <stdarg.h>

// ------------------------------------------------------------ recorders
typedef struct {
    float x, y;
    const GXTexObj *texture;  // NULL: text
    char text[96];
} Draw;
static Draw draws[1024];
static unsigned draw_count;

static void note_draw(float x, float y, const GXTexObj *texture, const char *text) {
    if (draw_count >= sizeof draws / sizeof *draws) return;
    Draw *d = &draws[draw_count++];
    d->x = x;
    d->y = y;
    d->texture = texture;
    d->text[0] = 0;
    if (text) snprintf(d->text, sizeof d->text, "%s", text);
}

// M4-B1o: the HUD's small texts (status, "P1", "L") are drawn at full size, or
// the nearest-pixel font loses rows; they stay inside their card, and a
// Pokemon made for the battle shows its place in the team, not its export slot.
static unsigned hud_texts, hud_bad;
static void check_hud_text(float x, float y, float scale, const char *text) {
    static const char *const fixed[] = {"PSN", "TOX", "BRN", "PAR", "SLP", "FRZ", "FRB", "STS", "L", "C", "R", "FRONT"};
    unsigned place = 0;
    int end = 0;
    bool small = sscanf(text, "P%u%n", &place, &end) == 1 && !text[end];
    for (unsigned i = 0; !small && i < sizeof fixed / sizeof *fixed; ++i) small = !strcmp(text, fixed[i]);
    if (!small || y >= 354) return;  // the message panel names statuses too
    bool inside = false;
    for (enum BattleFormat f = BATTLE_FORMAT_SINGLE; f <= BATTLE_FORMAT_ROTATION; ++f) {
        const BattleLayout *l = battle_layout_find(f);
        for (uint8_t side = 0; side < 2; ++side)
            for (uint8_t slot = 0; slot < l->active_per_side; ++slot) {
                const ScreenRect r = l->anchors[side][slot].hud;
                inside |= x >= r.x && y >= r.y && x + 8 * strlen(text) <= r.x + r.w && y + 16 <= r.y + r.h;
            }
    }
    ++hud_texts;
    hud_bad += scale != 1 || !inside || place > BATTLE_MAX_PER_SIDE;
}

void render_rect(float x, float y, float w, float h, uint32_t rgba) { (void)x, (void)y, (void)w, (void)h, (void)rgba; }
void render_text(float x, float y, float scale, uint32_t rgba, const char *fmt, ...) {
    (void)rgba;
    char text[96];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(text, sizeof text, fmt, ap);
    va_end(ap);
    note_draw(x, y, NULL, text);
    check_hud_text(x, y, scale, text);
}
void render_texture(GXTexObj *texture, float x, float y, float w, float h, uint32_t rgba) {
    (void)w, (void)h, (void)rgba;
    note_draw(x, y, texture, NULL);
}
void render_texture_part(GXTexObj *texture, unsigned tw, unsigned th, unsigned u, unsigned v, unsigned uw,
                         unsigned vh, float x, float y, float w, float h, uint32_t rgba) {
    (void)texture, (void)tw, (void)th, (void)u, (void)v, (void)uw, (void)vh, (void)x, (void)y, (void)w, (void)h,
        (void)rgba;
}
void render_scissor(float x, float y, float w, float h) { (void)x, (void)y, (void)w, (void)h; }
void render_scissor_reset(void) {}
GXTexObj *ui_art(UiArt art) { (void)art; return NULL; }
void ui_panel(float x, float y, float w, float h, uint32_t border, uint32_t fill) {
    (void)x, (void)y, (void)w, (void)h, (void)border, (void)fill;
}

// Labels: one fake cache entry per id (moves, abilities, items) or per record (names).
#define LABEL_IDS 2048
static CacheEntry move_labels[LABEL_IDS], ability_labels[LABEL_IDS], item_labels[LABEL_IDS];
static CacheEntry name_labels[64];
static const PokemonRecord *name_records[64];
static unsigned name_count;
static bool drop_odd_move_labels;  // a label the cache does not hold: "Move #id"

static CacheEntry *label(CacheEntry *table, unsigned id) {
    if (id >= LABEL_IDS) return NULL;
    table[id].width = 96;
    table[id].height = 16;
    return &table[id];
}
CacheEntry *battle_move_label(uint32_t build, uint16_t move) {
    (void)build;
    if (drop_odd_move_labels && (move & 1)) return NULL;
    return label(move_labels, move);
}
CacheEntry *battle_ability_label(uint32_t build, uint16_t ability) { (void)build; return label(ability_labels, ability); }
CacheEntry *battle_item_label(uint32_t build, uint16_t item) { (void)build; return label(item_labels, item); }
CacheEntry *battle_sprite(uint32_t build, const PokemonRecord *mon, Position pos) {
    (void)build, (void)mon, (void)pos;
    return NULL;
}
CacheEntry *battle_label(uint32_t build, const PokemonRecord *mon) {
    (void)build;
    for (unsigned i = 0; i < name_count; ++i)
        if (name_records[i] == mon) return &name_labels[i];
    if (name_count >= 64) return NULL;
    name_records[name_count] = mon;
    name_labels[name_count].width = 96;
    name_labels[name_count].height = 16;
    return &name_labels[name_count++];
}

static int move_of(const GXTexObj *t) {
    if (!t) return -1;
    for (unsigned i = 0; i < LABEL_IDS; ++i)
        if (t == &move_labels[i].texture) return (int)i;
    return -1;
}
static const PokemonRecord *name_of(const GXTexObj *t) {
    for (unsigned i = 0; i < name_count; ++i)
        if (t == &name_labels[i].texture) return name_records[i];
    return NULL;
}

// ------------------------------------------------------------ the panel
typedef struct {
    char header[96];
    const PokemonRecord *name;  // label in the name column
    int move;                   // move label in the second column (-1: none)
    char detail[96];            // text in the second column
    int turn;                   // "TURN n" in the command bar (0: not shown)
} Panel;

static Panel read_panel(const BattleLayout *layout) {
    Panel p = {.move = -1};
    const float x = layout->message.x + 14, y = layout->message.y + 8;
    for (unsigned i = 0; i < draw_count; ++i) {
        const Draw *d = &draws[i];
        unsigned turn;
        if (d->x == layout->command.x + 12 && d->y == layout->command.y + 5 && !d->texture &&
            sscanf(d->text, "TURN %u", &turn) == 1)
            p.turn = (int)turn;
        if (d->x == x && d->y == y && !d->texture) snprintf(p.header, sizeof p.header, "%s", d->text);
        if (d->x == x && d->y == y + 27 && d->texture) p.name = name_of(d->texture);
        if (d->x == x + 210 && d->y == y + 27 && d->texture && move_of(d->texture) >= 0) p.move = move_of(d->texture);
        if (d->x == x + 210 && d->y == y + 28 && !d->texture) snprintf(p.detail, sizeof p.detail, "%s", d->text);
    }
    return p;
}

static bool same_panel(const Panel *a, const Panel *b) {
    return !strcmp(a->header, b->header) && a->name == b->name && a->move == b->move && !strcmp(a->detail, b->detail);
}

// ------------------------------------------------------------ counters
static unsigned failures, shown, expected_total, turns, frames_max;
static unsigned long frames_total;
static unsigned c_miss, c_immune, c_multi, c_spread, c_struggle, c_fail, c_status, c_no_move, c_repeat, c_unlabelled;
static unsigned c_named[3];  // Hidden Power, Return, Frustration ids shown
static unsigned c_limit_start, c_limit_end, c_blocked, c_limit_moves;  // V24 limit messages shown

// V24 (M4-B1d-b): the limit messages scene.c may show (the same strings).
static bool limit_header(const char *h) {
    static const char *const texts[] = {"There's no PP left for this move!", "Its move is disabled!",
                                        "Can't use it after the taunt!", "The move could not be used!",
                                        "Fell for the taunt!", "Received an encore!", "Its move was disabled!",
                                        "Was subjected to torment!", "Its taunt wore off!", "Its encore ended!",
                                        "Is no longer disabled!", "Its torment ended!"};
    for (unsigned i = 0; i < sizeof texts / sizeof *texts; ++i)
        if (!strcmp(h, texts[i])) return true;
    return false;
}
static unsigned per_format[5];
// V26 (M4-B1i): the recovery moves' messages shown, and the HP the HUD ends each log with.
enum { R_ROOST, R_WISH, R_SHARE_UP, R_SHARE_DOWN, R_SHARE_SAME, R_SAP, R_SEED_LOSS, R_SEED_HEAL, R_REST, R_COUNT };
static unsigned c_recovery[R_COUNT], c_hud, c_hud_wrong, c_seed_badge;
// V26 (M4-B1j): moves called by Sleep Talk shown after it, and the drawn ones the core cannot run.
static unsigned c_called, c_call_unsupported, c_talk_failed;

#define FAIL(...) do { if (failures++ < 20) { printf("FAIL f=%u s=%u: ", format, seed); printf(__VA_ARGS__); puts(""); } } while (0)

static bool knows(const PokemonRecord *r, unsigned move) {
    for (unsigned m = 0; m < 4; ++m)
        if (r->moves[m] == move) return true;
    return false;
}

// SCENE_DEBUG=FORMAT:SEED prints that battle's events and panels.
static bool debug(unsigned format, unsigned seed) {
    const char *d = getenv("SCENE_DEBUG");
    unsigned f, s;
    return d && sscanf(d, "%u:%u", &f, &s) == 2 && f == format && s == seed;
}

// V26: the header and the "HP" text each recovery event must show; false: not one of them.
static bool recovery_event(const BattleEvent *e, char header[64], char change[32], unsigned *count) {
    const char *h;
    int sign = 1;
    if (e->kind == EV_HP_SHARE) {
        h = "The battlers shared their pain!", sign = e->stage;
        *count = e->stage > 0 ? R_SHARE_UP : e->stage < 0 ? R_SHARE_DOWN : R_SHARE_SAME;
    } else if (e->kind == EV_HEAL && e->condition == BEFF_WISH) h = "The wish came true!", *count = R_WISH;
    else if (e->kind == EV_RESIDUAL && e->condition == BEFF_SEED) h = "Its health is sapped by the seed!", sign = -1, *count = R_SEED_LOSS;
    else if (e->kind == EV_DRAIN && e->condition == BEFF_SEED) h = "Regained HP from the seed.", *count = R_SEED_HEAL;
    else if (e->kind == EV_HEAL) h = "HP was restored.", *count = e->move_id == recovery_ids[0] ? R_ROOST : e->move_id == recovery_ids[3] ? R_SAP : e->move_id == sleep_ids[0] ? R_REST : R_COUNT;
    else return false;
    snprintf(header, 64, "%s", h);
    if (sign && e->amount) snprintf(change, 32, "HP %c%u", sign > 0 ? '+' : '-', e->amount);
    else snprintf(change, 32, "HP unchanged");
    return true;
}
static bool recovery_header(const char *h) {
    return !strcmp(h, "The battlers shared their pain!") || !strcmp(h, "The wish came true!") ||
           !strcmp(h, "Its health is sapped by the seed!") || !strcmp(h, "Regained HP from the seed.") || !strcmp(h, "HP was restored.");
}

// The HP text of each position after a log is the core's HP: every change
// was shown, once. Also the V26 seed badge.
static void check_hud(const BattleLayout *layout, const Battle *b, unsigned format, unsigned seed) {
    for (uint8_t side = 0; side < 2; ++side)
        for (uint8_t slot = 0; slot < layout->active_per_side; ++slot) {
            const Position p = {side, slot};
            const Battler *mon = battle_at(b, p);
            if (!mon || mon->fainted) continue;
            const BattlerAnchor *a = battle_layout_anchor(layout, p);
            char want[32];
            snprintf(want, sizeof want, "HP %u/%u", mon->hp, mon->max_hp);
            const char *got = NULL;
            bool badge = false;
            for (unsigned i = 0; i < draw_count; ++i) {
                if (draws[i].texture || draws[i].y != a->hp_text.y) continue;
                if (draws[i].x == a->hp_text.x) got = draws[i].text;
                else if (draws[i].x > a->hud.x && draws[i].x < a->hud.x + a->hud.w) badge |= strstr(draws[i].text, "SEED") != NULL;
            }
            ++c_hud;
            if (!got || strcmp(got, want)) { ++c_hud_wrong; FAIL("%u.%u shows '%s', the core has '%s'", side, slot, got ? got : "nothing", want); }
            if (!(battle_volatile_flags(b, p) & BVF_SEMI_INVULNERABLE) && badge != (mon->vol.seed_divisor != 0)) FAIL("%u.%u seed badge %d", side, slot, badge);
            c_seed_badge += badge;
        }
}

// Plays one log through the scene, frame by frame, and checks the panel.
static unsigned turn_frames_wrong, unprompted[5], unprompted_recharge, unprompted_release;

static void check_log(const BattleLayout *layout, const Battle *b, const EventLog *log, unsigned format, unsigned seed,
                      Position *last_user, uint16_t *last_move, int want_turn) {
    // What the panel must show: animation.c's own filter for EV_MOVE_USED.
    uint16_t expect[BC_MAX_EVENTS];
    unsigned n = 0;
    // V24: each limit message the animation presents, with the move it names (0: none).
    struct { uint8_t kind; uint16_t move; } lim[BC_MAX_EVENTS];
    unsigned nl = 0;
    // V26: the recovery messages the animation presents (the same text twice in a row is one panel).
    static struct { char header[64], change[32]; unsigned count; const PokemonRecord *who; } rec[BC_MAX_EVENTS];
    unsigned nr = 0, rseen = 0;
    // V26: the moves Sleep Talk drew that the core cannot run.
    uint16_t called[BC_MAX_EVENTS];
    unsigned nc = 0, cseen = 0;
    const bool v26 = b->request->version >= BATTLE_REQUEST_VERSION_RECOVERY;
    for (unsigned i = 0; i < log->count && i < BC_MAX_EVENTS; ++i) {
        const BattleEvent *e = &log->events[i];
        if (v26 && battle_layout_anchor(layout, e->target) && recovery_event(e, rec[nr].header, rec[nr].change, &rec[nr].count)) {
            ++nr;
            continue;
        }
        if (e->kind == EV_LIMIT_START || e->kind == EV_LIMIT_END) {
            if (battle_layout_anchor(layout, e->target)) { lim[nl].kind = (uint8_t)e->kind; lim[nl++].move = e->limit_move; }
            continue;
        }
        if (e->kind == EV_MOVE_BLOCKED) {
            if (battle_layout_anchor(layout, e->user)) { lim[nl].kind = (uint8_t)e->kind; lim[nl++].move = e->move_id; }
            continue;
        }
        if (e->kind == EV_FAIL && e->condition == BEFF_SLEEP_TALK) called[nc++] = e->move_id;
        if (e->kind != EV_MOVE_USED) {
            if (e->kind == EV_FLINCH || e->kind == EV_RECHARGE || e->kind == EV_STATUS_BLOCK) ++c_no_move;
            continue;
        }
        if (!battle_layout_anchor(layout, e->target) || !battle_layout_anchor(layout, e->user)) continue;
        if (v26 && i && e[-1].kind == EV_MOVE_USED && e[-1].move_id == sleep_ids[1]) ++c_called;
        if (v26 && e->move_id == sleep_ids[1] && i + 1 < log->count && e[1].kind == EV_FAIL) ++c_talk_failed;
        expect[n++] = e->move_id;
        // what follows this use, up to the next one
        unsigned damage = 0;
        bool miss = false, immune = false, multi = false, fail = false, stage = false;
        for (unsigned j = i + 1; j < log->count && log->events[j].kind != EV_MOVE_USED; ++j) {
            const BattleEvent *f = &log->events[j];
            damage += f->kind == EV_DAMAGE;
            miss |= f->kind == EV_MISS;
            immune |= f->kind == EV_NO_EFFECT;
            multi |= f->kind == EV_MULTI_HIT;
            fail |= f->kind == EV_FAIL;
            stage |= (f->kind == EV_STAGE || f->kind == EV_STATUS) && !damage;
        }
        c_miss += miss, c_immune += immune, c_multi += multi, c_fail += fail, c_status += stage && !damage;
        c_spread += damage > 1 && !multi;
        c_struggle += e->move_id == BATTLE_MOVE_STRUGGLE;
        const unsigned slot = e->user.side * BC_MAX_ACTIVE + e->user.slot;
        if (slot < 2 * BC_MAX_ACTIVE) {
            c_repeat += last_move[slot] == e->move_id && last_user[slot].side == e->user.side;
            last_move[slot] = e->move_id;
            last_user[slot] = e->user;
        }
        if (e->move_id == 237) ++c_named[0];
        if (e->move_id == 216) ++c_named[1];
        if (e->move_id == 218) ++c_named[2];
    }
    expected_total += n;
    ++turns;
    ++per_format[format];

    if (debug(format, seed))
        for (unsigned i = 0; i < log->count; ++i)
            printf(" ev %u kind=%u user=%u.%u target=%u.%u move=%u\n", i, log->events[i].kind, log->events[i].user.side,
                   log->events[i].user.slot, log->events[i].target.side, log->events[i].target.slot, log->events[i].move_id);
    battle_scene_play(log);
    Panel prev = {.move = -1};
    bool first = true;
    unsigned seen = 0, frame = 0, lseen = 0;
    for (;; ++frame) {
        if (frame > 20000) { FAIL("the animation does not finish"); return; }
        const bool done = battle_scene_tick();
        draw_count = 0;
        battle_scene_draw();
        const Panel p = read_panel(layout);
        // M4-B1d-1: the bar shows the turn being played, prompted or not.
        if (p.turn != want_turn && turn_frames_wrong++ < 5)
            FAIL("TURN %d shown while turn %d plays", p.turn, want_turn);
        if (first || !same_panel(&p, &prev)) {
            first = false;
            prev = p;
            if (debug(format, seed))
                printf("  frame %u: '%s' name=%p move=%d detail='%s'\n", frame, p.header, (const void *)p.name, p.move, p.detail);
            const bool move_message = !strcmp(p.header, "Move used");
            if (limit_header(p.header)) {  // V24: the limit, who, and the move it holds or blocks
                if (lseen >= nl) FAIL("a limit message beyond the %u in the log", nl);
                else {
                    const uint16_t want = lim[lseen].move;
                    const uint8_t kind = lim[lseen++].kind;
                    if (!p.name) FAIL("limit message \"%s\" without a name", p.header);
                    if (!want) { if (p.move >= 0) FAIL("move label %d under \"%s\"", p.move, p.header); }
                    else if (want == BATTLE_MOVE_STRUGGLE) { if (strcmp(p.detail, "Struggle")) FAIL("Struggle limit shown as '%s'", p.detail); }
                    else if (p.move != want) FAIL("limit move %u shown as label %d under \"%s\"", want, p.move, p.header);
                    else if (!knows(p.name, want)) FAIL("limit move %u next to a Pokemon that does not know it", want);
                    else ++c_limit_moves;
                    c_limit_start += kind == EV_LIMIT_START, c_limit_end += kind == EV_LIMIT_END, c_blocked += kind == EV_MOVE_BLOCKED;
                }
            } else if (v26 && recovery_header(p.header)) {
                if (rseen >= nr) FAIL("a recovery message beyond the %u in the log: '%s'", nr, p.header);
                else {
                    if (strcmp(p.header, rec[rseen].header) || strcmp(p.detail, rec[rseen].change))
                        FAIL("recovery message '%s' '%s', the log says '%s' '%s'", p.header, p.detail, rec[rseen].header, rec[rseen].change);
                    if (!p.name) FAIL("recovery message '%s' without a name", p.header);
                    if (p.move >= 0) FAIL("move label under '%s'", p.header);
                    if (rec[rseen].count < R_COUNT) ++c_recovery[rec[rseen].count];
                    ++rseen;
                }
            } else if (!strcmp(p.header, "This move is not simulated!")) {
                if (cseen >= nc) FAIL("a drawn move not simulated beyond the %u in the log", nc);
                else if (p.move != called[cseen]) FAIL("drawn move %u shown as label %d", called[cseen], p.move);
                else if (!p.name || !knows(p.name, called[cseen])) FAIL("drawn move %u next to a Pokemon that does not know it", called[cseen]);
                else ++c_call_unsupported;
                ++cseen;
            } else if (!move_message) {
                if (p.move >= 0) FAIL("move label %d under \"%s\"", p.move, p.header);
            } else if (seen >= n) {
                FAIL("a move message beyond the %u uses in the log", n);
            } else {
                const uint16_t want = expect[seen++];
                if (want == BATTLE_MOVE_STRUGGLE) {
                    if (strcmp(p.detail, "Struggle") || p.move >= 0) FAIL("Struggle shown as '%s' / %d", p.detail, p.move);
                } else if (drop_odd_move_labels && (want & 1)) {
                    char text[32];
                    snprintf(text, sizeof text, "Move #%u", want);
                    if (strcmp(p.detail, text)) FAIL("unlabelled move %u shown as '%s'", want, p.detail);
                    else ++c_unlabelled;
                } else if (p.move != want) {
                    FAIL("move %u shown as label %d", want, p.move);
                } else if (!p.name || !knows(p.name, want)) {
                    FAIL("move %u next to a Pokemon that does not know it", want);
                }
                if (p.move == want || (want == BATTLE_MOVE_STRUGGLE && !strcmp(p.detail, "Struggle"))) ++shown;
            }
        }
        if (done) break;
    }
    if (frame > frames_max) frames_max = frame;
    frames_total += frame;
    if (seen != n) FAIL("%u move messages for %u uses", seen, n);
    if (rseen != nr) FAIL("%u recovery messages for %u events", rseen, nr);
    if (cseen != nc) FAIL("%u messages for %u drawn moves not simulated", cseen, nc);
    check_hud(layout, b, format, seed);
    if (lseen != nl) FAIL("%u limit messages for %u limit events", lseen, nl);
}

enum { PLAIN, NAMED_MOVES, LOW_PP, RECHARGE };
static void play(uint8_t version, unsigned seeds, int mode) {
    static BattleRequest built, decoded;
    static uint8_t bytes[8192];
    static Battle b;
    static EventLog log;
    for (uint8_t format = BATTLE_FORMAT_SINGLE; format <= BATTLE_FORMAT_ROTATION; ++format)
        for (uint32_t seed = 1; seed <= seeds; ++seed) {
            build(&built, format, seed, version);
            if (mode == LOW_PP)  // every move of the player's runs out: Struggle
                for (unsigned i = 0; i < built.player_count; ++i)
                    for (unsigned m = 0; m < 4; ++m)
                        if (built.player[i].record.pp[m] > 1) built.player[i].record.pp[m] = 1;
            if (mode == RECHARGE)  // the player's hits must recharge (Hyper Beam): turns without a prompt
                for (unsigned i = 0; i < built.player_count; ++i)
                    for (unsigned m = 0; m < 4; ++m) {
                        BattleMove *mv = &built.player[i].mon.moves[m];
                        if (mv->effect_count && mv->effect_count < BATTLE_MAX_EFFECTS &&
                            mv->effects[0].kind == BEFF_DAMAGE) {
                            mv->effects[mv->effect_count++] = fx(BEFF_RECHARGE, BWHO_USER, 0, 0, 0, 0);
                            if (!battle_move_effects_valid(mv)) --mv->effect_count;
                        }
                    }
            if (mode == NAMED_MOVES)  // E1's move ids (the exporter fixes their data; the GC shows the id's name)
                for (unsigned i = 0; i < built.player_count; ++i) {
                    built.player[i].record.moves[0] = 237;
                    built.player[i].record.moves[1] = 216;
                    built.opponent[i].record.moves[0] = 218;
                }
            const uint32_t n = battle_request_encode(&built, bytes, sizeof bytes);
            if (!n || !battle_request_decode(bytes, n, &decoded)) { printf("codec failed f=%u s=%u\n", format, seed); ++failures; continue; }
            if (battle_init(&b, &decoded, seed) != BI_OK) continue;
            name_count = 0;
            const BattleLayout *layout = battle_layout_find(decoded.format);
            battle_scene_reset();
            if (!battle_scene_begin(0x1234, &b)) { ++failures; continue; }
            for (unsigned f = 0; f < 2000 && !battle_scene_tick(); ++f) {}
            Position last_user[2 * BC_MAX_ACTIVE] = {0};
            uint16_t last_move[2 * BC_MAX_ACTIVE] = {0};
            log.count = 0;
            battle_begin(&b, &log);
            check_log(layout, &b, &log, format, seed, last_user, last_move, 0);
            for (unsigned t = 0; t < 60 && b.outcome == OUTCOME_NONE; ++t) {
                Position pending;
                while (battle_pending_replacement(&b, &pending)) {
                    const uint8_t mask = battle_replacement_mask(&b, pending);
                    uint8_t pick = 0;
                    while (!(mask & (1u << pick))) ++pick;
                    log.count = 0;
                    battle_replace(&b, pending, pick, &log);
                    check_log(layout, &b, &log, format, seed, last_user, last_move, b.turn);
                }
                if (b.outcome != OUTCOME_NONE) break;
                Action actions[BC_MAX_ACTIONS];
                unsigned count = 0;
                for (uint8_t side = 0; side < 2; ++side) {
                    Position actors[BC_MAX_ACTIVE];
                    const unsigned k = battle_collect_actors(&b, side, actors);
                    for (unsigned i = 0; i < k; ++i) battle_choose_at(&b, actors[i], &actions[count++]);
                }
                // As battle_view.c (step_multi_choose): the player is prompted only for a
                // position that is not locked (recharging, or releasing a charged move).
                Position mine[BC_MAX_ACTIVE];
                const unsigned k = battle_collect_actors(&b, 0, mine);
                int prompt = -1;
                bool recharge = false;
                for (unsigned i = 0; i < k; ++i) {
                    Action forced;
                    if (!battle_forced_action(&b, mine[i], &forced)) { if (prompt < 0) prompt = (int)i; }
                    else recharge |= forced.kind == ACT_RECHARGE;
                }
                if (prompt >= 0) {
                    battle_scene_choose(t + 1, mine[prompt]);
                    draw_count = 0;
                    battle_scene_draw();
                    const Panel choose = read_panel(layout);
                    if (choose.move >= 0) FAIL("move label left on the choice screen");
                    if (choose.turn != (int)t + 1) FAIL("TURN %d on the choice screen of turn %u", choose.turn, t + 1);
                } else if (k) {
                    ++unprompted[format];
                    if (recharge) ++unprompted_recharge;
                    else ++unprompted_release;
                }
                log.count = 0;
                battle_run_turn(&b, actions, count, &log);
                // A turn that ends the battle for want of a move the core can run is shown, never completed.
                check_log(layout, &b, &log, format, seed, last_user, last_move, b.turn + (b.outcome == OUTCOME_UNSUPPORTED));
            }
        }
}

int main(void) {
    play(BATTLE_REQUEST_VERSION_ABILITY_HOOKS, 60, PLAIN);   // V12 corpus (statuses, multi-hit, spread)
    play(23, 60, PLAIN);                                     // V23 (weather)
    feature = F_HIT_STAT;
    play(23, 30, PLAIN);                                     // V23 hit stat items
    feature = F_NONE;
    play(23, 20, NAMED_MOVES);                               // Hidden Power / Return / Frustration ids
    play(23, 10, LOW_PP);                                    // Struggle
    play(23, 15, RECHARGE);                                  // recharge turns
    drop_odd_move_labels = true;
    play(23, 10, PLAIN);                                     // a label the cache does not hold
    drop_odd_move_labels = false;
    feature = F_E7;
    play(24, 60, PLAIN);                                     // V24 action limits (Rotation refuses them)
    feature = F_E8;
    play(26, 150, PLAIN);                                    // V26 recovery moves (Single and Double)
    feature = F_E8_SLEEP;
    play(26, 150, PLAIN);                                    // V26 Rest and Sleep Talk beside the action limits
    feature = F_NONE;
    play(26, 20, PLAIN);                                     // V26 without them
    printf("scene move names: %u turns (single %u, double %u, triple %u, rotation %u), %u uses shown of %u, "
           "longest turn %u frames, %lu frames in all\n", turns, per_format[1], per_format[2], per_format[3],
           per_format[4], shown, expected_total, frames_max, frames_total);
    printf("  after a use: miss %u, no effect %u, multi-hit %u, spread %u, failed %u, status/stage only %u; "
           "Struggle %u; flinch/recharge/blocked %u; same move again %u; unlabelled %u; HP %u, Return %u, "
           "Frustration %u\n", c_miss, c_immune, c_multi, c_spread, c_fail, c_status, c_struggle, c_no_move, c_repeat,
           c_unlabelled, c_named[0], c_named[1], c_named[2]);
    printf("  turns without a prompt: single %u, double %u, triple %u, rotation %u (recharge %u, charged move %u); "
           "frames with a wrong TURN %u\n", unprompted[1], unprompted[2], unprompted[3], unprompted[4],
           unprompted_recharge, unprompted_release, turn_frames_wrong);
    printf("  V24 limits: started %u, ended %u, moves blocked %u, with the move named %u\n", c_limit_start, c_limit_end,
           c_blocked, c_limit_moves);
    printf("  V26 recovery: Roost %u, Wish %u, Pain Split up %u down %u unchanged %u, Strength Sap %u, seed loss %u heal %u, "
           "seed badges %u; HUD HP checked %u, wrong %u\n", c_recovery[R_ROOST], c_recovery[R_WISH], c_recovery[R_SHARE_UP],
           c_recovery[R_SHARE_DOWN], c_recovery[R_SHARE_SAME], c_recovery[R_SAP], c_recovery[R_SEED_LOSS],
           c_recovery[R_SEED_HEAL], c_seed_badge, c_hud, c_hud_wrong);
    printf("  V26 sleep: Rest %u, moves called by Sleep Talk %u, drawn but not simulated %u, Sleep Talk failed %u\n",
           c_recovery[R_REST], c_called, c_call_unsupported, c_talk_failed);
    bool recovered = c_seed_badge && c_called && c_call_unsupported && c_talk_failed;
    for (unsigned i = 0; i < R_COUNT; ++i) recovered &= c_recovery[i] != 0;
    const bool covered = recovered && c_limit_start && c_limit_end && c_blocked && c_limit_moves && unprompted_recharge && unprompted_release && c_miss && c_immune && c_multi && c_spread && c_fail && c_status && c_struggle && c_no_move &&
                         c_repeat && c_unlabelled && c_named[0] && c_named[1] && c_named[2] && per_format[1] &&
                         per_format[2] && per_format[3] && per_format[4] && expected_total;
    if (!covered) { puts("FAIL: a case the test must cover never happened"); ++failures; }
    printf("  HUD small texts: %u, cut, outside their card or a wrong place %u\n", hud_texts, hud_bad);
    if (!hud_texts || hud_bad) ++failures;
    if (failures) { printf("scene-test: FAIL (%u)\n", failures); return 1; }
    puts("scene-test OK");
    return 0;
}
