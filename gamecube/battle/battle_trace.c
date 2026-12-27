// Trace equivalence tool for the battle core (docs/rule-poc.md).
//
// Builds a fixed corpus of V12 requests (every V12 damage modifier kind,
// unusual hook combinations, statuses, spread and multi-hit moves, all four
// formats), encodes and decodes each one, plays it with the AI on both
// sides and prints one line per battle: a hash of the encoded request, of
// every event in order (all fields), and of the final state and RNG.
// Building the same file against two versions of the core and comparing the
// output shows that a refactoring left V12 battles unchanged.
//
//   cc -std=c11 -O2 -Iprotocol -Igamecube/battle protocol/*.c gamecube/battle/battle_*.c
//      (without battle_test.c) -o build/battle-trace
//   build/battle-trace [version] > trace.txt     (version 12 by default; 13 and 14 relabel the same data)
// Version 11 keeps of each ability only what its one flagless hook can carry
// (M4-B1c-3c; before that the V11 run stopped at the first request it could
// not encode, so the "V11 trace" of older records compared no battle). The
// corpus has no held items: items are covered by battle_test and tools/*.sh.
//
// Version 15 adds weather to the same corpus (field rules, weather abilities
// and moves drawn after the V12 data, so 12 to 14 are unchanged): the V15
// fingerprint later milestones keep (docs/weather.md).
//
// Feature corpora (M4-B1d-0a): `battle-trace -feature NAME [version]` plays
// the same corpus with one later feature added and made to act: terrain (V16),
// items17 (V17 type-boost and weather-turn items), items18 (Leftovers, Black
// Sludge), items19 (Sitrus, Oran, Lum, Focus Sash), lifeorb (V20), shellbell
// (V21), helmet (V22), hitstat (V23: Weakness Policy, Kee and Maranga Berry).
// e7 (V24) and e8 (V26: the recovery moves; build with -DBATTLE_DEVELOPMENT).
// A feature is never built into a version before it (exit 2), and each line
// counts the feature's own events (feat=), so a corpus where the feature never
// acts is visible. The default corpus is unchanged by this code.
//
// Every line carries v= (the request version) and the summary line the
// planned, started and completed battles (tools/regression-audit.sh checks them).
//
// It uses only the public core API and the protocol records, so the same
// source builds against older trees.

#include "battle_core.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { T_NORMAL, T_FIRE, T_WATER, T_GHOST, T_ELECTRIC, T_GRASS, NTYPES };

static uint32_t lcg;
static unsigned rnd(unsigned n) {
    lcg = lcg * 1103515245u + 12345u;
    return (lcg >> 16) % n;
}

static uint32_t fnv(uint32_t h, const void *data, unsigned n) {
    const uint8_t *p = data;
    for (unsigned i = 0; i < n; ++i) h = (h ^ p[i]) * 16777619u;
    return h;
}
#define MIX(h, v) do { const uint32_t mix_v = (uint32_t)(v); h = fnv(h, &mix_v, sizeof mix_v); } while (0)

static BattleAbilityHook hk(uint8_t kind, uint8_t arg0, int8_t arg1, uint8_t arg2, uint8_t num, uint8_t den,
                            uint8_t percent, uint8_t flags) {
    BattleAbilityHook h;
    memset(&h, 0, sizeof h);
    h.kind = kind;
    h.arg0 = arg0;
    h.arg1 = arg1;
    h.arg2 = arg2;
    h.chance = num;
    h.chance_den = den;
    h.percent = percent;
    h.flags = flags;
    return h;
}

// V12 abilities: the damage modifier kinds alone and in combinations a
// refactoring could reorder (first-only kinds, two hooks of a kind, flags).
static BattleAbility ability(unsigned which) {
    BattleAbility a;
    memset(&a, 0, sizeof a);
    a.cls = BACLASS_HOOKS;
    a.source = (uint16_t)(100 + which);
#define H(...) a.hooks[a.count++] = hk(__VA_ARGS__)
    switch (which) {
    case 0: a.cls = BACLASS_NONE; break;
    case 1: a.cls = BACLASS_UNSUPPORTED; break;
    case 2: H(BABIL_ATTACK_MULT, BCAT_PHYSICAL, 0, 0, 0, 0, 200, 0); break;                     // Huge Power
    case 3: H(BABIL_ATTACK_MULT, BCAT_PHYSICAL, 0, 0, 0, 0, 150, BAHF_REQUIRES_STATUS);         // Guts
            H(BABIL_IGNORE_BURN, 0, 0, 0, 0, 0, 0, 0); break;
    case 4: H(BABIL_ABSORB_STATE, T_FIRE, 0, 0, 0, 0, 0, BAHF_NOT_FROZEN);                       // Flash Fire
            H(BABIL_ATTACK_MULT, 0, 0, T_FIRE, 0, 0, 150, BAHF_REQUIRES_STATE | BAHF_TYPE_FILTER); break;
    case 5: H(BABIL_PINCH, T_FIRE, 0, 3, 0, 0, 150, 0); break;                                   // Blaze
    case 6: H(BABIL_PINCH, T_WATER, 0, 2, 0, 0, 150, 0); break;
    case 7: H(BABIL_LOW_POWER, 60, 0, 0, 0, 0, 150, 0); break;                                   // Technician
    case 8: H(BABIL_RESIST, T_FIRE, 0, T_WATER, 0, 0, 50, BAHF_BREAKABLE); break;                // Thick Fat
    case 9: H(BABIL_RESIST, T_ELECTRIC, 0, BABIL_NO_TYPE, 0, 0, 50, 0); break;
    case 10: H(BABIL_DEFENSE_MULT, BCAT_PHYSICAL, 0, 0, 0, 0, 150, BAHF_REQUIRES_STATUS); break; // Marvel Scale
    case 11: H(BABIL_DEFENSE_MULT, BCAT_SPECIAL, 0, 0, 0, 0, 200, 0); break;
    case 12: H(BABIL_STAB_MULT, 0, 0, 0, 0, 0, 200, 0); break;                                   // Adaptability
    // Combinations: several kinds and their order within one stage.
    case 13: H(BABIL_PINCH, T_NORMAL, 0, 2, 0, 0, 150, 0);
             H(BABIL_ATTACK_MULT, 0, 0, 0, 0, 0, 130, 0);
             H(BABIL_ATTACK_MULT, BCAT_SPECIAL, 0, 0, 0, 0, 170, 0); break;
    case 14: H(BABIL_PINCH, T_GRASS, 0, 2, 0, 0, 150, 0);
             H(BABIL_PINCH, T_NORMAL, 0, 2, 0, 0, 200, 0); break;                                // first PINCH only
    case 15: H(BABIL_LOW_POWER, 50, 0, 0, 0, 0, 150, 0);
             H(BABIL_LOW_POWER, 90, 0, 0, 0, 0, 133, 0); break;                                  // first LOW_POWER only
    case 16: H(BABIL_RESIST, T_GRASS, 0, BABIL_NO_TYPE, 0, 0, 50, 0);
             H(BABIL_RESIST, T_NORMAL, 0, BABIL_NO_TYPE, 0, 0, 25, 0); break;                    // first RESIST only
    case 17: H(BABIL_DEFENSE_MULT, BCAT_PHYSICAL, 0, 0, 0, 0, 150, BAHF_REQUIRES_STATUS);
             H(BABIL_DEFENSE_MULT, BCAT_PHYSICAL, 0, 0, 0, 0, 133, 0);
             H(BABIL_RESIST, T_FIRE, 0, BABIL_NO_TYPE, 0, 0, 50, 0); break;
    case 18: H(BABIL_ATTACK_MULT, BCAT_PHYSICAL, 0, 0, 0, 0, 150, BAHF_REQUIRES_STATUS);
             H(BABIL_LOW_POWER, 60, 0, 0, 0, 0, 150, 0);
             H(BABIL_PINCH, T_NORMAL, 0, 3, 0, 0, 150, 0);
             H(BABIL_DEFENSE_MULT, BCAT_SPECIAL, 0, 0, 0, 0, 150, BAHF_REQUIRES_STATUS); break;
    case 19: H(BABIL_STURDY, 0, 0, 0, 0, 0, 0, 0);
             H(BABIL_ATTACK_MULT, BCAT_PHYSICAL, 0, 0, 0, 0, 200, 0); break;
    // Other hooks, so the modifier paths run next to everything else.
    case 20: H(BABIL_CONTACT_STATUS, BST_PARALYSIS, 0, 0, 30, 100, 0, 0); break;
    case 21: H(BABIL_CONTACT_DAMAGE, 0, 0, 8, 0, 0, 0, 0); break;
    case 22: H(BABIL_ENTRY_STAT, BSTAT_ATK, -1, BRANGE_ADJACENT_FOES, 0, 0, 0, 0); break;
    case 23: H(BABIL_END_TURN_STAT, BSTAT_SPE, 1, 0, 0, 0, 0, 0); break;
    case 24: H(BABIL_SECONDARY_CHANCE, 0, 0, 0, 0, 0, 200, 0); break;
    case 25: H(BABIL_TYPE_IMMUNE, T_ELECTRIC, 0, 0, 0, 0, 0, 0); break;
    case 26: H(BABIL_TYPE_PASS, T_NORMAL, 0, T_GHOST, 0, 0, 0, 0);
             H(BABIL_VOLATILE_IMMUNE, BABIL_VOL_INTIMIDATE, 0, 0, 0, 0, 0, 0); break;
    case 27: H(BABIL_KO_STAT, BSTAT_ATK, 1, 0, 0, 0, 0, 0); break;
    case 28: H(BABIL_END_TURN_CURE, 0xfe, 0, 0, 1, 3, 0, 0); break;
    case 29: H(BABIL_STATUS_MIRROR, 0x1e, 0, 0, 0, 0, 0, BAHF_TOXIC_TO_POISON); break;
    case 30: H(BABIL_ACCURACY, 0, 0, 0, 0, 0, 130, 0); break;
    default: H(BABIL_NO_GUARD, 0, 0, 0, 0, 0, 0, 0); break;
    }
#undef H
    return a;
}
#define ABILITY_KINDS 32

