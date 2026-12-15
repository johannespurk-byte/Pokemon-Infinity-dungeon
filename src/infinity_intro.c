#include "global.h"
#include "bg.h"
#include "clear_save_data_menu.h"
#include "decompress.h"
#include "gpu_regs.h"
#include "infinity_dungeon.h"
#include "infinity_mons.h"
#include "international_string_util.h"
#include "main.h"
#include "m4a.h"
#include "malloc.h"
#include "menu.h"
#include "palette.h"
#include "pokemon_icon.h"
#include "random.h"
#include "scanline_effect.h"
#include "sound.h"
#include "sprite.h"
#include "string_util.h"
#include "task.h"
#include "text.h"
#include "trainer_pokemon_sprites.h"
#include "trig.h"
#include "window.h"
#include "constants/rgb.h"
#include "constants/songs.h"
#include "constants/species.h"

/*
 * Intro and title screen of the Infinity Dungeon. They replace the original ones.
 *
 * The intro tells the story in a few pages, each with a timer. Any button skips to the
 * title screen. Both use the same screen setup, so that the music and the stars go on.
 */

#define TAG_METEORITE       0x3000
#define TAG_CAGE            0x3001
#define TAG_STAR            0x3002

#define CHARBASE_SPACE      1
#define CHARBASE_LOGO       2
#define LOGO_TILE_OFFSET    272 // Behind the tiles of the space picture, which start in the block before
#define LOGO_WIDTH          30  // in tiles
#define LOGO_HEIGHT         10
#define MAPBASE_SPACE       26
#define MAPBASE_TEXT        27
#define MAPBASE_LOGO        28
#define PAL_LOGO            4
#define PAL_TEXT            15

#define PAGE_LENGTH         300
#define TEXT_FADE_OUT       270
#define CAGE_COUNT          4
#define SHOOTING_STARS      3
#define PIC_NONE            0xFFFF

enum {
    PAGE_SPACE,
    PAGE_METEORITE,
    PAGE_GUARDIANS,
    PAGE_CAPTIVES,
    PAGE_COUNT
};

struct Intro
{
    u16 timer;
    u8 page;
    bool8 leaving;
    u8 meteoriteSpriteId;
    u8 cageSpriteIds[CAGE_COUNT];
    u8 captiveSpriteIds[CAGE_COUNT];
    u16 picIds[2];
};

static EWRAM_DATA struct Intro sIntro = {0};

static void CB2_Intro(void);
static void CB2_Title(void);
static void SpriteCB_Meteorite(struct Sprite *sprite);
static void SpriteCB_ShootingStar(struct Sprite *sprite);

static const u32 sLogoGfx[] = INCGFX_U32("graphics/infinity_dungeon/logo.png", ".4bpp.lz");
static const u16 sLogoPal[] = INCGFX_U16("graphics/infinity_dungeon/logo.png", ".gbapal");
static const u8 sMeteoriteGfx[] = INCGFX_U8("graphics/infinity_dungeon/meteorite.png", ".4bpp");
static const u16 sMeteoritePal[] = INCGFX_U16("graphics/infinity_dungeon/meteorite.png", ".gbapal");
static const u8 sStarGfx[] = INCGFX_U8("graphics/infinity_dungeon/shooting_star.png", ".4bpp");
static const u8 sCageGfx[] = INCGFX_U8("graphics/infinity_dungeon/cage.png", ".4bpp");
static const u16 sCagePal[] = INCGFX_U16("graphics/infinity_dungeon/cage.png", ".gbapal");
static const u16 sTextPal[] = INCGFX_U16("graphics/infinity_dungeon/hud_top.png", ".gbapal");

static const u8 sTextColor[] = {0, 2, 3};       // Colors of the HUD palette
static const u8 sTextColorTitle[] = {0, 5, 3};

static const u8 sText_Space1[] = _("Tief im Weltraum treibt seit");
static const u8 sText_Space2[] = _("Urzeiten ein Meteorit…");
static const u8 sText_Meteorite1[] = _("In seinem Inneren liegt ein");
static const u8 sText_Meteorite2[] = _("Labyrinth ohne Ende.");
static const u8 sText_Guardians1[] = _("Legendäre Pokémon bewachen es,");
static const u8 sText_Guardians2[] = _("je tiefer, desto mächtiger.");
static const u8 sText_Captives1[] = _("Viele Pokémon sind dort gefangen.");
static const u8 sText_Captives2[] = _("Nur du kannst sie befreien!");
static const u8 sText_PressStart[] = _("Drücke START");
static const u8 sText_Copyright[] = _("2027 WARGUN"); // After the sign below

