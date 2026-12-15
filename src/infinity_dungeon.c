#include "global.h"
#include "battle.h"
#include "battle_main.h"
#include "bg.h"
#include "data.h"
#include "decompress.h"
#include "gpu_regs.h"
#include "infinity_dungeon.h"
#include "international_string_util.h"
#include "main.h"
#include "malloc.h"
#include "menu.h"
#include "palette.h"
#include "party_menu.h"
#include "pokemon.h"
#include "pokemon_icon.h"
#include "random.h"
#include "scanline_effect.h"
#include "sound.h"
#include "sprite.h"
#include "string_util.h"
#include "task.h"
#include "text.h"
#include "trig.h"
#include "window.h"
#include "constants/abilities.h"
#include "constants/battle_move_effects.h"
#include "constants/items.h"
#include "constants/moves.h"
#include "constants/rgb.h"
#include "constants/songs.h"

/*
 * Infinity Dungeon: an endless real-time roguelike that replaces "New Game".
 *
 *  - Starter select: one random Pokémon per type, new ones each time. Their attacks
 *    are derived from what they can learn.
 *  - Each floor is generated at random. The portal to the next floor opens once every
 *    enemy is defeated and the goal of the floor is reached. Floors come in blocks of
 *    FLOORS_PER_BLOCK. The enemies get stronger with each block. Every BOSS_INTERVAL
 *    floors there is a boss with helpers.
 *  - A cave has FLOORS_PER_CAVE floors. After the last one the player floats through
 *    open space to the entrance of the next cave, which has different surroundings.
 *  - Enemies are random Pokémon. Fast ones, and any that fly or hover, move faster.
 *  - Hordes, totem Pokémon, mega Pokémon and legendary Pokémon are more likely the
 *    higher the floor is. See SpawnSpecials.
 *  - Enemies only have sprites while they are near the screen, as there can be more of
 *    them than sprites.
 *  - The player attacks the nearest visible enemy automatically; A triggers the first
 *    special attack. The second one is used automatically when its cooldown is over,
 *    and B uses it even without an enemy in sight. From SPECIAL_B_LEVEL on, the player
 *    picks the attack for B every ATTACK_CHOICE_INTERVAL levels. Only attacks that the
 *    Pokémon or its evolutions can learn are offered, and they get stronger with the
 *    level. The attack for A is replaced by a stronger one at the levels in sLevelsA.
 *  - Defeated enemies drop experience orbs and sometimes a berry. Chests hold items
 *    whose bonuses last for the whole run.
 *  - After each block there is a rest area. Captives freed in the dungeon wait
 *    there and can be recruited. Rare Pokémon flee, and join when they are caught.
 *  - Allies follow the player and attack by themselves. They cannot be hurt.
 *  - Losing ends the run and returns to the starter select.
 *
 * Actor and projectile positions are in pixels with 8 fractional bits (Q_8).
 * The images come from dev_scripts/infinity_dungeon_gfx.py.
 */

#define MAP_SIZE          32 // in 16x16 cells; fills a 512x512 background
#define MAP_MARGIN        3
#define MAX_ENEMIES       30 // At most 32, because of hitMask
#define MAX_GROUPS        8
#define MAX_PROJECTILES   20
#define MAX_PICKUPS       14
#define SHARD_COUNT       3
#define MAX_NPCS          4
#define MAX_ALLIES        3
#define MAX_RESCUED       4
#define TRAIL_LENGTH      64
#define TRAIL_SPACING     16
#define MAX_DIGITS        12
#define FLOORS_PER_BLOCK  5
#define BOSS_INTERVAL     10
#define FLOORS_PER_CAVE   25 // Must be a multiple of FLOORS_PER_BLOCK
#define START_LEVEL       5
#define SPECIAL_B_LEVEL   10
#define TIERS_A           3
#define ANY_TYPE          0xFF
#define MIN_STARTER_ATTACKS 6 // So that there is something to choose for B
#define ATTACK_CHOICE_INTERVAL 5
#define ATTACK_CHOICES    4 // The first one is the attack that the player already has
#define MAX_ATTACK_POOL   80
#define MAX_ENEMY_LEVEL   250
#define UNREACHED         0xFF

#define POWER_AUTO        40
#define POWER_CONTACT     40
#define POWER_ENEMY_SHOT  35
#define SHOTS_SPECIAL_A   5
#define COOLDOWN_AUTO     36
#define COOLDOWN_ALLY     60
#define COOLDOWN_A        180
#define AUTO_RANGE        100

#define Q_8(n)            ((n) << 8)
#define PX(n)             ((n) >> 8)

#define TAG_PROJECTILES   0x2000 // Also the first of 4 palette tags
#define TAG_UI            0x2010
#define TAG_HP_BAR        0x2011
#define TAG_DIGITS        0x2012
#define TAG_BERRY         0x2013
#define TAG_MARKER        0x2014
#define TAG_CURSOR        0x2015
#define TAG_PORTAL        0x2016
#define TAG_EXP_ORB       0x2017
#define TAG_CHEST         0x2018
#define TAG_CAGE          0x2019
#define TAG_AURA          0x201A // Also the first of 3 palette tags

#define CHARBASE_TILES    1
#define SPACE_TILE_OFFSET 64
#define MAPBASE_SPACE     26
#define MAPBASE_TEXT      27
#define MAPBASE_DUNGEON   28
#define PAL_SPACE         0
#define PAL_DUNGEON       1
#define PAL_PLANETS       2 // and 3
#define PAL_TEXT          15

enum {
    AREA_DUNGEON,
    AREA_REST,
    AREA_SPACE, // Between two caves
};

enum {
    THEME_MOON,
    THEME_ASTEROID,
    THEME_CRYSTAL,
    THEME_STATION,
    THEME_COUNT
};

// Order of the 16x16 blocks in tiles_*.png
enum {
    META_VOID,
    META_FLOOR,
    META_FLOOR_2,
    META_FLOOR_3,
    META_FLOOR_DETAIL,
    META_WALL_TOP,
    META_WALL_FACE,
    META_WALL_TOP_DETAIL,
    META_RIM,
    META_WALL_FACE_DETAIL,
    META_ENTRANCE,
};

enum {
    PHASE_FADE_IN,
    PHASE_PLAY,
    PHASE_PAUSE,
    PHASE_NEXT_FLOOR,
    PHASE_DYING,
    PHASE_RESULT,
    PHASE_QUIT,
    PHASE_CHOICE, // Picking an attack
};

enum {
    WIN_TOP,
    WIN_BOTTOM,
    WIN_BANNER,
    WIN_GOAL,
    WIN_MENU,
};

enum {
    COL_CLEAR,
    COL_BG,
    COL_WHITE,
    COL_SHADOW,
    COL_GREEN,
    COL_YELLOW,
    COL_RED,
    COL_BLUE,
    COL_GRAY,
    COL_SLOT,
    COL_GLOW = 13,
};

enum {
    DIGITS_WHITE,
    DIGITS_YELLOW,
    DIGITS_RED,
};

enum {
    PICKUP_EXP_ORB,
    PICKUP_BERRY,
    PICKUP_CHEST,
    PICKUP_SHARD,
};

enum {
    GOAL_NONE, // Only the enemies
    GOAL_SHARDS,
    GOAL_CHESTS,
    GOAL_RESCUE,
};

enum {
    NPC_NONE,
    NPC_CAPTIVE,    // In a cage. Touch to free
    NPC_RARE,       // Runs away. Touch to catch
    NPC_RESCUED,    // In the rest area. Press A to recruit
};

enum {
    CHEST_POTION,
    CHEST_LEVEL_CANDY,
    CHEST_ATTACK_BOOST,
    CHEST_DEFENSE_BOOST,
    CHEST_SPEED_BOOST,
    CHEST_HP_BOOST,
    CHEST_REVIVE,
    CHEST_ITEM_COUNT
};

enum {
    KIND_NORMAL,
    KIND_HORDE,
    KIND_MEGA,
    KIND_TOTEM,
    KIND_LEGENDARY,
    KIND_BOSS,
    KIND_COUNT
};

// What the attacks for B do
enum {
    PATTERN_RING,
    PATTERN_FAN,
    PATTERN_BEAM,
    PATTERN_SPIRAL,
    PATTERN_ALL,
    PATTERN_HEAL,
    PATTERN_COUNT
};

struct TypeKit
{
    const u8 *name;
    u8 type;
    u16 species;    // Starter if no random one is found
    u16 sfx;
};

struct StarterMoves
{
    u16 automatic;
    u16 a[TIERS_A];
};

struct Enemy
{
    s32 x;
    s32 y;
    u16 species;
    u16 level;
    s16 hp;
    s16 maxHp;
    u8 spriteId;    // MAX_SPRITES while there is no sprite. The same for the next two
    u8 barSpriteId;
    u8 auraSpriteId;
    u8 active:1;
    u8 big:1;       // Mega, totem, legendary or boss
    u8 ranged:1;
    u8 alerted:1;
    u8 hovers:1;
    u8 seesPlayer:1;
    u8 dying;       // Frames left of the faint animation
    u8 attackTimer;
    u8 shootTimer;
    u8 kind;
    u8 group;       // Members of a group notice the player together. 0 for none
    u16 speed;
};

struct Projectile
{
    s32 x;
    s32 y;
    s16 dx;
    s16 dy;
    u32 hitMask;    // Enemies already hit by a piercing shot
    u8 active:1;
    u8 fromPlayer:1;
    u8 pierce:1;
    u8 power;
    u8 type;
    u8 life;
    u8 owner;
    u8 spriteId;
};

struct Pickup
{
    s32 x;
    s32 y;
    u16 value;
    u8 active;
    u8 kind;
    u8 spriteId;
};

struct Npc
{
    s32 x;
    s32 y;
    u16 species;
    u8 kind;
    u8 spriteId;
    u8 extraSpriteId; // Cage or star
    u8 angle;
    bool8 noticed;
};

struct Ally
{
    u8 spriteId;
    u8 timer;
    bool8 facingRight;
    s16 x;
    s16 y;
};

struct Dungeon
{
    bool8 isFloor[MAP_SIZE][MAP_SIZE];
    u8 dist[MAP_SIZE][MAP_SIZE];    // Walking distance to the player in cells
    u16 queue[MAP_SIZE * MAP_SIZE];
    s32 playerX;
    s32 playerY;
    s16 camX;
    s16 camY;
    u16 frame;
    u16 portalX;
    u16 portalY;
    u16 cooldownA;
    u16 cooldownB;
    u16 maxHp;
    u16 distCell;
    u16 bannerTimer;
    u8 theme;
    u8 phase;
    u8 timer;
    u8 enemiesLeft;
    u8 digitCount;
    u8 aimAngle;
    u8 autoTimer;
    u8 burstShots;
    u8 hurtTimer;
    u8 playerSpriteId;
    u8 portalSpriteId;
    u8 markerSpriteId;
    bool8 portalOpen;
    bool8 redrawTop;
    bool8 redrawBottom;
    bool8 redrawBars;   // Only the bars that change all the time. Much faster than the rest
    bool8 facingRight;
    u8 promptNpc;   // Index + 1 of the Pokémon that can be recruited right now
    u8 trailPos;
    struct Pickup pickups[MAX_PICKUPS];
    struct Npc npcs[MAX_NPCS];
    struct Ally allies[MAX_ALLIES];
    s16 trailX[TRAIL_LENGTH];
    s16 trailY[TRAIL_LENGTH];
    u8 goal;
    u8 goalDone;
    u8 goalCount;
    bool8 announceGoal;
    u8 enemyCount;
    u8 groupCount;
    u8 alertedGroups;               // One bit per group
    u8 groupLeaders[MAX_GROUPS];
    struct Enemy enemies[MAX_ENEMIES];
    struct Projectile projectiles[MAX_PROJECTILES];
    u8 burstShotsB;
    u8 burstAngleB;
    u8 shakeTimer;
    u8 menuPos;
    u8 menuDelay;   // Ignores buttons at first, as the player may still be fighting
    u8 choiceCount;
    u16 choices[ATTACK_CHOICES];    // Moves
};

struct Run
{
    u16 species;
    u16 hp;
    u16 exp;
    u16 floor;
    u16 bestFloor;  // Since power on
    u16 defeated;
    u8 kit;
    u8 level;
    u8 area;
    u8 boosts[CHEST_ITEM_COUNT];
    u8 allyCount;
    u8 rescuedCount;
    u16 allies[MAX_ALLIES];
    u16 rescued[MAX_RESCUED];
    u16 attackB;        // Move. MOVE_NONE until the first choice
    bool8 canChooseAttack;
    u8 evolutionSeed;   // Decides between several possible evolutions
    u16 starter;
    struct StarterMoves moves;
};

extern const struct Evolution gEvolutionTable[][EVOS_PER_MON];

static EWRAM_DATA struct Dungeon *sDungeon = NULL;
static EWRAM_DATA struct Run sRun = {0};
static EWRAM_DATA u8 sCursorPos = 0;
static EWRAM_DATA u8 sCursorSpriteId = 0;
static EWRAM_DATA u8 sStarterSpriteIds[17] = {0};
static EWRAM_DATA u16 sStarters[17] = {0};
static EWRAM_DATA u8 sEvolutionSeed = 0;
static EWRAM_DATA u16 sCurrentSong = 0;
static EWRAM_DATA bool8 sStarterChosen = FALSE;

static void CB2_StarterSelect(void);
static bool32 IsSpecialSpecies(u16 species);
static void CB2_InitFloor(void);
static void CB2_Dungeon(void);
static void SpriteCB_Digit(struct Sprite *sprite);

static const u32 sTilesMoon[] = INCGFX_U32("graphics/infinity_dungeon/tiles_moon.png", ".4bpp.lz");
static const u32 sTilesAsteroid[] = INCGFX_U32("graphics/infinity_dungeon/tiles_asteroid.png", ".4bpp.lz");
static const u32 sTilesCrystal[] = INCGFX_U32("graphics/infinity_dungeon/tiles_crystal.png", ".4bpp.lz");
static const u32 sTilesStation[] = INCGFX_U32("graphics/infinity_dungeon/tiles_station.png", ".4bpp.lz");
static const u16 sTilesMoonPal[] = INCGFX_U16("graphics/infinity_dungeon/tiles_moon.png", ".gbapal");
static const u16 sTilesAsteroidPal[] = INCGFX_U16("graphics/infinity_dungeon/tiles_asteroid.png", ".gbapal");
static const u16 sTilesCrystalPal[] = INCGFX_U16("graphics/infinity_dungeon/tiles_crystal.png", ".gbapal");
static const u16 sTilesStationPal[] = INCGFX_U16("graphics/infinity_dungeon/tiles_station.png", ".gbapal");
static const u32 sSpaceGfx[] = INCGFX_U32("graphics/infinity_dungeon/space_moon.png", ".4bpp.lz");
static const u16 sSpaceMoonPal[] = INCGFX_U16("graphics/infinity_dungeon/space_moon.png", ".gbapal");
static const u16 sSpaceAsteroidPal[] = INCGFX_U16("graphics/infinity_dungeon/space_asteroid.png", ".gbapal");
static const u16 sSpaceCrystalPal[] = INCGFX_U16("graphics/infinity_dungeon/space_crystal.png", ".gbapal");
static const u16 sSpaceStationPal[] = INCGFX_U16("graphics/infinity_dungeon/space_station.png", ".gbapal");
static const u8 sProjectilesGfx[] = INCGFX_U8("graphics/infinity_dungeon/projectiles.png", ".4bpp");
static const u16 sProjectilesPal0[] = INCGFX_U16("graphics/infinity_dungeon/projectiles_0.pal", ".gbapal");
static const u16 sProjectilesPal1[] = INCGFX_U16("graphics/infinity_dungeon/projectiles_1.pal", ".gbapal");
static const u16 sProjectilesPal2[] = INCGFX_U16("graphics/infinity_dungeon/projectiles_2.pal", ".gbapal");
static const u16 sProjectilesPal3[] = INCGFX_U16("graphics/infinity_dungeon/projectiles_3.pal", ".gbapal");
static const u8 sHpBarsGfx[] = INCGFX_U8("graphics/infinity_dungeon/hp_bars.png", ".4bpp");
static const u8 sDigitsGfx[] = INCGFX_U8("graphics/infinity_dungeon/digits.png", ".4bpp");
static const u8 sBerryGfx[] = INCGFX_U8("graphics/infinity_dungeon/berry.png", ".4bpp");
static const u8 sMarkerGfx[] = INCGFX_U8("graphics/infinity_dungeon/marker.png", ".4bpp");
static const u8 sCursorGfx[] = INCGFX_U8("graphics/infinity_dungeon/cursor.png", ".4bpp");
static const u8 sExpOrbGfx[] = INCGFX_U8("graphics/infinity_dungeon/exp_orb.png", ".4bpp");
static const u8 sChestGfx[] = INCGFX_U8("graphics/infinity_dungeon/chest.png", ".4bpp");
static const u8 sCageGfx[] = INCGFX_U8("graphics/infinity_dungeon/cage.png", ".4bpp");
static const u8 sPortalGfx[] = INCGFX_U8("graphics/infinity_dungeon/portal.png", ".4bpp");
static const u16 sUiPal[] = INCGFX_U16("graphics/infinity_dungeon/berry.png", ".gbapal");
// The windows are drawn on top of these pictures, which share one palette
static const u8 sHudTopGfx[] = INCGFX_U8("graphics/infinity_dungeon/hud_top.png", ".4bpp");
static const u8 sHudBottomGfx[] = INCGFX_U8("graphics/infinity_dungeon/hud_bottom.png", ".4bpp");
static const u8 sHudBannerGfx[] = INCGFX_U8("graphics/infinity_dungeon/hud_banner.png", ".4bpp");
static const u8 sHudMenuGfx[] = INCGFX_U8("graphics/infinity_dungeon/hud_menu.png", ".4bpp");
static const u8 sHudGoalGfx[] = INCGFX_U8("graphics/infinity_dungeon/hud_goal.png", ".4bpp");
static const u8 sHudInfoGfx[] = INCGFX_U8("graphics/infinity_dungeon/hud_info.png", ".4bpp");
static const u8 sHudButtonsGfx[] = INCGFX_U8("graphics/infinity_dungeon/hud_buttons.png", ".4bpp");
static const u16 sHudPal[] = INCGFX_U16("graphics/infinity_dungeon/hud_top.png", ".gbapal");
// Picture for open space and the starter select. The tilemap picks one of three palettes
static const u32 sDeepSpaceGfx[] = INCGFX_U32("graphics/infinity_dungeon/deep_space.png", ".4bpp.lz");
static const u16 sDeepSpaceMap[] = INCBIN_U16("graphics/infinity_dungeon/deep_space.bin");
static const u16 sDeepSpacePal0[] = INCGFX_U16("graphics/infinity_dungeon/deep_space_0.pal", ".gbapal");
static const u16 sDeepSpacePal1[] = INCGFX_U16("graphics/infinity_dungeon/deep_space_1.pal", ".gbapal");
static const u16 sDeepSpacePal2[] = INCGFX_U16("graphics/infinity_dungeon/deep_space_2.pal", ".gbapal");
static const u8 sAuraGfx[] = INCGFX_U8("graphics/infinity_dungeon/aura.png", ".4bpp");
static const u16 sAuraPalMega[] = INCGFX_U16("graphics/infinity_dungeon/aura_0.pal", ".gbapal");
static const u16 sAuraPalTotem[] = INCGFX_U16("graphics/infinity_dungeon/aura_1.pal", ".gbapal");
static const u16 sAuraPalLegendary[] = INCGFX_U16("graphics/infinity_dungeon/aura_2.pal", ".gbapal");
static const u16 sPortalPal[] = INCGFX_U16("graphics/infinity_dungeon/portal.png", ".gbapal");

