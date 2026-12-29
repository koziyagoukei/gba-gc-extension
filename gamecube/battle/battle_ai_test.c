// What the GC's AI may pick (battle_choose_at), M4-B1l (docs/b1l-v26-official.md):
// from request V26 a Pokemon that is awake when it chooses does not pick Sleep
// Talk while it can choose another move. Only the AI's list changes: not what is
// legal, not what the player may command, not the number of random numbers.
//   tools/ai-tests.sh   (input: tools/testdata/e8-native-talk.txt, a V26 request
//   of the GBA exporter: a sleeping Snorlax with Sleep Talk, Harden, Swords Dance)
// Each case sets up a state, asks for SEEDS choices and compares each with the
// choice worked out here: the slots that may come up, picked by one draw.
#include "battle_internal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { SEEDS = 4096, TALK = 0, TALK_ID = 214, HARDEN_ID = 106 };

static uint8_t bytes[8192];
static unsigned length, got;
static BattleRequest request, doubled;
static Battle b;
static EventLog log_;
static unsigned cases, failed, picks;

static bool read_request(const char *path) {
    char line[1024];
    FILE *f = fopen(path, "r");
    if (!f) return false;
    while (fgets(line, sizeof line, f)) {
        unsigned off, v;
        char hex[512];
        if (sscanf(line, "E8N_REQ id=7890 built=1 len=%u", &length) == 1) continue;
        if (sscanf(line, "E8N_HEX id=7890 off=%u hex=%511s", &off, hex) != 2) continue;
        for (unsigned i = 0; hex[i] && hex[i + 1] && off + i / 2 < sizeof bytes; i += 2, ++got) {
            sscanf(hex + i, "%2x", &v);
            bytes[off + i / 2] = (uint8_t)v;
        }
    }
    fclose(f);
    return length && got == length && battle_request_decode(bytes, length, &request);
}

// A battle at V26 with the sleeper on `side`, its other three slots filled:
// 1 Harden, 2 Swords Dance (the request's own), 3 a copy of Harden.
static Battler *fresh_of(const BattleRequest *r, uint8_t side, uint32_t status) {
    const int code = battle_init(&b, r, 1);
    if (code != BI_OK) {
        printf("ai: the request does not start (%d)\n", code);
        exit(2);
    }
    log_.count = 0;
    battle_begin(&b, &log_);
    if (side) {
        const Battler own = b.sides[0].battlers[0];
        b.sides[0].battlers[0] = b.sides[1].battlers[0];
        b.sides[1].battlers[0] = own;
    }
    Battler *x = &b.sides[side].battlers[0];
    x->moves[3] = x->moves[1], x->move_ids[3] = 33, x->pp[3] = x->max_pp[3] = 10;
    x->status = status;
    return x;
}
static Battler *fresh(uint8_t side, uint32_t status) { return fresh_of(&request, side, status); }

// `may`: the slots that may come up; `legal`: those the rules leave open, which must not change.
static void check(const char *name, uint8_t side, uint8_t legal, uint8_t may) {
    unsigned seen[4] = {0}, wrong = 0, slots[4], n = 0, foes[2] = {0};
    const Position me = {side, 0};
    const Battler *x = battle_at(&b, me);
    const Battle before = b;
    for (unsigned s = 0; s < 4; ++s)
        if (may >> s & 1) slots[n++] = s;
    bool ok = battle_usable_moves(&b, x) == legal && battle_can_struggle(&b, me) == !legal;
    for (unsigned s = 0; s < 4; ++s) {  // the player may still command every legal slot
        const Action a = {.kind = ACT_MOVE, .user = me, .move_slot = (uint8_t)s, .target = {{(uint8_t)(1 - side), 0}}};
        ok &= battle_validate_action(&b, &a) == (legal >> s & 1);
    }
    for (uint32_t seed = 1; seed <= SEEDS; ++seed) {
        Action a;
        b = before;
        b.rng = seed * 2654435761u;
        Battle drawn = b;
        const uint32_t value = bc_next_random(&drawn);
        // Doubles, a move for one foe: a second draw picks it, as before.
        const bool aims = n && b.request->format == BATTLE_FORMAT_DOUBLE &&
                          x->moves[slots[value % n]].target == BTARGET_SINGLE;
        const uint8_t foe = aims ? bc_next_random(&drawn) % 2 : 0;
        battle_choose_at(&b, me, &a);
        if (n) wrong += a.kind != ACT_MOVE || a.move_slot != slots[value % n];
        else wrong += a.kind != ACT_STRUGGLE;
        if (aims) wrong += a.target.pos.slot != foe, foes[a.target.pos.slot & 1]++;
        if (a.kind == ACT_MOVE) ++seen[a.move_slot & 3];
        wrong += b.rng != drawn.rng;  // one draw, whatever was left out
        b.rng = before.rng;
        wrong += memcmp(&b, &before, sizeof b) != 0;  // choosing changes nothing else
        ++picks;
    }
    b = before;
    for (unsigned i = 0; i < n; ++i) ok &= seen[slots[i]] * n * 10 >= SEEDS * 9 && seen[slots[i]] * n * 10 <= SEEDS * 11;
    if (foes[0] + foes[1]) ok &= foes[0] * 10 >= foes[1] * 8 && foes[1] * 10 >= foes[0] * 8;
    ok &= !wrong;
    ++cases, failed += !ok;
    printf("  %s %-66s slots %u,%u,%u,%u%s\n", ok ? "ok  " : "FAIL", name, seen[0], seen[1], seen[2], seen[3],
           wrong ? " (not the choice worked out)" : "");
}

