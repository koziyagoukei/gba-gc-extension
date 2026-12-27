#ifndef GC_BATTLE_INTERNAL_H
#define GC_BATTLE_INTERNAL_H

// Shared helpers of the battle core (battle_core.c) used by the move effect
// engine (battle_effects.c). Not part of the public battle API.

#include "battle_core.h"

#ifdef BATTLE_TRACE_RNG
void battle_rng_drawn(const Battle *battle, uint32_t value);  // the test's: called at every draw
#endif
uint32_t bc_next_random(Battle *battle);
bool bc_conditions_enabled(const Battle *battle);
bool bc_has_type(const Battler *mon, uint8_t type);
unsigned bc_stage_scale(unsigned value, int stage, unsigned base);
uint8_t bc_status_kind(const Battle *battle, const Battler *mon);
Battler *bc_mutable_at(Battle *battle, Position position);
// Type multiplier in quarters; `attacker` (may be NULL) applies its TYPE_PASS ability hooks.
uint8_t bc_effectiveness(const Battle *battle, const Battler *attacker, uint8_t move_type, const Battler *defender);
// True once either side has no Pokemon left (the battle is decided).
bool bc_battle_decided(const Battle *battle);
// `flags` (BCD_*) are where the hit is: V14 applies them inside the formula,
// earlier requests after it (in the caller, as before).
#define BCD_SPREAD  (1u << 0)  // a move hitting more than one target (x0.75)
#define BCD_DOUBLED (1u << 1)  // a move doubled against a semi-invulnerable target (x2)
uint16_t bc_calculate_damage(const Battle *battle, const Battler *attacker, const BattleMove *move,
                             const Battler *defender, unsigned random_percent, bool typeless, unsigned flags,
                             uint8_t *effectiveness);
bool bc_fixed_point(const Battle *battle);  // V14: 4.12 damage arithmetic
void bc_emit(EventLog *log, BattleEvent event);
void bc_execute_switch(Battle *battle, Position user, uint8_t index, EventKind reason, EventLog *log);
bool bc_drag_out(Battle *battle, Position target, EventLog *log);
bool bc_missed(Battle *battle, Position user, Position target, const BattleMove *move);
// A move that cannot miss for this user (Toxic from a Poison type under the rule); it also
// reaches semi-invulnerable targets.
bool bc_sure_hit(const Battle *battle, Position user, const BattleMove *move);
void bc_cure_status(Battler *mon, BattleEvent event, EventLog *log);
bool bc_immune_to_status(const BattleConditionRules *rules, const Battler *mon, uint8_t kind);
// Sets a major status (sleep counter rolled from the rules) and emits EV_STATUS.
void bc_set_status(Battle *battle, Position source, Position target, uint8_t kind, uint16_t move_id, EventLog *log);
// The HP operations (docs/b1i-e8-first-half.md 2). HP changes nowhere else but
// for paying for a substitute. `event` names the cause (kind, user, target,
// move, item ...); amount and hp_after are filled in.
//   bc_apply_damage  a loss (a hit, a residual, a recoil): faints at 0
//   bc_restore_hp    a gain of `amount` (at least 1), up to the max HP; returns
//                    what was gained: 0, without an event, at full HP or fainted
//   bc_share_hp      V26 Pain Split's side: HP becomes `hp` (at most the max
//                    HP), whichever way that is; never faints
// None runs an item check or an ability: the caller does, where the reference does.
void bc_apply_damage(Battle *battle, BattleEvent event, uint16_t damage, EventLog *log);
unsigned bc_restore_hp(Battle *battle, BattleEvent event, unsigned amount, EventLog *log);
void bc_share_hp(Battle *battle, BattleEvent event, unsigned hp, EventLog *log);
// V26 end of turn: the due Wishes, then (after the item block) the Leech Seeds, in `order`.
bool bc_recovery_enabled(const Battle *battle);
// V26 Sleep Talk: the slots of its record (BEFF_SLEEP_TALK) that may be called now.
uint8_t bc_callable_slots(const Battle *battle, const Battler *mon, const BattleEffect *talk);
void bc_wish_end_turn(Battle *battle, const Position *order, unsigned count, EventLog *log);
void bc_seed_end_turn(Battle *battle, const Position *order, unsigned count, EventLog *log);
uint8_t bc_first_target(uint8_t mask);