static BattleEffect fx(uint8_t kind, uint8_t who, uint8_t chance, uint8_t arg0, int8_t arg1, uint8_t arg2) {
    BattleEffect e;
    memset(&e, 0, sizeof e);
    e.kind = kind;
    e.who = who;
    e.chance = chance;
    e.arg0 = arg0;
    e.arg1 = arg1;
    e.arg2 = arg2;
    return e;
}

static BattleMove random_move(void) {
    BattleMove m;
    memset(&m, 0, sizeof m);
    m.accuracy = (uint8_t)(rnd(4) ? 100 : 85);
    m.target = BTARGET_SINGLE;
    m.type = (uint8_t)rnd(NTYPES);
    m.category = (uint8_t)(rnd(2) ? BCAT_PHYSICAL : BCAT_SPECIAL);
    m.power = (uint16_t)(20 + 5 * rnd(19));
#define PUSH(e) m.effects[m.effect_count++] = (e)
    switch (rnd(10)) {
    case 0:  // multi-hit contact
        m.category = BCAT_PHYSICAL;
        m.power = 25;
        m.move_flags = BMF_CONTACT;
        PUSH(fx(BEFF_DAMAGE, BWHO_TARGET, 0, 2, BHITS_2TO5_GEN5, 5));
        break;
    case 1:  // spread
        m.target = rnd(2) ? BTARGET_ALL_FOES : BTARGET_ALL_ADJACENT;
        PUSH(fx(BEFF_DAMAGE, BWHO_TARGET, 0, 1, 0, 1));
        break;
    case 2:  // secondary status
        PUSH(fx(BEFF_DAMAGE, BWHO_TARGET, 0, 1, 0, 1));
        PUSH(fx(BEFF_STATUS, BWHO_TARGET, 30, rnd(2) ? BST_BURN : BST_PARALYSIS, 0, 0));
        break;
    case 3:  // recoil
        m.category = BCAT_PHYSICAL;
        m.move_flags = BMF_CONTACT;
        PUSH(fx(BEFF_DAMAGE, BWHO_TARGET, 0, 1, 0, 1));
        PUSH(fx(BEFF_RECOIL, BWHO_USER, 0, 33, 0, 0));
        break;
    case 4: {  // status move
        static const uint8_t statuses[] = {BST_BURN, BST_PARALYSIS, BST_POISON, BST_SLEEP};
        m.category = BCAT_STATUS;
        m.power = 0;
        PUSH(fx(BEFF_STATUS, BWHO_TARGET, 0, statuses[rnd(4)], 0, 0));
        break;
    }
    case 5:  // self boost
        m.category = BCAT_STATUS;
        m.power = 0;
        m.target = BTARGET_SELF;
        m.type = T_NORMAL;
        PUSH(fx(BEFF_STAT, BWHO_USER, 0, rnd(2) ? BSTAT_ATK : BSTAT_SPA, 2, 0));
        break;
    case 6:  // Struggle-like typeless? no: a weak contact move for Technician
        m.category = BCAT_PHYSICAL;
        m.power = (uint16_t)(30 + 10 * rnd(5));
        m.move_flags = BMF_CONTACT;
        PUSH(fx(BEFF_DAMAGE, BWHO_TARGET, 0, 1, 0, 1));
        break;
    default:
        if (m.category == BCAT_PHYSICAL) m.move_flags = BMF_CONTACT;
        PUSH(fx(BEFF_DAMAGE, BWHO_TARGET, 0, 1, 0, 1));
        break;
    }
#undef PUSH
    assert(battle_move_effects_valid(&m));
    return m;
}

static void random_entry(BattleEntry *e, uint8_t slot, unsigned format, unsigned index) {
    memset(e, 0, sizeof *e);
    PokemonRecord *r = &e->record;
    r->version = PKMN_RECORD_VERSION;
    r->slot = slot;
    r->species = (uint16_t)(1 + rnd(380));
    r->level = (uint8_t)(20 + rnd(41));
    r->max_hp = (uint16_t)(40 + rnd(81));
    r->hp = rnd(3) ? r->max_hp : (uint16_t)(1 + rnd(r->max_hp));
    r->attack = (uint16_t)(30 + rnd(91));
    r->defense = (uint16_t)(30 + rnd(91));
    r->sp_attack = (uint16_t)(30 + rnd(91));
    r->sp_defense = (uint16_t)(30 + rnd(91));
    r->speed = (uint16_t)(30 + rnd(91));
    static const uint8_t statuses[] = {BST_NONE, BST_NONE, BST_NONE, BST_BURN, BST_PARALYSIS, BST_POISON};
    r->status = statuses[rnd(6)];
    memset(r->nickname, 0xff, sizeof r->nickname);
    e->mon.type_count = (uint8_t)(1 + rnd(2));
    e->mon.types[0] = (uint8_t)rnd(NTYPES);
    e->mon.types[1] = e->mon.type_count == 2 ? (uint8_t)rnd(NTYPES) : e->mon.types[0];
    for (unsigned m = 0; m < 4; ++m) {
        e->mon.moves[m] = random_move();
        r->moves[m] = (uint16_t)(1 + rnd(700));
        r->pp[m] = r->max_pp[m] = (uint8_t)(5 + rnd(20));
    }
    e->mon.ability = ability((rnd(ABILITY_KINDS) + format + index) % ABILITY_KINDS);
    r->ability = e->mon.ability.source;
    assert(battle_ability_valid(&e->mon.ability, NTYPES, BATTLE_REQUEST_VERSION_ABILITY_HOOKS));
}