static const u32 *const sThemeTiles[THEME_COUNT] = {sTilesMoon, sTilesAsteroid, sTilesCrystal, sTilesStation};
static const u16 *const sThemePals[THEME_COUNT] = {sTilesMoonPal, sTilesAsteroidPal, sTilesCrystalPal, sTilesStationPal};
static const u16 *const sSpacePals[THEME_COUNT] = {sSpaceMoonPal, sSpaceAsteroidPal, sSpaceCrystalPal, sSpaceStationPal};
// Order in which the caves are visited
static const u8 sCaveThemes[] = {THEME_ASTEROID, THEME_MOON, THEME_CRYSTAL, THEME_STATION};

static const u16 sThemeSongs[THEME_COUNT] = {MUS_INFINITY_MOON, MUS_INFINITY_METEOR, MUS_INFINITY_CRYSTAL, MUS_INFINITY_STATION};

static const u8 sTextWhite[] = {COL_CLEAR, COL_WHITE, COL_SHADOW};
static const u8 sTextYellow[] = {COL_CLEAR, COL_YELLOW, COL_SHADOW};
static const u8 sTextGreen[] = {COL_CLEAR, COL_GREEN, COL_SHADOW};
static const u8 sTextGray[] = {COL_CLEAR, COL_GRAY, COL_SHADOW};

static const u8 sText_Moon[] = _("Mondhöhle");
static const u8 sText_Asteroid[] = _("Meteoritenhöhle");
static const u8 sText_Crystal[] = _("Kristallhöhle");
static const u8 sText_Station[] = _("Raumstation");
static const u8 *const sThemeNames[THEME_COUNT] = {sText_Moon, sText_Asteroid, sText_Crystal, sText_Station};

static const u8 sText_ChooseStarter[] = _("Wähle deinen Starter!");
static const u8 sText_Best[] = _("Rekord: Etage ");
static const u8 sText_Type[] = _("Typ ");
static const u8 sText_Auto[] = _("Auto: ");
static const u8 sText_Lv[] = _("Lv");
static const u8 sText_Slash[] = _("/");
static const u8 sText_Floor[] = _("Etage ");
static const u8 sText_Enemies[] = _("Gegner ");
static const u8 sText_PortalOpenShort[] = _("Portal offen");
static const u8 sText_CaveAhead[] = _("Höhle voraus");
static const u8 sText_PortalOpen[] = _("Das Portal ist offen!");
static const u8 sText_FollowMarker[] = _("Folge dem Stern nach oben.");
static const u8 sText_Boss[] = _("Bosskampf!");
static const u8 sText_LevelUp[] = _("Levelaufstieg!");
static const u8 sText_NewAttackA[] = _("Neue Attacke: A");
static const u8 sText_NewAttack[] = _("Neue Attacke: B");
static const u8 sText_Evolved[] = _("Entwicklung!");
static const u8 sText_Pause[] = _("Pause");
static const u8 sText_PauseHelp[] = _("START: Weiter   SELECT: Aufgeben");
static const u8 sText_Defeated[] = _("Besiegt auf Etage ");
static const u8 sText_PressA[] = _("A: Neuer Versuch");
static const u8 sText_FromLevel[] = _("Ab Lv10 frei wählbar");
static const u8 sText_ChooseAttack[] = _("Wähle deine Attacke für B!");
static const u8 sText_Cursor[] = _("▶");
static const u8 sText_Current[] = _("bisher");
static const u8 sPattern_Ring[] = _("Schüsse in alle Richtungen");
static const u8 sPattern_Fan[] = _("Breiter Fächer auf den Gegner");
static const u8 sPattern_Beam[] = _("Langer Strahl, der alles durchdringt");
static const u8 sPattern_Spiral[] = _("Wirbel, der sich um dich dreht");
static const u8 sPattern_All[] = _("Trifft jeden Gegner im Bild");
static const u8 sPattern_Heal[] = _("Heilt ein Drittel deiner KP");

static const u8 sText_DefeatAll[] = _("Besiege alle Gegner!");
static const u8 sText_GoalOpen[] = _("Ein Ziel fehlt noch!");
static const u8 sText_GoalShards[] = _("Sammle alle Sternsplitter.");
static const u8 sText_GoalChests[] = _("Öffne alle Schatztruhen.");
static const u8 sText_GoalRescue[] = _("Rette das Pokémon im Käfig.");
static const u8 sText_HudShards[] = _("Splitter ");
static const u8 sText_HudChests[] = _("Truhen ");
static const u8 sText_HudRescue[] = _("Rettung ");

static const u8 *const sGoalTexts[] =
{
    [GOAL_NONE]   = sText_Boss,
    [GOAL_SHARDS] = sText_GoalShards,
    [GOAL_CHESTS] = sText_GoalChests,
    [GOAL_RESCUE] = sText_GoalRescue,
};

static const u8 *const sGoalHudTexts[] =
{
    [GOAL_SHARDS] = sText_HudShards,
    [GOAL_CHESTS] = sText_HudChests,
    [GOAL_RESCUE] = sText_HudRescue,
};

static const u8 sText_Horde[] = _("Eine ganze Horde greift an!");
static const u8 sText_Mega[] = _("Ein Mega-Pokémon!");
static const u8 sText_MegaPrefix[] = _("MEGA-");
static const u8 sText_Totem[] = _("Ein Totem-Pokémon mit Helfern!");
static const u8 sText_TotemPrefix[] = _("TOTEM-");
static const u8 sText_Legendary[] = _("Ein legendäres Pokémon!");
static const u8 sText_BossFight[] = _("Der Boss ruft seine Helfer!");
static const u8 sText_Space[] = _("Weltraum");
static const u8 sText_CaveCleared[] = _("Höhle geschafft!");
static const u8 sText_NextGoal[] = _("Nächstes Ziel: ");
static const u8 sText_RestArea[] = _("Rastplatz");
static const u8 sText_RestAreaHelp[] = _("Alle KP wurden aufgefüllt.");
static const u8 sText_Recruit[] = _("A: Ins Team aufnehmen");
static const u8 sText_Joined[] = _("Kämpft jetzt in deinem Team!");
static const u8 sText_Rescued[] = _("Gerettet! Wartet am Rastplatz.");
static const u8 sText_Rare[] = _("Ein seltenes Pokémon!");
static const u8 sText_RareHelp[] = _("Lauf ihm nach und fang es!");
static const u8 sText_Caught[] = _("Gefangen! Es kämpft jetzt mit.");
static const u8 sText_Revived[] = _("Der Beleber rettet dich!");

static const u8 sItem_Potion[] = _("Top-Trank");
static const u8 sItem_PotionHelp[] = _("Alle KP aufgefüllt");
static const u8 sItem_Candy[] = _("Sonderbonbon");
static const u8 sItem_CandyHelp[] = _("Ein Level mehr");
static const u8 sItem_Attack[] = _("Protein");
static const u8 sItem_AttackHelp[] = _("Angriff +10%");
static const u8 sItem_Defense[] = _("Eisen");
static const u8 sItem_DefenseHelp[] = _("Verteidigung +10%");
static const u8 sItem_Speed[] = _("Carbon");
static const u8 sItem_SpeedHelp[] = _("Tempo +5%");
static const u8 sItem_Hp[] = _("KP-Plus");
static const u8 sItem_HpHelp[] = _("Maximale KP +10%");
static const u8 sItem_Revive[] = _("Beleber");
static const u8 sItem_ReviveHelp[] = _("Rettet dich einmal");

static const u8 sType_Normal[] = _("Normal");
static const u8 sType_Fire[] = _("Feuer");
static const u8 sType_Water[] = _("Wasser");
static const u8 sType_Grass[] = _("Pflanze");
static const u8 sType_Electric[] = _("Elektro");
static const u8 sType_Ice[] = _("Eis");
static const u8 sType_Fighting[] = _("Kampf");
static const u8 sType_Poison[] = _("Gift");
static const u8 sType_Ground[] = _("Boden");
static const u8 sType_Flying[] = _("Flug");
static const u8 sType_Psychic[] = _("Psycho");
static const u8 sType_Bug[] = _("Käfer");
static const u8 sType_Rock[] = _("Gestein");
static const u8 sType_Ghost[] = _("Geist");
static const u8 sType_Dragon[] = _("Drache");
static const u8 sType_Dark[] = _("Unlicht");
static const u8 sType_Steel[] = _("Stahl");

static const struct TypeKit sKits[] =
{
    {sType_Normal,   TYPE_NORMAL,   SPECIES_TEDDIURSA,  SE_M_SWIFT},
    {sType_Fire,     TYPE_FIRE,     SPECIES_CHARMANDER, SE_M_FLAMETHROWER},
    {sType_Water,    TYPE_WATER,    SPECIES_TOTODILE,   SE_M_BUBBLE_BEAM},
    {sType_Grass,    TYPE_GRASS,    SPECIES_TREECKO,    SE_M_RAZOR_WIND},
    {sType_Electric, TYPE_ELECTRIC, SPECIES_MAREEP,     SE_M_THUNDERBOLT2},
    {sType_Ice,      TYPE_ICE,      SPECIES_SPHEAL,     SE_M_ICY_WIND},
    {sType_Fighting, TYPE_FIGHTING, SPECIES_MACHOP,     SE_M_COMET_PUNCH},
    {sType_Poison,   TYPE_POISON,   SPECIES_EKANS,      SE_M_BUBBLE},
    {sType_Ground,   TYPE_GROUND,   SPECIES_TRAPINCH,   SE_M_SAND_ATTACK},
    {sType_Flying,   TYPE_FLYING,   SPECIES_PIDGEY,     SE_M_GUST},
    {sType_Psychic,  TYPE_PSYCHIC,  SPECIES_RALTS,      SE_M_PSYBEAM},
    {sType_Bug,      TYPE_BUG,      SPECIES_CATERPIE,   SE_M_STRING_SHOT},
    {sType_Rock,     TYPE_ROCK,     SPECIES_LARVITAR,   SE_M_ROCK_THROW},
    {sType_Ghost,    TYPE_GHOST,    SPECIES_GASTLY,     SE_M_CONFUSE_RAY},
    {sType_Dragon,   TYPE_DRAGON,   SPECIES_BAGON,      SE_M_DRAGON_RAGE},
    {sType_Dark,     TYPE_DARK,     SPECIES_POOCHYENA,  SE_M_BITE},
    {sType_Steel,    TYPE_STEEL,    SPECIES_BELDUM,     SE_M_HARDEN},
};

struct AttackPattern
{
    u16 move;
    u8 pattern;
};

// For all other attacks, see GetAttackPattern
static const struct AttackPattern sAttackPatterns[] =
{
    {MOVE_HYPER_BEAM, PATTERN_BEAM},
    {MOVE_HYDRO_PUMP, PATTERN_BEAM},
    {MOVE_SOLAR_BEAM, PATTERN_BEAM},
    {MOVE_ICE_BEAM, PATTERN_BEAM},
    {MOVE_AURORA_BEAM, PATTERN_BEAM},
    {MOVE_PSYBEAM, PATTERN_BEAM},
    {MOVE_THUNDERBOLT, PATTERN_BEAM},
    {MOVE_FLAMETHROWER, PATTERN_BEAM},
    {MOVE_DRAGON_BREATH, PATTERN_BEAM},
    {MOVE_SHOCK_WAVE, PATTERN_BEAM},
    {MOVE_FOCUS_PUNCH, PATTERN_BEAM},
    {MOVE_TAKE_DOWN, PATTERN_BEAM},
    {MOVE_OUTRAGE, PATTERN_SPIRAL},
    {MOVE_THRASH, PATTERN_SPIRAL},
    {MOVE_GIGA_DRAIN, PATTERN_SPIRAL},
    {MOVE_OVERHEAT, PATTERN_SPIRAL},
    {MOVE_SILVER_WIND, PATTERN_SPIRAL},
    {MOVE_AERIAL_ACE, PATTERN_SPIRAL},
    {MOVE_FLY, PATTERN_SPIRAL},
    {MOVE_DIVE, PATTERN_SPIRAL},
    {MOVE_SUBMISSION, PATTERN_SPIRAL},
    {MOVE_THUNDER, PATTERN_ALL},
    {MOVE_BLIZZARD, PATTERN_ALL},
    {MOVE_PSYCHIC, PATTERN_ALL},
    {MOVE_FUTURE_SIGHT, PATTERN_ALL},
    {MOVE_FACADE, PATTERN_RING},
    {MOVE_SECRET_POWER, PATTERN_RING},
};

struct Pattern
{
    const u8 *description;
    u16 cooldown;
    u8 power;   // Of each shot
    u8 shots;
};

static const struct Pattern sPatterns[PATTERN_COUNT] =
{
    [PATTERN_RING]   = {sPattern_Ring, 480, 110, 10},
    [PATTERN_FAN]    = {sPattern_Fan, 360, 90, 7},
    [PATTERN_BEAM]   = {sPattern_Beam, 420, 50, 14},
    [PATTERN_SPIRAL] = {sPattern_Spiral, 480, 60, 30},
    [PATTERN_ALL]    = {sPattern_All, 600, 90, 0},
    [PATTERN_HEAL]   = {sPattern_Heal, 900, 0, 0},
};

// Levels at which A gets its next attack, and the power of each shot
static const u8 sLevelsA[TIERS_A] = {1, 16, 32};
static const u8 sPowersA[TIERS_A] = {40, 50, 60};
static const u8 sMaxMovePowersA[TIERS_A] = {65, 95, 255};

struct ChestItem
{
    const u8 *name;
    const u8 *description;
    u8 weight;  // Out of 100
};

static const struct ChestItem sChestItems[CHEST_ITEM_COUNT] =
{
    [CHEST_POTION]        = {sItem_Potion,  sItem_PotionHelp,  22},
    [CHEST_LEVEL_CANDY]   = {sItem_Candy,   sItem_CandyHelp,   20},
    [CHEST_ATTACK_BOOST]  = {sItem_Attack,  sItem_AttackHelp,  15},
    [CHEST_DEFENSE_BOOST] = {sItem_Defense, sItem_DefenseHelp, 15},
    [CHEST_SPEED_BOOST]   = {sItem_Speed,   sItem_SpeedHelp,   8},
    [CHEST_HP_BOOST]      = {sItem_Hp,      sItem_HpHelp,      13},
    [CHEST_REVIVE]        = {sItem_Revive,  sItem_ReviveHelp,  7},
};

// Range of base stat totals that random enemies are picked from, per block of floors.
// The last entry is used for all higher blocks.
static const u16 sEnemyStatTotals[][2] =
{
    {180, 310},
    {260, 370},
    {310, 430},
    {370, 480},
    {420, 520},
    {470, 600},
    {500, 680},
};

// These hover without having the Levitate ability or the Flying type.
static const u16 sMagneticSpecies[] =
{
    SPECIES_MAGNEMITE, SPECIES_MAGNETON, SPECIES_BELDUM, SPECIES_METANG,
};

static const u16 sBossSpecies[] =
{
    SPECIES_LUNATONE, SPECIES_SOLROCK, SPECIES_STARMIE, SPECIES_METAGROSS,
    SPECIES_JIRACHI, SPECIES_DEOXYS, SPECIES_MEWTWO, SPECIES_RAYQUAZA,
};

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
        .charBaseIndex = CHARBASE_TILES,
        .mapBaseIndex = MAPBASE_DUNGEON,
        .screenSize = 3,
        .priority = 2,
    },
    {
        .bg = 2,
        .charBaseIndex = CHARBASE_TILES,
        .mapBaseIndex = MAPBASE_SPACE,
        .priority = 3,
    },
};

static const struct WindowTemplate sDungeonWindows[] =
{
    [WIN_TOP] = {
        .bg = 0, .tilemapLeft = 0, .tilemapTop = 0, .width = 30, .height = 2,
        .paletteNum = PAL_TEXT, .baseBlock = 1,
    },
    [WIN_BOTTOM] = {
        .bg = 0, .tilemapLeft = 0, .tilemapTop = 18, .width = 30, .height = 2,
        .paletteNum = PAL_TEXT, .baseBlock = 61,
    },
    [WIN_BANNER] = {
        .bg = 0, .tilemapLeft = 4, .tilemapTop = 2, .width = 22, .height = 4,
        .paletteNum = PAL_TEXT, .baseBlock = 121,
    },
    [WIN_GOAL] = {
        .bg = 0, .tilemapLeft = 21, .tilemapTop = 16, .width = 9, .height = 2,
        .paletteNum = PAL_TEXT, .baseBlock = 209,
    },
    [WIN_MENU] = { // Ends before tile 512, where the dungeon tiles start
        .bg = 0, .tilemapLeft = 2, .tilemapTop = 4, .width = 26, .height = 10,
        .paletteNum = PAL_TEXT, .baseBlock = 227,
    },
    DUMMY_WIN_TEMPLATE,
};

static const struct WindowTemplate sStarterWindows[] =
{
    [WIN_TOP] = {
        .bg = 0, .tilemapLeft = 0, .tilemapTop = 0, .width = 30, .height = 2,
        .paletteNum = PAL_TEXT, .baseBlock = 1,
    },
    [WIN_BOTTOM] = {
        .bg = 0, .tilemapLeft = 0, .tilemapTop = 15, .width = 30, .height = 5,
        .paletteNum = PAL_TEXT, .baseBlock = 61,
    },
    DUMMY_WIN_TEMPLATE,
};

static const struct SpriteSheet sSpriteSheets[] =
{
    {sProjectilesGfx, sizeof(sProjectilesGfx), TAG_PROJECTILES},
    {sHpBarsGfx, sizeof(sHpBarsGfx), TAG_HP_BAR},
    {sDigitsGfx, sizeof(sDigitsGfx), TAG_DIGITS},
    {sBerryGfx, sizeof(sBerryGfx), TAG_BERRY},
    {sMarkerGfx, sizeof(sMarkerGfx), TAG_MARKER},
    {sCursorGfx, sizeof(sCursorGfx), TAG_CURSOR},
    {sPortalGfx, sizeof(sPortalGfx), TAG_PORTAL},
    {sExpOrbGfx, sizeof(sExpOrbGfx), TAG_EXP_ORB},
    {sChestGfx, sizeof(sChestGfx), TAG_CHEST},
    {sCageGfx, sizeof(sCageGfx), TAG_CAGE},
    {sAuraGfx, sizeof(sAuraGfx), TAG_AURA},
    {},
};

static const struct SpritePalette sSpritePalettes[] =
{
    {sAuraPalMega, TAG_AURA},
    {sAuraPalTotem, TAG_AURA + 1},
    {sAuraPalLegendary, TAG_AURA + 2},
    {sProjectilesPal0, TAG_PROJECTILES},
    {sProjectilesPal1, TAG_PROJECTILES + 1},
    {sProjectilesPal2, TAG_PROJECTILES + 2},
    {sProjectilesPal3, TAG_PROJECTILES + 3},
    {sUiPal, TAG_UI},
    {sPortalPal, TAG_PORTAL},
    {},
};

static const struct OamData sOam_8x8 =
{
    .shape = SPRITE_SHAPE(8x8),
    .size = SPRITE_SIZE(8x8),
    .priority = 1,
};

static const struct OamData sOam_16x8 =
{
    .shape = SPRITE_SHAPE(16x8),
    .size = SPRITE_SIZE(16x8),
    .priority = 1,
};

static const struct OamData sOam_16x16 =
{
    .shape = SPRITE_SHAPE(16x16),
    .size = SPRITE_SIZE(16x16),
    .priority = 1,
};

static const struct OamData sOam_32x32 =
{
    .shape = SPRITE_SHAPE(32x32),
    .size = SPRITE_SIZE(32x32),
    .priority = 1,
};

static const struct OamData sOam_Portal =
{
    .shape = SPRITE_SHAPE(32x32),
    .size = SPRITE_SIZE(32x32),
    .priority = 2,
};