// Move effect engine (battle_effects.c).
// Fills move->effects from a V5-V7 effect byte so every request version runs
// through the same effect handlers.
void bc_translate_legacy_effects(BattleMove *move);
bool bc_move_has_effect(const BattleMove *move, uint8_t kind);
// Whether the core can run this move's effect list under the request's rules.
bool bc_effects_supported(const BattleRequest *request, const BattleMove *move);
// Executes one move (PP, targets, effects); returns true if a pivot switch is due.
bool bc_execute_move(Battle *battle, Position user, uint8_t move_slot, Position selected, EventLog *log);
typedef struct BcMoveEnd BcMoveEnd;  // what a move's end tells the item checks (below)
// Struggle's hit through the shared target checks (Protect, semi-invulnerable,
// accuracy, substitute); typeless. True if it landed (recoil is then due);
// *end gets the move end's facts but its origin: the HP the target or its
// substitute lost (V21 Shell Bell) and what it did to the target (V23).
// V22 (docs/rocky-helmet.md 12): Struggle's recoil comes with the hit, before
// the contact abilities and the holder's contact-hit item (the reference's
// hit script, then its move end); *recoiled tells that it came here. Older
// requests keep it after the hit's results (execute_struggle).
bool bc_struggle_strike(Battle *battle, Position user, Position target, const BattleMove *move, EventLog *log,
                        unsigned *knocked_out, BcMoveEnd *end, bool *recoiled);
// Struggle's recoil on its user: max HP / 4 (the request's rounding), at least 1.
void bc_struggle_recoil(Battle *battle, Position user, EventLog *log);
// Volatile lifetimes (table in battle_core.h).
typedef enum { VOL_TURN_START, VOL_TURN_END, VOL_SWITCH_OUT, VOL_SHIFT, VOL_ROTATE, VOL_FAINT } VolatileEvent;
void bc_volatiles_on(Battler *mon, VolatileEvent event);
void bc_effects_begin_turn(Battle *battle);
void bc_effects_end_turn(Battle *battle);
void bc_effects_reset_volatiles(Battler *mon);
void bc_cancel_charge(Battle *battle, Position user, EventLog *log);
// Confusion check before an action; true if the battler hurt itself instead.
bool bc_confusion_check(Battle *battle, Position user, EventLog *log);
// V24 action limits (docs/b1d-e7-design.md 14.5): the end-of-turn phases
// Taunt, Torment, Encore, Disable, each for every Pokemon in `order`.
void bc_limits_end_turn(Battle *battle, const Position *order, unsigned count, EventLog *log);

// Shared damage modifiers (battle_modifiers.c, docs/modifiers.md): the V13
// records of the move and of both abilities, and the V12 multiplier hooks,
// for one stage (BMOD_*) of one hit. base_power is the power after
// BMOD_BASE_POWER (what BPRED_POWER_AT_MOST compares); doubled heads the V14
// final chain with x2 (semi-invulnerable target).
typedef struct {
    const Battle *b;
    const Battler *attacker, *defender;
    const BattleMove *move;
    bool typeless, doubled;
    unsigned base_power;
} ModContext;
uint64_t bc_modify(const ModContext *context, uint8_t stage, uint64_t value);
// V15 integer stages: the holder's speed (its own ability records) and a move's
// accuracy against a target (after the V12 accuracy hook).
unsigned bc_modify_speed(const Battle *battle, const Battler *holder, unsigned speed);
unsigned bc_modify_accuracy(const Battle *battle, const Battler *attacker, const BattleMove *move,
                            const Battler *defender, unsigned accuracy);

// V15 field state (battle_field.c, docs/weather.md). Every weather change goes
// through bc_weather_set, whatever its source (move, ability, rules).
bool bc_weather_rules(const Battle *battle);  // V15: the request has field rules
// The weather in effect is one of `mask` (BWEATHER_BIT); false while suppressed.
bool bc_weather_in(const Battle *battle, uint8_t mask);
typedef enum { WEATHER_SET, WEATHER_SAME, WEATHER_LOCKED } WeatherResult;
// Sets `kind` for `turns` (BWEATHER_TURNS_*), emitting EV_WEATHER_START; the
// same weather again and a locked weather change nothing.
WeatherResult bc_weather_set(Battle *battle, Position source, uint8_t source_kind, uint8_t kind, uint8_t turns,
                             EventLog *log);