#ifdef BATTLE_REQUEST_VERSION_WEATHER  // (absent when built against a tree before V15)
static BattleAbilityHook mod_hook(uint8_t stage, uint8_t percent, uint8_t k0, uint8_t a0, uint8_t k1, uint8_t a1) {
    BattleAbilityHook h;
    memset(&h, 0, sizeof h);
    h.kind = BABIL_MODIFIER;
    h.mod = (BattleModifier){stage, percent, {{k0, a0}, {k1, a1}}};
    return h;
}

static BattleModifier record(uint8_t stage, uint8_t percent, uint8_t k0, uint8_t a0, uint8_t k1, uint8_t a1) {
    return (BattleModifier){stage, percent, {{k0, a0}, {k1, a1}}};
}

#define WB(kind) BWEATHER_BIT(kind)
static BattleAbility weather_ability(unsigned which) {
    BattleAbility a;
    memset(&a, 0, sizeof a);
    a.cls = BACLASS_HOOKS;
    a.source = (uint16_t)(400 + which);
    const uint8_t kind = (uint8_t)(1 + which % BWEATHER_KINDS);
    switch (which % 8) {
    case 0: case 1: a.hooks[a.count++] = hk(BABIL_ENTRY_WEATHER, kind, 0, which & 2 ? 5 : BWEATHER_TURNS_KEEP, 0, 0, 0, 0); break;
    case 2: a.hooks[a.count++] = hk(BABIL_WEATHER_SUPPRESS, 0, 0, 0, 0, 0, 0, 0); break;
    case 3: a.hooks[a.count++] = mod_hook(BMOD_SPEED, 200, BPRED_WEATHER, WB(kind), 0, 0); break;
    case 4:
        a.hooks[a.count++] = hk(BABIL_WEATHER_IMMUNE, WB(BWEATHER_SANDSTORM), 0, 0, 0, 0, 0, 0);
        a.hooks[a.count++] = mod_hook(BATTLE_MODIFIER_STAGE(BMOD_ACCURACY, 0) | BMODF_DEFENDER, 80, BPRED_WEATHER,
                                      WB(BWEATHER_SANDSTORM), 0, 0);
        break;
    case 5: a.hooks[a.count++] = hk(BABIL_WEATHER_RESIDUAL, WB(kind), 1, 16, 0, 0, 0, BAHF_NOT_UNDERGROUND); break;
    case 6:
        a.hooks[a.count++] = mod_hook(BATTLE_MODIFIER_STAGE(BMOD_ATTACK, BCAT_SPECIAL), 150, BPRED_WEATHER,
                                      WB(BWEATHER_SUN), 0, 0);
        a.hooks[a.count++] = hk(BABIL_WEATHER_RESIDUAL, WB(BWEATHER_SUN), -1, 8, 0, 0, 0, 0);
        break;
    default:
        a.hooks[a.count++] = hk(BABIL_WEATHER_IMMUNE, WB(BWEATHER_SANDSTORM) | WB(BWEATHER_HAIL), 0, 0, 0, 0, 0, 0);
        a.hooks[a.count++] = mod_hook(BMOD_POWER, 130, BPRED_WEATHER, WB(BWEATHER_SANDSTORM), BPRED_MOVE_TYPE, T_GHOST);
        break;
    }
    return a;
}

static BattleMove weather_move(unsigned which) {
    BattleMove m;
    memset(&m, 0, sizeof m);
    const uint8_t kind = (uint8_t)(1 + which % BWEATHER_KINDS);
    m.target = BTARGET_SINGLE;
    switch (which % 4) {
    case 0:  // a weather move
        m.category = BCAT_STATUS;
        m.target = BTARGET_SELF;
        m.effects[m.effect_count++] = fx(BEFF_WEATHER, BWHO_USER, 0, kind, 0, 5);
        break;
    case 1:  // Thunder-like: sure hit in rain, 50 in sun
        m.power = 110;
        m.type = T_ELECTRIC;
        m.category = BCAT_SPECIAL;
        m.accuracy = 70;
        m.effects[m.effect_count++] = fx(BEFF_DAMAGE, BWHO_TARGET, 0, 1, 0, 1);
        m.effects[m.effect_count++] = fx(BEFF_WEATHER_ACCURACY, 0, 0, WB(BWEATHER_RAIN), 0, 0);
        m.effects[m.effect_count++] = fx(BEFF_WEATHER_ACCURACY, 0, 0, WB(BWEATHER_SUN), 0, 50);
        break;
    case 2:  // Weather Ball
        m.power = 50;
        m.category = BCAT_SPECIAL;
        m.accuracy = 100;
        m.effects[m.effect_count++] = fx(BEFF_DAMAGE, BWHO_TARGET, 0, 1, 0, 1);
        m.effects[m.effect_count++] = fx(BEFF_WEATHER_TYPE, 0, 0, WB(BWEATHER_SUN), 0, T_FIRE);
        m.effects[m.effect_count++] = fx(BEFF_WEATHER_TYPE, 0, 0, WB(BWEATHER_RAIN), 0, T_WATER);
        m.effects[m.effect_count] = (BattleEffect){.kind = BEFF_MODIFIER};
        m.effects[m.effect_count++].mod = record(BMOD_BASE_POWER, 200, BPRED_WEATHER, BWEATHER_ALL, 0, 0);
        break;
    default:  // Solar Beam
        m.power = 120;
        m.type = T_GRASS;
        m.category = BCAT_SPECIAL;
        m.accuracy = 100;
        m.effects[m.effect_count++] = fx(BEFF_CHARGE, BWHO_USER, 0, BSEMI_NONE, 0, WB(BWEATHER_SUN));
        m.effects[m.effect_count++] = fx(BEFF_DAMAGE, BWHO_TARGET, 0, 1, 0, 1);
        m.effects[m.effect_count] = (BattleEffect){.kind = BEFF_MODIFIER};
        m.effects[m.effect_count++].mod = record(BMOD_POWER, 50, BPRED_WEATHER, BWEATHER_ALL & ~WB(BWEATHER_SUN), 0, 0);
        break;
    }
    assert(battle_move_effects_valid_for(&m, BATTLE_REQUEST_VERSION_WEATHER));
    return m;
}