int main(int argc, char **argv) {
    if (argc != 2 || !read_request(argv[1])) {
        fprintf(stderr, "usage: battle_ai_test tools/testdata/e8-native-talk.txt\n");
        return 2;
    }
    const uint32_t awake = 0, asleep3 = BATTLE_CONDITION(BST_SLEEP, 3), waking = BATTLE_CONDITION(BST_SLEEP, 1);
    for (uint8_t side = 0; side < 2; ++side) {
        Battler *x;
        printf("side %u\n", side);
        fresh(side, awake), check("awake: any move but Sleep Talk", side, 15, 14);
        fresh(side, BATTLE_CONDITION(BST_PARALYSIS, 0)), check("paralysed is awake", side, 15, 14);
        fresh(side, asleep3), check("asleep: as before, every move", side, 15, 15);
        fresh(side, waking), check("asleep, it will wake this turn: as before (it cannot know)", side, 15, 15);
        x = fresh(side, awake), x->pp[1] = x->pp[2] = x->pp[3] = 0;
        check("awake, only Sleep Talk has PP: Sleep Talk, not Struggle", side, 1, 1);
        x = fresh(side, awake), x->pp[2] = x->pp[3] = 0;
        check("awake, one other move: that one", side, 3, 2);
        x = fresh(side, awake), x->pp[0] = 0;
        check("awake, Sleep Talk has no PP", side, 14, 14);
        x = fresh(side, awake), memset(x->pp, 0, sizeof x->pp);
        check("awake, nothing has PP: Struggle", side, 0, 0);
        x = fresh(side, asleep3), memset(x->pp, 0, sizeof x->pp);
        check("asleep, nothing has PP: Struggle", side, 0, 0);
        x = fresh(side, awake), x->vol.encore_move = TALK_ID, x->vol.encore_slot = TALK, x->vol.encore_turns = 2;
        check("awake, held on Sleep Talk by an Encore: Sleep Talk", side, 1, 1);
        x = fresh(side, awake), x->vol.encore_move = HARDEN_ID, x->vol.encore_slot = 1, x->vol.encore_turns = 2;
        check("awake, held on Harden by an Encore: Harden", side, 2, 2);
        x = fresh(side, awake), x->vol.disable_move = TALK_ID, x->vol.disable_turns = 2;
        check("awake, Sleep Talk disabled", side, 14, 14);
        x = fresh(side, awake), x->vol.torment = true, x->vol.last_move = HARDEN_ID, x->pp[2] = x->pp[3] = 0;
        check("awake, Torment leaves only Sleep Talk: Sleep Talk", side, 1, 1);
        x = fresh(side, awake), x->vol.taunt_turns = 2;
        check("awake, Taunt closes every status move: Struggle", side, 0, 0);
        // A Choice item: its limit comes from the held item's record.
        static BattleEntry held;
        for (unsigned locked = 0; locked < 2; ++locked) {
            x = fresh(side, awake);
            held = *x->entry;
            held.mon.item = (BattleItem){.cls = BICLASS_RECORDS, .count = 1,
                                         .records = {{.kind = BITEM_MOVE_LIMIT, .arg0 = BIML_CHOICE_LOCK}}};
            x->item_from = &held;
            x->vol.choice_move = locked ? HARDEN_ID : TALK_ID;
            check(locked ? "awake, a Choice item holds Harden: Harden" : "awake, a Choice item holds Sleep Talk: Sleep Talk", side,
                  locked ? 2 : 1, locked ? 2 : 1);
        }
        // Doubles, slot 3 a move for one foe.
        doubled = request;
        doubled.format = BATTLE_FORMAT_DOUBLE;
        doubled.active_per_side = 2;
        doubled.result_policy = RESULT_POLICY_DISPLAY_ONLY;
        doubled.player_count = doubled.opponent_count = 2;
        doubled.player[1] = doubled.player[0], doubled.opponent[1] = doubled.opponent[0];
        doubled.player[1].record.slot = doubled.opponent[1].record.slot = 5;
        x = fresh_of(&doubled, side, awake);
        x->moves[3] = (BattleMove){.power = 40, .category = BCAT_PHYSICAL, .accuracy = 100, .target = BTARGET_SINGLE,
            .effect_count = 1, .effects = {{.kind = BEFF_DAMAGE, .who = BWHO_TARGET, .arg0 = 1, .arg2 = 1}}};
        check("Doubles, awake: any move but Sleep Talk, the foe drawn after it", side, 15, 14);
        x = fresh_of(&doubled, side, asleep3);
        x->moves[3] = (BattleMove){.power = 40, .category = BCAT_PHYSICAL, .accuracy = 100, .target = BTARGET_SINGLE,
            .effect_count = 1, .effects = {{.kind = BEFF_DAMAGE, .who = BWHO_TARGET, .arg0 = 1, .arg2 = 1}}};
        check("Doubles, asleep: as before", side, 15, 15);
        // Before V26 no request can hold the record (its move is closed), and the others are drawn as they were.
        BattleRequest old = request;
        old.version = BATTLE_REQUEST_VERSION_SWITCH_ORDER;
        fresh(side, awake), b.request = &old;
        check("V25: Sleep Talk's record is closed, the others as before", side, 14, 14);
    }
    printf("ai: %u cases, %u failed, %u choices\n", cases, failed, picks);
    return failed != 0 || cases != 38;
}