// The font has no copyright sign. One bit per pixel, the lowest one is on the left.
static const u16 sCopyrightSign[] = {0x07C, 0x082, 0x139, 0x145, 0x105, 0x145, 0x139, 0x082, 0x07C};

static const u8 *const sPageTexts[PAGE_COUNT][2] =
{
    [PAGE_SPACE]     = {sText_Space1, sText_Space2},
    [PAGE_METEORITE] = {sText_Meteorite1, sText_Meteorite2},
    [PAGE_GUARDIANS] = {sText_Guardians1, sText_Guardians2},
    [PAGE_CAPTIVES]  = {sText_Captives1, sText_Captives2},
};

static const u16 sCaptives[CAGE_COUNT] = {MON_PIKACHU, MON_EEVEE, MON_JIGGLYPUFF, MON_TOGEPI};

static const struct BgTemplate sBgTemplates[] =
{
    {
        .bg = 0,
        .charBaseIndex = 0,
        .mapBaseIndex = MAPBASE_TEXT,
        .priority = 0,
    },
    {
        .bg = 1,
        .charBaseIndex = CHARBASE_LOGO,
        .mapBaseIndex = MAPBASE_LOGO,
        .priority = 1,
    },
    {
        .bg = 2,
        .charBaseIndex = CHARBASE_SPACE,
        .mapBaseIndex = MAPBASE_SPACE,
        .priority = 3,
    },
};

static const struct WindowTemplate sWindows[] =
{
    {
        .bg = 0, .tilemapLeft = 1, .tilemapTop = 15, .width = 28, .height = 5,
        .paletteNum = PAL_TEXT, .baseBlock = 1,
    },
    DUMMY_WIN_TEMPLATE,
};

static const struct SpriteSheet sSpriteSheets[] =
{
    {sMeteoriteGfx, sizeof(sMeteoriteGfx), TAG_METEORITE},
    {sCageGfx, sizeof(sCageGfx), TAG_CAGE},
    {sStarGfx, sizeof(sStarGfx), TAG_STAR},
    {}
};

static const struct SpritePalette sSpritePalettes[] =
{
    {sMeteoritePal, TAG_METEORITE},
    {sCagePal, TAG_CAGE},
    {}
};

static const struct OamData sOam_Meteorite =
{
    .affineMode = ST_OAM_AFFINE_DOUBLE,
    .shape = SPRITE_SHAPE(64x64),
    .size = SPRITE_SIZE(64x64),
    .priority = 2,
};

static const struct OamData sOam_Cage =
{
    .shape = SPRITE_SHAPE(32x32),
    .size = SPRITE_SIZE(32x32),
    .priority = 1,
};

static const struct OamData sOam_Star =
{
    .shape = SPRITE_SHAPE(32x16),
    .size = SPRITE_SIZE(32x16),
    .priority = 3,
};

// From far away up to the camera
static const union AffineAnimCmd sAffineAnim_Approach[] =
{
    AFFINEANIMCMD_FRAME(0x10, 0x10, 0, 0),
    AFFINEANIMCMD_FRAME(1, 1, 0, 200),
    AFFINEANIMCMD_FRAME(2, 2, 0, 100),
    AFFINEANIMCMD_END,
};

static const union AffineAnimCmd sAffineAnim_Title[] =
{
    AFFINEANIMCMD_FRAME(0x1C0, 0x1C0, 0, 0),
    AFFINEANIMCMD_END,
};

static const union AffineAnimCmd *const sAffineAnims_Meteorite[] =
{
    sAffineAnim_Approach,
    sAffineAnim_Title,
};

static const struct SpriteTemplate sMeteoriteTemplate =
{
    .tileTag = TAG_METEORITE,
    .paletteTag = TAG_METEORITE,
    .oam = &sOam_Meteorite,
    .anims = gDummySpriteAnimTable,
    .images = NULL,
    .affineAnims = sAffineAnims_Meteorite,
    .callback = SpriteCB_Meteorite,
};

static const struct SpriteTemplate sCageTemplate =
{
    .tileTag = TAG_CAGE,
    .paletteTag = TAG_CAGE,
    .oam = &sOam_Cage,
    .anims = gDummySpriteAnimTable,
    .images = NULL,
    .affineAnims = gDummySpriteAffineAnimTable,
    .callback = SpriteCallbackDummy,
};

static const struct SpriteTemplate sStarTemplate =
{
    .tileTag = TAG_STAR,
    .paletteTag = TAG_CAGE,
    .oam = &sOam_Star,
    .anims = gDummySpriteAnimTable,
    .images = NULL,
    .affineAnims = gDummySpriteAffineAnimTable,
    .callback = SpriteCB_ShootingStar,
};