// The V15 additions, drawn after the V12 data.
static void add_weather(BattleRequest *r, uint32_t seed) {
    BattleFieldRules *f = &r->field;
    memset(f, 0, sizeof *f);
    for (unsigned k = 0; k < BWEATHER_KINDS; ++k)
        memset(f->weather[k].immune_types, BABIL_NO_TYPE, sizeof f->weather[k].immune_types);
    f->weather[BWEATHER_SUN - 1].flags = BWKF_NO_FREEZE;
    f->weather[BWEATHER_SANDSTORM - 1] = (BattleWeatherKindRules){16, BWKF_UNDERGROUND_SAFE,
                                                                   {T_GHOST, BABIL_NO_TYPE, BABIL_NO_TYPE}};
    f->weather[BWEATHER_HAIL - 1] = (BattleWeatherKindRules){16, BWKF_UNDERGROUND_SAFE,
                                                              {T_WATER, BABIL_NO_TYPE, BABIL_NO_TYPE}};
    const BattleModifier records[] = {
        record(BMOD_WEATHER, 150, BPRED_WEATHER, WB(BWEATHER_SUN), BPRED_MOVE_TYPE, T_FIRE),
        record(BMOD_WEATHER, 50, BPRED_WEATHER, WB(BWEATHER_SUN), BPRED_MOVE_TYPE, T_WATER),
        record(BMOD_WEATHER, 150, BPRED_WEATHER, WB(BWEATHER_RAIN), BPRED_MOVE_TYPE, T_WATER),
        record(BMOD_WEATHER, 50, BPRED_WEATHER, WB(BWEATHER_RAIN), BPRED_MOVE_TYPE, T_FIRE),
        record(BATTLE_MODIFIER_STAGE(BMOD_DEFENSE, BCAT_SPECIAL), 150, BPRED_WEATHER, WB(BWEATHER_SANDSTORM),
               BPRED_HAS_TYPE | BPRED_DEFENDER, T_GHOST),
        record(BATTLE_MODIFIER_STAGE(BMOD_DEFENSE, BCAT_PHYSICAL), 150, BPRED_WEATHER, WB(BWEATHER_SNOW),
               BPRED_HAS_TYPE | BPRED_DEFENDER, T_WATER),
    };
    f->modifier_count = sizeof records / sizeof *records;
    for (unsigned i = 0; i < f->modifier_count; ++i) f->modifiers[i] = records[i];
    if (seed % 5 == 0) {
        f->start_weather = (uint8_t)(1 + rnd(BWEATHER_KINDS));
        f->start_turns = (uint8_t)rnd(6);
    }
    for (unsigned side = 0; side < 2; ++side) {
        BattleEntry *e = side ? r->opponent : r->player;
        const unsigned count = side ? r->opponent_count : r->player_count;
        for (unsigned i = 0; i < count; ++i) {
            if (rnd(2)) {
                e[i].mon.ability = weather_ability(rnd(64));
                e[i].record.ability = e[i].mon.ability.source;
                assert(battle_ability_valid(&e[i].mon.ability, NTYPES, BATTLE_REQUEST_VERSION_WEATHER));
            }
            if (rnd(2)) e[i].mon.moves[3] = weather_move(rnd(64));
        }
    }
    r->rules |= (uint16_t)(seed % 7 == 0 ? RULE_STRICT_MOVES : 0);
}
#undef WB
#endif

// ------------------------------------------------------------- feature corpora
enum { F_NONE, F_TERRAIN, F_ITEMS17, F_ITEMS18, F_ITEMS19, F_LIFE_ORB, F_SHELL_BELL, F_HELMET, F_HIT_STAT, F_E7, F_E8, F_E8_SLEEP, F_COUNT };
static const struct { const char *name; uint8_t since; } features[F_COUNT] = {
    {"none", 11}, {"terrain", 16}, {"items17", 17}, {"items18", 18}, {"items19", 19},
    {"lifeorb", 20}, {"shellbell", 21}, {"helmet", 22}, {"hitstat", 23}, {"e7", 24}, {"e8", 26}, {"e8sleep", 26},
};
static unsigned feature;

#if defined(BATTLE_REQUEST_VERSION_TERRAIN)
static BattleModifier fmodr(uint8_t stage, uint8_t percent, uint8_t k0, uint8_t a0, uint8_t k1, uint8_t a1) {
    return (BattleModifier){stage, percent, {{k0, a0}, {k1, a1}}};
}

static void add_terrain(BattleRequest *r, uint32_t seed) {
    BattleTerrainRules *t = &r->terrain;
    memset(t, 0, sizeof *t);
    t->airborne_type = BABIL_NO_TYPE;
    t->terrain[BTERRAIN_ELECTRIC - 1].flags = BTKF_NO_SLEEP;
    t->terrain[BTERRAIN_GRASSY - 1].heal_divisor = 16;
    t->terrain[BTERRAIN_MISTY - 1].flags = BTKF_NO_STATUS | BTKF_NO_CONFUSION;
    t->terrain[BTERRAIN_PSYCHIC - 1].flags = BTKF_BLOCK_PRIORITY;
    const BattleModifier records[] = {
        fmodr(BMOD_POWER, 130, BPRED_ON_TERRAIN, BTERRAIN_BIT(BTERRAIN_GRASSY), BPRED_MOVE_TYPE, T_GRASS),
        fmodr(BMOD_POWER, 130, BPRED_ON_TERRAIN, BTERRAIN_BIT(BTERRAIN_ELECTRIC), BPRED_MOVE_TYPE, T_ELECTRIC),
        fmodr(BMOD_POWER, 50, BPRED_ON_TERRAIN | BPRED_DEFENDER, BTERRAIN_BIT(BTERRAIN_MISTY), BPRED_MOVE_TYPE, T_GHOST),
    };
    t->modifier_count = sizeof records / sizeof *records;
    for (unsigned i = 0; i < t->modifier_count; ++i) t->modifiers[i] = records[i];
    if (seed % 3 == 0) {
        t->start_terrain = (uint8_t)(1 + rnd(BTERRAIN_KINDS));
        t->start_turns = (uint8_t)rnd(6);
    }
    for (unsigned side = 0; side < 2; ++side) {
        BattleEntry *e = side ? r->opponent : r->player;
        const unsigned count = side ? r->opponent_count : r->player_count;
        for (unsigned i = 0; i < count; ++i)
            if (rnd(3) == 0) {
                BattleAbility *a = &e[i].mon.ability;
                memset(a, 0, sizeof *a);
                a->cls = BACLASS_HOOKS;
                a->source = (uint16_t)(500 + rnd(4));
                a->hooks[a->count++] = hk(BABIL_ENTRY_TERRAIN, (uint8_t)(1 + a->source - 500), 0, 5, 0, 0, 0, 0);
                e[i].record.ability = a->source;
                assert(battle_ability_valid(a, NTYPES, r->version));
            }
    }
}
#endif

#if defined(BATTLE_REQUEST_VERSION_ITEMS)
static BattleItemRecord hp_rec(uint8_t timing, uint8_t op, uint8_t divisor, uint8_t pred, uint8_t arg, uint8_t flags) {
    BattleItemRecord x = {.kind = BITEM_HP, .flags = flags};
    x.hp.timing = timing;
    x.hp.op = op;
    x.hp.divisor = divisor;
    x.hp.pred = (BattlePredicate){pred, arg};
    return x;
}