#define SIMPLE_TEMPLATE(tag, palTag, oamData, cb)       \
{                                                       \
    .tileTag = tag,                                     \
    .paletteTag = palTag,                               \
    .oam = &oamData,                                    \
    .anims = gDummySpriteAnimTable,                     \
    .images = NULL,                                     \
    .affineAnims = gDummySpriteAffineAnimTable,         \
    .callback = cb,                                     \
}

static const struct SpriteTemplate sProjectileTemplate = SIMPLE_TEMPLATE(TAG_PROJECTILES, TAG_PROJECTILES, sOam_16x16, SpriteCallbackDummy);
static const struct SpriteTemplate sHpBarTemplate = SIMPLE_TEMPLATE(TAG_HP_BAR, TAG_UI, sOam_16x8, SpriteCallbackDummy);
static const struct SpriteTemplate sDigitTemplate = SIMPLE_TEMPLATE(TAG_DIGITS, TAG_UI, sOam_8x8, SpriteCB_Digit);
static const struct SpriteTemplate sBerryTemplate = SIMPLE_TEMPLATE(TAG_BERRY, TAG_UI, sOam_16x16, SpriteCallbackDummy);
static const struct SpriteTemplate sMarkerTemplate = SIMPLE_TEMPLATE(TAG_MARKER, TAG_UI, sOam_16x16, SpriteCallbackDummy);
static const struct SpriteTemplate sCursorTemplate = SIMPLE_TEMPLATE(TAG_CURSOR, TAG_UI, sOam_32x32, SpriteCallbackDummy);
static const struct SpriteTemplate sPortalTemplate = SIMPLE_TEMPLATE(TAG_PORTAL, TAG_PORTAL, sOam_Portal, SpriteCallbackDummy);

static const struct SpriteTemplate sExpOrbTemplate = SIMPLE_TEMPLATE(TAG_EXP_ORB, TAG_UI, sOam_8x8, SpriteCallbackDummy);
static const struct SpriteTemplate sChestTemplate = SIMPLE_TEMPLATE(TAG_CHEST, TAG_UI, sOam_32x32, SpriteCallbackDummy);
static const struct OamData sOam_64x64 =
{
    .shape = SPRITE_SHAPE(64x64),
    .size = SPRITE_SIZE(64x64),
    .priority = 1,
};

static const struct SpriteTemplate sAuraTemplate = SIMPLE_TEMPLATE(TAG_AURA, TAG_AURA, sOam_64x64, SpriteCallbackDummy);
static const struct SpriteTemplate sCageTemplate = SIMPLE_TEMPLATE(TAG_CAGE, TAG_UI, sOam_32x32, SpriteCallbackDummy);

static const struct SpriteTemplate *const sPickupTemplates[] =
{
    [PICKUP_EXP_ORB] = &sExpOrbTemplate,
    [PICKUP_BERRY]   = &sBerryTemplate,
    [PICKUP_CHEST]   = &sChestTemplate,
    [PICKUP_SHARD]   = &sProjectileTemplate, // Looks like an ice crystal
};

static const union AffineAnimCmd sAffineAnim_Small[] =
{
    AFFINEANIMCMD_FRAME(0x160, 0x160, 0, 0),
    AFFINEANIMCMD_END,
};

static const union AffineAnimCmd sAffineAnim_Medium[] =
{
    AFFINEANIMCMD_FRAME(0x190, 0x190, 0, 0),
    AFFINEANIMCMD_END,
};

static const union AffineAnimCmd sAffineAnim_Large[] =
{
    AFFINEANIMCMD_FRAME(0x1C0, 0x1C0, 0, 0),
    AFFINEANIMCMD_END,
};

static const union AffineAnimCmd *const sAffineAnims_Small[] = {sAffineAnim_Small};
static const union AffineAnimCmd *const sAffineAnims_Medium[] = {sAffineAnim_Medium};
static const union AffineAnimCmd *const sAffineAnims_Large[] = {sAffineAnim_Large};

struct EnemyKind
{
    const u8 *prefix;
    const u8 *text;
    const union AffineAnimCmd *const *affineAnims; // Only big ones
    u16 auraPalTag;
    u8 hp;          // This and the next two are in tenths
    u8 attack;
    u8 exp;
    u8 shots;       // Fired at once
};

static const struct EnemyKind sEnemyKinds[KIND_COUNT] =
{
    [KIND_NORMAL]    = {NULL, NULL, NULL, 0, 10, 10, 10, 1},
    [KIND_HORDE]     = {NULL, sText_Horde, NULL, 0, 6, 8, 6, 1},
    [KIND_MEGA]      = {sText_MegaPrefix, sText_Mega, sAffineAnims_Small, TAG_AURA, 25, 13, 40, 3},
    [KIND_TOTEM]     = {sText_TotemPrefix, sText_Totem, sAffineAnims_Medium, TAG_AURA + 1, 30, 12, 40, 3},
    [KIND_LEGENDARY] = {NULL, sText_Legendary, sAffineAnims_Small, TAG_AURA + 2, 30, 12, 60, 5},
    [KIND_BOSS]      = {NULL, sText_BossFight, sAffineAnims_Large, TAG_AURA + 2, 50, 10, 50, 5},
};

// Species that can mega evolve
static const u16 sMegaSpecies[] =
{
    SPECIES_VENUSAUR, SPECIES_CHARIZARD, SPECIES_BLASTOISE, SPECIES_BEEDRILL, SPECIES_PIDGEOT,
    SPECIES_ALAKAZAM, SPECIES_SLOWBRO, SPECIES_GENGAR, SPECIES_KANGASKHAN, SPECIES_PINSIR,
    SPECIES_GYARADOS, SPECIES_AERODACTYL, SPECIES_AMPHAROS, SPECIES_STEELIX, SPECIES_SCIZOR,
    SPECIES_HERACROSS, SPECIES_HOUNDOOM, SPECIES_TYRANITAR, SPECIES_SCEPTILE, SPECIES_BLAZIKEN,
    SPECIES_SWAMPERT, SPECIES_GARDEVOIR, SPECIES_SABLEYE, SPECIES_MAWILE, SPECIES_AGGRON,
    SPECIES_MEDICHAM, SPECIES_MANECTRIC, SPECIES_SHARPEDO, SPECIES_CAMERUPT, SPECIES_ALTARIA,
    SPECIES_BANETTE, SPECIES_ABSOL, SPECIES_GLALIE, SPECIES_SALAMENCE, SPECIES_METAGROSS,
};

// The strongest ones are last and only appear on high floors
static const u16 sLegendarySpecies[] =
{
    SPECIES_ARTICUNO, SPECIES_ZAPDOS, SPECIES_MOLTRES, SPECIES_RAIKOU, SPECIES_ENTEI, SPECIES_SUICUNE,
    SPECIES_REGIROCK, SPECIES_REGICE, SPECIES_REGISTEEL, SPECIES_LATIAS, SPECIES_LATIOS, SPECIES_CELEBI,
    SPECIES_MEW, SPECIES_JIRACHI, SPECIES_LUGIA, SPECIES_HO_OH, SPECIES_KYOGRE, SPECIES_GROUDON,
    SPECIES_DEOXYS, SPECIES_MEWTWO, SPECIES_RAYQUAZA,
};

static const s8 sNeighborX[] = {0, 0, -1, 1};
static const s8 sNeighborY[] = {-1, 1, 0, 0};

// ---------------------------------------------------------------------------
// Shared screen setup
// ---------------------------------------------------------------------------

static void VBlankCB_InfinityDungeon(void)
{
    LoadOam();
    ProcessSpriteCopyRequests();
    TransferPlttBuffer();
}

static void RunScreen(void)
{
    RunTasks();
    AnimateSprites();
    BuildOamBuffer();
    UpdatePaletteFade();
}

static void PlaySongIfNew(u16 song)
{
    if (sCurrentSong != song)
    {
        sCurrentSong = song;
        PlayBGM(song);
    }
}

// Leaves the screen black with both backgrounds and all sprite graphics loaded.
// Uses the tiles from SPACE_TILE_OFFSET on and the palettes 0, 2 and 3.
void LoadInfinityDeepSpace(u8 charBase, u8 mapBase)
{
    LZ77UnCompVram(sDeepSpaceGfx, (void *)(BG_CHAR_ADDR(charBase) + SPACE_TILE_OFFSET * TILE_SIZE_4BPP));
    DmaCopy16(3, sDeepSpaceMap, (void *)BG_SCREEN_ADDR(mapBase), sizeof(sDeepSpaceMap));
    LoadPalette(sDeepSpacePal0, BG_PLTT_ID(PAL_SPACE), PLTT_SIZE_4BPP);
    LoadPalette(sDeepSpacePal1, BG_PLTT_ID(PAL_PLANETS), PLTT_SIZE_4BPP);
    LoadPalette(sDeepSpacePal2, BG_PLTT_ID(PAL_PLANETS + 1), PLTT_SIZE_4BPP);
}

static void SetUpScreen(u8 theme, const struct WindowTemplate *windows, bool32 deepSpace)
{
    u32 x, y;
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
    FreeAllSpritePalettes();
    ResetOamRange(0, 128);
    LoadOam();

    ClearScheduledBgCopiesToVram();
    ResetBgsAndClearDma3BusyFlags(0);
    InitBgsFromTemplates(0, sBgTemplates, ARRAY_COUNT(sBgTemplates));
    for (x = 0; x < 3; x++)
    {
        ChangeBgX(x, 0, BG_COORD_SET);
        ChangeBgY(x, 0, BG_COORD_SET);
    }
    InitWindows(windows);
    DeactivateAllTextPrinters();

    LZ77UnCompVram(sThemeTiles[theme], (void *)BG_CHAR_ADDR(CHARBASE_TILES));
    if (deepSpace)
    {
        LoadInfinityDeepSpace(CHARBASE_TILES, MAPBASE_SPACE);
    }
    else
    {
        LZ77UnCompVram(sSpaceGfx, (void *)(BG_CHAR_ADDR(CHARBASE_TILES) + SPACE_TILE_OFFSET * TILE_SIZE_4BPP));
        tilemap = (u16 *)BG_SCREEN_ADDR(MAPBASE_SPACE);
        for (y = 0; y < 32; y++)
        {
            for (x = 0; x < 32; x++)
                tilemap[y * 32 + x] = (SPACE_TILE_OFFSET + (y % 16) * 16 + (x % 16)) | (PAL_SPACE << 12);
        }
        LoadPalette(sSpacePals[theme], BG_PLTT_ID(PAL_SPACE), PLTT_SIZE_4BPP);
    }

    LoadPalette(sThemePals[theme], BG_PLTT_ID(PAL_DUNGEON), PLTT_SIZE_4BPP);
    LoadPalette(sHudPal, BG_PLTT_ID(PAL_TEXT), PLTT_SIZE_4BPP);
    LoadSpriteSheets(sSpriteSheets);
    LoadSpritePalettes(sSpritePalettes);
    LoadMonIconPalettes();

    SetGpuReg(REG_OFFSET_DISPCNT, DISPCNT_OBJ_ON | DISPCNT_OBJ_1D_MAP);
}

static void ShowScreen(MainCallback callback)
{
    ShowBg(0);
    ShowBg(1);
    ShowBg(2);
    BlendPalettes(PALETTES_ALL, 16, RGB_BLACK);
    BeginNormalPaletteFade(PALETTES_ALL, 0, 16, 0, RGB_BLACK);
    SetVBlankCallback(VBlankCB_InfinityDungeon);
    SetMainCallback2(callback);
}

static void Print(u8 windowId, u8 x, u8 y, const u8 *color, const u8 *str)
{
    AddTextPrinterParameterized3(windowId, FONT_SMALL_NARROW, x, y, color, TEXT_SKIP_DRAW, str);
}

static void DrawBar(u8 windowId, u32 x, u32 y, u32 width, u32 height, u32 value, u32 max, u8 color)
{
    u32 filled = value * width / max;

    if (filled == 0 && value != 0)
        filled = 1;
    FillWindowPixelRect(windowId, PIXEL_FILL(COL_SLOT), x, y, width, height);
    if (filled != 0)
        FillWindowPixelRect(windowId, PIXEL_FILL(color), x, y, filled, height);
}

// A bar with a glowing frame, rounded corners and a shine on the filled part.
static void DrawFramedBar(u8 windowId, u32 x, u32 y, u32 width, u32 height, u32 value, u32 max, u8 color)
{
    u32 filled = value * width / max;

    FillWindowPixelRect(windowId, PIXEL_FILL(COL_GLOW), x, y - 1, width, height + 2);
    FillWindowPixelRect(windowId, PIXEL_FILL(COL_GLOW), x - 1, y, width + 2, height);
    DrawBar(windowId, x, y, width, height, value, max, color);
    if (filled > 2)
        FillWindowPixelRect(windowId, PIXEL_FILL(COL_WHITE), x + 1, y + 1, filled - 2, 1);
}

static void DrawButtonIcon(u8 windowId, u32 button, u32 x, u32 y)
{
    BlitBitmapToWindow(windowId, sHudButtonsGfx + button * 4 * TILE_SIZE_4BPP, x, y, 16, 16);
}

// ---------------------------------------------------------------------------
// Starter select
// ---------------------------------------------------------------------------

#define STARTER_COLUMNS 6

// Returns the level at which the species evolves and sets the target. 0 if it does not evolve.
// There are no stones, trades or friendship here, so those evolutions have a fixed level.
static u32 GetNextForm(u16 species, u8 seed, u16 *target)
{
    const struct Evolution *evolutions = gEvolutionTable[species];
    const struct Evolution *evolution;
    u32 i;
    u32 count = 0;

    for (i = 0; i < EVOS_PER_MON; i++)
    {
        if (evolutions[i].method != 0 && evolutions[i].method != EVO_LEVEL_SHEDINJA)
            count++;
    }
    if (count == 0)
        return 0;
    evolution = &evolutions[seed % count]; // The entries are at the start of the list
    *target = evolution->targetSpecies;
    switch (evolution->method)
    {
    case EVO_LEVEL:
    case EVO_LEVEL_ATK_GT_DEF:
    case EVO_LEVEL_ATK_EQ_DEF:
    case EVO_LEVEL_ATK_LT_DEF:
    case EVO_LEVEL_SILCOON:
    case EVO_LEVEL_CASCOON:
    case EVO_LEVEL_NINJASK:
        return evolution->param;
    case EVO_FRIENDSHIP:
    case EVO_FRIENDSHIP_DAY:
    case EVO_FRIENDSHIP_NIGHT:
        return 18;
    default:
        return 32;
    }
}

static bool32 IsUsableAttack(u16 move)
{
    const struct BattleMove *info = &gBattleMoves[move];

    return info->power >= 10 && info->effect != EFFECT_EXPLOSION && info->effect != EFFECT_DREAM_EATER
        && info->effect != EFFECT_SNORE;
}

static u32 AddUniqueMove(u16 *pool, u32 count, u16 move)
{
    u32 i;

    if (count == MAX_ATTACK_POOL || !IsUsableAttack(move))
        return count;
    for (i = 0; i < count; i++)
    {
        if (pool[i] == move)
            return count;
    }
    pool[count] = move;
    return count + 1;
}

// All attacks that the species and its evolutions can learn by level or from TMs and HMs
static u32 CollectAttacks(u16 species, u8 seed, u16 *pool)
{
    u32 i;
    u32 count = 0;
    const u16 *learnset;

    for (;;)
    {
        learnset = gLevelUpLearnsets[species];
        for (i = 0; learnset[i] != LEVEL_UP_END; i++)
            count = AddUniqueMove(pool, count, learnset[i] & LEVEL_UP_MOVE_ID);
        for (i = 0; i < NUM_TECHNICAL_MACHINES + NUM_HIDDEN_MACHINES; i++)
        {
            if (CanSpeciesLearnTMHM(species, i))
                count = AddUniqueMove(pool, count, ItemIdToBattleMoveId(ITEM_TM01 + i));
        }
        if (GetNextForm(species, seed, &species) == 0)
            return count;
    }
}

// The strongest attack up to maxPower, or else the weakest one. type can be ANY_TYPE.
static u16 PickAttack(const u16 *pool, u32 count, u8 type, u32 maxPower, u16 exclude)
{
    u32 i, power;
    u32 strongest = 0;
    u32 weakest = 0xFFFF;
    u16 best = MOVE_NONE;
    u16 fallback = MOVE_NONE;

    for (i = 0; i < count; i++)
    {
        power = gBattleMoves[pool[i]].power;
        if (pool[i] == exclude || (type != ANY_TYPE && gBattleMoves[pool[i]].type != type))
            continue;
        if (power <= maxPower && power > strongest)
        {
            strongest = power;
            best = pool[i];
        }
        if (power < weakest)
        {
            weakest = power;
            fallback = pool[i];
        }
    }
    return best != MOVE_NONE ? best : fallback;
}

// The automatic attack is the weakest one of the type. Returns FALSE if there are not enough.
static bool32 FindStarterMoves(u16 species, u8 type, u8 seed, struct StarterMoves *moves)
{
    u16 pool[MAX_ATTACK_POOL];
    u32 i;
    u32 count = CollectAttacks(species, seed, pool);

    if (count < MIN_STARTER_ATTACKS)
        return FALSE;
    moves->automatic = PickAttack(pool, count, type, 0, MOVE_NONE);
    if (moves->automatic == MOVE_NONE)
        return FALSE;
    for (i = 0; i < TIERS_A; i++)
    {
        moves->a[i] = PickAttack(pool, count, type, sMaxMovePowersA[i], moves->automatic);
        if (moves->a[i] == MOVE_NONE)
            moves->a[i] = PickAttack(pool, count, ANY_TYPE, sMaxMovePowersA[i], moves->automatic);
        if (moves->a[i] == MOVE_NONE)
            return FALSE;
    }
    return TRUE;
}

static bool32 IsStarterTaken(u16 species, u32 count)
{
    u32 i;

    for (i = 0; i < count; i++)
    {
        if (sStarters[i] == species)
            return TRUE;
    }
    return FALSE;
}

// Picks a weak unevolved Pokémon of each type.
static void GenerateStarters(void)
{
    struct StarterMoves moves;
    const struct SpeciesInfo *info;
    u32 i, j, total, tries;
    u16 species;
    bool8 *isEvolved = AllocZeroed(NUM_SPECIES);

    for (i = 1; i < NUM_SPECIES; i++)
    {
        for (j = 0; j < EVOS_PER_MON; j++)
        {
            if (gEvolutionTable[i][j].method != 0)
                isEvolved[gEvolutionTable[i][j].targetSpecies] = TRUE;
        }
    }

    // The random numbers are one long sequence, and starting at a slightly different point
    // of it leads to almost the same Pokémon. So jump to another part of it.
    SeedRng(Random() ^ gMain.vblankCounter1);
    sEvolutionSeed = Random();
    for (i = 0; i < ARRAY_COUNT(sStarters); i++)
    {
        sStarters[i] = sKits[i].species;
        for (tries = 0; tries < 3000; tries++)
        {
            species = 1 + Random() % (NUM_SPECIES - 1);
            info = &gSpeciesInfo[species];
            if ((info->types[0] != sKits[i].type && info->types[1] != sKits[i].type)
             || isEvolved[species] || IsSpecialSpecies(species)
             || (species >= SPECIES_OLD_UNOWN_B && species <= SPECIES_OLD_UNOWN_Z))
                continue;
            total = info->baseHP + info->baseAttack + info->baseDefense
                  + info->baseSpeed + info->baseSpAttack + info->baseSpDefense;
            // After many tries, stronger ones are fine too
            if (total > (tries < 2000 ? 360 : 480) || IsStarterTaken(species, i)
             || !FindStarterMoves(species, sKits[i].type, sEvolutionSeed, &moves))
                continue;
            sStarters[i] = species;
            break;
        }
    }
    Free(isEvolved);
}