void bc_weather_begin(Battle *battle, EventLog *log);  // the battle-start weather of the rules
// End of turn, first: the countdown, then the residual of each Pokemon in `order`.
void bc_weather_end_turn(Battle *battle, const Position *order, unsigned count, EventLog *log);
// The type of `move` in the weather in effect (BEFF_WEATHER_TYPE), else its own.
uint8_t bc_weather_move_type(const Battle *battle, const BattleMove *move);
// BEFF_WEATHER_ACCURACY: true and *accuracy set if the move has a rule for the weather.
bool bc_weather_accuracy(const Battle *battle, const BattleMove *move, unsigned *accuracy);
// BWKF_NO_FREEZE: the weather in effect prevents freezing (harsh sunlight).
bool bc_weather_prevents_freeze(const Battle *battle);
// BEFF_CHARGE arg2: the move skips its charging turn in the weather in effect.
bool bc_weather_skips_charge(const Battle *battle, const BattleEffect *charge);
// BEFF_WEATHER_HEAL: the fraction of max HP the move's heal restores in the weather.
void bc_weather_heal_fraction(const Battle *battle, const BattleMove *move, unsigned *num, unsigned *den);

// V16 terrain (battle_field.c, docs/terrain.md). Every terrain change goes
// through bc_terrain_set, whatever its source (move, ability, rules).
bool bc_terrain_rules(const Battle *battle);  // V16: the request has terrain rules
bool bc_terrain_in(const Battle *battle, uint8_t mask);  // the terrain on the field is one of mask
// The Pokemon is affected by a terrain of mask: that terrain, grounded, not semi-invulnerable.
bool bc_on_terrain(const Battle *battle, const Battler *mon, uint8_t mask);
// The terrain that keeps `flag` (BTKF_*) from the Pokemon, or BTERRAIN_NONE.
uint8_t bc_terrain_prevents(const Battle *battle, const Battler *mon, uint8_t flag);
WeatherResult bc_terrain_set(Battle *battle, Position source, uint8_t source_kind, uint8_t kind, uint8_t turns,
                             EventLog *log);
void bc_terrain_begin(Battle *battle, EventLog *log);  // the battle-start terrain of the rules
void bc_terrain_heal(Battle *battle, Position position, EventLog *log);  // end of turn, first block
void bc_terrain_end_turn(Battle *battle, EventLog *log);  // the countdown, late in the end of turn
// BTKF_BLOCK_PRIORITY: user's move (its priority) fails against target; emits EV_TERRAIN_BLOCK.
bool bc_terrain_blocks_move(Battle *battle, Position user, Position target, const BattleMove *move,
                            uint16_t move_id, EventLog *log);
// 4.12 fixed point: a percent as the nearest 4.12 value, and value x factor
// rounded to the nearest integer (an exact half down).
uint32_t bc_fx_percent(unsigned percent);
uint64_t bc_fx_apply(uint64_t factor, uint64_t value);

// V17 held items (battle_items.c, docs/items.md). The only way to an item's
// records: bc_item is the single check of whether a Pokemon's item has an
// effect now (items simulated, an item held, a definition with records);
// later causes that turn an item off (Klutz, Embargo, Magic Room, being
// consumed) belong in it.
const BattleItem *bc_item(const Battle *battle, const Battler *mon);
const BattleItemRecord *bc_item_next(const Battle *battle, const Battler *mon, uint8_t kind,
                                     const BattleItemRecord *previous);