// One item of the feature (ids are the Frontier build's, names only).
static BattleItem feature_item(unsigned which) {
    BattleItem it = {.cls = BICLASS_RECORDS, .count = 1};
    BattleItemRecord *x = it.records;
    switch (feature) {
    case F_ITEMS17:
        if (which % 3 == 2) {  // Damp Rock / Heat Rock shape: a weather the holder sets lasts 8 turns
            it.source = 285;
            *x = (BattleItemRecord){.kind = BITEM_WEATHER_TURNS, .arg0 = BWEATHER_ALL, .arg2 = 8};
        } else {               // Charcoal / Mystic Water shape
            static const uint8_t types[] = {T_FIRE, T_WATER, T_GRASS, T_ELECTRIC, T_NORMAL, T_GHOST};
            it.source = (uint16_t)(205 + which % 6);
            *x = (BattleItemRecord){.kind = BITEM_MODIFIER,
                                    .mod = fmodr(BMOD_POWER, 120, BPRED_MOVE_TYPE, types[which % 6], 0, 0)};
        }
        break;
#if defined(BATTLE_REQUEST_VERSION_END_TURN_ITEMS)
    case F_ITEMS18:
        it.source = which & 1 ? 487 : 472;  // Black Sludge (heals Ghost here) / Leftovers
        *x = hp_rec(BITIME_END_TURN, BIHP_HEAL, 16, which & 1 ? BPRED_HAS_TYPE : BPRED_NONE, which & 1 ? T_GHOST : 0, 0);
        if (which & 1) {
            it.count = 2;
            x[1] = hp_rec(BITIME_END_TURN, BIHP_DAMAGE, 8, BPRED_NONE, 0, 0);
        }
        break;
#endif
#if defined(BATTLE_REQUEST_VERSION_CONSUMABLE_ITEMS)
    case F_ITEMS19:
        switch (which % 4) {
        case 0: it.source = 523; *x = hp_rec(BITIME_HP_THRESHOLD, BIHP_HEAL, 4, BPRED_HP_AT_MOST, 2, BIREC_CONSUMED); break;
        case 1: it.source = 520; *x = hp_rec(BITIME_HP_THRESHOLD, BIHP_HEAL_FIXED, 10, BPRED_HP_AT_MOST, 2, BIREC_CONSUMED); break;
        case 2:
            it.source = 522;
            *x = (BattleItemRecord){.kind = BITEM_CURE, .flags = BIREC_CONSUMED};
            x->cure.timing = BITIME_STATUS;
            x->cure.status = 0xfe;
            x->cure.volatiles = BIVOL_CONFUSION;
            break;
        default:
            it.source = 481;
            *x = (BattleItemRecord){.kind = BITEM_ENDURE, .flags = BIREC_CONSUMED};
            x->endure.timing = BITIME_LETHAL_HIT;
            x->endure.condition = BIEND_FULL_HP;
            break;
        }
        break;
#endif
#if defined(BATTLE_REQUEST_VERSION_MOVE_ITEMS)
    case F_LIFE_ORB:
        it.source = 270;
        it.count = 2;
        x[0] = (BattleItemRecord){.kind = BITEM_MODIFIER, .mod = fmodr(BMOD_FINAL | BMOD_FLOORED, 130, 0, 0, 0, 0)};
        x[1] = hp_rec(BITIME_AFTER_MOVE, BIHP_DAMAGE, 10, BPRED_NONE, 0, 0);
        break;
#endif
#if defined(BATTLE_REQUEST_VERSION_AFTER_MOVE_HEAL)
    case F_SHELL_BELL:
        it.source = 253;
        *x = hp_rec(BITIME_AFTER_MOVE, BIHP_HEAL_DEALT, 8, BPRED_NONE, 0, 0);
        break;
#endif
#if defined(BATTLE_REQUEST_VERSION_ON_HIT_ITEMS)
    case F_HELMET:
        it.source = 540;
        *x = hp_rec(BITIME_CONTACT_HIT, BIHP_DAMAGE_ATTACKER, 6, BPRED_NONE, 0, 0);
        break;
#endif
#if defined(BATTLE_REQUEST_VERSION_HIT_STAT_ITEMS)
    case F_HIT_STAT:
        *x = (BattleItemRecord){.kind = BITEM_STAGE, .flags = BIREC_CONSUMED};
        if (which % 3 == 0) {
            it.source = 502;  // Weakness Policy
            x->stage.timing = BITIME_TARGET_HIT;
            x->stage.condition = BISTG_SUPER_EFFECTIVE;
            x->stage.stats = (1u << BSTAT_ATK) | (1u << BSTAT_SPA);
            x->stage.delta = 2;
            x->stage.rule = BISTG_ALWAYS;
        } else {
            const bool kee = which % 3 == 1;
            it.source = kee ? 579 : 580;
            x->stage.timing = BITIME_MOVE_DAMAGED;
            x->stage.condition = BISTG_MOVE_CATEGORY;
            x->stage.arg = kee ? BCAT_PHYSICAL : BCAT_SPECIAL;
            x->stage.stats = (uint8_t)(1u << (kee ? BSTAT_DEF : BSTAT_SPD));
            x->stage.delta = 1;
            x->stage.rule = BISTG_NEEDS_ROOM;
        }
        break;
#endif
#if defined(BATTLE_REQUEST_VERSION_ACTION_LIMITS)
    case F_E7: {  // V24: Choice Band / Specs / Scarf, Assault Vest (the four measured pairs)
        static const uint16_t ids[] = {442, 443, 444, 503};
        const unsigned k = which % 4;
        static const uint8_t stages[] = {BATTLE_MODIFIER_STAGE(BMOD_ATTACK, BCAT_PHYSICAL),
                                         BATTLE_MODIFIER_STAGE(BMOD_ATTACK, BCAT_SPECIAL),
                                         BATTLE_MODIFIER_STAGE(BMOD_SPEED, 0),
                                         BATTLE_MODIFIER_STAGE(BMOD_DEFENSE, BCAT_SPECIAL) | BMODF_DEFENDER};
        it.source = ids[k];
        it.count = 2;
        x[0] = (BattleItemRecord){.kind = BITEM_MODIFIER, .mod = fmodr(stages[k], 150, 0, 0, 0, 0)};
        x[1] = (BattleItemRecord){.kind = BITEM_MOVE_LIMIT, .arg0 = k == 3 ? BIML_NO_STATUS_MOVES : BIML_CHOICE_LOCK};
        break;
    }
#endif
#if defined(BATTLE_REQUEST_VERSION_RECOVERY)
    case F_E8: {  // V26: the HP items of V18 to V22 beside the recovery moves
        static const uint8_t from[] = {F_ITEMS18, F_ITEMS19, F_LIFE_ORB, F_SHELL_BELL, F_HELMET};
        feature = from[rnd(5)];
        it = feature_item(which);
        feature = F_E8;
        break;
    }
    case F_E8_SLEEP: {  // V26: the action-limit items and the HP items beside Rest and Sleep Talk
        static const uint8_t from[] = {F_E7, F_ITEMS18, F_ITEMS19, F_E7};
        feature = from[rnd(4)];
        it = feature_item(which);
        feature = F_E8_SLEEP;
        break;
    }
#endif
    default:
        it.cls = BICLASS_NONE;
        it.count = 0;
        break;
    }
    return it;
}