static void DrawStarterInfo(void)
{
    const struct TypeKit *kit = &sKits[sCursorPos];
    struct StarterMoves moves;
    u8 *str;

    FindStarterMoves(sStarters[sCursorPos], kit->type, sEvolutionSeed, &moves);
    CopyToWindowPixelBuffer(WIN_BOTTOM, sHudInfoGfx, sizeof(sHudInfoGfx), 0);
    Print(WIN_BOTTOM, 6, 1, sTextYellow, gSpeciesNames[sStarters[sCursorPos]]);
    str = StringCopy(gStringVar4, sText_Type);
    StringCopy(str, kit->name);
    Print(WIN_BOTTOM, 78, 1, sTextWhite, gStringVar4);
    str = StringCopy(gStringVar4, sText_Auto);
    StringCopy(str, gMoveNames[moves.automatic]);
    Print(WIN_BOTTOM, 148, 1, sTextWhite, gStringVar4);
    DrawButtonIcon(WIN_BOTTOM, 0, 6, 13);
    Print(WIN_BOTTOM, 21, 13, sTextWhite, gMoveNames[moves.a[0]]);
    DrawButtonIcon(WIN_BOTTOM, 1, 6, 26);
    Print(WIN_BOTTOM, 21, 26, sTextGray, sText_FromLevel);
    CopyWindowToVram(WIN_BOTTOM, COPYWIN_GFX);
}

static void MoveStarterCursor(void)
{
    struct Sprite *sprite = &gSprites[sCursorSpriteId];

    sprite->x = 20 + (sCursorPos % STARTER_COLUMNS) * 40;
    sprite->y = 34 + (sCursorPos / STARTER_COLUMNS) * 32;
}

void CB2_InitInfinityStarterSelect(void)
{
    u32 i;
    u8 *str;

    SetUpScreen(THEME_CRYSTAL, sStarterWindows, TRUE);
    sStarterChosen = FALSE;
    GenerateStarters();

    for (i = 0; i < ARRAY_COUNT(sKits); i++)
    {
        sStarterSpriteIds[i] = CreateMonIcon(sStarters[i], SpriteCallbackDummy,
                                             20 + (i % STARTER_COLUMNS) * 40,
                                             32 + (i / STARTER_COLUMNS) * 32, 1, 0, TRUE);
    }
    sCursorSpriteId = CreateSprite(&sCursorTemplate, 0, 0, 0);
    MoveStarterCursor();

    CopyToWindowPixelBuffer(WIN_TOP, sHudTopGfx, sizeof(sHudTopGfx), 0);
    FillWindowPixelRect(WIN_TOP, PIXEL_FILL(COL_GLOW), 0, 15, 240, 1);
    Print(WIN_TOP, 6, 1, sTextWhite, sText_ChooseStarter);
    if (sRun.bestFloor != 0)
    {
        str = StringCopy(gStringVar4, sText_Best);
        ConvertIntToDecimalStringN(str, sRun.bestFloor, STR_CONV_MODE_LEFT_ALIGN, 4);
        Print(WIN_TOP, 150, 1, sTextYellow, gStringVar4);
    }
    PutWindowTilemap(WIN_TOP);
    PutWindowTilemap(WIN_BOTTOM);
    CopyWindowToVram(WIN_TOP, COPYWIN_GFX);
    DrawStarterInfo();
    CopyBgTilemapBufferToVram(0);

    PlaySongIfNew(MUS_INFINITY_SPACE);
    ShowScreen(CB2_StarterSelect);
}

static void StartRun(void)
{
    u16 bestFloor = sRun.bestFloor;

    memset(&sRun, 0, sizeof(sRun));
    sRun.bestFloor = bestFloor;
    sRun.kit = sCursorPos;
    sRun.starter = sStarters[sCursorPos];
    sRun.species = sRun.starter;
    sRun.evolutionSeed = sEvolutionSeed;
    FindStarterMoves(sRun.starter, sKits[sRun.kit].type, sRun.evolutionSeed, &sRun.moves);
    sRun.level = START_LEVEL;
    sRun.floor = 1; // HP are filled up when the first floor loads
}

static void CB2_StarterSelect(void)
{
    s32 pos = sCursorPos;

    SetGpuReg(REG_OFFSET_BG2HOFS, gMain.vblankCounter1 >> 3);
    SetGpuReg(REG_OFFSET_BG2VOFS, 66); // Hides the large planet, which would distract from the Pokémon
    if (!gPaletteFade.active)
    {
        if (sStarterChosen)
        {
            StartRun();
            SetMainCallback2(CB2_InitFloor);
            return;
        }

        if (JOY_NEW(DPAD_LEFT))
            pos--;
        else if (JOY_NEW(DPAD_RIGHT))
            pos++;
        else if (JOY_NEW(DPAD_UP))
            pos -= STARTER_COLUMNS;
        else if (JOY_NEW(DPAD_DOWN))
            pos += STARTER_COLUMNS;

        if (pos != sCursorPos && pos >= 0 && pos < (s32)ARRAY_COUNT(sKits))
        {
            sCursorPos = pos;
            PlaySE(SE_SELECT);
            MoveStarterCursor();
            DrawStarterInfo();
        }
        else if (JOY_NEW(A_BUTTON))
        {
            PlayCry_Normal(sStarters[sCursorPos], 0);
            BeginNormalPaletteFade(PALETTES_ALL, 1, 0, 16, RGB_BLACK);
            sStarterChosen = TRUE;
        }
    }
    UpdateMonIconFrame(&gSprites[sStarterSpriteIds[sCursorPos]]);
    RunScreen();
}

// ---------------------------------------------------------------------------
// Floor generation
// ---------------------------------------------------------------------------

static bool32 IsFloorCell(s32 x, s32 y)
{
    if (x < 0 || y < 0 || x >= MAP_SIZE || y >= MAP_SIZE)
        return FALSE;
    return sDungeon->isFloor[y][x];
}

static u32 Carve(s32 left, s32 top, s32 width, s32 height)
{
    s32 x, y;
    u32 carved = 0;

    for (y = top; y < top + height; y++)
    {
        for (x = left; x < left + width; x++)
        {
            if (x < MAP_MARGIN || y < MAP_MARGIN || x >= MAP_SIZE - MAP_MARGIN || y >= MAP_SIZE - MAP_MARGIN)
                continue;
            if (!sDungeon->isFloor[y][x])
            {
                sDungeon->isFloor[y][x] = TRUE;
                carved++;
            }
        }
    }
    return carved;
}

// Random walk with a wide brush. Every cell it carves is connected.
static void GenerateCave(u32 targetCells)
{
    s32 x = MAP_SIZE / 2;
    s32 y = MAP_SIZE / 2;
    u32 cells = Carve(x - 1, y - 1, 4, 4);
    u32 steps, i, dir;

    for (i = 0; i < 1000 && cells < targetCells; i++)
    {
        dir = Random() % 4;
        for (steps = 2 + Random() % 5; steps != 0; steps--)
        {
            x += sNeighborX[dir];
            y += sNeighborY[dir];
            if (x < MAP_MARGIN || x > MAP_SIZE - MAP_MARGIN - 2 || y < MAP_MARGIN || y > MAP_SIZE - MAP_MARGIN - 2)
            {
                x -= sNeighborX[dir];
                y -= sNeighborY[dir];
                break;
            }
            cells += Carve(x, y, 2, 2);
        }
        if (Random() % 4 == 0)
            cells += Carve(x - 1, y - 1, 4, 3);
    }
}

// Rectangular rooms, each joined to the previous one by a two cell wide corridor.
static void GenerateRooms(u32 roomCount)
{
    s32 x, y, width, height;
    s32 lastX = 0;
    s32 lastY = 0;
    u32 i;

    for (i = 0; i < roomCount; i++)
    {
        width = 5 + Random() % 4;
        height = 4 + Random() % 3;
        x = MAP_MARGIN + Random() % (MAP_SIZE - 2 * MAP_MARGIN - width);
        y = MAP_MARGIN + Random() % (MAP_SIZE - 2 * MAP_MARGIN - height);
        Carve(x, y, width, height);
        x += width / 2 - 1;
        y += height / 2 - 1;
        if (i != 0)
        {
            Carve(min(x, lastX), lastY, abs(x - lastX) + 2, 2);
            Carve(x, min(y, lastY), 2, abs(y - lastY) + 2);
        }
        lastX = x;
        lastY = y;
    }
}

#define SPACE_ENTRANCE_X 15
#define SPACE_ENTRANCE_Y 8

// In space the player can move everywhere except through the rocks, so the cells that
// are not floor are the next cave in the middle and some debris around it.
static void GenerateSpace(void)
{
    s32 x, y;
    u32 i;

    Carve(MAP_MARGIN, MAP_MARGIN, MAP_SIZE - 2 * MAP_MARGIN, MAP_SIZE - 2 * MAP_MARGIN);
    for (y = 0; y < 4; y++)
    {
        for (x = 10 + (y == 0) * 2 + (y == 1); x <= 21 - (y == 0) * 2 - (y == 1); x++)
            sDungeon->isFloor[SPACE_ENTRANCE_Y - 3 + y][x] = FALSE;
    }
    for (i = 0; i < 12; i++)
    {
        x = 4 + Random() % 24;
        y = 12 + Random() % 12;
        if (x < SPACE_ENTRANCE_X - 1 || x > SPACE_ENTRANCE_X + 1)
            sDungeon->isFloor[y][x] = FALSE;
    }
}

static bool32 IsSpaceRock(s32 x, s32 y)
{
    return x >= MAP_MARGIN && x < MAP_SIZE - MAP_MARGIN
        && y >= MAP_MARGIN && y < MAP_SIZE - MAP_MARGIN && !sDungeon->isFloor[y][x];
}

static u32 ChooseSpaceMetatile(s32 x, s32 y)
{
    if (x == SPACE_ENTRANCE_X && y == SPACE_ENTRANCE_Y)
        return META_ENTRANCE;
    if (IsSpaceRock(x, y))
    {
        if (y == SPACE_ENTRANCE_Y)
            return Random() % 4 == 0 ? META_WALL_FACE_DETAIL : META_WALL_FACE;
        return Random() % 4 == 0 ? META_WALL_TOP_DETAIL : META_WALL_TOP;
    }
    if (IsSpaceRock(x, y - 1))
        return META_RIM;
    return META_VOID;
}

static u32 ChooseMetatile(s32 x, s32 y)
{
    s32 i, j;
    u32 random = Random() % 32;

    if (IsFloorCell(x, y))
    {
        if (random < 18)
            return META_FLOOR;
        if (random < 27)
            return META_FLOOR_2;
        if (random < 31)
            return META_FLOOR_3;
        return META_FLOOR_DETAIL;
    }
    if (IsFloorCell(x, y + 1))
        return random < 5 ? META_WALL_FACE_DETAIL : META_WALL_FACE;
    // One extra row below so that wall faces get a top as well
    for (j = -1; j <= 2; j++)
    {
        for (i = -1; i <= 1; i++)
        {
            if (IsFloorCell(x + i, y + j))
                return random < 4 ? META_WALL_TOP_DETAIL : META_WALL_TOP;
        }
    }
    // Below the lowest wall: the underside of the island
    for (i = -1; i <= 1; i++)
    {
        if (IsFloorCell(x + i, y - 2))
            return META_RIM;
    }
    return META_VOID;
}

static void DrawMap(void)
{
    s32 x, y;
    u32 tile, block;
    u16 *dst;

    for (y = 0; y < MAP_SIZE; y++)
    {
        for (x = 0; x < MAP_SIZE; x++)
        {
            // The 64x64 tile background consists of four 32x32 blocks
            block = (y / 16) * 2 + x / 16;
            dst = (u16 *)BG_SCREEN_ADDR(MAPBASE_DUNGEON + block) + (y % 16) * 64 + (x % 16) * 2;
            tile = sRun.area == AREA_SPACE ? ChooseSpaceMetatile(x, y) : ChooseMetatile(x, y);
            tile = tile * 4 | (PAL_DUNGEON << 12);
            dst[0] = tile;
            dst[1] = tile + 1;
            dst[32] = tile + 2;
            dst[33] = tile + 3;
        }
    }
}

// Fills dist with the walking distance of every cell to the given one.
// Returns the cell that is farthest away.
static u32 CalculateDistances(u32 startX, u32 startY)
{
    u32 head = 0;
    u32 tail = 0;
    u32 cell = 0;
    u32 i, x, y, nextX, nextY, dist;
    struct Dungeon *d = sDungeon;

    memset(d->dist, UNREACHED, sizeof(d->dist));
    d->dist[startY][startX] = 0;
    d->queue[tail++] = startY * MAP_SIZE + startX;
    while (head != tail)
    {
        cell = d->queue[head++];
        x = cell % MAP_SIZE;
        y = cell / MAP_SIZE;
        dist = d->dist[y][x] + 1;
        if (dist == UNREACHED)
            break;
        for (i = 0; i < 4; i++)
        {
            // Floor never touches the edge of the map, so this stays in bounds
            nextX = x + sNeighborX[i];
            nextY = y + sNeighborY[i];
            if (d->isFloor[nextY][nextX] && d->dist[nextY][nextX] == UNREACHED)
            {
                d->dist[nextY][nextX] = dist;
                d->queue[tail++] = nextY * MAP_SIZE + nextX;
            }
        }
    }
    return cell;
}

static u32 RandomFloorCell(u32 minDistance)
{
    u32 i, cell;

    for (i = 0; i < 2000; i++)
    {
        cell = Random() % (MAP_SIZE * MAP_SIZE);
        if (sDungeon->isFloor[cell / MAP_SIZE][cell % MAP_SIZE]
         && sDungeon->dist[cell / MAP_SIZE][cell % MAP_SIZE] >= minDistance
         && sDungeon->dist[cell / MAP_SIZE][cell % MAP_SIZE] != UNREACHED)
            return cell;
        if (i % 200 == 199 && minDistance != 0)
            minDistance--;
    }
    return (MAP_SIZE / 2) * MAP_SIZE + MAP_SIZE / 2;
}

// ---------------------------------------------------------------------------
// Stats and damage
// ---------------------------------------------------------------------------

static u32 CalcStat(u32 base, u32 level)
{
    return base * 2 * level / 100 + 5;
}

static u32 CalcMaxHp(u16 species, u32 level)
{
    return gSpeciesInfo[species].baseHP * 2 * level / 100 + level + 10;
}

// Fights last many hits here, so the player has more HP than a Pokémon of that level.
static u32 CalcPlayerMaxHp(void)
{
    return CalcMaxHp(sRun.species, sRun.level) * 2 * (10 + sRun.boosts[CHEST_HP_BOOST]) / 10;
}

// 10 is neutral. A type without effect still does a little damage, because the
// player only has attacks of a single type and has to defeat every enemy.
static u32 CalcTypeModifier(u8 moveType, u16 defender)
{
    u32 i, multiplier;
    u32 modifier = 40;
    u8 type1 = gSpeciesInfo[defender].types[0];
    u8 type2 = gSpeciesInfo[defender].types[1];

    for (i = 0; TYPE_EFFECT_ATK_TYPE(i) != TYPE_ENDTABLE; i += 3)
    {
        if (TYPE_EFFECT_ATK_TYPE(i) != moveType)
            continue;
        multiplier = TYPE_EFFECT_MULTIPLIER(i);
        if (multiplier == TYPE_MUL_NO_EFFECT)
            multiplier = 3;
        if (TYPE_EFFECT_DEF_TYPE(i) == type1)
            modifier = modifier * multiplier / 10;
        if (TYPE_EFFECT_DEF_TYPE(i) == type2 && type1 != type2)
            modifier = modifier * multiplier / 10;
    }
    return modifier / 4;
}

static u32 CalcDamage(u16 attacker, u32 attackerLevel, u16 defender, u32 defenderLevel, u32 power, u8 type, u32 *modifier)
{
    const struct SpeciesInfo *atk = &gSpeciesInfo[attacker];
    const struct SpeciesInfo *def = &gSpeciesInfo[defender];
    u32 attack, defense, damage;

    if (type < TYPE_MYSTERY) // Physical type
    {
        attack = CalcStat(atk->baseAttack, attackerLevel);
        defense = CalcStat(def->baseDefense, defenderLevel);
    }
    else
    {
        attack = CalcStat(atk->baseSpAttack, attackerLevel);
        defense = CalcStat(def->baseSpDefense, defenderLevel);
    }
    damage = (2 * attackerLevel / 5 + 2) * power * attack / defense / 50 + 2;
    *modifier = CalcTypeModifier(type, defender);
    damage = damage * *modifier / 10;
    damage = damage * (85 + Random() % 16) / 100;
    return damage != 0 ? damage : 1;
}

static bool32 DoesSpeciesHover(u16 species)
{
    const struct SpeciesInfo *info = &gSpeciesInfo[species];
    u32 i;

    if (info->types[0] == TYPE_FLYING || info->types[1] == TYPE_FLYING
     || info->abilities[0] == ABILITY_LEVITATE || info->abilities[1] == ABILITY_LEVITATE)
        return TRUE;
    for (i = 0; i < ARRAY_COUNT(sMagneticSpecies); i++)
    {
        if (sMagneticSpecies[i] == species)
            return TRUE;
    }
    return FALSE;
}

// In 1/256 pixels per frame
static u32 CalcPlayerSpeed(u16 species)
{
    u32 speed = (130 + gSpeciesInfo[species].baseSpeed) * 6 / 5;

    if (DoesSpeciesHover(species))
        speed = speed * 5 / 4;
    return speed;
}

static u32 CalcEnemySpeed(u16 species)
{
    return CalcPlayerSpeed(species) * 25 / 48;
}

static bool32 IsBossFloor(void)
{
    return sRun.area == AREA_DUNGEON && sRun.floor % BOSS_INTERVAL == 0;
}

static u32 GetFloorBlock(void)
{
    if (sRun.area != AREA_DUNGEON) // Other areas are on the way to the next block
        return sRun.floor / FLOORS_PER_BLOCK;
    return (sRun.floor - 1) / FLOORS_PER_BLOCK;
}

static u8 GetCaveTheme(void)
{
    return sCaveThemes[GetFloorBlock() / (FLOORS_PER_CAVE / FLOORS_PER_BLOCK) % ARRAY_COUNT(sCaveThemes)];
}

static u32 ExpToNextLevel(void)
{
    return sRun.level * 10 + 10;
}

// ---------------------------------------------------------------------------
// Interface
// ---------------------------------------------------------------------------

static u8 GetAttackPattern(u16 move);

static u32 GetTierA(void)
{
    u32 tier = TIERS_A - 1;

    while (tier != 0 && sRun.level < sLevelsA[tier])
        tier--;
    return tier;
}

// Skips the attack that the player has picked for B.
static u16 GetMoveA(void)
{
    const u16 *moves = sRun.moves.a;
    u32 tier = GetTierA();

    while (tier != 0 && moves[tier] == sRun.attackB)
        tier--;
    return moves[tier];
}

// Stronger attacks do more damage, but not as much as their numbers say.
static u8 GetShotPowerB(void)
{
    u32 power = min(max(gBattleMoves[sRun.attackB].power, 40), 150);

    return sPatterns[GetAttackPattern(sRun.attackB)].power * (power + 40) / 120;
}

static u8 GetAttackPattern(u16 move)
{
    const struct BattleMove *info = &gBattleMoves[move];
    u32 i;

    switch (info->effect)
    {
    case EFFECT_RESTORE_HP:
    case EFFECT_REST:
    case EFFECT_MORNING_SUN:
    case EFFECT_SYNTHESIS:
    case EFFECT_MOONLIGHT:
    case EFFECT_SOFTBOILED:
        return PATTERN_HEAL;
    }
    for (i = 0; i < ARRAY_COUNT(sAttackPatterns); i++)
    {
        if (sAttackPatterns[i].move == move)
            return sAttackPatterns[i].pattern;
    }
    if (info->target == MOVE_TARGET_FOES_AND_ALLY)
        return PATTERN_ALL;
    if (info->target == MOVE_TARGET_BOTH || (info->flags & FLAG_MAKES_CONTACT))
        return PATTERN_FAN;
    return PATTERN_RING;
}

