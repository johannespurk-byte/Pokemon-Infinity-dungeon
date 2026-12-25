#include "global.h"
#include "dma3.h"
#include "infinity_mons.h"
#include "m4a.h"
#include "palette.h"
#include "pokemon_icon.h"
#include "sound.h"
#include "string_util.h"
#include "constants/pokemon_icon.h"
#include "constants/rgb.h"

#include "data/infinity_mons/attacks.h"
#include "data/infinity_mons/icons.h"
#include "data/infinity_mons/fronts.h"
#include "data/infinity_mons/actors.h"
#include "data/infinity_mons/learnsets.h"
#include "data/infinity_mons/evolutions.h"
#include "data/infinity_mons/mons.h"
#include "data/infinity_mons/type_chart.h"

extern const struct ToneData gInfinityCryTable[];

static const u16 *const sMonPalettes[] = {sMonPalette0, sMonPalette1, sMonPalette2, sMonPalette3, sMonPalette4, sMonPalette5};

// The Pokémon of the player, which can be a fusion of two
EWRAM_DATA struct InfinityMon gInfinityPlayerMon = {0};
// The fusion among the enemies. There is only one on each floor
EWRAM_DATA struct InfinityMon gInfinityFusedEnemy = {0};

const struct InfinityMon *GetInfinityMon(u16 mon)
{
    if (mon == MON_PLAYER)
        return &gInfinityPlayerMon;
    if (mon == MON_FUSED_ENEMY)
        return &gInfinityFusedEnemy;
    return &gInfinityMons[mon];
}

static const struct InfinityMega *FindMega(u16 mon)
{
    u32 i;

    for (i = 0; i < ARRAY_COUNT(sMegas); i++)
    {
        if (sMegas[i].mon == mon)
            return &sMegas[i];
    }
    return NULL;
}

// The name, attacks and everything else stay the same. Just copies a Pokémon without MON_FLAG_MEGA.
void MakeInfinityMega(struct InfinityMon *mega, u16 mon)
{
    const struct InfinityMega *values = FindMega(mon);

    *mega = gInfinityMons[mon];
    if (values == NULL)
        return;
    mega->baseHP = values->baseHP;
    mega->baseAttack = values->baseAttack;
    mega->baseDefense = values->baseDefense;
    mega->baseSpeed = values->baseSpeed;
    mega->baseSpAttack = values->baseSpAttack;
    mega->baseSpDefense = values->baseSpDefense;
    mega->types[0] = values->types[0];
    mega->types[1] = values->types[1];
    mega->flags |= values->flags;
    mega->icon = values->icon;
    mega->iconPalette = values->iconPalette;
}

static u8 FuseStat(u32 own, u32 other)
{
    return other > own ? (own + other * 2) / 3 : own;
}

// The main part keeps its shape, its first type and its stats, and gets the better stats and a type of the
// partner. The partner gives the colors, see MakeInfinityFusionColors.
void FuseInfinityMons(struct InfinityMon *fusion, const struct InfinityMon *a, const struct InfinityMon *b)
{
    u32 length;

    *fusion = *a;
    fusion->baseHP = FuseStat(a->baseHP, b->baseHP);
    fusion->baseAttack = FuseStat(a->baseAttack, b->baseAttack);
    fusion->baseDefense = FuseStat(a->baseDefense, b->baseDefense);
    fusion->baseSpeed = FuseStat(a->baseSpeed, b->baseSpeed);
    fusion->baseSpAttack = FuseStat(a->baseSpAttack, b->baseSpAttack);
    fusion->baseSpDefense = FuseStat(a->baseSpDefense, b->baseSpDefense);
    if (b->types[0] != a->types[0])
        fusion->types[1] = b->types[0];
    else if (b->types[1] != a->types[0])
        fusion->types[1] = b->types[1];
    fusion->flags |= b->flags & MON_FLAG_HOVERS;
    // The first half of one name and the second half of the other
    length = (StringLength(a->name) + 1) / 2;
    StringCopy(fusion->name + length, b->name + StringLength(b->name) / 2);
}