static void add_items(BattleRequest *r) {
    r->rules &= (uint16_t)~RULE_IGNORE_ITEMS;
    for (unsigned side = 0; side < 2; ++side) {
        BattleEntry *e = side ? r->opponent : r->player;
        const unsigned count = side ? r->opponent_count : r->player_count;
        for (unsigned i = 0; i < count; ++i) {
            if (rnd(4) == 0) continue;  // some hold nothing
            e[i].mon.item = feature_item(rnd(12));
            e[i].record.held_item = e[i].mon.item.source;
            assert(battle_item_valid(&e[i].mon.item, e[i].record.held_item, NTYPES, r->version));
        }
    }
}
#endif

#if defined(BATTLE_REQUEST_VERSION_ACTION_LIMITS)
// V24: Taunt, Encore, Disable, Torment as the exporter writes them (docs/b1d-e7-design.md 14.2).
static BattleMove limit_move(uint8_t kind) {
    static const uint8_t turns[] = {0, 4, 4, 4, 0};
    static const int8_t unacted[] = {0, -1, -1, 0, 0};
    BattleMove m;
    memset(&m, 0, sizeof m);
    m.category = BCAT_STATUS;
    m.target = BTARGET_SINGLE;
    m.type = T_NORMAL;
    m.accuracy = 100;
    m.effects[m.effect_count++] = fx(BEFF_LIMIT, BWHO_TARGET, 0, kind, unacted[kind], turns[kind]);
    assert(battle_move_effects_valid(&m));
    return m;
}

static void add_limits(BattleRequest *r) {
    for (unsigned side = 0; side < 2; ++side) {
        BattleEntry *e = side ? r->opponent : r->player;
        const unsigned count = side ? r->opponent_count : r->player_count;
        for (unsigned i = 0; i < count; ++i) {
            if (rnd(3) == 0) continue;
            const unsigned slot = 2 + rnd(2);
            e[i].mon.moves[slot] = limit_move((uint8_t)(BLIMIT_TAUNT + rnd(4)));
            if (rnd(5) == 0) e[i].mon.moves[rnd(2)].move_flags |= BMF_NO_ENCORE;
        }
    }
}
#endif

#if defined(BATTLE_REQUEST_VERSION_RECOVERY)
// V26 (first half): Roost, Wish, Pain Split, Strength Sap, Leech Seed as the
// exporter writes them (docs/b1i-e8-first-half.md 4). Ghost stands for Flying.
static BattleMove recovery_move(unsigned which) {
    BattleMove m;
    memset(&m, 0, sizeof m);
    m.category = BCAT_STATUS;
    m.target = which < 2 ? BTARGET_SELF : BTARGET_SINGLE;
    m.type = T_NORMAL;
    m.accuracy = which < 3 ? 0 : which == 3 ? 100 : 90;
    switch (which) {
    case 0:
        m.effects[m.effect_count++] = fx(BEFF_HEAL, BWHO_USER, 0, 1, 0, 2);
        m.effects[m.effect_count++] = fx(BEFF_ROOST, BWHO_USER, 0, T_GHOST, 0, T_NORMAL);
        break;
    case 1: m.effects[m.effect_count++] = fx(BEFF_WISH, BWHO_USER, 0, 1, 2, 2); break;
    case 2: m.effects[m.effect_count++] = fx(BEFF_PAIN_SPLIT, BWHO_TARGET, 0, 0, 0, 0); break;
    case 3:
        m.effects[m.effect_count++] = fx(BEFF_STAT_HEAL, BWHO_USER, 0, BSTAT_ATK, 0, 0);
        m.effects[m.effect_count++] = fx(BEFF_STAT, BWHO_TARGET, 0, BSTAT_ATK, -1, 0);
        break;
    default: m.effects[m.effect_count++] = fx(BEFF_SEED, BWHO_TARGET, 0, T_GRASS, 0, 8); break;
    }
    assert(battle_move_effects_valid_for(&m, BATTLE_REQUEST_VERSION_RECOVERY));
    return m;
}

static const uint16_t recovery_ids[] = {355, 273, 220, 631, 73};

static void add_recovery(BattleRequest *r) {
    for (unsigned side = 0; side < 2; ++side) {
        BattleEntry *e = side ? r->opponent : r->player;
        const unsigned count = side ? r->opponent_count : r->player_count;
        for (unsigned i = 0; i < count; ++i) {
            const unsigned which = rnd(5);
            e[i].mon.moves[2] = recovery_move(which);
            e[i].record.moves[2] = recovery_ids[which];
            if (rnd(2) == 0) {
                const unsigned second = (which + 1 + rnd(4)) % 5;
                e[i].mon.moves[3] = recovery_move(second);
                e[i].record.moves[3] = recovery_ids[second];
            }
        }
    }
}

// V26 (second half): Rest and Sleep Talk as the exporter writes them
// (docs/b1j-e8-second-half.md 3), beside the limits of V24 and a recovery move.
static const uint16_t sleep_ids[] = {156, 214};
static void add_sleep(BattleRequest *r) {
    add_limits(r);
    for (unsigned side = 0; side < 2; ++side) {
        BattleEntry *e = side ? r->opponent : r->player;
        const unsigned count = side ? r->opponent_count : r->player_count;
        for (unsigned i = 0; i < count; ++i) {
            const unsigned talk = rnd(4), rest = (talk + 1 + rnd(3)) % 4, third = rnd(4), which = rnd(5);
            if (third != talk && third != rest) {
                e[i].mon.moves[third] = recovery_move(which);
                e[i].record.moves[third] = recovery_ids[which];
            }
            // A move the core cannot run stays a candidate (not under strict moves).
            else if (rnd(3) == 0 && !(r->rules & RULE_STRICT_MOVES)) {
                unsigned s = 0;
                while (s == talk || s == rest) ++s;
                e[i].mon.moves[s].unsupported = 1;
            }
            BattleMove m;
            memset(&m, 0, sizeof m);
            m.category = BCAT_STATUS;
            m.target = BTARGET_SELF;
            m.type = T_NORMAL;
            m.effect_count = 1;
            m.effects[0] = fx(BEFF_REST, BWHO_USER, 0, 0, 0, 3);
            e[i].mon.moves[rest] = m;
            e[i].record.moves[rest] = sleep_ids[0];
            uint8_t mask = 0;
            for (unsigned s = 0; s < 4; ++s) {
                bool charge = false;
                for (unsigned k = 0; k < e[i].mon.moves[s].effect_count; ++k) charge |= e[i].mon.moves[s].effects[k].kind == BEFF_CHARGE;
                if (s != talk && !charge) mask |= (uint8_t)(1u << s);
            }
            m.move_flags = BMF_NO_ENCORE;
            m.effects[0] = fx(BEFF_SLEEP_TALK, BWHO_USER, 0, mask, 0, 0);
            e[i].mon.moves[talk] = m;
            e[i].record.moves[talk] = sleep_ids[1];
            assert(battle_move_effects_valid_for(&e[i].mon.moves[rest], BATTLE_REQUEST_VERSION_RECOVERY) &&
                   battle_move_effects_valid_for(&m, BATTLE_REQUEST_VERSION_RECOVERY));
            if (rnd(2) == 0) e[i].record.status = BATTLE_CONDITION(BST_SLEEP, 1 + rnd(4));
        }
    }
}
#endif