// The kit has the name and the sound of the type.
static const struct TypeKit *GetKitOfType(u8 type)
{
    u32 i;

    for (i = 0; i < ARRAY_COUNT(sKits) - 1; i++)
    {
        if (sKits[i].type == type)
            break;
    }
    return &sKits[i];
}

static void DrawExpBar(void)
{
    DrawBar(WIN_TOP, 0, 14, 240, 2, sRun.exp, ExpToNextLevel(), COL_BLUE);
}

static void DrawCooldownBars(void)
{
    u32 cooldown;

    DrawBar(WIN_BOTTOM, 17, 13, 64, 2, COOLDOWN_A - sDungeon->cooldownA, COOLDOWN_A,
            sDungeon->cooldownA == 0 ? COL_GREEN : COL_YELLOW);
    if (sRun.attackB != MOVE_NONE)
    {
        cooldown = sPatterns[GetAttackPattern(sRun.attackB)].cooldown;
        DrawBar(WIN_BOTTOM, 103, 13, 64, 2, cooldown - sDungeon->cooldownB, cooldown,
                sDungeon->cooldownB == 0 ? COL_GREEN : COL_YELLOW);
    }
}

static void DrawTopWindow(void)
{
    u8 *str;
    u32 hp = sRun.hp;
    u32 maxHp = sDungeon->maxHp;

    CopyToWindowPixelBuffer(WIN_TOP, sHudTopGfx, sizeof(sHudTopGfx), 0);
    Print(WIN_TOP, 3, 0, sTextWhite, gSpeciesNames[sRun.species]);
    str = StringCopy(gStringVar4, sText_Lv);
    ConvertIntToDecimalStringN(str, sRun.level, STR_CONV_MODE_LEFT_ALIGN, 3);
    Print(WIN_TOP, 58, 0, sTextYellow, gStringVar4);
    DrawFramedBar(WIN_TOP, 84, 4, 60, 6, hp, maxHp,
            hp * 2 > maxHp ? COL_GREEN : hp * 5 > maxHp ? COL_YELLOW : COL_RED);
    str = ConvertIntToDecimalStringN(gStringVar4, hp, STR_CONV_MODE_LEFT_ALIGN, 4);
    str = StringCopy(str, sText_Slash);
    ConvertIntToDecimalStringN(str, maxHp, STR_CONV_MODE_LEFT_ALIGN, 4);
    Print(WIN_TOP, 148, 0, sTextWhite, gStringVar4);
    str = StringCopy(gStringVar4, sRun.area == AREA_REST ? sText_RestArea : sRun.area == AREA_SPACE ? sText_Space : sText_Floor);
    if (sRun.area == AREA_DUNGEON)
        ConvertIntToDecimalStringN(str, sRun.floor, STR_CONV_MODE_LEFT_ALIGN, 4);
    Print(WIN_TOP, 194, 0, sTextWhite, gStringVar4);
    DrawExpBar();
    CopyWindowToVram(WIN_TOP, COPYWIN_GFX);
}

static void DrawBottomWindow(void)
{
    const struct TypeKit *kit = &sKits[sRun.kit];
    u8 *str;

    CopyToWindowPixelBuffer(WIN_BOTTOM, sHudBottomGfx, sizeof(sHudBottomGfx), 0);
    DrawButtonIcon(WIN_BOTTOM, 0, 2, 1);
    Print(WIN_BOTTOM, 17, 0, sDungeon->cooldownA == 0 ? sTextWhite : sTextGray, gMoveNames[GetMoveA()]);
    if (sRun.attackB != MOVE_NONE)
    {
        DrawButtonIcon(WIN_BOTTOM, 1, 88, 1);
        Print(WIN_BOTTOM, 103, 0, sDungeon->cooldownB == 0 ? sTextWhite : sTextGray, gMoveNames[sRun.attackB]);
    }
    DrawCooldownBars();
    if (sDungeon->portalOpen)
    {
        Print(WIN_BOTTOM, 176, 0, sTextYellow, sRun.area == AREA_SPACE ? sText_CaveAhead : sText_PortalOpenShort);
    }
    else
    {
        str = StringCopy(gStringVar4, sText_Enemies);
        ConvertIntToDecimalStringN(str, sDungeon->enemiesLeft, STR_CONV_MODE_LEFT_ALIGN, 2);
        Print(WIN_BOTTOM, 176, 0, sTextWhite, gStringVar4);
    }
    CopyWindowToVram(WIN_BOTTOM, COPYWIN_GFX);
}

static void DrawGoalWindow(void)
{
    u8 *str;

    if (sDungeon->goal == GOAL_NONE)
        return;
    CopyToWindowPixelBuffer(WIN_GOAL, sHudGoalGfx, sizeof(sHudGoalGfx), 0);
    str = StringCopy(gStringVar4, sGoalHudTexts[sDungeon->goal]);
    str = ConvertIntToDecimalStringN(str, sDungeon->goalDone, STR_CONV_MODE_LEFT_ALIGN, 1);
    str = StringCopy(str, sText_Slash);
    ConvertIntToDecimalStringN(str, sDungeon->goalCount, STR_CONV_MODE_LEFT_ALIGN, 1);
    Print(WIN_GOAL, 8, 1, sDungeon->goalDone < sDungeon->goalCount ? sTextYellow : sTextGreen, gStringVar4);
    PutWindowTilemap(WIN_GOAL);
    CopyWindowToVram(WIN_GOAL, COPYWIN_GFX);
}

static void HideBanner(void)
{
    sDungeon->bannerTimer = 0;
    sDungeon->promptNpc = 0;
    ClearWindowTilemap(WIN_BANNER);
    CopyBgTilemapBufferToVram(0);
}

// A duration of 0 keeps the banner until HideBanner is called.
static void ShowBanner(const u8 *line1, const u8 *line2, u16 duration)
{
    CopyToWindowPixelBuffer(WIN_BANNER, sHudBannerGfx, sizeof(sHudBannerGfx), 0);
    Print(WIN_BANNER, GetStringCenterAlignXOffset(FONT_SMALL_NARROW, line1, 22 * 8), 3, sTextYellow, line1);
    Print(WIN_BANNER, GetStringCenterAlignXOffset(FONT_SMALL_NARROW, line2, 22 * 8), 16, sTextWhite, line2);
    PutWindowTilemap(WIN_BANNER);
    CopyWindowToVram(WIN_BANNER, COPYWIN_GFX);
    CopyBgTilemapBufferToVram(0);
    sDungeon->bannerTimer = duration;
    sDungeon->promptNpc = 0;
}

// ---------------------------------------------------------------------------
// Sprites
// ---------------------------------------------------------------------------

// Places a sprite at a map position. Hides it off screen, where the position would wrap around.
static void PlaceSprite(struct Sprite *sprite, s32 mapX, s32 mapY)
{
    sprite->x = mapX - sDungeon->camX;
    sprite->y = mapY - sDungeon->camY;
    sprite->invisible = (sprite->x < -32 || sprite->x > DISPLAY_WIDTH + 32
                      || sprite->y < -32 || sprite->y > DISPLAY_HEIGHT + 32);
}

// Actors further down the screen are drawn in front.
static void SetActorDepth(struct Sprite *sprite)
{
    s32 depth = 200 - sprite->y;

    if (depth < 20)
        depth = 20;
    if (depth > 240)
        depth = 240;
    sprite->subpriority = depth;
}

static void SetSpriteFacing(struct Sprite *sprite, bool32 right)
{
    sprite->oam.matrixNum = right ? ST_OAM_HFLIP : 0;
}

static void SpriteCB_Digit(struct Sprite *sprite)
{
    sprite->data[2]++;
    PlaceSprite(sprite, sprite->data[0], sprite->data[1] - sprite->data[2] / 2);
    if (sprite->data[2] > 32)
    {
        sDungeon->digitCount--;
        DestroySprite(sprite);
    }
}

static void ShowDamage(s32 x, s32 y, u32 damage, u8 color)
{
    u8 digits[4];
    u32 count = 0;
    u32 i;
    u8 spriteId;

    if (damage > 9999)
        damage = 9999;
    do
    {
        digits[count++] = damage % 10;
        damage /= 10;
    } while (damage != 0);

    if (sDungeon->digitCount + count > MAX_DIGITS)
        return;
    for (i = 0; i < count; i++)
    {
        spriteId = CreateSprite(&sDigitTemplate, 0, 0, 0);
        if (spriteId == MAX_SPRITES)
            return;
        sDungeon->digitCount++;
        gSprites[spriteId].oam.tileNum += color * 10 + digits[i];
        gSprites[spriteId].data[0] = x + (count - 1) * 2 - i * 5;
        gSprites[spriteId].data[1] = y - 14;
        gSprites[spriteId].invisible = TRUE;
    }
}

// Hovering Pokémon float a little above the ground and bob up and down.
static s32 GetHoverHeight(u32 phase)
{
    return 5 + Sin((sDungeon->frame * 3 + phase * 50) & 0xFF, 2);
}

static void UpdateEnemyHpBar(struct Enemy *enemy)
{
    u32 length = enemy->hp * 14 / enemy->maxHp;

    if (enemy->barSpriteId == MAX_SPRITES)
        return;
    if (length == 0 && enemy->hp > 0)
        length = 1;
    gSprites[enemy->barSpriteId].oam.tileNum = GetSpriteTileStartByTag(TAG_HP_BAR) + length * 2;
}

// ---------------------------------------------------------------------------
// Setting up a floor
// ---------------------------------------------------------------------------

static bool32 IsSpriteFree(void)
{
    u32 i;

    for (i = 0; i < MAX_SPRITES; i++)
    {
        if (!gSprites[i].inUse)
            return TRUE;
    }
    return FALSE;
}

static void CreateEnemySprite(struct Enemy *enemy)
{
    const struct EnemyKind *kind = &sEnemyKinds[enemy->kind];
    struct Sprite *sprite;

    if (!IsSpriteFree())
        return;
    enemy->spriteId = CreateMonIcon(enemy->species, SpriteCallbackDummy, 0, 0, 100, 0, TRUE);
    if (enemy->spriteId == MAX_SPRITES || !enemy->big)
        return;
    sprite = &gSprites[enemy->spriteId];
    sprite->oam.affineMode = ST_OAM_AFFINE_DOUBLE;
    sprite->affineAnims = kind->affineAnims;
    InitSpriteAffineAnim(sprite);
    enemy->auraSpriteId = CreateSprite(&sAuraTemplate, 0, 0, 240);
    if (enemy->auraSpriteId != MAX_SPRITES)
        gSprites[enemy->auraSpriteId].oam.paletteNum = IndexOfSpritePaletteTag(kind->auraPalTag);
}

static void RemoveEnemySprites(struct Enemy *enemy)
{
    if (enemy->spriteId != MAX_SPRITES)
    {
        if (enemy->big)
            FreeSpriteOamMatrix(&gSprites[enemy->spriteId]);
        FreeAndDestroyMonIconSprite(&gSprites[enemy->spriteId]);
        enemy->spriteId = MAX_SPRITES;
    }
    if (enemy->barSpriteId != MAX_SPRITES)
    {
        DestroySprite(&gSprites[enemy->barSpriteId]);
        enemy->barSpriteId = MAX_SPRITES;
    }
    if (enemy->auraSpriteId != MAX_SPRITES)
    {
        DestroySprite(&gSprites[enemy->auraSpriteId]);
        enemy->auraSpriteId = MAX_SPRITES;
    }
}

static void SpawnEnemy(u8 kind, u8 group, u16 species, u32 level, u32 cell)
{
    struct Enemy *enemy;

    if (sDungeon->enemyCount == MAX_ENEMIES)
        return;
    enemy = &sDungeon->enemies[sDungeon->enemyCount++];
    enemy->kind = kind;
    enemy->group = group;
    enemy->species = species;
    enemy->level = level;
    enemy->maxHp = CalcMaxHp(species, level) * sEnemyKinds[kind].hp / 10;
    enemy->hp = enemy->maxHp;
    enemy->x = Q_8((cell % MAP_SIZE) * 16 + 8);
    enemy->y = Q_8((cell / MAP_SIZE) * 16 + 8);
    enemy->active = TRUE;
    enemy->big = kind >= KIND_MEGA;
    enemy->ranged = enemy->big || gSpeciesInfo[species].baseSpAttack > gSpeciesInfo[species].baseAttack;
    enemy->speed = CalcEnemySpeed(species);
    enemy->hovers = DoesSpeciesHover(species);
    enemy->shootTimer = 60 + Random() % 60;
    enemy->spriteId = MAX_SPRITES;
    enemy->barSpriteId = MAX_SPRITES;
    enemy->auraSpriteId = MAX_SPRITES;
    sDungeon->enemiesLeft++;
}

static bool32 IsSpecialSpecies(u16 species)
{
    u32 i;

    for (i = 0; i < ARRAY_COUNT(sLegendarySpecies); i++)
    {
        if (sLegendarySpecies[i] == species)
            return TRUE;
    }
    return FALSE;
}

static u16 RandomSpecies(u32 block)
{
    const struct SpeciesInfo *info;
    u32 i, total;
    u16 species;

    block = min(block, ARRAY_COUNT(sEnemyStatTotals) - 1);
    for (i = 0; i < 1000; i++)
    {
        species = 1 + Random() % (NUM_SPECIES - 1);
        if (species >= SPECIES_OLD_UNOWN_B && species <= SPECIES_OLD_UNOWN_Z)
            continue;
        info = &gSpeciesInfo[species];
        total = info->baseHP + info->baseAttack + info->baseDefense
              + info->baseSpeed + info->baseSpAttack + info->baseSpDefense;
        if (total >= sEnemyStatTotals[block][0] && total <= sEnemyStatTotals[block][1]
         && !IsSpecialSpecies(species))
            return species;
    }
    return SPECIES_CLEFAIRY;
}

// Of several random floor cells, returns the one closest to the given cell.
static u32 RandomFloorCellNear(u32 cell)
{
    u32 i, candidate, distance;
    u32 best = RandomFloorCell(7);
    u32 bestDistance = 0xFFFF;

    for (i = 0; i < 24; i++)
    {
        candidate = RandomFloorCell(7);
        distance = abs((s32)(candidate % MAP_SIZE) - (s32)(cell % MAP_SIZE))
                 + abs((s32)(candidate / MAP_SIZE) - (s32)(cell / MAP_SIZE));
        if (distance > 1 && distance < bestDistance)
        {
            bestDistance = distance;
            best = candidate;
        }
    }
    return best;
}

// The next enemy becomes the leader, whose name is shown when the group notices the player.
static u32 StartGroup(void)
{
    u32 group = ++sDungeon->groupCount;

    sDungeon->groupLeaders[group] = sDungeon->enemyCount;
    return group;
}

static bool32 Chance(u32 percent)
{
    return Random() % 100 < percent;
}

static void SpawnHorde(u32 block, u32 level)
{
    u32 i;
    u32 count = 4 + Random() % 3;
    u32 cell = RandomFloorCell(9);
    u32 group = StartGroup();
    u16 species = RandomSpecies(block);

    for (i = 0; i < count; i++)
        SpawnEnemy(KIND_HORDE, group, species, level, i == 0 ? cell : RandomFloorCellNear(cell));
}

// All of these become more likely from floor to floor.
static void SpawnSpecials(u32 block, u32 level)
{
    u32 floor = sRun.floor;
    u32 cell, group;

    if (floor >= 2 && Chance(min(15 + floor * 2, 85)))
        SpawnHorde(block, level);
    if (floor >= 20 && Chance(min(floor, 70)))
        SpawnHorde(block, level);
    if (floor >= 4 && Chance(min(5 + floor, 45)))
    {
        cell = RandomFloorCell(10);
        group = StartGroup();
        SpawnEnemy(KIND_TOTEM, group, RandomSpecies(block + 1), level + 1, cell);
        SpawnEnemy(KIND_NORMAL, group, RandomSpecies(block), level, RandomFloorCellNear(cell));
        SpawnEnemy(KIND_NORMAL, group, RandomSpecies(block), level, RandomFloorCellNear(cell));
    }
    if (floor >= 8 && Chance(min(floor, 45)))
    {
        group = StartGroup();
        SpawnEnemy(KIND_MEGA, group, sMegaSpecies[Random() % ARRAY_COUNT(sMegaSpecies)], level + 1, RandomFloorCell(10));
    }
    if (floor >= 12 && Chance(min(floor / 2, 35)))
    {
        group = StartGroup();
        SpawnEnemy(KIND_LEGENDARY, group, sLegendarySpecies[Random() % min(3 + floor / 4, ARRAY_COUNT(sLegendarySpecies))],
                   level + 1, RandomFloorCell(10));
    }
}

static void SpawnEnemies(void)
{
    u32 i, cell, group;
    u32 block = GetFloorBlock();
    u32 count = min(9 + sRun.floor / 4, 14);
    u32 level = min(3 + block * 6 + block * block / 2, MAX_ENEMY_LEVEL);
    u32 boss;

    if (IsBossFloor())
    {
        boss = sRun.floor / BOSS_INTERVAL - 1;
        cell = RandomFloorCell(10);
        group = StartGroup();
        SpawnEnemy(KIND_BOSS, group, sBossSpecies[boss % ARRAY_COUNT(sBossSpecies)], level + 3, cell);
        count = min(5 + boss, 10);
        for (i = 0; i < count; i++)
            SpawnEnemy(KIND_NORMAL, group, RandomSpecies(block), level + Random() % 2, RandomFloorCellNear(cell));
        for (i = 0; i < 4; i++) // Some that do not belong to the boss
            SpawnEnemy(KIND_NORMAL, 0, RandomSpecies(block), level, RandomFloorCell(7));
    }
    else
    {
        SpawnSpecials(block, level);
        for (i = 0; i < count; i++)
            SpawnEnemy(KIND_NORMAL, 0, RandomSpecies(block), level + Random() % 2, RandomFloorCell(7));
    }
}

static bool32 SpawnPickup(u8 kind, s32 x, s32 y, u16 value)
{
    u32 i;
    struct Pickup *pickup;

    for (i = 0; i < MAX_PICKUPS; i++)
    {
        pickup = &sDungeon->pickups[i];
        if (pickup->active)
            continue;
        pickup->spriteId = CreateSprite(sPickupTemplates[kind], 0, 0, 245);
        if (pickup->spriteId == MAX_SPRITES)
            return FALSE;
        gSprites[pickup->spriteId].invisible = TRUE;
        if (kind == PICKUP_SHARD)
        {
            gSprites[pickup->spriteId].oam.tileNum += TYPE_ICE * 4;
            gSprites[pickup->spriteId].oam.paletteNum = IndexOfSpritePaletteTag(TAG_PROJECTILES + TYPE_ICE / 5);
        }
        pickup->x = Q_8(x);
        pickup->y = Q_8(y);
        pickup->kind = kind;
        pickup->value = value;
        pickup->active = TRUE;
        return TRUE;
    }
    return FALSE;
}

static void SpawnNpc(u32 index, u8 kind, u16 species, u32 cell)
{
    struct Npc *npc = &sDungeon->npcs[index];

    npc->kind = kind;
    npc->species = species;
    npc->x = Q_8((cell % MAP_SIZE) * 16 + 8);
    npc->y = Q_8((cell / MAP_SIZE) * 16 + 8);
    npc->angle = Random();
    npc->spriteId = CreateMonIcon(species, SpriteCallbackDummy, 0, 0, 100, 0, TRUE);
    if (kind == NPC_CAPTIVE)
        npc->extraSpriteId = CreateSprite(&sCageTemplate, 0, 0, 10);
    else
        npc->extraSpriteId = CreateSprite(&sMarkerTemplate, 0, 0, 10);
}