// In tenths. No effect still means a little damage, as the player cannot always choose the attack.
u32 GetInfinityTypeModifier(u8 attackType, u16 defender)
{
    static const u8 sFactors[] = {3, 5, 10, 10, 20};
    const u8 *types = GetInfinityMon(defender)->types;
    u32 modifier = 4 * sFactors[sTypeChart[attackType][types[0]]];

    if (types[1] != types[0])
        modifier = modifier * sFactors[sTypeChart[attackType][types[1]]] / 10;
    return modifier / 4;
}

// They replace the original icon palettes and use their tags.
void LoadInfinityMonPalettes(void)
{
    struct SpritePalette palette;
    u32 i;

    for (i = 0; i < ARRAY_COUNT(sMonPalettes); i++)
    {
        palette.data = sMonPalettes[i];
        palette.tag = POKE_ICON_BASE_PAL_TAG + i;
        LoadSpritePalette(&palette);
    }
}

u8 CreateInfinityMonIcon(u16 mon, void (*callback)(struct Sprite *), s16 x, s16 y, u8 subpriority)
{
    const struct InfinityMon *info = GetInfinityMon(mon);

    return CreateMonIconFromTiles((const u8 *)info->icon, POKE_ICON_BASE_PAL_TAG + info->iconPalette,
                                  callback, x, y, subpriority);
}

#define RED(color)   ((color) & 31)
#define GREEN(color) ((color) >> 5 & 31)
#define BLUE(color)  ((color) >> 10 & 31)

static u32 GetBrightness(u16 color)
{
    return (RED(color) * 2 + GREEN(color) * 3 + BLUE(color)) / 6;
}

// The icons have no shiny colors of their own. The first two tiers swap red, green and blue, and gray
// stays gray. The third one goes from dark violet over red to gold.
static u16 GetShinyColor(u16 color, u32 tier)
{
    u32 light = GetBrightness(color);
    u32 violet = light < 12 ? light : light > 24 ? (light - 20) * 2 : 8;

    switch (tier)
    {
    case 0:
        return color;
    case 1:
        return RGB(BLUE(color), RED(color), GREEN(color));
    case 2:
        return RGB(GREEN(color), BLUE(color), RED(color));
    default:
        return RGB((min(light * 2, 31) * 3 + RED(color)) / 4, (light * light / 31 * 3 + GREEN(color)) / 4,
                   (violet * 3 + BLUE(color)) / 4);
    }
}

// Returns the number of the palette, or 0xFF if there is no room for another one.
u8 LoadInfinityColors(u16 tag, const u16 *colors)
{
    struct SpritePalette palette;
    u8 index = IndexOfSpritePaletteTag(tag);

    if (index != 0xFF)
    {
        LoadPalette(colors, OBJ_PLTT_ID(index), PLTT_SIZE_4BPP);
        return index;
    }
    palette.data = colors;
    palette.tag = tag;
    return LoadSpritePalette(&palette);
}

// tier is 1 to SHINY_TIERS.
u8 LoadInfinityShinyPalette(u16 tag, u8 iconPalette, u32 tier)
{
    u16 colors[16];
    u32 i;

    for (i = 0; i < ARRAY_COUNT(colors); i++)
        colors[i] = GetShinyColor(sMonPalettes[iconPalette][i], tier);
    return LoadInfinityColors(tag, colors);
}

#define NO_HUE 255 // Gray
#define OUTLINE_BRIGHTNESS 11 // Outlines are darker than this

// 0 to 191, with red at 0, green at 64 and blue at 128
static u32 GetHue(u16 color)
{
    s32 red = RED(color);
    s32 green = GREEN(color);
    s32 blue = BLUE(color);
    s32 high = max(red, max(green, blue));
    s32 range = high - min(red, min(green, blue));

    if (range < 6)
        return NO_HUE;
    if (high == red)
        return ((green - blue) * 32 / range + 192) % 192;
    if (high == green)
        return 64 + (blue - red) * 32 / range;
    return 128 + (red - green) * 32 / range;
}

