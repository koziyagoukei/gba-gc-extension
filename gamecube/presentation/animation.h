#ifndef GC_BATTLE_ANIMATION_H
#define GC_BATTLE_ANIMATION_H

#include "layout.h"

typedef enum {
    MSG_NONE, MSG_INTRO, MSG_ENTER, MSG_CHOOSE, MSG_MOVE, MSG_MISS,
    MSG_IMMUNE, MSG_STRONG, MSG_WEAK, MSG_FAINT, MSG_CANCEL, MSG_NO_MOVES, MSG_RESULT, MSG_SHIFT, MSG_ROTATE, MSG_WITHDRAW, MSG_RECOIL, MSG_DRAG_OUT, MSG_RESERVE,
    MSG_STAGE, MSG_STATUS, MSG_CURE, MSG_STATUS_BLOCK, MSG_RESIDUAL,
    MSG_HEAL, MSG_DRAIN, MSG_PROTECT, MSG_PROTECTED, MSG_FAIL, MSG_MULTI_HIT,
    MSG_FLINCH, MSG_CONFUSE, MSG_CONFUSED, MSG_CONFUSION_HIT, MSG_CONFUSION_END,
    MSG_SUBSTITUTE, MSG_SUBSTITUTE_HIT, MSG_SUBSTITUTE_BREAK, MSG_CHARGE, MSG_CHARGE_END, MSG_RECHARGE,
    MSG_ABILITY, MSG_ABILITY_BLOCK, MSG_ABILITY_DAMAGE, MSG_ABILITY_UNSUPPORTED,
    // V15 weather: condition = BWEATHER_* kind.
    MSG_WEATHER_START, MSG_WEATHER_CONTINUE, MSG_WEATHER_END, MSG_WEATHER_DAMAGE,
    // V16 terrain: condition = BTERRAIN_* kind.
    MSG_TERRAIN_START, MSG_TERRAIN_END, MSG_TERRAIN_HEAL, MSG_TERRAIN_BLOCK,
    // V17 items: every item is off by the rules (stage = Pokemon holding an item,
    // battler = how many of those items are not simulated).
    MSG_ITEMS_NORMALIZED,
    // V18 item HP records: subject = holder, item = its item id.
    MSG_ITEM_HEAL, MSG_ITEM_DAMAGE,
    // V19 consumable items: subject = holder, item = its item id; MSG_ITEM_CURE
    // condition = the BST_* status cured, or BATTLE_CURED_CONFUSION.
    MSG_ITEM_CURE, MSG_ITEM_ENDURE,
    // V22: the holder's item hurt the Pokemon that struck it (Rocky Helmet):
    // subject = that Pokemon, item = the holder's item id.
    MSG_ITEM_CONTACT_DAMAGE,
    // V23: the held item of `subject` changed its stage (Weakness Policy, Kee
    // Berry, Maranga Berry): stat, stage = the stage reached, item = its item id.
    MSG_ITEM_STAGE,
    // V24 action limits (docs/b1d-e7-design.md 14.6): subject = the Pokemon under
    // the limit (or whose move was blocked); condition = BLIMIT_* kind for
    // START/END, BLIM_* reason for BLOCKED; move = the encored or disabled move
    // (START/END) or the blocked move; stage = turns at the start (0 = until it
    // leaves the field).
    MSG_LIMIT_START, MSG_LIMIT_END, MSG_MOVE_BLOCKED,
    // V26 recovery moves (docs/b1i-e8-first-half.md 5): subject = the Pokemon whose
    // HP changed, amount = by how much, stage = +1 or -1 its direction (0: none).
    MSG_WISH_HEAL, MSG_SEED_DAMAGE, MSG_SEED_HEAL, MSG_HP_SHARE,
    // V26 Sleep Talk (docs/b1j-e8-second-half.md 4): subject drew `move`, which
    // the core cannot run. Only in a battle without strict moves.
    MSG_CALL_UNSUPPORTED,
} MessageKind;

typedef struct {
    MessageKind kind;
    Position subject;
    uint16_t move;
    uint8_t outcome;
    uint8_t condition, stat;
    int8_t stage;
    union {
        uint16_t ability;   // MSG_ABILITY*: source ability id (game-rendered label)
        uint16_t item;      // MSG_ITEM_*: the holder's item id (game-rendered label)
        uint16_t amount;    // MSG_HEAL and the V26 messages: the HP gained or lost
    };
    uint8_t battler;    // MSG_ABILITY_UNSUPPORTED: roster index on subject.side
} SceneMessage;

typedef struct {
    bool visible, blink;
    uint8_t battler, condition;
    float scale, drop;
    ScreenPoint offset;
    float hp;
    uint16_t max_hp;
    uint8_t volatiles;  // BVF_* as presented (badges, hidden while semi-invulnerable), ACTOR_SEEDED
} ActorFrame;
// Presentation only (never sent to the GBA, whose flags end at BVF_MASK): V26 Leech Seed.
#define ACTOR_SEEDED 0x80u
_Static_assert(!(ACTOR_SEEDED & BVF_MASK), "ACTOR_SEEDED is not a protocol flag");

typedef enum { ANIM_MESSAGE, ANIM_WAIT, ANIM_FADE, ANIM_ENTER, ANIM_ATTACK, ANIM_HIT, ANIM_HP, ANIM_FAINT, ANIM_SHIFT, ANIM_ROTATE, ANIM_WITHDRAW, ANIM_CONDITION, ANIM_VOLATILE,
               ANIM_WEATHER, ANIM_TERRAIN } AnimationKind;

typedef struct {
    AnimationKind kind;
    Position source, target;
    uint16_t frames, hp, max_hp;
    uint8_t rotation, entrant; // one-based roster index for a send-out
    uint8_t condition;           // ANIM_CONDITION; ANIM_WEATHER: the weather shown from now on
    uint8_t vol_set, vol_clear;  // ANIM_VOLATILE
    SceneMessage message;
} AnimationStep;

// The longest sequence for one core event uses three steps (a seed's loss, V26, four:
// BC_RECOVERY_TURN_EVENTS counts more events than a turn can hold).
#define ANIMATION_STEPS (3 * BC_MAX_EVENTS + 18)

typedef struct {
    ActorFrame actor[2][BC_MAX_ACTIVE];
    AnimationStep steps[ANIMATION_STEPS];
    unsigned count, index, frame;
    SceneMessage message;
    uint8_t weather;  // BWEATHER_* on the field as presented (V15)
    uint8_t terrain;  // BTERRAIN_* on the field as presented (V16)
    float fade;
    bool effect_visible;
    ScreenPoint effect;
} BattleAnimation;

void animation_init(BattleAnimation *a, const Battle *battle);
void animation_intro(BattleAnimation *a, const BattleLayout *layout);
void animation_play(BattleAnimation *a, const BattleLayout *layout, const EventLog *log);
bool animation_tick(BattleAnimation *a, const BattleLayout *layout);
// A log that has played out: the badge of a Leech Seed that took hold (no event of its own) appears.
void animation_settle(BattleAnimation *a, const Battle *battle);
// An item whose record can put its name in a message (MSG_ITEM_*): its name label is fetched before the battle.
bool animation_shows_item(const BattleItem *item);
#endif