static void RemoveNpc(struct Npc *npc)
{
    npc->kind = NPC_NONE;
    FreeAndDestroyMonIconSprite(&gSprites[npc->spriteId]);
    DestroySprite(&gSprites[npc->extraSpriteId]);
}

static void SpawnPickupInRandomCell(u8 kind, u32 minDistance)
{
    u32 cell = RandomFloorCell(minDistance);

    SpawnPickup(kind, (cell % MAP_SIZE) * 16 + 8, (cell / MAP_SIZE) * 16 + 8, 0);
}

// Chests, captives and rare Pokémon, and the goal of the floor that uses them.
static void SpawnFinds(void)
{
    u32 i;
    u32 block = GetFloorBlock();
    u32 chests = 1 + Random() % 2;

    if (IsBossFloor())
    {
        SpawnPickupInRandomCell(PICKUP_CHEST, 6);
        return;
    }

    for (i = 0; i < chests; i++)
        SpawnPickupInRandomCell(PICKUP_CHEST, 6);
    if (Random() % 100 < 12)
        SpawnNpc(1, NPC_RARE, RandomSpecies(block + 2), RandomFloorCell(9));

    if (Random() % 100 < 40)
    {
        SpawnNpc(0, NPC_CAPTIVE, RandomSpecies(block), RandomFloorCell(9));
        sDungeon->goal = GOAL_RESCUE;
        sDungeon->goalCount = 1;
    }
    else if (Random() % 2 == 0)
    {
        sDungeon->goal = GOAL_CHESTS;
        sDungeon->goalCount = chests;
    }
    else
    {
        sDungeon->goal = GOAL_SHARDS;
        sDungeon->goalCount = SHARD_COUNT;
        for (i = 0; i < SHARD_COUNT; i++)
            SpawnPickupInRandomCell(PICKUP_SHARD, 5);
    }
    sDungeon->announceGoal = TRUE;
}

static void SetUpRestArea(void)
{
    u32 i;

    for (i = 0; i < sRun.rescuedCount; i++)
        SpawnNpc(i, NPC_RESCUED, sRun.rescued[i], 14 * MAP_SIZE + 11 + i * 3);
    SpawnPickup(PICKUP_CHEST, 20 * 16 + 8, 17 * 16 + 8, 0);
    sRun.hp = sDungeon->maxHp;
    sDungeon->portalOpen = TRUE;
}

static void SetUpSpace(void)
{
    SpawnPickup(PICKUP_CHEST, 5 * 16 + 8, 9 * 16 + 8, 0);
    if (Random() % 2 == 0)
        SpawnNpc(0, NPC_RARE, RandomSpecies(GetFloorBlock() + 2), RandomFloorCell(6));
    sDungeon->portalOpen = TRUE;
}

static void CreateAllySprites(void)
{
    u32 i;

    for (i = 0; i < sRun.allyCount; i++)
        sDungeon->allies[i].spriteId = CreateMonIcon(sRun.allies[i], SpriteCallbackDummy, 0, 0, 100, 0, TRUE);
}

static void DestroyAllySprites(void)
{
    u32 i;

    for (i = 0; i < sRun.allyCount; i++)
        FreeAndDestroyMonIconSprite(&gSprites[sDungeon->allies[i].spriteId]);
}

// If the team is full, the member that has been in it the longest leaves.
static void AddAlly(u16 species)
{
    u32 i;

    DestroyAllySprites();
    if (sRun.allyCount == MAX_ALLIES)
    {
        for (i = 1; i < MAX_ALLIES; i++)
            sRun.allies[i - 1] = sRun.allies[i];
        sRun.allyCount--;
    }
    sRun.allies[sRun.allyCount++] = species;
    CreateAllySprites();
}

static void UpdateCamera(void)
{
    s32 x = PX(sDungeon->playerX) - DISPLAY_WIDTH / 2;
    s32 y = PX(sDungeon->playerY) - DISPLAY_HEIGHT / 2;

    // The map has empty space on every side, so it never needs to be clamped past the border
    x = max(0, min(x, MAP_SIZE * 16 - DISPLAY_WIDTH));
    y = max(0, min(y, MAP_SIZE * 16 - DISPLAY_HEIGHT));
    sDungeon->camX = x;
    sDungeon->camY = y;
    if (sDungeon->shakeTimer != 0)
    {
        sDungeon->shakeTimer--;
        sDungeon->camY = y = max(0, y + (sDungeon->shakeTimer % 4 < 2 ? 2 : -2));
    }
    SetGpuReg(REG_OFFSET_BG1HOFS, x);
    SetGpuReg(REG_OFFSET_BG1VOFS, y);
    // The stars move slower than the dungeon and drift by themselves
    SetGpuReg(REG_OFFSET_BG2HOFS, x / 4 + sDungeon->frame / 16);
    SetGpuReg(REG_OFFSET_BG2VOFS, y / 4);
}

static void CreatePlayerSprite(void)
{
    sDungeon->playerSpriteId = CreateMonIcon(sRun.species, SpriteCallbackDummy, 0, 0, 100, 0, TRUE);
}

static void UpdateSpritePositions(void);

static void PlacePlayer(u32 cell)
{
    u32 i;

    sDungeon->playerX = Q_8((cell % MAP_SIZE) * 16 + 8);
    sDungeon->playerY = Q_8((cell / MAP_SIZE) * 16 + 8);
    sDungeon->distCell = cell;
    for (i = 0; i < TRAIL_LENGTH; i++)
    {
        sDungeon->trailX[i] = PX(sDungeon->playerX);
        sDungeon->trailY[i] = PX(sDungeon->playerY);
    }
}

static void CB2_InitFloor(void)
{
    u8 theme = GetCaveTheme();
    u32 cell;
    u8 *str;

    SetUpScreen(theme, sDungeonWindows, sRun.area == AREA_SPACE);
    sDungeon = AllocZeroed(sizeof(*sDungeon));
    sDungeon->theme = theme;

    if (sRun.area == AREA_SPACE)
        GenerateSpace();
    else if (sRun.area == AREA_REST)
        Carve(10, 11, 12, 8);
    else if (theme == THEME_STATION)
        GenerateRooms(min(6 + sRun.floor / 20, 9));
    else
        GenerateCave(min(230 + sRun.floor * 4, 360));
    DrawMap();

    if (sRun.area == AREA_SPACE)
        cell = 26 * MAP_SIZE + SPACE_ENTRANCE_X;
    else if (sRun.area == AREA_REST)
        cell = 17 * MAP_SIZE + 15;
    else
        cell = RandomFloorCell(0);
    PlacePlayer(cell);
    cell = CalculateDistances(cell % MAP_SIZE, cell / MAP_SIZE);
    if (sRun.area == AREA_SPACE)
        cell = (SPACE_ENTRANCE_Y + 1) * MAP_SIZE + SPACE_ENTRANCE_X;
    else if (sRun.area == AREA_REST)
        cell = 12 * MAP_SIZE + 15;
    sDungeon->portalX = (cell % MAP_SIZE) * 16 + 8;
    sDungeon->portalY = (cell / MAP_SIZE) * 16 + 8;

    sDungeon->maxHp = CalcPlayerMaxHp();
    if (sRun.hp == 0)
        sRun.hp = sDungeon->maxHp;
    CreatePlayerSprite();
    CreateAllySprites();
    sDungeon->portalSpriteId = CreateSprite(&sPortalTemplate, 0, 0, 250);
    sDungeon->markerSpriteId = CreateSprite(&sMarkerTemplate, 0, 0, 0);
    if (sRun.area == AREA_SPACE)
    {
        SetUpSpace();
    }
    else if (sRun.area == AREA_REST)
    {
        SetUpRestArea();
    }
    else
    {
        SpawnEnemies();
        SpawnFinds();
    }
    UpdateCamera();
    UpdateSpritePositions();

    PutWindowTilemap(WIN_TOP);
    PutWindowTilemap(WIN_BOTTOM);
    DrawTopWindow();
    DrawBottomWindow();
    DrawGoalWindow();
    if (sRun.area == AREA_SPACE)
    {
        str = StringCopy(gStringVar4, sText_NextGoal);
        StringCopy(str, sThemeNames[theme]);
        ShowBanner(sText_CaveCleared, gStringVar4, 240);
        PlaySongIfNew(MUS_INFINITY_SPACE);
    }
    else if (sRun.area == AREA_REST)
    {
        ShowBanner(sText_RestArea, sText_RestAreaHelp, 120);
        PlaySongIfNew(MUS_INFINITY_REST);
    }
    else
    {
        str = StringCopy(gStringVar4, sText_Floor);
        ConvertIntToDecimalStringN(str, sRun.floor, STR_CONV_MODE_LEFT_ALIGN, 4);
        ShowBanner(gStringVar4, IsBossFloor() ? sText_Boss : sThemeNames[theme], 120);
        PlaySongIfNew(IsBossFloor() ? MUS_INFINITY_BOSS : sThemeSongs[theme]);
    }
    ShowScreen(CB2_Dungeon);
}

// ---------------------------------------------------------------------------
// Gameplay
// ---------------------------------------------------------------------------

static bool32 IsSolidAt(s32 x, s32 y)
{
    return !IsFloorCell(x >> 4, y >> 4);
}

static bool32 CanStandAt(s32 x, s32 y)
{
    return !IsSolidAt(x - 5, y - 2) && !IsSolidAt(x + 5, y - 2)
        && !IsSolidAt(x - 5, y + 6) && !IsSolidAt(x + 5, y + 6);
}

// Moves along both axes separately, so that actors slide along walls.
static void MoveActor(s32 *x, s32 *y, s32 dx, s32 dy)
{
    if (CanStandAt(PX(*x + dx), PX(*y)))
        *x += dx;
    if (CanStandAt(PX(*x), PX(*y + dy)))
        *y += dy;
}

static u32 DistanceSquared(s32 x1, s32 y1, s32 x2, s32 y2)
{
    return (x2 - x1) * (x2 - x1) + (y2 - y1) * (y2 - y1);
}

static u8 AngleTo(s32 x1, s32 y1, s32 x2, s32 y2)
{
    return ArcTan2(x2 - x1, y2 - y1) >> 8;
}

static bool32 HasLineOfSight(s32 x1, s32 y1, s32 x2, s32 y2)
{
    s32 steps = max(abs(x2 - x1), abs(y2 - y1)) / 8 + 1;
    s32 dx = Q_8(x2 - x1) / steps;
    s32 dy = Q_8(y2 - y1) / steps;
    s32 x = Q_8(x1);
    s32 y = Q_8(y1);

    for (; steps > 0; steps--)
    {
        x += dx;
        y += dy;
        if (IsSolidAt(PX(x), PX(y)))
            return FALSE;
    }
    return TRUE;
}

static void ShootProjectile(s32 x, s32 y, u8 angle, s16 speed, u8 power, u8 type, u8 life, bool32 fromPlayer, bool32 pierce, u8 owner)
{
    u32 i;
    struct Projectile *shot;
    struct Sprite *sprite;

    for (i = 0; i < MAX_PROJECTILES; i++)
    {
        shot = &sDungeon->projectiles[i];
        if (shot->active)
            continue;
        shot->spriteId = CreateSprite(&sProjectileTemplate, 0, 0, 5);
        if (shot->spriteId == MAX_SPRITES)
            return;
        sprite = &gSprites[shot->spriteId];
        sprite->oam.tileNum += type * 4;
        sprite->oam.paletteNum = IndexOfSpritePaletteTag(TAG_PROJECTILES + type / 5);
        sprite->invisible = TRUE;
        shot->x = x;
        shot->y = y;
        shot->dx = Cos(angle, speed);
        shot->dy = Sin(angle, speed);
        shot->power = power;
        shot->type = type;
        shot->life = life;
        shot->fromPlayer = fromPlayer;
        shot->pierce = pierce;
        shot->owner = owner;
        shot->hitMask = 0;
        shot->active = TRUE;
        return;
    }
}

static void RemoveProjectile(struct Projectile *shot)
{
    shot->active = FALSE;
    DestroySprite(&gSprites[shot->spriteId]);
}

static void OpenPortal(void)
{
    sDungeon->portalOpen = TRUE;
    sDungeon->redrawBottom = TRUE;
    PlaySE(SE_WARP_IN);
    ShowBanner(sText_PortalOpen, sText_FollowMarker, 150);
}

// Called whenever an enemy is defeated or the goal makes progress.
static void CheckFloorCleared(void)
{
    if (sDungeon->enemiesLeft != 0 || sDungeon->portalOpen)
        return;
    if (sDungeon->goalDone >= sDungeon->goalCount)
        OpenPortal();
    else
        ShowBanner(sText_GoalOpen, sGoalTexts[sDungeon->goal], 120);
}

static void AdvanceGoal(u8 goal)
{
    if (sDungeon->goal != goal || sRun.area != AREA_DUNGEON)
        return;
    sDungeon->goalDone++;
    DrawGoalWindow();
    if (sDungeon->goalDone == sDungeon->goalCount)
        CheckFloorCleared();
}

static u16 GetEvolution(u16 species)
{
    u16 target;
    u32 level = GetNextForm(species, sRun.evolutionSeed, &target);

    return level != 0 && level <= sRun.level ? target : SPECIES_NONE;
}

static void TryEvolveTeam(void)
{
    u32 i;
    u16 species;

    DestroyAllySprites();
    for (i = 0; i < sRun.allyCount; i++)
    {
        species = GetEvolution(sRun.allies[i]);
        if (species != SPECIES_NONE)
            sRun.allies[i] = species;
    }
    CreateAllySprites();

    species = GetEvolution(sRun.species);
    if (species != SPECIES_NONE)
    {
        sRun.species = species;
        FreeAndDestroyMonIconSprite(&gSprites[sDungeon->playerSpriteId]);
        CreatePlayerSprite();
        PlayCry_Normal(species, 0);
        ShowBanner(sText_Evolved, gSpeciesNames[species], 150);
    }
}

// Also raises the current HP by the amount gained.
static void UpdateMaxHp(void)
{
    u32 oldMaxHp = sDungeon->maxHp;

    sDungeon->maxHp = CalcPlayerMaxHp();
    if (sDungeon->maxHp > oldMaxHp)
        sRun.hp += sDungeon->maxHp - oldMaxHp;
    sRun.hp = min(sRun.hp, sDungeon->maxHp);
    sDungeon->redrawTop = TRUE;
}

static void GainExp(u32 amount)
{
    bool32 leveledUp = FALSE;
    u16 oldMoveA = GetMoveA();

    if (sRun.level >= MAX_LEVEL)
        return;
    sRun.exp += amount;
    while (sRun.level < MAX_LEVEL && sRun.exp >= ExpToNextLevel())
    {
        sRun.exp -= ExpToNextLevel();
        sRun.level++;
        leveledUp = TRUE;
        if (sRun.level >= SPECIAL_B_LEVEL && sRun.level % ATTACK_CHOICE_INTERVAL == 0)
            sRun.canChooseAttack = TRUE; // The menu opens as soon as there is no banner
    }
    if (sRun.level >= MAX_LEVEL)
        sRun.exp = 0;
    if (leveledUp)
    {
        PlaySE(SE_EXP_MAX);
        if (GetMoveA() != oldMoveA)
            ShowBanner(sText_NewAttackA, gMoveNames[GetMoveA()], 120);
        else
            ShowBanner(sText_LevelUp, gSpeciesNames[sRun.species], 60);
        TryEvolveTeam();
        UpdateMaxHp();
        sDungeon->redrawBottom = TRUE;
        sDungeon->redrawTop = TRUE;
    }
    sDungeon->redrawBars = TRUE;
}

static void HealPlayer(u32 divisor)
{
    sRun.hp = min(sRun.hp + sDungeon->maxHp / divisor, sDungeon->maxHp);
    sDungeon->redrawTop = TRUE;
}

static void DropExpOrbs(struct Enemy *enemy)
{
    u32 orbs = enemy->big ? 5 : enemy->kind == KIND_HORDE ? 1 : 2;
    u32 value = (sRun.floor + 5) * sEnemyKinds[enemy->kind].exp / 10 / orbs + 1;

    for (; orbs != 0; orbs--)
    {
        if (!SpawnPickup(PICKUP_EXP_ORB, PX(enemy->x) - 10 + Random() % 21, PX(enemy->y) - 8 + Random() % 17, value))
            GainExp(value);
    }
}

static void OpenChest(void)
{
    u32 roll = Random() % 100;
    u32 item = 0;

    while (roll >= sChestItems[item].weight)
    {
        roll -= sChestItems[item].weight;
        item++;
    }
    PlaySE(SE_SUCCESS);
    ShowBanner(sChestItems[item].name, sChestItems[item].description, 150);
    switch (item)
    {
    case CHEST_POTION:
        HealPlayer(1);
        break;
    case CHEST_LEVEL_CANDY:
        GainExp(ExpToNextLevel() - sRun.exp);
        break;
    default:
        if (sRun.boosts[item] < 20)
            sRun.boosts[item]++;
        UpdateMaxHp();
        break;
    }
}

static void DefeatEnemy(struct Enemy *enemy)
{
    enemy->dying = 20;
    PlaySE(SE_FAINT);
    sRun.defeated++;
    sDungeon->enemiesLeft--;
    sDungeon->redrawBottom = TRUE;
    if (enemy->big && enemy->kind != KIND_BOSS // There is always a chest on boss floors
     && SpawnPickup(PICKUP_CHEST, PX(enemy->x), PX(enemy->y), 0) && sDungeon->goal == GOAL_CHESTS)
    {
        sDungeon->goalCount++;
        DrawGoalWindow();
    }
    if (enemy->big || Random() % 6 == 0)
        SpawnPickup(PICKUP_BERRY, PX(enemy->x) + (enemy->big ? 18 : 0), PX(enemy->y), 0);
    DropExpOrbs(enemy);
    CheckFloorCleared();
}

static void HurtEnemy(u32 index, struct Projectile *shot)
{
    struct Enemy *enemy = &sDungeon->enemies[index];
    u32 modifier;
    u32 damage;
    u16 attacker = sRun.species;

    if (shot->owner != 0) // 0 is the player, the rest are allies
        attacker = sRun.allies[shot->owner - 1];
    damage = CalcDamage(attacker, sRun.level, enemy->species, enemy->level, shot->power, shot->type, &modifier);
    if (shot->owner == 0 && shot->type == sKits[sRun.kit].type)
        damage = damage * 3 / 2;
    damage = damage * (10 + sRun.boosts[CHEST_ATTACK_BOOST]) / 10;
    ShowDamage(PX(enemy->x), PX(enemy->y), damage, modifier > 10 ? DIGITS_YELLOW : DIGITS_WHITE);
    PlaySE(modifier > 10 ? SE_SUPER_EFFECTIVE : modifier < 10 ? SE_NOT_EFFECTIVE : SE_EFFECTIVE);
    enemy->alerted = TRUE;
    if (damage >= enemy->hp)
        enemy->hp = 0;
    else
        enemy->hp -= damage;
    UpdateEnemyHpBar(enemy);
    if (enemy->hp == 0)
        DefeatEnemy(enemy);
}