static bool32 IsSimilarHue(u32 hue1, u32 hue2)
{
    s32 distance;

    if (hue1 == NO_HUE || hue2 == NO_HUE)
        return hue1 == hue2;
    distance = abs((s32)hue1 - (s32)hue2);
    return min(distance, 192 - distance) < 20;
}

// Gives the color the hue of target, as bright as it is compared to main.
static u16 TintColor(u16 color, u16 main, u16 target)
{
    u32 light = GetBrightness(color) * 16 / GetBrightness(main);

    return RGB(min(RED(target) * light / 16, 31), min(GREEN(target) * light / 16, 31), min(BLUE(target) * light / 16, 31));
}

// The colors of a fusion. Only one exists at a time.
static EWRAM_DATA u16 sFusionColors[16] = {0};

#define ICON_SIZE (2 * 32 * 32 / 2) // Both frames
#define FUSION_GROUPS 3 // Groups of colors that the fusion takes from the partner

struct ColorGroup
{
    u32 weight;  // Pixels, those with a hue count three times
    u8 main;     // The color of the group with the most pixels
    u16 members; // One bit for each color
};

// The colors of a picture, grouped by hue, the biggest groups first. Outlines and small details are left out.
static u32 FindColorGroups(const u8 *bytes, u32 size, const u16 *colors, struct ColorGroup *groups)
{
    u16 counts[16] = {0};
    struct ColorGroup swap;
    u32 i, j, hue, weight;
    u32 total = 0;
    u32 count = 0;

    for (i = 0; i < size; i++)
    {
        counts[bytes[i] & 15]++;
        counts[bytes[i] >> 4]++;
    }
    for (i = 1; i < 16; i++)
    {
        hue = GetHue(colors[i]);
        if (counts[i] == 0 || GetBrightness(colors[i]) < (hue == NO_HUE ? OUTLINE_BRIGHTNESS : 4))
            continue;
        weight = counts[i] * (hue == NO_HUE ? 1 : 3);
        total += weight;
        for (j = 0; j < count && !IsSimilarHue(hue, GetHue(colors[groups[j].main])); j++)
            ;
        if (j == count)
        {
            groups[count].weight = 0;
            groups[count].main = i;
            groups[count++].members = 0;
        }
        groups[j].weight += weight;
        groups[j].members |= 1 << i;
        if (counts[i] > counts[groups[j].main])
            groups[j].main = i;
    }
    for (i = 0, j = 0; i < count; i++) // Small details like eyes keep their colors
    {
        if (groups[i].weight * 12 >= total)
            groups[j++] = groups[i];
    }
    count = j;
    for (i = 1; i < count; i++)
    {
        for (j = i; j > 0 && groups[j - 1].weight < groups[j].weight; j--)
            SWAP(groups[j - 1], groups[j], swap);
    }
    return min(count, FUSION_GROUPS);
}

// The fusion keeps the whole shape of the main part. Its biggest groups of colors take on those of the
// partner, the biggest one the biggest one.
static void MixFusionColors(u16 *result, const u8 *shape, u32 size, const u16 *own, const struct InfinityMon *colorSource)
{
    const u16 *other = sMonPalettes[colorSource->iconPalette];
    struct ColorGroup groups[15];
    struct ColorGroup otherGroups[15];
    u32 i, j, count, otherCount;
    u16 target;

    for (i = 0; i < 16; i++)
        result[i] = own[i];
    count = FindColorGroups(shape, size, own, groups);
    otherCount = FindColorGroups((const u8 *)colorSource->icon, ICON_SIZE, other, otherGroups);
    if (otherCount == 0)
        return;
    for (i = 0; i < count; i++)
    {
        target = other[otherGroups[i % otherCount].main];
        for (j = 1; j < 16; j++)
        {
            if (groups[i].members & (1 << j))
                result[j] = TintColor(own[j], own[groups[i].main], target);
        }
    }
}

void MakeInfinityFusionColors(const struct InfinityMon *shape, const struct InfinityMon *colorSource)
{
    MixFusionColors(sFusionColors, (const u8 *)shape->icon, ICON_SIZE, sMonPalettes[shape->iconPalette], colorSource);
}

