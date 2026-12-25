#ifndef GUARD_INFINITY_MONS_H
#define GUARD_INFINITY_MONS_H

// The Pokémon of the Infinity Dungeon. They have their own tables and numbers (MON_*), because
// there are more of them than the rest of the game knows. See dev_scripts/infinity_dungeon_mons.py.

#include "sprite.h"
#include "constants/infinity_mons.h"
#include "constants/pokemon.h"

#define TYPE_FAIRY          NUMBER_OF_MON_TYPES
#define INFINITY_TYPE_COUNT (NUMBER_OF_MON_TYPES + 1)

enum
{
    REGION_ANY,
    REGION_KANTO,
    REGION_JOHTO,
    REGION_HOENN,
    REGION_SINNOH,
    REGION_EINALL,
    REGION_KALOS,
    REGION_ALOLA,
    REGION_GALAR,
    REGION_HISUI,
    REGION_PALDEA,
    REGION_COUNT
};

#define MON_FLAG_HOVERS  (1 << 0)
#define MON_FLAG_SPECIAL (1 << 1) // Legendary and the like
#define MON_FLAG_MEGA    (1 << 2) // Has a mega evolution
#define MON_FLAG_PARADOX (1 << 3)

// In the order of the walking pictures
enum
{
    WALK_DIR_DOWN,
    WALK_DIR_UP,
    WALK_DIR_LEFT,
    WALK_DIR_RIGHT,
};

#define ATTACK_FLAG_HEALS   (1 << 0)
#define ATTACK_FLAG_CONTACT (1 << 1)
#define ATTACK_FLAG_BOTH    (1 << 2) // Hits both enemies in a double battle
#define ATTACK_FLAG_ALL     (1 << 3) // Hits everyone

struct InfinityAttack
{
    u8 name[17];
    u8 power; // 0 if it heals
    u8 type;
    u8 flags;
};

struct InfinityLevelUpAttack
{
    u16 attack;
    u16 level;
};

struct InfinityEvolution
{
    u16 target;
    u16 level;
};

struct InfinityMon
{
    u8 name[13];
    u8 baseHP;
    u8 baseAttack;
    u8 baseDefense;
    u8 baseSpeed;
    u8 baseSpAttack;
    u8 baseSpDefense;
    u8 types[2];
    u8 region;
    u8 flags;
    u8 iconPalette;
    u16 preEvolution;                            // MON_NONE if there is none
    const u32 *icon;
    const struct InfinityLevelUpAttack *levelUp; // Ends with ATTACK_NONE
    const u16 *teachable;                        // Ends with ATTACK_NONE
    const struct InfinityEvolution *evolutions;  // Ends with MON_NONE
};

#define MON_PLAYER MON_COUNT // Stands for gInfinityPlayerMon where a number of a Pokémon is expected
#define MON_FUSED_ENEMY (MON_COUNT + 1) // Stands for gInfinityFusedEnemy
#define SHINY_TIERS 3

struct InfinityMega
{
    u16 mon;
    u8 baseHP;
    u8 baseAttack;
    u8 baseDefense;
    u8 baseSpeed;
    u8 baseSpAttack;
    u8 baseSpDefense;
    u8 types[2];
    u8 flags;
    u8 iconPalette;
    const u32 *icon;
};

// The large picture, 64x64 pixels with two frames
struct InfinityMonFront
{
    const u32 *pic; // Compressed
    const u16 *palette;
};

#define WALK_BIG   (1 << 0) // 64x64 pixels instead of 32x32
#define WALK_RIGHT (1 << 1) // Has frames for the way to the right. Else those for the left are mirrored

// Two frames each for down, up, left, and maybe right
struct InfinityMonWalk
{
    const u32 *pic; // Compressed
    const u16 *palette;
    u8 flags;
};

#define ACTOR_RIGHT (1 << 0) // Has frames for the way to the right, like WALK_RIGHT
#define ACTOR_ICON  (1 << 1) // Only the two frames of the icon, which looks to the left

// Everybody on the floor but the player. They share 6 palettes, which replace those of the icons.
struct InfinityActor
{
    const u32 *pic; // 32x32 pixels, not compressed, as the frames are copied from there
    u8 palette;
    u8 flags;
};

#define WALK_FRAME_SIZE(flags) ((flags) & WALK_BIG ? 64 * 64 / 2 : 32 * 32 / 2)
#define WALK_SIZE(flags) (WALK_FRAME_SIZE(flags) * ((flags) & WALK_RIGHT ? 8 : 6))

#define MON_FRONT_SIZE (64 * 64 / 2 * 2)

extern const struct InfinityMon gInfinityMons[MON_COUNT];
extern struct InfinityMon gInfinityPlayerMon;
extern struct InfinityMon gInfinityFusedEnemy;
extern const struct InfinityAttack gInfinityAttacks[ATTACK_COUNT];

const struct InfinityMon *GetInfinityMon(u16 mon);
void MakeInfinityMega(struct InfinityMon *mega, u16 mon);
void FuseInfinityMons(struct InfinityMon *fusion, const struct InfinityMon *body, const struct InfinityMon *partner);
void MakeInfinityFusionColors(const struct InfinityMon *shape, const struct InfinityMon *colorSource);
u8 LoadInfinityFusionPalette(u16 tag, u32 shinyTier);
u32 GetInfinityTypeModifier(u8 attackType, u16 defender);
void LoadInfinityMonPalettes(void);
u8 CreateInfinityMonIcon(u16 mon, void (*callback)(struct Sprite *), s16 x, s16 y, u8 subpriority);
u8 LoadInfinityShinyPalette(u16 tag, u8 iconPalette, u32 tier);
void LoadInfinityMonFront(u16 tag, u16 mon, u32 tier, u8 *buffer);
void MakeInfinityFront(u8 *buffer, u16 *colors, u16 body, bool32 mega, const struct InfinityMon *colorSource, u32 tier);
const struct InfinityMonWalk *GetInfinityMonWalk(u16 body, bool32 mega);
void MakeInfinityWalk(const struct InfinityMonWalk *walk, u8 *buffer, u16 *colors, const struct InfinityMon *colorSource, u32 tier);
void LoadInfinityActorPalettes(void);
u8 CreateInfinityActor(u16 mon, bool32 mega);
void UpdateInfinityActor(struct Sprite *sprite, u32 dir, u32 step);
u8 LoadInfinityActorColors(u16 tag, u16 mon, const struct InfinityMon *colorSource, u32 tier);
u8 LoadInfinityColors(u16 tag, const u16 *colors);
void MakeInfinityTeraColors(u16 *colors, const u16 *original, u16 target);
u8 LoadInfinityTeraPalette(u16 tag, u8 source, u16 target);
void PlayInfinityMonCry(u16 mon);

#endif // GUARD_INFINITY_MONS_H