// V24: the holder's move limit (BIML_*, 0 for none) while its item has an effect.
uint8_t bc_item_move_limit(const Battle *battle, const Battler *mon);
int bc_items_check(const Battle *battle);  // battle_init: BI_OK, BI_UNSUPPORTED_ITEM or BI_ITEMS_NORMALIZED
void bc_items_begin_battle(Battle *battle, EventLog *log);  // EV_ITEMS_NORMALIZED
// The duration of a weather or terrain the Pokemon at `source` sets: its
// item's WEATHER_TURNS / TERRAIN_TURNS record for `bit`, if the effect has a
// limited duration (1..15); the rules (no holder) never get one.
uint8_t bc_item_field_turns(const Battle *battle, Position source, uint8_t record_kind, uint8_t bit, uint8_t turns);
// V18: the BITEM_HP records of the item at `position` for one BITIME_* timing.
void bc_item_hp(Battle *battle, Position position, uint8_t timing, EventLog *log);
// V19 consumable items (docs/items.md 12). Each runs only on a V19 request
// with items simulated and a record of its kind; it acts at most once per
// item (BIREC_CONSUMED uses the item up).
bool bc_items_consumable(const Battle *battle);  // V19 rules: item checks, two-phase spread hits
bool bc_item_hp_check(Battle *battle, Position position, EventLog *log);      // BITIME_HP_THRESHOLD
bool bc_item_status_check(Battle *battle, Position position, EventLog *log);  // BITIME_STATUS
// A lethal hit at full HP: the HP loss that leaves 1 HP (*endured set), or `amount`.
uint16_t bc_item_endure(const Battle *battle, Position target, uint16_t amount, bool *endured);
void bc_item_endured(Battle *battle, Position target, EventLog *log);  // EV_ITEM_ENDURE, then the use
void bc_item_on_entry(Battle *battle, Position position, EventLog *log);  // status, then HP check
// What a move's end gives the user's after-move item record (V20, V21): the
// Pokemon that started the move (NULL: no move reached its end, nothing acts),
// whether the move landed on a target, a substitute included (Life Orb), and
// the HP the move took from every target and substitute (MoveContext.lost:
// every hit, the ally's included, at most the HP each had; Shell Bell).
// V23: what the move did to the Pokemon at each target position, kept apart
// because the items read different parts (docs/weakness-policy.md 15.3):
//   body       a strike hit the Pokemon itself (the reference's
//              damagedByAttack): true even if it lost no HP (Sturdy at 1 max HP)
//   substitute a strike hit its substitute instead
//   hp_lost    the HP the Pokemon itself lost, without its substitute's
// Whether it fainted is its own state (mon->fainted); mon is the Pokemon that
// was hit, which a forced switch may have replaced by the move's end.
typedef struct {
    const Battler *mon;
    bool body, substitute;
    unsigned hp_lost;
} BcTargetHit;
struct BcMoveEnd {
    const Battler *origin;
    bool landed;
    unsigned lost;
    uint8_t category;  // V23: BCAT_* of the move that ran (Struggle: physical)
    BcTargetHit target[2][BC_MAX_ACTIVE];
};
// The end of an action (the reference's move end): the actor's checks (once),
// every other Pokemon's HP check, the user's after-move record (`end`: NULL,
// or no origin, when no move reached its end), then every Pokemon's checks,
// in battler order.
void bc_items_actor_check(Battle *battle, Position actor, EventLog *log);
void bc_items_after_action(Battle *battle, Position actor, bool actor_checked, const BcMoveEnd *end, EventLog *log);
// V20 (docs/items.md 14, 15.4) and V21 (docs/shell-bell.md): once after a move
// end->origin used from `user`, called by bc_items_after_action after Moxie
// and the other Pokemon's HP berries, before a pivot's switch, if the origin
// still stands there: its BITIME_AFTER_MOVE record, Life Orb's loss if the
// move landed, Shell Bell's heal if the move took HP.
void bc_item_after_move(Battle *battle, Position user, const BcMoveEnd *end, EventLog *log);
// V22 (docs/rocky-helmet.md): after a strike of a contact move that took HP
// from the holder at `holder` itself (not its substitute), after the holder's
// contact abilities: its BITIME_CONTACT_HIT record takes the attacker's max HP
// / divisor (at least 1) if the attacker still stands; the holder may have
// fainted. One EV_ITEM_DAMAGE with user = the holder, target = the attacker.
void bc_item_contact_hit(Battle *battle, Position attacker, Position holder, const BattleMove *move, EventLog *log);
// V23 (docs/weakness-policy.md): after a strike that hit the Pokemon at
// `holder` itself, at the point of bc_item_contact_hit: its BITIME_TARGET_HIT
// record (Weakness Policy) if the strike was super effective (`effectiveness`
// in quarters, above 4) and it still stands. The other timing,
// BITIME_MOVE_DAMAGED (Kee, Maranga), runs inside bc_items_after_action.
void bc_item_target_hit(Battle *battle, Position holder, uint8_t effectiveness, EventLog *log);