static void VBlankCB_Intro(void)
{
    LoadOam();
    ProcessSpriteCopyRequests();
    TransferPlttBuffer();
}

static void RunScreen(void)
{
    UpdateInfinityMusicVolume();
    sIntro.timer++;
    // The space picture drifts by slowly
    SetGpuReg(REG_OFFSET_BG2HOFS, gMain.vblankCounter1 >> 3);
    RunTasks();
    AnimateSprites();
    BuildOamBuffer();
    UpdatePaletteFade();
}

static void SpriteCB_Meteorite(struct Sprite *sprite)
{
    sprite->data[0]++;
    sprite->y2 = Sin(sprite->data[0] & 0xFF, 3);
}

static void ResetShootingStar(struct Sprite *sprite)
{
    sprite->x = 120 + Random() % 200;
    sprite->y = -8 - Random() % 24;
    sprite->data[0] = 30 + Random() % 200;
    sprite->invisible = TRUE;
}

static void SpriteCB_ShootingStar(struct Sprite *sprite)
{
    if (sprite->data[0] != 0)
    {
        sprite->data[0]--;
        return;
    }
    sprite->invisible = FALSE;
    sprite->x -= 6;
    sprite->y += 3;
    if (sprite->x < -32 || sprite->y > DISPLAY_HEIGHT)
        ResetShootingStar(sprite);
}

static void SpriteCB_Hover(struct Sprite *sprite)
{
    sprite->data[7]++;
    sprite->y2 = Sin((sprite->data[7] * 2 + sprite->x) & 0xFF, 4);
}

// data[6] is the x position to glide to
static void SpriteCB_Glide(struct Sprite *sprite)
{
    s32 distance = sprite->data[6] - sprite->x;

    if (distance != 0)
        sprite->x += distance / 12 + (distance > 0 ? 1 : -1);
    SpriteCB_Hover(sprite);
}

static void SetUpScreen(void)
{
    u32 i, x, y;
    u16 *tilemap;

    SetVBlankCallback(NULL);
    SetGpuReg(REG_OFFSET_DISPCNT, 0);
    SetGpuReg(REG_OFFSET_BLDCNT, 0);
    SetGpuReg(REG_OFFSET_BLDALPHA, 0);
    SetGpuReg(REG_OFFSET_BLDY, 0);
    InitHeap(gHeap, HEAP_SIZE);
    DmaClearLarge16(3, (void *)VRAM, VRAM_SIZE, 0x1000);
    ScanlineEffect_Stop();
    ScanlineEffect_Clear();
    ResetTasks();
    ResetPaletteFade();
    ResetSpriteData();
    ResetAllPicSprites();
    FreeAllSpritePalettes();
    ResetOamRange(0, 128);
    LoadOam();

    ClearScheduledBgCopiesToVram();
    ResetBgsAndClearDma3BusyFlags(0);
    InitBgsFromTemplates(0, sBgTemplates, ARRAY_COUNT(sBgTemplates));
    for (i = 0; i < ARRAY_COUNT(sBgTemplates); i++)
    {
        ChangeBgX(i, 0, BG_COORD_SET);
        ChangeBgY(i, 0, BG_COORD_SET);
    }
    InitWindows(sWindows);
    DeactivateAllTextPrinters();

    LoadInfinityDeepSpace(CHARBASE_SPACE, MAPBASE_SPACE);
    LZ77UnCompVram(sLogoGfx, (void *)(BG_CHAR_ADDR(CHARBASE_LOGO) + LOGO_TILE_OFFSET * TILE_SIZE_4BPP));
    tilemap = (u16 *)BG_SCREEN_ADDR(MAPBASE_LOGO);
    for (y = 0; y < 32; y++)
    {
        for (x = 0; x < 32; x++)
        {
            // The first tile of the logo is empty
            i = (x < LOGO_WIDTH && y < LOGO_HEIGHT) ? y * LOGO_WIDTH + x : 0;
            tilemap[y * 32 + x] = (LOGO_TILE_OFFSET + i) | (PAL_LOGO << 12);
        }
    }
    LoadPalette(sLogoPal, BG_PLTT_ID(PAL_LOGO), PLTT_SIZE_4BPP);
    LoadPalette(sTextPal, BG_PLTT_ID(PAL_TEXT), PLTT_SIZE_4BPP);
    LoadSpriteSheets(sSpriteSheets);
    LoadSpritePalettes(sSpritePalettes);
    LoadInfinityMonPalettes();

    for (i = 0; i < SHOOTING_STARS; i++)
    {
        x = CreateSprite(&sStarTemplate, 0, 0, 200);
        ResetShootingStar(&gSprites[x]);
    }
    memset(&sIntro, 0, sizeof(sIntro));
    sIntro.meteoriteSpriteId = MAX_SPRITES;
    sIntro.picIds[0] = PIC_NONE;
    sIntro.picIds[1] = PIC_NONE;

    SetGpuReg(REG_OFFSET_DISPCNT, DISPCNT_OBJ_ON | DISPCNT_OBJ_1D_MAP);
}