static void add_feature(BattleRequest *r, uint32_t seed) {
    (void)seed;
#if defined(BATTLE_REQUEST_VERSION_TERRAIN)
    if (feature == F_TERRAIN) add_terrain(r, seed);
#endif
#if defined(BATTLE_REQUEST_VERSION_ITEMS)
    if (feature >= F_ITEMS17) add_items(r);
#endif
#if defined(BATTLE_REQUEST_VERSION_ACTION_LIMITS)
    if (feature == F_E7) add_limits(r);
#endif
#if defined(BATTLE_REQUEST_VERSION_RECOVERY)
    if (feature == F_E8) add_recovery(r);
    if (feature == F_E8_SLEEP) add_sleep(r);
#endif
}

// The feature's own events in `log`; `r` gives the holders' items and moves.
static const BattleEntry *entry_at(const Battle *b, const BattleRequest *r, Position p) {
    if (p.side > 1 || p.slot >= b->sides[p.side].active_count) return NULL;
    const unsigned i = b->sides[p.side].active[p.slot];
    if (i >= (p.side ? r->opponent_count : r->player_count)) return NULL;  // an empty position
    return p.side ? &r->opponent[i] : &r->player[i];
}

static unsigned feature_events(const Battle *b, const BattleRequest *r, const EventLog *log) {
    unsigned n = 0;
    for (unsigned i = 0; i < log->count; ++i) {
        const BattleEvent *e = &log->events[i];
        switch (feature) {
#if defined(BATTLE_REQUEST_VERSION_TERRAIN)
        case F_TERRAIN:
            n += e->kind == EV_TERRAIN_START || e->kind == EV_TERRAIN_HEAL || e->kind == EV_TERRAIN_BLOCK;
            break;
#endif
#if defined(BATTLE_REQUEST_VERSION_ITEMS)
        case F_ITEMS17: {
            const BattleEntry *u = entry_at(b, r, e->user);
            if (!u || u->mon.item.cls != BICLASS_RECORDS) break;
            const BattleItemRecord *x = &u->mon.item.records[0];
            if (e->kind == EV_WEATHER_START && x->kind == BITEM_WEATHER_TURNS && e->amount == x->arg2) ++n;
            if (e->kind == EV_DAMAGE && x->kind == BITEM_MODIFIER)
                for (unsigned m = 0; m < 4; ++m)
                    if (u->record.moves[m] == e->move_id && u->mon.moves[m].type == x->mod.pred[0].arg) {
                        ++n;
                        break;
                    }
            break;
        }
#endif
#if defined(BATTLE_REQUEST_VERSION_END_TURN_ITEMS)
        case F_ITEMS18: case F_LIFE_ORB: case F_SHELL_BELL: case F_HELMET:
            n += e->kind == EV_ITEM_HEAL || e->kind == EV_ITEM_DAMAGE;
            break;
#endif
#if defined(BATTLE_REQUEST_VERSION_CONSUMABLE_ITEMS)
        case F_ITEMS19:
            n += e->kind == EV_ITEM_CURE || e->kind == EV_ITEM_ENDURE || e->kind == EV_ITEM_CONSUMED;
            break;
        case F_HIT_STAT:
            n += e->kind == EV_ITEM_CONSUMED;
            break;
#endif
#if defined(BATTLE_REQUEST_VERSION_ACTION_LIMITS)
        case F_E7:
            n += e->kind == EV_LIMIT_START || e->kind == EV_LIMIT_END || e->kind == EV_MOVE_BLOCKED;
            break;
#endif
#if defined(BATTLE_REQUEST_VERSION_RECOVERY)
        case F_E8:
            n += e->kind == EV_HP_SHARE || (e->kind == EV_HEAL && e->condition == BEFF_WISH) ||
                 (e->kind == EV_DRAIN && e->condition == BEFF_SEED) ||
                 (e->kind == EV_RESIDUAL && e->condition == BEFF_SEED) ||
                 (e->kind == EV_HEAL && (e->move_id == recovery_ids[0] || e->move_id == recovery_ids[3]));
            break;
        case F_E8_SLEEP:  // a sleep of Rest, a move called by Sleep Talk
            n += (e->kind == EV_STATUS && e->move_id == sleep_ids[0]) ||
                 (e->kind == EV_MOVE_USED && i && e[-1].kind == EV_MOVE_USED && e[-1].move_id == sleep_ids[1]);
            break;
#endif
        default:
            break;
        }
    }
    return n;
}

// Version 11 and older carry one hook without flags and no V12 kind: the first
// hook of an ability that fits is kept, any other ability becomes none.
static void old_ability(BattleAbility *a, uint8_t version) {
    a->count = a->count ? 1 : 0;
    memset(a->hooks + 1, 0, sizeof a->hooks - sizeof a->hooks[0]);
    if (a->cls == BACLASS_HOOKS && !a->hooks[0].flags && (!a->hooks[0].chance_den || a->hooks[0].chance_den == 100) &&
        battle_ability_valid(a, NTYPES, version)) return;
    if (a->cls != BACLASS_UNSUPPORTED) a->cls = BACLASS_NONE;
    a->count = 0;
    memset(a->hooks, 0, sizeof a->hooks);
}

static void build(BattleRequest *r, uint8_t format, uint32_t seed, uint8_t version) {
    memset(r, 0, sizeof *r);
    lcg = seed * 2654435761u + format;
    const uint8_t active = (uint8_t)battle_formation_size(format);
    r->version = version;
    r->format = format;
    r->battle_type = BTYPE_TRAINER;
    r->active_per_side = active;
    r->player_count = r->opponent_count = (uint8_t)(format == BATTLE_FORMAT_ROTATION ? 3 : active + 1);
    r->rules = RULE_IGNORE_ITEMS | RULE_NO_GIMMICKS | RULE_NO_CRITICAL_HITS;
    if (seed % 11 == 0) r->rules |= RULE_IGNORE_ABILITIES;
    r->trainer_id = 7;
    r->result_policy = RESULT_POLICY_DISPLAY_ONLY;
    r->type_count = NTYPES;
    r->battle_id = seed;
    r->struggle_power = 50;
    r->struggle_recoil = BSTRUGGLE_MAX_HP_NEAREST;
    for (unsigned a = 0; a < NTYPES; ++a)
        for (unsigned d = 0; d < NTYPES; ++d) r->type_chart[a * NTYPES + d] = 4;
    r->type_chart[T_FIRE * NTYPES + T_WATER] = 2;
    r->type_chart[T_FIRE * NTYPES + T_GRASS] = 8;
    r->type_chart[T_WATER * NTYPES + T_FIRE] = 8;
    r->type_chart[T_GRASS * NTYPES + T_WATER] = 8;
    r->type_chart[T_ELECTRIC * NTYPES + T_WATER] = 8;
    r->type_chart[T_ELECTRIC * NTYPES + T_GRASS] = 2;
    r->type_chart[T_NORMAL * NTYPES + T_GHOST] = 0;
    r->type_chart[T_GHOST * NTYPES + T_NORMAL] = 0;
    r->conditions = (BattleConditionRules){
        .flags = BCR_ELECTRIC_IMMUNE | BCR_DYNAMIC_SPEED | BCR_THAW_ON_FIRE_HIT,
        .poison_type = T_GHOST, .steel_type = T_GHOST, .fire_type = T_FIRE, .electric_type = T_ELECTRIC,
        .ice_type = T_WATER, .paralysis_speed_divisor = 2, .paralysis_block_divisor = 4,
        .burn_residual_divisor = 16, .sleep_min = 2, .sleep_max = 4, .thaw_percent = 20,
    };
    r->volatiles = (BattleVolatileRules){.flags = BVR_SUBSTITUTE_MULTI_HIT_CONTINUES, .confusion_hit_percent = 33,
                                         .confusion_min = 2, .confusion_max = 5, .confusion_power = 40,
                                         .substitute_divisor = 4};
    for (unsigned i = 0; i < r->player_count; ++i) random_entry(&r->player[i], (uint8_t)i, format, i);
    for (unsigned i = 0; i < r->opponent_count; ++i) random_entry(&r->opponent[i], (uint8_t)(0x80 + i), format, i + 3);
    if (version < BATTLE_REQUEST_VERSION_ABILITY_HOOKS)
        for (unsigned i = 0; i < r->player_count; ++i) {
            old_ability(&r->player[i].mon.ability, version);
            old_ability(&r->opponent[i].mon.ability, version);
        }
    // Leads must stand.
    for (unsigned i = 0; i < active; ++i) {
        if (!r->player[i].record.hp) r->player[i].record.hp = 1;
        if (!r->opponent[i].record.hp) r->opponent[i].record.hp = 1;
    }
#ifdef BATTLE_REQUEST_VERSION_WEATHER
    if (version >= BATTLE_REQUEST_VERSION_WEATHER) add_weather(r, seed);
#endif
    if (feature) add_feature(r, seed);
}