// Ability hooks (battle_abilities.c, docs/abilities.md). All are inert unless
// the request is V11+ without RULE_IGNORE_ABILITIES. An ability is a list of
// hooks; a lookup returns a hook whose holder conditions (status, state) hold.
bool bc_abilities_enabled(const Battle *battle);
const BattleAbilityHook *bc_ability(const Battle *battle, const Battler *mon, uint8_t kind);
const BattleAbilityHook *bc_ability_next(const Battle *battle, const Battler *mon, uint8_t kind,
                                         const BattleAbilityHook *previous);
bool bc_ability_unsupported(const Battle *battle, uint8_t side, uint8_t index);
void bc_ability_event(const Battle *battle, EventLog *log, Position holder, Position target,
                      const BattleAbilityHook *hook);
void bc_ability_block(const Battle *battle, EventLog *log, Position holder, Position source,
                      const BattleAbilityHook *hook);
// Damage calculation (per hit). The multipliers of moves and abilities run
// through bc_modify (battle_modifiers.c); these are the remaining special rules.
bool bc_ability_ignores_burn(const Battle *battle, const Battler *attacker);
unsigned bc_ability_stab(const Battle *battle, const Battler *attacker);  // percent
unsigned bc_ability_type_factor(const Battle *battle, const Battler *attacker, uint8_t move_type,
                                uint8_t defend_type, unsigned factor);
uint16_t bc_ability_endure(const Battle *battle, Position target, uint16_t amount, bool *endured);
// Per target, before the substitute and accuracy: true if the move stops here.
bool bc_ability_blocks_move(Battle *battle, Position user, Position target, const BattleMove *move, bool typeless,
                            uint16_t move_id, EventLog *log);
bool bc_ability_sure_hit(const Battle *battle, Position user, Position target);
unsigned bc_ability_accuracy(const Battle *battle, Position user, unsigned accuracy);
bool bc_ability_ignores_evasion(const Battle *battle, Position user);
bool bc_ability_passes_substitute(const Battle *battle, Position user);
// Effect level (inside the effect handlers, at the effect's own unit).
unsigned bc_ability_chance(const Battle *battle, Position user, unsigned chance);
bool bc_ability_shields(const Battle *battle, Position target);
const BattleAbilityHook *bc_ability_status_immunity(const Battle *battle, Position target, uint8_t status);
const BattleAbilityHook *bc_ability_volatile_immunity(const Battle *battle, Position target, uint8_t bit);
const BattleAbilityHook *bc_ability_drop_immunity(const Battle *battle, Position target, uint8_t stat);
bool bc_ability_no_recoil(const Battle *battle, Position user);
// Right after `holder` got a major status from `source` (Synchronize).
void bc_ability_status_set(Battle *battle, Position source, Position holder, uint8_t status, uint16_t move_id,
                           EventLog *log);
// After a move (after recoil): Moxie, with the number of Pokemon it knocked out.
void bc_ability_after_move(Battle *battle, Position user, unsigned knocked_out, EventLog *log);
// Per hit that struck the holder itself.
void bc_ability_contact(Battle *battle, Position user, Position target, const BattleMove *move, uint16_t move_id,
                        EventLog *log);
// Entry (every send-out and the battle start), end of turn, battle start notices.
void bc_ability_on_entry(Battle *battle, Position position, EventLog *log);
void bc_ability_end_turn(Battle *battle, Position position, EventLog *log);
void bc_ability_end_turn_cure(Battle *battle, Position position, EventLog *log);
void bc_ability_begin_battle(Battle *battle, EventLog *log);
// V15 weather hooks of a Pokemon (NULL if none applies).
bool bc_ability_suppresses_weather(const Battle *battle, const Battler *mon);
bool bc_ability_ungrounded(const Battle *battle, const Battler *mon);  // V16 (Levitate)
const BattleAbilityHook *bc_ability_weather_immunity(const Battle *battle, const Battler *mon, uint8_t kind);
const BattleAbilityHook *bc_ability_weather_residual(const Battle *battle, const Battler *mon, uint8_t kind);
#endif