static void PrintCentered(u8 y, const u8 *color, const u8 *str)
{
    AddTextPrinterParameterized3(0, FONT_NORMAL, GetStringCenterAlignXOffset(FONT_NORMAL, str, 28 * 8), y, color, TEXT_SKIP_DRAW, str);
}

static void ShowPageText(u32 page)
{
    FillWindowPixelBuffer(0, PIXEL_FILL(0));
    PrintCentered(0, sTextColor, sPageTexts[page][0]);
    PrintCentered(16, sTextColor, sPageTexts[page][1]);
    PutWindowTilemap(0);
    CopyWindowToVram(0, COPYWIN_FULL);
}

static void CreateMeteorite(s16 x, s16 y, u8 affineAnim)
{
    sIntro.meteoriteSpriteId = CreateSprite(&sMeteoriteTemplate, x, y, 150);
    StartSpriteAffineAnim(&gSprites[sIntro.meteoriteSpriteId], affineAnim);
}

// Lets the picture of a Pokémon glide in from the side it is closer to.
static void CreateGlidingPic(u32 index, u16 species, s16 x, s16 y)
{
    struct Sprite *sprite;
    u16 spriteId = CreateMonPicSprite_HandleDeoxys(species, 0, 0xFF, TRUE, x < DISPLAY_WIDTH / 2 ? -40 : DISPLAY_WIDTH + 40, y, 0, species);

    sIntro.picIds[index] = spriteId;
    if (spriteId == PIC_NONE)
        return;
    sprite = &gSprites[spriteId];
    sprite->data[6] = x;
    sprite->oam.priority = 1;
    sprite->subpriority = 50;
    sprite->callback = SpriteCB_Glide;
}

static void StartPage(u32 page)
{
    u32 i;

    switch (page)
    {
    case PAGE_METEORITE:
        CreateMeteorite(120, 58, 0);
        break;
    case PAGE_GUARDIANS:
        CreateGlidingPic(0, SPECIES_RAYQUAZA, 48, 60);
        CreateGlidingPic(1, SPECIES_DEOXYS, 192, 60);
        PlayInfinityCry(MON_RAYQUAZA);
        break;
    case PAGE_CAPTIVES:
        for (i = 0; i < ARRAY_COUNT(sIntro.picIds); i++)
        {
            if (sIntro.picIds[i] != PIC_NONE)
                gSprites[sIntro.picIds[i]].data[6] = i == 0 ? -40 : DISPLAY_WIDTH + 40;
        }
        for (i = 0; i < CAGE_COUNT; i++)
        {
            sIntro.captiveSpriteIds[i] = CreateInfinityMonIcon(sCaptives[i], SpriteCB_Glide, DISPLAY_WIDTH + 30 + i * 50, 96 - (i % 2) * 14, 20);
            sIntro.cageSpriteIds[i] = CreateSprite(&sCageTemplate, DISPLAY_WIDTH + 30 + i * 50, 96 - (i % 2) * 14, 10);
            gSprites[sIntro.captiveSpriteIds[i]].data[6] = 42 + i * 52;
            gSprites[sIntro.cageSpriteIds[i]].data[6] = 42 + i * 52;
            gSprites[sIntro.cageSpriteIds[i]].callback = SpriteCB_Glide;
        }
        break;
    }
}

void CB2_InitInfinityIntro(void)
{
    SetUpScreen();
    LoadInfinitySave();
    sIntro.page = PAGE_SPACE;
    ShowPageText(PAGE_SPACE);
    ShowBg(0);
    ShowBg(2);
    BlendPalettes(PALETTES_ALL, 16, RGB_BLACK);
    BeginNormalPaletteFade(PALETTES_ALL, 2, 16, 0, RGB_BLACK);
    SetVBlankCallback(VBlankCB_Intro);
    PlayBGM(MUS_INFINITY_TITLE);
    UpdateInfinityMusicVolume();
    SetMainCallback2(CB2_Intro);
}