static uint32_t hash_events(uint32_t h, const EventLog *log) {
    for (unsigned i = 0; i < log->count; ++i) {
        const BattleEvent *e = &log->events[i];
        MIX(h, e->kind);
        MIX(h, e->user.side << 8 | e->user.slot);
        MIX(h, e->target.side << 8 | e->target.slot);
        MIX(h, e->move_id);
        MIX(h, e->amount);
        MIX(h, e->hp_after);
        MIX(h, e->effectiveness);
        MIX(h, e->outcome);
        MIX(h, e->rotation);
        MIX(h, e->battler);
        MIX(h, e->condition);
        MIX(h, e->stat);
        MIX(h, e->stage);
        MIX(h, e->ability);
    }
    return h;
}

static uint32_t hash_state(const Battle *b) {
    uint32_t h = 2166136261u;
    for (unsigned side = 0; side < 2; ++side)
        for (unsigned i = 0; i < b->sides[side].count; ++i) {
            const Battler *x = &b->sides[side].battlers[i];
            MIX(h, x->hp);
            MIX(h, x->status);
            MIX(h, x->fainted);
            for (unsigned s = 0; s < BSTAT_COUNT; ++s) MIX(h, x->stat_stages[s]);
            for (unsigned m = 0; m < 4; ++m) MIX(h, x->pp[m]);
        }
    MIX(h, b->rng);
    MIX(h, b->turn);
    MIX(h, b->outcome);
    return h;
}

#ifndef BATTLE_TRACE_NO_MAIN  // battle_logsim.c reuses the corpus builder
int main(int argc, char **argv) {
    if (argc > 2 && strcmp(argv[1], "-feature") == 0) {
        for (feature = 1; feature < F_COUNT && strcmp(features[feature].name, argv[2]) != 0; ++feature) {}
        if (feature == F_COUNT) {
            fprintf(stderr, "unknown feature %s\n", argv[2]);
            return 2;
        }
        argv += 2;
        argc -= 2;
    }
    const uint8_t version = (uint8_t)(argc > 1 ? atoi(argv[1]) : (feature ? features[feature].since
                                                                          : BATTLE_REQUEST_VERSION_ABILITY_HOOKS));
    const unsigned seeds = argc > 2 ? (unsigned)atoi(argv[2]) : 300;
    if (feature && version < features[feature].since) {  // never force a feature into an older version
        fprintf(stderr, "feature %s needs version %u or later\n", features[feature].name, features[feature].since);
        return 2;
    }
    unsigned started = 0, completed = 0, feature_total = 0;
    static BattleRequest built, decoded;
    static uint8_t bytes[8192];
    static Battle b;
    static EventLog log;
    uint32_t total = 2166136261u;
    unsigned battles = 0, damage_events = 0;
    for (uint8_t format = BATTLE_FORMAT_SINGLE; format <= BATTLE_FORMAT_ROTATION; ++format)
        for (uint32_t seed = 1; seed <= seeds; ++seed) {
            build(&built, format, seed, version);
            const uint32_t n = battle_request_encode(&built, bytes, sizeof bytes);
            if (!n || !battle_request_decode(bytes, n, &decoded)) {
                printf("f=%u s=%u codec failed (n=%u)\n", format, seed, n);
                return 1;
            }
            // The wire bytes after the version byte (a relabelled request differs only there).
            const uint32_t wire = fnv(2166136261u, bytes + 1, n - 1);
            const int init = battle_init(&b, &decoded, seed);
            uint32_t events = 2166136261u;
            unsigned feat = 0;
            if (init == BI_OK) {
                ++started;
                log.count = 0;
                battle_begin(&b, &log);
                events = hash_events(events, &log);
                if (feature) feat += feature_events(&b, &decoded, &log);
                for (unsigned t = 0; t < 60 && b.outcome == OUTCOME_NONE; ++t) {
                    Position pending;
                    while (battle_pending_replacement(&b, &pending)) {
                        const uint8_t mask = battle_replacement_mask(&b, pending);
                        uint8_t pick = 0;
                        while (!(mask & (1u << pick))) ++pick;
                        log.count = 0;
                        battle_replace(&b, pending, pick, &log);
                        events = hash_events(events, &log);
                        if (feature) feat += feature_events(&b, &decoded, &log);
                    }
                    if (b.outcome != OUTCOME_NONE) break;
                    Action actions[BC_MAX_ACTIONS];
                    unsigned count = 0;
                    for (uint8_t side = 0; side < 2; ++side) {
                        Position actors[BC_MAX_ACTIVE];
                        const unsigned k = battle_collect_actors(&b, side, actors);
                        for (unsigned i = 0; i < k; ++i) battle_choose_at(&b, actors[i], &actions[count++]);
                    }
                    log.count = 0;
                    battle_run_turn(&b, actions, count, &log);
                    for (unsigned i = 0; i < log.count; ++i) damage_events += log.events[i].kind == EV_DAMAGE;
                    events = hash_events(events, &log);
                    if (feature) feat += feature_events(&b, &decoded, &log);
                }
                completed += b.outcome != OUTCOME_NONE;
            }
            feature_total += feat;
            const uint32_t state = hash_state(&b);
            if (feature)
                printf("v=%u f=%u s=%u bytes=%u wire=%08x init=%d events=%08x state=%08x turns=%u outcome=%u feat=%u\n",
                       version, format, seed, n, wire, init, events, state, b.turn, b.outcome, feat);
            else
                printf("f=%u s=%u bytes=%u wire=%08x init=%d events=%08x state=%08x turns=%u outcome=%u\n", format, seed,
                       n, wire, init, events, state, b.turn, b.outcome);
            MIX(total, events);
            MIX(total, state);
            ++battles;
        }
    if (feature)
        printf("battles=%u damage_events=%u total=%08x version=%u planned=%u started=%u completed=%u feature=%s "
               "feature_events=%u\n", battles, damage_events, total, version, 4 * seeds, started, completed,
               features[feature].name, feature_total);
    else
        printf("battles=%u damage_events=%u total=%08x\n", battles, damage_events, total);
    return 0;
}
#endif