static void HurtPlayer(struct Enemy *enemy, u32 power)
{
    u32 modifier;
    u32 damage;

    if (sDungeon->hurtTimer != 0 || sDungeon->phase != PHASE_PLAY)
        return;
    damage = CalcDamage(enemy->species, enemy->level, sRun.species, sRun.level, power,
                        gSpeciesInfo[enemy->species].types[0], &modifier);
    damage = damage * sEnemyKinds[enemy->kind].attack / (10 + sRun.boosts[CHEST_DEFENSE_BOOST]);
    if (damage == 0)
        damage = 1;
    ShowDamage(PX(sDungeon->playerX), PX(sDungeon->playerY), damage, DIGITS_RED);
    PlaySE(SE_EFFECTIVE);
    sDungeon->hurtTimer = 40;
    sDungeon->redrawTop = TRUE;
    if (damage >= sRun.hp && sRun.boosts[CHEST_REVIVE] != 0)
    {
        sRun.boosts[CHEST_REVIVE]--;
        sRun.hp = sDungeon->maxHp / 2;
        sDungeon->hurtTimer = 120;
        PlaySE(SE_USE_ITEM);
        ShowBanner(sItem_Revive, sText_Revived, 120);
    }
    else if (damage >= sRun.hp)
    {
        sRun.hp = 0;
        sDungeon->phase = PHASE_DYING;
        sDungeon->timer = 90;
        FadeOutBGM(4);
        PlayCry_Normal(sRun.species, 0);
    }
    else
    {
        sRun.hp -= damage;
    }
}

static struct Enemy *FindTarget(void)
{
    u32 i, distance;
    u32 best = AUTO_RANGE * AUTO_RANGE;
    struct Enemy *enemy;
    struct Enemy *target = NULL;

    for (i = 0; i < sDungeon->enemyCount; i++)
    {
        enemy = &sDungeon->enemies[i];
        if (!enemy->active || enemy->dying || !enemy->seesPlayer)
            continue;
        distance = DistanceSquared(PX(sDungeon->playerX), PX(sDungeon->playerY), PX(enemy->x), PX(enemy->y));
        if (distance < best)
        {
            best = distance;
            target = enemy;
        }
    }
    return target;
}

static void UpdateAllies(struct Enemy *target)
{
    u32 i;
    struct Ally *ally;

    for (i = 0; i < sRun.allyCount; i++)
    {
        ally = &sDungeon->allies[i];
        if (ally->timer != 0)
        {
            ally->timer--;
        }
        else if (target != NULL && HasLineOfSight(ally->x, ally->y, PX(target->x), PX(target->y)))
        {
            ShootProjectile(Q_8(ally->x), Q_8(ally->y), AngleTo(ally->x, ally->y, PX(target->x), PX(target->y)), 0x300,
                            POWER_AUTO, gSpeciesInfo[sRun.allies[i]].types[0], 40, TRUE, FALSE, i + 1);
            ally->timer = COOLDOWN_ALLY + i * 5;
        }
    }
}

static void HurtAllVisibleEnemies(u8 power, u8 type)
{
    u32 i;
    struct Enemy *enemy;
    struct Projectile shot = {0};

    shot.power = power;
    shot.type = type;
    for (i = 0; i < sDungeon->enemyCount; i++)
    {
        enemy = &sDungeon->enemies[i];
        if (enemy->active && !enemy->dying
         && abs(PX(enemy->x) - sDungeon->camX - DISPLAY_WIDTH / 2) < DISPLAY_WIDTH / 2
         && abs(PX(enemy->y) - sDungeon->camY - DISPLAY_HEIGHT / 2) < DISPLAY_HEIGHT / 2)
            HurtEnemy(i, &shot);
    }
}

static void UseAttackB(void)
{
    struct Dungeon *d = sDungeon;
    u8 pattern = GetAttackPattern(sRun.attackB);
    const struct Pattern *effect = &sPatterns[pattern];
    u8 type = gBattleMoves[sRun.attackB].type;
    u8 power = GetShotPowerB();
    u32 i;

    PlaySE(pattern == PATTERN_HEAL ? SE_USE_ITEM : GetKitOfType(type)->sfx);
    switch (pattern)
    {
    case PATTERN_RING:
        for (i = 0; i < effect->shots; i++)
            ShootProjectile(d->playerX, d->playerY, i * 256 / effect->shots, 0x280, power, type, 32, TRUE, TRUE, 0);
        break;
    case PATTERN_FAN:
        for (i = 0; i < effect->shots; i++)
            ShootProjectile(d->playerX, d->playerY, d->aimAngle + i * 12 - (effect->shots - 1) * 6, 0x300, power, type, 32, TRUE, TRUE, 0);
        break;
    case PATTERN_BEAM:
    case PATTERN_SPIRAL:
        d->burstShotsB = effect->shots;
        d->burstAngleB = d->aimAngle;
        break;
    case PATTERN_ALL:
        d->shakeTimer = 24;
        HurtAllVisibleEnemies(power, type);
        break;
    case PATTERN_HEAL:
        HealPlayer(3);
        break;
    }
    d->cooldownB = effect->cooldown;
    d->redrawBottom = TRUE;
}

// Attacks need an enemy in sight, and healing needs lost HP to restore.
static bool32 ShouldUseAttackB(struct Enemy *target)
{
    if (GetAttackPattern(sRun.attackB) == PATTERN_HEAL)
        return sRun.hp * 3 <= sDungeon->maxHp * 2;
    return target != NULL;
}

// Beams and spirals are fired over several frames.
static void UpdateBurstB(void)
{
    struct Dungeon *d = sDungeon;
    u8 pattern, power, type;

    if (d->burstShotsB == 0 || d->frame % 3 != 0)
        return;
    d->burstShotsB--;
    pattern = GetAttackPattern(sRun.attackB);
    power = GetShotPowerB();
    type = gBattleMoves[sRun.attackB].type;
    if (pattern == PATTERN_BEAM)
    {
        ShootProjectile(d->playerX, d->playerY, d->burstAngleB, 0x480, power, type, 36, TRUE, TRUE, 0);
    }
    else
    {
        ShootProjectile(d->playerX, d->playerY, d->burstAngleB, 0x240, power, type, 30, TRUE, TRUE, 0);
        d->burstAngleB += 27;
    }
}

static void UpdatePlayer(void)
{
    const struct TypeKit *kit = &sKits[sRun.kit];
    struct Dungeon *d = sDungeon;
    struct Enemy *target;
    s32 dx = 0;
    s32 dy = 0;
    s32 speed = CalcPlayerSpeed(sRun.species) * (20 + min(sRun.boosts[CHEST_SPEED_BOOST], 8)) / 20;

    if (JOY_HELD(DPAD_LEFT))
        dx = -speed;
    else if (JOY_HELD(DPAD_RIGHT))
        dx = speed;
    if (JOY_HELD(DPAD_UP))
        dy = -speed;
    else if (JOY_HELD(DPAD_DOWN))
        dy = speed;
    if (dx != 0 && dy != 0)
    {
        dx = dx * 181 / 256;
        dy = dy * 181 / 256;
    }
    if (dx != 0 || dy != 0)
    {
        MoveActor(&d->playerX, &d->playerY, dx, dy);
        d->aimAngle = AngleTo(0, 0, dx, dy);
        if (dx != 0)
            d->facingRight = dx > 0;
        d->trailPos = (d->trailPos + 1) % TRAIL_LENGTH;
        d->trailX[d->trailPos] = PX(d->playerX);
        d->trailY[d->trailPos] = PX(d->playerY);
    }

    if (sRun.area != AREA_DUNGEON) // Nothing to fight, and A recruits Pokémon in the rest area
        return;
    target = FindTarget();
    UpdateAllies(target);
    if (target != NULL)
        d->aimAngle = AngleTo(PX(d->playerX), PX(d->playerY), PX(target->x), PX(target->y));

    if (d->autoTimer != 0)
    {
        d->autoTimer--;
    }
    else if (target != NULL)
    {
        ShootProjectile(d->playerX, d->playerY, d->aimAngle, 0x300, POWER_AUTO, kit->type, 40, TRUE, FALSE, 0);
        d->autoTimer = COOLDOWN_AUTO - gSpeciesInfo[sRun.species].baseSpeed / 10;
    }

    if (JOY_NEW(A_BUTTON) && d->cooldownA == 0)
    {
        PlaySE(GetKitOfType(gBattleMoves[GetMoveA()].type)->sfx);
        d->burstShots = SHOTS_SPECIAL_A;
        d->cooldownA = COOLDOWN_A;
        d->redrawBottom = TRUE;
    }
    if (d->burstShots != 0 && d->frame % 4 == 0)
    {
        ShootProjectile(d->playerX, d->playerY, d->aimAngle, 0x380, sPowersA[GetTierA()], gBattleMoves[GetMoveA()].type, 40, TRUE, TRUE, 0);
        d->burstShots--;
    }
    if (d->cooldownB == 0 && sRun.attackB != MOVE_NONE && (JOY_NEW(B_BUTTON) || ShouldUseAttackB(target)))
        UseAttackB();
    UpdateBurstB();

    if (d->cooldownA != 0)
    {
        if (--d->cooldownA == 0)
            d->redrawBottom = TRUE;
        else if (d->cooldownA % 8 == 0)
            d->redrawBars = TRUE;
    }
    if (d->cooldownB != 0)
    {
        if (--d->cooldownB == 0)
            d->redrawBottom = TRUE;
        else if (d->cooldownB % 8 == 0)
            d->redrawBars = TRUE;
    }
    if (d->hurtTimer != 0)
        d->hurtTimer--;
}

static void AlertGroup(u32 group)
{
    struct Enemy *leader = &sDungeon->enemies[sDungeon->groupLeaders[group]];
    const struct EnemyKind *kind = &sEnemyKinds[leader->kind];
    u8 *str = gStringVar4;

    if (sDungeon->alertedGroups & (1 << group))
        return;
    sDungeon->alertedGroups |= 1 << group;
    if (leader->hp == 0)
        return;
    if (kind->prefix != NULL)
        str = StringCopy(str, kind->prefix);
    StringCopy(str, gSpeciesNames[leader->species]);
    ShowBanner(gStringVar4, kind->text, 120);
    PlayCry_Normal(leader->species, 0);
}

// Steps towards the neighboring cell that is closest to the player.
static u8 AngleAlongPath(s32 x, s32 y)
{
    s32 cellX = x >> 4;
    s32 cellY = y >> 4;
    s32 bestX = cellX;
    s32 bestY = cellY;
    u32 best = UNREACHED;
    u32 i, dist;

    for (i = 0; i < 4; i++)
    {
        dist = sDungeon->dist[cellY + sNeighborY[i]][cellX + sNeighborX[i]];
        if (dist < best)
        {
            best = dist;
            bestX = cellX + sNeighborX[i];
            bestY = cellY + sNeighborY[i];
        }
    }
    return AngleTo(x, y, bestX * 16 + 8, bestY * 16 + 8);
}

static void UpdateEnemy(u32 index)
{
    struct Enemy *enemy = &sDungeon->enemies[index];
    struct Enemy *other;
    s32 x = PX(enemy->x);
    s32 y = PX(enemy->y);
    s32 playerX = PX(sDungeon->playerX);
    s32 playerY = PX(sDungeon->playerY);
    u32 distance, reach, i, j;
    u32 shots = sEnemyKinds[enemy->kind].shots;
    s32 speed;
    u8 angle;

    if (enemy->dying)
    {
        if (--enemy->dying == 0)
        {
            enemy->active = FALSE;
            RemoveEnemySprites(enemy);
        }
        return;
    }

    distance = DistanceSquared(x, y, playerX, playerY);
    if ((sDungeon->frame + index) % 8 == 0)
    {
        enemy->seesPlayer = distance < 160 * 160 && HasLineOfSight(x, y, playerX, playerY);
        if ((enemy->seesPlayer && distance < 110 * 110) || sDungeon->enemiesLeft <= 3
         || (sDungeon->alertedGroups & (1 << enemy->group)))
            enemy->alerted = TRUE;
        if (enemy->alerted && enemy->group != 0)
            AlertGroup(enemy->group);
    }
    if (!enemy->alerted)
        return;

    angle = enemy->seesPlayer ? AngleTo(x, y, playerX, playerY) : AngleAlongPath(x, y);
    speed = enemy->speed;
    if (enemy->ranged && enemy->seesPlayer)
    {
        // Ranged enemies keep their distance
        if (distance < 48 * 48 && !enemy->big)
            speed = -speed;
        else if (distance < 72 * 72)
            speed = 0;

        if (enemy->shootTimer != 0)
        {
            enemy->shootTimer--;
        }
        else if (distance < 120 * 120)
        {
            for (i = 0; i < shots; i++)
                ShootProjectile(enemy->x, enemy->y, angle - (shots - 1) * 8 + i * 16, 0x160, POWER_ENEMY_SHOT,
                                gSpeciesInfo[enemy->species].types[0], 85, FALSE, FALSE, index);
            enemy->shootTimer = 110 + Random() % 40;
        }
    }
    MoveActor(&enemy->x, &enemy->y, Cos(angle, speed), Sin(angle, speed));

    // Push overlapping enemies apart, checking some of the pairs in each frame
    for (j = sDungeon->frame % 8; j < sDungeon->enemyCount; j += 8)
    {
        other = &sDungeon->enemies[j];
        if (j != index && other->active && DistanceSquared(x, y, PX(other->x), PX(other->y)) < 15 * 15)
            MoveActor(&enemy->x, &enemy->y, x < PX(other->x) || (x == PX(other->x) && index < j) ? -0x180 : 0x180,
                      y < PX(other->y) ? -0x180 : 0x180);
    }

    if (enemy->attackTimer != 0)
    {
        enemy->attackTimer--;
    }
    else
    {
        reach = enemy->big ? 22 : 15;
        if (distance < reach * reach)
        {
            HurtPlayer(enemy, POWER_CONTACT);
            enemy->attackTimer = 50;
        }
    }
}

static void UpdateProjectiles(void)
{
    u32 i, j, reach;
    s32 x, y;
    struct Projectile *shot;
    struct Enemy *enemy;

    for (i = 0; i < MAX_PROJECTILES; i++)
    {
        shot = &sDungeon->projectiles[i];
        if (!shot->active)
            continue;
        shot->x += shot->dx;
        shot->y += shot->dy;
        x = PX(shot->x);
        y = PX(shot->y);
        if (--shot->life == 0 || IsSolidAt(x, y))
        {
            RemoveProjectile(shot);
            continue;
        }
        if (!shot->fromPlayer)
        {
            if (DistanceSquared(x, y, PX(sDungeon->playerX), PX(sDungeon->playerY)) < 10 * 10)
            {
                HurtPlayer(&sDungeon->enemies[shot->owner], shot->power);
                RemoveProjectile(shot);
            }
            continue;
        }
        for (j = 0; j < sDungeon->enemyCount; j++)
        {
            enemy = &sDungeon->enemies[j];
            if (!enemy->active || enemy->dying || (shot->hitMask & (1 << j)))
                continue;
            reach = enemy->big ? 24 : 14;
            if (DistanceSquared(x, y, PX(enemy->x), PX(enemy->y)) < reach * reach)
            {
                HurtEnemy(j, shot);
                shot->hitMask |= 1 << j;
                if (!shot->pierce)
                {
                    RemoveProjectile(shot);
                    break;
                }
            }
        }
    }
}

static void UpdatePickups(void)
{
    u32 i, distance;
    s32 x, y;
    u8 angle;
    s32 playerX = PX(sDungeon->playerX);
    s32 playerY = PX(sDungeon->playerY);
    struct Pickup *pickup;

    for (i = 0; i < MAX_PICKUPS; i++)
    {
        pickup = &sDungeon->pickups[i];
        if (!pickup->active)
            continue;
        x = PX(pickup->x);
        y = PX(pickup->y);
        distance = DistanceSquared(x, y, playerX, playerY);
        switch (pickup->kind)
        {
        case PICKUP_EXP_ORB:
            if (distance < 12 * 12)
            {
                pickup->active = FALSE;
                DestroySprite(&gSprites[pickup->spriteId]);
                PlaySE(SE_EXP);
                GainExp(pickup->value);
            }
            else if (distance < 56 * 56 || sDungeon->portalOpen)
            {
                angle = AngleTo(x, y, playerX, playerY);
                pickup->x += Cos(angle, 0x300);
                pickup->y += Sin(angle, 0x300);
            }
            break;
        case PICKUP_BERRY:
            if (distance < 16 * 16 && sRun.hp < sDungeon->maxHp)
            {
                pickup->active = FALSE;
                DestroySprite(&gSprites[pickup->spriteId]);
                PlaySE(SE_USE_ITEM);
                HealPlayer(4);
            }
            break;
        case PICKUP_CHEST: // The value is set once the chest has been opened
            if (distance < 18 * 18 && pickup->value == 0)
            {
                pickup->value = 1;
                gSprites[pickup->spriteId].oam.tileNum += 16;
                OpenChest();
                AdvanceGoal(GOAL_CHESTS);
            }
            break;
        case PICKUP_SHARD:
            if (distance < 16 * 16)
            {
                pickup->active = FALSE;
                DestroySprite(&gSprites[pickup->spriteId]);
                PlaySE(SE_SUCCESS);
                AdvanceGoal(GOAL_SHARDS);
            }
            break;
        }
    }
}

// Experience that is still flying around when the player leaves is not lost.
static void CollectRemainingExp(void)
{
    u32 i;
    u32 total = 0;

    for (i = 0; i < MAX_PICKUPS; i++)
    {
        if (sDungeon->pickups[i].active && sDungeon->pickups[i].kind == PICKUP_EXP_ORB)
            total += sDungeon->pickups[i].value;
    }
    if (total != 0)
        GainExp(total);
}

static void RescueCaptive(struct Npc *npc)
{
    u32 i;

    if (sRun.rescuedCount == MAX_RESCUED)
    {
        for (i = 1; i < MAX_RESCUED; i++)
            sRun.rescued[i - 1] = sRun.rescued[i];
        sRun.rescuedCount--;
    }
    sRun.rescued[sRun.rescuedCount++] = npc->species;
    PlayCry_Normal(npc->species, 0);
    ShowBanner(gSpeciesNames[npc->species], sText_Rescued, 150);
    RemoveNpc(npc);
    AdvanceGoal(GOAL_RESCUE);
}

static void RecruitRescued(u32 index)
{
    struct Npc *npc = &sDungeon->npcs[index];
    u16 species = npc->species;
    u32 i;

    for (i = 0; i < sRun.rescuedCount; i++)
    {
        if (sRun.rescued[i] == species)
        {
            for (; i + 1 < sRun.rescuedCount; i++)
                sRun.rescued[i] = sRun.rescued[i + 1];
            sRun.rescuedCount--;
            break;
        }
    }
    RemoveNpc(npc);
    AddAlly(species);
    PlayCry_Normal(species, 0);
    ShowBanner(gSpeciesNames[species], sText_Joined, 120);
}

static void UpdateRareNpc(struct Npc *npc, u32 distance)
{
    s32 oldX = npc->x;
    s32 oldY = npc->y;
    s32 speed = CalcPlayerSpeed(sRun.species) * 3 / 4;

    if (distance > 100 * 100)
        return;
    if (!npc->noticed)
    {
        npc->noticed = TRUE;
        PlayCry_Normal(npc->species, 0);
        ShowBanner(sText_Rare, sText_RareHelp, 120);
    }
    if (sDungeon->frame % 24 == 0)
        npc->angle = AngleTo(PX(sDungeon->playerX), PX(sDungeon->playerY), PX(npc->x), PX(npc->y)) - 32 + Random() % 64;
    MoveActor(&npc->x, &npc->y, Cos(npc->angle, speed), Sin(npc->angle, speed));
    if (npc->x == oldX && npc->y == oldY)
        npc->angle += 64 + Random() % 128;
}