// The colors of a picture as part of a fusion, if colorSource is not NULL, and as shiny as tier.
static void MakePictureColors(u16 *colors, const u8 *bytes, u32 size, const u16 *palette, const struct InfinityMon *colorSource, u32 tier)
{
    u16 mixed[16];
    u32 i;

    if (colorSource != NULL)
        MixFusionColors(mixed, bytes, size, palette, colorSource);
    for (i = 0; i < 16; i++)
        colors[i] = GetShinyColor(colorSource != NULL ? mixed[i] : palette[i], tier);
}

// Unpacks the large picture into the buffer with MON_FRONT_SIZE bytes, and works out its 16 colors.
// colorSource is the partner of a fusion that gives the colors, or NULL.
void MakeInfinityFront(u8 *buffer, u16 *colors, u16 body, bool32 mega, const struct InfinityMon *colorSource, u32 tier)
{
    const struct InfinityMega *values = mega ? FindMega(body) : NULL;
    const struct InfinityMonFront *front = values != NULL ? &sMegaFronts[values - sMegas] : &sMonFronts[body];

    LZ77UnCompWram(front->pic, buffer);
    MakePictureColors(colors, buffer, MON_FRONT_SIZE / 2, front->palette, colorSource, tier);
}

// NULL if there are no walking pictures.
const struct InfinityMonWalk *GetInfinityMonWalk(u16 body, bool32 mega)
{
    const struct InfinityMega *values = mega ? FindMega(body) : NULL;
    const struct InfinityMonWalk *walk = values != NULL ? &sMegaWalks[values - sMegas] : &sMonWalks[body];

    return walk->pic != NULL ? walk : NULL;
}

static const u16 *const sActorPalettes[] = {sActorPalette0, sActorPalette1, sActorPalette2, sActorPalette3, sActorPalette4, sActorPalette5};

// On a floor they take the place of the icon palettes, so there are no icons with those at the same time.
void LoadInfinityActorPalettes(void)
{
    u32 i;

    for (i = 0; i < ARRAY_COUNT(sActorPalettes); i++)
        LoadInfinityColors(POKE_ICON_BASE_PAL_TAG + i, sActorPalettes[i]);
}

static const struct InfinityActor *GetActor(u16 mon, bool32 mega)
{
    const struct InfinityMega *values = mega ? FindMega(mon) : NULL;

    return values != NULL ? &sMegaActors[values - sMegas] : &sActors[mon];
}

#define sActorFlags data[6]
#define sActorFrame data[7] // The one that is shown

// It is an icon sprite in all but the frames, so FreeAndDestroyMonIconSprite removes it.
u8 CreateInfinityActor(u16 mon, bool32 mega)
{
    const struct InfinityActor *actor = GetActor(mon, mega);
    u8 spriteId = CreateMonIconFromTiles((const u8 *)actor->pic, POKE_ICON_BASE_PAL_TAG + actor->palette,
                                         SpriteCallbackDummy, 0, 0, 100);

    if (spriteId != MAX_SPRITES)
    {
        gSprites[spriteId].sActorFlags = actor->flags;
        gSprites[spriteId].sActorFrame = 0;
    }
    return spriteId;
}

// Shows one of the two steps in a direction. Scaled sprites are mirrored by their second affine animation.
void UpdateInfinityActor(struct Sprite *sprite, u32 dir, u32 step)
{
    bool32 mirrored = dir == WALK_DIR_RIGHT && !(sprite->sActorFlags & ACTOR_RIGHT);
    s32 frame = dir * 2 + step;

    if (sprite->sActorFlags & ACTOR_ICON)
        frame = step;
    else if (mirrored)
        frame -= 2;
    if (sprite->oam.affineMode == ST_OAM_AFFINE_OFF)
        sprite->oam.matrixNum = mirrored ? ST_OAM_HFLIP : 0;
    else
        StartSpriteAffineAnimIfDifferent(sprite, mirrored);
    if (frame == sprite->sActorFrame)
        return;
    sprite->sActorFrame = frame;
    RequestSpriteCopy((const u8 *)sprite->images + frame * WALK_FRAME_SIZE(0), (u8 *)OBJ_VRAM0 + sprite->oam.tileNum * TILE_SIZE_4BPP,
                      WALK_FRAME_SIZE(0));
}