static void CB2_Intro(void)
{
    if (sIntro.leaving)
    {
        if (!gPaletteFade.active)
        {
            SetMainCallback2(CB2_InitInfinityTitle);
            return;
        }
    }
    else if (JOY_NEW(A_BUTTON | B_BUTTON | START_BUTTON | SELECT_BUTTON)
          || (sIntro.page == PAGE_COUNT - 1 && sIntro.timer >= PAGE_LENGTH))
    {
        // A white flash, after which the title is there
        BeginNormalPaletteFade(PALETTES_ALL, 0, 0, 16, RGB_WHITE);
        sIntro.leaving = TRUE;
    }
    else if (sIntro.timer == TEXT_FADE_OUT && sIntro.page != PAGE_COUNT - 1)
    {
        BeginNormalPaletteFade(1 << PAL_TEXT, 1, 0, 16, RGB_BLACK);
    }
    else if (sIntro.timer >= PAGE_LENGTH)
    {
        sIntro.timer = 0;
        ShowPageText(++sIntro.page);
        StartPage(sIntro.page);
        BeginNormalPaletteFade(1 << PAL_TEXT, 1, 16, 0, RGB_BLACK);
    }
    RunScreen();
}

static void PrintCopyright(void)
{
    u32 x, y;
    u32 left = (28 * 8 - 12 - GetStringWidth(FONT_SMALL, sText_Copyright, 0)) / 2;

    for (y = 0; y < ARRAY_COUNT(sCopyrightSign); y++)
    {
        for (x = 0; x < 9; x++)
        {
            if (sCopyrightSign[y] & (1 << x))
                FillWindowPixelRect(0, PIXEL_FILL(2), left + x, 29 + y, 1, 1);
        }
    }
    AddTextPrinterParameterized3(0, FONT_SMALL, left + 12, 27, sTextColor, TEXT_SKIP_DRAW, sText_Copyright);
}

static void ShowPressStart(bool32 show)
{
    FillWindowPixelRect(0, PIXEL_FILL(0), 0, 12, 28 * 8, 15);
    if (show)
        PrintCentered(12, sTextColorTitle, sText_PressStart);
    CopyWindowToVram(0, COPYWIN_GFX);
}

void CB2_InitInfinityTitle(void)
{
    SetUpScreen();
    CreateMeteorite(120, 104, 1);
    CreateGlidingPic(0, SPECIES_CHARIZARD, 40, 104);
    CreateGlidingPic(1, SPECIES_GENGAR, 200, 104);
    FillWindowPixelBuffer(0, PIXEL_FILL(0));
    PrintCopyright();
    PutWindowTilemap(0);
    CopyWindowToVram(0, COPYWIN_FULL);
    ShowBg(0);
    ShowBg(1);
    ShowBg(2);
    BlendPalettes(PALETTES_ALL, 16, RGB_WHITE);
    BeginNormalPaletteFade(PALETTES_ALL, 1, 16, 0, RGB_WHITE);
    SetVBlankCallback(VBlankCB_Intro);
    // The intro has started this song already, unless the player comes from the main menu
    if (gMPlayInfo_BGM.songHeader != gSongTable[MUS_INFINITY_TITLE].header || IsBGMStopped())
        PlayBGM(MUS_INFINITY_TITLE);
    SetMainCallback2(CB2_Title);
}

static void CB2_Title(void)
{
    if (sIntro.leaving)
    {
        if (!gPaletteFade.active)
        {
            SetMainCallback2(CB2_InitInfinityMenu);
            return;
        }
    }
    else if (JOY_HELD(B_BUTTON | SELECT_BUTTON | DPAD_UP) == (B_BUTTON | SELECT_BUTTON | DPAD_UP))
    {
        SetMainCallback2(CB2_InitClearSaveDataScreen); // As on the original title screen
        return;
    }
    else if (JOY_NEW(A_BUTTON | START_BUTTON) && !gPaletteFade.active)
    {
        PlayInfinitySE(SE_SELECT);
        FadeOutBGM(4);
        BeginNormalPaletteFade(PALETTES_ALL, 0, 0, 16, RGB_BLACK);
        sIntro.leaving = TRUE;
    }

    // The logo hovers, and the text blinks
    SetGpuReg(REG_OFFSET_BG1VOFS, Sin((sIntro.timer * 2) & 0xFF, 3) & 0x1FF);
    if (sIntro.timer % 64 == 0)
        ShowPressStart(TRUE);
    else if (sIntro.timer % 64 == 44)
        ShowPressStart(FALSE);
    RunScreen();
}