static void UpdateNpcs(void)
{
    u32 i, distance;
    u32 prompt = 0;
    u16 species;
    struct Npc *npc;

    for (i = 0; i < MAX_NPCS; i++)
    {
        npc = &sDungeon->npcs[i];
        if (npc->kind == NPC_NONE)
            continue;
        distance = DistanceSquared(PX(npc->x), PX(npc->y), PX(sDungeon->playerX), PX(sDungeon->playerY));
        switch (npc->kind)
        {
        case NPC_CAPTIVE:
            if (distance < 20 * 20)
                RescueCaptive(npc);
            break;
        case NPC_RARE:
            if (distance < 16 * 16)
            {
                species = npc->species;
                RemoveNpc(npc);
                AddAlly(species);
                PlaySE(SE_SUCCESS);
                ShowBanner(gSpeciesNames[species], sText_Caught, 150);
            }
            else
            {
                UpdateRareNpc(npc, distance);
            }
            break;
        case NPC_RESCUED:
            if (distance < 22 * 22)
                prompt = i + 1;
            break;
        }
    }

    if (prompt != 0 && JOY_NEW(A_BUTTON))
    {
        RecruitRescued(prompt - 1);
    }
    else if (prompt != sDungeon->promptNpc && (prompt == 0 || sDungeon->bannerTimer == 0))
    {
        if (prompt == 0)
            HideBanner();
        else
            ShowBanner(gSpeciesNames[sDungeon->npcs[prompt - 1].species], sText_Recruit, 0);
        sDungeon->promptNpc = prompt;
    }
}

// The star shows the way to the portal, or to what is missing once all enemies are gone.
static bool32 GetMarkerTarget(s32 *x, s32 *y)
{
    u32 i;
    struct Pickup *pickup;

    if (sDungeon->portalOpen)
    {
        *x = sDungeon->portalX;
        *y = sDungeon->portalY;
        return TRUE;
    }
    if (sDungeon->enemiesLeft != 0)
        return FALSE;
    if (sDungeon->goal == GOAL_RESCUE && sDungeon->npcs[0].kind == NPC_CAPTIVE)
    {
        *x = PX(sDungeon->npcs[0].x);
        *y = PX(sDungeon->npcs[0].y);
        return TRUE;
    }
    for (i = 0; i < MAX_PICKUPS; i++)
    {
        pickup = &sDungeon->pickups[i];
        if (pickup->active
         && ((sDungeon->goal == GOAL_SHARDS && pickup->kind == PICKUP_SHARD)
          || (sDungeon->goal == GOAL_CHESTS && pickup->kind == PICKUP_CHEST && pickup->value == 0)))
        {
            *x = PX(pickup->x);
            *y = PX(pickup->y);
            return TRUE;
        }
    }
    return FALSE;
}

static void UpdateMarker(void)
{
    struct Sprite *sprite = &gSprites[sDungeon->markerSpriteId];
    s32 x, y;

    if (sDungeon->frame % 32 >= 22 || !GetMarkerTarget(&x, &y))
    {
        sprite->invisible = TRUE;
        return;
    }
    x -= sDungeon->camX;
    y -= sDungeon->camY + 22;
    sprite->x = max(10, min(x, DISPLAY_WIDTH - 10));
    sprite->y = max(26, min(y, DISPLAY_HEIGHT - 26));
    sprite->invisible = FALSE;
}

static void UpdateEnemySprites(u32 index)
{
    struct Enemy *enemy = &sDungeon->enemies[index];
    struct Sprite *sprite;
    s32 x = PX(enemy->x);
    s32 y = PX(enemy->y) - 8 - (enemy->hovers ? GetHoverHeight(index + 1) : 0);

    if (abs(x - sDungeon->camX - DISPLAY_WIDTH / 2) > DISPLAY_WIDTH / 2 + 40
     || abs(y - sDungeon->camY - DISPLAY_HEIGHT / 2) > DISPLAY_HEIGHT / 2 + 40)
    {
        RemoveEnemySprites(enemy);
        return;
    }
    if (enemy->spriteId == MAX_SPRITES)
        CreateEnemySprite(enemy);
    if (enemy->spriteId == MAX_SPRITES)
        return;

    sprite = &gSprites[enemy->spriteId];
    PlaceSprite(sprite, x, y);
    SetActorDepth(sprite);
    if (!enemy->big) // The flip bits select the matrix of scaled sprites
        SetSpriteFacing(sprite, enemy->x < sDungeon->playerX);
    UpdateMonIconFrame(sprite);
    if (enemy->dying % 4 >= 2)
        sprite->invisible = TRUE;

    if (enemy->auraSpriteId != MAX_SPRITES)
    {
        sprite = &gSprites[enemy->auraSpriteId];
        PlaceSprite(sprite, x, y - 4);
        sprite->oam.tileNum = GetSpriteTileStartByTag(TAG_AURA) + (sDungeon->frame / 8 % 2) * 64;
        sprite->subpriority = min(gSprites[enemy->spriteId].subpriority + 1, 244);
        if (enemy->dying)
            sprite->invisible = TRUE;
    }

    // Only those that were hit have a bar
    if (enemy->barSpriteId == MAX_SPRITES && (enemy->big || enemy->hp < enemy->maxHp))
    {
        enemy->barSpriteId = CreateSprite(&sHpBarTemplate, 0, 0, 1);
        UpdateEnemyHpBar(enemy);
    }
    if (enemy->barSpriteId != MAX_SPRITES)
    {
        sprite = &gSprites[enemy->barSpriteId];
        PlaceSprite(sprite, x, PX(enemy->y) - (enemy->big ? 38 : enemy->hovers ? 30 : 25));
        if (enemy->dying)
            sprite->invisible = TRUE;
    }
}

static void UpdateSpritePositions(void)
{
    u32 i, trail;
    struct Npc *npc;
    struct Ally *ally;
    struct Dungeon *d = sDungeon;
    struct Sprite *sprite;

    sprite = &gSprites[d->playerSpriteId];
    PlaceSprite(sprite, PX(d->playerX), PX(d->playerY) - 8 - (sRun.area == AREA_SPACE || DoesSpeciesHover(sRun.species) ? GetHoverHeight(0) : 0));
    SetActorDepth(sprite);
    SetSpriteFacing(sprite, d->facingRight);
    UpdateMonIconFrame(sprite);
    if (d->hurtTimer % 8 >= 4 || d->phase == PHASE_RESULT)
        sprite->invisible = TRUE;

    for (i = 0; i < d->enemyCount; i++)
    {
        if (d->enemies[i].active)
            UpdateEnemySprites(i);
    }

    for (i = 0; i < MAX_PROJECTILES; i++)
    {
        if (d->projectiles[i].active)
            PlaceSprite(&gSprites[d->projectiles[i].spriteId], PX(d->projectiles[i].x), PX(d->projectiles[i].y) - 4);
    }
    for (i = 0; i < MAX_PICKUPS; i++)
    {
        if (d->pickups[i].active)
            PlaceSprite(&gSprites[d->pickups[i].spriteId], PX(d->pickups[i].x), PX(d->pickups[i].y));
    }
    for (i = 0; i < MAX_NPCS; i++)
    {
        npc = &d->npcs[i];
        if (npc->kind == NPC_NONE)
            continue;
        sprite = &gSprites[npc->spriteId];
        PlaceSprite(sprite, PX(npc->x), PX(npc->y) - 8);
        SetActorDepth(sprite);
        UpdateMonIconFrame(sprite);
        PlaceSprite(&gSprites[npc->extraSpriteId], PX(npc->x), PX(npc->y) - (npc->kind == NPC_CAPTIVE ? 8 : 30));
        if (npc->kind != NPC_CAPTIVE && d->frame % 32 >= 22)
            gSprites[npc->extraSpriteId].invisible = TRUE;
    }
    for (i = 0; i < sRun.allyCount; i++)
    {
        ally = &d->allies[i];
        trail = (d->trailPos + TRAIL_LENGTH - (i + 1) * TRAIL_SPACING) % TRAIL_LENGTH;
        if (ally->x != d->trailX[trail])
            ally->facingRight = d->trailX[trail] > ally->x;
        ally->x = d->trailX[trail];
        ally->y = d->trailY[trail];
        sprite = &gSprites[ally->spriteId];
        PlaceSprite(sprite, ally->x, ally->y - 8 - (sRun.area == AREA_SPACE || DoesSpeciesHover(sRun.allies[i]) ? GetHoverHeight(i + 12) : 0));
        SetActorDepth(sprite);
        SetSpriteFacing(sprite, ally->facingRight);
        UpdateMonIconFrame(sprite);
    }

    sprite = &gSprites[d->portalSpriteId];
    PlaceSprite(sprite, d->portalX, d->portalY);
    sprite->oam.tileNum = GetSpriteTileStartByTag(TAG_PORTAL) + (d->portalOpen ? 16 + (d->frame / 12 % 2) * 16 : 0);
    if (sRun.area == AREA_SPACE) // The cave entrance is part of the map there
        sprite->invisible = TRUE;
    UpdateMarker();
}

static void DrawAttackMenu(void)
{
    u32 i, y;
    u16 move;
    const u8 *color;

    CopyToWindowPixelBuffer(WIN_MENU, sHudMenuGfx, sizeof(sHudMenuGfx), 0);
    Print(WIN_MENU, GetStringCenterAlignXOffset(FONT_SMALL_NARROW, sText_ChooseAttack, 26 * 8), 2, sTextYellow, sText_ChooseAttack);
    for (i = 0; i < sDungeon->choiceCount; i++)
    {
        move = sDungeon->choices[i];
        color = i == sDungeon->menuPos ? sTextWhite : sTextGray;
        y = 15 + i * 12;
        if (i == sDungeon->menuPos)
            Print(WIN_MENU, 6, y, sTextYellow, sText_Cursor);
        Print(WIN_MENU, 16, y, color, gMoveNames[move]);
        Print(WIN_MENU, 104, y, color, GetKitOfType(gBattleMoves[move].type)->name);
        if (GetAttackPattern(move) != PATTERN_HEAL)
        {
            ConvertIntToDecimalStringN(gStringVar4, gBattleMoves[move].power, STR_CONV_MODE_RIGHT_ALIGN, 3);
            Print(WIN_MENU, 148, y, color, gStringVar4);
        }
        if (move == sRun.attackB)
            Print(WIN_MENU, 172, y, sTextGreen, sText_Current);
    }
    FillWindowPixelRect(WIN_MENU, PIXEL_FILL(COL_GLOW), 8, 64, 192, 1);
    Print(WIN_MENU, 8, 65, sTextWhite, sPatterns[GetAttackPattern(sDungeon->choices[sDungeon->menuPos])].description);
    CopyWindowToVram(WIN_MENU, COPYWIN_GFX);
}

static u32 AddToAttackPool(u16 *pool, u32 count, u16 move, u32 minPower, u32 maxPower)
{
    const struct BattleMove *info = &gBattleMoves[move];
    u32 i;

    if (count == MAX_ATTACK_POOL || move == sRun.moves.automatic || move == GetMoveA() || move == sRun.attackB)
        return count;
    if (GetAttackPattern(move) == PATTERN_HEAL)
    {
        if (sRun.level < 20)
            return count;
    }
    else if (!IsUsableAttack(move) || info->power < minPower || info->power > maxPower)
    {
        return count;
    }
    for (i = 0; i < count; i++)
    {
        if (pool[i] == move)
            return count;
    }
    pool[count] = move;
    return count + 1;
}

// Collects the attacks that suit the level: what the Pokémon has learned by now, and TMs
// and HMs up to a power that rises with the level. If that is not enough for a choice,
// relax allows weaker attacks first, then those of later evolutions, then everything.
static u32 FillAttackPool(u16 *pool, u32 relax)
{
    u32 i;
    u32 count = 0;
    u32 minPower = relax >= 1 ? 2 : min(40 + sRun.level / 2, 70);
    u32 maxPower = relax >= 3 ? 255 : 50 + sRun.level * 3 / 2;
    u16 species = sRun.starter;
    const u16 *learnset;

    for (;;)
    {
        learnset = gLevelUpLearnsets[species];
        for (i = 0; learnset[i] != LEVEL_UP_END; i++)
        {
            if (relax >= 3 || (learnset[i] & LEVEL_UP_MOVE_LV) >> 9 <= sRun.level)
                count = AddToAttackPool(pool, count, learnset[i] & LEVEL_UP_MOVE_ID, minPower, 255);
        }
        for (i = 0; i < NUM_TECHNICAL_MACHINES + NUM_HIDDEN_MACHINES; i++)
        {
            if (CanSpeciesLearnTMHM(species, i))
                count = AddToAttackPool(pool, count, ItemIdToBattleMoveId(ITEM_TM01 + i), minPower, maxPower);
        }
        if ((species == sRun.species && relax < 2) || GetNextForm(species, sRun.evolutionSeed, &species) == 0)
            return count;
    }
}

static void OpenAttackMenu(void)
{
    u16 pool[MAX_ATTACK_POOL];
    u32 i, pick;
    u32 count = 0;
    u32 offered = 0;
    u8 type = sKits[sRun.kit].type;

    for (i = 0; i <= 3 && (i < 3 ? count < 3 : count == 0); i++)
        count = FillAttackPool(pool, i);
    if (sRun.attackB != MOVE_NONE)
        sDungeon->choices[offered++] = sRun.attackB;
    // One attack of the Pokémon's own type, if there is any
    pick = count != 0 ? Random() % count : 0;
    for (i = 0; i < count && gBattleMoves[pool[pick]].type != type; i++)
        pick = (pick + 1) % count;
    while (offered < ATTACK_CHOICES && count != 0)
    {
        sDungeon->choices[offered++] = pool[pick];
        pool[pick] = pool[--count];
        if (count != 0)
            pick = Random() % count;
    }
    sDungeon->choiceCount = offered;
    sRun.canChooseAttack = FALSE;
    if (offered == 0)
        return;

    HideBanner();
    sDungeon->menuPos = 0;
    sDungeon->menuDelay = 25;
    sDungeon->phase = PHASE_CHOICE;
    DrawAttackMenu();
    PutWindowTilemap(WIN_MENU);
    CopyBgTilemapBufferToVram(0);
    PlaySE(SE_SUCCESS);
}

static void UpdateAttackMenu(void)
{
    struct Dungeon *d = sDungeon;

    if (d->menuDelay != 0)
    {
        d->menuDelay--;
    }
    else if (JOY_NEW(DPAD_UP | DPAD_DOWN))
    {
        d->menuPos = (d->menuPos + (JOY_NEW(DPAD_DOWN) ? 1 : d->choiceCount - 1)) % d->choiceCount;
        PlaySE(SE_SELECT);
        DrawAttackMenu();
    }
    else if (JOY_NEW(A_BUTTON))
    {
        ClearWindowTilemap(WIN_MENU);
        CopyBgTilemapBufferToVram(0);
        d->phase = PHASE_PLAY;
        if (sRun.attackB != d->choices[d->menuPos])
        {
            sRun.attackB = d->choices[d->menuPos];
            d->cooldownB = 0;
            d->burstShotsB = 0;
            PlaySE(SE_EXP_MAX);
            ShowBanner(sText_NewAttack, gMoveNames[sRun.attackB], 90);
        }
        else
        {
            PlaySE(SE_SELECT);
        }
        d->redrawBottom = TRUE;
    }
}

static void UpdateGameplay(void)
{
    u32 i, cell;

    cell = (PX(sDungeon->playerY) >> 4) * MAP_SIZE + (PX(sDungeon->playerX) >> 4);
    if (cell != sDungeon->distCell && sDungeon->frame % 8 == 0)
    {
        sDungeon->distCell = cell;
        CalculateDistances(cell % MAP_SIZE, cell / MAP_SIZE);
    }

    UpdatePlayer();
    for (i = 0; i < sDungeon->enemyCount; i++)
    {
        if (sDungeon->enemies[i].active)
            UpdateEnemy(i);
    }
    UpdateProjectiles();
    UpdatePickups();
    UpdateNpcs();

    if (sDungeon->bannerTimer != 0 && --sDungeon->bannerTimer == 0)
    {
        HideBanner();
        if (sDungeon->announceGoal)
        {
            sDungeon->announceGoal = FALSE;
            if (sDungeon->enemiesLeft != 0)
                ShowBanner(sText_DefeatAll, sGoalTexts[sDungeon->goal], 150);
        }
    }

    if (sDungeon->phase != PHASE_PLAY)
        return;
    if (sDungeon->portalOpen
     && DistanceSquared(PX(sDungeon->playerX), PX(sDungeon->playerY), sDungeon->portalX, sDungeon->portalY) < 12 * 12)
    {
        CollectRemainingExp();
        PlaySE(SE_WARP_OUT);
        HealPlayer(4);
        BeginNormalPaletteFade(PALETTES_ALL, 1, 0, 16, RGB_WHITE);
        sDungeon->phase = PHASE_NEXT_FLOOR;
    }
    else if (JOY_NEW(START_BUTTON))
    {
        PlaySE(SE_SELECT);
        ShowBanner(sText_Pause, sText_PauseHelp, 0);
        sDungeon->phase = PHASE_PAUSE;
    }
    else if (sRun.canChooseAttack && sDungeon->bannerTimer == 0)
    {
        OpenAttackMenu();
    }
}

static void GoToNextArea(void)
{
    if (sRun.area == AREA_SPACE)
    {
        sRun.area = AREA_REST;
    }
    else if (sRun.area == AREA_DUNGEON && sRun.floor % FLOORS_PER_CAVE == 0)
    {
        sRun.area = AREA_SPACE;
    }
    else if (sRun.area == AREA_DUNGEON && sRun.floor % FLOORS_PER_BLOCK == 0)
    {
        sRun.area = AREA_REST;
    }
    else
    {
        sRun.area = AREA_DUNGEON;
        sRun.floor++;
    }
}

static void EndRun(void)
{
    BeginNormalPaletteFade(PALETTES_ALL, 1, 0, 16, RGB_BLACK);
    sDungeon->phase = PHASE_QUIT;
}

static void CB2_Dungeon(void)
{
    u8 *str;

    sDungeon->frame++;
    switch (sDungeon->phase)
    {
    case PHASE_FADE_IN:
        if (!gPaletteFade.active)
            sDungeon->phase = PHASE_PLAY;
        break;
    case PHASE_PLAY:
        UpdateGameplay();
        break;
    case PHASE_CHOICE:
        UpdateAttackMenu();
        break;
    case PHASE_PAUSE:
        if (JOY_NEW(START_BUTTON))
        {
            HideBanner();
            sDungeon->phase = PHASE_PLAY;
        }
        else if (JOY_NEW(SELECT_BUTTON))
        {
            sRun.bestFloor = max(sRun.bestFloor, sRun.floor);
            EndRun();
        }
        break;
    case PHASE_NEXT_FLOOR:
        if (!gPaletteFade.active)
        {
            GoToNextArea();
            SetMainCallback2(CB2_InitFloor);
            return;
        }
        break;
    case PHASE_DYING:
        sDungeon->hurtTimer = sDungeon->timer;
        if (--sDungeon->timer == 0)
        {
            sRun.bestFloor = max(sRun.bestFloor, sRun.floor);
            str = StringCopy(gStringVar4, sText_Defeated);
            ConvertIntToDecimalStringN(str, sRun.floor, STR_CONV_MODE_LEFT_ALIGN, 4);
            ShowBanner(gStringVar4, sText_PressA, 0);
            sCurrentSong = MUS_DUMMY;
            sDungeon->phase = PHASE_RESULT;
        }
        break;
    case PHASE_RESULT:
        if (JOY_NEW(A_BUTTON | START_BUTTON))
            EndRun();
        break;
    case PHASE_QUIT:
        if (!gPaletteFade.active)
        {
            SetMainCallback2(CB2_InitInfinityStarterSelect);
            return;
        }
        break;
    }

    UpdateCamera();
    UpdateSpritePositions();
    if (sDungeon->redrawBars)
    {
        sDungeon->redrawBars = FALSE;
        DrawExpBar();
        DrawCooldownBars();
        CopyWindowToVram(WIN_TOP, COPYWIN_GFX);
        CopyWindowToVram(WIN_BOTTOM, COPYWIN_GFX);
    }
    if (sDungeon->redrawTop)
    {
        sDungeon->redrawTop = FALSE;
        DrawTopWindow();
    }
    if (sDungeon->redrawBottom)
    {
        sDungeon->redrawBottom = FALSE;
        DrawBottomWindow();
    }
    RunScreen();
}
