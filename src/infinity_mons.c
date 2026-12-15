#include "global.h"
#include "infinity_mons.h"
#include "m4a.h"
#include "palette.h"
#include "pokemon_icon.h"
#include "sound.h"
#include "constants/pokemon_icon.h"

#include "data/infinity_mons/attacks.h"
#include "data/infinity_mons/icons.h"
#include "data/infinity_mons/learnsets.h"
#include "data/infinity_mons/evolutions.h"
#include "data/infinity_mons/mons.h"
#include "data/infinity_mons/type_chart.h"

extern const struct ToneData gInfinityCryTable[];

static const u16 *const sMonPalettes[] = {sMonPalette0, sMonPalette1, sMonPalette2, sMonPalette3, sMonPalette4, sMonPalette5};

// In tenths. No effect still means a little damage, as the player cannot always choose the attack.
u32 GetInfinityTypeModifier(u8 attackType, u16 defender)
{
    static const u8 sFactors[] = {3, 5, 10, 10, 20};
    const u8 *types = gInfinityMons[defender].types;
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
    const struct InfinityMon *info = &gInfinityMons[mon];

    return CreateMonIconFromTiles((const u8 *)info->icon, POKE_ICON_BASE_PAL_TAG + info->iconPalette,
                                  callback, x, y, subpriority);
}

// All Pokémon with MON_FLAG_MEGA have one.
u8 CreateInfinityMegaIcon(u16 mon, void (*callback)(struct Sprite *), s16 x, s16 y, u8 subpriority)
{
    u32 i;

    for (i = 0; i < ARRAY_COUNT(sMegaIcons); i++)
    {
        if (sMegaIcons[i].mon == mon)
            return CreateMonIconFromTiles((const u8 *)sMegaIcons[i].icon, POKE_ICON_BASE_PAL_TAG + sMegaIcons[i].palette,
                                          callback, x, y, subpriority);
    }
    return CreateInfinityMonIcon(mon, callback, x, y, subpriority);
}

// The icons have no shiny colors of their own, so this swaps red, green and blue. Gray stays gray.
// Returns the number of the palette.
u8 LoadInfinityShinyPalette(u16 tag, u8 iconPalette)
{
    u16 colors[16];
    struct SpritePalette palette;
    u32 i, color;
    u8 index = IndexOfSpritePaletteTag(tag);

    for (i = 0; i < ARRAY_COUNT(colors); i++)
    {
        color = sMonPalettes[iconPalette][i];
        colors[i] = ((color & 0x3FF) << 5) | (color >> 10 & 31);
    }
    if (index != 0xFF)
    {
        LoadPalette(colors, OBJ_PLTT_ID(index), PLTT_SIZE_4BPP);
        return index;
    }
    palette.data = colors;
    palette.tag = tag;
    return LoadSpritePalette(&palette);
}

void PlayInfinityMonCry(u16 mon)
{
    PlayCry_FromTone(&gInfinityCryTable[mon - 1]);
}
