#include "global.h"
#include "malloc.h"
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
#include "data/infinity_mons/learnsets.h"
#include "data/infinity_mons/evolutions.h"
#include "data/infinity_mons/mons.h"
#include "data/infinity_mons/type_chart.h"

extern const struct ToneData gInfinityCryTable[];

static const u16 *const sMonPalettes[] = {sMonPalette0, sMonPalette1, sMonPalette2, sMonPalette3, sMonPalette4, sMonPalette5};

// The Pokémon of the player, which can be a fusion of two
EWRAM_DATA struct InfinityMon gInfinityPlayerMon = {0};

const struct InfinityMon *GetInfinityMon(u16 mon)
{
    return mon == MON_PLAYER ? &gInfinityPlayerMon : &gInfinityMons[mon];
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

// The body keeps its shape, its first type and its stats, and gets the better stats and a type of the
// partner. The partner gives the head, see MakeInfinityFusionIcon.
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

// The icon of a fusion and its colors. Only one exists at a time, as the sprites read their frames from it.
static EWRAM_DATA u8 sFusionIcon[2 * 32 * 32 / 2] = {0};
static EWRAM_DATA u16 sFusionColors[16] = {0};

static u8 *GetIconByte(const u8 *tiles, u32 frame, u32 x, u32 y)
{
    return (u8 *)&tiles[frame * 512 + ((y / 8) * 4 + x / 8) * 32 + (y % 8) * 4 + (x % 8) / 2];
}

static u32 GetIconPixel(const u8 *tiles, u32 frame, u32 x, u32 y)
{
    u32 value = *GetIconByte(tiles, frame, x, y);

    return x & 1 ? value >> 4 : value & 0xF;
}

// The first (or last) row that is not empty. -1 if there is none.
static s32 FindIconRow(const u8 *tiles, u32 frame, bool32 last)
{
    s32 i, y;
    u32 x;

    for (i = 0; i < 32; i++)
    {
        y = last ? 31 - i : i;
        for (x = 0; x < 32; x++)
        {
            if (GetIconPixel(tiles, frame, x, y) != 0)
                return y;
        }
    }
    return -1;
}

// The middle of what is in these rows
static s32 FindIconMiddle(const u8 *tiles, u32 frame, s32 top, s32 bottom)
{
    s32 x, y;
    s32 left = 32;
    s32 right = 0;

    for (y = top; y <= bottom; y++)
    {
        for (x = 0; x < 32; x++)
        {
            if (GetIconPixel(tiles, frame, x, y) != 0)
            {
                left = min(left, x);
                right = max(right, x);
            }
        }
    }
    return left <= right ? (left + right) / 2 : 16;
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

// All Pokémon with MON_FLAG_MEGA have one.
u8 CreateInfinityMegaIcon(u16 mon, void (*callback)(struct Sprite *), s16 x, s16 y, u8 subpriority)
{
    const struct InfinityMega *mega = FindMega(mon);

    if (mega == NULL)
        return CreateInfinityMonIcon(mon, callback, x, y, subpriority);
    return CreateMonIconFromTiles((const u8 *)mega->icon, POKE_ICON_BASE_PAL_TAG + mega->iconPalette,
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
static u8 LoadColors(u16 tag, const u16 *colors)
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
    return LoadColors(tag, colors);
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

// How often each color is in the first frame of an icon
static void CountIconColors(const u8 *icon, u16 *counts)
{
    u32 i;

    for (i = 0; i < 16; i++)
        counts[i] = 0;
    for (i = 0; i < 32 * 32 / 2; i++)
    {
        counts[icon[i] & 15]++;
        counts[icon[i] >> 4]++;
    }
}

// The color that fills most of the icon, apart from outlines and those similar to exclude. 0 if there is none.
static u16 FindMainColor(const u16 *counts, const u16 *colors, u16 exclude)
{
    u32 i, count;
    u32 best = 0;
    u16 color = 0;

    for (i = 1; i < 16; i++)
    {
        count = counts[i] * (GetHue(colors[i]) == NO_HUE ? 1 : 3);
        if (GetBrightness(colors[i]) >= OUTLINE_BRIGHTNESS && count > best
         && (exclude == 0 || !IsSimilarHue(GetHue(colors[i]), GetHue(exclude))))
        {
            best = count;
            color = colors[i];
        }
    }
    return color;
}

// Gives the color the hue of target, as bright as it is compared to main.
static u16 TintColor(u16 color, u16 main, u16 target)
{
    u32 light = GetBrightness(color) * 16 / GetBrightness(main);

    return RGB(min(RED(target) * light / 16, 31), min(GREEN(target) * light / 16, 31), min(BLUE(target) * light / 16, 31));
}

#define FUSION_HEAD_PART 3 // Fifths of the partner, from the top, that make the head
#define FUSION_NECK      2 // Fifths of the body, from the top, where the head sits

// While the icon is put together, each pixel says where its color comes from
#define FROM_BODY    0  // + the color of the body
#define FROM_HEAD    16 // + the color of the partner
#define FROM_OUTLINE 32
#define FUSION_KEYS  33

#define FUSION_PIXEL(pixels, frame, x, y) (pixels)[(frame) * 32 * 32 + (y) * 32 + (x)]

static u32 GetColorDistance(u16 a, u16 b)
{
    s32 red = RED(a) - RED(b);
    s32 green = GREEN(a) - GREEN(b);
    s32 blue = BLUE(a) - BLUE(b);

    return red * red + green * green + blue * blue;
}

// The two main colors of the body take on the hue of those of the partner.
static void TintFusionBody(u16 *colors, const u8 *pixels, const struct InfinityMon *head)
{
    const u16 *partnerColors = sMonPalettes[head->iconPalette];
    u16 counts[16] = {0};
    u16 main, second, partnerMain, partnerSecond, swap;
    u32 i, hue;

    for (i = 0; i < 32 * 32; i++) // Only the pixels of the body in the first frame
    {
        if (pixels[i] != 0 && pixels[i] < FROM_HEAD)
            counts[pixels[i]]++;
    }
    main = FindMainColor(counts, colors, 0);
    second = FindMainColor(counts, colors, main);
    CountIconColors((const u8 *)head->icon, counts);
    partnerMain = FindMainColor(counts, partnerColors, 0);
    partnerSecond = FindMainColor(counts, partnerColors, partnerMain);
    if (partnerSecond == 0)
        partnerSecond = GetShinyColor(partnerMain, 1);
    if (IsSimilarHue(GetHue(main), GetHue(partnerMain))) // There has to be a difference
        SWAP(partnerMain, partnerSecond, swap);
    for (i = 1; i < 16; i++)
    {
        hue = GetHue(colors[i]);
        if (GetBrightness(colors[i]) < (hue == NO_HUE ? OUTLINE_BRIGHTNESS : 4))
            continue;
        if (main != 0 && IsSimilarHue(hue, GetHue(main)))
            colors[i] = TintColor(colors[i], main, partnerMain);
        else if (second != 0 && IsSimilarHue(hue, GetHue(second)))
            colors[i] = TintColor(colors[i], second, partnerSecond);
    }
}

// The head of the partner sits on the lower part of the body, and the seams get an outline.
static void PlaceFusionHead(u8 *pixels, const u8 *body, const u8 *top)
{
    u32 frame, color;
    s32 x, y, newX, newY, bodyTop, bodyBottom, headTop, headBottom, split, cut, shiftX, shiftY;

    for (frame = 0; frame < 2; frame++)
    {
        for (y = 0; y < 32; y++)
        {
            for (x = 0; x < 32; x++)
                FUSION_PIXEL(pixels, frame, x, y) = FROM_BODY + GetIconPixel(body, frame, x, y);
        }
        bodyTop = FindIconRow(body, frame, FALSE);
        bodyBottom = FindIconRow(body, frame, TRUE);
        headTop = FindIconRow(top, frame, FALSE);
        headBottom = FindIconRow(top, frame, TRUE);
        if (bodyTop < 0 || headTop < 0)
            continue;
        split = bodyTop + (bodyBottom - bodyTop) * FUSION_NECK / 5;
        cut = headTop + (headBottom - headTop) * FUSION_HEAD_PART / 5;
        shiftX = FindIconMiddle(body, frame, bodyTop, split) - FindIconMiddle(top, frame, headTop, cut);
        shiftY = max(split - cut, -headTop); // The head never leaves the top
        for (y = 0; y < split; y++)
        {
            for (x = 0; x < 32; x++)
                FUSION_PIXEL(pixels, frame, x, y) = 0;
        }
        for (x = 0; x < 32; x++) // Where the body was cut
        {
            if (FUSION_PIXEL(pixels, frame, x, split) != 0)
                FUSION_PIXEL(pixels, frame, x, split) = FROM_OUTLINE;
        }
        for (y = headTop; y <= cut; y++)
        {
            for (x = 0; x < 32; x++)
            {
                color = GetIconPixel(top, frame, x, y);
                newX = x + shiftX;
                newY = y + shiftY;
                if (color != 0 && newX >= 0 && newX < 32 && newY >= 0 && newY < 32)
                    FUSION_PIXEL(pixels, frame, newX, newY) = FROM_HEAD + color;
            }
        }
        newY = cut + shiftY + 1; // Below where the head was cut, if nothing is there
        for (x = 0; x < 32; x++)
        {
            newX = x + shiftX;
            if (GetIconPixel(top, frame, x, cut) != 0 && newX >= 0 && newX < 32 && newY >= 0 && newY < 32
             && FUSION_PIXEL(pixels, frame, newX, newY) == 0)
                FUSION_PIXEL(pixels, frame, newX, newY) = FROM_OUTLINE;
        }
    }
}

// The body and the head keep their own colors, in one palette. If they need more than 15, the closest ones
// are merged, and the one on fewer pixels gives way.
static void MakeFusionPalette(const u8 *pixels, const u16 *bodyColors, const u16 *headColors)
{
    u16 keyColors[FUSION_KEYS];
    u16 counts[FUSION_KEYS] = {0};
    u8 slots[FUSION_KEYS];
    u16 colors[FUSION_KEYS];
    u16 slotCounts[FUSION_KEYS];
    u32 i, j, key, distance, best, keep, drop, frame, x, y;
    u32 slotCount = 0;
    u16 outline = 0;

    for (i = 0; i < 2 * 32 * 32; i++)
        counts[pixels[i]]++;
    for (i = 1; i < 16; i++)
    {
        keyColors[FROM_BODY + i] = bodyColors[i];
        keyColors[FROM_HEAD + i] = headColors[i];
        if (outline == 0 || GetBrightness(bodyColors[i]) < GetBrightness(outline))
            outline = bodyColors[i]; // The darkest color of the body
    }
    keyColors[FROM_OUTLINE] = outline;
    slots[0] = 0; // Empty stays empty
    // Pixels of the same color share a slot
    for (key = 1; key < FUSION_KEYS; key++)
    {
        slots[key] = 0;
        if (key == FROM_HEAD || counts[key] == 0)
            continue;
        for (i = 0; i < slotCount && colors[i] != keyColors[key]; i++)
            ;
        if (i == slotCount)
        {
            colors[slotCount] = keyColors[key];
            slotCounts[slotCount++] = 0;
        }
        slots[key] = i + 1;
        slotCounts[i] += counts[key];
    }
    while (slotCount > 15)
    {
        best = 0xFFFFFFFF;
        keep = drop = 0;
        for (i = 0; i < slotCount; i++)
        {
            for (j = i + 1; j < slotCount; j++)
            {
                distance = GetColorDistance(colors[i], colors[j]);
                if (distance < best)
                {
                    best = distance;
                    keep = slotCounts[i] >= slotCounts[j] ? i : j;
                    drop = slotCounts[i] >= slotCounts[j] ? j : i;
                }
            }
        }
        // The last slot moves into the place of the dropped one
        slotCount--;
        slotCounts[keep] += slotCounts[drop];
        colors[drop] = colors[slotCount];
        slotCounts[drop] = slotCounts[slotCount];
        for (key = 1; key < FUSION_KEYS; key++)
        {
            if (slots[key] == drop + 1)
                slots[key] = keep + 1;
            if (slots[key] == slotCount + 1)
                slots[key] = drop + 1;
        }
    }
    sFusionColors[0] = bodyColors[0];
    for (i = 0; i < 15; i++)
        sFusionColors[i + 1] = i < slotCount ? colors[i] : 0;
    for (frame = 0; frame < 2; frame++) // The icon is made of tiles of 8x8 pixels
    {
        for (y = 0; y < 32; y++)
        {
            for (x = 0; x < 32; x += 2)
                *GetIconByte(sFusionIcon, frame, x, y) = slots[FUSION_PIXEL(pixels, frame, x, y)]
                                                       | (slots[FUSION_PIXEL(pixels, frame, x + 1, y)] << 4);
        }
    }
}

// The upper part of the partner is the head on the lower part of the body. Both keep their colors, only the
// body takes on those of the partner a little.
void MakeInfinityFusionIcon(struct InfinityMon *fusion, const struct InfinityMon *head)
{
    u8 *pixels = AllocZeroed(2 * 32 * 32);
    u16 bodyColors[16];
    u32 i;

    for (i = 0; i < 16; i++)
        bodyColors[i] = sMonPalettes[fusion->iconPalette][i];
    if (pixels == NULL) // Only the body then
    {
        memcpy(sFusionIcon, fusion->icon, sizeof(sFusionIcon));
        memcpy(sFusionColors, bodyColors, sizeof(sFusionColors));
    }
    else
    {
        PlaceFusionHead(pixels, (const u8 *)fusion->icon, (const u8 *)head->icon);
        TintFusionBody(bodyColors, pixels, head);
        MakeFusionPalette(pixels, bodyColors, sMonPalettes[head->iconPalette]);
        Free(pixels);
    }
    fusion->icon = (const u32 *)sFusionIcon;
}

// The colors that MakeInfinityFusionIcon chose, as shiny as the player.
u8 LoadInfinityFusionPalette(u16 tag, u32 shinyTier)
{
    u16 colors[16];
    u32 i;

    for (i = 0; i < 16; i++)
        colors[i] = GetShinyColor(sFusionColors[i], shinyTier);
    return LoadColors(tag, colors);
}

// Takes the sprite palette with the number source, and makes it look like a crystal of the target color.
u8 LoadInfinityTeraPalette(u16 tag, u8 source, u16 target)
{
    const u16 *original = &gPlttBufferUnfaded[OBJ_PLTT_ID(source)];
    u16 colors[16];
    u32 i, light, red, green, blue;

    for (i = 0; i < ARRAY_COUNT(colors); i++)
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
    return LoadColors(tag, colors);
}

void PlayInfinityMonCry(u16 mon)
{
    PlayCry_FromTone(&gInfinityCryTable[mon - 1]);
}