// For a shiny one or a fusion, which needs a palette of its own. colorSource is NULL if it is no fusion.
u8 LoadInfinityActorColors(u16 tag, u16 mon, const struct InfinityMon *colorSource, u32 tier)
{
    const struct InfinityActor *actor = GetActor(mon, FALSE);
    u16 colors[16];

    MakePictureColors(colors, (const u8 *)actor->pic, WALK_FRAME_SIZE(0), sActorPalettes[actor->palette], colorSource, tier);
    return LoadInfinityColors(tag, colors);
}

// The same as MakeInfinityFront for the walking pictures. The buffer needs WALK_SIZE bytes.
void MakeInfinityWalk(const struct InfinityMonWalk *walk, u8 *buffer, u16 *colors, const struct InfinityMon *colorSource, u32 tier)
{
    LZ77UnCompWram(walk->pic, buffer);
    MakePictureColors(colors, buffer, WALK_FRAME_SIZE(walk->flags), walk->palette, colorSource, tier);
}

// Loads the large picture and its colors, or replaces those that are there with this tag. tier is 0 if the
// Pokémon is not shiny. The buffer has MON_FRONT_SIZE bytes and must stay until the next VBlank.
void LoadInfinityMonFront(u16 tag, u16 mon, u32 tier, u8 *buffer)
{
    u16 tileStart = GetSpriteTileStartByTag(tag);
    struct SpriteSheet sheet;
    u16 colors[16];

    MakeInfinityFront(buffer, colors, mon, FALSE, NULL, tier);
    if (tileStart == 0xFFFF)
    {
        sheet.data = buffer;
        sheet.size = MON_FRONT_SIZE;
        sheet.tag = tag;
        LoadSpriteSheet(&sheet);
    }
    else
    {
        RequestDma3Copy(buffer, (u8 *)OBJ_VRAM0 + tileStart * TILE_SIZE_4BPP, MON_FRONT_SIZE, 1);
    }
    LoadInfinityColors(tag, colors);
}

// The colors that MakeInfinityFusionColors chose, as shiny as the player.
u8 LoadInfinityFusionPalette(u16 tag, u32 shinyTier)
{
    u16 colors[16];
    u32 i;

    for (i = 0; i < 16; i++)
        colors[i] = GetShinyColor(sFusionColors[i], shinyTier);
    return LoadInfinityColors(tag, colors);
}

// Makes 16 colors look like a crystal of the target color. Both can be the same array.
void MakeInfinityTeraColors(u16 *colors, const u16 *original, u16 target)
{
    u32 i, light, red, green, blue;

    for (i = 0; i < 16; i++)
    {
        light = GetBrightness(original[i]);
        if (light < 16)
        {
            red = RED(target) * light / 16;
            green = GREEN(target) * light / 16;
            blue = BLUE(target) * light / 16;
        }
        else // Bright colors turn white
        {
            red = RED(target) + (31 - RED(target)) * (light - 16) / 15;
            green = GREEN(target) + (31 - GREEN(target)) * (light - 16) / 15;
            blue = BLUE(target) + (31 - BLUE(target)) * (light - 16) / 15;
        }
        colors[i] = RGB((red * 3 + RED(original[i])) / 4, (green * 3 + GREEN(original[i])) / 4, (blue * 3 + BLUE(original[i])) / 4);
    }
}

// Takes the sprite palette with the number source.
u8 LoadInfinityTeraPalette(u16 tag, u8 source, u16 target)
{
    u16 colors[16];

    MakeInfinityTeraColors(colors, &gPlttBufferUnfaded[OBJ_PLTT_ID(source)], target);
    return LoadInfinityColors(tag, colors);
}

void PlayInfinityMonCry(u16 mon)
{
    PlayCry_FromTone(&gInfinityCryTable[mon - 1]);
}
