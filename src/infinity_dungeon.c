#include "global.h"
#include "battle.h"
#include "battle_main.h"
#include "bg.h"
#include "data.h"
#include "decompress.h"
#include "dma3.h"
#include "m4a.h"
#include "gpu_regs.h"
#include "infinity_dungeon.h"
#include "infinity_mons.h"
#include "international_string_util.h"
#include "load_save.h"
#include "main.h"
#include "malloc.h"
#include "menu.h"
#include "palette.h"
#include "party_menu.h"
#include "pokemon.h"
#include "pokemon_icon.h"
#include "random.h"
#include "rtc.h"
#include "save.h"
#include "scanline_effect.h"
#include "sound.h"
#include "sprite.h"
#include "string_util.h"
#include "task.h"
#include "text.h"
#include "trig.h"
#include "window.h"
#include "constants/rgb.h"
#include "constants/songs.h"

/*
 * Infinity Dungeon: a real-time roguelike that replaces "New Game".
 *
 *  - The normal mode ends after NORMAL_MODE_FLOORS with a final boss. The endless mode goes
 *    on until the player loses. Challenges belong to it as well. Both are locked until the
 *    normal mode is finished once.
 *  - Chests can hold what the player's Pokémon needs to mega evolve (if it can) and to
 *    terastallize. Both last until the end of the run and can be combined. See TryTransform.
 *  - Some chests are traps. See SpringTrap.
 *  - Each day has a challenge with its own starters, difficulty, condition and last floor.
 *    See SetUpDailyChallenge. It needs the clock, and has its own place in the save.
 *  - Starter select: one random Pokémon per type, new ones each time. Their attacks
 *    are derived from what they can learn.
 *  - Each floor is generated at random. The portal to the next floor opens once every
 *    enemy is defeated and the goal of the floor is reached. Floors come in blocks of
 *    FLOORS_PER_BLOCK. The enemies get stronger with each floor. Every BOSS_INTERVAL
 *    floors there is a boss with helpers.
 *  - A cave has FLOORS_PER_CAVE floors. After the last one the player floats through
 *    open space to the entrance of the next cave, which has different surroundings
 *    and Pokémon. The order of the caves depends on the run. See sThemeLayouts for the
 *    shapes of the floors.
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
 *  - After each block there is a rest area. It saves the run, see IsCheckpoint. The allies and
 *    the captives freed in the dungeon line up there, and the player picks one of them as
 *    the helper until the next rest area, or nobody.
 *  - Defeated enemies also give stardust, which is kept after a defeat. It buys items in the
 *    shop of each rest area (see OpenShop) and permanent upgrades in the main menu.
 *  - Some attacks leave the target burned, slowed down, paralyzed or poisoned, see sStatuses.
 *    That goes for the player as well.
 *  - Allies have a role that depends on their type: they hit harder, heal the player, slow
 *    enemies down or catch their shots. See sTypeRoles.
 *  - Bosses have two attacks of their own, see UpdateBoss.
 *  - The boss rush (sBossRush) starts in a rest area. All bosses come once, in any order, with
 *    a rest area after every RUSH_REST_INTERVAL of them.
 *  - A clock runs in every mode while the player is in a cave, see UpdateClock and recordTimes.
 *  - The Pokédex in the main menu shows which Pokémon the player has defeated or had in the
 *    team. Those from the team can be the starter. Achievements give stardust.
 *  - Shiny Pokémon are caught after their defeat and can be the starter from then on. They
 *    come in SHINY_TIERS tiers. The higher the tier, the luckier the player, see GetLuck.
 *  - In the endless mode, a DNA splicer fuses the player's Pokémon with one of the helpers
 *    in the rest area. See FuseInfinityMons.
 *  - Rare Pokémon flee. When they are caught, they come along until the next rest area.
 *  - Allies walk beside and behind the player and attack by themselves. They cannot be hurt.
 *  - Losing ends the run. It can be continued from its last rest area in the main menu.
 *  - The settings and records are saved in the sector that Emerald uses for the recorded
 *    battle.
 *  - The main menu replaces the original one, which is still used for the Emerald story.
 *  - A challenge limits the starters to one type, one region or both. Evolutions, allies
 *    and enemies are the same as without it. See IsAllowedStarter.
 *
 * Actor and projectile positions are in pixels with 8 fractional bits (Q_8).
 * The images come from dev_scripts/infinity_dungeon_gfx.py.
 */

#define MAP_SIZE          32 // in 16x16 cells; fills a 512x512 background
#define MAP_MARGIN        3
#define MAX_ENEMIES       30 // At most 32, because of hitMask
#define MAX_GROUPS        8
#define MAX_PROJECTILES   32
#define MAX_PICKUPS       14
#define SHARD_COUNT       3
#define MAX_ALLIES        3
#define HELPER_COLUMNS    2
#define MENU_ITEMS_SHOWN  5  // The menu scrolls if there are more
#define MAX_RESCUED       4
#define SHOP_NPC          (MAX_ALLIES + MAX_RESCUED) // The others line up in the rest area
#define MAX_NPCS          (SHOP_NPC + 1)
#define SHINY_NPC         2   // In the dungeon, after the captive and the rare one
#define CATCH_FRAMES      100
#define SHOP_OFFERS       4
#define MAX_STARDUST      50000
#define MAX_BOOSTS        20
#define MAX_SPEED_BOOSTS  8
#define PLAYER_SPEED_PERCENT 115 // Walking speed of the player, on top of the Pokémon's own
#define GAME_SPEED_PERCENT 110   // Everybody walks and every shot flies this much faster. Shots reach as far as before
#define TRAIL_LENGTH      64
#define TRAIL_SPACING     16
#define ALLY_DISTANCE     26
#define ALLY_DISTANCE_FAR 46
#define ALLY_TURN_SPEED   6
#define ALLY_MAX_SPEED    0x540 // Faster than any player
#define MAX_DIGITS        12
#define SAVE_VERSION      2  // See struct SaveData
#define DEX_BYTES         ((MON_COUNT + 7) / 8) // One bit per Pokémon
#define MAX_MAP_MARKERS   24
#define MAX_STARTERS      18 // One per type
#define TYPE_CHOICES      (MAX_STARTERS + 1) // In a challenge, 0 is any type
#define FLOORS_PER_BLOCK  5
#define BOSS_INTERVAL     10
#define FLOORS_PER_CAVE   10 // Must be a multiple of FLOORS_PER_BLOCK
#define START_LEVEL       5
#define SPECIAL_B_LEVEL   10
#define TIERS_A           3
#define ANY_TYPE          0xFF
#define MIN_STARTER_ATTACKS 6 // So that there is something to choose for B
#define ATTACK_CHOICE_INTERVAL 5
#define ATTACK_CHOICES    4 // The first one is the attack that the player already has
#define MAX_ATTACK_POOL   80
#define MAX_ENEMY_LEVEL   250 // Not in the endless mode, see GetFloorLevel
#define NORMAL_MODE_FLOORS 50  // The endless mode has no end
#define NORMAL_MODE_SCALE  2   // The normal mode ends where the endless mode is at floor NORMAL_MODE_FLOORS * this
#define NORMAL_MODE_EASY   5   // Up to this floor, the normal mode is as easy as the endless mode
#define MAX_SPLICERS      9
#define SPLICER_PRICE     150
#define VICTORY_STARDUST  500

#define SECOND              60 // Frames
#define STOPWATCH_FLOORS    20
#define STOPWATCH_STARDUST  100 // Only for a new record
#define COUNTDOWN_START     (180 * SECOND)
#define COUNTDOWN_MAX       (600 * SECOND - 1) // 9:59
#define COUNTDOWN_WARNING   30  // Seconds
#define COUNTDOWN_ENEMY     1   // Seconds for a defeated enemy,
#define COUNTDOWN_BIG       5   // a big one
#define COUNTDOWN_BOSS      20  // and a boss

#define BOSS_COUNT          22 // See sBosses
#define RUSH_REST_INTERVAL  2  // Bosses between two rest areas
#define RUSH_START_LEVEL    20 // Reached in the first rest area
#define RUSH_LEVELS         5  // The bosses get stronger by this many levels, and each one gives about as many
#define RUSH_DEPTH          4  // One boss counts as this many floors
#define RUSH_HELPERS        4  // Waiting in each rest area. At most MAX_RESCUED
#define RUSH_STARDUST       500 // For all bosses

#define STARDUST_DIVISOR  75 // Stardust of an enemy: (10 + depth) * (5 + upgrade) / this, with the factor of its kind
#define DAILY_MIN_STARTERS 3
#define UNLOCKED_CHANCE   4 // One in this many: a Pokémon bought in the Pokédex takes the place of a starter
#define MEGA_LEVEL        30
#define TERA_LEVEL        20
#define MEGA_LEVEL_DAILY  20 // Daily challenges are short
#define TERA_LEVEL_DAILY  12
#define TRAP_MIN_FLOOR    3
#define TRAP_BOSS_FLOOR   6
#define PLAYER_MAX_LEVEL  200 // Not in the endless mode
#define TECHNICAL_MAX_LEVEL 5000 // Only so that no value overflows. Out of reach
#define DEEP_FLOOR        80  // Many more strong enemies from here on, in all modes
#define ENDLESS_FLOOR     90  // About where the enemies reach MAX_ENEMY_LEVEL. In the endless mode they go on from here,
#define ENDLESS_LEVELS    2   // with this many levels more,
#define ENDLESS_PERCENT   1   // and with this much more HP and attack on every floor, without an end
#define CHECKPOINT_FLOORS 25  // The endless mode only saves in the rest areas after this many floors
#define FUSED_ENEMY_FLOOR 30  // Fusions are among the enemies of the endless mode from here on
#define ENEMY_BOOST_PERMILLE 50 // Each stat boost of the player gives the enemies half as much of another stat
#define MEGA_ENEMY_PERCENT  20 // Stronger enemies once the player has mega evolved
#define RARE_PORTAL_MIN_FLOOR 5
#define ALLY_MEGA_DONE    0x8000 // In allyStones: the helper has mega evolved
#define MEGA_FLOORS       5      // A mega evolution lasts this many floors, then the mega stone is spent
#define UNREACHED         0xFF

#define POWER_AUTO        40
#define POWER_CONTACT     40
#define POWER_ENEMY_SHOT  35
#define SHOTS_SPECIAL_A   5
#define COOLDOWN_AUTO     36
#define COOLDOWN_ALLY     60
#define COOLDOWN_A        180
#define AUTO_RANGE        100

#define STATUS_TICK       8   // Damage every so many steps of a status. A step takes 4 frames
#define HEAL_INTERVAL     240 // Frames between two heals of a healer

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
#define TAG_STATUS        0x201D
#define TAG_MAP           0x201E
#define TAG_SHINY         0x201F // First of 6 palette tags for each tier. Only the first one in the dungeon, for the player
#define TAG_SILHOUETTE    0x2035
#define TAG_BALL          0x2036
#define TAG_RARE_PORTAL   0x2037
#define TAG_FRONT         0x2038
#define TAG_SHINY_ENEMY   (TAG_AURA + 1) // Replaces that of totem Pokémon, as there is no other one left

#define CHARBASE_TILES    1
#define SPACE_TILE_OFFSET 64
#define MAPBASE_SPACE     26
#define MAPBASE_TEXT      27
#define MAPBASE_DUNGEON   28
#define PAL_SPACE         0
#define PAL_DUNGEON       1
#define PAL_PLANETS       2 // and 3
#define PAL_TEXT          15
#define PAL_WEATHER       14
#define CHARBASE_WEATHER  2
#define MAPBASE_WEATHER   24
#define WEATHER_TILE      288 // In CHARBASE_WEATHER, after the tiles of deep space
#define WEATHER_PARTICLES 16  // Tiles with one particle each, after an empty one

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
    THEME_LAVA,
    THEME_ICE,
    THEME_SPORE,
    THEME_RUIN,
    THEME_SHADOW,
    THEME_OCEAN,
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
    PHASE_HELPER, // Picking the helper in the rest area
    PHASE_SHOP,
    PHASE_BOSS_INTRO, // Nobody moves while the picture of the boss is shown
};

enum {
    WIN_TOP,
    WIN_BOTTOM,
    WIN_BANNER,
    WIN_GOAL,
    WIN_MENU,
    WIN_HELPERS,
    WIN_PAUSE,
    WIN_CHALLENGE = WIN_BANNER, // Only the challenge screen has it
    WIN_MENU_ITEMS = WIN_BANNER, // Only the main menu has them, one per item
    WIN_OPTIONS = WIN_BANNER,    // Only the options and the records have it
    WIN_SHINIES = WIN_BANNER,    // Only the starter select has it
};

// What can happen instead of finding something in a chest
enum
{
    TRAP_HORDE,
    TRAP_RAGE,
    TRAP_EVOLUTION,
    TRAP_MIMIC,
    TRAP_STARS,
    TRAP_BOSS,
    TRAP_SHOCK,
    TRAP_FIRE,
    TRAP_ICE,
    TRAP_POISON,
    TRAP_COUNT
};

// What is special about a daily challenge
enum
{
    CONDITION_ALONE,
    CONDITION_LUCKY,
    CONDITION_HORDES,
    CONDITION_FRAGILE,
    CONDITION_FAST,
    CONDITION_NO_HEALING,
    CONDITION_RAPID_FIRE,
    CONDITION_GLASS,
    CONDITION_COUNT
};

enum {
    OPTION_DIFFICULTY,
    OPTION_AUTO_B,
    OPTION_DAMAGE,
    OPTION_SHAKE,
    OPTION_MUSIC,
    OPTION_EFFECTS,
    OPTION_SPEAKERS,
    OLD_SETTING_COUNT,
    OPTION_MAP = OLD_SETTING_COUNT, // This and later ones are in another place of the save
    SETTING_COUNT,
    OPTION_DELETE = SETTING_COUNT, // Deletes the records instead of holding a value
    OPTION_RESET,  // Deletes everything
    OPTION_COUNT
};

enum {
    DIFFICULTY_EASY,
    DIFFICULTY_NORMAL,
    DIFFICULTY_HARD,
    DIFFICULTY_COUNT
};

enum {
    MAP_ON, // The first one, as it is 0 in older saves
    MAP_OFF,
};

// Runs against the clock, which only runs while the player moves through a cave. They are not saved
enum {
    TIME_MODE_NONE,
    TIME_MODE_STOPWATCH, // As fast as possible to STOPWATCH_FLOORS
    TIME_MODE_COUNTDOWN, // The run ends when the time is up. Defeated enemies and cleared floors give more
};

// The modes in the list of records
enum {
    RECORD_NORMAL,
    RECORD_ENDLESS,
    RECORD_DAILY,
    RECORD_STOPWATCH,
    RECORD_COUNTDOWN,
    RECORD_RUSH,
    RECORD_MODE_COUNT
};

#define RECORD_WON 0x80000000 // In recordTimes: the time of a victory, not only up to the best floor
#define UNTIMED    0xFFFFFFFF // The time of a run from an older save

enum {
    MUSIC_OFF,
    MUSIC_QUIET,
    MUSIC_MEDIUM,
    MUSIC_LOUD,
    MUSIC_LEVEL_COUNT
};

enum {
    ITEM_CONTINUE, // Only there if a run is saved
    ITEM_NORMAL_MODE,
    ITEM_ENDLESS_MODE,
    ITEM_CHALLENGE,
    ITEM_STOPWATCH,
    ITEM_COUNTDOWN,
    ITEM_BOSS_RUSH,
    ITEM_UPGRADES,
    ITEM_DEX,
    ITEM_ACHIEVEMENTS,
    ITEM_RECORDS,
    ITEM_OPTIONS,
    MENU_ITEM_COUNT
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
    DIGITS_GREEN,
};

// The order is the same as in status.png
enum {
    STATUS_NONE,
    STATUS_BURN,
    STATUS_SLOW,
    STATUS_PARALYSIS,
    STATUS_POISON,
    STATUS_COUNT
};

enum {
    ICON_TEAM = STATUS_COUNT - 1, // Other images in status.png
    ICON_SHINY, // One for each tier
    ICON_CRYSTAL = ICON_SHINY + SHINY_TIERS,
};

// What an ally does, see sTypeRoles
enum {
    ROLE_ATTACKER,
    ROLE_HEALER,
    ROLE_SLOWER,
    ROLE_GUARD,
    ROLE_COUNT
};

// Lists of Pokémon in the save
enum {
    DEX_SEEN,
    DEX_OWNED, // Was in the team, or is a strong one that was defeated
    DEX_SHINY, // Caught. These can always be chosen as starters
    DEX_LIST_COUNT
};

// The save has one bit for each, so new ones have to be added at the end.
enum {
    ACHIEVEMENT_RESCUE,
    ACHIEVEMENT_BOSS,
    ACHIEVEMENT_FLOOR_25,
    ACHIEVEMENT_FLOOR_50,
    ACHIEVEMENT_FLOOR_100,
    ACHIEVEMENT_ALONE_25,
    ACHIEVEMENT_ALONE_50,
    ACHIEVEMENT_HARD_20,
    ACHIEVEMENT_UNHURT,
    ACHIEVEMENT_UNHURT_BOSS,
    ACHIEVEMENT_MEGA,
    ACHIEVEMENT_LEGENDARY,
    ACHIEVEMENT_SHINY,
    ACHIEVEMENT_LEVEL_50,
    ACHIEVEMENT_DEFEATED_1000,
    ACHIEVEMENT_DEX_100,
    ACHIEVEMENT_DEX_500,
    ACHIEVEMENT_NORMAL_MODE,
    ACHIEVEMENT_FUSION,
    ACHIEVEMENT_DAILY,
    ACHIEVEMENT_DAILY_7,
    ACHIEVEMENT_MEGA_PLAYER,
    ACHIEVEMENT_TERA,
    ACHIEVEMENT_TRAP_BOSS,
    ACHIEVEMENT_HARD_VICTORY,
    ACHIEVEMENT_ALONE_VICTORY,
    ACHIEVEMENT_FLOOR_150,
    ACHIEVEMENT_LEVEL_150,
    ACHIEVEMENT_RARE_PORTAL,
    ACHIEVEMENT_TERA_5,
    ACHIEVEMENT_ALLY_MEGA,
    ACHIEVEMENT_HARD_BOSS_80,
    ACHIEVEMENT_COUNT // At most 32
};

enum {
    BOSS_ATTACK_NONE,
    BOSS_ATTACK_RING,
    BOSS_ATTACK_SPIRAL,
    BOSS_ATTACK_TELEPORT,
    BOSS_ATTACK_CHARGE,
    BOSS_ATTACK_FLIGHT,
    BOSS_ATTACK_BLACK_HOLE,
    BOSS_ATTACK_CALL,
    BOSS_ATTACK_HEAL,
    BOSS_ATTACK_TIME,
    BOSS_ATTACK_SHOCKWAVE,
    BOSS_ATTACK_METEORS,
    BOSS_ATTACK_DOUBLE_TEAM,
    BOSS_ATTACK_COUNT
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
    NPC_RESCUED,    // Waits in the rest area
    NPC_SHOP,       // Press A to open its shop
    NPC_SHINY,      // Defeated. Touch to catch it in a ball
};

enum {
    CHEST_POTION,
    CHEST_LEVEL_CANDY,
    CHEST_ATTACK_BOOST,
    CHEST_DEFENSE_BOOST,
    CHEST_SPEED_BOOST,
    CHEST_HP_BOOST,
    CHEST_REVIVE,
    CHEST_ITEM_COUNT,
    SHOP_ATTACK_B = CHEST_ITEM_COUNT, // Only in the shop: another choice for attack B
    ITEM_SPLICER,   // Only in the endless mode. Counted in struct RunExtra
};

// Bought with stardust in the main menu. They count in every run.
enum {
    UPGRADE_HP,
    UPGRADE_ATTACK,
    UPGRADE_DEFENSE,
    UPGRADE_EXP,
    UPGRADE_STARDUST,
    UPGRADE_LEVEL,
    UPGRADE_HELPER,
    UPGRADE_COUNT
};

enum {
    KIND_NORMAL,
    KIND_HORDE,
    KIND_SHINY,
    KIND_MEGA,  // This and the following ones are big
    KIND_TOTEM,
    KIND_LEGENDARY,
    KIND_BOSS,
    KIND_FUSION, // Of species and Dungeon.fusionPartner, see gInfinityFusedEnemy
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
    u16 sfx;
};

struct MenuItem
{
    const u8 *name;
    const u8 *help;
    u16 species;    // Its icon is shown on the item
};

struct Upgrade
{
    const u8 *name;
    const u8 *help;
    u16 price;      // Of the first level. The second one costs twice as much, and so on
    u8 maxLevel;
};

struct Achievement
{
    const u8 *name;
    const u8 *help;
    u16 stardust;
};

struct Role
{
    const u8 *description;
    u8 power;
};

struct Option
{
    const u8 *name;
    const u8 *help;
    const u8 *const *values;
    u8 valueCount;
    u8 defaultValue;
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
    u16 hp;
    u16 maxHp;
    u8 spriteId;    // MAX_SPRITES while there is no sprite. The same for the next two
    u8 barSpriteId;
    u8 auraSpriteId;
    u8 active:1;
    u8 big:1;       // Mega, totem, legendary or boss
    u8 ranged:1;
    u8 alerted:1;
    u8 hovers:1;
    u8 seesPlayer:1;
    u8 extraBar:1;  // A second bar of HP is left. Only big ones have it
    u8 lootLeft:1;  // Fainting, and the berry and orbs did not drop yet
    u8 dying;       // Frames left of the faint animation
    u8 attackTimer;
    u8 shootTimer;
    u8 kind;
    u8 group;       // Members of a group notice the player together. 0 for none
    u8 angle;       // Where it walks. Worked out in every other frame only, which saves time
    u8 walkDir;     // One of WALK_DIR_*
    u16 speed;
    u8 status;
    u8 statusSteps; // Left, of 4 frames each
    u8 statusSpriteId;
    u8 reserveBarSpriteId; // Shows extraBar
    u16 toughness;  // In percent. More than 100 if it would have more HP than MAX_HP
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
    u8 angle;       // Frames since the ball was thrown for NPC_SHINY
    bool8 noticed;
};

struct Ally
{
    s32 x;
    s32 y;
    u8 spriteId;
    u8 timer;
    u8 place; // Index in sAllyPlaces
    u8 walkDir;
};

#define BANNER_LINE_SIZE 64 // Longest line of the banner, with EOS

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
    u8 playerAuraSpriteId;  // Only of a mega evolution
    u8 *walkPics;           // The unpacked walking pictures of the player, or NULL if it is an icon
    u8 walkFlags;           // WALK_*
    u8 walkFrame;           // The one that is shown
    u8 walkDir;             // One of WALK_DIR_*
    bool8 isWalking;
    u8 crystalSpriteId;     // Above a terastallized one
    u8 portalSpriteId;
    u8 markerSpriteId;
    bool8 portalOpen;
    u8 redrawTop;       // REDRAW_ flags
    u8 redrawBottom;
    bool8 redrawBars;   // Only the bars that change all the time. Much faster than the rest
    bool8 facingRight;
    u8 walkAngle;   // Where the player is heading. Turns slowly, so that the allies walk around them
    bool8 chooseHelper;
    bool8 shopPrompt;   // The banner of the shop is open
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
    u8 offers[SHOP_OFFERS];         // One of CHEST_* or SHOP_ATTACK_B
    u8 offerCount;
    u8 status;          // Of the player. The same as for enemies
    u8 statusSteps;
    u8 statusSpriteId;
    bool8 wasHurt;      // On this floor
    u8 bossAttack;      // One of BOSS_ATTACK_*
    u8 bossAttacks;     // Number of attacks so far
    u8 bossAngle;
    bool8 bossHidden;   // Cannot be seen or hit
    u16 bossTimer;      // Until the next attack
    u16 bossStep;       // Frames since the start of the attack
    u8 mapSpriteId;
    bool8 mapChanged;
    u8 markerCount;
    u16 markerCells[MAX_MAP_MARKERS];
    bool8 explored[MAP_SIZE][MAP_SIZE];
    u32 mapGfx[64 * 64 / 2 / sizeof(u32)];
    u8 shinyTier;       // Of the only one on the floor
    bool8 trapBoss;     // One came out of a chest
    u16 pauseTimer;
    bool8 confirmFusion;
    bool8 fusionSwap;   // In the preview of a fusion, and which part is kept when splitting one
    bool8 confirmSplit;
    u8 pauseSpriteId;   // The picture in the pause menu or of the boss
    bool8 pauseFront;   // It is the large one, and not the icon
    u8 pausePalette;    // The number of the palette that it borrows
    u16 pauseColors[16]; // What was in there
    u8 pauseTeraType;   // The tera type when the pause began
    u8 trapSlow;        // Less speed in percent, from traps, until the next floor
    u8 trapWeak;        // Less attack in percent, the same
    bool8 strongPoison; // From a trap
    u8 rarePortalSkip;  // Floors. 0 if there is no rare portal
    bool8 rarePortalSeen;
    u8 rarePortalSpriteId;
    u16 rarePortalX;
    u16 rarePortalY;
    u16 allyDamage[MAX_ALLIES];
    u8 allyHurtTimer[MAX_ALLIES];
    u8 allyBarSpriteIds[MAX_ALLIES];
    u16 bossIdleTimer; // Frames since the boss was hit, for ABILITY_EFFECT_REGENERATE
    bool8 pinchShown;  // The banner of the ability of the player came on this floor
    u8 spriteRetryTimer; // After a sprite could not be made, no new ones for a while
    u8 crowd;            // Enemies close to the player
    u8 spritesMade;      // Enemy sprites made in this frame
    u8 frameVblank;      // gMain.vblankCounter1 when the frame began, to see whether it takes too long
    u8 hudWait;          // Frames the bars at the top and bottom waited for time to be drawn
    u8 lootMade;         // Orbs and berries dropped in this frame
    bool8 noFreeSprite;  // A search for a free sprite failed in this frame
    bool8 explorePending; // The player reached a new cell, and the map shows it a little later
    u16 fusionPartner;      // Of the fusion among the enemies, or MON_NONE
    bool8 hasWeather;
    u8 bannerStep;       // The banner is drawn over two frames, one line in each. See DrawBannerStep
    u8 bannerLines[2][BANNER_LINE_SIZE];
};

struct Run
{
    u16 species;
    u16 hp;
    u16 exp;
    u16 floor;
    u8 challengeType;   // Index in sKits + 1. 0 for any type
    u8 challengeRegion; // One of REGION_*. REGION_ANY for no limit
    u16 defeated;
    u8 kit;
    u8 level;           // The lower 8 bits, see GetLevel
    u8 area;
    u8 boosts[CHEST_ITEM_COUNT];
    u8 allyCount;
    u8 rescuedCount;
    u16 allies[MAX_ALLIES];
    u16 rescued[MAX_RESCUED];
    u16 attackB;        // Move. ATTACK_NONE until the first choice
    u8 canChooseAttack:1; // The following ones are 0 in older saves
    u8 hadHelper:1;       // Anybody who came along
    u8 shiny:1;
    u8 normalMode:1;      // Ends after NORMAL_MODE_FLOORS
    u8 shinyTier:2;       // 0 in older saves, which only have the first one
    u8 evolutionSeed;   // Decides between several possible evolutions
    u16 starter;
    struct StarterMoves moves;
};

// What would belong to struct Run, but cannot be added there without a new SAVE_VERSION
struct RunExtra
{
    u16 fusion;     // The Pokémon that the player's one was fused with, or MON_NONE
    u8 splicers:4;  // Items that allow a fusion
    u8 megaRing:1;
    u8 megaStone:1; // Always the one that the player's Pokémon needs
    u8 mega:1;      // Mega evolved
    u8 fusionMain:1; // The partner of the fusion is the main part: its shape, and its name first
    u8 dailyGoal;   // The last floor of a daily challenge, or 0 if it is none. normalMode is set as well
    u16 dailyDay;   // See ReadDailyDay
    u8 dailyDifficulty:4;
    u8 teraOrb:1;
    u8 tera:1;      // Terastallized
    u8 teraOff:1;   // The player ended the tera in the pause. It only comes back from there
    u8 unused:1;    // The next ones have to start a new byte
    u8 dailyCondition:3;
    u8 teraType:5;  // Of the tera shard. Index in sKits + 1, or 0 without one
};

// More of a run, which did not fit into struct RunExtra
struct RunExtra2
{
    u32 teraShards:18;          // One bit for each index in sKits
    u32 levelHigh:14;           // What does not fit into the level of struct Run. 0 in older saves
    u16 allyStones[MAX_ALLIES]; // Mega forms of helpers with a mega stone, with ALLY_MEGA_DONE. MON_NONE if empty
    u16 megaFloors;             // Floors since mega evolving, 4 bits each: the player, then each slot of allyStones
};

// What stays after the game is turned off. Changes to it or struct Run need a new SAVE_VERSION,
// except for new fields at the end, which are 0 in older saves.
struct SaveData
{
    u16 version;
    u8 settings[OLD_SETTING_COUNT];
    u16 bestFloors[DIFFICULTY_COUNT][TYPE_CHOICES][REGION_COUNT];
    bool8 hasRun;
    u8 runDifficulty;
    struct Run run; // As it was on entering the last rest area, plus what was bought there
    u16 stardust;
    u8 upgrades[UPGRADE_COUNT];
    u8 newSettings[SETTING_COUNT - OLD_SETTING_COUNT];
    u16 defeated;       // In all runs
    u32 achievements;   // One bit for each
    u8 dex[DEX_LIST_COUNT][DEX_BYTES];
    u8 shinyTiers[SHINY_TIERS - 1][DEX_BYTES]; // Which ones of DEX_SHINY are of the second or third tier
    u16 normalBest[DIFFICULTY_COUNT];   // Floors reached in the normal mode
    u16 victories;                      // In the normal mode
    struct RunExtra runExtra;           // Saved together with run
    struct Run dailyRun;                // The saved run of the daily challenge. No species if there is none
    struct RunExtra dailyExtra;
    u16 dailyDay;                       // The day that dailyRun and dailyBest belong to
    u16 dailyBest;                      // Floor reached on this day
    u16 dailyDone;                      // The last day with a victory
    u16 dailyCount;                     // Days with a victory
    struct RunExtra2 runExtra2;         // 0 in older saves
    struct RunExtra2 dailyExtra2;
    u8 unlocked[DEX_BYTES];             // Bought in the Pokédex, so they can come as starters. 0 in older saves
    u32 bestTimes[DIFFICULTY_COUNT];    // Of the stopwatch, in frames. 0 without one, also in older saves
    u16 stopwatchBest[DIFFICULTY_COUNT]; // Floors
    u16 countdownBest[DIFFICULTY_COUNT];
    u16 rushBest[DIFFICULTY_COUNT];     // Bosses reached in the boss rush. 0 in older saves
    u32 recordTimes[RECORD_MODE_COUNT][DIFFICULTY_COUNT]; // Frames, with RECORD_WON. 0 if unknown
    u32 runTime;                        // Of the saved runs, in frames. 0 in older saves
    u32 dailyTime;
};
STATIC_ASSERT(sizeof(struct SaveData) <= SECTOR_DATA_SIZE, SaveDataFitsIntoSector);

static EWRAM_DATA struct Dungeon *sDungeon = NULL;
static EWRAM_DATA struct Run sRun = {0};
static EWRAM_DATA struct RunExtra sRunExtra = {0};
static EWRAM_DATA struct RunExtra2 sRunExtra2 = {0};
static EWRAM_DATA u8 sTimeMode = TIME_MODE_NONE;
static EWRAM_DATA u32 sRunTime = 0;         // Frames, so far or left, or UNTIMED
static EWRAM_DATA u32 sCountdownPlayed = 0; // Frames so far, as sRunTime is what is left
static EWRAM_DATA bool8 sNewRecord = FALSE; // Set after a victory
// The boss rush: sRun.floor is the number of the boss, and 0 in the rest area at the start. It is not saved
static EWRAM_DATA bool8 sBossRush = FALSE;
static EWRAM_DATA u8 sRushOrder[BOSS_COUNT] = {0}; // Indexes in sBosses
static EWRAM_DATA u16 sEndedMegas[1 + MAX_ALLIES] = {0}; // Whose mega evolution just ended, to tell. MON_PLAYER for the player
static EWRAM_DATA u16 sMoveACache[2] = {0}; // A key and an attack, see GetMoveA
static EWRAM_DATA u16 sCursorPos = 0;
static EWRAM_DATA u16 sStarterTop = 0;      // The first one in view
static EWRAM_DATA u16 sShinyCount = 0;      // Caught ones that can be chosen after the starters
static EWRAM_DATA u8 sChallengeRow = 0;
static EWRAM_DATA u32 sStarterSeed = 0;
static EWRAM_DATA bool8 sDailyPage = FALSE;     // The challenge screen shows the daily one
static EWRAM_DATA u16 sVictoryStardust = 0;
static EWRAM_DATA u8 sPlayerTypes[2] = {0};    // Without the tera type
static EWRAM_DATA u8 sMenuRow = 0;
static EWRAM_DATA u8 sMenuTop = 0; // The first item in view
static EWRAM_DATA u8 sUpgradeRow = 0;
static EWRAM_DATA u32 sNewAchievements = 0; // Not shown yet. One bit for each
static EWRAM_DATA u8 sAchievementRow = 0;
static EWRAM_DATA u8 sAchievementTop = 0;   // The first one in view
static EWRAM_DATA u16 sDexPos = 0;
static EWRAM_DATA u16 sDexTop = 0;          // The first one in view
static EWRAM_DATA bool8 sDexConfirm = FALSE;
static EWRAM_DATA u8 sDexStarIds[MAX_STARTERS] = {0};
static EWRAM_DATA u8 sCursorSpriteId = 0;
static EWRAM_DATA u8 sStarterSpriteIds[MAX_STARTERS] = {0};
static EWRAM_DATA u8 *sFrontBuffer = NULL;     // In the heap, for the large picture
static EWRAM_DATA u16 sStarters[MAX_STARTERS] = {0};
static EWRAM_DATA u8 sFrontSpriteId = 0;
static EWRAM_DATA u8 sStarterKits[MAX_STARTERS] = {0};
static EWRAM_DATA u8 sStarterCount = 0;
static EWRAM_DATA bool8 sKeepStarters = FALSE;  // The challenge screen has shown them already
static EWRAM_DATA struct SaveData sSave = {0};
static EWRAM_DATA u8 sOptionRow = 0;
static EWRAM_DATA u8 sRecordRow = 0;    // The first one in view
static EWRAM_DATA u8 sRecordRegion = 0; // The first one in view
static EWRAM_DATA u8 sRecordDifficulty = 0;
static EWRAM_DATA bool8 sRecordTypes = FALSE; // The table of the endless mode instead of the list of modes
static EWRAM_DATA u8 sDeleteStep = 0;
static EWRAM_DATA u8 sEvolutionSeed = 0;
static EWRAM_DATA u16 sLastCheckpoint = 0; // The floor at which this run was saved, or 0
static EWRAM_DATA u16 sCurrentSong = 0;
static EWRAM_DATA MainCallback sNextScreen = NULL;

static void CB2_InitStarterSelect(void);
static void CB2_StarterSelect(void);
static void CB2_InitVictory(void);
static u8 *StringCopyRules(u8 *str);
static void CB2_Victory(void);
static void CB2_InitChallengeSelect(void);
static void CB2_ChallengeSelect(void);
static void CB2_Menu(void);
static void CB2_InitOptions(void);
static void CB2_Options(void);
static void CB2_InitRecords(void);
static void CB2_Records(void);
static void CB2_InitUpgrades(void);
static void CB2_Upgrades(void);
static void CB2_InitAchievements(void);
static void CB2_Achievements(void);
static void CB2_InitDex(void);
static void CB2_Dex(void);
static bool32 CanHitEnemy(struct Enemy *enemy);
static void UnlockAchievement(u32 id);
static void RecordFloorReached(void);
static const struct TypeKit *GetKitOfType(u8 type);
static bool32 IsSpecialSpecies(u16 species);
static bool32 FindDexKit(u16 species, u8 *kit);
static void DestroyDexIcons(void);
static bool32 IsAllyMega(u16 species);
static void EndRun(void);
static void CB2_InitFloor(void);
static void ShootBlackHole(struct Enemy *boss);
static void MoveAllies(bool32 atOnce);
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
static const u32 sTilesLava[] = INCGFX_U32("graphics/infinity_dungeon/tiles_lava.png", ".4bpp.lz");
static const u16 sTilesLavaPal[] = INCGFX_U16("graphics/infinity_dungeon/tiles_lava.png", ".gbapal");
static const u32 sTilesIce[] = INCGFX_U32("graphics/infinity_dungeon/tiles_ice.png", ".4bpp.lz");
static const u16 sTilesIcePal[] = INCGFX_U16("graphics/infinity_dungeon/tiles_ice.png", ".gbapal");
static const u32 sTilesSpore[] = INCGFX_U32("graphics/infinity_dungeon/tiles_spore.png", ".4bpp.lz");
static const u16 sTilesSporePal[] = INCGFX_U16("graphics/infinity_dungeon/tiles_spore.png", ".gbapal");
static const u32 sTilesRuin[] = INCGFX_U32("graphics/infinity_dungeon/tiles_ruin.png", ".4bpp.lz");
static const u16 sTilesRuinPal[] = INCGFX_U16("graphics/infinity_dungeon/tiles_ruin.png", ".gbapal");
static const u32 sTilesShadow[] = INCGFX_U32("graphics/infinity_dungeon/tiles_shadow.png", ".4bpp.lz");
static const u16 sTilesShadowPal[] = INCGFX_U16("graphics/infinity_dungeon/tiles_shadow.png", ".gbapal");
static const u32 sTilesOcean[] = INCGFX_U32("graphics/infinity_dungeon/tiles_ocean.png", ".4bpp.lz");
static const u16 sTilesOceanPal[] = INCGFX_U16("graphics/infinity_dungeon/tiles_ocean.png", ".gbapal");
static const u32 sSpaceGfx[] = INCGFX_U32("graphics/infinity_dungeon/space_moon.png", ".4bpp.lz");
static const u16 sSpaceMoonPal[] = INCGFX_U16("graphics/infinity_dungeon/space_moon.png", ".gbapal");
static const u16 sSpaceAsteroidPal[] = INCGFX_U16("graphics/infinity_dungeon/space_asteroid.png", ".gbapal");
static const u16 sSpaceCrystalPal[] = INCGFX_U16("graphics/infinity_dungeon/space_crystal.png", ".gbapal");
static const u16 sSpaceStationPal[] = INCGFX_U16("graphics/infinity_dungeon/space_station.png", ".gbapal");
static const u16 sSpaceLavaPal[] = INCGFX_U16("graphics/infinity_dungeon/space_lava.png", ".gbapal");
static const u16 sSpaceIcePal[] = INCGFX_U16("graphics/infinity_dungeon/space_ice.png", ".gbapal");
static const u16 sSpaceSporePal[] = INCGFX_U16("graphics/infinity_dungeon/space_spore.png", ".gbapal");
static const u16 sSpaceRuinPal[] = INCGFX_U16("graphics/infinity_dungeon/space_ruin.png", ".gbapal");
static const u16 sSpaceShadowPal[] = INCGFX_U16("graphics/infinity_dungeon/space_shadow.png", ".gbapal");
static const u16 sSpaceOceanPal[] = INCGFX_U16("graphics/infinity_dungeon/space_ocean.png", ".gbapal");
static const u8 sProjectilesGfx[] = INCGFX_U8("graphics/infinity_dungeon/projectiles.png", ".4bpp");
static const u16 sProjectilesPal0[] = INCGFX_U16("graphics/infinity_dungeon/projectiles_0.pal", ".gbapal");
static const u16 sProjectilesPal1[] = INCGFX_U16("graphics/infinity_dungeon/projectiles_1.pal", ".gbapal");
static const u16 sProjectilesPal2[] = INCGFX_U16("graphics/infinity_dungeon/projectiles_2.pal", ".gbapal");
static const u16 sProjectilesPal3[] = INCGFX_U16("graphics/infinity_dungeon/projectiles_3.pal", ".gbapal");
static const u8 sHpBarsGfx[] = INCGFX_U8("graphics/infinity_dungeon/hp_bars.png", ".4bpp");
static const u8 sDigitsGfx[] = INCGFX_U8("graphics/infinity_dungeon/digits.png", ".4bpp");
static const u8 sBerryGfx[] = INCGFX_U8("graphics/infinity_dungeon/berry.png", ".4bpp");
static const u8 sBallGfx[] = INCGFX_U8("graphics/infinity_dungeon/ball.png", ".4bpp");
static const u8 sMarkerGfx[] = INCGFX_U8("graphics/infinity_dungeon/marker.png", ".4bpp");
static const u8 sCursorGfx[] = INCGFX_U8("graphics/infinity_dungeon/cursor.png", ".4bpp");
static const u8 sExpOrbGfx[] = INCGFX_U8("graphics/infinity_dungeon/exp_orb.png", ".4bpp");
static const u8 sStatusGfx[] = INCGFX_U8("graphics/infinity_dungeon/status.png", ".4bpp");
static const u8 sChestGfx[] = INCGFX_U8("graphics/infinity_dungeon/chest.png", ".4bpp");
static const u8 sCageGfx[] = INCGFX_U8("graphics/infinity_dungeon/cage.png", ".4bpp");
static const u8 sPortalGfx[] = INCGFX_U8("graphics/infinity_dungeon/portal.png", ".4bpp");
static const u16 sUiPal[] = INCGFX_U16("graphics/infinity_dungeon/berry.png", ".gbapal");
// The windows are drawn on top of these pictures, which share one palette
static const u8 sHudTopGfx[] = INCGFX_U8("graphics/infinity_dungeon/hud_top.png", ".4bpp");
static const u8 sHudBottomGfx[] = INCGFX_U8("graphics/infinity_dungeon/hud_bottom.png", ".4bpp");
static const u8 sHudBannerGfx[] = INCGFX_U8("graphics/infinity_dungeon/hud_banner.png", ".4bpp");
static const u8 sHudMenuGfx[] = INCGFX_U8("graphics/infinity_dungeon/hud_menu.png", ".4bpp");
static const u8 sHudPauseGfx[] = INCGFX_U8("graphics/infinity_dungeon/hud_pause.png", ".4bpp");
static const u8 sHudItemGfx[] = INCGFX_U8("graphics/infinity_dungeon/hud_item.png", ".4bpp");
static const u8 sHudOptionsGfx[] = INCGFX_U8("graphics/infinity_dungeon/hud_options.png", ".4bpp");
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

static const u32 *const sThemeTiles[THEME_COUNT] = {sTilesMoon, sTilesAsteroid, sTilesCrystal, sTilesStation,
    sTilesLava, sTilesIce, sTilesSpore, sTilesRuin, sTilesShadow, sTilesOcean};
static const u16 *const sThemePals[THEME_COUNT] = {sTilesMoonPal, sTilesAsteroidPal, sTilesCrystalPal, sTilesStationPal,
    sTilesLavaPal, sTilesIcePal, sTilesSporePal, sTilesRuinPal, sTilesShadowPal, sTilesOceanPal};
static const u16 *const sSpacePals[THEME_COUNT] = {sSpaceMoonPal, sSpaceAsteroidPal, sSpaceCrystalPal, sSpaceStationPal,
    sSpaceLavaPal, sSpaceIcePal, sSpaceSporePal, sSpaceRuinPal, sSpaceShadowPal, sSpaceOceanPal};
// Steps through the caves that visit each one before the first one comes again
static const u8 sCaveSteps[] = {1, 3, 7, 9}; // None shares a divisor with THEME_COUNT
// Most enemies in a cave have one of these types
static const u8 sThemeTypes[THEME_COUNT][3] =
{
    [THEME_MOON]     = {TYPE_NORMAL, TYPE_PSYCHIC, TYPE_FAIRY},
    [THEME_ASTEROID] = {TYPE_ROCK, TYPE_GROUND, TYPE_FIGHTING},
    [THEME_CRYSTAL]  = {TYPE_FAIRY, TYPE_ROCK, TYPE_DRAGON},
    [THEME_STATION]  = {TYPE_STEEL, TYPE_ELECTRIC, TYPE_NORMAL},
    [THEME_LAVA]     = {TYPE_FIRE, TYPE_GROUND, TYPE_DRAGON},
    [THEME_ICE]      = {TYPE_ICE, TYPE_WATER, TYPE_FLYING},
    [THEME_SPORE]    = {TYPE_GRASS, TYPE_BUG, TYPE_POISON},
    [THEME_RUIN]     = {TYPE_GHOST, TYPE_PSYCHIC, TYPE_FIGHTING},
    [THEME_SHADOW]   = {TYPE_DARK, TYPE_GHOST, TYPE_POISON},
    [THEME_OCEAN]    = {TYPE_WATER, TYPE_ELECTRIC, TYPE_DRAGON},
};

enum
{
    LAYOUT_CAVE,
    LAYOUT_ROOMS,
    LAYOUT_CHAMBERS,
    LAYOUT_RING,
    LAYOUT_HALL,
    LAYOUT_MAZE,
    LAYOUT_CANYON,
};

// Shapes of the floors. They are used in turns, so that two floors in a row always differ
static const u8 sThemeLayouts[THEME_COUNT][4] =
{
    [THEME_MOON]     = {LAYOUT_CAVE, LAYOUT_CHAMBERS, LAYOUT_RING, LAYOUT_HALL},
    [THEME_ASTEROID] = {LAYOUT_CAVE, LAYOUT_CANYON, LAYOUT_CHAMBERS, LAYOUT_HALL},
    [THEME_CRYSTAL]  = {LAYOUT_CHAMBERS, LAYOUT_CAVE, LAYOUT_RING, LAYOUT_MAZE},
    [THEME_STATION]  = {LAYOUT_ROOMS, LAYOUT_MAZE, LAYOUT_HALL, LAYOUT_RING},
    [THEME_LAVA]     = {LAYOUT_CANYON, LAYOUT_CAVE, LAYOUT_RING, LAYOUT_CHAMBERS},
    [THEME_ICE]      = {LAYOUT_HALL, LAYOUT_CAVE, LAYOUT_CANYON, LAYOUT_CHAMBERS},
    [THEME_SPORE]    = {LAYOUT_CHAMBERS, LAYOUT_CAVE, LAYOUT_MAZE, LAYOUT_CANYON},
    [THEME_RUIN]     = {LAYOUT_ROOMS, LAYOUT_HALL, LAYOUT_MAZE, LAYOUT_RING},
    [THEME_SHADOW]   = {LAYOUT_MAZE, LAYOUT_CAVE, LAYOUT_ROOMS, LAYOUT_CHAMBERS},
    [THEME_OCEAN]    = {LAYOUT_CAVE, LAYOUT_RING, LAYOUT_CANYON, LAYOUT_CHAMBERS},
};

enum
{
    WEATHER_SHAPE_SPARKLE, // A small cross
    WEATHER_SHAPE_DOT,
    WEATHER_SHAPE_FLAKE,   // 2x2
    WEATHER_SHAPE_DASH,    // Across
    WEATHER_SHAPE_STREAK,  // Falling, a little to the left
    WEATHER_SHAPE_FOG,
};

struct Weather
{
    u8 shape;
    u8 density;   // Particles in 64 cells of 8x8 pixels
    s8 speedX;    // In 1/16 pixels per frame
    s8 speedY;
    u8 sway;      // Pixels to each side
    bool8 twinkle; // The colors take turns
    u16 colors[3];
};

// Each cave has a weather of its own. It is a background, so it costs the game hardly any time.
static const struct Weather sThemeWeathers[THEME_COUNT] =
{
    [THEME_MOON]     = {WEATHER_SHAPE_SPARKLE, 5, -3, 5, 0, TRUE, {RGB(31, 31, 31), RGB(31, 30, 20), RGB(26, 22, 31)}},    // Stardust
    [THEME_ASTEROID] = {WEATHER_SHAPE_DASH, 14, 44, 6, 0, FALSE, {RGB(25, 21, 14), RGB(21, 17, 11), RGB(28, 25, 18)}},    // Dust storm
    [THEME_CRYSTAL]  = {WEATHER_SHAPE_SPARKLE, 6, 0, 2, 3, TRUE, {RGB(20, 31, 31), RGB(31, 22, 30), RGB(31, 31, 31)}},     // Glitter
    [THEME_STATION]  = {WEATHER_SHAPE_STREAK, 4, -4, 56, 0, TRUE, {RGB(31, 31, 14), RGB(16, 30, 31), RGB(31, 31, 31)}},   // Sparks
    [THEME_LAVA]     = {WEATHER_SHAPE_DOT, 9, 3, -12, 3, TRUE, {RGB(31, 20, 4), RGB(31, 29, 10), RGB(31, 10, 4)}},        // Embers
    [THEME_ICE]      = {WEATHER_SHAPE_FLAKE, 10, -3, 10, 4, FALSE, {RGB(31, 31, 31), RGB(24, 28, 31), RGB(28, 30, 31)}}, // Snow
    [THEME_SPORE]    = {WEATHER_SHAPE_FLAKE, 7, 2, -5, 5, TRUE, {RGB(22, 30, 10), RGB(28, 31, 18), RGB(31, 22, 26)}},    // Spores
    [THEME_RUIN]     = {WEATHER_SHAPE_FOG, 0, 6, 1, 0, FALSE, {RGB(26, 26, 28), RGB(23, 23, 27), RGB(26, 26, 28)}},      // Fog
    [THEME_SHADOW]   = {WEATHER_SHAPE_FOG, 0, -5, 2, 0, FALSE, {RGB(8, 3, 12), RGB(12, 5, 16), RGB(8, 3, 12)}},          // Dark mist
    [THEME_OCEAN]    = {WEATHER_SHAPE_STREAK, 12, -10, 64, 0, FALSE, {RGB(22, 26, 31), RGB(28, 30, 31), RGB(18, 22, 30)}}, // Rain
};

static const u16 sThemeSongs[THEME_COUNT] = {MUS_INFINITY_MOON, MUS_INFINITY_METEOR, MUS_INFINITY_CRYSTAL, MUS_INFINITY_STATION,
    MUS_INFINITY_METEOR, MUS_INFINITY_CRYSTAL, MUS_INFINITY_MOON, MUS_INFINITY_STATION, MUS_INFINITY_METEOR, MUS_INFINITY_CRYSTAL};
// Each floor plays the next one of these, starting with the song of the cave
static const u16 sFloorSongs[] = {MUS_INFINITY_METEOR, MUS_INFINITY_NEBULA, MUS_INFINITY_MOON, MUS_INFINITY_COMET,
    MUS_INFINITY_CRYSTAL, MUS_INFINITY_GALAXY, MUS_INFINITY_STATION};

static const u8 sTextWhite[] = {COL_CLEAR, COL_WHITE, COL_SHADOW};
static const u8 sTextYellow[] = {COL_CLEAR, COL_YELLOW, COL_SHADOW};
static const u8 sTextGreen[] = {COL_CLEAR, COL_GREEN, COL_SHADOW};
static const u8 sTextRed[] = {COL_CLEAR, COL_RED, COL_SHADOW};
static const u8 sTextGray[] = {COL_CLEAR, COL_GRAY, COL_SHADOW};

static const u8 sText_Moon[] = _("Mondhöhle");
static const u8 sText_Asteroid[] = _("Meteoritenhöhle");
static const u8 sText_Crystal[] = _("Kristallhöhle");
static const u8 sText_Station[] = _("Raumstation");
static const u8 sText_Lava[] = _("Vulkanhöhle");
static const u8 sText_Ice[] = _("Eishöhle");
static const u8 sText_Spore[] = _("Pilzhöhle");
static const u8 sText_Ruin[] = _("Sternenruine");
static const u8 sText_Shadow[] = _("Schattenhöhle");
static const u8 sText_Ocean[] = _("Tiefseegrotte");
static const u8 *const sThemeNames[THEME_COUNT] = {sText_Moon, sText_Asteroid, sText_Crystal, sText_Station,
    sText_Lava, sText_Ice, sText_Spore, sText_Ruin, sText_Shadow, sText_Ocean};

static const u8 sText_ChooseStarter[] = _("Wähle deinen Starter!");
static const u8 sText_GameName[] = _("Pokémon Infinity Dungeon");
static const u8 sText_SavedLevel[] = _(", Lv");
static const u8 sText_SavedFloor[] = _(", Etage ");
static const u8 sMenu_Continue[] = _("Fortsetzen");
static const u8 sMenu_NormalMode[] = _("Normalmodus");
static const u8 sMenu_NormalModeHelp[] = _("50 Etagen bis zum Endboss");
static const u8 sMenu_EndlessMode[] = _("Endlosmodus");
static const u8 sMenu_EndlessModeHelp[] = _("Immer weiter, mit Fusionen");
static const u8 sMenu_Challenge[] = _("Challenge");
static const u8 sMenu_LockedHelp[] = _("Schaffe zuerst den Normalmodus!");
static const u8 sMenu_ChallengeHelp[] = _("Jeden Tag neu, oder mit eigenen Regeln");
static const u8 sMenu_Stopwatch[] = _("Stoppuhr");
static const u8 sMenu_StopwatchHelp[] = _("Schaffe 20 Etagen auf Zeit"); // STOPWATCH_FLOORS
static const u8 sMenu_Countdown[] = _("Countdown");
static const u8 sMenu_CountdownHelp[] = _("Besiege Gegner, bevor die Zeit abläuft");
static const u8 sMenu_BossRush[] = _("Boss Rush");
static const u8 sMenu_BossRushHelp[] = _("Alle 22 Bosse, nacheinander"); // BOSS_COUNT
static const u8 sText_RushBoss[] = _("Boss ");
static const u8 sText_RushBest[] = _("Rekord: Boss ");
static const u8 sText_RushPrepare[] = _("Bereite dich auf die Bosse vor!");
static const u8 sText_RushLeft[] = _("KP voll. Bosse übrig: ");
static const u8 sText_RushDefeated[] = _("Besiegt bei Boss ");
static const u8 sText_RushVictory1[] = _("Du hast alle 22 Bosse"); // BOSS_COUNT
static const u8 sText_RushVictory2[] = _("hintereinander besiegt!");
static const u8 sText_BestShort[] = _(". Rekord: ");
static const u8 sText_BestTime[] = _("Rekord: ");
static const u8 sText_ClockFloor[] = _("E");
static const u8 sText_ClockBoss[] = _("B");
static const u8 sText_ClockStopped[] = _("KP voll. Die Uhr steht hier still.");
static const u8 sText_TimeBonus[] = _("Zeit +");
static const u8 sText_TimeBonusMarker[] = _(" s. Folge dem Stern!");
static const u8 sText_TimeUp[] = _("Zeit um auf Etage ");
static const u8 sText_StopwatchVictory[] = _("Du hast alle 20 Etagen geschafft!"); // STOPWATCH_FLOORS
static const u8 sText_YourTime[] = _("Deine Zeit: ");
static const u8 sText_NewRecord[] = _("Neuer Rekord! ");
static const u8 sMenu_Upgrades[] = _("Sternenshop");
static const u8 sMenu_UpgradesHelp[] = _("Dauerhafte Verbesserungen für Sternenstaub");
static const u8 sMenu_Dex[] = _("Pokédex");
static const u8 sMenu_DexHelp[] = _("Alle Pokémon, die du besiegt oder gespielt hast");
static const u8 sMenu_Achievements[] = _("Erfolge");
static const u8 sMenu_AchievementsHelp[] = _("Besondere Ziele, die Sternenstaub bringen");
static const u8 sText_Plus[] = _("+");
static const u8 sText_AchievementReward[] = _(" Sternenstaub");
static const u8 sText_Achievement[] = _("Erfolg: ");
static const u8 sText_Done[] = _("geschafft");
static const u8 sText_DexNumber[] = _("Nr. ");
static const u8 sText_Unknown[] = _("???");
static const u8 sText_DexUnknown[] = _("Noch nicht entdeckt");
static const u8 sText_DexSeen[] = _("Besiegt. Hol es in dein Team, um es zu spielen.");
static const u8 sText_DexOwned[] = _("Du kannst es als Starter nehmen.");
static const u8 sText_DexUnlocked[] = _("Freigeschaltet, kommt auch bei der Starterwahl.");
static const u8 sText_DexShiny[] = _("Als Starter wählbar. Shiny-Stufe ");
static const u8 sText_DexNoAttacks[] = _("Es kennt keine Attacke für den Dungeon.");
static const u8 sText_DexPlay[] = _("Spielen");
static const u8 sText_DexPrice[] = _("Kaufen: ");
static const u8 sText_DexPriceEnd[] = _(" Staub");
static const u8 sText_DexConfirm[] = _("Sicher? Noch mal A");
static const u8 sText_DexRegion[] = _("L/R: Region");
static const u8 sAchievement_Rescue[] = _("Retter");
static const u8 sAchievement_RescueHelp[] = _("Befreie ein Pokémon aus seinem Käfig.");
static const u8 sAchievement_Boss[] = _("Bossbezwinger");
static const u8 sAchievement_BossHelp[] = _("Besiege einen Boss.");
static const u8 sAchievement_Floor25[] = _("Höhlenforscher");
static const u8 sAchievement_Floor25Help[] = _("Erreiche Etage 25.");
static const u8 sAchievement_Floor50[] = _("Sternenreisender");
static const u8 sAchievement_Floor50Help[] = _("Erreiche Etage 50.");
static const u8 sAchievement_Floor100[] = _("Unendlich");
static const u8 sAchievement_Floor100Help[] = _("Erreiche Etage 100.");
static const u8 sAchievement_Alone25[] = _("Einzelgänger");
static const u8 sAchievement_Alone25Help[] = _("Erreiche Etage 25 ohne jeden Helfer.");
static const u8 sAchievement_Alone50[] = _("Einsamer Stern");
static const u8 sAchievement_Alone50Help[] = _("Erreiche Etage 50 ohne jeden Helfer.");
static const u8 sAchievement_Hard20[] = _("Harter Brocken");
static const u8 sAchievement_Hard20Help[] = _("Erreiche Etage 20 auf Schwer.");
static const u8 sAchievement_Unhurt[] = _("Unberührt");
static const u8 sAchievement_UnhurtHelp[] = _("Schaffe eine Etage ohne einen Treffer.");
static const u8 sAchievement_UnhurtBoss[] = _("Ausweichmeister");
static const u8 sAchievement_UnhurtBossHelp[] = _("Schaffe eine Boss-Etage ohne einen Treffer.");
static const u8 sAchievement_Mega[] = _("Mega-Jäger");
static const u8 sAchievement_MegaHelp[] = _("Besiege ein Mega-Pokémon.");
static const u8 sAchievement_Legendary[] = _("Legende");
static const u8 sAchievement_LegendaryHelp[] = _("Besiege ein legendäres Pokémon.");
static const u8 sAchievement_Shiny[] = _("Glücksstern");
static const u8 sAchievement_ShinyHelp[] = _("Fange ein schillerndes Pokémon.");
static const u8 sAchievement_Level50[] = _("Ganz groß");
static const u8 sAchievement_Level50Help[] = _("Erreiche Level 50.");
static const u8 sAchievement_Defeated1000[] = _("Unermüdlich");
static const u8 sAchievement_Defeated1000Help[] = _("Besiege insgesamt 1000 Gegner.");
static const u8 sAchievement_Dex100[] = _("Sammler");
static const u8 sAchievement_Dex100Help[] = _("Trage 100 Pokémon in den Pokédex ein.");
static const u8 sAchievement_Dex500[] = _("Professor");
static const u8 sAchievement_Dex500Help[] = _("Trage 500 Pokémon in den Pokédex ein.");
static const u8 sAchievement_NormalMode[] = _("Champion");
static const u8 sAchievement_NormalModeHelp[] = _("Schaffe den Normalmodus.");
static const u8 sAchievement_Fusion[] = _("Eins aus zwei");
static const u8 sAchievement_FusionHelp[] = _("Verschmilz zwei Pokémon im Endlosmodus.");
static const u8 sAchievement_Daily[] = _("Tagessieger");
static const u8 sAchievement_DailyHelp[] = _("Schaffe eine Tages-Challenge.");
static const u8 sAchievement_Daily7[] = _("Stammgast");
static const u8 sAchievement_Daily7Help[] = _("Schaffe 7 Tages-Challenges.");
static const u8 sAchievement_MegaPlayer[] = _("Mega-Kraft");
static const u8 sAchievement_MegaPlayerHelp[] = _("Lass dein Pokémon mega-entwickeln.");
static const u8 sAchievement_Tera[] = _("Kristallglanz");
static const u8 sAchievement_TeraHelp[] = _("Terakristallisiere dein Pokémon.");
static const u8 sAchievement_TrapBoss[] = _("Kalt erwischt");
static const u8 sAchievement_TrapBossHelp[] = _("Besiege den Boss aus einer Falle.");
static const u8 sRole_Attacker[] = _("Angreifer: trifft härter");
static const u8 sRole_Healer[] = _("Heiler: füllt deine KP auf");
static const u8 sRole_Slower[] = _("Bremser: hält Gegner auf");
static const u8 sRole_Guard[] = _("Beschützer: fängt Schüsse ab");
static const u8 sText_Nobody[] = _("Niemand");
static const u8 sText_NobodyHelp[] = _("Du gehst allein weiter.");
static const u8 sText_AloneAhead[] = _("Allein geht es weiter!");
static const u8 sText_AloneHelp[] = _("Bis zum nächsten Rastplatz");
static const u8 sBossAttack_Ring[] = _("Sternenring");
static const u8 sBossAttack_Spiral[] = _("Spiralregen");
static const u8 sBossAttack_Teleport[] = _("Teleport");
static const u8 sBossAttack_Charge[] = _("Sturmangriff");
static const u8 sBossAttack_Flight[] = _("Überflug");
static const u8 sBossAttack_BlackHole[] = _("Schwarzes Loch");
static const u8 sBossAttack_Call[] = _("Hilferuf");
static const u8 sBossAttack_Heal[] = _("Mondlicht");
static const u8 sBossAttack_Time[] = _("Zeitlupe");
static const u8 sBossAttack_Shockwave[] = _("Schockwelle");
static const u8 sBossAttack_Meteors[] = _("Meteorhagel");
static const u8 sBossAttack_DoubleTeam[] = _("Doppelteam");
static const u8 sText_SecondPhase[] = _("Zweite Phase: ein neuer Angriff!");
static const u8 sText_Stardust[] = _("Sternenstaub ");
static const u8 sText_StardustShort[] = _("Staub ");
static const u8 sText_PressAToGoOn[] = _("   A: Weiter");
static const u8 sText_Buy[] = _("Kaufen");
static const u8 sText_Full[] = _("voll");
static const u8 sText_BuyHelp[] = _("A: Kaufen  B: Zurück");
static const u8 sText_ShopName[] = _("Kecleons Laden");
static const u8 sText_ShopPrompt[] = _("A: Sternenstaub ausgeben");
static const u8 sText_AttackB[] = _("Neue Attacke B");
static const u8 sText_AttackBHelp[] = _("Wähle sie neu aus");
static const u8 sUpgrade_Hp[] = _("Ausdauer");
static const u8 sUpgrade_HpHelp[] = _("Maximale KP +5% je Stufe");
static const u8 sUpgrade_Attack[] = _("Kraft");
static const u8 sUpgrade_AttackHelp[] = _("Schaden +5% je Stufe, auch für Helfer");
static const u8 sUpgrade_Defense[] = _("Schutz");
static const u8 sUpgrade_DefenseHelp[] = _("Verteidigung +5% je Stufe");
static const u8 sUpgrade_Exp[] = _("Lerneifer");
static const u8 sUpgrade_ExpHelp[] = _("Erfahrung +10% je Stufe");
static const u8 sUpgrade_Stardust[] = _("Sammler");
static const u8 sUpgrade_StardustHelp[] = _("Sternenstaub +20% je Stufe");
static const u8 sUpgrade_Level[] = _("Startlevel");
static const u8 sUpgrade_LevelHelp[] = _("Starter beginnen ein Level höher je Stufe");
static const u8 sUpgrade_Helper[] = _("Zweiter Helfer");
static const u8 sUpgrade_HelperHelp[] = _("Am Rastplatz kommen zwei Helfer mit");
static const u8 sMenu_Records[] = _("Rekorde");
static const u8 sMenu_RecordsHelp[] = _("Deine besten Etagen und Zeiten in allen Modi");
static const u8 sText_RecordMode[] = _("Modus");
static const u8 sText_RecordFloor[] = _("Rekord");
static const u8 sText_RecordTime[] = _("Zeit");
static const u8 sText_RecordDaily[] = _("Tages-Challenge");
static const u8 sText_RecordWon[] = _("geschafft");
static const u8 sText_RecordTimesHelp[] = _("Zeit bis zum Ziel oder bis zur besten Etage");
static const u8 sText_RecordPageTypes[] = _("L/R: Typen");
static const u8 sText_RecordPageModes[] = _("L/R: Modi");
static const u8 sText_VictoryTime[] = _(", Zeit ");
static const u8 sText_AllTypes[] = _("Alle Typen");
static const u8 sText_NoRecord[] = _("-");
static const u8 sText_ChangeDifficulty[] = _("Schwierigkeit");
static const u8 sText_RecordsHelp[] = _("Endlosmodus: Etage je Typ und Region");
static const u8 sText_ArrowUp[] = _("{UP_ARROW}");
static const u8 sText_ArrowDown[] = _("{DOWN_ARROW}");
static const u8 sMenu_Options[] = _("Optionen");
static const u8 sMenu_OptionsHelp[] = _("Schwierigkeit, Ton und Anzeige");
static const u8 sText_Select[] = _("Auswählen");
static const u8 sText_TitleScreen[] = _("Titel");
static const u8 sText_No[] = _("Aus");
static const u8 sText_Yes[] = _("An");
static const u8 sText_Easy[] = _("Leicht");
static const u8 sText_Medium[] = _("Mittel");
static const u8 sText_Normal[] = _("Normal");
static const u8 sText_Hard[] = _("Schwer");
static const u8 sText_Quiet[] = _("Leise");
static const u8 sText_Loud[] = _("Laut");
static const u8 sText_Mono[] = _("Mono");
static const u8 sText_Stereo[] = _("Stereo");
static const u8 sOption_Difficulty[] = _("Schwierigkeit");
static const u8 sOption_DifficultyHelp[] = _("Stärke der Gegner, mit eigenem Rekord je Stufe");
static const u8 sOption_AutoB[] = _("B automatisch");
static const u8 sOption_AutoBHelp[] = _("Aus: Du löst Attacke B immer selbst aus.");
static const u8 sOption_Damage[] = _("Schadenszahlen");
static const u8 sOption_DamageHelp[] = _("Zeigt den Schaden bei jedem Treffer.");
static const u8 sOption_Shake[] = _("Bildwackeln");
static const u8 sOption_ShakeHelp[] = _("Das Bild wackelt bei starken Attacken.");
static const u8 sOption_Music[] = _("Musik");
static const u8 sOption_MusicHelp[] = _("Lautstärke der Musik");
static const u8 sOption_Effects[] = _("Soundeffekte");
static const u8 sOption_EffectsHelp[] = _("Töne von Attacken, Menüs und Pokémon");
static const u8 sOption_Speakers[] = _("Ton");
static const u8 sOption_SpeakersHelp[] = _("Stereo klingt mit Kopfhörern besser.");
static const u8 sOption_Map[] = _("Minikarte");
static const u8 sOption_MapHelp[] = _("SELECT schaltet sie auch im Dungeon um.");
static const u8 sOption_Delete[] = _("Rekorde löschen");
static const u8 sOption_DeleteHelp[] = _("Löscht die Rekorde aller Stufen und Challenges.");
static const u8 sOption_Reset[] = _("Alles zurücksetzen");
static const u8 sOption_ResetHelp[] = _("Löscht Spielstand, Shinys, Pokédex und Staub.");
static const u8 sText_ReallyDelete[] = _("Sicher? Noch mal A");
static const u8 sText_Deleted[] = _("Gelöscht!");
static const u8 sText_Change[] = _("Ändern");
static const u8 sText_ChooseRules[] = _("Wähle deine Regeln!");
static const u8 sText_Challenge[] = _("Challenge: ");
static const u8 sText_Comma[] = _(", ");
static const u8 sText_RuleType[] = _("Typ");
static const u8 sText_RuleRegion[] = _("Region");
static const u8 sText_Any[] = _("Alle");
static const u8 sText_ArrowLeft[] = _("{LEFT_ARROW}");
static const u8 sText_ArrowRight[] = _("{RIGHT_ARROW}");
static const u8 sText_PossibleStarters[] = _("Starter zur Auswahl: ");
static const u8 sText_NoStarters[] = _("Dafür gibt es keine passenden Pokémon.");
static const u8 sText_RuleHelp[] = _("Gilt nur für deinen Starter.");
static const u8 sText_ToDaily[] = _("SELECT: Tages-Challenge");
static const u8 sText_ToRules[] = _("SELECT: Eigene Regeln");
static const u8 sText_Daily[] = _("Tages-Challenge ");
static const u8 sText_DailyNumber[] = _("Nr. ");
static const u8 sText_Dot[] = _(".");
static const u8 sText_DailyYear[] = _(".20");
static const u8 sText_DailyStarters[] = _("Starter: ");
static const u8 sText_DailyDifficulty[] = _("Schwierigkeit: ");
static const u8 sText_DailyGoal[] = _("Ziel: Etage ");
static const u8 sText_DailyReward[] = _(", Belohnung: ");
static const u8 sText_DailyStardust[] = _(" Staub");
static const u8 sText_DailyDone[] = _("Heute geschafft!");
static const u8 sText_DailyBest[] = _("Heute: Etage ");
static const u8 sText_DailyOpen[] = _("Heute noch offen");
static const u8 sText_DailyContinue[] = _("Fortsetzen");
static const u8 sText_DailyNew[] = _("START: Neu beginnen");
static const u8 sText_DailyVictory1[] = _("Du hast das Ziel von heute erreicht.");
static const u8 sText_DailyVictory2[] = _("Morgen gibt es eine neue Challenge!");
static const u8 sText_DailyVictory2NoClock[] = _("Die nächste Challenge wartet schon!");
static const u8 sText_DailyNoReward[] = _("Die Belohnung von heute hast du schon.");
static const u8 sCondition_Alone[] = _("Einzelkämpfer");
static const u8 sCondition_AloneHelp[] = _("Kein Pokémon hilft dir.");
static const u8 sCondition_Lucky[] = _("Glückstag");
static const u8 sCondition_LuckyHelp[] = _("Du hast Glück 3: Shinys, Beeren und mehr.");
static const u8 sCondition_Hordes[] = _("Hordenalarm");
static const u8 sCondition_HordesHelp[] = _("Auf jeder Etage lauern Horden.");
static const u8 sCondition_Fragile[] = _("Zerbrechlich");
static const u8 sCondition_FragileHelp[] = _("Du hast nur halb so viele KP.");
static const u8 sCondition_Fast[] = _("Turbogegner");
static const u8 sCondition_FastHelp[] = _("Gegner laufen um 30 % schneller.");
static const u8 sCondition_NoHealing[] = _("Durststrecke");
static const u8 sCondition_NoHealingHelp[] = _("Keine Beeren, und das Portal heilt nicht.");
static const u8 sCondition_RapidFire[] = _("Dauerfeuer");
static const u8 sCondition_RapidFireHelp[] = _("Gegner schießen doppelt so oft.");
static const u8 sCondition_Glass[] = _("Glaskanone");
static const u8 sCondition_GlassHelp[] = _("Jeder Treffer macht doppelten Schaden.");
static const u8 sText_Continue[] = _("Weiter");
static const u8 sText_Back[] = _("Zurück");
static const u8 sRegion_Kanto[] = _("Kanto");
static const u8 sRegion_Johto[] = _("Johto");
static const u8 sRegion_Hoenn[] = _("Hoenn");
static const u8 sRegion_Sinnoh[] = _("Sinnoh");
static const u8 sRegion_Einall[] = _("Einall");
static const u8 sRegion_Kalos[] = _("Kalos");
static const u8 sRegion_Alola[] = _("Alola");
static const u8 sRegion_Galar[] = _("Galar");
static const u8 sRegion_Hisui[] = _("Hisui");
static const u8 sRegion_Paldea[] = _("Paldea");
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
static const u8 sText_BossIntro[] = _("BOSS");
static const u8 sText_FinalBossIntro[] = _("ENDBOSS");
static const u8 sText_LevelUp[] = _("Levelaufstieg!");
static const u8 sText_NewAttackA[] = _("Neue Attacke: A");
static const u8 sText_NewAttack[] = _("Neue Attacke: B");
static const u8 sText_Evolved[] = _("Entwicklung!");
static const u8 sText_PauseHelp[] = _("START: Weiter   SELECT: Aufgeben");
static const u8 sText_Defeated[] = _("Besiegt auf Etage ");
static const u8 sText_FromLevelShort[] = _("Ab Lv10"); // SPECIAL_B_LEVEL
static const u8 sText_ShinyTier[] = _("Stufe ");
static const u8 sText_Luck[] = _(", Glück +");
static const u8 sText_Shinies[] = _("Shinys: ");
static const u8 sText_FromLevel[] = _("Ab Lv10 frei wählbar");
static const u8 sText_ChooseAttack[] = _("Wähle deine Attacke für B!");
static const u8 sText_ChooseBack[] = _("B: Zurück");
static const u8 sText_Cursor[] = _("▶");
static const u8 sText_Current[] = _("bisher");
static const u8 sPattern_Ring[] = _("Schüsse in alle Richtungen");
static const u8 sPattern_Fan[] = _("Breiter Fächer auf den Gegner");
static const u8 sPattern_Beam[] = _("Langer Strahl, der alles durchdringt");
static const u8 sPattern_Spiral[] = _("Wirbel, der sich um dich dreht");
static const u8 sPattern_All[] = _("Trifft jeden Gegner im Bild");
static const u8 sPattern_Heal[] = _("Heilt dich und Helfer um 1/3");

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
static const u8 sText_Shiny[] = _("Es schillert! Besiege und fang es!");
static const u8 sText_Mega[] = _("Ein Mega-Pokémon!");
static const u8 sText_MegaPrefix[] = _("MEGA-");
static const u8 sText_Totem[] = _("Ein Totem-Pokémon mit Helfern!");
static const u8 sText_TotemPrefix[] = _("TOTEM-");
static const u8 sText_Fusion[] = _("Eine Fusion aus zwei Pokémon!");
static const u8 sText_FusionPrefix[] = _("FUSION-");
static const u8 sText_Legendary[] = _("Ein legendäres Pokémon!");
static const u8 sText_BossFight[] = _("Der Boss ruft seine Helfer!");
static const u8 sText_Space[] = _("Weltraum");
static const u8 sText_CaveCleared[] = _("Höhle geschafft!");
static const u8 sText_NextGoal[] = _("Nächstes Ziel: ");
static const u8 sText_RestArea[] = _("Rastplatz");
static const u8 sText_RestAreaHelp[] = _("Gespeichert! Alle KP aufgefüllt.");
static const u8 sText_NextCheckpoint[] = _("KP voll. Speicherpunkt nach Etage ");
static const u8 sText_ChooseHelper[] = _("Wer hilft dir bis zum nächsten Rastplatz?");
static const u8 sText_Joined[] = _("Hilft dir bis zum nächsten Rastplatz.");
static const u8 sText_Rescued[] = _("Gerettet! Wartet am Rastplatz.");
static const u8 sText_Rare[] = _("Ein seltenes Pokémon!");
static const u8 sText_RareHelp[] = _("Lauf ihm nach und fang es!");
static const u8 sText_Shiny2[] = _("Seltenes Shiny! Besiege und fang es!");
static const u8 sText_Shiny3[] = _("Episches Shiny! Besiege und fang es!");
static const u8 sText_ShinyWeak[] = _("Es ist geschwächt! Fang es ein!");
static const u8 sText_ShinyCaught[] = _("Gefangen! Nimm es als Starter!");
static const u8 sText_Caught[] = _("Gefangen! Hilft bis zum Rastplatz.");
static const u8 sText_Revived[] = _("Der Beleber rettet dich!");

static const u8 sItem_MegaRing[] = _("Mega-Ring");
static const u8 sItem_MegaStone[] = _("Megastein");
static const u8 sItem_TeraOrb[] = _("Terakristall-Orb");
static const u8 sItem_TeraShard[] = _("Tera-Stück ");
static const u8 sText_StoneFits[] = _("Passt zu ");
static const u8 sText_GotRing[] = _("Für die Mega-Entwicklung");
static const u8 sText_GotOrb[] = _("Für die Terakristallisierung");
static const u8 sText_MegaEvolved[] = _("Mega-Entwicklung!");
static const u8 sText_Terastallized[] = _("Terakristallisierung!");
static const u8 sText_TypeOnly[] = _("Dein Typ ist jetzt ");
static const u8 sText_CanMega[] = _("Mega möglich");
static const u8 sText_FinalForm[] = _("SEL: ");
static const u8 sText_DexBranch[] = _("Als Starter wählbar.");
static const u8 sText_PauseMega[] = _("Mega: ");
static const u8 sText_PauseTera[] = _("Tera: ");
static const u8 sText_NothingFound[] = _("Noch nichts gefunden");
static const u8 sText_RingMissing[] = _("Ring fehlt noch");
static const u8 sText_StoneMissing[] = _("Stein fehlt noch");
static const u8 sText_OrbMissing[] = _("Orb fehlt noch");
static const u8 sText_ShardMissing[] = _("Stück fehlt noch");
static const u8 sText_EvolveFirst[] = _("Erst ganz entwickeln");
static const u8 sText_AtLevel[] = _("Ab Lv");
static const u8 sText_ActiveNow[] = _("Aktiv");
static const u8 sText_TeraOff[] = _("Aus, R: An");
static const u8 sText_PauseHelpR[] = _("START: Weiter   SELECT: Aufgeben   R: Tera an/aus");
static const u8 sText_PauseHelpTeraR[] = _("START Weiter  SELECT Aufgeben  {LEFT_ARROW}{RIGHT_ARROW} Typ  R An/Aus");
static const u8 sText_Trap[] = _("Eine Falle!");
static const u8 sTrap_Horde[] = _("Eine Horde umzingelt dich!");
static const u8 sTrap_Rage[] = _("Alle Gegner werden stärker!");
static const u8 sTrap_Evolution[] = _("Die Gegner entwickeln sich!");
static const u8 sTrap_Mimic[] = _("Die Truhe ist ein Gierspenst!");
static const u8 sTrap_Stars[] = _("Sternenregen, weich aus!");
static const u8 sTrap_Boss[] = _("Überraschungsboss: ");
static const u8 sTrap_Shock[] = _("Elektrofalle! Paralyse, Tempo -20%");
static const u8 sTrap_Fire[] = _("Brandfalle! Verbrannt, Angriff -20%");
static const u8 sTrap_Ice[] = _("Eisfalle! Tempo -50%");
static const u8 sTrap_Poison[] = _("Giftfalle! Gift kostet 5% KP");
static const u8 sItem_Splicer[] = _("DNA-Keil");
static const u8 sItem_SplicerHelp[] = _("Für eine Fusion");
static const u8 sText_GotSplicer[] = _("Für eine Fusion am Rastplatz");
static const u8 sText_FusionHint[] = _("Wer hilft dir?   SELECT: Fusion, DNA-Keile: ");
static const u8 sText_FusionTitle[] = _("Mit einem DNA-Keil verschmelzen?");
static const u8 sText_FusionPlus[] = _(" + ");
static const u8 sText_FusionStats[] = _("Grundwerte: ");
static const u8 sText_FusionTo[] = _(" wird zu ");
static const u8 sText_FusionHelp[] = _("A: Verschmelzen  B: Zurück  {LEFT_ARROW}{RIGHT_ARROW}: Tauschen");
static const u8 sText_Fused[] = _("Die Fusion ist gelungen!");
static const u8 sText_FusionHintSplit[] = _("SELECT: Fusion  R: Trennen  Keile: ");
static const u8 sText_ChooseHelperSplit[] = _("Wer hilft dir?   R: Fusion trennen");
static const u8 sText_SplitTitle[] = _("Die Fusion trennen?");
static const u8 sText_SplitKeep[] = _("Du behältst: ");
static const u8 sText_SplitWaits[] = _(" wartet am Rastplatz.");
static const u8 sText_SplitHelp[] = _("A: Trennen  B: Zurück  {LEFT_ARROW}{RIGHT_ARROW}: Wen behalten");
static const u8 sText_Of[] = _(" von ");
static const u8 sText_PauseLuck[] = _("Glück ");
static const u8 sText_PauseDna[] = _("  DNA ");
static const u8 sText_PauseHelpTera[] = _("START Weiter  SELECT Aufgeben  {LEFT_ARROW}{RIGHT_ARROW} Tera");
static const u8 sText_PauseHp[] = _("KP");
static const u8 sText_PauseAttack[] = _("Angriff");
static const u8 sText_PauseDefense[] = _("Vert.");
static const u8 sText_PauseSpAttack[] = _("Sp.-Ang.");
static const u8 sText_PauseSpDefense[] = _("Sp.-Vert.");
static const u8 sText_PauseSpeed[] = _("Init.");
static const u8 sText_PauseExp[] = _("EP");
static const u8 sText_PauseMax[] = _("Max.");
static const u8 sText_PauseA[] = _("A");
static const u8 sText_PauseB[] = _("B");
static const u8 sText_PauseNoMega[] = _("Mega: keine Form");
static const u8 sText_PauseShards[] = _(" Stücke");
static const u8 sText_PauseEnemies[] = _("Gegner +");
static const u8 sPinch_Blaze[] = _("Großbrand");
static const u8 sPinch_Torrent[] = _("Sturzbach");
static const u8 sPinch_Overgrow[] = _("Notdünger");
static const u8 sPinch_Swarm[] = _("Hexaplaga");
static const u8 sPinch_Other[] = _("Kampfgeist");
static const u8 sText_PinchBonus[] = _("-Attacken +30%");
static const u8 sText_Percent[] = _("%");
static const u8 sText_PauseBoostAttack[] = _("Ang+");
static const u8 sText_PauseBoostDefense[] = _(" Vert+");
static const u8 sText_PauseBoostSpeed[] = _(" Init+");
static const u8 sText_PauseBoostHp[] = _(" KP+");
static const u8 sText_PauseBoostRevive[] = _(" Beleber ");
static const u8 sText_StoneFitsHelper[] = _("Für deinen Helfer ");
static const u8 sText_ShardChoice[] = _("In der Pause mit {LEFT_ARROW}{RIGHT_ARROW} wählen");
static const u8 sText_HelperMegaEvolved[] = _("Dein Helfer entwickelt sich!");
static const u8 sText_MegaOver[] = _("Mega-Entwicklung vorbei!");
static const u8 sText_MegaOverHelp[] = _(": Megastein verbraucht");
static const u8 sText_FloorsLeft[] = _(", noch ");
static const u8 sText_HelperFainted[] = _("ist besiegt und kehrt nicht zurück.");
static const u8 sText_RarePortal[] = _("Ein seltenes Portal!");
static const u8 sText_RarePortalHelp[] = _("Es bringt dich ");
static const u8 sText_RarePortalHelpEnd[] = _(" Etagen weiter.");
static const u8 sText_Victory[] = _("Geschafft!");
static const u8 sText_VictoryLine1[] = _("Du hast alle 50 Etagen gemeistert"); // NORMAL_MODE_FLOORS
static const u8 sText_VictoryLine2[] = _("und den Endboss besiegt!");
static const u8 sText_VictoryLevel[] = _("Level ");
static const u8 sText_VictoryDefeated[] = _(", besiegte Gegner: ");
static const u8 sText_VictoryReward[] = _("Belohnung: ");
static const u8 sText_VictoryUnlocked[] = _(", Endlosmodus jetzt offen!");
static const u8 sText_VictoryCount[] = _("Siege: ");
static const u8 sText_MainMenu[] = _("Hauptmenü");

static const u8 sItem_Potion[] = _("Top-Trank");
static const u8 sItem_PotionHelp[] = _("Alle KP voll, auch bei Helfern");
static const u8 sItem_Candy[] = _("Sonderbonbon");
static const u8 sItem_CandyHelp[] = _("Ein Level mehr");
static const u8 sItem_Attack[] = _("Protein");
static const u8 sItem_AttackHelp[] = _("Angriff +10%, auch Helfer");
static const u8 sItem_Defense[] = _("Eisen");
static const u8 sItem_DefenseHelp[] = _("Verteidigung +10%, auch Helfer");
static const u8 sItem_Speed[] = _("Carbon");
static const u8 sItem_SpeedHelp[] = _("Tempo +5%, auch Helfer");
static const u8 sItem_Hp[] = _("KP-Plus");
static const u8 sItem_HpHelp[] = _("Max. KP +10%, auch Helfer");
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
static const u8 sType_Fairy[] = _("Fee");

static const struct TypeKit sKits[] =
{
    {sType_Normal,   TYPE_NORMAL, SE_M_SWIFT},
    {sType_Fire,     TYPE_FIRE, SE_M_FLAMETHROWER},
    {sType_Water,    TYPE_WATER, SE_M_BUBBLE_BEAM},
    {sType_Grass,    TYPE_GRASS, SE_M_RAZOR_WIND},
    {sType_Electric, TYPE_ELECTRIC, SE_M_THUNDERBOLT2},
    {sType_Ice,      TYPE_ICE, SE_M_ICY_WIND},
    {sType_Fighting, TYPE_FIGHTING, SE_M_COMET_PUNCH},
    {sType_Poison,   TYPE_POISON, SE_M_BUBBLE},
    {sType_Ground,   TYPE_GROUND, SE_M_SAND_ATTACK},
    {sType_Flying,   TYPE_FLYING, SE_M_GUST},
    {sType_Psychic,  TYPE_PSYCHIC, SE_M_PSYBEAM},
    {sType_Bug,      TYPE_BUG, SE_M_STRING_SHOT},
    {sType_Rock,     TYPE_ROCK, SE_M_ROCK_THROW},
    {sType_Ghost,    TYPE_GHOST, SE_M_CONFUSE_RAY},
    {sType_Dragon,   TYPE_DRAGON, SE_M_DRAGON_RAGE},
    {sType_Dark,     TYPE_DARK, SE_M_BITE},
    {sType_Steel,    TYPE_STEEL, SE_M_HARDEN},
    {sType_Fairy,    TYPE_FAIRY, SE_M_MOONLIGHT},
};

static const u8 *const sNoYes[] = {sText_No, sText_Yes};
static const u8 *const sYesNo[] = {sText_Yes, sText_No};
static const u8 *const sDifficulties[DIFFICULTY_COUNT] = {sText_Easy, sText_Normal, sText_Hard};
static const u8 *const sMusicLevels[MUSIC_LEVEL_COUNT] = {sText_No, sText_Quiet, sText_Medium, sText_Loud};
static const u8 *const sSpeakers[] = {sText_Mono, sText_Stereo};

static const struct Option sOptions[OPTION_COUNT] =
{
    [OPTION_DIFFICULTY] = {sOption_Difficulty, sOption_DifficultyHelp, sDifficulties, DIFFICULTY_COUNT, DIFFICULTY_NORMAL},
    [OPTION_AUTO_B] =     {sOption_AutoB,      sOption_AutoBHelp,      sNoYes, 2, TRUE},
    [OPTION_DAMAGE] =     {sOption_Damage,     sOption_DamageHelp,     sNoYes, 2, TRUE},
    [OPTION_SHAKE] =      {sOption_Shake,      sOption_ShakeHelp,      sNoYes, 2, TRUE},
    [OPTION_MUSIC] =      {sOption_Music,      sOption_MusicHelp,      sMusicLevels, MUSIC_LEVEL_COUNT, MUSIC_LOUD},
    [OPTION_EFFECTS] =    {sOption_Effects,    sOption_EffectsHelp,    sNoYes, 2, TRUE},
    [OPTION_SPEAKERS] =   {sOption_Speakers,   sOption_SpeakersHelp,   sSpeakers, 2, 0},
    [OPTION_MAP] =        {sOption_Map,        sOption_MapHelp,        sYesNo, 2, MAP_ON},
    [OPTION_DELETE] =     {sOption_Delete,     sOption_DeleteHelp,     NULL, 0, 0},
    [OPTION_RESET] =      {sOption_Reset,      sOption_ResetHelp,      NULL, 0, 0},
};

// In tenths of the values on the normal difficulty
// Of a terastallized Pokémon, in the order of sKits
static const u16 sTeraColors[] = {
    RGB(20, 20, 19), RGB(29, 12, 4), RGB(6, 14, 30), RGB(8, 23, 7), RGB(29, 24, 4), RGB(10, 25, 28),
    RGB(24, 7, 6), RGB(20, 8, 24), RGB(24, 17, 7), RGB(16, 19, 30), RGB(30, 9, 18), RGB(18, 23, 4),
    RGB(22, 18, 10), RGB(13, 9, 22), RGB(11, 7, 31), RGB(10, 8, 11), RGB(17, 20, 24), RGB(31, 17, 26),
};

// In percent. The trap with the boss is told with its name
static const u8 sTrapChances[DIFFICULTY_COUNT] = {8, 12, 16};

static const u8 *const sTrapTexts[TRAP_COUNT] =
{
    [TRAP_HORDE] = sTrap_Horde,
    [TRAP_RAGE] = sTrap_Rage,
    [TRAP_EVOLUTION] = sTrap_Evolution,
    [TRAP_MIMIC] = sTrap_Mimic,
    [TRAP_STARS] = sTrap_Stars,
    [TRAP_SHOCK] = sTrap_Shock,
    [TRAP_FIRE] = sTrap_Fire,
    [TRAP_ICE] = sTrap_Ice,
    [TRAP_POISON] = sTrap_Poison,
};

// The daily challenges. The difficulty is another one each day
static const u8 sDailyGoals[DIFFICULTY_COUNT] = {20, 30, 40}; // Multiples of BOSS_INTERVAL, to end with a boss
static const u16 sDailyStardust[DIFFICULTY_COUNT] = {150, 300, 600};

static const struct {
    const u8 *name;
    const u8 *help;
} sConditions[CONDITION_COUNT] =
{
    [CONDITION_ALONE] =      {sCondition_Alone,     sCondition_AloneHelp},
    [CONDITION_LUCKY] =      {sCondition_Lucky,     sCondition_LuckyHelp},
    [CONDITION_HORDES] =     {sCondition_Hordes,    sCondition_HordesHelp},
    [CONDITION_FRAGILE] =    {sCondition_Fragile,   sCondition_FragileHelp},
    [CONDITION_FAST] =       {sCondition_Fast,      sCondition_FastHelp},
    [CONDITION_NO_HEALING] = {sCondition_NoHealing, sCondition_NoHealingHelp},
    [CONDITION_RAPID_FIRE] = {sCondition_RapidFire, sCondition_RapidFireHelp},
    [CONDITION_GLASS] =      {sCondition_Glass,     sCondition_GlassHelp},
};

static const u8 sEnemyHpFactors[DIFFICULTY_COUNT] = {7, 10, 13};
static const u8 sEnemyAttackFactors[DIFFICULTY_COUNT] = {6, 10, 14};
static const u16 sMusicVolumes[MUSIC_LEVEL_COUNT] = {0, 72, 144, 256};

static const struct Upgrade sUpgrades[UPGRADE_COUNT] =
{
    [UPGRADE_HP] =       {sUpgrade_Hp,       sUpgrade_HpHelp,       100, 5},
    [UPGRADE_ATTACK] =   {sUpgrade_Attack,   sUpgrade_AttackHelp,   100, 5},
    [UPGRADE_DEFENSE] =  {sUpgrade_Defense,  sUpgrade_DefenseHelp,  100, 5},
    [UPGRADE_EXP] =      {sUpgrade_Exp,      sUpgrade_ExpHelp,      100, 5},
    [UPGRADE_STARDUST] = {sUpgrade_Stardust, sUpgrade_StardustHelp, 100, 5},
    [UPGRADE_LEVEL] =    {sUpgrade_Level,    sUpgrade_LevelHelp,    100, 5},
    [UPGRADE_HELPER] =   {sUpgrade_Helper,   sUpgrade_HelperHelp,   1000, 1},
};

static const u8 sAchievement_HardVictory[] = _("Meisterprüfung");
static const u8 sAchievement_HardVictoryHelp[] = _("Gewinne den Normalmodus auf Schwer.");
static const u8 sAchievement_AloneVictory[] = _("Ganz allein");
static const u8 sAchievement_AloneVictoryHelp[] = _("Gewinne den Normalmodus ohne Helfer.");
static const u8 sAchievement_Floor150[] = _("Etage 150");
static const u8 sAchievement_Floor150Help[] = _("Erreiche im Endlosmodus Etage 150.");
static const u8 sAchievement_Level150[] = _("Level 150");
static const u8 sAchievement_Level150Help[] = _("Bringe dein Pokémon auf Level 150.");
static const u8 sAchievement_RarePortal[] = _("Abkürzung");
static const u8 sAchievement_RarePortalHelp[] = _("Springe durch ein seltenes Portal.");
static const u8 sAchievement_Tera5[] = _("Kristallsammler");
static const u8 sAchievement_Tera5Help[] = _("Finde 5 Tera-Stücke in einem Versuch.");
static const u8 sAchievement_AllyMega[] = _("Gemeinsam stark");
static const u8 sAchievement_AllyMegaHelp[] = _("Ein Helfer macht eine Mega-Entwicklung.");
static const u8 sAchievement_HardBoss80[] = _("Tiefenbezwinger");
static const u8 sAchievement_HardBoss80Help[] = _("Schwer: Boss ab Etage 80 oder Endboss");

static const struct Achievement sAchievements[ACHIEVEMENT_COUNT] =
{
    [ACHIEVEMENT_RESCUE] = {sAchievement_Rescue, sAchievement_RescueHelp, 50},
    [ACHIEVEMENT_BOSS] = {sAchievement_Boss, sAchievement_BossHelp, 100},
    [ACHIEVEMENT_FLOOR_25] = {sAchievement_Floor25, sAchievement_Floor25Help, 150},
    [ACHIEVEMENT_FLOOR_50] = {sAchievement_Floor50, sAchievement_Floor50Help, 300},
    [ACHIEVEMENT_FLOOR_100] = {sAchievement_Floor100, sAchievement_Floor100Help, 1000},
    [ACHIEVEMENT_ALONE_25] = {sAchievement_Alone25, sAchievement_Alone25Help, 300},
    [ACHIEVEMENT_ALONE_50] = {sAchievement_Alone50, sAchievement_Alone50Help, 800},
    [ACHIEVEMENT_HARD_20] = {sAchievement_Hard20, sAchievement_Hard20Help, 300},
    [ACHIEVEMENT_UNHURT] = {sAchievement_Unhurt, sAchievement_UnhurtHelp, 50},
    [ACHIEVEMENT_UNHURT_BOSS] = {sAchievement_UnhurtBoss, sAchievement_UnhurtBossHelp, 500},
    [ACHIEVEMENT_MEGA] = {sAchievement_Mega, sAchievement_MegaHelp, 100},
    [ACHIEVEMENT_LEGENDARY] = {sAchievement_Legendary, sAchievement_LegendaryHelp, 150},
    [ACHIEVEMENT_SHINY] = {sAchievement_Shiny, sAchievement_ShinyHelp, 200},
    [ACHIEVEMENT_LEVEL_50] = {sAchievement_Level50, sAchievement_Level50Help, 200},
    [ACHIEVEMENT_DEFEATED_1000] = {sAchievement_Defeated1000, sAchievement_Defeated1000Help, 300},
    [ACHIEVEMENT_DEX_100] = {sAchievement_Dex100, sAchievement_Dex100Help, 200},
    [ACHIEVEMENT_DEX_500] = {sAchievement_Dex500, sAchievement_Dex500Help, 1000},
    [ACHIEVEMENT_NORMAL_MODE] = {sAchievement_NormalMode, sAchievement_NormalModeHelp, 1000},
    [ACHIEVEMENT_FUSION] = {sAchievement_Fusion, sAchievement_FusionHelp, 100},
    [ACHIEVEMENT_DAILY] = {sAchievement_Daily, sAchievement_DailyHelp, 100},
    [ACHIEVEMENT_DAILY_7] = {sAchievement_Daily7, sAchievement_Daily7Help, 500},
    [ACHIEVEMENT_MEGA_PLAYER] = {sAchievement_MegaPlayer, sAchievement_MegaPlayerHelp, 200},
    [ACHIEVEMENT_TERA] = {sAchievement_Tera, sAchievement_TeraHelp, 200},
    [ACHIEVEMENT_TRAP_BOSS] = {sAchievement_TrapBoss, sAchievement_TrapBossHelp, 200},
    [ACHIEVEMENT_HARD_VICTORY] = {sAchievement_HardVictory, sAchievement_HardVictoryHelp, 1500},
    [ACHIEVEMENT_ALONE_VICTORY] = {sAchievement_AloneVictory, sAchievement_AloneVictoryHelp, 1500},
    [ACHIEVEMENT_FLOOR_150] = {sAchievement_Floor150, sAchievement_Floor150Help, 1500},
    [ACHIEVEMENT_LEVEL_150] = {sAchievement_Level150, sAchievement_Level150Help, 500},
    [ACHIEVEMENT_RARE_PORTAL] = {sAchievement_RarePortal, sAchievement_RarePortalHelp, 150},
    [ACHIEVEMENT_TERA_5] = {sAchievement_Tera5, sAchievement_Tera5Help, 300},
    [ACHIEVEMENT_ALLY_MEGA] = {sAchievement_AllyMega, sAchievement_AllyMegaHelp, 300},
    [ACHIEVEMENT_HARD_BOSS_80] = {sAchievement_HardBoss80, sAchievement_HardBoss80Help, 800},
};

static const struct Role sRoles[ROLE_COUNT] =
{
    [ROLE_ATTACKER] = {sRole_Attacker, 60},
    [ROLE_HEALER] =   {sRole_Healer,   25},
    [ROLE_SLOWER] =   {sRole_Slower,   30},
    [ROLE_GUARD] =    {sRole_Guard,    30},
};

// By the first type of the Pokémon
static const u8 sTypeRoles[INFINITY_TYPE_COUNT] =
{
    [TYPE_NORMAL] = ROLE_HEALER,
    [TYPE_FIGHTING] = ROLE_GUARD,
    [TYPE_FLYING] = ROLE_ATTACKER,
    [TYPE_POISON] = ROLE_SLOWER,
    [TYPE_GROUND] = ROLE_GUARD,
    [TYPE_ROCK] = ROLE_GUARD,
    [TYPE_BUG] = ROLE_SLOWER,
    [TYPE_GHOST] = ROLE_ATTACKER,
    [TYPE_STEEL] = ROLE_GUARD,
    [TYPE_FIRE] = ROLE_ATTACKER,
    [TYPE_WATER] = ROLE_ATTACKER,
    [TYPE_GRASS] = ROLE_HEALER,
    [TYPE_ELECTRIC] = ROLE_SLOWER,
    [TYPE_PSYCHIC] = ROLE_HEALER,
    [TYPE_ICE] = ROLE_SLOWER,
    [TYPE_DRAGON] = ROLE_ATTACKER,
    [TYPE_DARK] = ROLE_ATTACKER,
    [TYPE_FAIRY] = ROLE_HEALER,
};

struct Status
{
    u8 type;         // Attacks of this type cause it, and Pokémon of this type cannot have it
    u8 chance;       // In percent, for each hit on an enemy
    u8 steps;        // How long it lasts. Half as long for the player
    u8 hurtDivisor;  // Each tick takes this part of the HP. 0 if it does not hurt
};

static const struct Status sStatuses[STATUS_COUNT] =
{
    [STATUS_BURN] =      {TYPE_FIRE, 25, 48, 32},
    [STATUS_SLOW] =      {TYPE_ICE, 30, 45, 0},
    [STATUS_PARALYSIS] = {TYPE_ELECTRIC, 15, 18, 0},
    [STATUS_POISON] =    {TYPE_POISON, 30, 80, 40},
};

static const u8 *const sBossAttackNames[BOSS_ATTACK_COUNT] =
{
    [BOSS_ATTACK_RING] = sBossAttack_Ring,
    [BOSS_ATTACK_SPIRAL] = sBossAttack_Spiral,
    [BOSS_ATTACK_TELEPORT] = sBossAttack_Teleport,
    [BOSS_ATTACK_CHARGE] = sBossAttack_Charge,
    [BOSS_ATTACK_FLIGHT] = sBossAttack_Flight,
    [BOSS_ATTACK_BLACK_HOLE] = sBossAttack_BlackHole,
    [BOSS_ATTACK_CALL] = sBossAttack_Call,
    [BOSS_ATTACK_HEAL] = sBossAttack_Heal,
    [BOSS_ATTACK_TIME] = sBossAttack_Time,
    [BOSS_ATTACK_SHOCKWAVE] = sBossAttack_Shockwave,
    [BOSS_ATTACK_METEORS] = sBossAttack_Meteors,
    [BOSS_ATTACK_DOUBLE_TEAM] = sBossAttack_DoubleTeam,
};

static const struct MenuItem sMenuItems[MENU_ITEM_COUNT] =
{
    [ITEM_CONTINUE] =  {sMenu_Continue,  NULL,                MON_NONE}, // Shows the saved run
    [ITEM_NORMAL_MODE] = {sMenu_NormalMode, sMenu_NormalModeHelp, MON_JIRACHI},
    [ITEM_ENDLESS_MODE] = {sMenu_EndlessMode, sMenu_EndlessModeHelp, MON_COSMOG},
    [ITEM_CHALLENGE] = {sMenu_Challenge, sMenu_ChallengeHelp, MON_METAGROSS},
    [ITEM_STOPWATCH] = {sMenu_Stopwatch, sMenu_StopwatchHelp, MON_DIALGA},
    [ITEM_COUNTDOWN] = {sMenu_Countdown, sMenu_CountdownHelp, MON_CELEBI},
    [ITEM_BOSS_RUSH] = {sMenu_BossRush, sMenu_BossRushHelp, MON_ETERNATUS},
    [ITEM_UPGRADES] =  {sMenu_Upgrades,  sMenu_UpgradesHelp,  MON_KECLEON},
    [ITEM_DEX] =       {sMenu_Dex,       sMenu_DexHelp,       MON_ROTOM},
    [ITEM_ACHIEVEMENTS] = {sMenu_Achievements, sMenu_AchievementsHelp, MON_VICTINI},
    [ITEM_RECORDS] =   {sMenu_Records,   sMenu_RecordsHelp,   MON_DEOXYS},
    [ITEM_OPTIONS] =   {sMenu_Options,   sMenu_OptionsHelp,   MON_PORYGON},
};

static const u8 *const sRecordNames[RECORD_MODE_COUNT] =
{
    [RECORD_NORMAL] = sMenu_NormalMode,
    [RECORD_ENDLESS] = sMenu_EndlessMode,
    [RECORD_DAILY] = sText_RecordDaily,
    [RECORD_STOPWATCH] = sMenu_Stopwatch,
    [RECORD_COUNTDOWN] = sMenu_Countdown,
    [RECORD_RUSH] = sMenu_BossRush,
};

static const u8 *const sRegionNames[REGION_COUNT] =
{
    [REGION_ANY] = sText_Any,
    [REGION_KANTO] = sRegion_Kanto,
    [REGION_JOHTO] = sRegion_Johto,
    [REGION_HOENN] = sRegion_Hoenn,
    [REGION_SINNOH] = sRegion_Sinnoh,
    [REGION_EINALL] = sRegion_Einall,
    [REGION_KALOS] = sRegion_Kalos,
    [REGION_ALOLA] = sRegion_Alola,
    [REGION_GALAR] = sRegion_Galar,
    [REGION_HISUI] = sRegion_Hisui,
    [REGION_PALDEA] = sRegion_Paldea,
};

// Starters come from the first group of base stat totals that has enough of them
static const u16 sStarterStatTotals[] = {360, 480, 0xFFFF};
// With only one type, a group is used as long as there are fewer starters than this
static const u8 sMonoTypeLimits[ARRAY_COUNT(sStarterStatTotals)] = {MAX_STARTERS, 6, 1};

struct AttackPattern
{
    u16 move;
    u8 pattern;
};

// For all other attacks, see GetAttackPattern
static const struct AttackPattern sAttackPatterns[] =
{
    {ATTACK_HYPER_BEAM, PATTERN_BEAM},
    {ATTACK_FLASH_CANNON, PATTERN_BEAM},
    {ATTACK_CHARGE_BEAM, PATTERN_BEAM},
    {ATTACK_ELECTRO_SHOT, PATTERN_BEAM},
    {ATTACK_DRAGON_PULSE, PATTERN_BEAM},
    {ATTACK_DARK_PULSE, PATTERN_BEAM},
    {ATTACK_POWER_GEM, PATTERN_BEAM},
    {ATTACK_HYDRO_PUMP, PATTERN_BEAM},
    {ATTACK_SOLAR_BEAM, PATTERN_BEAM},
    {ATTACK_ICE_BEAM, PATTERN_BEAM},
    {ATTACK_AURORA_BEAM, PATTERN_BEAM},
    {ATTACK_PSYBEAM, PATTERN_BEAM},
    {ATTACK_THUNDERBOLT, PATTERN_BEAM},
    {ATTACK_FLAMETHROWER, PATTERN_BEAM},
    {ATTACK_DRAGON_BREATH, PATTERN_BEAM},
    {ATTACK_SHOCK_WAVE, PATTERN_BEAM},
    {ATTACK_FOCUS_PUNCH, PATTERN_BEAM},
    {ATTACK_TAKE_DOWN, PATTERN_BEAM},
    {ATTACK_OUTRAGE, PATTERN_SPIRAL},
    {ATTACK_LEAF_STORM, PATTERN_SPIRAL},
    {ATTACK_HURRICANE, PATTERN_SPIRAL},
    {ATTACK_FLEUR_CANNON, PATTERN_SPIRAL},
    {ATTACK_THRASH, PATTERN_SPIRAL},
    {ATTACK_GIGA_DRAIN, PATTERN_SPIRAL},
    {ATTACK_OVERHEAT, PATTERN_SPIRAL},
    {ATTACK_AERIAL_ACE, PATTERN_SPIRAL},
    {ATTACK_FLY, PATTERN_SPIRAL},
    {ATTACK_DIVE, PATTERN_SPIRAL},
    {ATTACK_SUBMISSION, PATTERN_SPIRAL},
    {ATTACK_THUNDER, PATTERN_ALL},
    {ATTACK_BLIZZARD, PATTERN_ALL},
    {ATTACK_PSYCHIC, PATTERN_ALL},
    {ATTACK_MOONBLAST, PATTERN_ALL},
    {ATTACK_FUTURE_SIGHT, PATTERN_ALL},
    {ATTACK_FACADE, PATTERN_RING},
    {ATTACK_SECRET_POWER, PATTERN_RING},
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
    [CHEST_POTION]        = {sItem_Potion,  sItem_PotionHelp,  12},
    [CHEST_LEVEL_CANDY]   = {sItem_Candy,   sItem_CandyHelp,   26},
    [CHEST_ATTACK_BOOST]  = {sItem_Attack,  sItem_AttackHelp,  16},
    [CHEST_DEFENSE_BOOST] = {sItem_Defense, sItem_DefenseHelp, 16},
    [CHEST_SPEED_BOOST]   = {sItem_Speed,   sItem_SpeedHelp,   9},
    [CHEST_HP_BOOST]      = {sItem_Hp,      sItem_HpHelp,      14},
    [CHEST_REVIVE]        = {sItem_Revive,  sItem_ReviveHelp,  7},
};

// Range of base stat totals that random enemies are picked from, per block of floors.
// The last entry is used for all higher blocks.
static const u16 sEnemyStatTotals[][2] =
{
    {200, 370}, // Nearly all first forms have 345, second ones around 420 and last ones around 505
    {320, 420},
    {370, 480},
    {410, 515},
    {460, 540},
    {490, 580},
    {520, 680},
};

// These hover without having the Levitate ability or the Flying type.
static const u16 sMagneticSpecies[] =
{
    MON_MAGNEMITE, MON_MAGNETON, MON_MAGNEZONE, MON_BELDUM, MON_METANG, MON_PORYGON_Z,
    MON_KLINK, MON_KLANG, MON_KLINKLANG, MON_HONEDGE, MON_DOUBLADE, MON_AEGISLASH,
    MON_KLEFKI, MON_SINISTEA, MON_POLTEAGEIST, MON_POLTCHAGEIST, MON_SINISTCHA,
};

// What the ability of a boss does. Several abilities can do the same.
enum {
    ABILITY_EFFECT_NO_GROUND,      // Ground attacks do nothing
    ABILITY_EFFECT_NO_STATUS,      // Cannot get a status
    ABILITY_EFFECT_HALF_FIRE,      // Fire attacks do half
    ABILITY_EFFECT_STRONGER_SHOTS, // Its shots hurt more
    ABILITY_EFFECT_DOUBLE_HEAL,    // It heals twice as much
    ABILITY_EFFECT_STURDY,         // No hit takes more than a quarter of a bar, but it has less HP
    ABILITY_EFFECT_NO_HELPERS,     // Attacks of the helpers do nothing
    ABILITY_EFFECT_PRESSURE,       // The attack B of the player recharges slower
    ABILITY_EFFECT_BEAST_BOOST,    // Its shots hurt more with the second bar
    ABILITY_EFFECT_NO_BERRIES,     // Berries cannot be picked up while it is there
    ABILITY_EFFECT_FULL_SHIELD,    // Half damage while a bar is full
    ABILITY_EFFECT_NO_TYPE_BONUS,  // No bonus for attacks of the own or the tera type
    ABILITY_EFFECT_PRISM,          // Super effective attacks do less
    ABILITY_EFFECT_REGENERATE,     // It heals when it is not hit for a while
};

enum {
    ABILITY_LEVITATE,
    ABILITY_NATURAL_CURE,
    ABILITY_HEATPROOF,
    ABILITY_CLEAR_BODY,
    ABILITY_ANALYTIC,
    ABILITY_SERENE_GRACE,
    ABILITY_STURDY,
    ABILITY_TELEPATHY,
    ABILITY_PRESSURE,
    ABILITY_BEAST_BOOST,
    ABILITY_MAGIC_GUARD,
    ABILITY_UNNERVE,
    ABILITY_SHADOW_SHIELD,
    ABILITY_FULL_METAL_BODY,
    ABILITY_AIR_LOCK,
    ABILITY_PRISM_ARMOR,
    ABILITY_REGENERATOR,
    ABILITY_COUNT,
};

struct BossAbility
{
    const u8 *name;
    const u8 *description;
    u8 effect;
};

static const u8 sAbility_Levitate[] = _("Schwebe");
static const u8 sAbility_NaturalCure[] = _("Innere Kraft");
static const u8 sAbility_Heatproof[] = _("Hitzeschutz");
static const u8 sAbility_ClearBody[] = _("Neutraltorso");
static const u8 sAbility_Analytic[] = _("Analyse");
static const u8 sAbility_SereneGrace[] = _("Edelmut");
static const u8 sAbility_Sturdy[] = _("Robustheit");
static const u8 sAbility_Telepathy[] = _("Telepathie");
static const u8 sAbility_Pressure[] = _("Erzwinger");
static const u8 sAbility_BeastBoost[] = _("Bestien-Boost");
static const u8 sAbility_MagicGuard[] = _("Magieschild");
static const u8 sAbility_Unnerve[] = _("Anspannung");
static const u8 sAbility_ShadowShield[] = _("Phantomschutz");
static const u8 sAbility_FullMetalBody[] = _("Metallprotektor");
static const u8 sAbility_AirLock[] = _("Klimaschutz");
static const u8 sAbility_PrismArmor[] = _("Prismarüstung");
static const u8 sAbility_Regenerator[] = _("Belebekraft");

static const u8 sAbilityHelp_NoGround[] = _("Boden-Attacken wirkungslos");
static const u8 sAbilityHelp_NoStatus[] = _("Immun gegen Statuseffekte");
static const u8 sAbilityHelp_HalfFire[] = _("Feuer macht nur halben Schaden");
static const u8 sAbilityHelp_StrongerShots[] = _("Seine Schüsse treffen härter");
static const u8 sAbilityHelp_DoubleHeal[] = _("Heilt sich doppelt so stark");
static const u8 sAbilityHelp_Sturdy[] = _("Kein Treffer über 1/4 der Leiste");
static const u8 sAbilityHelp_NoHelpers[] = _("Deine Helfer treffen nicht");
static const u8 sAbilityHelp_Pressure[] = _("Deine Attacke B lädt langsamer");
static const u8 sAbilityHelp_BeastBoost[] = _("2. Leiste: Schüsse härter");
static const u8 sAbilityHelp_NoBerries[] = _("Keine Beeren, solange er lebt");
static const u8 sAbilityHelp_FullShield[] = _("Volle Leiste: halber Schaden");
static const u8 sAbilityHelp_NoTypeBonus[] = _("Kein Typ- und Tera-Bonus");
static const u8 sAbilityHelp_Prism[] = _("Sehr effektiv macht weniger");
static const u8 sAbilityHelp_Regenerate[] = _("Heilt sich, wenn du nicht triffst");
static const u8 sText_AbilityPrefix[] = _(": ");

static const struct BossAbility sBossAbilities[ABILITY_COUNT] =
{
    [ABILITY_LEVITATE]        = {sAbility_Levitate,      sAbilityHelp_NoGround,      ABILITY_EFFECT_NO_GROUND},
    [ABILITY_NATURAL_CURE]    = {sAbility_NaturalCure,   sAbilityHelp_NoStatus,      ABILITY_EFFECT_NO_STATUS},
    [ABILITY_HEATPROOF]       = {sAbility_Heatproof,     sAbilityHelp_HalfFire,      ABILITY_EFFECT_HALF_FIRE},
    [ABILITY_CLEAR_BODY]      = {sAbility_ClearBody,     sAbilityHelp_NoStatus,      ABILITY_EFFECT_NO_STATUS},
    [ABILITY_ANALYTIC]        = {sAbility_Analytic,      sAbilityHelp_StrongerShots, ABILITY_EFFECT_STRONGER_SHOTS},
    [ABILITY_SERENE_GRACE]    = {sAbility_SereneGrace,   sAbilityHelp_DoubleHeal,    ABILITY_EFFECT_DOUBLE_HEAL},
    [ABILITY_STURDY]          = {sAbility_Sturdy,        sAbilityHelp_Sturdy,        ABILITY_EFFECT_STURDY},
    [ABILITY_TELEPATHY]       = {sAbility_Telepathy,     sAbilityHelp_NoHelpers,     ABILITY_EFFECT_NO_HELPERS},
    [ABILITY_PRESSURE]        = {sAbility_Pressure,      sAbilityHelp_Pressure,      ABILITY_EFFECT_PRESSURE},
    [ABILITY_BEAST_BOOST]     = {sAbility_BeastBoost,    sAbilityHelp_BeastBoost,    ABILITY_EFFECT_BEAST_BOOST},
    [ABILITY_MAGIC_GUARD]     = {sAbility_MagicGuard,    sAbilityHelp_NoStatus,      ABILITY_EFFECT_NO_STATUS},
    [ABILITY_UNNERVE]         = {sAbility_Unnerve,       sAbilityHelp_NoBerries,     ABILITY_EFFECT_NO_BERRIES},
    [ABILITY_SHADOW_SHIELD]   = {sAbility_ShadowShield,  sAbilityHelp_FullShield,    ABILITY_EFFECT_FULL_SHIELD},
    [ABILITY_FULL_METAL_BODY] = {sAbility_FullMetalBody, sAbilityHelp_Sturdy,        ABILITY_EFFECT_STURDY},
    [ABILITY_AIR_LOCK]        = {sAbility_AirLock,       sAbilityHelp_NoTypeBonus,   ABILITY_EFFECT_NO_TYPE_BONUS},
    [ABILITY_PRISM_ARMOR]     = {sAbility_PrismArmor,    sAbilityHelp_Prism,         ABILITY_EFFECT_PRISM},
    [ABILITY_REGENERATOR]     = {sAbility_Regenerator,   sAbilityHelp_Regenerate,    ABILITY_EFFECT_REGENERATE},
};

struct Boss
{
    u16 species;
    u8 attacks[3]; // Used in turns. The third one joins with the second bar
    u8 ability;    // ABILITY_*
};

static const struct Boss sBosses[] =
{
    {MON_LUNATONE, {BOSS_ATTACK_RING, BOSS_ATTACK_HEAL, BOSS_ATTACK_METEORS}, ABILITY_LEVITATE},
    {MON_SOLROCK, {BOSS_ATTACK_SPIRAL, BOSS_ATTACK_CHARGE, BOSS_ATTACK_SHOCKWAVE}, ABILITY_LEVITATE},
    {MON_STARMIE, {BOSS_ATTACK_CHARGE, BOSS_ATTACK_SPIRAL, BOSS_ATTACK_DOUBLE_TEAM}, ABILITY_NATURAL_CURE},
    {MON_BRONZONG, {BOSS_ATTACK_CALL, BOSS_ATTACK_RING, BOSS_ATTACK_SHOCKWAVE}, ABILITY_HEATPROOF},
    {MON_METAGROSS, {BOSS_ATTACK_CHARGE, BOSS_ATTACK_RING, BOSS_ATTACK_METEORS}, ABILITY_CLEAR_BODY},
    {MON_BEHEEYEM, {BOSS_ATTACK_TELEPORT, BOSS_ATTACK_CALL, BOSS_ATTACK_DOUBLE_TEAM}, ABILITY_ANALYTIC},
    {MON_JIRACHI, {BOSS_ATTACK_BLACK_HOLE, BOSS_ATTACK_HEAL, BOSS_ATTACK_METEORS}, ABILITY_SERENE_GRACE},
    {MON_MAGNEZONE, {BOSS_ATTACK_SPIRAL, BOSS_ATTACK_CALL, BOSS_ATTACK_SHOCKWAVE}, ABILITY_STURDY},
    {MON_ORBEETLE, {BOSS_ATTACK_TELEPORT, BOSS_ATTACK_SPIRAL, BOSS_ATTACK_DOUBLE_TEAM}, ABILITY_TELEPATHY},
    {MON_DEOXYS, {BOSS_ATTACK_TELEPORT, BOSS_ATTACK_CHARGE, BOSS_ATTACK_DOUBLE_TEAM}, ABILITY_PRESSURE},
    {MON_NIHILEGO, {BOSS_ATTACK_RING, BOSS_ATTACK_CALL, BOSS_ATTACK_SHOCKWAVE}, ABILITY_BEAST_BOOST},
    {MON_CLEFABLE, {BOSS_ATTACK_BLACK_HOLE, BOSS_ATTACK_HEAL, BOSS_ATTACK_METEORS}, ABILITY_MAGIC_GUARD},
    {MON_MEWTWO, {BOSS_ATTACK_TELEPORT, BOSS_ATTACK_SPIRAL, BOSS_ATTACK_DOUBLE_TEAM}, ABILITY_UNNERVE},
    {MON_PALKIA, {BOSS_ATTACK_BLACK_HOLE, BOSS_ATTACK_TELEPORT, BOSS_ATTACK_SHOCKWAVE}, ABILITY_PRESSURE},
    {MON_DIALGA, {BOSS_ATTACK_TIME, BOSS_ATTACK_RING, BOSS_ATTACK_METEORS}, ABILITY_TELEPATHY},
    {MON_CELESTEELA, {BOSS_ATTACK_FLIGHT, BOSS_ATTACK_SPIRAL, BOSS_ATTACK_METEORS}, ABILITY_BEAST_BOOST},
    {MON_LUNALA, {BOSS_ATTACK_FLIGHT, BOSS_ATTACK_HEAL, BOSS_ATTACK_DOUBLE_TEAM}, ABILITY_SHADOW_SHIELD},
    {MON_SOLGALEO, {BOSS_ATTACK_CHARGE, BOSS_ATTACK_SPIRAL, BOSS_ATTACK_SHOCKWAVE}, ABILITY_FULL_METAL_BODY},
    {MON_GIRATINA, {BOSS_ATTACK_TELEPORT, BOSS_ATTACK_BLACK_HOLE, BOSS_ATTACK_DOUBLE_TEAM}, ABILITY_PRESSURE},
    {MON_RAYQUAZA, {BOSS_ATTACK_FLIGHT, BOSS_ATTACK_SPIRAL, BOSS_ATTACK_METEORS}, ABILITY_AIR_LOCK},
    {MON_NECROZMA, {BOSS_ATTACK_RING, BOSS_ATTACK_BLACK_HOLE, BOSS_ATTACK_SHOCKWAVE}, ABILITY_PRISM_ARMOR},
    {MON_ETERNATUS, {BOSS_ATTACK_FLIGHT, BOSS_ATTACK_CALL, BOSS_ATTACK_METEORS}, ABILITY_REGENERATOR},
};
STATIC_ASSERT(ARRAY_COUNT(sBosses) == BOSS_COUNT, BossCountIsRight);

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
    {
        .bg = 3,
        .charBaseIndex = CHARBASE_WEATHER,
        .mapBaseIndex = MAPBASE_WEATHER,
        .priority = 1, // Over the floor, under the Pokémon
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
    [WIN_HELPERS] = { // Lower, so that the Pokémon above it can be seen. Never open together with WIN_MENU
        .bg = 0, .tilemapLeft = 2, .tilemapTop = 8, .width = 26, .height = 10,
        .paletteNum = PAL_TEXT, .baseBlock = 227,
    },
    [WIN_PAUSE] = { // Takes the tiles of all three above. Ends right before tile 512
        .bg = 0, .tilemapLeft = 2, .tilemapTop = 3, .width = 26, .height = 15,
        .paletteNum = PAL_TEXT, .baseBlock = 121,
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
    [WIN_SHINIES] = { // Below the large picture
        .bg = 0, .tilemapLeft = 21, .tilemapTop = 13, .width = 9, .height = 2,
        .paletteNum = PAL_TEXT, .baseBlock = 211,
    },
    DUMMY_WIN_TEMPLATE,
};

static const struct WindowTemplate sMenuWindows[] =
{
    [WIN_TOP] = {
        .bg = 0, .tilemapLeft = 0, .tilemapTop = 0, .width = 30, .height = 2,
        .paletteNum = PAL_TEXT, .baseBlock = 1,
    },
    [WIN_BOTTOM] = {
        .bg = 0, .tilemapLeft = 0, .tilemapTop = 17, .width = 30, .height = 3,
        .paletteNum = PAL_TEXT, .baseBlock = 61,
    },
    [WIN_MENU_ITEMS + 0] = {
        .bg = 0, .tilemapLeft = 4, .tilemapTop = 2, .width = 22, .height = 3,
        .paletteNum = PAL_TEXT, .baseBlock = 151,
    },
    [WIN_MENU_ITEMS + 1] = {
        .bg = 0, .tilemapLeft = 4, .tilemapTop = 5, .width = 22, .height = 3,
        .paletteNum = PAL_TEXT, .baseBlock = 217,
    },
    [WIN_MENU_ITEMS + 2] = {
        .bg = 0, .tilemapLeft = 4, .tilemapTop = 8, .width = 22, .height = 3,
        .paletteNum = PAL_TEXT, .baseBlock = 283,
    },
    [WIN_MENU_ITEMS + 3] = {
        .bg = 0, .tilemapLeft = 4, .tilemapTop = 11, .width = 22, .height = 3,
        .paletteNum = PAL_TEXT, .baseBlock = 349,
    },
    [WIN_MENU_ITEMS + 4] = {
        .bg = 0, .tilemapLeft = 4, .tilemapTop = 14, .width = 22, .height = 3,
        .paletteNum = PAL_TEXT, .baseBlock = 415,
    },
    DUMMY_WIN_TEMPLATE,
};

static const struct WindowTemplate sOptionWindows[] =
{
    [WIN_TOP] = {
        .bg = 0, .tilemapLeft = 0, .tilemapTop = 0, .width = 30, .height = 2,
        .paletteNum = PAL_TEXT, .baseBlock = 1,
    },
    [WIN_BOTTOM] = {
        .bg = 0, .tilemapLeft = 0, .tilemapTop = 16, .width = 30, .height = 4,
        .paletteNum = PAL_TEXT, .baseBlock = 61,
    },
    [WIN_OPTIONS] = { // Ends before tile 512, where the dungeon tiles start
        .bg = 0, .tilemapLeft = 2, .tilemapTop = 3, .width = 26, .height = 12,
        .paletteNum = PAL_TEXT, .baseBlock = 181,
    },
    DUMMY_WIN_TEMPLATE,
};

static const struct WindowTemplate sChallengeWindows[] =
{
    [WIN_TOP] = {
        .bg = 0, .tilemapLeft = 0, .tilemapTop = 0, .width = 30, .height = 2,
        .paletteNum = PAL_TEXT, .baseBlock = 1,
    },
    [WIN_BOTTOM] = {
        .bg = 0, .tilemapLeft = 0, .tilemapTop = 15, .width = 30, .height = 5,
        .paletteNum = PAL_TEXT, .baseBlock = 61,
    },
    [WIN_CHALLENGE] = { // As large as WIN_MENU, so that it can use the same picture
        .bg = 0, .tilemapLeft = 2, .tilemapTop = 3, .width = 26, .height = 10,
        .paletteNum = PAL_TEXT, .baseBlock = 211,
    },
    DUMMY_WIN_TEMPLATE,
};

static const struct SpriteSheet sSpriteSheets[] =
{
    {sProjectilesGfx, sizeof(sProjectilesGfx), TAG_PROJECTILES},
    {sHpBarsGfx, sizeof(sHpBarsGfx), TAG_HP_BAR},
    {sDigitsGfx, sizeof(sDigitsGfx), TAG_DIGITS},
    {sBerryGfx, sizeof(sBerryGfx), TAG_BERRY},
    {sBallGfx, sizeof(sBallGfx), TAG_BALL},
    {sMarkerGfx, sizeof(sMarkerGfx), TAG_MARKER},
    {sCursorGfx, sizeof(sCursorGfx), TAG_CURSOR},
    {sPortalGfx, sizeof(sPortalGfx), TAG_PORTAL},
    {sExpOrbGfx, sizeof(sExpOrbGfx), TAG_EXP_ORB},
    {sStatusGfx, sizeof(sStatusGfx), TAG_STATUS},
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
static const struct SpriteTemplate sBallTemplate = SIMPLE_TEMPLATE(TAG_BALL, TAG_UI, sOam_16x16, SpriteCallbackDummy);
static const struct SpriteTemplate sMarkerTemplate = SIMPLE_TEMPLATE(TAG_MARKER, TAG_UI, sOam_16x16, SpriteCallbackDummy);
static const struct SpriteTemplate sCursorTemplate = SIMPLE_TEMPLATE(TAG_CURSOR, TAG_UI, sOam_32x32, SpriteCallbackDummy);
static const struct SpriteTemplate sPortalTemplate = SIMPLE_TEMPLATE(TAG_PORTAL, TAG_PORTAL, sOam_Portal, SpriteCallbackDummy);
static const u16 sRarePortalPal[16] = {
    RGB(0, 0, 0), RGB(4, 2, 2), RGB(10, 6, 4), RGB(16, 11, 8), RGB(24, 20, 16), RGB(14, 4, 2), RGB(24, 10, 2), RGB(31, 18, 4),
    RGB(31, 27, 10), RGB(31, 31, 24), RGB(16, 2, 10), RGB(26, 6, 14), RGB(31, 16, 22), RGB(31, 31, 31), 0, 0,
};
static const struct SpritePalette sRarePortalPalette = {sRarePortalPal, TAG_RARE_PORTAL};
static const struct SpriteTemplate sRarePortalTemplate = SIMPLE_TEMPLATE(TAG_PORTAL, TAG_RARE_PORTAL, sOam_Portal, SpriteCallbackDummy);

static const struct SpriteTemplate sExpOrbTemplate = SIMPLE_TEMPLATE(TAG_EXP_ORB, TAG_UI, sOam_8x8, SpriteCallbackDummy);
static const struct SpriteTemplate sStatusTemplate = SIMPLE_TEMPLATE(TAG_STATUS, TAG_UI, sOam_8x8, SpriteCallbackDummy);
static const struct SpriteTemplate sChestTemplate = SIMPLE_TEMPLATE(TAG_CHEST, TAG_UI, sOam_32x32, SpriteCallbackDummy);
static const struct OamData sOam_64x64 =
{
    .shape = SPRITE_SHAPE(64x64),
    .size = SPRITE_SIZE(64x64),
    .priority = 1,
};

static const struct SpriteTemplate sAuraTemplate = SIMPLE_TEMPLATE(TAG_AURA, TAG_AURA, sOam_64x64, SpriteCallbackDummy);
// The second frame shows up for a moment now and then
static const union AnimCmd sAnim_Front[] =
{
    ANIMCMD_FRAME(0, 12),
    ANIMCMD_FRAME(64, 40),
    ANIMCMD_FRAME(0, 60),
    ANIMCMD_FRAME(0, 60),
    ANIMCMD_JUMP(0),
};

static const union AnimCmd sAnim_FrontStill[] =
{
    ANIMCMD_FRAME(0, 60),
    ANIMCMD_JUMP(0),
};

// Grows to twice its size
static const union AffineAnimCmd sAffineAnim_BossFront[] =
{
    AFFINEANIMCMD_FRAME(0x20, 0x20, 0, 0),
    AFFINEANIMCMD_FRAME(0x18, 0x18, 0, 20),
    AFFINEANIMCMD_END,
};
static const union AffineAnimCmd *const sAffineAnims_BossFront[] = {sAffineAnim_BossFront};

static const union AnimCmd *const sAnims_Front[] = {sAnim_Front, sAnim_FrontStill};

static const struct SpriteTemplate sFrontTemplate =
{
    .tileTag = TAG_FRONT,
    .paletteTag = TAG_FRONT,
    .oam = &sOam_64x64,
    .anims = sAnims_Front,
    .images = NULL,
    .affineAnims = gDummySpriteAffineAnimTable,
    .callback = SpriteCallbackDummy,
};

// UpdatePlayerWalk copies the frames
#define WALK_TEMPLATE(oamData, image)                   \
{                                                       \
    .tileTag = TAG_NONE,                                \
    .paletteTag = TAG_SHINY,                            \
    .oam = &oamData,                                    \
    .anims = gDummySpriteAnimTable,                     \
    .images = &image,                                   \
    .affineAnims = gDummySpriteAffineAnimTable,         \
    .callback = SpriteCallbackDummy,                    \
}

static const struct SpriteFrameImage sWalkImage = {NULL, WALK_FRAME_SIZE(0)};
static const struct SpriteFrameImage sWalkImageBig = {NULL, WALK_FRAME_SIZE(WALK_BIG)};
static const struct SpriteTemplate sWalkTemplate = WALK_TEMPLATE(sOam_32x32, sWalkImage);
static const struct SpriteTemplate sWalkTemplateBig = WALK_TEMPLATE(sOam_64x64, sWalkImageBig);

static const struct SpriteTemplate sMapTemplate = SIMPLE_TEMPLATE(TAG_MAP, TAG_UI, sOam_64x64, SpriteCallbackDummy);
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

// The same for those that walk to the right, see UpdateInfinityActor
static const union AffineAnimCmd sAffineAnim_SmallMirrored[] =
{
    AFFINEANIMCMD_FRAME(-0x160, 0x160, 0, 0),
    AFFINEANIMCMD_END,
};

static const union AffineAnimCmd sAffineAnim_MediumMirrored[] =
{
    AFFINEANIMCMD_FRAME(-0x190, 0x190, 0, 0),
    AFFINEANIMCMD_END,
};

static const union AffineAnimCmd sAffineAnim_LargeMirrored[] =
{
    AFFINEANIMCMD_FRAME(-0x1C0, 0x1C0, 0, 0),
    AFFINEANIMCMD_END,
};

static const union AffineAnimCmd *const sAffineAnims_Small[] = {sAffineAnim_Small, sAffineAnim_SmallMirrored};
// The aura of the player. Smaller than that of enemies, so that it hides less
static const union AffineAnimCmd sAffineAnim_PlayerAura[] = {
    AFFINEANIMCMD_FRAME(0xC0, 0xC0, 0, 0),
    AFFINEANIMCMD_END,
};
static const union AffineAnimCmd *const sAffineAnims_PlayerAura[] = {sAffineAnim_PlayerAura};
static const union AffineAnimCmd *const sAffineAnims_Medium[] = {sAffineAnim_Medium, sAffineAnim_MediumMirrored};
static const union AffineAnimCmd *const sAffineAnims_Large[] = {sAffineAnim_Large, sAffineAnim_LargeMirrored};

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
    [KIND_SHINY]     = {NULL, sText_Shiny, NULL, 0, 20, 10, 30, 1},
    [KIND_MEGA]      = {sText_MegaPrefix, sText_Mega, sAffineAnims_Small, TAG_AURA, 25, 13, 40, 3},
    [KIND_TOTEM]     = {sText_TotemPrefix, sText_Totem, sAffineAnims_Medium, TAG_AURA + 1, 30, 12, 40, 3},
    [KIND_LEGENDARY] = {NULL, sText_Legendary, sAffineAnims_Small, TAG_AURA + 2, 30, 12, 60, 5},
    [KIND_BOSS]      = {NULL, sText_BossFight, sAffineAnims_Large, TAG_AURA + 2, 30, 10, 50, 5},
    [KIND_FUSION]    = {sText_FusionPrefix, sText_Fusion, sAffineAnims_Medium, TAG_AURA + 2, 30, 12, 50, 3},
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

static u8 *GetSettingPointer(u32 option)
{
    return option < OLD_SETTING_COUNT ? &sSave.settings[option] : &sSave.newSettings[option - OLD_SETTING_COUNT];
}

static u32 GetSetting(u32 option)
{
    return *GetSettingPointer(option);
}

static bool32 IsDailyRun(void)
{
    return sRunExtra.dailyGoal != 0;
}

// Fewer floors than the normal mode, so everything is found earlier
static bool32 IsShortRun(void)
{
    return IsDailyRun() || sTimeMode == TIME_MODE_STOPWATCH || sBossRush;
}

// Minutes and seconds
static u8 *StringCopyTime(u8 *str, u32 time)
{
    time /= SECOND;
    str = ConvertIntToDecimalStringN(str, time / 60, STR_CONV_MODE_LEFT_ALIGN, 4);
    *str++ = CHAR_COLON;
    *str++ = EXT_CTRL_CODE_BEGIN; // The colon would touch the next digit
    *str++ = EXT_CTRL_CODE_CLEAR;
    *str++ = 2;
    return ConvertIntToDecimalStringN(str, time % 60, STR_CONV_MODE_LEADING_ZEROS, 2);
}

static u32 GetLevel(void)
{
    return sRun.level + sRunExtra2.levelHigh * 256;
}

static void SetLevel(u32 level)
{
    sRun.level = level;
    sRunExtra2.levelHigh = level / 256;
}

static u32 GetMaxLevel(void)
{
    return sRun.normalMode ? PLAYER_MAX_LEVEL : TECHNICAL_MAX_LEVEL;
}

// The normal mode is shorter, so its floors get harder faster. Daily challenges have their own length
static u32 GetDepthScale(void)
{
    return sRun.normalMode && !IsShortRun() ? NORMAL_MODE_SCALE : 1;
}

// How far the run is, for the strength of the enemies and what they leave. After an easy start,
// the normal mode catches up, so that its last floor is like floor 100 of the endless mode.
static u32 GetDepth(void)
{
    if (sBossRush)
        return sRun.floor * RUSH_DEPTH;
    if (GetDepthScale() == 1 || sRun.floor <= NORMAL_MODE_EASY)
        return sRun.floor;
    return NORMAL_MODE_EASY + (sRun.floor - NORMAL_MODE_EASY) * (NORMAL_MODE_FLOORS * NORMAL_MODE_SCALE - NORMAL_MODE_EASY)
                            / (NORMAL_MODE_FLOORS - NORMAL_MODE_EASY);
}

static bool32 HasCondition(u32 condition)
{
    return IsDailyRun() && sRunExtra.dailyCondition == condition;
}

static u32 GetDifficulty(void)
{
    return IsDailyRun() ? sRunExtra.dailyDifficulty : GetSetting(OPTION_DIFFICULTY);
}

// The game resets the volume with every song and every cry, so this is called all the time.
void UpdateInfinityMusicVolume(void)
{
    if (GetSetting(OPTION_MUSIC) != MUSIC_LOUD)
        m4aMPlayVolumeControl(&gMPlayInfo_BGM, TRACKS_ALL, sMusicVolumes[GetSetting(OPTION_MUSIC)]);
}

void PlayInfinitySE(u16 song)
{
    if (GetSetting(OPTION_EFFECTS))
        PlaySE(song);
}

void PlayInfinityCry(u16 species)
{
    if (GetSetting(OPTION_EFFECTS))
        PlayInfinityMonCry(species);
}

// Settings that are missing or not valid get their default value.
static void InitSettings(void)
{
    u32 i;

    for (i = 0; i < SETTING_COUNT; i++)
    {
        if (sSave.version != SAVE_VERSION || GetSetting(i) >= sOptions[i].valueCount)
            *GetSettingPointer(i) = sOptions[i].defaultValue;
    }
    sSave.version = SAVE_VERSION;
    SetPokemonCryStereo(GetSetting(OPTION_SPEAKERS));
}

// Called once after the game is turned on. The heap must be ready.
void LoadInfinitySave(void)
{
    struct SaveData *data = AllocZeroed(SECTOR_SIZE);

    memset(&sSave, 0, sizeof(sSave));
    if (gFlashMemoryPresent == TRUE
     && TryReadSpecialSaveSector(SECTOR_ID_RECORDED_BATTLE, (u8 *)data) == SAVE_STATUS_OK
     && data->version == SAVE_VERSION)
        sSave = *data;
    Free(data);
    InitSettings();
}

static void WriteSave(void)
{
    struct SaveData *data;

    if (gFlashMemoryPresent != TRUE)
        return;
    data = AllocZeroed(SECTOR_SIZE); // The whole sector is copied
    *data = sSave;
    TryWriteSpecialSaveSector(SECTOR_ID_RECORDED_BATTLE, (u8 *)data);
    Free(data);
}

// Everything is as if the game was never played before.
static void ResetSave(void)
{
    memset(&sSave, 0, sizeof(sSave));
    memset(&sRun, 0, sizeof(sRun));
    memset(&sRunExtra, 0, sizeof(sRunExtra));
    InitSettings();
    m4aMPlayVolumeControl(&gMPlayInfo_BGM, TRACKS_ALL, sMusicVolumes[GetSetting(OPTION_MUSIC)]);
    WriteSave();
}

static void RunScreen(void)
{
    UpdateInfinityMusicVolume();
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
        UpdateInfinityMusicVolume();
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
    LoadInfinityMonPalettes();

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

// Shortens the text if it is wider than the space for it. Overwrites gStringVar1.
static void PrintShort(u8 windowId, u8 x, u8 y, u32 width, const u8 *color, const u8 *str)
{
    u32 length = StringLength(str);

    StringCopy(gStringVar1, str);
    while (GetStringWidth(FONT_SMALL_NARROW, gStringVar1, 0) > width)
    {
        length--;
        gStringVar1[length] = CHAR_PERIOD;
        gStringVar1[length + 1] = EOS;
    }
    Print(windowId, x, y, color, gStringVar1);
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
// Pokédex and achievements
// ---------------------------------------------------------------------------

// The save follows with the next rest area or defeat, the banner in UpdateGameplay.
static void UnlockAchievement(u32 id)
{
    if (sSave.achievements & ((u32)1 << id))
        return;
    sSave.achievements |= (u32)1 << id;
    sNewAchievements |= (u32)1 << id;
    sSave.stardust = min(sSave.stardust + sAchievements[id].stardust, MAX_STARDUST);
}

static bool32 IsInDex(u32 list, u16 species)
{
    return (sSave.dex[list][species / 8] >> (species % 8)) & 1;
}

static u32 CountDex(u32 list)
{
    u32 i, bits;
    u32 count = 0;

    for (i = 0; i < DEX_BYTES; i++)
    {
        for (bits = sSave.dex[list][i]; bits != 0; bits &= bits - 1)
            count++;
    }
    return count;
}

// Every Pokémon in one of the other lists is also in DEX_SEEN.
static void AddToDex(u32 list, u16 species)
{
    u32 count;

    sSave.dex[list][species / 8] |= 1 << (species % 8);
    if (list != DEX_SEEN && IsInDex(DEX_SEEN, species))
        return;
    sSave.dex[DEX_SEEN][species / 8] |= 1 << (species % 8);
    count = CountDex(DEX_SEEN);
    if (count >= 100)
        UnlockAchievement(ACHIEVEMENT_DEX_100);
    if (count >= 500)
        UnlockAchievement(ACHIEVEMENT_DEX_500);
}

// 0 if the player has not caught a shiny one, or else the best tier
static u32 GetCaughtTier(u16 species)
{
    u32 tier;

    if (!IsInDex(DEX_SHINY, species))
        return 0;
    for (tier = SHINY_TIERS; tier > 1; tier--)
    {
        if ((sSave.shinyTiers[tier - 2][species / 8] >> (species % 8)) & 1)
            break;
    }
    return tier;
}

static void RecordShiny(u16 species, u32 tier)
{
    AddToDex(DEX_OWNED, species);
    AddToDex(DEX_SHINY, species);
    if (tier > 1)
        sSave.shinyTiers[tier - 2][species / 8] |= 1 << (species % 8);
}

// 0 if the Pokémon of the player is not shiny
static u32 GetPlayerTier(void)
{
    return sRun.shiny ? max(sRun.shinyTier, 1) : 0;
}

// 0 to SHINY_TIERS. A shiny Pokémon brings luck to the player.
static u32 GetLuck(void)
{
    return HasCondition(CONDITION_LUCKY) ? SHINY_TIERS : GetPlayerTier();
}

// For the screens outside of the dungeon, which do not need the palettes of it.
static void FreeDungeonPalettes(void)
{
    u32 i;

    for (i = 0; i < 3; i++)
        FreeSpritePaletteByTag(TAG_AURA + i);
    for (i = 0; i < 4; i++)
        FreeSpritePaletteByTag(TAG_PROJECTILES + i);
    FreeSpritePaletteByTag(TAG_PORTAL);
    FreeSpritePaletteByTag(TAG_RARE_PORTAL);
}

// For Pokémon that were not seen yet, and for what is locked in the main menu
static const u16 sSilhouette[16] = {
    0, RGB(7, 7, 13), RGB(7, 7, 13), RGB(7, 7, 13), RGB(7, 7, 13), RGB(7, 7, 13), RGB(7, 7, 13), RGB(7, 7, 13),
    RGB(7, 7, 13), RGB(7, 7, 13), RGB(7, 7, 13), RGB(7, 7, 13), RGB(7, 7, 13), RGB(7, 7, 13), RGB(7, 7, 13), RGB(7, 7, 13),
};

static const struct SpritePalette sSilhouettePalette = {sSilhouette, TAG_SILHOUETTE};

static void FreeShinyPalettes(void)
{
    u32 i;

    for (i = 0; i < 6 * SHINY_TIERS; i++)
        FreeSpritePaletteByTag(TAG_SHINY + i);
}

// Loads the colors if they are not there yet. If there is no room left, another tier has to do.
static void MakeIconShiny(struct Sprite *sprite, u16 species, u32 tier)
{
    u8 iconPalette = GetInfinityMon(species)->iconPalette;
    u16 tag = TAG_SHINY + iconPalette;
    u8 index = IndexOfSpritePaletteTag(tag + 6 * (tier - 1));
    u32 i;

    if (index == 0xFF)
        index = LoadInfinityShinyPalette(tag + 6 * (tier - 1), iconPalette, tier);
    for (i = 0; i < SHINY_TIERS && index == 0xFF; i++)
        index = IndexOfSpritePaletteTag(tag + 6 * i);
    if (index != 0xFF)
        sprite->oam.paletteNum = index;
}

// Shows the shiny form if the player has caught one.
static u8 CreateDexIcon(u16 species, s16 x, s16 y)
{
    u8 spriteId = CreateInfinityMonIcon(species, SpriteCallbackDummy, x, y, 1);

    if (IsInDex(DEX_SHINY, species))
        MakeIconShiny(&gSprites[spriteId], species, GetCaughtTier(species));
    return spriteId;
}

#define ICONS_LEFT  16 // Of the starter select and the Pokédex
#define ICONS_WIDTH 28 // Leaves room for the large picture on the right
#define FRONT_X     206
#define FRONT_Y     68

// Replaces the large picture. Caught shiny Pokémon have the colors of their tier.
static void ShowFront(u16 species)
{
    LoadInfinityMonFront(TAG_FRONT, species, GetCaughtTier(species), sFrontBuffer);
    StartSpriteAnim(&gSprites[sFrontSpriteId], 0);
}

// Must come before the icons, as those of shiny Pokémon can take all palettes that are left.
static void CreateFront(u16 species)
{
    sFrontBuffer = Alloc(MON_FRONT_SIZE); // SetUpScreen of the next screen frees it
    LoadInfinityMonFront(TAG_FRONT, species, GetCaughtTier(species), sFrontBuffer);
    sFrontSpriteId = CreateSprite(&sFrontTemplate, FRONT_X, FRONT_Y, 2);
}

// ---------------------------------------------------------------------------
// Starter select
// ---------------------------------------------------------------------------

#define STARTER_COLUMNS 6

static bool32 HasType(u16 species, u8 type)
{
    const u8 *types = GetInfinityMon(species)->types;

    return types[0] == type || types[1] == type;
}

// Whether the rules of the challenge allow the species as a starter
static bool32 IsAllowedStarter(u16 species)
{
    return (sRun.challengeRegion == REGION_ANY || gInfinityMons[species].region == sRun.challengeRegion)
        && (sRun.challengeType == 0 || HasType(species, sKits[sRun.challengeType - 1].type));
}

// Pikachu is fine as long as Pichu is not allowed.
static bool32 IsEvolvedStarter(u16 species)
{
    u16 preEvolution = gInfinityMons[species].preEvolution;

    return preEvolution != MON_NONE && IsAllowedStarter(preEvolution);
}

static u32 SumBaseStats(const struct InfinityMon *info)
{
    return info->baseHP + info->baseAttack + info->baseDefense
         + info->baseSpeed + info->baseSpAttack + info->baseSpDefense;
}

static u32 GetBaseStatTotal(u16 species)
{
    return SumBaseStats(&gInfinityMons[species]);
}

// Returns the level at which the species evolves and sets the target. 0 if it does not evolve.
static u32 GetNextForm(u16 species, u8 seed, u16 *target)
{
    const struct InfinityEvolution *evolutions = gInfinityMons[species].evolutions;
    u32 count = 0;

    while (evolutions[count].target != MON_NONE)
        count++;
    if (count == 0)
        return 0;
    evolutions += seed % count;
    *target = evolutions->target;
    return evolutions->level;
}

static bool32 IsUsableAttack(u16 move)
{
    return gInfinityAttacks[move].power != 0;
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

// All attacks that the species and its evolutions can learn by level or be taught
static u32 CollectAttacks(u16 species, u8 seed, u16 *pool)
{
    u32 i;
    u32 count = 0;
    const struct InfinityMon *info;

    for (;;)
    {
        info = &gInfinityMons[species];
        for (i = 0; info->levelUp[i].attack != ATTACK_NONE; i++)
            count = AddUniqueMove(pool, count, info->levelUp[i].attack);
        for (i = 0; info->teachable[i] != ATTACK_NONE; i++)
            count = AddUniqueMove(pool, count, info->teachable[i]);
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
    u16 best = ATTACK_NONE;
    u16 fallback = ATTACK_NONE;

    for (i = 0; i < count; i++)
    {
        power = gInfinityAttacks[pool[i]].power;
        if (pool[i] == exclude || (type != ANY_TYPE && gInfinityAttacks[pool[i]].type != type))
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
    return best != ATTACK_NONE ? best : fallback;
}

// The automatic attack is the weakest one of the type. Returns FALSE if there are not enough.
static bool32 FindStarterMoves(u16 species, u8 type, u8 seed, struct StarterMoves *moves)
{
    u16 pool[MAX_ATTACK_POOL];
    u32 i;
    u32 count = CollectAttacks(species, seed, pool);

    if (count < MIN_STARTER_ATTACKS)
        return FALSE;
    moves->automatic = PickAttack(pool, count, type, 0, ATTACK_NONE);
    if (moves->automatic == ATTACK_NONE)
        return FALSE;
    for (i = 0; i < TIERS_A; i++)
    {
        moves->a[i] = PickAttack(pool, count, type, sMaxMovePowersA[i], moves->automatic);
        if (moves->a[i] == ATTACK_NONE)
            moves->a[i] = PickAttack(pool, count, ANY_TYPE, sMaxMovePowersA[i], moves->automatic);
        if (moves->a[i] == ATTACK_NONE)
            return FALSE;
    }
    return TRUE;
}

static bool32 IsStarterTaken(u16 species)
{
    u32 i;

    for (i = 0; i < sStarterCount; i++)
    {
        if (sStarters[i] == species)
            return TRUE;
    }
    return FALSE;
}

// Adds random unevolved Pokémon of the type until there are as many starters as wanted.
// Random() is also called by the VBlank interrupt, so it would not give the same ones again.
static u16 RandomForStarters(void)
{
    sStarterSeed = sStarterSeed * 1103515245 + 24691;
    return sStarterSeed >> 16;
}

static void AddStarters(u32 kit, u32 group, u32 wanted, u16 *pool)
{
    struct StarterMoves moves;
    u32 i, total;
    u32 count = 0;

    if (sStarterCount >= wanted)
        return;
    for (i = 1; i < MON_COUNT; i++)
    {
        if (!HasType(i, sKits[kit].type)) // Quickly skips most of them
            continue;
        total = GetBaseStatTotal(i);
        if (total <= sStarterStatTotals[group] && (group == 0 || total > sStarterStatTotals[group - 1])
         && IsAllowedStarter(i) && !IsEvolvedStarter(i) && !IsSpecialSpecies(i) && !IsStarterTaken(i))
            pool[count++] = i;
    }
    while (count != 0 && sStarterCount < wanted)
    {
        i = RandomForStarters() % count;
        if (FindStarterMoves(pool[i], sKits[kit].type, sEvolutionSeed, &moves))
        {
            sStarterKits[sStarterCount] = kit;
            sStarters[sStarterCount++] = pool[i];
        }
        pool[i] = pool[--count];
    }
}

static bool32 IsUnlocked(u16 species)
{
    return (sSave.unlocked[species / 8] >> (species % 8)) & 1;
}

// Sometimes a Pokémon that was bought in the Pokédex becomes the starter of the type, if the rules allow it.
// Caught shinies are left out, they are always there.
static void AddUnlockedStarter(u32 kit, u16 *pool)
{
    struct StarterMoves moves;
    u32 i;
    u32 count = 0;

    if (sStarterCount >= MAX_STARTERS)
        return;
    for (i = 1; i < MON_COUNT; i++)
    {
        if (i % 8 == 0 && sSave.unlocked[i / 8] == 0)
            i += 7; // Quickly skips most of them
        else if (IsUnlocked(i) && HasType(i, sKits[kit].type) && IsAllowedStarter(i)
              && !IsInDex(DEX_SHINY, i) && !IsStarterTaken(i))
            pool[count++] = i;
    }
    if (count == 0 || RandomForStarters() % UNLOCKED_CHANCE != 0)
        return;
    while (count != 0)
    {
        i = RandomForStarters() % count;
        if (FindStarterMoves(pool[i], sKits[kit].type, sEvolutionSeed, &moves))
        {
            sStarterKits[sStarterCount] = kit;
            sStarters[sStarterCount++] = pool[i];
            return;
        }
        pool[i] = pool[--count];
    }
}

// One Pokémon of each type, or several of the only type that the challenge allows.
static void GenerateStarters(void)
{
    u32 i, j;
    u16 seed;
    u16 *pool = Alloc(MON_COUNT * sizeof(u16));

    // The random numbers are one long sequence, and starting at a slightly different point
    // of it leads to almost the same Pokémon. So jump to another part of it.
    seed = Random() ^ gMain.vblankCounter1;
    SeedRng(seed);
    sStarterSeed = IsDailyRun() ? sRunExtra.dailyDay * 4099 : seed; // The same ones all day
    sEvolutionSeed = RandomForStarters();
    sStarterCount = 0;
    if (sRun.challengeType != 0)
    {
        for (i = 0; i < 3; i++)
            AddUnlockedStarter(sRun.challengeType - 1, pool);
        for (i = 0; i < ARRAY_COUNT(sStarterStatTotals); i++)
            AddStarters(sRun.challengeType - 1, i, sMonoTypeLimits[i], pool);
    }
    else
    {
        for (i = 0; i < ARRAY_COUNT(sKits); i++)
        {
            j = sStarterCount + 1;
            AddUnlockedStarter(i, pool);
            AddStarters(i, 0, j, pool);
            AddStarters(i, 1, j, pool);
        }
    }
    Free(pool);
}

// The caught shiny Pokémon in the order of their numbers. The rules of a challenge do not apply to them.
// MON_NONE if there are not as many.
static u16 GetCaughtShiny(u32 index)
{
    u32 i;

    for (i = 1; i < MON_COUNT; i++)
    {
        if (i % 8 == 0 && sSave.dex[DEX_SHINY][i / 8] == 0)
            i += 7; // Quickly skips most of them
        else if (IsInDex(DEX_SHINY, i) && index-- == 0)
            return i;
    }
    return MON_NONE;
}

static u16 GetStarterChoice(u32 pos)
{
    return pos < sStarterCount ? sStarters[pos] : GetCaughtShiny(pos - sStarterCount);
}

// Returns FALSE for a Pokémon without fitting attacks.
static bool32 FindStarterKit(u32 pos, u8 *kit, struct StarterMoves *moves)
{
    u16 species = GetStarterChoice(pos);

    if (pos < sStarterCount)
    {
        *kit = sStarterKits[pos];
        return FindStarterMoves(species, sKits[*kit].type, sEvolutionSeed, moves);
    }
    if (sRun.challengeType != 0)
    {
        *kit = sRun.challengeType - 1;
        if (FindStarterMoves(species, sKits[*kit].type, sEvolutionSeed, moves))
            return TRUE;
    }
    return FindDexKit(species, kit) && FindStarterMoves(species, sKits[*kit].type, sEvolutionSeed, moves);
}

// The number of caught shiny Pokémon, and whether there is more to see above or below
static void PrintShinyCount(void)
{
    if (sShinyCount == 0)
        return;
    FillWindowPixelBuffer(WIN_SHINIES, PIXEL_FILL(COL_CLEAR));
    ConvertIntToDecimalStringN(StringCopy(gStringVar4, sText_Shinies), sShinyCount, STR_CONV_MODE_LEFT_ALIGN, 4);
    Print(WIN_SHINIES, 22, 1, sTextYellow, gStringVar4);
    if (sStarterTop != 0)
        Print(WIN_SHINIES, 2, 1, sTextYellow, sText_ArrowUp);
    if (sStarterTop + MAX_STARTERS < sStarterCount + sShinyCount)
        Print(WIN_SHINIES, 11, 1, sTextYellow, sText_ArrowDown);
    CopyWindowToVram(WIN_SHINIES, COPYWIN_GFX);
}

// The last evolution that the seed leads to
static u16 GetFinalForm(u16 species, u8 seed)
{
    while (GetNextForm(species, seed, &species) != 0)
        ;
    return species;
}

// The last evolution, if it has a mega evolution
static u16 GetMegaForm(u16 species, u8 seed)
{
    species = GetFinalForm(species, seed);
    return gInfinityMons[species].flags & MON_FLAG_MEGA ? species : MON_NONE;
}

// Whether the Pokémon can become more than one last evolution, like Kirlia
static bool32 HasSeveralFinalForms(u16 species)
{
    u32 count;

    while (TRUE)
    {
        for (count = 0; gInfinityMons[species].evolutions[count].target != MON_NONE; count++)
            ;
        if (count != 1)
            return count > 1;
        species = gInfinityMons[species].evolutions[0].target;
    }
}

// "SEL: Gallade", green if it can mega evolve. FALSE if there is only one last evolution.
static bool32 PrintFinalForm(u16 species, u32 x, u32 y)
{
    const u8 *color = GetMegaForm(species, sEvolutionSeed) != MON_NONE ? sTextGreen : sTextYellow;

    if (!HasSeveralFinalForms(species))
        return FALSE;
    StringCopy(StringCopy(gStringVar4, sText_FinalForm), gInfinityMons[GetFinalForm(species, sEvolutionSeed)].name);
    PrintShort(WIN_BOTTOM, x, y, 88, color, gStringVar4);
    return TRUE;
}

// SELECT switches to the next last evolution with which the Pokémon can still be played
static bool32 ChangeFinalForm(u16 species, bool32 (*canPlay)(void))
{
    u8 seed = sEvolutionSeed;
    u16 final = GetFinalForm(species, seed);
    u32 i;

    if (!HasSeveralFinalForms(species))
        return FALSE;
    for (i = 1; i < 256; i++)
    {
        sEvolutionSeed = seed + i;
        if (GetFinalForm(species, sEvolutionSeed) != final && canPlay())
            return TRUE;
    }
    sEvolutionSeed = seed;
    return FALSE;
}

static void DrawStarterInfo(void)
{
    const struct TypeKit *kit;
    struct StarterMoves moves;
    u8 kitId;
    u8 *str;
    bool32 canPlay = FindStarterKit(sCursorPos, &kitId, &moves);
    u32 tier = GetCaughtTier(GetStarterChoice(sCursorPos));

    kit = &sKits[kitId];
    CopyToWindowPixelBuffer(WIN_BOTTOM, sHudInfoGfx, sizeof(sHudInfoGfx), 0);
    Print(WIN_BOTTOM, 6, 1, sTextYellow, gInfinityMons[GetStarterChoice(sCursorPos)].name);
    PrintShinyCount();
    if (!canPlay)
    {
        Print(WIN_BOTTOM, 6, 13, sTextWhite, sText_DexNoAttacks);
        CopyWindowToVram(WIN_BOTTOM, COPYWIN_GFX);
        return;
    }
    str = StringCopy(gStringVar4, sText_Type);
    StringCopy(str, kit->name);
    Print(WIN_BOTTOM, 78, 1, sTextWhite, gStringVar4);
    str = StringCopy(gStringVar4, sText_Auto);
    StringCopy(str, gInfinityAttacks[moves.automatic].name);
    PrintShort(WIN_BOTTOM, 148, 1, 88, sTextWhite, gStringVar4);
    DrawButtonIcon(WIN_BOTTOM, 0, 6, 13);
    Print(WIN_BOTTOM, 21, 13, sTextWhite, gInfinityAttacks[moves.a[0]].name);
    if (tier != 0)
    {
        str = ConvertIntToDecimalStringN(StringCopy(gStringVar4, sText_ShinyTier), tier, STR_CONV_MODE_LEFT_ALIGN, 1);
        ConvertIntToDecimalStringN(StringCopy(str, sText_Luck), tier, STR_CONV_MODE_LEFT_ALIGN, 1);
        Print(WIN_BOTTOM, 148, 13, sTextGreen, gStringVar4);
    }
    DrawButtonIcon(WIN_BOTTOM, 1, 6, 26);
    Print(WIN_BOTTOM, 21, 26, sTextGray, sText_FromLevel);
    if (!PrintFinalForm(GetStarterChoice(sCursorPos), 148, 26)
     && GetMegaForm(GetStarterChoice(sCursorPos), sEvolutionSeed) != MON_NONE)
        Print(WIN_BOTTOM, 148, 26, sTextGreen, sText_CanMega);
    CopyWindowToVram(WIN_BOTTOM, COPYWIN_GFX);
}

static bool32 CanPlayStarterChoice(void)
{
    u8 kit;
    struct StarterMoves moves;

    return FindStarterKit(sCursorPos, &kit, &moves);
}

static void MoveStarterCursor(void)
{
    struct Sprite *sprite = &gSprites[sCursorSpriteId];

    sprite->x = ICONS_LEFT + (sCursorPos % STARTER_COLUMNS) * ICONS_WIDTH;
    sprite->y = 34 + ((sCursorPos - sStarterTop) / STARTER_COLUMNS) * 32;
}

static void CreateStarterIcons(void)
{
    u32 i;
    u16 species;
    s32 x, y;

    for (i = 0; i < MAX_STARTERS; i++)
    {
        sStarterSpriteIds[i] = MAX_SPRITES;
        sDexStarIds[i] = MAX_SPRITES;
        if (sStarterTop + i >= sStarterCount + sShinyCount)
            continue;
        species = GetStarterChoice(sStarterTop + i);
        x = ICONS_LEFT + (i % STARTER_COLUMNS) * ICONS_WIDTH;
        y = 32 + (i / STARTER_COLUMNS) * 32;
        sStarterSpriteIds[i] = CreateDexIcon(species, x, y);
        if (IsInDex(DEX_SHINY, species))
        {
            sDexStarIds[i] = CreateSprite(&sStatusTemplate, x + 11, y - 8, 0);
            gSprites[sDexStarIds[i]].oam.tileNum += ICON_SHINY + GetCaughtTier(species) - 1;
        }
    }
}

// Scrolls so that the cursor is in view. Returns whether other Pokémon are shown now.
static bool32 ScrollStarters(void)
{
    u32 oldTop = sStarterTop;

    if (sCursorPos < sStarterTop)
        sStarterTop = sCursorPos / STARTER_COLUMNS * STARTER_COLUMNS;
    else if (sCursorPos >= sStarterTop + MAX_STARTERS)
        sStarterTop = (sCursorPos / STARTER_COLUMNS + 1) * STARTER_COLUMNS - MAX_STARTERS;
    return sStarterTop != oldTop;
}

static bool32 IsChallenge(void)
{
    return sRun.challengeType != 0 || sRun.challengeRegion != REGION_ANY;
}

static u16 *GetBestFloor(void)
{
    if (IsDailyRun())
        return &sSave.dailyBest;
    if (sTimeMode == TIME_MODE_STOPWATCH)
        return &sSave.stopwatchBest[GetDifficulty()];
    if (sTimeMode == TIME_MODE_COUNTDOWN)
        return &sSave.countdownBest[GetDifficulty()];
    if (sBossRush)
        return &sSave.rushBest[GetDifficulty()];
    if (sRun.normalMode)
        return &sSave.normalBest[GetDifficulty()];
    if (sRun.starter != MON_NONE && !IsAllowedStarter(sRun.starter)) // A shiny Pokémon that does not match the challenge
        return &sSave.bestFloors[GetDifficulty()][0][REGION_ANY];
    return &sSave.bestFloors[GetDifficulty()][sRun.challengeType][sRun.challengeRegion];
}

// RECORD_MODE_COUNT for a challenge with own rules, which only has the best floor
static u32 GetRecordMode(void)
{
    if (IsDailyRun())
        return RECORD_DAILY;
    if (sTimeMode == TIME_MODE_STOPWATCH)
        return RECORD_STOPWATCH;
    if (sTimeMode == TIME_MODE_COUNTDOWN)
        return RECORD_COUNTDOWN;
    if (sBossRush)
        return RECORD_RUSH;
    if (sRun.normalMode)
        return RECORD_NORMAL;
    return IsChallenge() ? RECORD_MODE_COUNT : RECORD_ENDLESS;
}

static u32 GetPlayedTime(void)
{
    return sTimeMode == TIME_MODE_COUNTDOWN ? sCountdownPlayed : sRunTime;
}

// A new best floor also sets the time, unless there is already one of a victory.
static void UpdateBestFloor(void)
{
    u16 *best = GetBestFloor();
    u32 mode = GetRecordMode();
    u32 *time;

    if (sRun.floor <= *best)
        return;
    *best = sRun.floor;
    if (mode == RECORD_MODE_COUNT)
        return;
    time = &sSave.recordTimes[mode][GetDifficulty()];
    if (!(*time & RECORD_WON))
        *time = GetPlayedTime() == UNTIMED ? 0 : GetPlayedTime();
}

// After a victory. Returns whether it is a new record.
static bool32 UpdateBestTime(void)
{
    u32 *time = &sSave.recordTimes[GetRecordMode()][GetDifficulty()];

    if (sRunTime == UNTIMED || ((*time & RECORD_WON) && sRunTime >= (*time & ~RECORD_WON)))
        return FALSE;
    *time = sRunTime | RECORD_WON;
    return TRUE;
}

// Older saves only know the one in teraType.
static void MigrateTeraShards(void)
{
    if (sRunExtra.teraType != 0)
        sRunExtra2.teraShards |= 1 << (sRunExtra.teraType - 1);
}

// Whether the run is saved in this rest area. In the endless mode only once every CHECKPOINT_FLOORS.
// A rare portal can skip that floor, then it is the next rest area.
static bool32 IsCheckpoint(void)
{
    if (sTimeMode != TIME_MODE_NONE || sBossRush)
        return FALSE;
    return sRun.normalMode // Daily challenges as well
        || sRun.floor == sLastCheckpoint // Just saved, or continued from here
        || sRun.floor / CHECKPOINT_FLOORS > sLastCheckpoint / CHECKPOINT_FLOORS;
}

// The save stays after a defeat, until the next one.
static void SaveRun(void)
{
    sLastCheckpoint = sRun.floor;
    if (IsDailyRun()) // It does not replace the other one
    {
        sSave.dailyRun = sRun;
        sSave.dailyExtra = sRunExtra;
        sSave.dailyExtra2 = sRunExtra2;
        sSave.dailyTime = sRunTime;
    }
    else
    {
        sSave.run = sRun;
        sSave.runExtra = sRunExtra;
        sSave.runExtra2 = sRunExtra2;
        sSave.runTime = sRunTime;
        sSave.runDifficulty = GetDifficulty();
        sSave.hasRun = TRUE;
    }
    UpdateBestFloor();
    WriteSave();
}

static void ContinueDailyRun(void)
{
    sRun = sSave.dailyRun;
    sRunExtra = sSave.dailyExtra;
    sRunExtra2 = sSave.dailyExtra2;
    sRunTime = sSave.dailyTime != 0 ? sSave.dailyTime : UNTIMED;
    sLastCheckpoint = sRun.floor;
    MigrateTeraShards();
    sNewAchievements = 0;
    SeedRng(Random() ^ gMain.vblankCounter1);
}

static void ContinueRun(void)
{
    sRun = sSave.run;
    sRunExtra = sSave.runExtra;
    sRunExtra2 = sSave.runExtra2;
    sRunTime = sSave.runTime != 0 ? sSave.runTime : UNTIMED;
    sLastCheckpoint = sRun.floor;
    MigrateTeraShards();
    sNewAchievements = 0;
    sSave.settings[OPTION_DIFFICULTY] = sSave.runDifficulty;
    SeedRng(Random() ^ gMain.vblankCounter1);
}

// Also keeps the stardust that was found since the last rest area.
static void RecordFloor(void)
{
    UpdateBestFloor();
    WriteSave();
}

static u32 GetHelperCount(void)
{
    return 1 + sSave.upgrades[UPGRADE_HELPER];
}

static u8 *StringCopyStardust(const u8 *text)
{
    return ConvertIntToDecimalStringN(StringCopy(gStringVar4, text), sSave.stardust, STR_CONV_MODE_LEFT_ALIGN, 5);
}

static void PrintBestFloor(u8 windowId, u8 x, u8 y)
{
    u8 *str;

    if (sTimeMode == TIME_MODE_STOPWATCH && sSave.bestTimes[GetDifficulty()] != 0)
    {
        StringCopyTime(StringCopy(gStringVar4, sText_BestTime), sSave.bestTimes[GetDifficulty()]);
        Print(windowId, x, y, sTextYellow, gStringVar4);
        return;
    }
    if (*GetBestFloor() == 0)
        return;
    str = StringCopy(gStringVar4, sBossRush ? sText_RushBest : sText_Best);
    ConvertIntToDecimalStringN(str, *GetBestFloor(), STR_CONV_MODE_LEFT_ALIGN, 4);
    Print(windowId, x, y, sTextYellow, gStringVar4);
}

static void LeaveScreenTo(MainCallback nextScreen)
{
    BeginNormalPaletteFade(PALETTES_ALL, 1, 0, 16, RGB_BLACK);
    sNextScreen = nextScreen;
}

static void DrawHeader(const u8 *text)
{
    CopyToWindowPixelBuffer(WIN_TOP, sHudTopGfx, sizeof(sHudTopGfx), 0);
    FillWindowPixelRect(WIN_TOP, PIXEL_FILL(COL_GLOW), 0, 15, 240, 1);
    Print(WIN_TOP, 6, 1, sTextWhite, text);
}

static void DrawButtonHelp(u32 y, const u8 *textA, const u8 *colorA, const u8 *textB)
{
    DrawButtonIcon(WIN_BOTTOM, 0, 6, y);
    Print(WIN_BOTTOM, 21, y, colorA, textA);
    DrawButtonIcon(WIN_BOTTOM, 1, 78, y);
    Print(WIN_BOTTOM, 93, y, sTextWhite, textB);
}

static void CB2_InitStarterSelect(void)
{
    u8 *str;

    SetUpScreen(THEME_CRYSTAL, sStarterWindows, TRUE);
    sNextScreen = NULL;
    if (!sKeepStarters)
        GenerateStarters();
    sKeepStarters = FALSE;
    for (sShinyCount = 0; GetCaughtShiny(sShinyCount) != MON_NONE; sShinyCount++)
        ;
    if (sCursorPos >= sStarterCount + sShinyCount)
        sCursorPos = 0;
    sStarterTop = 0;
    sRun.starter = MON_NONE; // For the record in the header
    ScrollStarters();

    FreeDungeonPalettes();
    CreateFront(GetStarterChoice(sCursorPos));
    CreateStarterIcons();
    sCursorSpriteId = CreateSprite(&sCursorTemplate, 0, 0, 0);
    MoveStarterCursor();

    str = gStringVar4;
    if (IsChallenge())
    {
        str = StringCopy(str, sText_Challenge);
        StringCopyRules(str);
    }
    else
    {
        StringCopy(str, sText_ChooseStarter);
    }
    DrawHeader(gStringVar4);
    PrintBestFloor(WIN_TOP, 150, 1);
    PutWindowTilemap(WIN_TOP);
    PutWindowTilemap(WIN_BOTTOM);
    CopyWindowToVram(WIN_TOP, COPYWIN_GFX);
    if (sShinyCount != 0)
        PutWindowTilemap(WIN_SHINIES);
    DrawStarterInfo();
    CopyBgTilemapBufferToVram(0);

    PlaySongIfNew(MUS_INFINITY_SPACE);
    ShowScreen(CB2_StarterSelect);
}

// All of them once, in any order
static void ShuffleBosses(void)
{
    u32 i, pick;
    u8 boss;

    for (i = 0; i < BOSS_COUNT; i++)
        sRushOrder[i] = i;
    for (i = BOSS_COUNT - 1; i != 0; i--)
    {
        pick = Random() % (i + 1);
        boss = sRushOrder[i];
        sRushOrder[i] = sRushOrder[pick];
        sRushOrder[pick] = boss;
    }
}

static void StartRun(u16 starter, u8 kit)
{
    u8 type = sRun.challengeType;
    u8 region = sRun.challengeRegion;
    bool32 normalMode = sRun.normalMode;

    memset(&sRun, 0, sizeof(sRun));
    sRunExtra.fusion = MON_NONE;
    sRunExtra.splicers = 0;
    sRunExtra.megaRing = FALSE;
    sRunExtra.megaStone = FALSE;
    sRunExtra.mega = FALSE;
    sRunExtra.teraOrb = FALSE;
    sRunExtra.teraType = 0;
    sRunExtra.tera = FALSE;
    sRunExtra.teraOff = FALSE;
    sRunExtra.fusionMain = FALSE;
    memset(&sRunExtra2, 0, sizeof(sRunExtra2));
    memset(sEndedMegas, 0, sizeof(sEndedMegas));
    sLastCheckpoint = 0;
    sRun.normalMode = normalMode;
    sRun.challengeType = type;
    sRun.challengeRegion = region;
    sRun.kit = kit;
    sRun.starter = starter;
    sRun.species = starter;
    sRun.shiny = IsInDex(DEX_SHINY, starter);
    sRun.shinyTier = GetCaughtTier(starter);
    sRun.evolutionSeed = sEvolutionSeed;
    FindStarterMoves(sRun.starter, sKits[sRun.kit].type, sRun.evolutionSeed, &sRun.moves);
    SetLevel(START_LEVEL + sSave.upgrades[UPGRADE_LEVEL]);
    sRun.canChooseAttack = GetLevel() >= SPECIAL_B_LEVEL;
    sRun.floor = 1; // HP are filled up when the first floor loads
    if (sBossRush)
    {
        ShuffleBosses();
        sRun.floor = 0;
        sRun.area = AREA_REST;
    }
    sRunTime = sTimeMode == TIME_MODE_COUNTDOWN ? COUNTDOWN_START : 0;
    sCountdownPlayed = 0;
    sNewAchievements = 0;
    AddToDex(DEX_OWNED, starter);
}

static void CB2_StarterSelect(void)
{
    s32 pos = sCursorPos;
    u8 kit;
    struct StarterMoves moves;

    SetGpuReg(REG_OFFSET_BG2HOFS, gMain.vblankCounter1 >> 3);
    SetGpuReg(REG_OFFSET_BG2VOFS, 66); // Hides the large planet, which would distract from the Pokémon
    if (!gPaletteFade.active)
    {
        if (sNextScreen != NULL)
        {
            SetMainCallback2(sNextScreen);
            return;
        }

        if (JOY_REPEAT(DPAD_LEFT))
            pos--;
        else if (JOY_REPEAT(DPAD_RIGHT))
            pos++;
        else if (JOY_REPEAT(DPAD_UP))
            pos -= STARTER_COLUMNS;
        else if (JOY_REPEAT(DPAD_DOWN))
            pos += STARTER_COLUMNS;

        if (pos != sCursorPos && pos >= 0 && pos < sStarterCount + sShinyCount)
        {
            sCursorPos = pos;
            PlayInfinitySE(SE_SELECT);
            if (ScrollStarters())
            {
                DestroyDexIcons();
                CreateStarterIcons();
            }
            MoveStarterCursor();
            ShowFront(GetStarterChoice(sCursorPos));
            DrawStarterInfo();
        }
        else if (JOY_NEW(SELECT_BUTTON))
        {
            if (ChangeFinalForm(GetStarterChoice(sCursorPos), CanPlayStarterChoice))
            {
                PlayInfinitySE(SE_SELECT);
                DrawStarterInfo();
            }
        }
        else if (JOY_NEW(A_BUTTON))
        {
            if (FindStarterKit(sCursorPos, &kit, &moves))
            {
                PlayInfinityCry(GetStarterChoice(sCursorPos));
                StartRun(GetStarterChoice(sCursorPos), kit);
                LeaveScreenTo(CB2_InitFloor);
            }
            else
            {
                PlayInfinitySE(SE_FAILURE);
            }
        }
        else if (JOY_NEW(B_BUTTON))
        {
            PlayInfinitySE(SE_SELECT);
            LeaveScreenTo(IsChallenge() ? CB2_InitChallengeSelect : CB2_InitInfinityMenu);
        }
    }
    UpdateMonIconFrame(&gSprites[sStarterSpriteIds[sCursorPos - sStarterTop]]);
    RunScreen();
}

// ---------------------------------------------------------------------------
// Challenge select
// ---------------------------------------------------------------------------

#define MAX_PREVIEWS 6

// A name with a value that can be changed with left and right
static void DrawRule(u8 windowId, u32 y, bool32 selected, const u8 *name, const u8 *value)
{
    const u8 *arrowColor = selected ? sTextYellow : sTextGray;

    if (selected)
        Print(windowId, 8, y, sTextYellow, sText_Cursor);
    Print(windowId, 20, y, sTextWhite, name);
    Print(windowId, 100, y, arrowColor, sText_ArrowLeft);
    Print(windowId, 112 + GetStringCenterAlignXOffset(FONT_SMALL_NARROW, value, 64), y, sTextYellow, value);
    Print(windowId, 180, y, arrowColor, sText_ArrowRight);
}

// A challenge belongs to each day. Without a working clock, the next one comes after a victory.
static bool32 ReadDailyDay(struct SiiRtcInfo *rtc, u16 *day)
{
    RtcGetInfo(rtc);
    if (RtcGetErrorStatus() & RTC_ERR_FLAG_MASK)
    {
        *day = sSave.dailyCount + 1;
        return FALSE;
    }
    *day = RtcGetDayCount(rtc);
    return TRUE;
}

// The rules only depend on the day. Two days in a row never have the same condition or difficulty.
static void SetUpDailyChallenge(u16 day)
{
    if (sSave.dailyDay != day)
    {
        sSave.dailyDay = day;
        sSave.dailyBest = 0;
        memset(sSave.recordTimes[RECORD_DAILY], 0, sizeof(sSave.recordTimes[RECORD_DAILY]));
        memset(&sSave.dailyRun, 0, sizeof(sSave.dailyRun));
    }
    memset(&sRunExtra, 0, sizeof(sRunExtra));
    sRunExtra.dailyDay = day;
    sRunExtra.dailyDifficulty = day % DIFFICULTY_COUNT;
    sRunExtra.dailyCondition = day % CONDITION_COUNT;
    sRunExtra.dailyGoal = sDailyGoals[sRunExtra.dailyDifficulty];
    sRun.normalMode = TRUE;
    sRun.starter = MON_NONE;
    sRun.challengeType = 0;
    sRun.challengeRegion = REGION_ANY;
    if (day % 5 != 2)
        sRun.challengeType = day * 7 % ARRAY_COUNT(sKits) + 1;
    if (day % 5 == 2 || day % 5 == 4)
        sRun.challengeRegion = day * 3 % (REGION_COUNT - 1) + 1;
    GenerateStarters();
    if (sStarterCount < DAILY_MIN_STARTERS) // Too few have this type and come from this region
    {
        sRun.challengeRegion = REGION_ANY;
        GenerateStarters();
    }
}

static u8 *StringCopyRules(u8 *str)
{
    if (sRun.challengeType != 0)
        str = StringCopy(str, sKits[sRun.challengeType - 1].name);
    if (sRun.challengeType != 0 && sRun.challengeRegion != REGION_ANY)
        str = StringCopy(str, sText_Comma);
    if (sRun.challengeRegion != REGION_ANY)
        str = StringCopy(str, sRegionNames[sRun.challengeRegion]);
    return str;
}

static void DrawDailyChallenge(void)
{
    u32 difficulty = sRunExtra.dailyDifficulty;
    u8 *str;

    CopyToWindowPixelBuffer(WIN_CHALLENGE, sHudMenuGfx, sizeof(sHudMenuGfx), 0);
    StringCopyRules(StringCopy(gStringVar4, sText_DailyStarters));
    Print(WIN_CHALLENGE, 8, 2, sTextWhite, gStringVar4);
    StringCopy(StringCopy(gStringVar4, sText_DailyDifficulty), sDifficulties[difficulty]);
    Print(WIN_CHALLENGE, 8, 12, sTextWhite, gStringVar4);
    str = ConvertIntToDecimalStringN(StringCopy(gStringVar4, sText_DailyGoal), sRunExtra.dailyGoal, STR_CONV_MODE_LEFT_ALIGN, 2);
    str = ConvertIntToDecimalStringN(StringCopy(str, sText_DailyReward), sDailyStardust[difficulty], STR_CONV_MODE_LEFT_ALIGN, 4);
    StringCopy(str, sText_DailyStardust);
    Print(WIN_CHALLENGE, 8, 22, sTextWhite, gStringVar4);
    Print(WIN_CHALLENGE, 8, 33, sTextYellow, sConditions[sRunExtra.dailyCondition].name);
    CopyWindowToVram(WIN_CHALLENGE, COPYWIN_GFX);

    CopyToWindowPixelBuffer(WIN_BOTTOM, sHudInfoGfx, sizeof(sHudInfoGfx), 0);
    Print(WIN_BOTTOM, 6, 1, sTextYellow, sConditions[sRunExtra.dailyCondition].help);
    if (sSave.dailyDone == sRunExtra.dailyDay)
    {
        Print(WIN_BOTTOM, 6, 13, sTextGreen, sText_DailyDone);
    }
    else if (sSave.dailyBest != 0)
    {
        ConvertIntToDecimalStringN(StringCopy(gStringVar4, sText_DailyBest), sSave.dailyBest, STR_CONV_MODE_LEFT_ALIGN, 2);
        Print(WIN_BOTTOM, 6, 13, sTextWhite, gStringVar4);
    }
    else
    {
        Print(WIN_BOTTOM, 6, 13, sTextWhite, sText_DailyOpen);
    }
    Print(WIN_BOTTOM, 128, 13, sSave.victories != 0 ? sTextWhite : sTextGray, sText_ToRules);
    if (sSave.dailyRun.species != MON_NONE)
    {
        DrawButtonHelp(26, sText_DailyContinue, sTextWhite, sText_Back);
        Print(WIN_BOTTOM, 128, 26, sTextWhite, sText_DailyNew);
    }
    else
    {
        DrawButtonHelp(26, sText_Continue, sTextWhite, sText_Back);
    }
    CopyWindowToVram(WIN_BOTTOM, COPYWIN_GFX);
}

static void DrawChallenge(void)
{
    CopyToWindowPixelBuffer(WIN_CHALLENGE, sHudMenuGfx, sizeof(sHudMenuGfx), 0);
    DrawRule(WIN_CHALLENGE, 5, sChallengeRow == 0, sText_RuleType,
             sRun.challengeType == 0 ? sText_Any : sKits[sRun.challengeType - 1].name);
    DrawRule(WIN_CHALLENGE, 20, sChallengeRow == 1, sText_RuleRegion, sRegionNames[sRun.challengeRegion]);
    FillWindowPixelRect(WIN_CHALLENGE, PIXEL_FILL(COL_GLOW), 8, 37, 192, 1);
    if (sStarterCount != 0)
    {
        ConvertIntToDecimalStringN(StringCopy(gStringVar4, sText_PossibleStarters), sStarterCount,
                                   STR_CONV_MODE_LEFT_ALIGN, 2);
        Print(WIN_CHALLENGE, 8, 39, sTextWhite, gStringVar4);
    }
    else
    {
        Print(WIN_CHALLENGE, 8, 39, sTextYellow, sText_NoStarters);
    }
    CopyWindowToVram(WIN_CHALLENGE, COPYWIN_GFX);

    CopyToWindowPixelBuffer(WIN_BOTTOM, sHudInfoGfx, sizeof(sHudInfoGfx), 0);
    Print(WIN_BOTTOM, 6, 1, sTextWhite, sText_RuleHelp);
    Print(WIN_BOTTOM, 6, 13, sTextWhite, sText_ToDaily);
    DrawButtonHelp(26, sText_Continue, sStarterCount != 0 ? sTextWhite : sTextGray, sText_Back);
    PrintBestFloor(WIN_BOTTOM, 150, 26);
    CopyWindowToVram(WIN_BOTTOM, COPYWIN_GFX);
}

static void CreatePreviews(void)
{
    u32 i;

    for (i = 0; i < MAX_PREVIEWS && i < sStarterCount; i++)
    {
        sStarterSpriteIds[i] = CreateInfinityMonIcon(sStarters[i], SpriteCB_MonIcon, 40 + i * 32, 84, 1);
        gSprites[sStarterSpriteIds[i]].oam.priority = 0; // In front of the window
    }
}

static void ChangeChallengeRule(s32 change)
{
    u32 i;

    for (i = 0; i < MAX_PREVIEWS && i < sStarterCount; i++)
        FreeAndDestroyMonIconSprite(&gSprites[sStarterSpriteIds[i]]);
    if (sChallengeRow == 0)
        sRun.challengeType = (sRun.challengeType + TYPE_CHOICES + change) % TYPE_CHOICES;
    else
        sRun.challengeRegion = (sRun.challengeRegion + REGION_COUNT + change) % REGION_COUNT;
    GenerateStarters();
    CreatePreviews();
    DrawChallenge();
}

static void SetOwnRules(void)
{
    memset(&sRunExtra, 0, sizeof(sRunExtra));
    sRun.normalMode = FALSE;
    sRun.starter = MON_NONE;
    sRun.challengeType = 1;
    sRun.challengeRegion = REGION_ANY;
    sChallengeRow = 0;
}

static void CB2_InitChallengeSelect(void)
{
    struct SiiRtcInfo rtc;
    u16 day;
    bool32 hasClock;
    u8 *str;

    SetUpScreen(THEME_CRYSTAL, sChallengeWindows, TRUE);
    sNextScreen = NULL;
    if (sDailyPage)
    {
        hasClock = ReadDailyDay(&rtc, &day);
        SetUpDailyChallenge(day);
        str = StringCopy(gStringVar4, sText_Daily);
        if (hasClock)
        {
            str = ConvertIntToDecimalStringN(str, ConvertBcdToBinary(rtc.day), STR_CONV_MODE_LEFT_ALIGN, 2);
            str = ConvertIntToDecimalStringN(StringCopy(str, sText_Dot), ConvertBcdToBinary(rtc.month), STR_CONV_MODE_LEFT_ALIGN, 2);
            ConvertIntToDecimalStringN(StringCopy(str, sText_DailyYear), ConvertBcdToBinary(rtc.year), STR_CONV_MODE_LEADING_ZEROS, 2);
        }
        else
        {
            ConvertIntToDecimalStringN(StringCopy(str, sText_DailyNumber), day, STR_CONV_MODE_LEFT_ALIGN, 5);
        }
    }
    else
    {
        GenerateStarters();
        StringCopy(StringCopy(gStringVar4, sText_Challenge), sText_ChooseRules);
    }
    CreatePreviews();
    DrawHeader(gStringVar4);
    CopyWindowToVram(WIN_TOP, COPYWIN_GFX);
    if (sDailyPage)
        DrawDailyChallenge();
    else
        DrawChallenge();
    PutWindowTilemap(WIN_TOP);
    PutWindowTilemap(WIN_BOTTOM);
    PutWindowTilemap(WIN_CHALLENGE);
    CopyBgTilemapBufferToVram(0);

    PlaySongIfNew(MUS_INFINITY_SPACE);
    ShowScreen(CB2_ChallengeSelect);
}

static void CB2_ChallengeSelect(void)
{
    SetGpuReg(REG_OFFSET_BG2HOFS, gMain.vblankCounter1 >> 3);
    SetGpuReg(REG_OFFSET_BG2VOFS, 66);
    if (!gPaletteFade.active)
    {
        if (sNextScreen != NULL)
        {
            SetMainCallback2(sNextScreen);
            return;
        }

        if (JOY_NEW(SELECT_BUTTON))
        {
            if (sDailyPage && sSave.victories == 0) // Challenges with other rules are endless
            {
                PlayInfinitySE(SE_FAILURE);
            }
            else
            {
                PlayInfinitySE(SE_SELECT);
                sDailyPage ^= TRUE;
                SetOwnRules();
                LeaveScreenTo(CB2_InitChallengeSelect);
            }
        }
        else if (sDailyPage && sSave.dailyRun.species != MON_NONE && JOY_NEW(A_BUTTON))
        {
            PlayInfinitySE(SE_M_SWIFT);
            ContinueDailyRun();
            LeaveScreenTo(CB2_InitFloor);
        }
        else if (!sDailyPage && JOY_NEW(DPAD_UP | DPAD_DOWN))
        {
            PlayInfinitySE(SE_SELECT);
            sChallengeRow ^= 1;
            DrawChallenge();
        }
        else if (!sDailyPage && JOY_REPEAT(DPAD_LEFT | DPAD_RIGHT))
        {
            PlayInfinitySE(SE_SELECT);
            ChangeChallengeRule(JOY_REPEAT(DPAD_LEFT) ? -1 : 1);
        }
        else if (JOY_NEW(A_BUTTON) || (sDailyPage && JOY_NEW(START_BUTTON)))
        {
            if (sStarterCount != 0)
            {
                PlayInfinitySE(SE_SELECT);
                sKeepStarters = TRUE;
                sCursorPos = 0;
                LeaveScreenTo(CB2_InitStarterSelect);
            }
            else
            {
                PlayInfinitySE(SE_FAILURE);
            }
        }
        else if (JOY_NEW(B_BUTTON))
        {
            PlayInfinitySE(SE_SELECT);
            LeaveScreenTo(CB2_InitInfinityMenu);
        }
    }
    RunScreen();
}

// ---------------------------------------------------------------------------
// Options
// ---------------------------------------------------------------------------

static void DrawOptions(void)
{
    const struct Option *option;
    u32 i, y;
    bool32 selected;

    CopyToWindowPixelBuffer(WIN_OPTIONS, sHudOptionsGfx, sizeof(sHudOptionsGfx), 0);
    for (i = 0; i < OPTION_COUNT; i++)
    {
        option = &sOptions[i];
        y = 1 + i * 9;
        selected = sOptionRow == i;
        if (i < SETTING_COUNT)
        {
            DrawRule(WIN_OPTIONS, y, selected, option->name, option->values[GetSetting(i)]);
            continue;
        }
        if (selected)
            Print(WIN_OPTIONS, 8, y, sTextYellow, sText_Cursor);
        Print(WIN_OPTIONS, 20, y, sTextWhite, option->name);
        if (selected && sDeleteStep != 0)
            Print(WIN_OPTIONS, 118, y, sDeleteStep == 1 ? sTextYellow : sTextGreen,
                  sDeleteStep == 1 ? sText_ReallyDelete : sText_Deleted);
    }
    CopyWindowToVram(WIN_OPTIONS, COPYWIN_GFX);

    CopyToWindowPixelBuffer(WIN_BOTTOM, sHudInfoGfx, 30 * 4 * TILE_SIZE_4BPP, 0);
    Print(WIN_BOTTOM, 6, 3, sTextWhite, sOptions[sOptionRow].help);
    DrawButtonHelp(18, sText_Change, sTextWhite, sText_Back);
    CopyWindowToVram(WIN_BOTTOM, COPYWIN_GFX);
}

static void ChangeOption(s32 change)
{
    const struct Option *option = &sOptions[sOptionRow];
    u8 *value = GetSettingPointer(sOptionRow);

    *value = (*value + option->valueCount + change) % option->valueCount;
    if (sOptionRow == OPTION_MUSIC) // Full volume is only set here
        m4aMPlayVolumeControl(&gMPlayInfo_BGM, TRACKS_ALL, sMusicVolumes[*value]);
    else if (sOptionRow == OPTION_SPEAKERS)
        SetPokemonCryStereo(*value);
}

static void CB2_InitOptions(void)
{
    SetUpScreen(THEME_CRYSTAL, sOptionWindows, TRUE);
    sNextScreen = NULL;
    sOptionRow = 0;
    sDeleteStep = 0;
    DrawHeader(sMenu_Options);
    CopyWindowToVram(WIN_TOP, COPYWIN_GFX);
    DrawOptions();
    PutWindowTilemap(WIN_TOP);
    PutWindowTilemap(WIN_BOTTOM);
    PutWindowTilemap(WIN_OPTIONS);
    CopyBgTilemapBufferToVram(0);
    ShowScreen(CB2_Options);
}

static void CB2_Options(void)
{
    SetGpuReg(REG_OFFSET_BG2HOFS, gMain.vblankCounter1 >> 3);
    SetGpuReg(REG_OFFSET_BG2VOFS, 66);
    if (!gPaletteFade.active)
    {
        if (sNextScreen != NULL)
        {
            WriteSave();
            SetMainCallback2(sNextScreen);
            return;
        }

        if (JOY_NEW(DPAD_UP | DPAD_DOWN))
        {
            sOptionRow = (sOptionRow + (JOY_NEW(DPAD_UP) ? OPTION_COUNT - 1 : 1)) % OPTION_COUNT;
            sDeleteStep = 0;
            PlayInfinitySE(SE_SELECT);
            DrawOptions();
        }
        else if (sOptionRow >= SETTING_COUNT)
        {
            if (JOY_NEW(A_BUTTON) && sDeleteStep < 2)
            {
                if (++sDeleteStep == 2 && sOptionRow == OPTION_RESET)
                {
                    ResetSave();
                }
                else if (sDeleteStep == 2) // Written when the player leaves the screen
                {
                    memset(sSave.bestFloors, 0, sizeof(sSave.bestFloors));
                    memset(sSave.normalBest, 0, sizeof(sSave.normalBest));
                    memset(sSave.bestTimes, 0, sizeof(sSave.bestTimes));
                    memset(sSave.stopwatchBest, 0, sizeof(sSave.stopwatchBest));
                    memset(sSave.countdownBest, 0, sizeof(sSave.countdownBest));
                    memset(sSave.rushBest, 0, sizeof(sSave.rushBest));
                    memset(sSave.recordTimes, 0, sizeof(sSave.recordTimes));
                }
                PlayInfinitySE(sDeleteStep == 2 ? SE_SUCCESS : SE_SELECT);
                DrawOptions();
            }
        }
        else if (JOY_NEW(DPAD_LEFT | DPAD_RIGHT | A_BUTTON))
        {
            ChangeOption(JOY_NEW(DPAD_LEFT) ? -1 : 1);
            PlayInfinitySE(SE_SELECT);
            DrawOptions();
        }

        if (JOY_NEW(B_BUTTON))
        {
            PlayInfinitySE(SE_SELECT);
            LeaveScreenTo(CB2_InitInfinityMenu);
        }
    }
    RunScreen();
}

// ---------------------------------------------------------------------------
// Records
// ---------------------------------------------------------------------------

#define RECORD_ROWS    7
#define RECORD_COLUMNS 4

static u32 GetModeBestFloor(u32 mode, u32 difficulty)
{
    switch (mode)
    {
    case RECORD_NORMAL:
        return sSave.normalBest[difficulty];
    case RECORD_ENDLESS:
        return sSave.bestFloors[difficulty][0][REGION_ANY];
    case RECORD_DAILY:
        return sSave.dailyBest;
    case RECORD_STOPWATCH:
        return sSave.stopwatchBest[difficulty];
    case RECORD_COUNTDOWN:
        return sSave.countdownBest[difficulty];
    default:
        return sSave.rushBest[difficulty];
    }
}

static void DrawRecordModes(void)
{
    u32 i, y, floor, time, difficulty;

    Print(WIN_OPTIONS, 8, 1, sTextYellow, sText_RecordMode);
    Print(WIN_OPTIONS, 96, 1, sTextYellow, sText_RecordFloor);
    Print(WIN_OPTIONS, 200 - GetStringWidth(FONT_SMALL_NARROW, sText_RecordTime, 0), 1, sTextYellow, sText_RecordTime);
    for (i = 0; i < RECORD_MODE_COUNT; i++)
    {
        y = 17 + i * 12;
        difficulty = i == RECORD_DAILY ? sSave.dailyDay % DIFFICULTY_COUNT : sRecordDifficulty; // The day decides
        floor = GetModeBestFloor(i, difficulty);
        time = sSave.recordTimes[i][difficulty];
        if (i == RECORD_STOPWATCH && sSave.bestTimes[difficulty] != 0) // Older than recordTimes
            time = sSave.bestTimes[difficulty] | RECORD_WON;
        Print(WIN_OPTIONS, 8, y, sTextWhite, sRecordNames[i]);
        if (time & RECORD_WON)
            StringCopy(gStringVar4, sText_RecordWon);
        else if (floor != 0)
            ConvertIntToDecimalStringN(StringCopy(gStringVar4, i == RECORD_RUSH ? sText_RushBoss : sText_Floor), floor,
                                       STR_CONV_MODE_LEFT_ALIGN, 4);
        else
            StringCopy(gStringVar4, sText_NoRecord);
        Print(WIN_OPTIONS, 96, y, floor != 0 ? sTextGreen : sTextGray, gStringVar4);
        if (time != 0)
            StringCopyTime(gStringVar4, time & ~RECORD_WON);
        else
            StringCopy(gStringVar4, sText_NoRecord);
        Print(WIN_OPTIONS, 200 - GetStringWidth(FONT_SMALL_NARROW, gStringVar4, 0), y, time != 0 ? sTextGreen : sTextGray, gStringVar4);
    }
}

// The endless mode with each type and region of the starter
static void DrawRecordTypes(void)
{
    u32 i, column, type, y, floor;

    for (column = 0; column < RECORD_COLUMNS; column++)
        Print(WIN_OPTIONS, 72 + column * 32, 1, sTextYellow, sRegionNames[sRecordRegion + column]);
    if (sRecordRegion != 0)
        Print(WIN_OPTIONS, 62, 1, sTextYellow, sText_ArrowLeft);
    if (sRecordRegion != REGION_COUNT - RECORD_COLUMNS)
        Print(WIN_OPTIONS, 198, 1, sTextYellow, sText_ArrowRight);
    for (i = 0; i < RECORD_ROWS; i++)
    {
        type = sRecordRow + i;
        y = 15 + i * 11;
        Print(WIN_OPTIONS, 8, y, sTextWhite, type == 0 ? sText_AllTypes : sKits[type - 1].name);
        for (column = 0; column < RECORD_COLUMNS; column++)
        {
            floor = sSave.bestFloors[sRecordDifficulty][type][sRecordRegion + column];
            if (floor != 0)
                ConvertIntToDecimalStringN(gStringVar4, floor, STR_CONV_MODE_LEFT_ALIGN, 4);
            else
                StringCopy(gStringVar4, sText_NoRecord);
            Print(WIN_OPTIONS, 72 + column * 32, y, floor != 0 ? sTextGreen : sTextGray, gStringVar4);
        }
    }
    if (sRecordRow != 0)
        Print(WIN_OPTIONS, 196, 16, sTextYellow, sText_ArrowUp);
    if (sRecordRow != TYPE_CHOICES - RECORD_ROWS)
        Print(WIN_OPTIONS, 196, 80, sTextYellow, sText_ArrowDown);
}

static void DrawRecords(void)
{
    CopyToWindowPixelBuffer(WIN_OPTIONS, sHudOptionsGfx, sizeof(sHudOptionsGfx), 0);
    if (sRecordTypes)
        DrawRecordTypes();
    else
        DrawRecordModes();
    FillWindowPixelRect(WIN_OPTIONS, PIXEL_FILL(COL_GLOW), 8, 14, 192, 1);
    CopyWindowToVram(WIN_OPTIONS, COPYWIN_GFX);

    DrawHeader(sMenu_Records);
    Print(WIN_TOP, 232 - GetStringWidth(FONT_SMALL_NARROW, sDifficulties[sRecordDifficulty], 0), 1,
          sTextYellow, sDifficulties[sRecordDifficulty]);
    CopyWindowToVram(WIN_TOP, COPYWIN_GFX);

    CopyToWindowPixelBuffer(WIN_BOTTOM, sHudInfoGfx, 30 * 4 * TILE_SIZE_4BPP, 0);
    Print(WIN_BOTTOM, 6, 3, sTextWhite, sRecordTypes ? sText_RecordsHelp : sText_RecordTimesHelp);
    DrawButtonIcon(WIN_BOTTOM, 0, 6, 18);
    Print(WIN_BOTTOM, 21, 18, sTextWhite, sText_ChangeDifficulty);
    DrawButtonIcon(WIN_BOTTOM, 1, 100, 18);
    Print(WIN_BOTTOM, 115, 18, sTextWhite, sText_Back);
    Print(WIN_BOTTOM, 170, 18, sTextYellow, sRecordTypes ? sText_RecordPageModes : sText_RecordPageTypes);
    CopyWindowToVram(WIN_BOTTOM, COPYWIN_GFX);
}

static void CB2_InitRecords(void)
{
    SetUpScreen(THEME_CRYSTAL, sOptionWindows, TRUE);
    sNextScreen = NULL;
    sRecordTypes = FALSE;
    sRecordRow = 0;
    sRecordRegion = 0;
    sRecordDifficulty = GetSetting(OPTION_DIFFICULTY);
    DrawRecords();
    PutWindowTilemap(WIN_TOP);
    PutWindowTilemap(WIN_BOTTOM);
    PutWindowTilemap(WIN_OPTIONS);
    CopyBgTilemapBufferToVram(0);
    ShowScreen(CB2_Records);
}

static void CB2_Records(void)
{
    u32 oldRow = sRecordRow;
    u32 oldRegion = sRecordRegion;
    u32 oldDifficulty = sRecordDifficulty;
    u32 oldTypes = sRecordTypes;

    SetGpuReg(REG_OFFSET_BG2HOFS, gMain.vblankCounter1 >> 3);
    SetGpuReg(REG_OFFSET_BG2VOFS, 66);
    if (!gPaletteFade.active)
    {
        if (sNextScreen != NULL)
        {
            SetMainCallback2(sNextScreen);
            return;
        }

        if (JOY_NEW(L_BUTTON | R_BUTTON))
            sRecordTypes = !sRecordTypes;
        else if (JOY_NEW(A_BUTTON))
            sRecordDifficulty = (sRecordDifficulty + 1) % DIFFICULTY_COUNT;
        else if (!sRecordTypes)
            ;
        else if (JOY_REPEAT(DPAD_UP) && sRecordRow != 0)
            sRecordRow--;
        else if (JOY_REPEAT(DPAD_DOWN) && sRecordRow < TYPE_CHOICES - RECORD_ROWS)
            sRecordRow++;
        else if (JOY_REPEAT(DPAD_LEFT) && sRecordRegion != 0)
            sRecordRegion--;
        else if (JOY_REPEAT(DPAD_RIGHT) && sRecordRegion < REGION_COUNT - RECORD_COLUMNS)
            sRecordRegion++;

        if (sRecordRow != oldRow || sRecordRegion != oldRegion || sRecordDifficulty != oldDifficulty
         || sRecordTypes != oldTypes)
        {
            PlayInfinitySE(SE_SELECT);
            DrawRecords();
        }
        else if (JOY_NEW(B_BUTTON))
        {
            PlayInfinitySE(SE_SELECT);
            LeaveScreenTo(CB2_InitInfinityMenu);
        }
    }
    RunScreen();
}

// ---------------------------------------------------------------------------
// Upgrades
// ---------------------------------------------------------------------------

static u32 GetUpgradePrice(u32 upgrade)
{
    return sUpgrades[upgrade].price * (sSave.upgrades[upgrade] + 1);
}

static void DrawUpgrades(void)
{
    const struct Upgrade *upgrade;
    const u8 *color;
    u32 i, y, level;
    u8 *str;

    CopyToWindowPixelBuffer(WIN_OPTIONS, sHudOptionsGfx, sizeof(sHudOptionsGfx), 0);
    for (i = 0; i < UPGRADE_COUNT; i++)
    {
        upgrade = &sUpgrades[i];
        level = sSave.upgrades[i];
        y = 4 + i * 12;
        if (sUpgradeRow == i)
            Print(WIN_OPTIONS, 8, y, sTextYellow, sText_Cursor);
        Print(WIN_OPTIONS, 20, y, sTextWhite, upgrade->name);
        str = ConvertIntToDecimalStringN(gStringVar4, level, STR_CONV_MODE_LEFT_ALIGN, 1);
        str = StringCopy(str, sText_Slash);
        ConvertIntToDecimalStringN(str, upgrade->maxLevel, STR_CONV_MODE_LEFT_ALIGN, 1);
        Print(WIN_OPTIONS, 116, y, level != 0 ? sTextGreen : sTextGray, gStringVar4);
        if (level < upgrade->maxLevel)
        {
            ConvertIntToDecimalStringN(gStringVar4, GetUpgradePrice(i), STR_CONV_MODE_LEFT_ALIGN, 5);
            color = GetUpgradePrice(i) <= sSave.stardust ? sTextYellow : sTextGray;
        }
        else
        {
            StringCopy(gStringVar4, sText_Full);
            color = sTextGreen;
        }
        Print(WIN_OPTIONS, 192 - GetStringWidth(FONT_SMALL_NARROW, gStringVar4, 0), y, color, gStringVar4);
    }
    CopyWindowToVram(WIN_OPTIONS, COPYWIN_GFX);

    DrawHeader(sMenu_Upgrades);
    StringCopyStardust(sText_Stardust);
    Print(WIN_TOP, 232 - GetStringWidth(FONT_SMALL_NARROW, gStringVar4, 0), 1, sTextYellow, gStringVar4);
    CopyWindowToVram(WIN_TOP, COPYWIN_GFX);

    CopyToWindowPixelBuffer(WIN_BOTTOM, sHudInfoGfx, 30 * 4 * TILE_SIZE_4BPP, 0);
    Print(WIN_BOTTOM, 6, 3, sTextWhite, sUpgrades[sUpgradeRow].help);
    DrawButtonHelp(18, sText_Buy, sTextWhite, sText_Back);
    CopyWindowToVram(WIN_BOTTOM, COPYWIN_GFX);
}

static void CB2_InitUpgrades(void)
{
    SetUpScreen(THEME_CRYSTAL, sOptionWindows, TRUE);
    sNextScreen = NULL;
    sUpgradeRow = 0;
    DrawUpgrades();
    PutWindowTilemap(WIN_TOP);
    PutWindowTilemap(WIN_BOTTOM);
    PutWindowTilemap(WIN_OPTIONS);
    CopyBgTilemapBufferToVram(0);
    ShowScreen(CB2_Upgrades);
}

static void CB2_Upgrades(void)
{
    SetGpuReg(REG_OFFSET_BG2HOFS, gMain.vblankCounter1 >> 3);
    SetGpuReg(REG_OFFSET_BG2VOFS, 66);
    if (!gPaletteFade.active)
    {
        if (sNextScreen != NULL)
        {
            WriteSave();
            SetMainCallback2(sNextScreen);
            return;
        }

        if (JOY_NEW(DPAD_UP | DPAD_DOWN))
        {
            sUpgradeRow = (sUpgradeRow + (JOY_NEW(DPAD_UP) ? UPGRADE_COUNT - 1 : 1)) % UPGRADE_COUNT;
            PlayInfinitySE(SE_SELECT);
            DrawUpgrades();
        }
        else if (JOY_NEW(A_BUTTON))
        {
            if (sSave.upgrades[sUpgradeRow] < sUpgrades[sUpgradeRow].maxLevel && GetUpgradePrice(sUpgradeRow) <= sSave.stardust)
            {
                sSave.stardust -= GetUpgradePrice(sUpgradeRow);
                sSave.upgrades[sUpgradeRow]++;
                PlayInfinitySE(SE_SUCCESS);
                DrawUpgrades();
            }
            else
            {
                PlayInfinitySE(SE_FAILURE);
            }
        }
        else if (JOY_NEW(B_BUTTON))
        {
            PlayInfinitySE(SE_SELECT);
            LeaveScreenTo(CB2_InitInfinityMenu);
        }
    }
    RunScreen();
}

// ---------------------------------------------------------------------------
// Achievements
// ---------------------------------------------------------------------------

#define ACHIEVEMENT_ROWS 7

static u32 CountAchievements(void)
{
    u32 i;
    u32 count = 0;

    for (i = 0; i < ACHIEVEMENT_COUNT; i++)
        count += (sSave.achievements >> i) & 1;
    return count;
}

static void PrintHeaderCount(u32 count, u32 total)
{
    u8 *str = ConvertIntToDecimalStringN(gStringVar4, count, STR_CONV_MODE_LEFT_ALIGN, 4);

    str = StringCopy(str, sText_Slash);
    ConvertIntToDecimalStringN(str, total, STR_CONV_MODE_LEFT_ALIGN, 4);
    Print(WIN_TOP, 232 - GetStringWidth(FONT_SMALL_NARROW, gStringVar4, 0), 1, sTextYellow, gStringVar4);
}

static void DrawAchievements(void)
{
    u32 i, id, y;
    bool32 unlocked;

    CopyToWindowPixelBuffer(WIN_OPTIONS, sHudOptionsGfx, sizeof(sHudOptionsGfx), 0);
    for (i = 0; i < ACHIEVEMENT_ROWS; i++)
    {
        id = sAchievementTop + i;
        y = 4 + i * 12;
        unlocked = (sSave.achievements >> id) & 1;
        if (sAchievementRow == id)
            Print(WIN_OPTIONS, 8, y, sTextYellow, sText_Cursor);
        Print(WIN_OPTIONS, 20, y, unlocked ? sTextGreen : sTextWhite, sAchievements[id].name);
        if (unlocked)
            StringCopy(gStringVar4, sText_Done);
        else
            ConvertIntToDecimalStringN(StringCopy(gStringVar4, sText_Plus), sAchievements[id].stardust, STR_CONV_MODE_LEFT_ALIGN, 4);
        Print(WIN_OPTIONS, 184 - GetStringWidth(FONT_SMALL_NARROW, gStringVar4, 0), y, unlocked ? sTextGreen : sTextYellow, gStringVar4);
    }
    if (sAchievementTop != 0)
        Print(WIN_OPTIONS, 194, 4, sTextYellow, sText_ArrowUp);
    if (sAchievementTop != ACHIEVEMENT_COUNT - ACHIEVEMENT_ROWS)
        Print(WIN_OPTIONS, 194, 76, sTextYellow, sText_ArrowDown);
    CopyWindowToVram(WIN_OPTIONS, COPYWIN_GFX);

    CopyToWindowPixelBuffer(WIN_BOTTOM, sHudInfoGfx, 30 * 4 * TILE_SIZE_4BPP, 0);
    Print(WIN_BOTTOM, 6, 3, sTextWhite, sAchievements[sAchievementRow].help);
    DrawButtonIcon(WIN_BOTTOM, 1, 6, 18);
    Print(WIN_BOTTOM, 21, 18, sTextWhite, sText_Back);
    CopyWindowToVram(WIN_BOTTOM, COPYWIN_GFX);
}

static void CB2_InitAchievements(void)
{
    SetUpScreen(THEME_CRYSTAL, sOptionWindows, TRUE);
    sNextScreen = NULL;
    sAchievementRow = 0;
    sAchievementTop = 0;
    DrawHeader(sMenu_Achievements);
    PrintHeaderCount(CountAchievements(), ACHIEVEMENT_COUNT);
    CopyWindowToVram(WIN_TOP, COPYWIN_GFX);
    DrawAchievements();
    PutWindowTilemap(WIN_TOP);
    PutWindowTilemap(WIN_BOTTOM);
    PutWindowTilemap(WIN_OPTIONS);
    CopyBgTilemapBufferToVram(0);
    ShowScreen(CB2_Achievements);
}

static void CB2_Achievements(void)
{
    SetGpuReg(REG_OFFSET_BG2HOFS, gMain.vblankCounter1 >> 3);
    SetGpuReg(REG_OFFSET_BG2VOFS, 66);
    if (!gPaletteFade.active)
    {
        if (sNextScreen != NULL)
        {
            SetMainCallback2(sNextScreen);
            return;
        }

        if (JOY_REPEAT(DPAD_UP | DPAD_DOWN))
        {
            sAchievementRow = (sAchievementRow + (JOY_REPEAT(DPAD_UP) ? ACHIEVEMENT_COUNT - 1 : 1)) % ACHIEVEMENT_COUNT;
            if (sAchievementRow < sAchievementTop)
                sAchievementTop = sAchievementRow;
            if (sAchievementRow >= sAchievementTop + ACHIEVEMENT_ROWS)
                sAchievementTop = sAchievementRow - ACHIEVEMENT_ROWS + 1;
            PlayInfinitySE(SE_SELECT);
            DrawAchievements();
        }
        else if (JOY_NEW(B_BUTTON))
        {
            PlayInfinitySE(SE_SELECT);
            LeaveScreenTo(CB2_InitInfinityMenu);
        }
    }
    RunScreen();
}

// ---------------------------------------------------------------------------
// Pokédex
// ---------------------------------------------------------------------------

#define DEX_ROWS    3
#define DEX_SHOWN   (STARTER_COLUMNS * DEX_ROWS)
#define DEX_COUNT   (MON_COUNT - 1)
#define DEX_FREE_TOTAL 360 // Pokémon that are stronger than usual starters cost stardust

static void CreateDexIcons(void)
{
    u32 i, species;
    s32 x, y;

    for (i = 0; i < DEX_SHOWN; i++)
    {
        species = sDexTop + i + 1;
        sStarterSpriteIds[i] = MAX_SPRITES;
        sDexStarIds[i] = MAX_SPRITES;
        if (species > DEX_COUNT)
            continue;
        x = ICONS_LEFT + (i % STARTER_COLUMNS) * ICONS_WIDTH;
        y = 32 + (i / STARTER_COLUMNS) * 32;
        sStarterSpriteIds[i] = CreateDexIcon(species, x, y);
        if (!IsInDex(DEX_SEEN, species))
            gSprites[sStarterSpriteIds[i]].oam.paletteNum = IndexOfSpritePaletteTag(TAG_SILHOUETTE);
        if (IsInDex(DEX_OWNED, species))
        {
            sDexStarIds[i] = CreateSprite(&sStatusTemplate, x + 11, y - 8, 0);
            gSprites[sDexStarIds[i]].oam.tileNum += IsInDex(DEX_SHINY, species) ? ICON_SHINY + GetCaughtTier(species) - 1 : ICON_TEAM;
        }
    }
}

static void DestroyDexIcons(void)
{
    u32 i;

    for (i = 0; i < DEX_SHOWN; i++)
    {
        if (sStarterSpriteIds[i] != MAX_SPRITES)
            FreeAndDestroyMonIconSprite(&gSprites[sStarterSpriteIds[i]]);
        if (sDexStarIds[i] != MAX_SPRITES)
            DestroySprite(&gSprites[sDexStarIds[i]]);
    }
    FreeShinyPalettes();
}

// A caught shiny Pokémon is always free.
static u32 GetDexPrice(u16 species)
{
    u32 total = GetBaseStatTotal(species);

    if (IsInDex(DEX_SHINY, species) || IsUnlocked(species))
        return 0;
    return total > DEX_FREE_TOTAL ? (total - DEX_FREE_TOTAL) / 5 * 10 : 0;
}

// Finds out with which of its types the Pokémon can be the starter.
static bool32 FindDexKit(u16 species, u8 *kit)
{
    struct StarterMoves moves;
    u32 i;

    for (i = 0; i < 2; i++)
    {
        *kit = GetKitOfType(gInfinityMons[species].types[i]) - sKits;
        if (FindStarterMoves(species, sKits[*kit].type, sEvolutionSeed, &moves))
            return TRUE;
    }
    return FALSE;
}

static void DrawDexInfo(void)
{
    u16 species = sDexPos + 1;
    const struct InfinityMon *mon = &gInfinityMons[species];
    const u8 *text = sText_DexUnknown;
    u32 price = GetDexPrice(species);
    bool32 canPlay = FALSE;
    bool32 branch = FALSE;
    u8 kit;
    u8 *str;

    CopyToWindowPixelBuffer(WIN_BOTTOM, sHudInfoGfx, sizeof(sHudInfoGfx), 0);
    ConvertIntToDecimalStringN(StringCopy(gStringVar4, sText_DexNumber), species, STR_CONV_MODE_LEADING_ZEROS, 4);
    Print(WIN_BOTTOM, 6, 1, sTextGray, gStringVar4);
    if (!IsInDex(DEX_SEEN, species))
    {
        Print(WIN_BOTTOM, 52, 1, sTextYellow, sText_Unknown);
    }
    else
    {
        Print(WIN_BOTTOM, 52, 1, sTextYellow, mon->name);
        str = StringCopy(gStringVar4, GetKitOfType(mon->types[0])->name);
        if (mon->types[1] != mon->types[0])
        {
            str = StringCopy(str, sText_Comma);
            StringCopy(str, GetKitOfType(mon->types[1])->name);
        }
        Print(WIN_BOTTOM, 128, 1, sTextWhite, gStringVar4);
        text = sText_DexSeen;
        if (IsInDex(DEX_SHINY, species))
        {
            str = ConvertIntToDecimalStringN(StringCopy(gStringVar1, sText_DexShiny), GetCaughtTier(species), STR_CONV_MODE_LEFT_ALIGN, 1);
            ConvertIntToDecimalStringN(StringCopy(str, sText_Luck), GetCaughtTier(species), STR_CONV_MODE_LEFT_ALIGN, 1);
        }
        if (IsInDex(DEX_OWNED, species))
        {
            canPlay = FindDexKit(species, &kit);
            text = !canPlay ? sText_DexNoAttacks : IsInDex(DEX_SHINY, species) ? gStringVar1
                 : IsUnlocked(species) ? sText_DexUnlocked : sText_DexOwned;
            branch = canPlay && HasSeveralFinalForms(species);
            if (branch) // Shorter, to leave room for the last evolution
            {
                text = sText_DexBranch;
                if (IsInDex(DEX_SHINY, species))
                {
                    str = ConvertIntToDecimalStringN(StringCopy(gStringVar1, sText_ShinyTier), GetCaughtTier(species), STR_CONV_MODE_LEFT_ALIGN, 1);
                    ConvertIntToDecimalStringN(StringCopy(str, sText_Luck), GetCaughtTier(species), STR_CONV_MODE_LEFT_ALIGN, 1);
                    text = gStringVar1;
                }
            }
        }
    }
    Print(WIN_BOTTOM, 6, 13, sTextWhite, text);
    if (branch)
        PrintFinalForm(species, 148, 13);
    if (canPlay)
    {
        DrawButtonIcon(WIN_BOTTOM, 0, 6, 26);
        if (sDexConfirm)
            StringCopy(gStringVar4, sText_DexConfirm);
        else if (price == 0)
            StringCopy(gStringVar4, sText_DexPlay);
        else
            StringCopy(ConvertIntToDecimalStringN(StringCopy(gStringVar4, sText_DexPrice), price, STR_CONV_MODE_LEFT_ALIGN, 4),
                       sText_DexPriceEnd);
        Print(WIN_BOTTOM, 21, 26, price <= sSave.stardust ? sTextWhite : sTextGray, gStringVar4);
    }
    DrawButtonIcon(WIN_BOTTOM, 1, 120, 26);
    Print(WIN_BOTTOM, 135, 26, sTextWhite, sText_Back);
    Print(WIN_BOTTOM, 182, 26, sTextGray, sText_DexRegion);
    CopyWindowToVram(WIN_BOTTOM, COPYWIN_GFX);
}

static void MoveDexCursor(void)
{
    struct Sprite *sprite = &gSprites[sCursorSpriteId];

    sprite->x = ICONS_LEFT + ((sDexPos - sDexTop) % STARTER_COLUMNS) * ICONS_WIDTH;
    sprite->y = 34 + ((sDexPos - sDexTop) / STARTER_COLUMNS) * 32;
}

// Those that were not seen yet are only a shadow, like their icons.
static void ColorDexFront(void)
{
    gSprites[sFrontSpriteId].oam.paletteNum = IndexOfSpritePaletteTag(IsInDex(DEX_SEEN, sDexPos + 1) ? TAG_FRONT : TAG_SILHOUETTE);
}

static void SetDexPos(u32 pos)
{
    u32 oldTop = sDexTop;

    sDexPos = pos;
    sDexConfirm = FALSE;
    if (pos < sDexTop)
        sDexTop = pos / STARTER_COLUMNS * STARTER_COLUMNS;
    else if (pos >= sDexTop + DEX_SHOWN)
        sDexTop = (pos / STARTER_COLUMNS - DEX_ROWS + 1) * STARTER_COLUMNS;
    if (sDexTop != oldTop)
    {
        DestroyDexIcons();
        CreateDexIcons();
    }
    MoveDexCursor();
    ShowFront(sDexPos + 1);
    ColorDexFront();
    DrawDexInfo();
}

// The first Pokémon of the next or previous region
static u32 FindDexRegion(u32 pos, bool32 forward)
{
    u8 region = gInfinityMons[pos + 1].region;

    if (forward)
    {
        while (pos < DEX_COUNT - 1 && gInfinityMons[pos + 1].region == region)
            pos++;
        return pos;
    }
    if (pos != 0 && gInfinityMons[pos].region != region)
        region = gInfinityMons[pos].region;
    while (pos != 0 && gInfinityMons[pos].region == region)
        pos--;
    return pos;
}

static void DrawDexHeader(void);

static bool32 CanPlayDexChoice(void)
{
    u8 kit;

    return FindDexKit(sDexPos + 1, &kit);
}

static void StartDexRun(void)
{
    u16 species = sDexPos + 1;
    u8 kit;

    if (!IsInDex(DEX_OWNED, species) || GetDexPrice(species) > sSave.stardust || !FindDexKit(species, &kit))
    {
        PlayInfinitySE(SE_FAILURE);
    }
    else if (GetDexPrice(species) != 0 && !sDexConfirm)
    {
        PlayInfinitySE(SE_SELECT);
        sDexConfirm = TRUE;
        DrawDexInfo();
    }
    else if (GetDexPrice(species) != 0) // Bought for good. The player stays in the Pokédex.
    {
        sSave.stardust -= GetDexPrice(species);
        sSave.unlocked[species / 8] |= 1 << (species % 8);
        WriteSave();
        PlayInfinitySE(SE_SUCCESS);
        PlayInfinityCry(species);
        sDexConfirm = FALSE;
        DrawDexHeader();
        DrawDexInfo();
    }
    else
    {
        PlayInfinityCry(species);
        StartRun(species, kit);
        LeaveScreenTo(CB2_InitFloor);
    }
}

static void DrawDexHeader(void)
{
    DrawHeader(sMenu_Dex);
    StringCopyStardust(sText_Stardust);
    Print(WIN_TOP, 80, 1, sTextWhite, gStringVar4);
    PrintHeaderCount(CountDex(DEX_SEEN), DEX_COUNT);
    CopyWindowToVram(WIN_TOP, COPYWIN_GFX);
}

static void CB2_InitDex(void)
{
    SetUpScreen(THEME_CRYSTAL, sStarterWindows, TRUE);
    sNextScreen = NULL;
    sDexConfirm = FALSE;
    sEvolutionSeed = Random();
    FreeDungeonPalettes();
    LoadSpritePalette(&sSilhouettePalette);
    CreateFront(sDexPos + 1);
    ColorDexFront();
    CreateDexIcons();
    sCursorSpriteId = CreateSprite(&sCursorTemplate, 0, 0, 0);
    MoveDexCursor();
    DrawDexHeader();
    DrawDexInfo();
    PutWindowTilemap(WIN_TOP);
    PutWindowTilemap(WIN_BOTTOM);
    CopyBgTilemapBufferToVram(0);
    ShowScreen(CB2_Dex);
}

static void CB2_Dex(void)
{
    s32 pos = sDexPos;

    SetGpuReg(REG_OFFSET_BG2HOFS, gMain.vblankCounter1 >> 3);
    SetGpuReg(REG_OFFSET_BG2VOFS, 66);
    if (!gPaletteFade.active)
    {
        if (sNextScreen != NULL)
        {
            SetMainCallback2(sNextScreen);
            return;
        }

        if (JOY_REPEAT(DPAD_LEFT))
            pos--;
        else if (JOY_REPEAT(DPAD_RIGHT))
            pos++;
        else if (JOY_REPEAT(DPAD_UP))
            pos -= STARTER_COLUMNS;
        else if (JOY_REPEAT(DPAD_DOWN))
            pos += STARTER_COLUMNS;
        else if (JOY_NEW(L_BUTTON | R_BUTTON))
            pos = FindDexRegion(pos, JOY_NEW(R_BUTTON));

        if (pos != sDexPos && pos >= 0 && pos < DEX_COUNT)
        {
            PlayInfinitySE(SE_SELECT);
            SetDexPos(pos);
        }
        else if (JOY_NEW(SELECT_BUTTON) && IsInDex(DEX_OWNED, sDexPos + 1))
        {
            if (ChangeFinalForm(sDexPos + 1, CanPlayDexChoice))
            {
                PlayInfinitySE(SE_SELECT);
                sDexConfirm = FALSE;
                DrawDexInfo();
            }
        }
        else if (JOY_NEW(A_BUTTON))
        {
            StartDexRun();
        }
        else if (JOY_NEW(B_BUTTON))
        {
            PlayInfinitySE(SE_SELECT);
            LeaveScreenTo(CB2_InitInfinityMenu);
        }
    }
    if (IsInDex(DEX_SEEN, sDexPos + 1))
        UpdateMonIconFrame(&gSprites[sStarterSpriteIds[sDexPos - sDexTop]]);
    RunScreen();
}

// ---------------------------------------------------------------------------
// Main menu
// ---------------------------------------------------------------------------

static u32 GetFirstMenuItem(void)
{
    return sSave.hasRun ? ITEM_CONTINUE : ITEM_NORMAL_MODE;
}

// The endless mode opens after a victory in the normal mode. So do challenges with own rules, as they are endless.
static bool32 IsMenuItemLocked(u32 item)
{
    return item == ITEM_ENDLESS_MODE && sSave.victories == 0;
}

static void DrawMenuItem(u32 item)
{
    u32 windowId = WIN_MENU_ITEMS + item - sMenuTop;
    bool32 selected = sMenuRow == item;

    CopyToWindowPixelBuffer(windowId, sHudItemGfx, sizeof(sHudItemGfx), 0);
    if (selected)
    {
        FillWindowPixelRect(windowId, PIXEL_FILL(COL_YELLOW), 4, 3, 168, 1);
        FillWindowPixelRect(windowId, PIXEL_FILL(COL_YELLOW), 4, 20, 168, 1);
        Print(windowId, 12, 6, sTextYellow, sText_Cursor);
    }
    AddTextPrinterParameterized3(windowId, FONT_NORMAL, 26, 4, selected && !IsMenuItemLocked(item) ? sTextYellow : sTextGray,
                                 TEXT_SKIP_DRAW, sMenuItems[item].name);
    CopyWindowToVram(windowId, COPYWIN_GFX);
}

static void DrawMenuHelp(void)
{
    const struct Run *run = &sSave.run;
    u8 *str;

    CopyToWindowPixelBuffer(WIN_BOTTOM, sHudInfoGfx, 30 * 3 * TILE_SIZE_4BPP, 0);
    if (sMenuRow == ITEM_CONTINUE)
    {
        str = StringCopy(gStringVar4, gInfinityMons[run->species].name);
        str = StringCopy(str, sText_SavedLevel);
        str = ConvertIntToDecimalStringN(str, run->level + sSave.runExtra2.levelHigh * 256, STR_CONV_MODE_LEFT_ALIGN, 4);
        str = StringCopy(str, sText_SavedFloor);
        str = ConvertIntToDecimalStringN(str, run->floor, STR_CONV_MODE_LEFT_ALIGN, 4);
        str = StringCopy(str, sText_Comma);
        str = StringCopy(str, run->normalMode ? sMenu_NormalMode : sMenu_EndlessMode);
        str = StringCopy(str, sText_Comma);
        StringCopy(str, sDifficulties[sSave.runDifficulty]);
    }
    else
    {
        str = StringCopy(gStringVar4, IsMenuItemLocked(sMenuRow) ? sMenu_LockedHelp : sMenuItems[sMenuRow].help);
        if (sMenuRow == ITEM_STOPWATCH && sSave.bestTimes[GetSetting(OPTION_DIFFICULTY)] != 0)
            StringCopyTime(StringCopy(str, sText_BestShort), sSave.bestTimes[GetSetting(OPTION_DIFFICULTY)]);
        else if (sMenuRow == ITEM_COUNTDOWN && sSave.countdownBest[GetSetting(OPTION_DIFFICULTY)] != 0)
            ConvertIntToDecimalStringN(StringCopy(StringCopy(str, sText_BestShort), sText_ClockFloor),
                                       sSave.countdownBest[GetSetting(OPTION_DIFFICULTY)], STR_CONV_MODE_LEFT_ALIGN, 4);
        else if (sMenuRow == ITEM_BOSS_RUSH && (sSave.recordTimes[RECORD_RUSH][GetSetting(OPTION_DIFFICULTY)] & RECORD_WON))
            StringCopyTime(StringCopy(str, sText_BestShort), sSave.recordTimes[RECORD_RUSH][GetSetting(OPTION_DIFFICULTY)] & ~RECORD_WON);
        else if (sMenuRow == ITEM_BOSS_RUSH && sSave.rushBest[GetSetting(OPTION_DIFFICULTY)] != 0)
            ConvertIntToDecimalStringN(StringCopy(StringCopy(str, sText_BestShort), sText_RushBoss),
                                       sSave.rushBest[GetSetting(OPTION_DIFFICULTY)], STR_CONV_MODE_LEFT_ALIGN, 2);
    }
    Print(WIN_BOTTOM, 6, 0, sTextWhite, gStringVar4);
    DrawButtonHelp(11, sText_Select, sTextWhite, sText_TitleScreen);
    StringCopyStardust(sText_Stardust);
    Print(WIN_BOTTOM, 216 - GetStringWidth(FONT_SMALL_NARROW, gStringVar4, 0), 11, sTextYellow, gStringVar4);
    if (sMenuTop != GetFirstMenuItem())
        Print(WIN_BOTTOM, 222, 11, sTextYellow, sText_ArrowUp);
    if (sMenuTop + MENU_ITEMS_SHOWN < MENU_ITEM_COUNT)
        Print(WIN_BOTTOM, 230, 11, sTextYellow, sText_ArrowDown);
    CopyWindowToVram(WIN_BOTTOM, COPYWIN_GFX);
}

// Scrolls to the selected item and draws everything that depends on it.
static void DrawMenu(void)
{
    u32 i;
    struct Sprite *sprite;

    sMenuTop = max(sMenuTop, GetFirstMenuItem());
    if (sMenuRow < sMenuTop)
        sMenuTop = sMenuRow;
    if (sMenuRow >= sMenuTop + MENU_ITEMS_SHOWN)
        sMenuTop = sMenuRow - MENU_ITEMS_SHOWN + 1;
    for (i = GetFirstMenuItem(); i < MENU_ITEM_COUNT; i++)
    {
        sprite = &gSprites[sStarterSpriteIds[i]];
        sprite->invisible = i < sMenuTop || i >= sMenuTop + MENU_ITEMS_SHOWN;
        sprite->y = 24 + (s32)(i - sMenuTop) * 24;
        if (!sprite->invisible)
            DrawMenuItem(i);
    }
    DrawMenuHelp();
}

void CB2_InitInfinityMenu(void)
{
    u32 i;

    SetUpScreen(THEME_CRYSTAL, sMenuWindows, TRUE);
    sNextScreen = NULL;
    sMenuRow = max(sMenuRow, GetFirstMenuItem());
    for (i = GetFirstMenuItem(); i < MENU_ITEM_COUNT; i++)
    {
        sStarterSpriteIds[i] = CreateInfinityMonIcon(i == ITEM_CONTINUE ? sSave.run.species : sMenuItems[i].species,
                                                     SpriteCallbackDummy, 184, 0, 1);
        gSprites[sStarterSpriteIds[i]].oam.priority = 0; // In front of the window
        if (IsMenuItemLocked(i))
            gSprites[sStarterSpriteIds[i]].oam.paletteNum = LoadSpritePalette(&sSilhouettePalette);
    }
    DrawMenu();
    for (i = 0; i < MENU_ITEMS_SHOWN; i++)
        PutWindowTilemap(WIN_MENU_ITEMS + i);
    DrawHeader(sText_GameName);
    CopyWindowToVram(WIN_TOP, COPYWIN_GFX);
    PutWindowTilemap(WIN_TOP);
    PutWindowTilemap(WIN_BOTTOM);
    CopyBgTilemapBufferToVram(0);

    PlaySongIfNew(MUS_INFINITY_SPACE);
    ShowScreen(CB2_Menu);
}

static void CB2_LeaveToTitle(void)
{
    sCurrentSong = MUS_DUMMY; // The title screen plays its own song
    SetMainCallback2(CB2_InitInfinityTitle);
}

static void SelectMenuItem(void)
{
    sRun.challengeType = 0;
    sRun.challengeRegion = REGION_ANY;
    sRun.normalMode = sMenuRow == ITEM_NORMAL_MODE || sSave.victories == 0; // The Pokédex can start a run, too
    sTimeMode = TIME_MODE_NONE;
    sBossRush = FALSE;
    memset(&sRunExtra, 0, sizeof(sRunExtra));
    sKeepStarters = FALSE;
    switch (sMenuRow)
    {
    case ITEM_CONTINUE:
        ContinueRun();
        LeaveScreenTo(CB2_InitFloor);
        break;
    case ITEM_STOPWATCH:
        sTimeMode = TIME_MODE_STOPWATCH;
        sRun.normalMode = TRUE;
        LeaveScreenTo(CB2_InitStarterSelect);
        break;
    case ITEM_COUNTDOWN:
        sTimeMode = TIME_MODE_COUNTDOWN;
        sRun.normalMode = FALSE;
        LeaveScreenTo(CB2_InitStarterSelect);
        break;
    case ITEM_BOSS_RUSH: // With the fusions of the endless mode
        sBossRush = TRUE;
        sRun.normalMode = FALSE;
        LeaveScreenTo(CB2_InitStarterSelect);
        break;
    case ITEM_NORMAL_MODE:
    case ITEM_ENDLESS_MODE:
        LeaveScreenTo(CB2_InitStarterSelect);
        break;
    case ITEM_CHALLENGE:
        sDailyPage = TRUE;
        LeaveScreenTo(CB2_InitChallengeSelect);
        break;
    case ITEM_UPGRADES:
        LeaveScreenTo(CB2_InitUpgrades);
        break;
    case ITEM_DEX:
        LeaveScreenTo(CB2_InitDex);
        break;
    case ITEM_ACHIEVEMENTS:
        LeaveScreenTo(CB2_InitAchievements);
        break;
    case ITEM_RECORDS:
        LeaveScreenTo(CB2_InitRecords);
        break;
    case ITEM_OPTIONS:
        LeaveScreenTo(CB2_InitOptions);
        break;
    }
}

static void CB2_Menu(void)
{
    u32 oldRow = sMenuRow;

    SetGpuReg(REG_OFFSET_BG2HOFS, gMain.vblankCounter1 >> 3);
    SetGpuReg(REG_OFFSET_BG2VOFS, 66);
    if (!gPaletteFade.active)
    {
        if (sNextScreen != NULL)
        {
            SetMainCallback2(sNextScreen);
            return;
        }

        if (JOY_NEW(DPAD_UP))
            sMenuRow = sMenuRow == GetFirstMenuItem() ? MENU_ITEM_COUNT - 1 : sMenuRow - 1;
        else if (JOY_NEW(DPAD_DOWN))
            sMenuRow = sMenuRow == MENU_ITEM_COUNT - 1 ? GetFirstMenuItem() : sMenuRow + 1;

        if (sMenuRow != oldRow)
        {
            PlayInfinitySE(SE_SELECT);
            DrawMenu();
        }
        else if (JOY_NEW(A_BUTTON | START_BUTTON) && IsMenuItemLocked(sMenuRow))
        {
            PlayInfinitySE(SE_FAILURE);
        }
        else if (JOY_NEW(A_BUTTON | START_BUTTON))
        {
            PlayInfinitySE(SE_M_SWIFT);
            SelectMenuItem();
        }
        else if (JOY_NEW(B_BUTTON))
        {
            PlayInfinitySE(SE_SELECT);
            LeaveScreenTo(CB2_LeaveToTitle);
        }
    }
    UpdateMonIconFrame(&gSprites[sStarterSpriteIds[sMenuRow]]);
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

static void CarveCircle(s32 centerX, s32 centerY, s32 radius)
{
    s32 x, y;

    for (y = -radius; y <= radius; y++)
    {
        for (x = -radius; x <= radius; x++)
        {
            if (x * x + y * y <= radius * radius + 1)
                Carve(centerX + x, centerY + y, 1, 1);
        }
    }
}

// Round chambers, joined like the rooms.
static void GenerateChambers(u32 count)
{
    s32 x, y, radius;
    s32 lastX = 0;
    s32 lastY = 0;
    u32 i;

    for (i = 0; i < count; i++)
    {
        radius = 2 + Random() % 3;
        x = MAP_MARGIN + radius + Random() % (MAP_SIZE - 2 * MAP_MARGIN - 2 * radius);
        y = MAP_MARGIN + radius + Random() % (MAP_SIZE - 2 * MAP_MARGIN - 2 * radius);
        CarveCircle(x, y, radius);
        if (i != 0)
        {
            Carve(min(x, lastX), lastY, abs(x - lastX) + 2, 2);
            Carve(x, min(y, lastY), 2, abs(y - lastY) + 2);
        }
        lastX = x;
        lastY = y;
    }
}

// A round way about a chamber in the middle.
static void GenerateRing(void)
{
    s32 x, y, distance;
    s32 center = MAP_SIZE / 2;
    u32 inner = 7 + Random() % 2;
    u32 ways = 1 + Random() % 15; // One bit for each direction

    for (y = -12; y <= 12; y++)
    {
        for (x = -12; x <= 12; x++)
        {
            distance = x * x + y * y;
            if (distance <= 12 * 12 + 4 && distance >= inner * inner)
                Carve(center + x, center + y, 1, 1);
        }
    }
    CarveCircle(center, center, 4);
    if (ways & 1)
        Carve(center - 1, center - 10, 2, 10);
    if (ways & 2)
        Carve(center - 1, center, 2, 10);
    if (ways & 4)
        Carve(center - 10, center - 1, 10, 2);
    if (ways & 8)
        Carve(center, center - 1, 10, 2);
}

// One wide open hall with pillars.
static void GenerateHall(void)
{
    s32 x, y;
    s32 width = 19 + Random() % 7;
    s32 height = 14 + Random() % 5;
    s32 left = (MAP_SIZE - width) / 2;
    s32 top = (MAP_SIZE - height) / 2;
    s32 pillarX, pillarY;

    Carve(left, top, width, height);
    for (y = top + 2; y + 3 < top + height; y += 5)
    {
        for (x = left + 2; x + 3 < left + width; x += 5)
        {
            if (Random() % 4 == 0)
                continue;
            pillarX = x + Random() % 2;
            pillarY = y + Random() % 2;
            sDungeon->isFloor[pillarY][pillarX] = FALSE;
            sDungeon->isFloor[pillarY][pillarX + 1] = FALSE;
            sDungeon->isFloor[pillarY + 1][pillarX] = FALSE;
            sDungeon->isFloor[pillarY + 1][pillarX + 1] = FALSE;
        }
    }
}

#define MAZE_SIZE  6
#define MAZE_PITCH 4 // Ways and walls are two cells wide

static void CarveMazeWay(u32 cell, u32 dir)
{
    s32 x = 4 + cell % MAZE_SIZE * MAZE_PITCH;
    s32 y = 4 + cell / MAZE_SIZE * MAZE_PITCH;

    Carve(x + min(sNeighborX[dir], 0) * MAZE_PITCH, y + min(sNeighborY[dir], 0) * MAZE_PITCH,
          2 + abs(sNeighborX[dir]) * MAZE_PITCH, 2 + abs(sNeighborY[dir]) * MAZE_PITCH);
}

static bool32 IsInMaze(u32 cell, u32 dir)
{
    s32 x = cell % MAZE_SIZE + sNeighborX[dir];
    s32 y = cell / MAZE_SIZE + sNeighborY[dir];

    return x >= 0 && y >= 0 && x < MAZE_SIZE && y < MAZE_SIZE;
}

// Goes on to a new cell as long as there is one and then back to where another way is left.
static void GenerateMaze(void)
{
    u8 stack[MAZE_SIZE * MAZE_SIZE];
    bool8 visited[MAZE_SIZE * MAZE_SIZE];
    u32 i, dir, next;
    u32 depth = 1;
    u32 cell;

    memset(visited, FALSE, sizeof(visited));
    stack[0] = Random() % (MAZE_SIZE * MAZE_SIZE);
    visited[stack[0]] = TRUE;
    while (depth != 0)
    {
        cell = stack[depth - 1];
        dir = Random() % 4;
        for (i = 0; i < 4; i++)
        {
            next = cell + sNeighborX[dir] + sNeighborY[dir] * MAZE_SIZE;
            if (IsInMaze(cell, dir) && !visited[next])
                break;
            dir = (dir + 1) % 4;
        }
        if (i == 4)
        {
            depth--;
            continue;
        }
        CarveMazeWay(cell, dir);
        visited[next] = TRUE;
        stack[depth++] = next;
    }
    // Some more ways, so that there are fewer dead ends
    for (i = 0; i < 12; i++)
    {
        cell = Random() % (MAZE_SIZE * MAZE_SIZE);
        dir = Random() % 4;
        if (IsInMaze(cell, dir))
            CarveMazeWay(cell, dir);
    }
}

// One long way that winds through the whole floor, with some shortcuts.
static void GenerateCanyon(void)
{
    s32 left, right, y;
    u32 i;
    u32 side = Random() % 2;

    for (i = 0; i < 5; i++)
    {
        y = 4 + i * 5;
        left = MAP_MARGIN + Random() % 4;
        right = MAP_SIZE - MAP_MARGIN - Random() % 4;
        Carve(left, y, right - left, 3);
        if (Random() % 2)
            Carve(left + 4 + Random() % 10, y - 1, 5, 4);
        if (i != 0)
        {
            if ((i + side) % 2)
                Carve(MAP_MARGIN + 4, y - 3, 3, 4);
            else
                Carve(MAP_SIZE - MAP_MARGIN - 7, y - 3, 3, 4);
            if (Random() % 3 == 0)
                Carve(12 + Random() % 7, y - 3, 2, 4);
        }
    }
}

static bool32 IsBossFloor(void);

static void GenerateFloor(u8 theme)
{
    u32 layout = sThemeLayouts[theme][(sRun.floor + sRun.evolutionSeed) % 4];

    if (IsBossFloor()) // Room to get out of the way
        layout = (sBossRush ? sRun.floor : sRun.floor / BOSS_INTERVAL) % 2 ? LAYOUT_HALL : LAYOUT_RING;
    switch (layout)
    {
    case LAYOUT_CAVE:
        GenerateCave(min(230 + GetDepth() * 4, 360));
        break;
    case LAYOUT_ROOMS:
        GenerateRooms(min(6 + GetDepth() / 20, 9));
        break;
    case LAYOUT_CHAMBERS:
        GenerateChambers(min(8 + GetDepth() / 20, 11));
        break;
    case LAYOUT_RING:
        GenerateRing();
        break;
    case LAYOUT_HALL:
        GenerateHall();
        break;
    case LAYOUT_MAZE:
        GenerateMaze();
        break;
    case LAYOUT_CANYON:
        GenerateCanyon();
        break;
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
// Returns the cell that is farthest away. Works on the cells as one row, which is much faster.
static u32 CalculateDistances(u32 startX, u32 startY)
{
    u32 head = 0;
    u32 tail = 0;
    u32 cell = startY * MAP_SIZE + startX;
    u32 dist, next;
    u8 *distances = &sDungeon->dist[0][0];
    const bool8 *isFloor = &sDungeon->isFloor[0][0];
    u16 *queue = sDungeon->queue;

    CpuFill32(0xFFFFFFFF, distances, sizeof(sDungeon->dist));
    distances[cell] = 0;
    queue[tail++] = cell;
    while (head != tail)
    {
        cell = queue[head++];
        dist = distances[cell] + 1;
        if (dist == UNREACHED)
            break;
        // Up, down, left, right. Floor never touches the edge of the map, so this stays in bounds
#define VISIT(offset)                                               \
        next = cell + (offset);                                     \
        if (isFloor[next] && distances[next] == UNREACHED)          \
        {                                                           \
            distances[next] = dist;                                 \
            queue[tail++] = next;                                   \
        }
        VISIT(-MAP_SIZE)
        VISIT(MAP_SIZE)
        VISIT(-1)
        VISIT(1)
#undef VISIT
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

// The part of the Pokémon of the player that can mega evolve, or MON_NONE. The partner of a fusion can do it as well.
static u16 GetMegaTarget(void)
{
    u16 mega = GetMegaForm(sRun.species, sRun.evolutionSeed);

    if (mega == MON_NONE && sRunExtra.fusion != MON_NONE)
        mega = GetMegaForm(sRunExtra.fusion, sRun.evolutionSeed);
    return mega;
}

// A part of the Pokémon of the player, as a mega evolution if it is one
static void GetPlayerPart(struct InfinityMon *part, u16 species)
{
    if (sRunExtra.mega && species == GetMegaTarget())
        MakeInfinityMega(part, species);
    else
        *part = gInfinityMons[species];
}

// What the Pokémon of the player is like together with the partner, or MON_NONE
static void FusePlayerMon(struct InfinityMon *fusion, u16 partner, bool32 partnerMain)
{
    struct InfinityMon own, other;

    GetPlayerPart(&own, sRun.species);
    if (partner == MON_NONE)
    {
        *fusion = own;
        return;
    }
    GetPlayerPart(&other, partner);
    if (partnerMain)
        FuseInfinityMons(fusion, &other, &own);
    else
        FuseInfinityMons(fusion, &own, &other);
}

static void UpdatePlayerMon(void)
{
    struct InfinityMon colorSource;

    FusePlayerMon(&gInfinityPlayerMon, sRunExtra.fusion, sRunExtra.fusionMain);
    if (sRunExtra.fusion != MON_NONE)
    {
        GetPlayerPart(&colorSource, sRunExtra.fusionMain ? sRun.species : sRunExtra.fusion);
        MakeInfinityFusionColors(&gInfinityPlayerMon, &colorSource);
    }
    sPlayerTypes[0] = gInfinityPlayerMon.types[0];
    sPlayerTypes[1] = gInfinityPlayerMon.types[1];
    if (sRunExtra.tera)
    {
        gInfinityPlayerMon.types[0] = sKits[sRunExtra.teraType - 1].type;
        gInfinityPlayerMon.types[1] = gInfinityPlayerMon.types[0];
    }
}

// In tenths, for attacks of the types of the player. A tera type that was one of them before counts twice.
static u32 GetTypeBonus(u8 type)
{
    bool32 own = type == sKits[sRun.kit].type
              || (sRunExtra.fusion != MON_NONE && (type == sPlayerTypes[0] || type == sPlayerTypes[1]));

    if (sRunExtra.tera && type == gInfinityPlayerMon.types[0])
        return own ? 20 : 15;
    return own ? 15 : 10;
}

// The ability of the player: attacks of the own type do 30 % more when the HP are low
#define PINCH_PERCENT 130

static const u8 *GetPinchAbilityName(void)
{
    switch (sKits[sRun.kit].type)
    {
    case TYPE_FIRE:  return sPinch_Blaze;
    case TYPE_WATER: return sPinch_Torrent;
    case TYPE_GRASS: return sPinch_Overgrow;
    case TYPE_BUG:   return sPinch_Swarm;
    }
    return sPinch_Other;
}

// At a third of the HP or less
static bool32 IsInPinch(void)
{
    return sRun.hp != 0 && sRun.hp * 3 <= sDungeon->maxHp;
}

#define MAX_HP 60000 // Has to fit into 16 bits

static u32 CalcStat(u32 base, u32 level)
{
    return base * 2 * level / 100 + 5;
}

static u32 CalcMaxHp(u16 species, u32 level)
{
    return GetInfinityMon(species)->baseHP * 2 * level / 100 + level + 10;
}

// Fights last many hits here, so the player has more HP than a Pokémon of that level.
static u32 CalcPlayerMaxHp(void)
{
    u32 hp = CalcMaxHp(MON_PLAYER, GetLevel()) * 2 * (10 + sRun.boosts[CHEST_HP_BOOST]) / 10
           * (20 + sSave.upgrades[UPGRADE_HP]) / (HasCondition(CONDITION_FRAGILE) ? 40 : 20);

    return min(hp, MAX_HP);
}

// Every hit takes at least this much
#define MIN_DAMAGE 2

static u32 CalcDamage(u16 attacker, u32 attackerLevel, u16 defender, u32 defenderLevel, u32 power, u8 type, u32 *modifier)
{
    const struct InfinityMon *atk = GetInfinityMon(attacker);
    const struct InfinityMon *def = GetInfinityMon(defender);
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
    while (attack > 1000) // Too large for the multiplication at very high levels
    {
        attack /= 2;
        defense = max(defense / 2, 1);
    }
    damage = (2 * attackerLevel / 5 + 2) * power * attack / defense / 50 + 2;
    *modifier = GetInfinityTypeModifier(type, defender);
    damage = damage * *modifier / 10;
    damage = damage * (85 + Random() % 16) / 100;
    if (HasCondition(CONDITION_GLASS))
        damage *= 2;
    return max(damage, MIN_DAMAGE);
}

static bool32 DoesSpeciesHover(u16 species)
{
    const struct InfinityMon *info = GetInfinityMon(species);
    u32 i;

    if (info->flags & MON_FLAG_HOVERS) // Flying type or Levitate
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
    u32 speed = (130 + GetInfinityMon(species)->baseSpeed) * 6 / 5;

    if (DoesSpeciesHover(species))
        speed = speed * 5 / 4;
    return speed * GAME_SPEED_PERCENT / 100;
}

static u32 CalcEnemySpeed(u16 species)
{
    return CalcPlayerSpeed(species) * 25 / 48;
}

// 0 if there is none
static u32 GetLastFloor(void)
{
    return IsDailyRun() ? sRunExtra.dailyGoal : sBossRush ? BOSS_COUNT
         : sTimeMode == TIME_MODE_STOPWATCH ? STOPWATCH_FLOORS : sRun.normalMode ? NORMAL_MODE_FLOORS : 0;
}

static bool32 IsFinalFloor(void)
{
    return sRun.area == AREA_DUNGEON && sRun.floor == GetLastFloor();
}

static u16 GetFloorSong(u32 theme)
{
    u32 i;

    for (i = 0; i < ARRAY_COUNT(sFloorSongs) - 1 && sFloorSongs[i] != sThemeSongs[theme]; i++)
        ;
    return sFloorSongs[(i + sRun.floor) % ARRAY_COUNT(sFloorSongs)];
}

// The two boss songs take turns.
static u16 GetBossSong(void)
{
    return (sBossRush ? sRun.floor : sRun.floor / BOSS_INTERVAL) % 2 != 0 ? MUS_INFINITY_BOSS : MUS_INFINITY_BOSS2;
}

static bool32 IsBossFloor(void)
{
    return sRun.area == AREA_DUNGEON && (sBossRush || sRun.floor % BOSS_INTERVAL == 0);
}

// The enemies attack less often on the first floors.
static u32 GetEarlyDelay(void)
{
    return sRun.floor < 6 ? (6 - sRun.floor) * 8 : 0;
}

static u32 GetFloorBlock(void)
{
    if (sRun.area != AREA_DUNGEON) // Other areas are on the way to the next block
        return GetDepth() / FLOORS_PER_BLOCK;
    return (GetDepth() - 1) / FLOORS_PER_BLOCK;
}

static u8 GetCaveTheme(void)
{
    u32 cave = (sRun.area != AREA_DUNGEON ? sRun.floor : sRun.floor - 1) / FLOORS_PER_CAVE; // Real floors, not the depth
    u32 seed = sRun.evolutionSeed;

    if (sBossRush) // Another cave for each boss
        cave = sRun.floor;
    // The order of the caves differs from run to run
    return (seed + cave * sCaveSteps[seed / THEME_COUNT % ARRAY_COUNT(sCaveSteps)]) % THEME_COUNT;
}

static u32 ExpToNextLevel(void)
{
    return GetLevel() * 10 + 10;
}

// ---------------------------------------------------------------------------
// Interface
// ---------------------------------------------------------------------------

static u8 GetAttackPattern(u16 move);

static u32 GetTierA(void)
{
    u32 tier = TIERS_A - 1;

    while (tier != 0 && GetLevel() < sLevelsA[tier])
        tier--;
    return tier;
}

// Skips the attack that the player has picked for B.
static u16 GetBaseMoveA(void)
{
    const u16 *moves = sRun.moves.a;
    u32 tier = GetTierA();

    while (tier != 0 && moves[tier] == sRun.attackB)
        tier--;
    return moves[tier];
}

// Attacks take the type of a tera shard, or the first type of a fusion.
static u8 GetPlayerAttackType(void)
{
    u8 type = sKits[sRun.kit].type;

    if (sRunExtra.tera && sRunExtra.teraType != 0)
        return sKits[sRunExtra.teraType - 1].type;
    if (sRunExtra.fusion != MON_NONE)
        return sPlayerTypes[0];
    return type;
}

// The attack for A, or a similar one of the type of GetPlayerAttackType
static u16 GetMoveA(void)
{
    u16 move = GetBaseMoveA();
    u8 type = GetPlayerAttackType();
    u16 key = move * 32 + type + 1;
    u32 i, difference;
    u32 best = 0xFFFF;

    if (gInfinityAttacks[move].type == type || type == sKits[sRun.kit].type)
        return move;
    if (sMoveACache[0] == key)
        return sMoveACache[1];
    sMoveACache[0] = key;
    sMoveACache[1] = move;
    for (i = 1; i < ATTACK_COUNT; i++)
    {
        if (gInfinityAttacks[i].type != type || !IsUsableAttack(i))
            continue;
        difference = abs((s32)gInfinityAttacks[i].power - (s32)gInfinityAttacks[move].power);
        if (difference < best)
        {
            best = difference;
            sMoveACache[1] = i;
        }
    }
    return sMoveACache[1];
}

// Stronger attacks do more damage, but not as much as their numbers say.
static u8 GetShotPowerB(void)
{
    u32 power = min(max(gInfinityAttacks[sRun.attackB].power, 40), 150);

    return sPatterns[GetAttackPattern(sRun.attackB)].power * (power + 40) / 120;
}

static u8 GetAttackPattern(u16 move)
{
    const struct InfinityAttack *info = &gInfinityAttacks[move];
    u32 i;

    if (info->flags & ATTACK_FLAG_HEALS)
        return PATTERN_HEAL;
    for (i = 0; i < ARRAY_COUNT(sAttackPatterns); i++)
    {
        if (sAttackPatterns[i].move == move)
            return sAttackPatterns[i].pattern;
    }
    if (info->flags & ATTACK_FLAG_ALL)
        return PATTERN_ALL;
    if (info->flags & (ATTACK_FLAG_BOTH | ATTACK_FLAG_CONTACT))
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

static void DrawCooldownBarA(void)
{
    DrawBar(WIN_BOTTOM, 17, 13, 64, 2, COOLDOWN_A - sDungeon->cooldownA, COOLDOWN_A,
            sDungeon->cooldownA == 0 ? COL_GREEN : COL_YELLOW);
}

static void DrawCooldownBarB(void)
{
    u32 cooldown;

    if (sRun.attackB != ATTACK_NONE)
    {
        cooldown = sPatterns[GetAttackPattern(sRun.attackB)].cooldown;
        DrawBar(WIN_BOTTOM, 103, 13, 64, 2, cooldown - sDungeon->cooldownB, cooldown,
                sDungeon->cooldownB == 0 ? COL_GREEN : COL_YELLOW);
    }
}

static void DrawCooldownBars(void)
{
    DrawCooldownBarA();
    DrawCooldownBarB();
}

// Drawing text takes long, so when only a part of the bars at the top and bottom changes, only that part is drawn
// again. Drawing all of a bar took as long as a whole frame.
#define REDRAW_ALL    (1 << 0) // The same as TRUE
#define REDRAW_HP     (1 << 1) // Top: level and HP
#define REDRAW_PLACE  (1 << 2) // Top: floor and clock
#define REDRAW_LEFT   (1 << 1) // Bottom: attack A
#define REDRAW_MIDDLE (1 << 2) // Bottom: attack B
#define REDRAW_RIGHT  (1 << 3) // Bottom: enemies left

#define HUD_WIDTH 30 // In tiles

// Puts the background back into some columns of tiles
static void RestoreHudTiles(u8 windowId, const u8 *gfx, u32 left, u32 right)
{
    u8 *tiles = (u8 *)GetWindowAttribute(windowId, WINDOW_TILE_DATA);
    u32 row;

    for (row = 0; row < 2; row++)
        CpuCopy32(gfx + (row * HUD_WIDTH + left) * TILE_SIZE_4BPP, tiles + (row * HUD_WIDTH + left) * TILE_SIZE_4BPP,
                  (right - left) * TILE_SIZE_4BPP);
}

static void StringCopyPlace(void)
{
    u8 *str;

    if (sRunTime != UNTIMED && sRun.floor != 0) // Else before the first boss of the rush
    {
        str = ConvertIntToDecimalStringN(StringCopy(gStringVar4, sBossRush ? sText_ClockBoss : sText_ClockFloor), sRun.floor, STR_CONV_MODE_LEFT_ALIGN, 4);
        *str++ = CHAR_SPACE;
        StringCopyTime(str, sRunTime);
        return;
    }
    str = StringCopy(gStringVar4, sRun.area == AREA_REST ? sText_RestArea : sRun.area == AREA_SPACE ? sText_Space
                                  : sBossRush ? sText_RushBoss : sText_Floor);

    if (sRun.area == AREA_DUNGEON)
        ConvertIntToDecimalStringN(str, sRun.floor, STR_CONV_MODE_LEFT_ALIGN, 4);
}

// From the 8th column of tiles to the name of the floor
static void DrawLevelAndHp(void)
{
    u8 *str;
    u32 left;
    u32 hp = sRun.hp;
    u32 maxHp = sDungeon->maxHp;

    str = StringCopy(gStringVar4, sText_Lv);
    ConvertIntToDecimalStringN(str, GetLevel(), STR_CONV_MODE_LEFT_ALIGN, 4);
    Print(WIN_TOP, 58, 0, sTextYellow, gStringVar4);
    left = max(84, 60 + GetStringWidth(FONT_SMALL_NARROW, gStringVar4, 0)); // Shorter from level 1000 on
    DrawFramedBar(WIN_TOP, left, 4, 134 - left, 6, hp, maxHp,
            hp * 2 > maxHp ? COL_GREEN : hp * 5 > maxHp ? COL_YELLOW : COL_RED);
    str = ConvertIntToDecimalStringN(gStringVar4, hp, STR_CONV_MODE_LEFT_ALIGN, 5);
    str = StringCopy(str, sText_Slash);
    ConvertIntToDecimalStringN(str, maxHp, STR_CONV_MODE_LEFT_ALIGN, 5);
    Print(WIN_TOP, 138, 0, sTextWhite, gStringVar4);
}

static void PrintPlace(void)
{
    StringCopyPlace();
    Print(WIN_TOP, 236 - GetStringWidth(FONT_SMALL_NARROW, gStringVar4, 0), 0,
          sTimeMode == TIME_MODE_NONE ? sTextWhite
          : sTimeMode == TIME_MODE_COUNTDOWN && sRunTime < COUNTDOWN_WARNING * SECOND ? sTextRed : sTextYellow, gStringVar4);
}

// Only the clock changes that often
static void DrawTopPlace(void)
{
    StringCopyPlace();
    RestoreHudTiles(WIN_TOP, sHudTopGfx, (236 - GetStringWidth(FONT_SMALL_NARROW, gStringVar4, 0)) / 8, HUD_WIDTH);
    PrintPlace();
    DrawExpBar();
    CopyWindowToVram(WIN_TOP, COPYWIN_GFX);
}

static void DrawTopWindow(void)
{
    CopyToWindowPixelBuffer(WIN_TOP, sHudTopGfx, sizeof(sHudTopGfx), 0);
    PrintShort(WIN_TOP, 3, 0, 52, sTextWhite, gInfinityPlayerMon.name);
    DrawLevelAndHp();
    PrintPlace();
    DrawExpBar();
    CopyWindowToVram(WIN_TOP, COPYWIN_GFX);
}

static void DrawTopHp(void)
{
    StringCopyPlace();
    RestoreHudTiles(WIN_TOP, sHudTopGfx, 7, (236 - GetStringWidth(FONT_SMALL_NARROW, gStringVar4, 0)) / 8);
    DrawLevelAndHp();
    DrawExpBar();
    CopyWindowToVram(WIN_TOP, COPYWIN_GFX);
}

// Tiles 0 to 10
static void DrawAttackAPart(void)
{
    DrawButtonIcon(WIN_BOTTOM, 0, 2, 1);
    PrintShort(WIN_BOTTOM, 17, 0, 69, sDungeon->cooldownA == 0 ? sTextWhite : sTextGray, gInfinityAttacks[GetMoveA()].name);
    DrawCooldownBarA();
}

// Tiles 11 to 21
static void DrawAttackBPart(void)
{
    DrawButtonIcon(WIN_BOTTOM, 1, 88, 1);
    if (sRun.attackB == ATTACK_NONE)
        Print(WIN_BOTTOM, 103, 0, sTextGray, sText_FromLevelShort);
    else
        PrintShort(WIN_BOTTOM, 103, 0, 71, sDungeon->cooldownB == 0 ? sTextWhite : sTextGray, gInfinityAttacks[sRun.attackB].name);
    DrawCooldownBarB();
}

// Tiles 22 to 29
static void DrawEnemiesPart(void)
{
    u8 *str;

    if (sRun.area == AREA_REST)
    {
        StringCopyStardust(sText_StardustShort);
        Print(WIN_BOTTOM, 176, 0, sTextYellow, gStringVar4);
    }
    else if (sDungeon->portalOpen)
    {
        Print(WIN_BOTTOM, 176, 0, sTextYellow, sRun.area == AREA_SPACE ? sText_CaveAhead : sText_PortalOpenShort);
    }
    else
    {
        str = StringCopy(gStringVar4, sText_Enemies);
        ConvertIntToDecimalStringN(str, sDungeon->enemiesLeft, STR_CONV_MODE_LEFT_ALIGN, 2);
        Print(WIN_BOTTOM, 176, 0, sTextWhite, gStringVar4);
    }
}

static void DrawBottomWindow(void)
{
    CopyToWindowPixelBuffer(WIN_BOTTOM, sHudBottomGfx, sizeof(sHudBottomGfx), 0);
    DrawAttackAPart();
    DrawAttackBPart();
    DrawEnemiesPart();
    CopyWindowToVram(WIN_BOTTOM, COPYWIN_GFX);
}

// Draws one of the parts, the others follow in the next frames
static void DrawBottomPart(void)
{
    if (sDungeon->redrawBottom & REDRAW_LEFT)
    {
        sDungeon->redrawBottom &= ~REDRAW_LEFT;
        RestoreHudTiles(WIN_BOTTOM, sHudBottomGfx, 0, 11);
        DrawAttackAPart();
    }
    else if (sDungeon->redrawBottom & REDRAW_MIDDLE)
    {
        sDungeon->redrawBottom &= ~REDRAW_MIDDLE;
        RestoreHudTiles(WIN_BOTTOM, sHudBottomGfx, 11, 22);
        DrawAttackBPart();
    }
    else
    {
        sDungeon->redrawBottom = 0;
        RestoreHudTiles(WIN_BOTTOM, sHudBottomGfx, 22, HUD_WIDTH);
        DrawEnemiesPart();
    }
    CopyWindowToVram(WIN_BOTTOM, COPYWIN_GFX);
}

static void DrawBannerStep(void);

// Each frame begins when the picture ends, at line 160. A frame has 228 lines.
#define HUD_LAST_LINE 140 // Later than this in a frame, the bars wait for the next one
#define HUD_MAX_WAIT  10

static bool32 IsFrameLate(void)
{
    u32 lines = (REG_VCOUNT + 228 - DISPLAY_HEIGHT) % 228;

    return (u8)gMain.vblankCounter1 != sDungeon->frameVblank || lines > HUD_LAST_LINE;
}

// At most one of the bars or one line of the banner in each frame, and only if there is time left
static void RedrawHud(void)
{
    if (!sDungeon->redrawTop && !sDungeon->redrawBottom && !sDungeon->bannerStep)
        return;
    if (IsFrameLate() && sDungeon->hudWait < HUD_MAX_WAIT)
    {
        sDungeon->hudWait++;
        return;
    }
    sDungeon->hudWait = 0;
    if (sDungeon->bannerStep)
    {
        DrawBannerStep();
    }
    else if (sDungeon->redrawTop)
    {
        if (sDungeon->redrawTop & REDRAW_ALL)
        {
            DrawTopWindow();
            sDungeon->redrawTop = 0;
        }
        else if (sDungeon->redrawTop & REDRAW_HP)
        {
            DrawTopHp();
            sDungeon->redrawTop &= ~REDRAW_HP;
        }
        else
        {
            DrawTopPlace();
            sDungeon->redrawTop = 0;
        }
    }
    else if (sDungeon->redrawBottom & REDRAW_ALL)
    {
        // Each part restores its own tiles, so the parts can be drawn in three frames
        sDungeon->redrawBottom = REDRAW_LEFT | REDRAW_MIDDLE | REDRAW_RIGHT;
        DrawBottomPart();
    }
    else if (sDungeon->redrawBottom)
    {
        DrawBottomPart();
    }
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
    sDungeon->bannerStep = 0;
    sDungeon->shopPrompt = FALSE;
    ClearWindowTilemap(WIN_BANNER);
    CopyBgTilemapBufferToVram(0);
}

// A duration of 0 keeps the banner until HideBanner is called.
static void CopyBannerLine(u8 *dest, const u8 *src)
{
    u32 i;

    for (i = 0; i < BANNER_LINE_SIZE - 1 && src[i] != EOS; i++)
        dest[i] = src[i];
    dest[i] = EOS;
}

// Drawing text takes long, so the banner is drawn in the next frames, by DrawBannerStep.
// The lines are copied, because they are often in gStringVar4.
static void ShowBanner(const u8 *line1, const u8 *line2, u16 duration)
{
    CopyBannerLine(sDungeon->bannerLines[0], line1);
    CopyBannerLine(sDungeon->bannerLines[1], line2);
    sDungeon->bannerStep = 1;
    sDungeon->bannerTimer = duration;
    sDungeon->shopPrompt = FALSE;
}

static void DrawBannerStep(void)
{
    const u8 *line;

    if (sDungeon->bannerStep == 1)
    {
        line = sDungeon->bannerLines[0];
        CopyToWindowPixelBuffer(WIN_BANNER, sHudBannerGfx, sizeof(sHudBannerGfx), 0);
        Print(WIN_BANNER, GetStringCenterAlignXOffset(FONT_SMALL_NARROW, line, 22 * 8), 3, sTextYellow, line);
        sDungeon->bannerStep = 2;
    }
    else
    {
        line = sDungeon->bannerLines[1];
        Print(WIN_BANNER, GetStringCenterAlignXOffset(FONT_SMALL_NARROW, line, 22 * 8), 16, sTextWhite, line);
        PutWindowTilemap(WIN_BANNER);
        CopyWindowToVram(WIN_BANNER, COPYWIN_GFX);
        CopyBgTilemapBufferToVram(0);
        sDungeon->bannerStep = 0;
    }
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
    u8 digits[5];
    u32 count = 0;
    u32 i;
    u8 spriteId;

    if (!GetSetting(OPTION_DAMAGE))
        return;
    if (damage > 99999)
        damage = 99999;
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

// Shots, numbers and bars need some sprites as well
#define ENEMY_SPRITE_RESERVE 10
#define ENEMY_SPRITES_PER_FRAME 2

static u32 CountFreeSprites(void)
{
    u32 i;
    u32 count = 0;

    for (i = 0; i < MAX_SPRITES; i++)
    {
        if (!gSprites[i].inUse)
            count++;
    }
    return count;
}

// Trying again in every frame when the sprites or their tiles have run out would take several frames each time.
static void CreateEnemySprite(struct Enemy *enemy)
{
    const struct EnemyKind *kind = &sEnemyKinds[enemy->kind];
    struct Sprite *sprite;

    // Making a sprite takes long. When many enemies come into sight at once, they appear over a few frames
    if (sDungeon->spriteRetryTimer != 0 || sDungeon->spritesMade >= ENEMY_SPRITES_PER_FRAME)
        return;
    sDungeon->spritesMade++;
    if (CountFreeSprites() < ENEMY_SPRITE_RESERVE)
    {
        sDungeon->spriteRetryTimer = 20;
        return;
    }
    enemy->spriteId = CreateInfinityActor(enemy->species, enemy->kind == KIND_MEGA);
    if (enemy->spriteId == MAX_SPRITES)
        sDungeon->spriteRetryTimer = 60;
    if (enemy->spriteId != MAX_SPRITES && (enemy->kind == KIND_SHINY || enemy->kind == KIND_FUSION))
        gSprites[enemy->spriteId].oam.paletteNum = IndexOfSpritePaletteTag(TAG_SHINY_ENEMY);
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
    if (enemy->statusSpriteId != MAX_SPRITES)
    {
        DestroySprite(&gSprites[enemy->statusSpriteId]);
        enemy->statusSpriteId = MAX_SPRITES;
    }
    if (enemy->reserveBarSpriteId != MAX_SPRITES)
    {
        DestroySprite(&gSprites[enemy->reserveBarSpriteId]);
        enemy->reserveBarSpriteId = MAX_SPRITES;
    }
}

// The small image above a Pokémon. It only exists while there is something to show.
// The search for a free sprite looks at all of them. When there is none, the others wait for the next frame,
// instead of searching again for each enemy.
static u8 CreateSpriteIfFree(const struct SpriteTemplate *template, u8 subpriority)
{
    u8 spriteId;

    if (sDungeon->noFreeSprite)
        return MAX_SPRITES;
    spriteId = CreateSprite(template, 0, 0, subpriority);
    if (spriteId == MAX_SPRITES)
        sDungeon->noFreeSprite = TRUE;
    return spriteId;
}

static void UpdateStatusSprite(u8 *spriteId, bool32 visible, u32 icon, s32 x, s32 y)
{
    struct Sprite *sprite;

    if (!visible)
    {
        if (*spriteId != MAX_SPRITES)
            DestroySprite(&gSprites[*spriteId]);
        *spriteId = MAX_SPRITES;
        return;
    }
    if (*spriteId == MAX_SPRITES)
        *spriteId = CreateSpriteIfFree(&sStatusTemplate, 0);
    if (*spriteId == MAX_SPRITES)
        return;
    sprite = &gSprites[*spriteId];
    sprite->oam.tileNum = GetSpriteTileStartByTag(TAG_STATUS) + icon;
    PlaceSprite(sprite, x, y);
}

// The enemies keep up with a mega evolution, for HP and attack
static u32 GetEnemyMegaPercent(void)
{
    return sRunExtra.mega ? 100 + MEGA_ENEMY_PERCENT : 100;
}

// The stat boosts of the player make the enemies stronger in a mirrored way, by half of the boost:
// attack gives them defense, defense gives them attack, HP gives them speed, and speed gives them HP.
// In permille, 1000 for none.
static u32 GetEnemyMirrorPermille(u32 boost)
{
    u32 count = sRun.boosts[boost];

    if (boost == CHEST_SPEED_BOOST)
        return 1000 + ENEMY_BOOST_PERMILLE / 2 * min(count, MAX_SPEED_BOOSTS); // The player gets only 5% from it
    return 1000 + ENEMY_BOOST_PERMILLE * count;
}

// For HP and attack. The big ones are much stronger anyway.
static u32 GetEnemyBigPercent(const struct Enemy *enemy)
{
    return enemy->big ? 150 + enemy->species % 11 : 100;
}

// Beyond ENDLESS_FLOOR, for HP and attack
static u32 GetEnemyEndlessPercent(void)
{
    if (sRun.normalMode || sRun.floor <= ENDLESS_FLOOR)
        return 100;
    return 100 + (sRun.floor - ENDLESS_FLOOR) * ENDLESS_PERCENT;
}

// For the functions that work with GetInfinityMon
static u16 GetEnemyMon(const struct Enemy *enemy)
{
    return enemy->kind == KIND_FUSION ? MON_FUSED_ENEMY : enemy->species;
}

static u32 ApplyEnemyHpBoosts(const struct Enemy *enemy, u32 hp)
{
    return hp * GetEnemyMirrorPermille(CHEST_SPEED_BOOST) / 1000 * GetEnemyMegaPercent() / 100 * GetEnemyBigPercent(enemy) / 100
         * GetEnemyEndlessPercent() / 100;
}

static u32 ApplyEnemyAttackBoosts(const struct Enemy *enemy, u32 damage)
{
    return damage * GetEnemyMirrorPermille(CHEST_DEFENSE_BOOST) / 1000 * GetEnemyMegaPercent() / 100 * GetEnemyBigPercent(enemy) / 100
         * GetEnemyEndlessPercent() / 100;
}

// ABILITY_COUNT if it is no boss
static u32 GetBossAbility(const struct Enemy *enemy)
{
    u32 i;

    if (enemy->kind != KIND_BOSS)
        return ABILITY_COUNT;
    for (i = 0; i < ARRAY_COUNT(sBosses); i++)
    {
        if (sBosses[i].species == enemy->species)
            return sBosses[i].ability;
    }
    return ABILITY_COUNT;
}

static bool32 HasBossEffect(const struct Enemy *enemy, u32 effect)
{
    u32 ability = GetBossAbility(enemy);

    return ability != ABILITY_COUNT && sBossAbilities[ability].effect == effect;
}

// Whether a boss with this effect is still there, for those that change what the player can do
static bool32 IsBossEffectActive(u32 effect)
{
    u32 i;
    struct Enemy *enemy;

    for (i = 0; i < sDungeon->enemyCount; i++)
    {
        enemy = &sDungeon->enemies[i];
        if (enemy->active && !enemy->dying && enemy->hp != 0 && HasBossEffect(enemy, effect))
            return TRUE;
    }
    return FALSE;
}

static void SetEnemyStats(struct Enemy *enemy)
{
    u16 species = GetEnemyMon(enemy);
    const struct InfinityMon *info = GetInfinityMon(species);
    u32 hp;

    hp = ApplyEnemyHpBoosts(enemy, CalcMaxHp(species, enemy->level) * sEnemyKinds[enemy->kind].hp
                                   * sEnemyHpFactors[GetDifficulty()] / 100);
    enemy->maxHp = min(hp, MAX_HP);
    enemy->toughness = min(max(hp / (MAX_HP / 100), 100), 0xFFFF); // So that they get stronger without an end
    if (HasBossEffect(enemy, ABILITY_EFFECT_STURDY)) // So that it does not take too long
        enemy->maxHp = enemy->maxHp * 85 / 100;
    else if (HasBossEffect(enemy, ABILITY_EFFECT_FULL_SHIELD) || HasBossEffect(enemy, ABILITY_EFFECT_PRISM))
        enemy->maxHp = enemy->maxHp * 90 / 100;
    enemy->ranged = enemy->big || info->baseSpAttack > info->baseAttack;
    enemy->speed = CalcEnemySpeed(species) * GetEnemyMirrorPermille(CHEST_HP_BOOST) / 1000;
    if (HasCondition(CONDITION_FAST))
        enemy->speed = enemy->speed * 13 / 10;
    enemy->hovers = DoesSpeciesHover(species);
}

// Returns NULL if there are too many.
static struct Enemy *SpawnEnemy(u8 kind, u8 group, u16 species, u32 level, u32 cell)
{
    struct Enemy *enemy = sDungeon->enemies;

    if (sDungeon->enemyCount < MAX_ENEMIES)
    {
        enemy = &sDungeon->enemies[sDungeon->enemyCount++];
    }
    else // The place of one that was defeated
    {
        while (enemy->active)
        {
            if (++enemy == &sDungeon->enemies[MAX_ENEMIES])
                return NULL;
        }
        memset(enemy, 0, sizeof(*enemy));
    }
    enemy->kind = kind;
    enemy->group = group;
    enemy->species = species;
    enemy->level = level;
    enemy->x = Q_8((cell % MAP_SIZE) * 16 + 8);
    enemy->y = Q_8((cell / MAP_SIZE) * 16 + 8);
    enemy->active = TRUE;
    enemy->big = kind >= KIND_MEGA;
    SetEnemyStats(enemy);
    enemy->hp = enemy->maxHp;
    enemy->shootTimer = 25 + Random() % 42 + GetEarlyDelay();
    enemy->spriteId = MAX_SPRITES;
    enemy->barSpriteId = MAX_SPRITES;
    enemy->auraSpriteId = MAX_SPRITES;
    enemy->statusSpriteId = MAX_SPRITES;
    enemy->reserveBarSpriteId = MAX_SPRITES;
    enemy->extraBar = enemy->big;
    sDungeon->enemiesLeft++;
    return enemy;
}

static bool32 IsSpecialSpecies(u16 species)
{
    return gInfinityMons[species].flags & MON_FLAG_SPECIAL;
}

// Only finds Pokémon of which exactly the given ones of MON_FLAG_SPECIAL and MON_FLAG_MEGA are set.
// Without MON_FLAG_MEGA, it does not matter.
static u16 RandomSpeciesWith(u32 flags, u32 minTotal, u32 maxTotal)
{
    u32 i, total;
    u16 species;

    for (i = 0; i < 2000; i++)
    {
        species = 1 + Random() % (MON_COUNT - 1);
        if ((gInfinityMons[species].flags & (MON_FLAG_SPECIAL | MON_FLAG_PARADOX | (flags & MON_FLAG_MEGA))) != flags)
            continue;
        total = GetBaseStatTotal(species);
        if (total >= minTotal && total <= maxTotal)
            return species;
    }
    return MON_CLEFAIRY;
}

static bool32 LivesInCave(u16 species, u8 theme)
{
    u32 i;
    const u8 *types = gInfinityMons[species].types;

    for (i = 0; i < ARRAY_COUNT(sThemeTypes[theme]); i++)
    {
        if (types[0] == sThemeTypes[theme][i] || types[1] == sThemeTypes[theme][i])
            return TRUE;
    }
    return FALSE;
}

static u16 RandomSpecies(u32 block)
{
    u32 tries = Random() % 100 < 70 ? 12 : 1; // Some strangers are in every cave
    u16 species;

    block = min(block, ARRAY_COUNT(sEnemyStatTotals) - 1);
    do
    {
        species = RandomSpeciesWith(0, sEnemyStatTotals[block][0], sEnemyStatTotals[block][1]);
    } while (--tries != 0 && !LivesInCave(species, sDungeon->theme));
    return species;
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

// From DEEP_FLOOR on, strong Pokémon of all kinds come more often, some of them with a horde.
static void SpawnDeepElites(u32 block, u32 level)
{
    u32 i, cell, group, count;
    u16 species;
    u8 kind;

    for (count = 1 + Random() % 2 + (GetDepth() >= DEEP_FLOOR + 40); count != 0; count--)
    {
        cell = RandomFloorCell(10);
        group = StartGroup();
        switch (Random() % 4)
        {
        case 0:
            kind = KIND_LEGENDARY;
            species = RandomSpeciesWith(MON_FLAG_SPECIAL, 480, 999);
            break;
        case 1:
            kind = KIND_LEGENDARY;
            species = RandomSpeciesWith(MON_FLAG_PARADOX, 450, 999);
            break;
        case 2:
            if (sDungeon->shinyTier == 0 && sDungeon->fusionPartner == MON_NONE) // The shiny one or the fusion takes the palette of the aura
            {
                kind = KIND_TOTEM;
                species = RandomSpecies(block + 1);
                break;
            }
        default:
            kind = KIND_MEGA;
            species = RandomSpeciesWith(MON_FLAG_MEGA, 400, 999);
            break;
        }
        SpawnEnemy(kind, group, species, level + 2, cell);
        if (Chance(50))
        {
            species = RandomSpecies(block);
            for (i = 4 + Random() % 2; i != 0; i--)
                SpawnEnemy(KIND_HORDE, group, species, level, RandomFloorCellNear(cell));
        }
    }
}

// Two Pokémon in one, with some others. It uses the palette of a shiny one, so there can only be one of them.
static void SpawnFusion(u32 block, u32 level)
{
    u32 cell = RandomFloorCell(10);
    u32 group = StartGroup();
    u16 species = RandomSpecies(block + 1);
    u16 partner;

    do
        partner = RandomSpecies(block + 1);
    while (partner == species);
    sDungeon->fusionPartner = partner;
    FuseInfinityMons(&gInfinityFusedEnemy, &gInfinityMons[species], &gInfinityMons[partner]);
    LoadInfinityActorColors(TAG_SHINY_ENEMY, species, &gInfinityMons[partner], 0);
    SpawnEnemy(KIND_FUSION, group, species, level + 2, cell);
    SpawnEnemy(KIND_NORMAL, group, RandomSpecies(block), level, RandomFloorCellNear(cell));
    SpawnEnemy(KIND_NORMAL, group, RandomSpecies(block), level, RandomFloorCellNear(cell));
}

// All of these become more likely from floor to floor.
static void SpawnSpecials(u32 block, u32 level)
{
    u32 floor = GetDepth();
    u32 cell, group;
    u16 species;
    u8 kit;

    if (HasCondition(CONDITION_HORDES) || (floor >= 2 && Chance(min(15 + floor * 2, 85))))
        SpawnHorde(block, level);
    if ((HasCondition(CONDITION_HORDES) && floor >= 4) || (floor >= 20 && Chance(min(floor, 70))))
        SpawnHorde(block, level);
    if (floor >= 2 && Chance(4 + GetLuck() * 2))
    {
        do
            species = RandomSpecies(block);
        while (!FindDexKit(species, &kit)); // It has to be good as a starter
        sDungeon->shinyTier = Chance(10) ? 3 : Chance(33) ? 2 : 1;
        LoadInfinityActorColors(TAG_SHINY_ENEMY, species, NULL, sDungeon->shinyTier);
        SpawnEnemy(KIND_SHINY, StartGroup(), species, level + sDungeon->shinyTier - 1, RandomFloorCell(8));
    }
    else if (!sRun.normalMode && floor >= FUSED_ENEMY_FLOOR && Chance(min(floor / 2 + 5, 60)))
    {
        SpawnFusion(block, level);
    }
    else if (floor >= 4 && Chance(min(5 + floor, 45))) // The palette is taken if there is a shiny one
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
        SpawnEnemy(KIND_MEGA, group, RandomSpeciesWith(MON_FLAG_MEGA, 400, 999), level + 1, RandomFloorCell(10));
    }
    if (floor >= 12 && Chance(min(floor / 2, 35)))
    {
        group = StartGroup();
        SpawnEnemy(KIND_LEGENDARY, group, RandomSpeciesWith(MON_FLAG_SPECIAL, 480, 570 + floor),
                   level + 1, RandomFloorCell(10));
    }
    if (sRunExtra.mega && floor >= 2) // A mega rival on every floor once the player has mega evolved
        SpawnEnemy(KIND_MEGA, StartGroup(), RandomSpeciesWith(MON_FLAG_MEGA, 400, 999), level + 2, RandomFloorCell(10));
    if (floor >= DEEP_FLOOR)
        SpawnDeepElites(block, level);
}

static u32 GetFloorLevel(void)
{
    u32 block = GetFloorBlock();
    u32 level;

    if (sBossRush)
        return RUSH_START_LEVEL + (sRun.floor - 1) * RUSH_LEVELS;
    // The level rises on every floor. It goes on from the one before where a new block starts
    level = min(5 + block * 8 + block * block / 3 + (GetDepth() - 1) % FLOORS_PER_BLOCK * (1 + block / 3),
                    MAX_ENEMY_LEVEL);

    if (!sRun.normalMode && sRun.floor > ENDLESS_FLOOR) // Slower than before, but without an end
        level = MAX_ENEMY_LEVEL + (sRun.floor - ENDLESS_FLOOR) * ENDLESS_LEVELS;
    if (sRun.normalMode) // It has to be possible to win
        level = min(level, 4 + GetDepth() * 3 / 2);
    if (sRun.floor < 5)
        level -= (5 - sRun.floor) / 2; // For an easier start, see GetEarlyDelay as well
    return level;
}

static void SpawnEnemies(void)
{
    u32 i, cell, group, boss;
    u32 block = GetFloorBlock();
    u32 count = min(9 + GetDepth() / 4, 14);
    u32 level = GetFloorLevel();

    if (sBossRush) // Nobody but the boss, except for those that it calls
    {
        SpawnEnemy(KIND_BOSS, StartGroup(), sBosses[sRushOrder[sRun.floor - 1]].species, level, RandomFloorCell(10));
        sDungeon->bossTimer = 120;
    }
    else if (IsBossFloor())
    {
        boss = GetDepth() / BOSS_INTERVAL - 1; // The normal mode skips some, to get to the strong ones
        cell = RandomFloorCell(10);
        group = StartGroup();
        SpawnEnemy(KIND_BOSS, group, sBosses[IsFinalFloor() && !IsShortRun() ? ARRAY_COUNT(sBosses) - 1 : boss % ARRAY_COUNT(sBosses)].species,
                   level + 3, cell);
        sDungeon->bossTimer = 120;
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
    npc->spriteId = CreateInfinityActor(species, FALSE);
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
        if (sBossRush) // There are no other floors to find some
            SpawnPickupInRandomCell(PICKUP_CHEST, 6);
        return;
    }

    for (i = 0; i < chests; i++)
        SpawnPickupInRandomCell(PICKUP_CHEST, 6);
    if (!HasCondition(CONDITION_ALONE) && Chance(12 + GetLuck() * 4))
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

// The palette tag of an aura that nobody on the floor has
static u16 FindSpareAura(void)
{
    bool32 used[3] = {sRunExtra.mega, FALSE, FALSE};
    u32 i;

    for (i = 0; i < sDungeon->enemyCount; i++)
    {
        if (sDungeon->enemies[i].big)
            used[sEnemyKinds[sDungeon->enemies[i].kind].auraPalTag - TAG_AURA] = TRUE;
        if (sDungeon->enemies[i].kind == KIND_SHINY || sDungeon->enemies[i].kind == KIND_FUSION)
            used[TAG_SHINY_ENEMY - TAG_AURA] = TRUE;
    }
    return !used[2] ? TAG_AURA + 2 : !used[0] ? TAG_AURA : TAG_AURA + 1;
}

// Now and then there is a second portal that skips floors. It is open from the start.
static void TrySpawnRarePortal(void)
{
    struct Dungeon *d = sDungeon;
    u32 skip = (Chance(25) ? 20 : 10) / GetDepthScale();
    u32 cell;
    s32 dx, dy;

    if (sTimeMode != TIME_MODE_NONE) // Records would only be luck
        return;
    if (sRun.floor < RARE_PORTAL_MIN_FLOOR || IsBossFloor() || !Chance(3 + GetLuck()))
        return;
    if (GetLastFloor() != 0 && sRun.floor + skip >= GetLastFloor())
        skip = 10 / GetDepthScale();
    if (GetLastFloor() != 0 && sRun.floor + skip >= GetLastFloor())
        return;
    cell = RandomFloorCell(8);
    d->rarePortalX = (cell % MAP_SIZE) * 16 + 8;
    d->rarePortalY = (cell / MAP_SIZE) * 16 + 8;
    dx = d->rarePortalX - d->portalX;
    dy = d->rarePortalY - d->portalY;
    if (dx * dx + dy * dy < 40 * 40)
        return;
    LoadSpritePalette(&sRarePortalPalette);
    d->rarePortalSpriteId = CreateSprite(&sRarePortalTemplate, 0, 0, 250);
    if (d->rarePortalSpriteId != MAX_SPRITES)
    {
        d->rarePortalSkip = skip;
        if (IndexOfSpritePaletteTag(TAG_RARE_PORTAL) == 0xFF) // The player has the last palette
            gSprites[d->rarePortalSpriteId].oam.paletteNum = LoadInfinityColors(FindSpareAura(), sRarePortalPal);
    }
}

static void SetUpSpace(void)
{
    SpawnPickup(PICKUP_CHEST, 5 * 16 + 8, 9 * 16 + 8, 0);
    if (!HasCondition(CONDITION_ALONE) && Random() % 2 == 0)
        SpawnNpc(0, NPC_RARE, RandomSpecies(GetFloorBlock() + 2), RandomFloorCell(6));
    sDungeon->portalOpen = TRUE;
}

static void CreateAllySprites(void)
{
    u32 i;

    for (i = 0; i < sRun.allyCount; i++)
        sDungeon->allies[i].spriteId = CreateInfinityActor(sRun.allies[i], IsAllyMega(sRun.allies[i]));
}

static void DestroyAllySprites(void)
{
    u32 i;

    for (i = 0; i < sRun.allyCount; i++)
        FreeAndDestroyMonIconSprite(&gSprites[sDungeon->allies[i].spriteId]);
}

// If the team is full, the one that joined first after the helpers leaves.
static void AddAlly(u16 species, s32 x, s32 y)
{
    u32 i;
    struct Ally *ally;

    if (HasCondition(CONDITION_ALONE)) // Nobody helps in this challenge
    {
        AddToDex(DEX_OWNED, species);
        return;
    }
    DestroyAllySprites();
    if (sRun.allyCount == MAX_ALLIES)
    {
        for (i = GetHelperCount() + 1; i < MAX_ALLIES; i++)
        {
            sRun.allies[i - 1] = sRun.allies[i];
            sDungeon->allies[i - 1] = sDungeon->allies[i];
            sDungeon->allyDamage[i - 1] = sDungeon->allyDamage[i];
        }
        sRun.allyCount--;
    }
    ally = &sDungeon->allies[sRun.allyCount];
    sDungeon->allyDamage[sRun.allyCount] = 0;
    ally->x = x;
    ally->y = y;
    ally->place = sRun.allyCount;
    sRun.allies[sRun.allyCount++] = species;
    sRun.hadHelper = TRUE;
    AddToDex(DEX_OWNED, species);
    CreateAllySprites();
}

// Another attack for B, and some of the items from the chests.
static void ChooseOffers(void)
{
    u8 items[CHEST_ITEM_COUNT];
    u32 i, pick;
    u32 count = 0;

    sDungeon->offerCount = 0;
    if (GetLevel() >= SPECIAL_B_LEVEL)
        sDungeon->offers[sDungeon->offerCount++] = SHOP_ATTACK_B;
    for (i = CHEST_LEVEL_CANDY; i < CHEST_ITEM_COUNT; i++)
        items[count++] = i;
    while (sDungeon->offerCount < SHOP_OFFERS)
    {
        pick = Random() % count;
        sDungeon->offers[sDungeon->offerCount++] = items[pick];
        items[pick] = items[--count];
    }
    if (!sRun.normalMode && Chance(40))
        sDungeon->offers[SHOP_OFFERS - 1] = ITEM_SPLICER;
}

// There is nobody to rescue in the boss rush, so some Pokémon wait in the rest area.
static void OfferRushHelpers(void)
{
    u32 i;
    u16 species;

    sRun.rescuedCount = 0;
    while (sRun.rescuedCount < RUSH_HELPERS)
    {
        species = RandomSpecies(GetFloorBlock() + 2);
        for (i = 0; i < sRun.rescuedCount && sRun.rescued[i] != species; i++)
            ;
        if (i == sRun.rescuedCount) // All different
            sRun.rescued[sRun.rescuedCount++] = species;
    }
}

static void SetUpRestArea(void)
{
    u32 i, count;
    struct Npc *npc;

    if (sBossRush)
        OfferRushHelpers();
    count = HasCondition(CONDITION_ALONE) ? 0 : sRun.allyCount + sRun.rescuedCount;

    if (count != 0 || sRunExtra.fusion != MON_NONE) // A fusion can be split here
    {
        DestroyAllySprites();
        for (i = 0; i < count; i++)
        {
            SpawnNpc(i, NPC_RESCUED, i < sRun.allyCount ? sRun.allies[i] : sRun.rescued[i - sRun.allyCount], 0);
            npc = &sDungeon->npcs[i];
            npc->x = Q_8(MAP_SIZE * 8 - (count - 1) * 13 + i * 26);
            npc->y = Q_8(15 * 16 + 14);
        }
        sRun.allyCount = 0;
        sDungeon->choiceCount = count;
        sDungeon->chooseHelper = TRUE;
    }
    sRun.rescuedCount = 0;
    SpawnPickup(PICKUP_CHEST, 20 * 16 + 8, 17 * 16 + 8, 0);
    if (sBossRush && sRun.floor == 0) // More to prepare with
    {
        SpawnPickup(PICKUP_CHEST, 20 * 16 + 8, 13 * 16 + 8, 0);
        SpawnPickup(PICKUP_CHEST, 11 * 16 + 8, 13 * 16 + 8, 0);
    }
    SpawnNpc(SHOP_NPC, NPC_SHOP, MON_KECLEON, 17 * MAP_SIZE + 11);
    ChooseOffers();
    sRun.hp = sDungeon->maxHp;
    sDungeon->portalOpen = TRUE;
}

// ---------------------------------------------------------------------------
// Small map: a transparent sprite with 2x2 pixels for each cell
// ---------------------------------------------------------------------------

// Colors of the UI palette
enum {
    MAP_COLOR_PLAYER = 2,
    MAP_COLOR_GOAL = 3,
    MAP_COLOR_CHEST = 4,
    MAP_COLOR_ENEMY = 5,
    MAP_COLOR_FLOOR = 9,
    MAP_COLOR_PORTAL = 8,
};

static void SetMapCell(u32 cell, u32 color)
{
    u32 x = cell % MAP_SIZE;
    u32 y = cell / MAP_SIZE;
    u8 *pixels = (u8 *)sDungeon->mapGfx + (y / 4 * 8 + x / 4) * TILE_SIZE_4BPP + y % 4 * 8 + x % 4;

    pixels[0] = pixels[4] = color | (color << 4);
}

// Everything that is in view now. Only looks at cells within the map, which IsFloorCell would refuse anyway.
static void ExploreMap(void)
{
    s32 x, y;
    s32 centerX = PX(sDungeon->playerX) >> 4;
    s32 centerY = PX(sDungeon->playerY) >> 4;
    s32 left = max(centerX - 7, 0);
    s32 right = min(centerX + 7, MAP_SIZE - 1);
    s32 top = max(centerY - 5, 0);
    s32 bottom = min(centerY + 5, MAP_SIZE - 1);
    const bool8 *isFloor;
    bool8 *explored;

    for (y = top; y <= bottom; y++)
    {
        isFloor = sDungeon->isFloor[y];
        explored = sDungeon->explored[y];
        for (x = left; x <= right; x++)
        {
            if (!isFloor[x] || explored[x])
                continue;
            sDungeon->explored[y][x] = TRUE;
            SetMapCell(y * MAP_SIZE + x, MAP_COLOR_FLOOR);
            sDungeon->mapChanged = TRUE;
        }
    }
}

static void AddMapMarker(s32 x, s32 y, u32 color, bool32 always)
{
    s32 cellX = PX(x) >> 4;
    s32 cellY = PX(y) >> 4;

    if (cellX < 0 || cellY < 0 || cellX >= MAP_SIZE || cellY >= MAP_SIZE || sDungeon->markerCount == MAX_MAP_MARKERS
     || (!always && !sDungeon->explored[cellY][cellX]))
        return;
    sDungeon->markerCells[sDungeon->markerCount++] = cellY * MAP_SIZE + cellX;
    SetMapCell(cellY * MAP_SIZE + cellX, color);
}

static void DrawMapMarkers(void)
{
    struct Dungeon *d = sDungeon;
    u32 i, cell;

    for (i = 0; i < d->markerCount; i++)
    {
        cell = d->markerCells[i];
        SetMapCell(cell, d->explored[cell / MAP_SIZE][cell % MAP_SIZE] ? MAP_COLOR_FLOOR : 0);
    }
    d->markerCount = 0;
    AddMapMarker(Q_8(d->portalX), Q_8(d->portalY), MAP_COLOR_PORTAL, d->portalOpen);
    if (d->rarePortalSkip != 0)
        AddMapMarker(Q_8(d->rarePortalX), Q_8(d->rarePortalY), MAP_COLOR_GOAL, FALSE);
    for (i = 0; i < MAX_PICKUPS; i++)
    {
        if (!d->pickups[i].active)
            continue;
        if (d->pickups[i].kind == PICKUP_SHARD)
            AddMapMarker(d->pickups[i].x, d->pickups[i].y, MAP_COLOR_GOAL, FALSE);
        else if (d->pickups[i].kind == PICKUP_CHEST && d->pickups[i].value == 0)
            AddMapMarker(d->pickups[i].x, d->pickups[i].y, MAP_COLOR_CHEST, FALSE);
    }
    for (i = 0; i < 2; i++)
    {
        if (d->npcs[i].kind != NPC_NONE)
            AddMapMarker(d->npcs[i].x, d->npcs[i].y, MAP_COLOR_GOAL, FALSE);
    }
    for (i = 0; i < d->enemyCount; i++)
    {
        if (CanHitEnemy(&d->enemies[i]))
            AddMapMarker(d->enemies[i].x, d->enemies[i].y, MAP_COLOR_ENEMY, d->enemiesLeft <= 3);
    }
    if (d->markerCount == MAX_MAP_MARKERS)
        d->markerCount--; // Always room for the player
    AddMapMarker(d->playerX, d->playerY, MAP_COLOR_PLAYER, TRUE);
    d->mapChanged = TRUE;
}

static void UpdateMap(void)
{
    struct Dungeon *d = sDungeon;
    struct Sprite *sprite;

    if (GetSetting(OPTION_MAP) == MAP_OFF || sRun.area != AREA_DUNGEON)
    {
        if (d->mapSpriteId != MAX_SPRITES)
            DestroySprite(&gSprites[d->mapSpriteId]);
        d->mapSpriteId = MAX_SPRITES;
        return;
    }
    if (d->mapSpriteId == MAX_SPRITES)
    {
        d->mapSpriteId = CreateSprite(&sMapTemplate, DISPLAY_WIDTH - 28, 44, 254); // Behind the Pokémon
        if (d->mapSpriteId == MAX_SPRITES)
            return;
        sprite = &gSprites[d->mapSpriteId];
        sprite->oam.objMode = ST_OAM_OBJ_BLEND;
    }
    if (d->frame % 16 == 1)
        DrawMapMarkers();
    if (d->mapChanged)
    {
        d->mapChanged = FALSE;
        RequestDma3Copy(d->mapGfx, (u8 *)OBJ_VRAM0 + GetSpriteTileStartByTag(TAG_MAP) * TILE_SIZE_4BPP,
                        sizeof(d->mapGfx), 1);
    }
}

// Set up after everything else, so that the screen is complete.
static void LoadMap(void)
{
    struct SpriteSheet sheet;

    sheet.data = sDungeon->mapGfx;
    sheet.size = sizeof(sDungeon->mapGfx);
    sheet.tag = TAG_MAP;
    LoadSpriteSheet(&sheet);
    SetGpuReg(REG_OFFSET_BLDCNT, BLDCNT_TGT2_BG1 | BLDCNT_TGT2_BG2 | BLDCNT_TGT2_OBJ | BLDCNT_TGT2_BD);
    SetGpuReg(REG_OFFSET_BLDALPHA, BLDALPHA_BLEND(11, 6));
    ExploreMap();
}

// Which pixels fog fills first (a 4x4 Bayer matrix)
static const u8 sFogPattern[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};

// A small random number for the weather, so that the floor itself stays as it would be without
static u32 NextWeatherRandom(u32 *seed)
{
    *seed = *seed * 1103515245 + 12345;
    return *seed >> 16;
}

static void SetWeatherPixel(u32 *tile, s32 x, s32 y, u32 color)
{
    if (x >= 0 && x < 8 && y >= 0 && y < 8)
        tile[y] |= color << (x * 4);
}

// Tiles with one particle each, or for fog, four levels of thickness with two looks each
static void DrawWeatherTile(u32 *tile, const struct Weather *weather, u32 index, u32 *seed)
{
    u32 i, color;
    s32 x, y;

    for (i = 0; i < 8; i++)
        tile[i] = 0;
    if (weather->shape == WEATHER_SHAPE_FOG) // An even pattern looks like a veil, random pixels like noise
    {
        for (i = 0; i < 64; i++)
        {
            if (sFogPattern[(i / 8) % 4][i % 4] < (index / 2 + 1) * 2)
                SetWeatherPixel(tile, i % 8, i / 8, 1 + index % 2);
        }
        return;
    }
    color = 1 + index % 3;
    x = 1 + NextWeatherRandom(seed) % 6;
    y = 1 + NextWeatherRandom(seed) % 5;
    switch (weather->shape)
    {
    case WEATHER_SHAPE_SPARKLE:
        SetWeatherPixel(tile, x, y, color);
        SetWeatherPixel(tile, x - 1, y, color);
        SetWeatherPixel(tile, x + 1, y, color);
        SetWeatherPixel(tile, x, y - 1, color);
        SetWeatherPixel(tile, x, y + 1, color);
        break;
    case WEATHER_SHAPE_DOT:
        SetWeatherPixel(tile, x, y, color);
        if (index % 4 == 0)
            SetWeatherPixel(tile, x, y + 1, color);
        break;
    case WEATHER_SHAPE_FLAKE:
        SetWeatherPixel(tile, x, y, color);
        SetWeatherPixel(tile, x + 1, y, color);
        SetWeatherPixel(tile, x, y + 1, color);
        SetWeatherPixel(tile, x + 1, y + 1, color);
        break;
    case WEATHER_SHAPE_DASH:
        for (i = 0; i < 3 + index % 3; i++)
            SetWeatherPixel(tile, x - 2 + i, y, color);
        break;
    case WEATHER_SHAPE_STREAK:
        for (i = 0; i < 4; i++)
            SetWeatherPixel(tile, x + 1 - i / 2, i + (y > 3 ? 3 : y), color);
        break;
    }
}

// Fills the background of the weather. Fog gets thicker and thinner over the map.
static void SetUpWeather(u32 theme)
{
    const struct Weather *weather = &sThemeWeathers[theme];
    u16 *tilemap = (u16 *)BG_SCREEN_ADDR(MAPBASE_WEATHER);
    u32 tile[8];
    u8 thickness[4][4];
    u32 seed = sRun.floor * 2654435761u + theme;
    u32 i, x, y, value, fx, fy;

    for (i = 0; i <= WEATHER_PARTICLES; i++)
    {
        if (i != 0)
            DrawWeatherTile(tile, weather, i - 1, &seed);
        else
            memset(tile, 0, sizeof(tile));
        CpuCopy32(tile, (void *)(BG_CHAR_ADDR(CHARBASE_WEATHER) + (WEATHER_TILE + i) * TILE_SIZE_4BPP), sizeof(tile));
    }
    for (i = 0; i < 16; i++)
        thickness[i / 4][i % 4] = NextWeatherRandom(&seed) % 5;
    for (y = 0; y < 32; y++)
    {
        for (x = 0; x < 32; x++)
        {
            if (weather->shape == WEATHER_SHAPE_FOG) // Mixes the thickness of the four nearest points
            {
                fx = x % 8;
                fy = y % 8;
                value = (thickness[y / 8][x / 8] * (8 - fx) * (8 - fy) + thickness[y / 8][(x / 8 + 1) % 4] * fx * (8 - fy)
                       + thickness[(y / 8 + 1) % 4][x / 8] * (8 - fx) * fy + thickness[(y / 8 + 1) % 4][(x / 8 + 1) % 4] * fx * fy) / 64;
                i = value == 0 ? 0 : (value - 1) * 2 + 1 + NextWeatherRandom(&seed) % 2;
            }
            else
            {
                i = NextWeatherRandom(&seed) % 64 < weather->density ? 1 + NextWeatherRandom(&seed) % WEATHER_PARTICLES : 0;
            }
            tilemap[y * 32 + x] = (WEATHER_TILE + i) | (PAL_WEATHER << 12);
        }
    }
    LoadPalette(weather->colors, BG_PLTT_ID(PAL_WEATHER) + 1, sizeof(weather->colors));
    SetGpuReg(REG_OFFSET_BLDCNT, GetGpuReg(REG_OFFSET_BLDCNT) | BLDCNT_TGT1_BG3 | BLDCNT_EFFECT_BLEND);
    sDungeon->hasWeather = TRUE;
    ShowBg(3);
}

// Moves with the camera, and drifts and sways by itself
static void UpdateWeather(s32 x, s32 y)
{
    const struct Weather *weather = &sThemeWeathers[sDungeon->theme];
    u32 frame = sDungeon->frame;
    u32 i;

    x -= (s32)(frame * weather->speedX) / 16;
    y -= (s32)(frame * weather->speedY) / 16;
    if (weather->sway != 0)
        x += gSineTable[(frame * 2) & 0xFF] * weather->sway / 256;
    SetGpuReg(REG_OFFSET_BG3HOFS, x);
    SetGpuReg(REG_OFFSET_BG3VOFS, y);
    if (weather->twinkle && frame % 12 == 0)
    {
        for (i = 0; i < 3; i++)
        {
            gPlttBufferUnfaded[BG_PLTT_ID(PAL_WEATHER) + 1 + i] = weather->colors[(i + frame / 12) % 3];
            gPlttBufferFaded[BG_PLTT_ID(PAL_WEATHER) + 1 + i] = weather->colors[(i + frame / 12) % 3];
        }
    }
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
    if (sDungeon->hasWeather)
        UpdateWeather(x, y);
}

// Which one of a fusion gives the shape
static u16 GetPlayerBody(void)
{
    return sRunExtra.fusionMain ? sRunExtra.fusion : sRun.species;
}

static bool32 IsPlayerBodyMega(void)
{
    return sRunExtra.mega && GetPlayerBody() == GetMegaTarget();
}

// The other one, which gives the colors. NULL if it is no fusion.
static const struct InfinityMon *GetPlayerColorSource(struct InfinityMon *part)
{
    if (sRunExtra.fusion == MON_NONE)
        return NULL;
    GetPlayerPart(part, sRunExtra.fusionMain ? sRun.species : sRunExtra.fusion);
    return part;
}

static void FreePlayerWalk(void)
{
    if (sDungeon->walkPics != NULL)
        Free(sDungeon->walkPics);
    sDungeon->walkPics = NULL;
}

// Uses the walking pictures. FALSE if there are none, then the player is an icon like everybody else.
static bool32 CreatePlayerWalk(void)
{
    struct Dungeon *d = sDungeon;
    const struct InfinityMonWalk *walk = GetInfinityMonWalk(GetPlayerBody(), IsPlayerBodyMega());
    struct InfinityMon part;
    u16 colors[16];
    u8 palette;

    if (walk == NULL)
        return FALSE;
    d->walkPics = Alloc(WALK_SIZE(walk->flags));
    if (d->walkPics == NULL)
        return FALSE;
    d->walkFlags = walk->flags;
    d->walkFrame = 0xFF;
    MakeInfinityWalk(walk, d->walkPics, colors, GetPlayerColorSource(&part), GetPlayerTier());
    if (sRunExtra.tera)
        MakeInfinityTeraColors(colors, colors, sTeraColors[sRunExtra.teraType - 1]);
    palette = LoadInfinityColors(TAG_SHINY, colors);
    if (palette != 0xFF)
        d->playerSpriteId = CreateSprite(walk->flags & WALK_BIG ? &sWalkTemplateBig : &sWalkTemplate, 0, 0, 100);
    if (palette == 0xFF || d->playerSpriteId == MAX_SPRITES)
    {
        FreePlayerWalk();
        return FALSE;
    }
    return TRUE;
}

static void UpdatePlayerWalk(struct Sprite *sprite)
{
    struct Dungeon *d = sDungeon;
    bool32 mirrored = d->walkDir == WALK_DIR_RIGHT && !(d->walkFlags & WALK_RIGHT);
    bool32 walking = d->isWalking && d->phase == PHASE_PLAY;
    u32 frame = (mirrored ? WALK_DIR_LEFT : d->walkDir) * 2 + d->frame / (walking ? 8 : 20) % 2;

    SetSpriteFacing(sprite, mirrored);
    if (frame == d->walkFrame)
        return;
    d->walkFrame = frame;
    RequestSpriteCopy(d->walkPics + frame * WALK_FRAME_SIZE(d->walkFlags), (u8 *)OBJ_VRAM0 + sprite->oam.tileNum * TILE_SIZE_4BPP,
                      WALK_FRAME_SIZE(d->walkFlags));
}

static void CreatePlayerIcon(void)
{
    struct Sprite *sprite;

    sDungeon->playerSpriteId = CreateInfinityMonIcon(MON_PLAYER, SpriteCallbackDummy, 0, 0, 100);
    sprite = &gSprites[sDungeon->playerSpriteId];
    if (sRunExtra.fusion != MON_NONE)
        sprite->oam.paletteNum = LoadInfinityFusionPalette(TAG_SHINY, GetPlayerTier());
    else // The palettes of the icons are not loaded on a floor
        sprite->oam.paletteNum = LoadInfinityShinyPalette(TAG_SHINY, gInfinityPlayerMon.iconPalette, GetPlayerTier());
    if (sRunExtra.tera)
        sprite->oam.paletteNum = LoadInfinityTeraPalette(TAG_SHINY, sprite->oam.paletteNum, sTeraColors[sRunExtra.teraType - 1]);
}

static void CreatePlayerSprite(void)
{
    struct Sprite *sprite;

    if (!CreatePlayerWalk())
        CreatePlayerIcon();
    if (sRunExtra.mega && sDungeon->playerAuraSpriteId == MAX_SPRITES)
    {
        sDungeon->playerAuraSpriteId = CreateSprite(&sAuraTemplate, 0, 0, 240);
        if (sDungeon->playerAuraSpriteId != MAX_SPRITES)
        {
            sprite = &gSprites[sDungeon->playerAuraSpriteId];
            sprite->oam.affineMode = ST_OAM_AFFINE_NORMAL;
            sprite->affineAnims = sAffineAnims_PlayerAura;
            InitSpriteAffineAnim(sprite);
        }
    }
}

// After anything that changes what the player looks like
static void RenewPlayerSprite(void)
{
    UpdatePlayerMon();
    if (sDungeon->walkPics != NULL)
        DestroySprite(&gSprites[sDungeon->playerSpriteId]);
    else
        FreeAndDestroyMonIconSprite(&gSprites[sDungeon->playerSpriteId]);
    FreePlayerWalk();
    CreatePlayerSprite();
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

// A palette that no sprite uses right now. Returns 16 if there is none.
static u32 FindIdlePalette(void)
{
    u32 used = 0;
    u32 i;

    for (i = 0; i < MAX_SPRITES; i++)
    {
        if (gSprites[i].inUse)
            used |= 1 << gSprites[i].oam.paletteNum;
    }
    for (i = 0; i < 16 && (used >> i) & 1; i++)
        ;
    return i;
}

// Shows what MakeInfinityFront put into the buffer in front of the windows, and frees the buffer.
// FALSE if there is no room for the picture, as the floor is still loaded.
static bool32 CreateDungeonFront(u8 *buffer, const u16 *colors, s16 x, s16 y)
{
    struct Dungeon *d = sDungeon;
    u32 palette = FindIdlePalette();
    struct SpriteSheet sheet;
    bool32 still = FALSE;

    if (palette == 16)
    {
        Free(buffer);
        return FALSE;
    }
    sheet.data = buffer;
    sheet.size = MON_FRONT_SIZE;
    sheet.tag = TAG_FRONT;
    LoadSpriteSheet(&sheet);
    if (GetSpriteTileStartByTag(TAG_FRONT) == 0xFFFF) // Then at least the first frame
    {
        still = TRUE;
        sheet.size = MON_FRONT_SIZE / 2;
        LoadSpriteSheet(&sheet);
    }
    Free(buffer);
    if (GetSpriteTileStartByTag(TAG_FRONT) == 0xFFFF)
        return FALSE;
    d->pauseSpriteId = CreateSprite(&sFrontTemplate, x, y, 0);
    if (d->pauseSpriteId == MAX_SPRITES)
    {
        FreeSpriteTilesByTag(TAG_FRONT);
        return FALSE;
    }
    CpuCopy16(&gPlttBufferUnfaded[OBJ_PLTT_ID(palette)], d->pauseColors, sizeof(d->pauseColors));
    LoadPalette(colors, OBJ_PLTT_ID(palette), PLTT_SIZE_4BPP);
    d->pausePalette = palette;
    gSprites[d->pauseSpriteId].oam.priority = 0;
    gSprites[d->pauseSpriteId].oam.paletteNum = palette;
    StartSpriteAnim(&gSprites[d->pauseSpriteId], still);
    return TRUE;
}

static void DestroyPausePicture(void)
{
    struct Dungeon *d = sDungeon;

    if (d->pauseSpriteId == MAX_SPRITES)
        return;
    if (d->pauseFront)
    {
        FreeSpriteOamMatrix(&gSprites[d->pauseSpriteId]); // Only that of a boss has one
        DestroySprite(&gSprites[d->pauseSpriteId]);
        FreeSpriteTilesByTag(TAG_FRONT);
        LoadPalette(d->pauseColors, OBJ_PLTT_ID(d->pausePalette), PLTT_SIZE_4BPP);
    }
    else
    {
        FreeSpriteOamMatrix(&gSprites[d->pauseSpriteId]);
        FreeAndDestroyMonIconSprite(&gSprites[d->pauseSpriteId]); // Works for a walking picture as well
    }
    d->pauseSpriteId = MAX_SPRITES;
}

#define BOSS_INTRO_FRAMES 200
#define BOSS_INTRO_MIN    30 // Buttons that are still held from the last floor do not skip it

static struct Enemy *FindBoss(void)
{
    u32 i;

    for (i = 0; i < sDungeon->enemyCount; i++)
    {
        if (sDungeon->enemies[i].active && sDungeon->enemies[i].kind == KIND_BOSS)
            return &sDungeon->enemies[i];
    }
    return NULL;
}

// The window of the pause, with room for the picture on the left. The bar at the bottom explains the ability.
static void DrawBossIntro(const struct Enemy *boss)
{
    const struct InfinityMon *mon = &gInfinityMons[boss->species];
    u32 ability = GetBossAbility(boss);
    u8 *str;

    CopyToWindowPixelBuffer(WIN_PAUSE, sHudPauseGfx, sizeof(sHudPauseGfx), 0);
    ConvertIntToDecimalStringN(StringCopy(gStringVar4, sBossRush ? sText_RushBoss : sText_Floor), sRun.floor, STR_CONV_MODE_LEFT_ALIGN, 4);
    Print(WIN_PAUSE, 134, 8, sTextGray, gStringVar4);
    AddTextPrinterParameterized3(WIN_PAUSE, FONT_NORMAL, 134, 20, sTextRed, TEXT_SKIP_DRAW,
                                 IsFinalFloor() ? sText_FinalBossIntro : sText_BossIntro);
    PrintShort(WIN_PAUSE, 134, 40, 68, sTextYellow, mon->name);
    ConvertIntToDecimalStringN(StringCopy(gStringVar4, sText_Lv), boss->level, STR_CONV_MODE_LEFT_ALIGN, 4);
    Print(WIN_PAUSE, 134, 52, sTextWhite, gStringVar4);
    Print(WIN_PAUSE, 134, 68, sTextWhite, GetKitOfType(mon->types[0])->name);
    if (mon->types[1] != mon->types[0])
        Print(WIN_PAUSE, 134, 80, sTextWhite, GetKitOfType(mon->types[1])->name);
    if (ability != ABILITY_COUNT)
    {
        PrintShort(WIN_PAUSE, 134, 98, 68, sTextGreen, sBossAbilities[ability].name);
        CopyToWindowPixelBuffer(WIN_BOTTOM, sHudBottomGfx, sizeof(sHudBottomGfx), 0);
        str = StringCopy(gStringVar4, sBossAbilities[ability].name);
        str = StringCopy(str, sText_AbilityPrefix);
        StringCopy(str, sBossAbilities[ability].description);
        PrintShort(WIN_BOTTOM, 6, 0, 228, sTextWhite, gStringVar4);
        CopyWindowToVram(WIN_BOTTOM, COPYWIN_GFX);
    }
    PutWindowTilemap(WIN_PAUSE);
    CopyWindowToVram(WIN_PAUSE, COPYWIN_GFX);
    CopyBgTilemapBufferToVram(0);
}

// After the screen has faded in. If there is no room for the picture, only the text is shown.
static void StartBossIntro(void)
{
    struct Dungeon *d = sDungeon;
    u16 species = FindBoss()->species;
    u8 *buffer = Alloc(MON_FRONT_SIZE);
    struct Sprite *sprite;
    u16 colors[16];

    if (buffer != NULL)
    {
        MakeInfinityFront(buffer, colors, species, FALSE, NULL, 0);
        d->pauseFront = CreateDungeonFront(buffer, colors, 80, 80);
        if (d->pauseFront)
        {
            sprite = &gSprites[d->pauseSpriteId];
            sprite->oam.affineMode = ST_OAM_AFFINE_DOUBLE;
            sprite->affineAnims = sAffineAnims_BossFront;
            sprite->oam.matrixNum = 0;
            InitSpriteAffineAnim(sprite);
            if (!sprite->affineAnimBeginning) // All matrices are taken, so it keeps its size
                sprite->oam.affineMode = ST_OAM_AFFINE_OFF;
        }
    }
    PlayInfinityCry(species);
    d->timer = BOSS_INTRO_FRAMES;
    d->phase = PHASE_BOSS_INTRO;
}

static void UpdateBossIntro(void)
{
    struct Dungeon *d = sDungeon;

    d->timer--;
    if (d->timer != 0 && !(JOY_NEW(A_BUTTON | B_BUTTON | START_BUTTON) && d->timer < BOSS_INTRO_FRAMES - BOSS_INTRO_MIN))
        return;
    DestroyPausePicture();
    ClearWindowTilemap(WIN_PAUSE);
    CopyBgTilemapBufferToVram(0);
    d->redrawBottom = REDRAW_ALL;
    d->phase = PHASE_PLAY;
}

static void GainExp(u32 amount);
static u32 ExpToNextLevel(void);

// Before the first boss. Upgrades of the first level count on top.
static void RaiseToRushLevel(void)
{
    u32 i;

    for (i = START_LEVEL; i < RUSH_START_LEVEL; i++)
        GainExp(ExpToNextLevel());
    sRun.hp = sDungeon->maxHp;
}

static void CB2_InitFloor(void)
{
    u8 theme = GetCaveTheme();
    u32 cell;
    u8 *str;

    SetUpScreen(theme, sDungeonWindows, sRun.area == AREA_SPACE);
    LoadInfinityActorPalettes();
    if (sRun.area == AREA_REST)
    {
        if (IsCheckpoint())
            SaveRun();
        else
            RecordFloor();
    }
    sDungeon = AllocZeroed(sizeof(*sDungeon));
    sDungeon->statusSpriteId = MAX_SPRITES;
    sDungeon->playerAuraSpriteId = MAX_SPRITES;
    sDungeon->crystalSpriteId = MAX_SPRITES;
    sDungeon->mapSpriteId = MAX_SPRITES;
    sDungeon->pauseSpriteId = MAX_SPRITES;
    sDungeon->rarePortalSpriteId = MAX_SPRITES;
    for (cell = 0; cell < MAX_ALLIES; cell++)
        sDungeon->allyBarSpriteIds[cell] = MAX_SPRITES;
    sDungeon->theme = theme;

    if (sRun.area == AREA_SPACE)
        GenerateSpace();
    else if (sRun.area == AREA_REST)
        Carve(10, 11, 12, 8);
    else
        GenerateFloor(theme);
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

    UpdatePlayerMon();
    sDungeon->maxHp = CalcPlayerMaxHp();
    if (sRun.hp == 0)
        sRun.hp = sDungeon->maxHp;
    sRun.hp = min(sRun.hp, sDungeon->maxHp); // Lower after a mega evolution has ended
    CreatePlayerSprite();
    CreateAllySprites();
    sDungeon->walkAngle = 192; // Up
    MoveAllies(TRUE);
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
        TrySpawnRarePortal();
        LoadMap();
        SetUpWeather(theme);
        RecordFloorReached();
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
        ConvertIntToDecimalStringN(StringCopy(gStringVar4, sText_NextCheckpoint),
                                   (sRun.floor / CHECKPOINT_FLOORS + 1) * CHECKPOINT_FLOORS, STR_CONV_MODE_LEFT_ALIGN, 5);
        if (sBossRush)
        {
            ConvertIntToDecimalStringN(StringCopy(gStringVar4, sText_RushLeft), BOSS_COUNT - sRun.floor, STR_CONV_MODE_LEFT_ALIGN, 2);
            if (sRun.floor == 0)
            {
                RaiseToRushLevel();
                DrawTopWindow(); // Uses gStringVar4 as well
                StringCopy(gStringVar4, sText_RushPrepare);
            }
        }
        ShowBanner(sText_RestArea, IsCheckpoint() ? sText_RestAreaHelp : sTimeMode != TIME_MODE_NONE ? sText_ClockStopped : gStringVar4, 120);
        PlaySongIfNew(MUS_INFINITY_REST);
    }
    else
    {
        str = StringCopy(gStringVar4, sBossRush ? sText_RushBoss : sText_Floor);
        str = ConvertIntToDecimalStringN(str, sRun.floor, STR_CONV_MODE_LEFT_ALIGN, 4);
        if (GetLastFloor() != 0)
            ConvertIntToDecimalStringN(StringCopy(str, sText_Of), GetLastFloor(), STR_CONV_MODE_LEFT_ALIGN, 3);
        if (IsBossFloor())
            DrawBossIntro(FindBoss());
        else
            ShowBanner(gStringVar4, sThemeNames[theme], 120);
        PlaySongIfNew(IsBossFloor() ? GetBossSong() : GetFloorSong(theme));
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

// The same as checking the four corners with IsSolidAt, only faster, since it is used so often
static bool32 CanStandAt(s32 x, s32 y)
{
    s32 left = (x - 5) >> 4;
    s32 right = (x + 5) >> 4;
    s32 top = (y - 2) >> 4;
    s32 bottom = (y + 6) >> 4;
    bool8 (*isFloor)[MAP_SIZE] = sDungeon->isFloor;

    if (left < 0 || top < 0 || right >= MAP_SIZE || bottom >= MAP_SIZE)
        return FALSE;
    return isFloor[top][left] && isFloor[top][right] && isFloor[bottom][left] && isFloor[bottom][right];
}

// Moves along both axes separately, so that actors slide along walls.
// Skips an axis without movement, where CanStandAt would only check the spot again.
// The checks are the same as in CanStandAt, written out to save the calls. A negative cell turns into a big
// unsigned number, so it fails like a cell beyond the map.
#define STANDS_AT(px, py) ((u32)(((px) - 5) >> 4) < MAP_SIZE && (u32)(((px) + 5) >> 4) < MAP_SIZE           \
                        && (u32)(((py) - 2) >> 4) < MAP_SIZE && (u32)(((py) + 6) >> 4) < MAP_SIZE           \
                        && isFloor[((py) - 2) >> 4][((px) - 5) >> 4] && isFloor[((py) - 2) >> 4][((px) + 5) >> 4] \
                        && isFloor[((py) + 6) >> 4][((px) - 5) >> 4] && isFloor[((py) + 6) >> 4][((px) + 5) >> 4])
static void MoveActor(s32 *x, s32 *y, s32 dx, s32 dy)
{
    bool8 (*isFloor)[MAP_SIZE] = sDungeon->isFloor;
    s32 px, py;

    if (dx != 0)
    {
        px = PX(*x + dx);
        py = PX(*y);
        if (STANDS_AT(px, py))
            *x += dx;
    }
    if (dy != 0)
    {
        px = PX(*x);
        py = PX(*y + dy);
        if (STANDS_AT(px, py))
            *y += dy;
    }
}

static u32 DistanceSquared(s32 x1, s32 y1, s32 x2, s32 y2)
{
    return (x2 - x1) * (x2 - x1) + (y2 - y1) * (y2 - y1);
}

static u8 AngleTo(s32 x1, s32 y1, s32 x2, s32 y2)
{
    return ArcTan2(x2 - x1, y2 - y1) >> 8;
}

// Looks at a strip that is as wide as a shot, so that none of them gets stuck at a corner.
// Steps of 8 pixels cannot jump over a wall, which is 16 wide.
// Checks the cells the same way as IsSolidAt, only without the calls. A negative cell turns into a big
// unsigned number, so it counts as solid, just like a cell beyond the map.
static bool32 HasLineOfSight(s32 x1, s32 y1, s32 x2, s32 y2)
{
    s32 steps = max(abs(x2 - x1), abs(y2 - y1)) / 8 + 1;
    s32 dx = Q_8(x2 - x1) / steps;
    s32 dy = Q_8(y2 - y1) / steps;
    s32 x = Q_8(x1);
    s32 y = Q_8(y1);
    u32 left, right, top, bottom;
    bool8 (*isFloor)[MAP_SIZE] = sDungeon->isFloor;

    for (; steps > 0; steps--)
    {
        x += dx;
        y += dy;
        left = (PX(x) - 2) >> 4;
        right = (PX(x) + 2) >> 4;
        top = (PX(y) - 2) >> 4;
        bottom = (PX(y) + 2) >> 4;
        if (left >= MAP_SIZE || right >= MAP_SIZE || top >= MAP_SIZE || bottom >= MAP_SIZE
         || !isFloor[top][left] || !isFloor[top][right] || !isFloor[bottom][left] || !isFloor[bottom][right])
            return FALSE;
    }
    return TRUE;
}

static void ShootProjectile(s32 x, s32 y, u8 angle, s16 speed, u8 power, u8 type, u8 life, bool32 fromPlayer, bool32 pierce, u8 owner)
{
    u32 i;
    struct Projectile *shot;
    struct Sprite *sprite;

    speed = speed * GAME_SPEED_PERCENT / 100;
    life = life * 100 / GAME_SPEED_PERCENT;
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

static void AddTime(u32 seconds)
{
    if (sTimeMode != TIME_MODE_COUNTDOWN)
        return;
    sRunTime = min(sRunTime + seconds * SECOND, COUNTDOWN_MAX);
    sDungeon->redrawTop |= REDRAW_PLACE;
}

// Seconds for a cleared floor. Less and less, so that it gets close at some time.
static u32 GetFloorTime(void)
{
    return sRun.floor < 15 ? 60 - sRun.floor * 2 : 30;
}

static void UpdateClock(u32 frames)
{
    u32 oldSeconds = sRunTime / SECOND;

    if (sRunTime == UNTIMED)
        return;
    sCountdownPlayed += frames;
    if (sTimeMode != TIME_MODE_COUNTDOWN)
    {
        sRunTime += frames;
    }
    else if (sRunTime > frames)
    {
        sRunTime -= frames;
    }
    else
    {
        sRunTime = 0;
        sRun.hp = 0;
        sDungeon->redrawTop = REDRAW_ALL;
        sDungeon->phase = PHASE_DYING;
        sDungeon->timer = 90;
        FadeOutBGM(4);
        PlayInfinityCry(sRun.species);
        return;
    }
    if (sRunTime / SECOND != oldSeconds)
    {
        sDungeon->redrawTop |= REDRAW_PLACE;
        if (sTimeMode == TIME_MODE_COUNTDOWN && oldSeconds <= 10)
            PlayInfinitySE(SE_SELECT);
    }
}

static void OpenPortal(void)
{
    sDungeon->portalOpen = TRUE;
    sDungeon->redrawBottom = TRUE;
    PlayInfinitySE(SE_WARP_IN);
    if (sTimeMode == TIME_MODE_COUNTDOWN)
    {
        AddTime(GetFloorTime());
        StringCopy(ConvertIntToDecimalStringN(StringCopy(gStringVar4, sText_TimeBonus), GetFloorTime(),
                                              STR_CONV_MODE_LEFT_ALIGN, 2), sText_TimeBonusMarker);
        ShowBanner(sText_PortalOpen, gStringVar4, 150);
        return;
    }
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

    return level != 0 && level <= GetLevel() ? target : MON_NONE;
}

static void TryEvolveTeam(void)
{
    u32 i;
    u16 species;

    DestroyAllySprites();
    for (i = 0; i < sRun.allyCount; i++)
    {
        species = GetEvolution(sRun.allies[i]);
        if (species != MON_NONE)
        {
            sRun.allies[i] = species;
            AddToDex(DEX_OWNED, species);
        }
    }
    CreateAllySprites();

    if (sRunExtra.fusion != MON_NONE)
    {
        species = GetEvolution(sRunExtra.fusion);
        if (species != MON_NONE)
            sRunExtra.fusion = species; // The colors change on the next floor, or with the evolution below
        UpdatePlayerMon();
    }
    species = GetEvolution(sRun.species);
    if (species != MON_NONE)
    {
        sRun.species = species;
        AddToDex(DEX_OWNED, species);
        RenewPlayerSprite();
        PlayInfinityCry(species);
        ShowBanner(sText_Evolved, gInfinityPlayerMon.name, 150);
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

    if (GetLevel() >= GetMaxLevel())
        return;
    sRun.exp += amount;
    while (GetLevel() < GetMaxLevel() && sRun.exp >= ExpToNextLevel())
    {
        sRun.exp -= ExpToNextLevel();
        SetLevel(GetLevel() + 1);
        leveledUp = TRUE;
        if (GetLevel() >= SPECIAL_B_LEVEL && (GetLevel() % ATTACK_CHOICE_INTERVAL == 0 || sRun.attackB == ATTACK_NONE))
            sRun.canChooseAttack = TRUE; // The menu opens as soon as there is no banner
    }
    if (GetLevel() >= GetMaxLevel())
        sRun.exp = 0;
    if (GetLevel() >= 50)
        UnlockAchievement(ACHIEVEMENT_LEVEL_50);
    if (GetLevel() >= 150)
        UnlockAchievement(ACHIEVEMENT_LEVEL_150);
    if (leveledUp)
    {
        PlayInfinitySE(SE_EXP_MAX);
        if (GetMoveA() != oldMoveA)
            ShowBanner(sText_NewAttackA, gInfinityAttacks[GetMoveA()].name, 120);
        else
            ShowBanner(sText_LevelUp, gInfinityPlayerMon.name, 60);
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
    sDungeon->redrawTop |= REDRAW_HP;
}

static void HealAllies(u32 divisor);
static bool32 IsAllyHurt(void);

// Healing items and Recover also heal the helpers.
static void HealTeam(u32 divisor)
{
    HealPlayer(divisor);
    HealAllies(divisor);
}

#define EXP_PERCENT 50 // Of the experience the enemies would give

static void DropExpOrbs(struct Enemy *enemy)
{
    u32 orbs = enemy->big ? 5 : enemy->kind == KIND_HORDE ? 1 : 2;
    // The normal mode has half the floors, so it gives twice the experience to keep up with the enemies
    u32 value = (GetDepth() + 5) * sEnemyKinds[enemy->kind].exp * GetDepthScale() * (10 + sSave.upgrades[UPGRADE_EXP]) * EXP_PERCENT / 10000 / orbs + 1;

    if (sBossRush && enemy->kind == KIND_BOSS) // The only one that gives much
        value = ExpToNextLevel() * RUSH_LEVELS * (10 + sSave.upgrades[UPGRADE_EXP]) / 10 / orbs + 1;

    for (; orbs != 0; orbs--)
    {
        if (!SpawnPickup(PICKUP_EXP_ORB, PX(enemy->x) - 10 + Random() % 21, PX(enemy->y) - 8 + Random() % 17, value))
            GainExp(value);
    }
}

static void GiveSplicer(void)
{
    if (sRun.normalMode)
        return;
    sRunExtra.splicers = min(sRunExtra.splicers + 1, MAX_SPLICERS);
    PlayInfinitySE(SE_SUCCESS);
    ShowBanner(sItem_Splicer, sText_GotSplicer, 150);
}

static u32 RandomChestItem(void)
{
    u32 roll = Random() % 100;
    u32 item = 0;

    while (roll >= sChestItems[item].weight)
    {
        roll -= sChestItems[item].weight;
        item++;
    }
    return item;
}

static u32 GetMegaLevel(void)
{
    return IsShortRun() ? MEGA_LEVEL_DAILY : MEGA_LEVEL;
}

static u32 GetTeraLevel(void)
{
    return IsShortRun() ? TERA_LEVEL_DAILY : TERA_LEVEL;
}

// Owned mega stones of helpers. -1 if there is none for this Pokémon.
static s32 FindAllyStone(u16 species)
{
    s32 i;

    for (i = 0; i < MAX_ALLIES; i++)
    {
        if (species != MON_NONE && (sRunExtra2.allyStones[i] & ~ALLY_MEGA_DONE) == species)
            return i;
    }
    return -1;
}

// 0 is the player, 1 and more the slots of allyStones
static u32 GetMegaFloors(u32 who)
{
    return (sRunExtra2.megaFloors >> (who * 4)) & 0xF;
}

static void SetMegaFloors(u32 who, u32 floors)
{
    sRunExtra2.megaFloors = (sRunExtra2.megaFloors & ~(0xF << (who * 4))) | (floors << (who * 4));
}

static void RememberEndedMega(u16 species)
{
    u32 i;

    for (i = 0; i < ARRAY_COUNT(sEndedMegas); i++)
    {
        if (sEndedMegas[i] == MON_NONE)
        {
            sEndedMegas[i] = species;
            return;
        }
    }
}

// On every new floor. Mega evolutions end after MEGA_FLOORS, and their mega stone is gone.
static void CountMegaFloors(void)
{
    u32 i;

    if (sRunExtra.mega)
    {
        SetMegaFloors(0, GetMegaFloors(0) + 1);
        if (GetMegaFloors(0) >= MEGA_FLOORS)
        {
            sRunExtra.mega = FALSE;
            sRunExtra.megaStone = FALSE;
            SetMegaFloors(0, 0);
            RememberEndedMega(MON_PLAYER);
        }
    }
    for (i = 0; i < MAX_ALLIES; i++)
    {
        if (!(sRunExtra2.allyStones[i] & ALLY_MEGA_DONE))
            continue;
        SetMegaFloors(i + 1, GetMegaFloors(i + 1) + 1);
        if (GetMegaFloors(i + 1) >= MEGA_FLOORS)
        {
            RememberEndedMega(sRunExtra2.allyStones[i] & ~ALLY_MEGA_DONE);
            sRunExtra2.allyStones[i] = MON_NONE;
            SetMegaFloors(i + 1, 0);
        }
    }
}

// Returns whether there was one to tell about.
static bool32 TellEndedMega(void)
{
    u16 species = sEndedMegas[0];
    u32 i;

    if (species == MON_NONE)
        return FALSE;
    for (i = 1; i < ARRAY_COUNT(sEndedMegas); i++)
        sEndedMegas[i - 1] = sEndedMegas[i];
    sEndedMegas[ARRAY_COUNT(sEndedMegas) - 1] = MON_NONE;
    StringCopy(StringCopy(gStringVar4, species == MON_PLAYER ? gInfinityPlayerMon.name : gInfinityMons[species].name), sText_MegaOverHelp);
    PlayInfinitySE(SE_FAINT);
    ShowBanner(sText_MegaOver, gStringVar4, 150);
    return TRUE;
}

static bool32 IsAllyMega(u16 species)
{
    s32 slot = FindAllyStone(species);

    return slot >= 0 && (sRunExtra2.allyStones[slot] & ALLY_MEGA_DONE);
}

static u32 CountTeraShards(void)
{
    u32 i;
    u32 count = 0;

    for (i = 0; i < ARRAY_COUNT(sKits); i++)
        count += (sRunExtra2.teraShards >> i) & 1;
    return count;
}

enum {
    FIND_RING,
    FIND_STONE,
    FIND_ORB,
    FIND_ALLY_STONE,
};

// The ring and the stone for a mega evolution, the orb to terastallize, or the stone of a helper.
// Only finds what is missing. Returns FALSE if there is nothing.
static bool32 FindTransformationItem(void)
{
    u8 finds[3 + MAX_ALLIES];
    u16 stones[3 + MAX_ALLIES];
    u16 mega = GetMegaTarget();
    u16 species;
    u32 i, slot;
    u32 count = 0;

    if (mega != MON_NONE && !sRunExtra.megaRing)
        finds[count++] = FIND_RING;
    if (mega != MON_NONE && !sRunExtra.megaStone)
        finds[count++] = FIND_STONE;
    if (!sRunExtra.teraOrb)
        finds[count++] = FIND_ORB;
    for (slot = 0; slot < MAX_ALLIES && sRunExtra2.allyStones[slot] != MON_NONE; slot++)
        ;
    for (i = 0; i < sRun.allyCount && slot < MAX_ALLIES; i++)
    {
        species = GetMegaForm(sRun.allies[i], sRun.evolutionSeed);
        if (species != MON_NONE && species != mega && FindAllyStone(species) < 0)
        {
            stones[count] = species;
            finds[count++] = FIND_ALLY_STONE;
        }
    }
    if (count == 0)
        return FALSE;
    i = Random() % count;
    switch (finds[i])
    {
    case FIND_RING:
        sRunExtra.megaRing = TRUE;
        StringCopy(gStringVar1, sItem_MegaRing);
        StringCopy(gStringVar4, sText_GotRing);
        break;
    case FIND_STONE:
        sRunExtra.megaStone = TRUE;
        StringCopy(gStringVar1, sItem_MegaStone);
        StringCopy(StringCopy(gStringVar4, sText_StoneFits), gInfinityMons[mega].name);
        break;
    case FIND_ORB:
        sRunExtra.teraOrb = TRUE;
        StringCopy(gStringVar1, sItem_TeraOrb);
        StringCopy(gStringVar4, sText_GotOrb);
        break;
    default:
        sRunExtra2.allyStones[slot] = stones[i];
        StringCopy(gStringVar1, sItem_MegaStone);
        StringCopy(StringCopy(gStringVar4, sText_StoneFitsHelper), gInfinityMons[stones[i]].name);
        break;
    }
    PlayInfinitySE(SE_SUCCESS);
    ShowBanner(gStringVar1, gStringVar4, 150);
    return TRUE;
}

// A shard of a type that the player does not have yet. Half of them have a type of the Pokémon, while one is left.
static bool32 FindTeraShard(void)
{
    u32 count = ARRAY_COUNT(sKits);
    u32 all = (1 << count) - 1;
    u32 type, i;

    if ((sRunExtra2.teraShards & all) == all)
        return FALSE;
    type = GetKitOfType(sPlayerTypes[Random() % 2]) - sKits;
    if (Chance(50) || (sRunExtra2.teraShards & (1 << type)))
    {
        type = Random() % count;
        for (i = 0; i < count && (sRunExtra2.teraShards & (1 << type)); i++)
            type = (type + 1) % count;
    }
    sRunExtra2.teraShards |= 1 << type;
    StringCopy(StringCopy(gStringVar1, sItem_TeraShard), sKits[type].name);
    if (sRunExtra.teraType == 0)
    {
        sRunExtra.teraType = type + 1;
        StringCopy(gStringVar4, sText_GotOrb);
    }
    else
    {
        StringCopy(gStringVar4, sText_ShardChoice);
    }
    if (CountTeraShards() >= 5)
        UnlockAchievement(ACHIEVEMENT_TERA_5);
    PlayInfinitySE(SE_SUCCESS);
    ShowBanner(gStringVar1, gStringVar4, 150);
    return TRUE;
}

// A helper with its mega stone mega evolves at the level at which the player would.
static bool32 TryAllyMega(void)
{
    u32 i;
    s32 slot;

    if (GetLevel() < GetMegaLevel())
        return FALSE;
    for (i = 0; i < sRun.allyCount; i++)
    {
        slot = FindAllyStone(sRun.allies[i]);
        if (slot < 0 || (sRunExtra2.allyStones[slot] & ALLY_MEGA_DONE))
            continue;
        sRunExtra2.allyStones[slot] |= ALLY_MEGA_DONE;
        SetMegaFloors(slot + 1, 0);
        DestroyAllySprites();
        CreateAllySprites();
        StringCopy(StringCopy(gStringVar4, sText_MegaPrefix), gInfinityMons[sRun.allies[i]].name);
        ShowBanner(sText_HelperMegaEvolved, gStringVar4, 150);
        UnlockAchievement(ACHIEVEMENT_ALLY_MEGA);
        PlayInfinityCry(sRun.allies[i]);
        PlayInfinitySE(SE_EXP_MAX);
        return TRUE;
    }
    return FALSE;
}

// Returns whether the Pokémon of the player changed. Waits until it has reached its last evolution.
static bool32 TryTransform(void)
{
    if (TryAllyMega())
        return TRUE;
    if (sRunExtra.megaRing && sRunExtra.megaStone && !sRunExtra.mega && GetLevel() >= GetMegaLevel()
     && GetMegaTarget() != MON_NONE && (GetMegaTarget() == sRun.species || GetMegaTarget() == sRunExtra.fusion))
    {
        sRunExtra.mega = TRUE;
        SetMegaFloors(0, 0);
        RenewPlayerSprite();
        StringCopy(StringCopy(gStringVar4, sText_MegaPrefix), gInfinityPlayerMon.name);
        ShowBanner(sText_MegaEvolved, gStringVar4, 150);
        UnlockAchievement(ACHIEVEMENT_MEGA_PLAYER);
    }
    else if (sRunExtra.teraOrb && sRunExtra.teraType != 0 && !sRunExtra.tera && !sRunExtra.teraOff && GetLevel() >= GetTeraLevel())
    {
        sRunExtra.tera = TRUE;
        RenewPlayerSprite();
        StringCopy(StringCopy(gStringVar4, sText_TypeOnly), sKits[sRunExtra.teraType - 1].name);
        ShowBanner(sText_Terastallized, gStringVar4, 150);
        UnlockAchievement(ACHIEVEMENT_TERA);
    }
    else
    {
        return FALSE;
    }
    UpdateMaxHp();
    sRun.hp = sDungeon->maxHp;
    sDungeon->hurtTimer = 90;
    PlayInfinityCry(sRun.species);
    PlayInfinitySE(SE_EXP_MAX);
    BeginNormalPaletteFade(PALETTES_ALL, 1, 16, 0, RGB_WHITE);
    return TRUE;
}

// What is missing for a mega evolution (tera is FALSE) or to terastallize
static const u8 *GetTransformationText(bool32 tera)
{
    bool32 first = tera ? sRunExtra.teraOrb : sRunExtra.megaRing;
    bool32 second = tera ? sRunExtra.teraType != 0 : sRunExtra.megaStone;
    u32 level = tera ? GetTeraLevel() : GetMegaLevel();
    u8 *str = StringCopy(gStringVar4, tera ? sText_PauseTera : sText_PauseMega);

    if (tera && second)
    {
        str = StringCopy(str, sKits[sRunExtra.teraType - 1].name);
        str = StringCopy(str, sText_Comma);
    }
    if (tera ? sRunExtra.tera : sRunExtra.mega)
    {
        str = StringCopy(str, sText_ActiveNow);
        if (!tera)
            ConvertIntToDecimalStringN(StringCopy(str, sText_FloorsLeft), MEGA_FLOORS - GetMegaFloors(0), STR_CONV_MODE_LEFT_ALIGN, 1);
    }
    else if (tera && sRunExtra.teraOff)
        StringCopy(str, sText_TeraOff);
    else if (!first && !second)
        StringCopy(str, sText_NothingFound);
    else if (!first)
        StringCopy(str, tera ? sText_OrbMissing : sText_RingMissing);
    else if (!second)
        StringCopy(str, tera ? sText_ShardMissing : sText_StoneMissing);
    else if (GetLevel() < level)
        ConvertIntToDecimalStringN(StringCopy(str, sText_AtLevel), level, STR_CONV_MODE_LEFT_ALIGN, 2);
    else
        StringCopy(str, sText_EvolveFirst);
    return gStringVar4;
}

// All enemies get higher levels, and those that have an evolution reach it if evolve is set.
// Returns whether anybody changed.
static bool32 StrengthenEnemies(bool32 evolve)
{
    u32 i;
    u16 oldMaxHp, species;
    struct Enemy *enemy;
    bool32 changed = FALSE;

    for (i = 0; i < sDungeon->enemyCount; i++)
    {
        enemy = &sDungeon->enemies[i];
        if (!enemy->active || enemy->dying)
            continue;
        if (evolve)
        {
            if (enemy->big || enemy->kind == KIND_SHINY || GetNextForm(enemy->species, Random(), &species) == 0)
                continue;
            enemy->species = species;
            AddToDex(DEX_SEEN, species);
            RemoveEnemySprites(enemy); // The new ones are created with the next frame
        }
        else
        {
            enemy->level = min(enemy->level + 2 + enemy->level / 8, sRun.normalMode ? MAX_ENEMY_LEVEL : TECHNICAL_MAX_LEVEL * 2);
        }
        oldMaxHp = enemy->maxHp;
        SetEnemyStats(enemy);
        enemy->hp += max(enemy->maxHp - oldMaxHp, 0);
        enemy->hp = min(enemy->hp, enemy->maxHp);
        UpdateEnemyHpBar(enemy);
        changed = TRUE;
    }
    return changed;
}

static void SpawnAttacker(u8 kind, u16 species, u32 level, u32 cell)
{
    struct Enemy *enemy = SpawnEnemy(kind, 0, species, level, cell);

    if (enemy != NULL)
        enemy->alerted = TRUE;
}

// Lasts longer than one from an attack, and comes in any case
static void SetTrapStatus(u32 status, u32 steps)
{
    sDungeon->status = status;
    sDungeon->statusSteps = steps;
    sDungeon->strongPoison = FALSE;
}

static void SpringTrap(struct Pickup *chest)
{
    struct Dungeon *d = sDungeon;
    u32 trap = Random() % TRAP_COUNT;
    u32 level = GetFloorLevel();
    u32 i;
    u16 species;
    const u8 *text;

    if ((trap == TRAP_RAGE && !StrengthenEnemies(FALSE))
     || (trap == TRAP_EVOLUTION && !StrengthenEnemies(TRUE))
     || (trap == TRAP_MIMIC && d->shinyTier != 0) // There is no palette for its aura
     || (trap == TRAP_BOSS && (sRun.floor < TRAP_BOSS_FLOOR || d->trapBoss)))
        trap = TRAP_HORDE;
    text = sTrapTexts[trap];
    switch (trap)
    {
    case TRAP_HORDE:
        species = RandomSpecies(GetFloorBlock());
        for (i = 5 + Random() % 3; i != 0; i--)
            SpawnAttacker(KIND_HORDE, species, level, RandomFloorCellNear(d->distCell));
        break;
    case TRAP_MIMIC: // It leaves a real chest behind, as all big ones do
        chest->active = FALSE;
        DestroySprite(&gSprites[chest->spriteId]);
        SpawnAttacker(KIND_TOTEM, MON_GIMMIGHOUL, level + 1, (PX(chest->y) >> 4) * MAP_SIZE + (PX(chest->x) >> 4));
        break;
    case TRAP_STARS:
        ShootBlackHole(&d->enemies[0]); // Any enemy
        break;
    case TRAP_BOSS:
        species = sBosses[Random() % (ARRAY_COUNT(sBosses) - 1)].species; // Not the final one
        d->trapBoss = TRUE;
        d->bossTimer = 150;
        SpawnAttacker(KIND_BOSS, species, level, RandomFloorCellNear(d->distCell));
        StringCopy(StringCopy(gStringVar4, sTrap_Boss), gInfinityMons[species].name);
        text = gStringVar4;
        PlayInfinityCry(species);
        PlaySongIfNew(GetBossSong());
        break;
    case TRAP_SHOCK: // The rest of these last until the next floor
        SetTrapStatus(STATUS_PARALYSIS, 40);
        d->trapSlow = min(d->trapSlow + 20, 70);
        break;
    case TRAP_FIRE:
        SetTrapStatus(STATUS_BURN, 48);
        d->trapWeak = 20;
        break;
    case TRAP_ICE:
        SetTrapStatus(STATUS_SLOW, 45);
        d->trapSlow = min(d->trapSlow + 50, 70);
        break;
    case TRAP_POISON:
        SetTrapStatus(STATUS_POISON, 48);
        d->strongPoison = TRUE;
        break;
    }
    if (trap != TRAP_STARS)
        d->hurtTimer = max(d->hurtTimer, 60); // Time to react
    d->shakeTimer = 30;
    d->redrawBottom = TRUE;
    PlayInfinitySE(SE_FAILURE);
    ShowBanner(sText_Trap, text, 150);
}

static void OpenChest(struct Pickup *chest)
{
    u32 item = RandomChestItem();

    if (sRun.area == AREA_DUNGEON && sRun.floor >= TRAP_MIN_FLOOR && !IsBossFloor() && Chance(sTrapChances[GetDifficulty()]))
    {
        SpringTrap(chest);
        return;
    }
    if (Chance((IsShortRun() ? 30 : 15) + GetLuck() * 3) && FindTransformationItem())
        return;
    if (Chance((IsShortRun() ? 25 : 12) + GetLuck() * 3) && FindTeraShard())
        return;
    if (!sRun.normalMode && Chance(4 + GetLuck() * 2))
    {
        GiveSplicer();
        return;
    }
    if (item == CHEST_POTION && Chance(GetLuck() * 33)) // Luck turns it into something that lasts
        item = RandomChestItem();
    PlayInfinitySE(SE_SUCCESS);
    ShowBanner(sChestItems[item].name, sChestItems[item].description, 150);
    switch (item)
    {
    case CHEST_POTION:
        HealTeam(1);
        break;
    case CHEST_LEVEL_CANDY:
        GainExp(ExpToNextLevel() - sRun.exp);
        break;
    default:
        if (sRun.boosts[item] < MAX_BOOSTS)
            sRun.boosts[item] = min(sRun.boosts[item] + 1, 0xFF);
        UpdateMaxHp();
        break;
    }
}

static void GainStardust(struct Enemy *enemy)
{
    u32 amount = enemy->kind == KIND_BOSS ? 30 : enemy->kind == KIND_SHINY ? 20 : enemy->big ? 8 : 1;

    amount *= (10 + GetDepth()) * (5 + sSave.upgrades[UPGRADE_STARDUST]);
    amount = amount * (4 + GetLuck()) / 4;
    amount = (amount + Random() % STARDUST_DIVISOR) / STARDUST_DIVISOR; // The rest counts as a chance for one more
    sSave.stardust = min(sSave.stardust + amount, MAX_STARDUST);
}

static void UpdateLegendSong(void);

static void RecordDefeat(struct Enemy *enemy)
{
    AddTime(enemy->kind == KIND_BOSS ? COUNTDOWN_BOSS : enemy->big ? COUNTDOWN_BIG : COUNTDOWN_ENEMY);
    AddToDex(enemy->big ? DEX_OWNED : DEX_SEEN, enemy->species);
    if (enemy->kind == KIND_FUSION)
        AddToDex(DEX_OWNED, sDungeon->fusionPartner);
    if (sSave.defeated < 0xFFFF && ++sSave.defeated >= 1000)
        UnlockAchievement(ACHIEVEMENT_DEFEATED_1000);
    switch (enemy->kind)
    {
    case KIND_MEGA:
        UnlockAchievement(ACHIEVEMENT_MEGA);
        break;
    case KIND_LEGENDARY:
        UnlockAchievement(ACHIEVEMENT_LEGENDARY);
        UpdateLegendSong();
        break;
    case KIND_BOSS:
        UnlockAchievement(ACHIEVEMENT_BOSS);
        if (sDungeon->trapBoss)
            UnlockAchievement(ACHIEVEMENT_TRAP_BOSS);
        break;
    }
}

static void RecordFloorReached(void)
{
    if (sBossRush) // These are not floors
        return;
    if (sRun.floor >= 20 && GetDifficulty() == DIFFICULTY_HARD)
        UnlockAchievement(ACHIEVEMENT_HARD_20);
    if (sRun.floor >= 25)
        UnlockAchievement(ACHIEVEMENT_FLOOR_25);
    if (sRun.floor >= 50)
        UnlockAchievement(ACHIEVEMENT_FLOOR_50);
    if (sRun.floor >= 100)
        UnlockAchievement(ACHIEVEMENT_FLOOR_100);
    if (sRun.floor >= 150)
        UnlockAchievement(ACHIEVEMENT_FLOOR_150);
    if (sRun.floor >= 25 && !sRun.hadHelper)
        UnlockAchievement(ACHIEVEMENT_ALONE_25);
    if (sRun.floor >= 50 && !sRun.hadHelper)
        UnlockAchievement(ACHIEVEMENT_ALONE_50);
}

static void ShowNextAchievement(void)
{
    u32 id = 0;
    u8 *str;

    while (!(sNewAchievements & ((u32)1 << id)))
        id++;
    sNewAchievements &= ~((u32)1 << id);
    StringCopy(StringCopy(gStringVar1, sText_Achievement), sAchievements[id].name);
    str = ConvertIntToDecimalStringN(StringCopy(gStringVar4, sText_Plus), sAchievements[id].stardust,
                                     STR_CONV_MODE_LEFT_ALIGN, 4);
    StringCopy(str, sText_AchievementReward);
    ShowBanner(gStringVar1, gStringVar4, 150);
    PlayInfinitySE(SE_SUCCESS);
}

// A shiny Pokémon does not disappear, but waits to be caught.
static void WeakenShiny(struct Enemy *enemy)
{
    struct Npc *npc = &sDungeon->npcs[SHINY_NPC];

    enemy->active = FALSE;
    RemoveEnemySprites(enemy);
    SpawnNpc(SHINY_NPC, NPC_SHINY, enemy->species, 0);
    npc->x = enemy->x;
    npc->y = enemy->y;
    npc->noticed = FALSE;
    gSprites[npc->spriteId].oam.paletteNum = IndexOfSpritePaletteTag(TAG_SHINY_ENEMY);
    ShowBanner(gInfinityMons[enemy->species].name, sText_ShinyWeak, 120);
}

// Each orb or berry is a new sprite, which takes long. When many enemies faint at once,
// they drop them over the frames of the faint animation instead of all in the same frame.
#define LOOT_PER_FRAME 4

static void DropLoot(struct Enemy *enemy)
{
    if (sDungeon->lootMade >= LOOT_PER_FRAME && enemy->dying > 1)
        return;
    enemy->lootLeft = FALSE;
    sDungeon->lootMade += enemy->big ? 6 : 2;
    if (!HasCondition(CONDITION_NO_HEALING) && (enemy->big || Random() % (10 - GetLuck() * 2) == 0))
        SpawnPickup(PICKUP_BERRY, PX(enemy->x) + (enemy->big ? 18 : 0), PX(enemy->y), 0);
    DropExpOrbs(enemy);
}

static void DefeatEnemy(struct Enemy *enemy)
{
    enemy->dying = 20;
    PlayInfinitySE(SE_FAINT);
    sRun.defeated++;
    GainStardust(enemy);
    RecordDefeat(enemy);
    sDungeon->enemiesLeft--;
    sDungeon->redrawBottom |= REDRAW_RIGHT;
    if (enemy->big && (enemy->kind != KIND_BOSS || !IsBossFloor()) // There is always a chest on boss floors
     && SpawnPickup(PICKUP_CHEST, PX(enemy->x), PX(enemy->y), 0) && sDungeon->goal == GOAL_CHESTS)
    {
        sDungeon->goalCount++;
        DrawGoalWindow();
    }
    enemy->lootLeft = TRUE; // Drops while it faints, see DropLoot
    if (enemy->kind == KIND_SHINY)
        WeakenShiny(enemy);
    CheckFloorCleared();
    if (enemy->kind == KIND_BOSS && !sBossRush && GetDepth() >= DEEP_FLOOR && GetDifficulty() == DIFFICULTY_HARD)
        UnlockAchievement(ACHIEVEMENT_HARD_BOSS_80);
    if (enemy->kind == KIND_BOSS)
        GiveSplicer();
}

static void DamageEnemy(struct Enemy *enemy, u32 damage, u8 color)
{
    ShowDamage(PX(enemy->x), PX(enemy->y), damage, color);
    if (damage >= enemy->hp)
        enemy->hp = 0;
    else
        enemy->hp -= damage;
    if (enemy->hp == 0 && enemy->extraBar) // Strong ones have a second bar
    {
        enemy->extraBar = FALSE;
        enemy->hp = enemy->maxHp;
        PlayInfinitySE(SE_USE_ITEM);
        if (enemy->kind == KIND_BOSS)
            ShowBanner(gInfinityMons[enemy->species].name, sText_SecondPhase, 90);
    }
    UpdateEnemyHpBar(enemy);
    if (enemy->hp == 0)
        DefeatEnemy(enemy);
}

static bool32 CanHaveStatus(u16 species, u32 status)
{
    return !HasType(species, sStatuses[status].type) && (status != STATUS_POISON || !HasType(species, TYPE_STEEL));
}

// STATUS_NONE for most types
static u32 GetStatusOfType(u8 type)
{
    u32 status = STATUS_COUNT - 1;

    while (status != STATUS_NONE && sStatuses[status].type != type)
        status--;
    return status;
}

static u32 GetRole(u16 species)
{
    return sTypeRoles[gInfinityMons[species].types[0]];
}

static bool32 HasAllyWithRole(u32 role)
{
    u32 i;

    for (i = 0; i < sRun.allyCount; i++)
    {
        if (GetRole(sRun.allies[i]) == role)
            return TRUE;
    }
    return FALSE;
}

static void GiveEnemyStatus(struct Enemy *enemy, struct Projectile *shot)
{
    u32 status = GetStatusOfType(shot->type);
    u32 chance = sStatuses[status].chance;

    if (shot->owner != 0 && GetRole(sRun.allies[shot->owner - 1]) == ROLE_SLOWER)
    {
        status = STATUS_SLOW;
        chance = 60;
    }
    if (status == STATUS_NONE || enemy->status != STATUS_NONE || !CanHaveStatus(GetEnemyMon(enemy), status) || !Chance(chance)
     || HasBossEffect(enemy, ABILITY_EFFECT_NO_STATUS))
        return;
    enemy->status = status;
    enemy->statusSteps = sStatuses[status].steps;
    if (enemy->big && sStatuses[status].hurtDivisor == 0)
        enemy->statusSteps /= 2;
}

// Returns whether the enemy cannot do anything in this frame.
static bool32 UpdateEnemyStatus(u32 index)
{
    struct Enemy *enemy = &sDungeon->enemies[index];
    const struct Status *status = &sStatuses[enemy->status];
    u32 divisor = status->hurtDivisor * (enemy->big ? 4 : 1);

    if (enemy->status == STATUS_NONE)
        return FALSE;
    if ((sDungeon->frame + index) % 4 == 0)
    {
        if (divisor != 0 && enemy->statusSteps % STATUS_TICK == 0)
        {
            DamageEnemy(enemy, enemy->maxHp / divisor + 1, DIGITS_WHITE);
            if (enemy->dying)
                return TRUE;
        }
        if (--enemy->statusSteps == 0)
            enemy->status = STATUS_NONE;
    }
    return enemy->status == STATUS_PARALYSIS && !enemy->big; // Big ones only get slower
}

static void GivePlayerStatus(u32 status)
{
    static const u8 sChances[DIFFICULTY_COUNT] = {10, 20, 30};

    if (status == STATUS_NONE || sDungeon->status != STATUS_NONE || !CanHaveStatus(MON_PLAYER, status)
     || !Chance(sChances[GetDifficulty()]))
        return;
    sDungeon->status = status;
    sDungeon->statusSteps = sStatuses[status].steps / 2;
}

static void UpdatePlayerStatus(void)
{
    struct Dungeon *d = sDungeon;
    u32 damage;

    if (d->status == STATUS_NONE || d->frame % 4 != 0)
        return;
    if (sStatuses[d->status].hurtDivisor != 0 && d->statusSteps % STATUS_TICK == 0 && sRun.hp > 1)
    {
        damage = min((d->strongPoison ? d->maxHp / 20 : d->maxHp / (sStatuses[d->status].hurtDivisor * 3 / 2)) + 1,
                     sRun.hp - 1); // Never defeats the player
        ShowDamage(PX(d->playerX), PX(d->playerY), damage, DIGITS_RED);
        sRun.hp -= damage;
        d->redrawTop |= REDRAW_HP;
    }
    if (--d->statusSteps == 0)
    {
        d->status = STATUS_NONE;
        d->strongPoison = FALSE;
    }
}

static u32 ApplyBossDefense(struct Enemy *boss, u32 damage, u8 type, u32 modifier)
{
    sDungeon->bossIdleTimer = 0;
    if (type == TYPE_FIRE && HasBossEffect(boss, ABILITY_EFFECT_HALF_FIRE))
        damage /= 2;
    if (boss->hp == boss->maxHp && HasBossEffect(boss, ABILITY_EFFECT_FULL_SHIELD))
        damage /= 2;
    if (modifier > 10 && HasBossEffect(boss, ABILITY_EFFECT_PRISM))
        damage = damage * 3 / 4;
    if (HasBossEffect(boss, ABILITY_EFFECT_STURDY))
        damage = min(damage, boss->maxHp / 4);
    return max(damage, MIN_DAMAGE);
}

static void HurtEnemy(u32 index, struct Projectile *shot)
{
    struct Enemy *enemy = &sDungeon->enemies[index];
    u32 modifier;
    u32 damage;
    u16 attacker = MON_PLAYER;

    if (shot->owner != 0) // 0 is the player, the rest are allies
        attacker = sRun.allies[shot->owner - 1];
    enemy->alerted = TRUE;
    if ((shot->type == TYPE_GROUND && HasBossEffect(enemy, ABILITY_EFFECT_NO_GROUND))
     || (shot->owner != 0 && HasBossEffect(enemy, ABILITY_EFFECT_NO_HELPERS)))
    {
        PlayInfinitySE(SE_NOT_EFFECTIVE);
        ShowDamage(PX(enemy->x), PX(enemy->y), 0, DIGITS_WHITE);
        return;
    }
    damage = CalcDamage(attacker, GetLevel(), GetEnemyMon(enemy), enemy->level, shot->power, shot->type, &modifier);
    if (shot->owner == 0)
        damage = damage * (IsBossEffectActive(ABILITY_EFFECT_NO_TYPE_BONUS) ? 10 : GetTypeBonus(shot->type)) / 10
                        * (100 - sDungeon->trapWeak) / 100;
    if (shot->owner == 0 && shot->type == sKits[sRun.kit].type && IsInPinch())
        damage = damage * PINCH_PERCENT / 100;
    else if (IsAllyMega(attacker))
        damage = damage * 13 / 10;
    damage = damage * (10 + sRun.boosts[CHEST_ATTACK_BOOST]) * (20 + sSave.upgrades[UPGRADE_ATTACK]) / 200;
    damage = damage * 1000 / GetEnemyMirrorPermille(CHEST_ATTACK_BOOST) * 100 / enemy->toughness; // Their defense
    damage = max(damage, MIN_DAMAGE);
    if (enemy->kind == KIND_BOSS)
        damage = ApplyBossDefense(enemy, damage, shot->type, modifier);
    PlayInfinitySE(modifier > 10 ? SE_SUPER_EFFECTIVE : modifier < 10 ? SE_NOT_EFFECTIVE : SE_EFFECTIVE);
    DamageEnemy(enemy, damage, modifier > 10 ? DIGITS_YELLOW : DIGITS_WHITE);
    if (!enemy->dying)
        GiveEnemyStatus(enemy, shot);
}

static void HurtPlayer(struct Enemy *enemy, u32 power)
{
    u32 modifier;
    u32 damage;

    if (sDungeon->hurtTimer != 0 || sDungeon->phase != PHASE_PLAY)
        return;
    damage = CalcDamage(GetEnemyMon(enemy), enemy->level, MON_PLAYER, GetLevel(), power,
                        GetInfinityMon(GetEnemyMon(enemy))->types[0], &modifier);
    damage = damage * sEnemyKinds[enemy->kind].attack / (10 + sRun.boosts[CHEST_DEFENSE_BOOST]);
    damage = damage * 20 / (20 + sSave.upgrades[UPGRADE_DEFENSE]);
    damage = damage * sEnemyAttackFactors[GetDifficulty()] / 10;
    damage = ApplyEnemyAttackBoosts(enemy, damage);
    if (HasBossEffect(enemy, ABILITY_EFFECT_STRONGER_SHOTS) || (!enemy->extraBar && HasBossEffect(enemy, ABILITY_EFFECT_BEAST_BOOST)))
        damage = damage * 5 / 4;
    if (enemy->status == STATUS_BURN)
        damage = damage * 3 / 4;
    if (HasAllyWithRole(ROLE_GUARD))
        damage = damage * 4 / 5;
    damage = max(damage, MIN_DAMAGE);
    ShowDamage(PX(sDungeon->playerX), PX(sDungeon->playerY), damage, DIGITS_RED);
    PlayInfinitySE(SE_EFFECTIVE);
    sDungeon->hurtTimer = 36;
    sDungeon->wasHurt = TRUE;
    sDungeon->redrawTop |= REDRAW_HP;
    GivePlayerStatus(GetStatusOfType(GetInfinityMon(GetEnemyMon(enemy))->types[0]));
    if (damage >= sRun.hp && sRun.boosts[CHEST_REVIVE] != 0)
    {
        sRun.boosts[CHEST_REVIVE]--;
        sRun.hp = sDungeon->maxHp / 2;
        sDungeon->hurtTimer = 120;
        PlayInfinitySE(SE_USE_ITEM);
        ShowBanner(sItem_Revive, sText_Revived, 120);
    }
    else if (damage >= sRun.hp)
    {
        sRun.hp = 0;
        sDungeon->phase = PHASE_DYING;
        sDungeon->timer = 90;
        FadeOutBGM(4);
        PlayInfinityCry(sRun.species);
    }
    else
    {
        sRun.hp -= damage;
        if (IsInPinch() && !sDungeon->pinchShown)
        {
            sDungeon->pinchShown = TRUE;
            StringCopy(StringCopy(gStringVar1, sKits[sRun.kit].name), sText_PinchBonus);
            ShowBanner(GetPinchAbilityName(), gStringVar1, 90);
            PlayInfinitySE(SE_M_SWAGGER);
        }
    }
}

static bool32 CanHitEnemy(struct Enemy *enemy)
{
    return enemy->active && !enemy->dying && !(enemy->kind == KIND_BOSS && sDungeon->bossHidden);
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
        if (!CanHitEnemy(enemy) || !enemy->seesPlayer)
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

// Angles to the direction the player walks in: beside them, behind them and, if there is no
// room, in front of them. The first MAX_ALLIES are the usual ones. All of them exist twice,
// the second time farther away. That helps in corners.
static const u8 sAllyPlaces[] = {80, 176, 128, 104, 152, 56, 200, 32, 224, 16, 240, 0};

#define ALLY_PLACE_COUNT (ARRAY_COUNT(sAllyPlaces) * 2)

static bool32 GetAllyPlace(u32 place, s32 *x, s32 *y)
{
    u8 angle = sDungeon->walkAngle + sAllyPlaces[place % ARRAY_COUNT(sAllyPlaces)];
    s32 distance = Q_8(place < ARRAY_COUNT(sAllyPlaces) ? ALLY_DISTANCE : ALLY_DISTANCE_FAR);
    s32 playerX = PX(sDungeon->playerX);
    s32 playerY = PX(sDungeon->playerY);

    *x = sDungeon->playerX + Cos(angle, distance);
    *y = sDungeon->playerY + Sin(angle, distance);
    return CanStandAt(PX(*x), PX(*y)) && HasLineOfSight(playerX, playerY, PX(*x), PX(*y));
}

static bool32 IsAllyPlaceFree(u32 self, u32 place)
{
    u32 i, other;
    s8 gap;

    for (i = 0; i < sRun.allyCount; i++)
    {
        other = sDungeon->allies[i].place;
        if (i == self || other / ARRAY_COUNT(sAllyPlaces) != place / ARRAY_COUNT(sAllyPlaces))
            continue;
        gap = sAllyPlaces[other % ARRAY_COUNT(sAllyPlaces)] - sAllyPlaces[place % ARRAY_COUNT(sAllyPlaces)];
        if (abs(gap) < 28)
            return FALSE;
    }
    return TRUE;
}

// The allies walk beside and behind the player. Where nothing fits, they follow in a line.
static void MoveAllies(bool32 atOnce)
{
    u32 i, j, trail;
    s32 x, y, dx, dy;
    struct Dungeon *d = sDungeon;
    struct Ally *ally;

    for (i = 0; i < sRun.allyCount && atOnce; i++)
        d->allies[i].place = i;
    for (i = 0; i < sRun.allyCount; i++)
    {
        ally = &d->allies[i];
        // Returns to the usual place only now and then, as walls would make it change all the time
        if (d->frame % 32 == i && ally->place != i && IsAllyPlaceFree(i, i) && GetAllyPlace(i, &x, &y))
            ally->place = i;
        if (ally->place >= ALLY_PLACE_COUNT || !GetAllyPlace(ally->place, &x, &y))
        {
            for (j = 0; j < ALLY_PLACE_COUNT; j++)
            {
                if (IsAllyPlaceFree(i, j) && GetAllyPlace(j, &x, &y))
                    break;
            }
            ally->place = j;
            if (j == ALLY_PLACE_COUNT)
            {
                trail = (d->trailPos + TRAIL_LENGTH - (i + 1) * TRAIL_SPACING) % TRAIL_LENGTH;
                x = Q_8(d->trailX[trail]);
                y = Q_8(d->trailY[trail]);
            }
        }

        dx = (x - ally->x) / 4;
        dy = (y - ally->y) / 4;
        if (atOnce)
        {
            ally->x = x;
            ally->y = y;
        }
        else
        {
            ally->x += max(-ALLY_MAX_SPEED, min(dx, ALLY_MAX_SPEED));
            ally->y += max(-ALLY_MAX_SPEED, min(dy, ALLY_MAX_SPEED));
        }
        if (atOnce || (abs(dx) <= 0x60 && abs(dy) <= 0x60))
            ally->walkDir = d->walkDir;
        else if (abs(dx) > abs(dy))
            ally->walkDir = dx > 0 ? WALK_DIR_RIGHT : WALK_DIR_LEFT;
        else
            ally->walkDir = dy > 0 ? WALK_DIR_DOWN : WALK_DIR_UP;
    }
}

static u32 CalcAllyMaxHp(u32 index)
{
    u32 hp = CalcMaxHp(sRun.allies[index], GetLevel()) * 3 * (10 + sRun.boosts[CHEST_HP_BOOST]) / 10; // Boosts help the helpers too

    if (IsAllyMega(sRun.allies[index]))
        hp = hp * 13 / 10;
    return min(hp, MAX_HP);
}

static bool32 IsAllyHurt(void)
{
    u32 i;

    for (i = 0; i < sRun.allyCount; i++)
    {
        if (sDungeon->allyDamage[i] != 0)
            return TRUE;
    }
    return FALSE;
}

// A helper with a third of its HP or more gone
static bool32 IsAllyLow(void)
{
    u32 i;

    for (i = 0; i < sRun.allyCount; i++)
    {
        if (sDungeon->allyDamage[i] * 3 >= CalcAllyMaxHp(i))
            return TRUE;
    }
    return FALSE;
}

static void HealAllies(u32 divisor)
{
    struct Dungeon *d = sDungeon;
    u32 i, amount;

    for (i = 0; i < sRun.allyCount; i++)
    {
        if (d->allyDamage[i] == 0)
            continue;
        amount = min(CalcAllyMaxHp(i) / divisor, d->allyDamage[i]);
        d->allyDamage[i] -= amount;
        ShowDamage(PX(d->allies[i].x), PX(d->allies[i].y), amount, DIGITS_GREEN);
    }
}

// Helpers are lost for good when they are defeated.
static void KnockOutAlly(u32 index)
{
    struct Dungeon *d = sDungeon;
    u16 species = sRun.allies[index];
    u32 i;

    DestroyAllySprites();
    for (i = index + 1; i < sRun.allyCount; i++)
    {
        sRun.allies[i - 1] = sRun.allies[i];
        d->allies[i - 1] = d->allies[i];
        d->allyDamage[i - 1] = d->allyDamage[i];
        d->allyHurtTimer[i - 1] = d->allyHurtTimer[i];
    }
    sRun.allyCount--;
    CreateAllySprites();
    PlayInfinitySE(SE_FAINT);
    ShowBanner(gInfinityMons[species].name, sText_HelperFainted, 150);
}

static void HurtAlly(u32 index, struct Enemy *enemy, u32 power)
{
    struct Dungeon *d = sDungeon;
    struct Ally *ally = &d->allies[index];
    u32 modifier, damage;

    if (d->allyHurtTimer[index] != 0 || d->phase != PHASE_PLAY)
        return;
    damage = CalcDamage(GetEnemyMon(enemy), enemy->level, sRun.allies[index], GetLevel(), power,
                        GetInfinityMon(GetEnemyMon(enemy))->types[0], &modifier);
    damage = damage * sEnemyKinds[enemy->kind].attack / 10 * sEnemyAttackFactors[GetDifficulty()] / 10;
    damage = ApplyEnemyAttackBoosts(enemy, damage);
    if (HasBossEffect(enemy, ABILITY_EFFECT_STRONGER_SHOTS) || (!enemy->extraBar && HasBossEffect(enemy, ABILITY_EFFECT_BEAST_BOOST)))
        damage = damage * 5 / 4;
    damage = damage * 10 / (10 + sRun.boosts[CHEST_DEFENSE_BOOST]);
    damage = max(damage, MIN_DAMAGE);
    ShowDamage(PX(ally->x), PX(ally->y), damage, DIGITS_RED);
    d->allyHurtTimer[index] = 30;
    d->allyDamage[index] = min(d->allyDamage[index] + damage, 0xFFFF);
    if (d->allyDamage[index] >= CalcAllyMaxHp(index))
        KnockOutAlly(index);
}

// Whether a helper is that close. Sets index to it.
static bool32 HitsAlly(s32 x, s32 y, u32 reach, u32 *index)
{
    u32 i;

    for (i = 0; i < sRun.allyCount; i++)
    {
        if (DistanceSquared(x, y, PX(sDungeon->allies[i].x), PX(sDungeon->allies[i].y)) < reach * reach)
        {
            *index = i;
            return TRUE;
        }
    }
    return FALSE;
}

// A small bar below each helper
static void UpdateAllyBar(u32 index, s32 x, s32 y)
{
    struct Dungeon *d = sDungeon;
    u8 *spriteId = &d->allyBarSpriteIds[index];
    u32 maxHp, length;

    if (index >= sRun.allyCount)
    {
        if (*spriteId != MAX_SPRITES)
            DestroySprite(&gSprites[*spriteId]);
        *spriteId = MAX_SPRITES;
        return;
    }
    if (*spriteId == MAX_SPRITES)
        *spriteId = CreateSprite(&sHpBarTemplate, 0, 0, 1);
    if (*spriteId == MAX_SPRITES)
        return;
    maxHp = CalcAllyMaxHp(index);
    length = d->allyDamage[index] >= maxHp ? 1 : max((maxHp - d->allyDamage[index]) * 14 / maxHp, 1);
    gSprites[*spriteId].oam.tileNum = GetSpriteTileStartByTag(TAG_HP_BAR) + length * 2;
    PlaceSprite(&gSprites[*spriteId], x, y);
}

static void UpdateAllies(struct Enemy *target)
{
    u32 i, amount;
    struct Ally *ally;

    for (i = 0; i < sRun.allyCount; i++)
    {
        ally = &sDungeon->allies[i];
        if (sDungeon->allyHurtTimer[i] != 0)
            sDungeon->allyHurtTimer[i]--;
        if (GetRole(sRun.allies[i]) == ROLE_HEALER && sDungeon->frame % HEAL_INTERVAL == i * 40
         && sRun.hp < sDungeon->maxHp && sDungeon->enemiesLeft != 0) // So that waiting does not help
        {
            amount = min(sDungeon->maxHp / 25 + 1, sDungeon->maxHp - sRun.hp);
            ShowDamage(PX(sDungeon->playerX), PX(sDungeon->playerY), amount, DIGITS_GREEN);
            sRun.hp += amount;
            sDungeon->redrawTop |= REDRAW_HP;
        }
        if (ally->timer != 0)
        {
            ally->timer--;
        }
        else if (target != NULL && HasLineOfSight(PX(ally->x), PX(ally->y), PX(target->x), PX(target->y)))
        {
            ShootProjectile(ally->x, ally->y, AngleTo(PX(ally->x), PX(ally->y), PX(target->x), PX(target->y)), 0x300,
                            sRoles[GetRole(sRun.allies[i])].power, gInfinityMons[sRun.allies[i]].types[0], 40, TRUE, FALSE, i + 1);
            ally->timer = (COOLDOWN_ALLY + i * 5) * 20 / (20 + min(sRun.boosts[CHEST_SPEED_BOOST], MAX_SPEED_BOOSTS));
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
        if (CanHitEnemy(enemy)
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
    u8 type = gInfinityAttacks[sRun.attackB].type;
    u8 power = GetShotPowerB();
    u32 i;

    PlayInfinitySE(pattern == PATTERN_HEAL ? SE_USE_ITEM : GetKitOfType(type)->sfx);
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
        if (GetSetting(OPTION_SHAKE))
            d->shakeTimer = 24;
        HurtAllVisibleEnemies(power, type);
        break;
    case PATTERN_HEAL:
        HealTeam(3);
        break;
    }
    d->cooldownB = effect->cooldown;
    if (IsBossEffectActive(ABILITY_EFFECT_PRESSURE))
        d->cooldownB = d->cooldownB * 13 / 10;
    d->redrawBottom |= REDRAW_MIDDLE;
}

// Attacks need an enemy in sight, and healing needs lost HP to restore.
static bool32 ShouldUseAttackB(struct Enemy *target)
{
    if (!GetSetting(OPTION_AUTO_B))
        return FALSE;
    if (GetAttackPattern(sRun.attackB) == PATTERN_HEAL)
        return sRun.hp * 3 <= sDungeon->maxHp * 2 || IsAllyLow();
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
    type = gInfinityAttacks[sRun.attackB].type;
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
    struct Dungeon *d = sDungeon;
    struct Enemy *target;
    s8 turn;
    s32 dx = 0;
    s32 dy = 0;
    s32 speed = CalcPlayerSpeed(MON_PLAYER) * PLAYER_SPEED_PERCENT / 100
              * (20 + min(sRun.boosts[CHEST_SPEED_BOOST], MAX_SPEED_BOOSTS)) / 20;

    // There is nothing left to do but to look around and walk to the portal
    if (sRun.area == AREA_DUNGEON && d->portalOpen && d->enemiesLeft == 0)
        speed = speed * 3 / 2;
    UpdatePlayerStatus();
    if (d->status == STATUS_SLOW)
        speed = speed * 2 / 3;
    else if (d->status == STATUS_PARALYSIS)
        speed /= 2;
    speed = speed * (100 - d->trapSlow) / 100;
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
    d->isWalking = dx != 0 || dy != 0;
    if (d->isWalking)
    {
        if (dx != 0)
            d->walkDir = dx > 0 ? WALK_DIR_RIGHT : WALK_DIR_LEFT;
        else
            d->walkDir = dy > 0 ? WALK_DIR_DOWN : WALK_DIR_UP;
        MoveActor(&d->playerX, &d->playerY, dx, dy);
        d->aimAngle = AngleTo(0, 0, dx, dy);
        turn = d->aimAngle - d->walkAngle;
        d->walkAngle += max(-ALLY_TURN_SPEED, min(turn, ALLY_TURN_SPEED));
        if (dx != 0)
            d->facingRight = dx > 0;
        d->trailPos = (d->trailPos + 1) % TRAIL_LENGTH;
        d->trailX[d->trailPos] = PX(d->playerX);
        d->trailY[d->trailPos] = PX(d->playerY);
    }

    MoveAllies(FALSE);
    if (sRun.area != AREA_DUNGEON) // Nothing to fight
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
        ShootProjectile(d->playerX, d->playerY, d->aimAngle, 0x300, POWER_AUTO, GetPlayerAttackType(), 40, TRUE, FALSE, 0);
        d->autoTimer = COOLDOWN_AUTO - gInfinityPlayerMon.baseSpeed / 10;
    }

    if (JOY_NEW(A_BUTTON) && d->cooldownA == 0)
    {
        PlayInfinitySE(GetKitOfType(gInfinityAttacks[GetMoveA()].type)->sfx);
        d->burstShots = SHOTS_SPECIAL_A;
        d->cooldownA = COOLDOWN_A;
        d->redrawBottom |= REDRAW_LEFT;
    }
    if (d->burstShots != 0 && d->frame % 4 == 0)
    {
        ShootProjectile(d->playerX, d->playerY, d->aimAngle, 0x380, sPowersA[GetTierA()], gInfinityAttacks[GetMoveA()].type, 40, TRUE, TRUE, 0);
        d->burstShots--;
    }
    if (d->cooldownB == 0 && sRun.attackB != ATTACK_NONE && (JOY_NEW(B_BUTTON) || ShouldUseAttackB(target)))
        UseAttackB();
    UpdateBurstB();

    if (d->cooldownA != 0)
    {
        if (--d->cooldownA == 0)
            d->redrawBottom |= REDRAW_LEFT;
        else if (d->cooldownA % 8 == 0)
            d->redrawBars = TRUE;
    }
    if (d->cooldownB != 0)
    {
        if (--d->cooldownB == 0)
            d->redrawBottom |= REDRAW_MIDDLE;
        else if (d->cooldownB % 8 == 0)
            d->redrawBars = TRUE;
    }
    if (d->hurtTimer != 0)
        d->hurtTimer--;
}

// Legendary and mythical Pokémon, not paradox ones
static bool32 IsLegendEnemy(const struct Enemy *enemy)
{
    return enemy->kind == KIND_LEGENDARY && enemy->hp != 0 && enemy->dying == 0
        && (gInfinityMons[enemy->species].flags & MON_FLAG_SPECIAL);
}

// The epic song plays while a legendary Pokémon that the player has met is still there. Bosses keep theirs.
static void UpdateLegendSong(void)
{
    struct Dungeon *d = sDungeon;
    u32 i;

    if (sRun.area != AREA_DUNGEON || IsBossFloor() || d->trapBoss)
        return;
    for (i = 0; i < d->enemyCount; i++)
    {
        if (IsLegendEnemy(&d->enemies[i]) && (d->alertedGroups & (1 << d->enemies[i].group)))
        {
            PlaySongIfNew(MUS_INFINITY_LEGEND);
            return;
        }
    }
    if (sCurrentSong == MUS_INFINITY_LEGEND)
        PlaySongIfNew(GetFloorSong(d->theme));
}

static void AlertGroup(u32 group)
{
    struct Enemy *leader = &sDungeon->enemies[sDungeon->groupLeaders[group]];
    const struct EnemyKind *kind = &sEnemyKinds[leader->kind];
    const u8 *text;
    u8 *str = gStringVar4;

    if (sDungeon->alertedGroups & (1 << group))
        return;
    sDungeon->alertedGroups |= 1 << group;
    if (leader->hp == 0 || kind->text == NULL)
        return;
    if (kind->prefix != NULL)
        str = StringCopy(str, kind->prefix);
    StringCopy(str, GetInfinityMon(GetEnemyMon(leader))->name);
    text = kind->text;
    if (GetBossAbility(leader) != ABILITY_COUNT) // The name with its ability, and what that does
    {
        StringCopy(StringCopy(gStringVar4 + StringLength(gStringVar4), sText_AbilityPrefix), sBossAbilities[GetBossAbility(leader)].name);
        text = sBossAbilities[GetBossAbility(leader)].description;
    }
    if (leader->kind == KIND_SHINY && sDungeon->shinyTier > 1)
        text = sDungeon->shinyTier == 2 ? sText_Shiny2 : sText_Shiny3;
    ShowBanner(gStringVar4, text, 120);
    PlayInfinityCry(leader->species);
    if (IsLegendEnemy(leader))
        UpdateLegendSong();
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

#define BOSS_WARNING 36 // Frames in which the boss only flickers

// A cell that is a few steps away from the player
static u32 RandomCellAroundPlayer(void)
{
    u32 i, cell;

    for (i = 0; i < 40; i++)
    {
        cell = RandomFloorCell(4);
        if (sDungeon->dist[cell / MAP_SIZE][cell % MAP_SIZE] <= 7)
            break;
    }
    return cell;
}

static void MoveEnemyToCell(struct Enemy *enemy, u32 cell)
{
    enemy->x = Q_8((cell % MAP_SIZE) * 16 + 8);
    enemy->y = Q_8((cell / MAP_SIZE) * 16 + 8);
}

static void ShootBossRing(struct Enemy *boss, u32 shots, u8 angle)
{
    u32 i;

    PlayInfinitySE(GetKitOfType(gInfinityMons[boss->species].types[0])->sfx);
    for (i = 0; i < shots; i++)
        ShootProjectile(boss->x, boss->y, angle + i * 256 / shots, 0x160, POWER_ENEMY_SHOT,
                        gInfinityMons[boss->species].types[0], 100, FALSE, FALSE, boss - sDungeon->enemies);
}

// A ring of 16 directions, three of them left out
static void ShootShockwave(struct Enemy *boss)
{
    u32 i;
    u32 gap = Random() % 16;

    PlayInfinitySE(SE_M_EARTHQUAKE);
    for (i = 0; i < 16; i++)
    {
        if ((i + 16 - gap) % 16 < 3)
            continue;
        ShootProjectile(boss->x, boss->y, i * 16, 0x200, POWER_ENEMY_SHOT, gInfinityMons[boss->species].types[0], 70, FALSE, FALSE, boss - sDungeon->enemies);
    }
}

// A slow shot that appears somewhere near the player and drifts on
static void DropMeteor(struct Enemy *boss)
{
    u32 tries;
    s32 x, y;

    for (tries = 0; tries < 12; tries++) // Walls and places too close to the player do not count
    {
        x = PX(sDungeon->playerX) - 64 + Random() % 129;
        y = PX(sDungeon->playerY) - 48 + Random() % 97;
        if (!IsSolidAt(x, y) && DistanceSquared(x, y, PX(sDungeon->playerX), PX(sDungeon->playerY)) >= 28 * 28)
            break;
    }
    if (tries == 12)
        return;
    PlayInfinitySE(SE_BALL_BOUNCE_1);
    ShootProjectile(Q_8(x), Q_8(y), Random(), 0x90, POWER_ENEMY_SHOT, gInfinityMons[boss->species].types[0], 90, FALSE, FALSE, boss - sDungeon->enemies);
}

// Weaker copies of the boss itself
static void CallCopies(struct Enemy *boss)
{
    u32 i;
    u32 cell = (PX(boss->y) >> 4) * MAP_SIZE + (PX(boss->x) >> 4);

    for (i = 0; i < 2 && sDungeon->enemyCount < 22; i++)
    {
        cell = RandomFloorCellNear(cell);
        SpawnEnemy(KIND_NORMAL, 0, boss->species, boss->level - 3, cell);
        sDungeon->enemies[sDungeon->enemyCount - 1].alerted = TRUE;
    }
    PlayInfinitySE(SE_M_DOUBLE_TEAM);
    sDungeon->redrawBottom = TRUE;
}

// These shots start around the player and fly to the middle. There is always a gap.
static void ShootBlackHole(struct Enemy *boss)
{
    u32 i;
    u8 angle = Random();

    PlayInfinitySE(SE_M_CONFUSE_RAY);
    for (i = 0; i < 11; i++)
    {
        ShootProjectile(sDungeon->playerX + Cos(angle, 88) * 256, sDungeon->playerY + Sin(angle, 88) * 256,
                        angle + 128, 0x120, POWER_ENEMY_SHOT, gInfinityMons[boss->species].types[0], 70, FALSE, FALSE, boss - sDungeon->enemies);
        angle += 18;
    }
}

static void CallHelpers(struct Enemy *boss)
{
    u32 i;
    u32 cell = RandomCellAroundPlayer();

    for (i = 0; i < 2 && sDungeon->enemyCount < 22; i++)
    {
        SpawnEnemy(KIND_NORMAL, 0, RandomSpecies(GetFloorBlock()), boss->level - 3, cell);
        sDungeon->enemies[sDungeon->enemyCount - 1].alerted = TRUE;
        cell = RandomFloorCellNear(cell);
    }
    PlayInfinityCry(boss->species);
    sDungeon->redrawBottom = TRUE;
}

// The boss rises into the air, crosses the screen over walls and everything else, and lands near the player.
static bool32 UpdateBossFlight(struct Enemy *boss, u32 step)
{
    struct Dungeon *d = sDungeon;
    s32 direction = d->bossAngle != 0 ? -1 : 1;

    if (step < BOSS_WARNING)
        return TRUE;
    step -= BOSS_WARNING;
    if (step < 24)
    {
        boss->y -= Q_8(7);
    }
    else if (step == 24)
    {
        boss->x = Q_8(d->camX + DISPLAY_WIDTH / 2 - direction * (DISPLAY_WIDTH / 2 + 36));
        boss->y = d->playerY;
        PlayInfinityCry(boss->species);
    }
    else if (step < 24 + 54)
    {
        boss->x += Q_8(6) * direction;
        if (step % 8 == 0)
            ShootProjectile(boss->x, boss->y, step % 16 == 0 ? 64 : 192, 0x180, POWER_ENEMY_SHOT,
                            gInfinityMons[boss->species].types[0], 60, FALSE, FALSE, boss - sDungeon->enemies);
    }
    else
    {
        MoveEnemyToCell(boss, RandomCellAroundPlayer());
        PlayInfinitySE(SE_WARP_IN);
        return FALSE;
    }
    return TRUE;
}

// Returns FALSE at the end of the attack.
static bool32 UpdateBossAttack(struct Enemy *boss)
{
    struct Dungeon *d = sDungeon;
    u32 step = d->bossStep++;
    bool32 weak = boss->hp * 2 < boss->maxHp; // The attacks get harder then
    u8 type = gInfinityMons[boss->species].types[0];
    u32 i, amount;

    switch (d->bossAttack)
    {
    case BOSS_ATTACK_RING:
        if (step == BOSS_WARNING || step == BOSS_WARNING + 26 || (weak && step == BOSS_WARNING + 52))
            ShootBossRing(boss, 12, step * 4);
        return step < BOSS_WARNING + 60;
    case BOSS_ATTACK_SPIRAL:
        if (step >= BOSS_WARNING && step % (weak ? 5 : 7) == 0)
        {
            ShootProjectile(boss->x, boss->y, step * 3, 0x1A0, POWER_ENEMY_SHOT, type, 60, FALSE, FALSE, boss - sDungeon->enemies);
            ShootProjectile(boss->x, boss->y, step * 3 + 128, 0x1A0, POWER_ENEMY_SHOT, type, 60, FALSE, FALSE, boss - sDungeon->enemies);
        }
        return step < BOSS_WARNING + 100;
    case BOSS_ATTACK_TELEPORT:
        i = step % 70;
        if (i == BOSS_WARNING)
        {
            d->bossHidden = TRUE;
            PlayInfinitySE(SE_WARP_OUT);
        }
        else if (i == BOSS_WARNING + 14)
        {
            MoveEnemyToCell(boss, RandomCellAroundPlayer());
            d->bossHidden = FALSE;
            PlayInfinitySE(SE_WARP_IN);
        }
        else if (i == BOSS_WARNING + 32)
        {
            d->bossAngle = AngleTo(PX(boss->x), PX(boss->y), PX(d->playerX), PX(d->playerY));
            for (i = 0; i < 5; i++)
                ShootProjectile(boss->x, boss->y, d->bossAngle - 28 + i * 14, 0x1C0, POWER_ENEMY_SHOT, type, 80, FALSE, FALSE, boss - sDungeon->enemies);
        }
        return step < (weak ? 139 : 69);
    case BOSS_ATTACK_CHARGE:
        if (step == BOSS_WARNING - 8) // The player has this long to get out of the way
            d->bossAngle = AngleTo(PX(boss->x), PX(boss->y), PX(d->playerX), PX(d->playerY));
        else if (step == BOSS_WARNING)
            PlayInfinitySE(SE_M_TAKE_DOWN);
        if (step >= BOSS_WARNING && step < BOSS_WARNING + 36)
            MoveActor(&boss->x, &boss->y, Cos(d->bossAngle, weak ? 0x580 : 0x480), Sin(d->bossAngle, weak ? 0x580 : 0x480));
        return step < BOSS_WARNING + 50;
    case BOSS_ATTACK_FLIGHT:
        return UpdateBossFlight(boss, step);
    case BOSS_ATTACK_BLACK_HOLE:
        if (step == BOSS_WARNING || (weak && step == BOSS_WARNING + 50))
            ShootBlackHole(boss);
        return step < BOSS_WARNING + 60;
    case BOSS_ATTACK_CALL:
        if (step == BOSS_WARNING)
            CallHelpers(boss);
        return step < BOSS_WARNING + 20;
    case BOSS_ATTACK_HEAL:
        if (step >= BOSS_WARNING && step % 16 == 0)
        {
            amount = min(boss->maxHp / (HasBossEffect(boss, ABILITY_EFFECT_DOUBLE_HEAL) ? 20 : 40), boss->maxHp - boss->hp);
            boss->hp += amount;
            ShowDamage(PX(boss->x), PX(boss->y), amount, DIGITS_GREEN);
            UpdateEnemyHpBar(boss);
            PlayInfinitySE(SE_M_MOONLIGHT);
        }
        return step < BOSS_WARNING + 64;
    case BOSS_ATTACK_TIME:
        if (step == BOSS_WARNING)
        {
            d->status = STATUS_SLOW;
            d->statusSteps = weak ? 45 : 30;
            PlayInfinitySE(SE_M_CONFUSE_RAY);
        }
        else if (step == BOSS_WARNING + 10 || step == BOSS_WARNING + 40)
        {
            ShootBossRing(boss, 12, step * 4);
        }
        return step < BOSS_WARNING + 50;
    case BOSS_ATTACK_SHOCKWAVE: // Dense fast rings, each with a gap somewhere
        if (step == BOSS_WARNING || step == BOSS_WARNING + 40 || (weak && step == BOSS_WARNING + 80))
            ShootShockwave(boss);
        return step < BOSS_WARNING + 90;
    case BOSS_ATTACK_METEORS: // Slow shots appear around the player
        if (step >= BOSS_WARNING && step < BOSS_WARNING + 72 && step % (weak ? 6 : 9) == 0)
            DropMeteor(boss);
        return step < BOSS_WARNING + 80;
    case BOSS_ATTACK_DOUBLE_TEAM: // Two copies that fight along
        if (step == BOSS_WARNING)
            CallCopies(boss);
        return step < BOSS_WARNING + 20;
    }
    return FALSE;
}

// Returns whether the boss attacks, which it does instead of walking.
static bool32 UpdateBoss(struct Enemy *boss)
{
    struct Dungeon *d = sDungeon;
    u32 i, amount;

    if (d->bossIdleTimer < 0xFFFF)
        d->bossIdleTimer++;
    if (d->bossIdleTimer >= 180 && d->bossIdleTimer % 30 == 0 && boss->hp < boss->maxHp && HasBossEffect(boss, ABILITY_EFFECT_REGENERATE))
    {
        amount = min(boss->maxHp / 50, boss->maxHp - boss->hp);
        boss->hp += amount;
        ShowDamage(PX(boss->x), PX(boss->y), amount, DIGITS_GREEN);
        UpdateEnemyHpBar(boss);
    }
    if (d->bossAttack == BOSS_ATTACK_NONE)
    {
        if (d->bossTimer != 0)
            d->bossTimer--;
        if (d->bossTimer != 0 || !boss->seesPlayer)
            return FALSE;
        for (i = 0; sBosses[i].species != boss->species; i++)
            ;
        d->bossAttack = sBosses[i].attacks[d->bossAttacks++ % (boss->extraBar ? 2 : 3)];
        d->bossAngle = d->bossAttacks / 2 % 2; // For the flight: where it comes from
        d->bossStep = 0;
        if (d->bannerTimer == 0)
            ShowBanner(gInfinityMons[boss->species].name, sBossAttackNames[d->bossAttack], 60);
    }
    if (!UpdateBossAttack(boss))
    {
        d->bossAttack = BOSS_ATTACK_NONE;
        d->bossTimer = boss->hp * 2 < boss->maxHp ? 80 : 140;
    }
    if (boss->attackTimer != 0)
    {
        boss->attackTimer--;
    }
    else if (!d->bossHidden && DistanceSquared(PX(boss->x), PX(boss->y), PX(d->playerX), PX(d->playerY)) < 22 * 22)
    {
        HurtPlayer(boss, POWER_CONTACT);
        boss->attackTimer = 32;
    }
    return TRUE;
}

// Only so many enemies come close to the player at once. The others wait a little further away, so that
// there are not more than the screen can show, and the game does not slow down.
#define CROWD_LIMIT 12
#define CROWD_RANGE 80
// Further away than this, enemies are off the screen. They move in every other frame, twice as far each time.
#define FAR_RANGE 160

static u32 CountCrowd(void)
{
    u32 i;
    u32 count = 0;
    struct Enemy *enemy;

    for (i = 0; i < sDungeon->enemyCount; i++)
    {
        enemy = &sDungeon->enemies[i];
        if (enemy->active && !enemy->dying
         && DistanceSquared(PX(enemy->x), PX(enemy->y), PX(sDungeon->playerX), PX(sDungeon->playerY)) < CROWD_RANGE * CROWD_RANGE)
            count++;
    }
    return count;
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
    u32 shots;
    s32 speed;
    u8 angle;
    bool32 far;

    if (enemy->dying)
    {
        if (enemy->lootLeft)
            DropLoot(enemy);
        if (--enemy->dying == 0)
        {
            enemy->active = FALSE;
            RemoveEnemySprites(enemy);
        }
        return;
    }

    if (UpdateEnemyStatus(index))
        return;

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
    if (enemy->kind == KIND_BOSS && UpdateBoss(enemy))
        return;
    if (sDungeon->crowd >= CROWD_LIMIT && distance >= CROWD_RANGE * CROWD_RANGE && enemy->kind != KIND_BOSS
     && !(enemy->ranged && enemy->seesPlayer))
        return; // Waits until there is room, which costs hardly any time
    far = distance >= FAR_RANGE * FAR_RANGE && enemy->kind != KIND_BOSS;
    if (far && (sDungeon->frame + index) % 2 != 0)
        return;

    if ((sDungeon->frame + index) % 2 == 0)
        enemy->angle = enemy->seesPlayer ? AngleTo(x, y, playerX, playerY) : AngleAlongPath(x, y);
    angle = enemy->angle;
    speed = enemy->speed;
    if (enemy->status == STATUS_SLOW || enemy->status == STATUS_PARALYSIS)
        speed /= 2;
    if (far)
        speed *= 2;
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
            shots = sEnemyKinds[enemy->kind].shots + (GetDepth() >= DEEP_FLOOR);
            for (i = 0; i < shots; i++)
                ShootProjectile(enemy->x, enemy->y, angle - (shots - 1) * 8 + i * 16, 0x1A0, POWER_ENEMY_SHOT,
                                GetInfinityMon(GetEnemyMon(enemy))->types[0], 72, FALSE, FALSE, index);
            // From 46 to 95 frames, depending on the speed
            enemy->shootTimer = 71 - min(GetInfinityMon(GetEnemyMon(enemy))->baseSpeed, 120) * 5 / 24 + Random() % 25 + GetEarlyDelay();
            if (HasCondition(CONDITION_RAPID_FIRE))
                enemy->shootTimer /= 2;
            if (GetDepth() >= DEEP_FLOOR)
                enemy->shootTimer = enemy->shootTimer * 2 / 3;
        }
    }
    if (speed > 0 && sDungeon->crowd >= CROWD_LIMIT && distance >= CROWD_RANGE * CROWD_RANGE && enemy->kind != KIND_BOSS)
        speed = 0; // Waits until there is room
    if (speed != 0)
        MoveActor(&enemy->x, &enemy->y, Cos(angle, speed), Sin(angle, speed));

    // Push overlapping enemies apart, checking some of the pairs in each frame
    for (j = sDungeon->frame % 8; j < sDungeon->enemyCount; j += 8)
    {
        other = &sDungeon->enemies[j];
        if (j != index && other->active && abs(x - PX(other->x)) < 15 && abs(y - PX(other->y)) < 15
         && DistanceSquared(x, y, PX(other->x), PX(other->y)) < 15 * 15)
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
            enemy->attackTimer = 32 + GetEarlyDelay() / 2;
        }
        else if (HitsAlly(x, y, reach, &i))
        {
            HurtAlly(i, enemy, POWER_CONTACT);
            enemy->attackTimer = 32 + GetEarlyDelay() / 2;
        }
    }
}

static bool32 IsCaughtByGuard(s32 x, s32 y)
{
    u32 i;
    struct Ally *ally;

    for (i = 0; i < sRun.allyCount; i++)
    {
        ally = &sDungeon->allies[i];
        if (GetRole(sRun.allies[i]) == ROLE_GUARD && DistanceSquared(x, y, PX(ally->x), PX(ally->y)) < 14 * 14)
            return TRUE;
    }
    return FALSE;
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
            else if (IsCaughtByGuard(x, y))
            {
                RemoveProjectile(shot);
            }
            else if (HitsAlly(x, y, 9, &j))
            {
                HurtAlly(j, &sDungeon->enemies[shot->owner], shot->power);
                RemoveProjectile(shot);
            }
            continue;
        }
        for (j = 0; j < sDungeon->enemyCount; j++)
        {
            enemy = &sDungeon->enemies[j];
            // Most enemies are far from the shot, and no reach is bigger than 24
            if (abs(x - PX(enemy->x)) >= 24 || abs(y - PX(enemy->y)) >= 24)
                continue;
            if (!CanHitEnemy(enemy) || (shot->hitMask & (1 << j)))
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
                PlayInfinitySE(SE_EXP);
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
            if (distance < 16 * 16 && (sRun.hp < sDungeon->maxHp || IsAllyHurt()) && !IsBossEffectActive(ABILITY_EFFECT_NO_BERRIES))
            {
                pickup->active = FALSE;
                DestroySprite(&gSprites[pickup->spriteId]);
                PlayInfinitySE(SE_USE_ITEM);
                HealTeam(4);
                sDungeon->status = STATUS_NONE;
            }
            break;
        case PICKUP_CHEST: // The value is set once the chest has been opened
            if (distance < 18 * 18 && pickup->value == 0)
            {
                pickup->value = 1;
                gSprites[pickup->spriteId].oam.tileNum += 16;
                OpenChest(pickup);
                AdvanceGoal(GOAL_CHESTS);
            }
            break;
        case PICKUP_SHARD:
            if (distance < 16 * 16)
            {
                pickup->active = FALSE;
                DestroySprite(&gSprites[pickup->spriteId]);
                PlayInfinitySE(SE_SUCCESS);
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
    AddToDex(DEX_OWNED, npc->species);
    UnlockAchievement(ACHIEVEMENT_RESCUE);
    PlayInfinityCry(npc->species);
    ShowBanner(gInfinityMons[npc->species].name, sText_Rescued, 150);
    RemoveNpc(npc);
    AdvanceGoal(GOAL_RESCUE);
}

static void UpdateRareNpc(struct Npc *npc, u32 distance)
{
    s32 oldX = npc->x;
    s32 oldY = npc->y;
    s32 speed = CalcPlayerSpeed(MON_PLAYER) * 3 / 4;

    if (distance > 100 * 100)
        return;
    if (!npc->noticed)
    {
        npc->noticed = TRUE;
        PlayInfinityCry(npc->species);
        ShowBanner(sText_Rare, sText_RareHelp, 120);
    }
    if (sDungeon->frame % 24 == 0)
        npc->angle = AngleTo(PX(sDungeon->playerX), PX(sDungeon->playerY), PX(npc->x), PX(npc->y)) - 32 + Random() % 64;
    MoveActor(&npc->x, &npc->y, Cos(npc->angle, speed), Sin(npc->angle, speed));
    if (npc->x == oldX && npc->y == oldY)
        npc->angle += 64 + Random() % 128;
}

// The price of a bonus rises with the number the player already has.
static u32 GetShopPrice(u32 item)
{
    switch (item)
    {
    case SHOP_ATTACK_B:
        return 40;
    case ITEM_SPLICER:
        return SPLICER_PRICE;
    case CHEST_LEVEL_CANDY:
        return 20 + GetLevel() * 2;
    case CHEST_REVIVE:
        return 80 * (sRun.boosts[item] + 1);
    case CHEST_SPEED_BOOST:
        return 40 * (sRun.boosts[item] + 1);
    default:
        return 30 * (sRun.boosts[item] + 1);
    }
}

static bool32 IsSoldOut(u32 item)
{
    switch (item)
    {
    case SHOP_ATTACK_B:
        return FALSE;
    case ITEM_SPLICER:
        return sRunExtra.splicers >= MAX_SPLICERS;
    case CHEST_LEVEL_CANDY:
        return GetLevel() >= GetMaxLevel();
    case CHEST_SPEED_BOOST:
        return sRun.boosts[item] >= MAX_SPEED_BOOSTS;
    default:
        return sRun.boosts[item] >= MAX_BOOSTS;
    }
}

static void DrawShop(void)
{
    u32 i, y, item;
    const u8 *color;

    CopyToWindowPixelBuffer(WIN_HELPERS, sHudMenuGfx, sizeof(sHudMenuGfx), 0);
    Print(WIN_HELPERS, 8, 2, sTextYellow, sText_ShopName);
    StringCopyStardust(sText_Stardust);
    Print(WIN_HELPERS, 200 - GetStringWidth(FONT_SMALL_NARROW, gStringVar4, 0), 2, sTextYellow, gStringVar4);
    for (i = 0; i < sDungeon->offerCount; i++)
    {
        item = sDungeon->offers[i];
        y = 15 + i * 12;
        color = i == sDungeon->menuPos ? sTextWhite : sTextGray;
        if (i == sDungeon->menuPos)
            Print(WIN_HELPERS, 6, y, sTextYellow, sText_Cursor);
        Print(WIN_HELPERS, 16, y, color, item == SHOP_ATTACK_B ? sText_AttackB
              : item == ITEM_SPLICER ? sItem_Splicer : sChestItems[item].name);
        if (IsSoldOut(item))
            StringCopy(gStringVar4, sText_Full);
        else
            ConvertIntToDecimalStringN(gStringVar4, GetShopPrice(item), STR_CONV_MODE_LEFT_ALIGN, 5);
        Print(WIN_HELPERS, 200 - GetStringWidth(FONT_SMALL_NARROW, gStringVar4, 0), y,
              !IsSoldOut(item) && GetShopPrice(item) <= sSave.stardust ? sTextYellow : sTextGray, gStringVar4);
    }
    FillWindowPixelRect(WIN_HELPERS, PIXEL_FILL(COL_GLOW), 8, 64, 192, 1);
    item = sDungeon->offers[sDungeon->menuPos];
    Print(WIN_HELPERS, 8, 65, sTextWhite, item == SHOP_ATTACK_B ? sText_AttackBHelp
          : item == ITEM_SPLICER ? sItem_SplicerHelp : sChestItems[item].description);
    Print(WIN_HELPERS, 200 - GetStringWidth(FONT_SMALL_NARROW, sText_BuyHelp, 0), 65, sTextWhite, sText_BuyHelp);
    CopyWindowToVram(WIN_HELPERS, COPYWIN_GFX);
}

static void OpenShop(void)
{
    HideBanner();
    sDungeon->menuPos = 0;
    sDungeon->phase = PHASE_SHOP;
    DrawShop();
    PutWindowTilemap(WIN_HELPERS);
    CopyBgTilemapBufferToVram(0);
    PlayInfinityCry(MON_KECLEON);
}

static void CloseShop(void)
{
    ClearWindowTilemap(WIN_HELPERS);
    CopyBgTilemapBufferToVram(0);
    sDungeon->phase = PHASE_PLAY;
    sDungeon->redrawBottom = TRUE;
}

// The saved run gets the item as well. Otherwise the stardust would be gone without it
// when the player continues from this rest area.
static void BuyOffer(void)
{
    struct Run unsaved; // Without a checkpoint, the save is of another rest area or even another run
    struct Run *saved = !IsCheckpoint() ? &unsaved : IsDailyRun() ? &sSave.dailyRun : &sSave.run;
    u32 item = sDungeon->offers[sDungeon->menuPos];

    unsaved = sRun;

    if (IsSoldOut(item) || GetShopPrice(item) > sSave.stardust)
    {
        PlayInfinitySE(SE_FAILURE);
        return;
    }

    sSave.stardust -= GetShopPrice(item);
    sDungeon->redrawBottom = TRUE;
    PlayInfinitySE(SE_SUCCESS);
    switch (item)
    {
    case SHOP_ATTACK_B:
        saved->canChooseAttack = TRUE;
        sRun.canChooseAttack = TRUE;
        CloseShop(); // The choice opens right away
        break;
    case CHEST_LEVEL_CANDY:
        GainExp(ExpToNextLevel() - sRun.exp);
        saved->level = sRun.level;
        if (saved == &sSave.run)
            sSave.runExtra2.levelHigh = sRunExtra2.levelHigh;
        saved->exp = 0;
        saved->canChooseAttack |= sRun.canChooseAttack;
        break;
    case ITEM_SPLICER:
        sRunExtra.splicers++;
        if (IsCheckpoint())
            sSave.runExtra.splicers++;
        break;
    default:
        sRun.boosts[item] = min(sRun.boosts[item] + 1, 0xFF);
        saved->boosts[item] = min(saved->boosts[item] + 1, 0xFF);
        UpdateMaxHp();
        ShowBanner(sChestItems[item].name, sChestItems[item].description, 90);
        break;
    }
    WriteSave();
    if (sDungeon->phase == PHASE_SHOP)
        DrawShop();
}

static void UpdateShop(void)
{
    struct Dungeon *d = sDungeon;

    if (JOY_NEW(DPAD_UP | DPAD_DOWN))
    {
        d->menuPos = (d->menuPos + (JOY_NEW(DPAD_DOWN) ? 1 : d->offerCount - 1)) % d->offerCount;
        PlayInfinitySE(SE_SELECT);
        DrawShop();
    }
    else if (JOY_NEW(A_BUTTON))
    {
        BuyOffer();
    }
    else if (JOY_NEW(B_BUTTON | START_BUTTON))
    {
        PlayInfinitySE(SE_SELECT);
        CloseShop();
    }
}

// It always works. The save keeps the Pokémon even if the player gives up right after.
static void UpdateShinyNpc(struct Npc *npc, u32 distance)
{
    if (!npc->noticed)
    {
        if (distance >= 18 * 18)
            return;
        npc->noticed = TRUE;
        npc->angle = 0;
        DestroySprite(&gSprites[npc->extraSpriteId]);
        npc->extraSpriteId = CreateSprite(&sBallTemplate, 0, 0, 10);
        RecordShiny(npc->species, sDungeon->shinyTier);
        PlayInfinitySE(SE_BALL_OPEN);
        return;
    }
    npc->angle++;
    if (npc->angle == CATCH_FRAMES)
    {
        ShowBanner(gInfinityMons[npc->species].name, sText_ShinyCaught, 150);
        RemoveNpc(npc);
        UnlockAchievement(ACHIEVEMENT_SHINY);
        PlayInfinitySE(SE_SUCCESS);
        WriteSave();
    }
    else if (npc->angle % 24 == 0)
    {
        PlayInfinitySE(SE_BALL);
    }
}

static void UpdateNpcs(void)
{
    u32 i, distance;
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
                AddAlly(species, npc->x, npc->y);
                PlayInfinitySE(SE_SUCCESS);
                ShowBanner(gInfinityMons[species].name, sText_Caught, 150);
            }
            else
            {
                UpdateRareNpc(npc, distance);
            }
            break;
        case NPC_SHINY:
            UpdateShinyNpc(npc, distance);
            break;
        case NPC_SHOP:
            if (distance >= 26 * 26)
            {
                if (sDungeon->shopPrompt)
                    HideBanner();
            }
            else if (JOY_NEW(A_BUTTON))
            {
                OpenShop();
            }
            else if (sDungeon->bannerTimer == 0 && !sDungeon->shopPrompt)
            {
                ShowBanner(sText_ShopName, sText_ShopPrompt, 0);
                sDungeon->shopPrompt = TRUE;
            }
            break;
        }
    }
}

// The star shows the way to the portal, or to what is missing once all enemies are gone.
static bool32 GetMarkerTarget(s32 *x, s32 *y)
{
    u32 i;
    struct Pickup *pickup;

    if (sDungeon->phase == PHASE_HELPER) // Another star shows the choice
        return FALSE;
    if (sDungeon->enemiesLeft == 0 && sDungeon->npcs[SHINY_NPC].kind == NPC_SHINY)
    {
        *x = PX(sDungeon->npcs[SHINY_NPC].x);
        *y = PX(sDungeon->npcs[SHINY_NPC].y);
        return TRUE;
    }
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

// Which of the two pictures to show. With the offset, not all of them change in the same frame, which would take too long.
static u32 GetWalkStep(u32 offset, bool32 walking)
{
    return (sDungeon->frame + offset) / (walking ? 8 : 20) % 2;
}

// The direction of an angle. Stays the same close to a diagonal, so that nobody turns back and forth.
static u32 TurnTo(u32 dir, u8 angle)
{
    static const u8 sAngles[] = {64, 192, 128, 0};
    static const u8 sDirs[] = {WALK_DIR_RIGHT, WALK_DIR_DOWN, WALK_DIR_LEFT, WALK_DIR_UP};

    if (abs((s8)(angle - sAngles[dir])) < 40)
        return dir;
    return sDirs[(u8)(angle + 32) / 64];
}

static u32 LookAt(u32 dir, s32 dx, s32 dy)
{
    bool32 sideways = dir == WALK_DIR_LEFT || dir == WALK_DIR_RIGHT;

    sideways = sideways ? abs(dx) * 4 > abs(dy) * 3 : abs(dx) * 3 > abs(dy) * 4;
    if (sideways)
        return dx > 0 ? WALK_DIR_RIGHT : WALK_DIR_LEFT;
    return dy > 0 ? WALK_DIR_DOWN : WALK_DIR_UP;
}

static void UpdateEnemySprites(u32 index)
{
    struct Enemy *enemy = &sDungeon->enemies[index];
    struct Sprite *sprite;
    s32 x = PX(enemy->x);
    s32 y = PX(enemy->y) - 8 - (enemy->hovers ? GetHoverHeight(index + 1) : 0);
    s32 barY = PX(enemy->y) - (enemy->big ? 38 : enemy->hovers ? 30 : 25);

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
    if (enemy->kind == KIND_BOSS) // Has ways of its own to move, but always looks at the player
        enemy->walkDir = LookAt(enemy->walkDir, sDungeon->playerX - enemy->x, sDungeon->playerY - enemy->y);
    else if (enemy->alerted)
        enemy->walkDir = TurnTo(enemy->walkDir, enemy->angle);
    UpdateInfinityActor(sprite, enemy->walkDir, GetWalkStep(index * 3, enemy->alerted));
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

    if (enemy->kind == KIND_BOSS && sDungeon->bossAttack != BOSS_ATTACK_NONE)
    {
        if (sDungeon->bossHidden)
            gSprites[enemy->spriteId].invisible = TRUE;
        if (enemy->auraSpriteId != MAX_SPRITES && (sDungeon->bossHidden || sDungeon->frame % 8 < 4))
            gSprites[enemy->auraSpriteId].invisible = TRUE; // Flickers during the attack
    }

    // Only those that were hit have a bar
    if (enemy->barSpriteId == MAX_SPRITES && (enemy->big || enemy->hp < enemy->maxHp))
    {
        enemy->barSpriteId = CreateSpriteIfFree(&sHpBarTemplate, 1);
        UpdateEnemyHpBar(enemy);
    }
    if (enemy->barSpriteId != MAX_SPRITES)
    {
        sprite = &gSprites[enemy->barSpriteId];
        PlaceSprite(sprite, x, barY);
        if (enemy->dying || (enemy->kind == KIND_BOSS && sDungeon->bossHidden))
            sprite->invisible = TRUE;
    }
    if (enemy->extraBar && enemy->barSpriteId != MAX_SPRITES && enemy->reserveBarSpriteId == MAX_SPRITES)
    {
        enemy->reserveBarSpriteId = CreateSpriteIfFree(&sHpBarTemplate, 1);
        if (enemy->reserveBarSpriteId != MAX_SPRITES)
            gSprites[enemy->reserveBarSpriteId].oam.tileNum = GetSpriteTileStartByTag(TAG_HP_BAR) + 15 * 2;
    }
    else if (!enemy->extraBar && enemy->reserveBarSpriteId != MAX_SPRITES)
    {
        DestroySprite(&gSprites[enemy->reserveBarSpriteId]);
        enemy->reserveBarSpriteId = MAX_SPRITES;
    }
    if (enemy->reserveBarSpriteId != MAX_SPRITES)
    {
        sprite = &gSprites[enemy->reserveBarSpriteId];
        PlaceSprite(sprite, x, barY - 4);
        if (enemy->barSpriteId == MAX_SPRITES || gSprites[enemy->barSpriteId].invisible)
            sprite->invisible = TRUE;
    }
    UpdateStatusSprite(&enemy->statusSpriteId,
                       !enemy->dying && (enemy->status != STATUS_NONE || (enemy->kind == KIND_SHINY && sDungeon->frame % 32 < 16)),
                       enemy->status != STATUS_NONE ? enemy->status - 1 : ICON_SHINY + sDungeon->shinyTier - 1, x + 13, barY - 6);
}

static void UpdateSpritePositions(void)
{
    u32 i;
    struct Npc *npc;
    struct Ally *ally;
    struct Dungeon *d = sDungeon;
    struct Sprite *sprite;

    if (d->spriteRetryTimer != 0)
        d->spriteRetryTimer--;
    d->spritesMade = 0;
    d->lootMade = 0;
    d->noFreeSprite = FALSE;
    sprite = &gSprites[d->playerSpriteId];
    PlaceSprite(sprite, PX(d->playerX), PX(d->playerY) - 8 - (sRun.area == AREA_SPACE || DoesSpeciesHover(MON_PLAYER) ? GetHoverHeight(0) : 0));
    SetActorDepth(sprite);
    if (d->walkPics != NULL)
    {
        UpdatePlayerWalk(sprite);
        if (d->walkFlags & WALK_BIG) // The feet stay where they are
            sprite->y -= 16;
    }
    else
    {
        SetSpriteFacing(sprite, d->facingRight);
        UpdateMonIconFrame(sprite);
    }
    if (d->hurtTimer % 8 >= 4 || d->phase == PHASE_RESULT)
        sprite->invisible = TRUE;
    if (d->playerAuraSpriteId != MAX_SPRITES)
    {
        sprite = &gSprites[d->playerAuraSpriteId];
        PlaceSprite(sprite, PX(d->playerX), PX(d->playerY) - 10);
        sprite->oam.tileNum = GetSpriteTileStartByTag(TAG_AURA) + (d->frame / 8 % 2) * 64;
        sprite->subpriority = min(gSprites[d->playerSpriteId].subpriority + 1, 244);
        if (gSprites[d->playerSpriteId].invisible)
            sprite->invisible = TRUE;
    }
    UpdateStatusSprite(&d->crystalSpriteId, sRunExtra.tera && d->phase != PHASE_RESULT, ICON_CRYSTAL,
                       PX(d->playerX), PX(d->playerY) - 28);
    UpdateStatusSprite(&d->statusSpriteId, d->status != STATUS_NONE && d->phase != PHASE_RESULT, d->status - 1,
                       PX(d->playerX) + 10, PX(d->playerY) - 28);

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
        if (npc->kind != NPC_RESCUED || (d->phase == PHASE_HELPER && i == d->menuPos))
            UpdateInfinityActor(sprite, npc->kind == NPC_RARE && npc->noticed ? TurnTo(WALK_DIR_DOWN, npc->angle) : WALK_DIR_DOWN,
                                GetWalkStep(i * 5, npc->kind == NPC_RARE && npc->noticed));
        if (npc->kind == NPC_SHINY && npc->noticed)
        {
            // The ball lies still for a moment and then shakes
            PlaceSprite(&gSprites[npc->extraSpriteId],
                        PX(npc->x) + (npc->angle % 24 < 12 && npc->angle >= 24 ? Sin(npc->angle % 24 * 21, 3) : 0), PX(npc->y) - 5);
            if (npc->angle >= 6)
                sprite->invisible = TRUE;
            continue;
        }
        PlaceSprite(&gSprites[npc->extraSpriteId], PX(npc->x), PX(npc->y) - (npc->kind == NPC_CAPTIVE ? 8 : 30));
        if (npc->kind == NPC_RESCUED || (npc->kind == NPC_SHOP && d->phase == PHASE_HELPER))
            gSprites[npc->extraSpriteId].invisible = npc->kind == NPC_SHOP || d->phase != PHASE_HELPER || i != d->menuPos;
        else if (npc->kind != NPC_CAPTIVE && d->frame % 32 >= 22)
            gSprites[npc->extraSpriteId].invisible = TRUE;
    }
    for (i = 0; i < sRun.allyCount; i++)
    {
        ally = &d->allies[i];
        sprite = &gSprites[ally->spriteId];
        PlaceSprite(sprite, PX(ally->x), PX(ally->y) - 8 - (sRun.area == AREA_SPACE || DoesSpeciesHover(sRun.allies[i]) ? GetHoverHeight(i + 12) : 0));
        SetActorDepth(sprite);
        UpdateInfinityActor(sprite, ally->walkDir, GetWalkStep(i * 3, d->isWalking));
    }

    sprite = &gSprites[d->portalSpriteId];
    PlaceSprite(sprite, d->portalX, d->portalY);
    sprite->oam.tileNum = GetSpriteTileStartByTag(TAG_PORTAL) + (d->portalOpen ? 16 + (d->frame / 12 % 2) * 16 : 0);
    if (sRun.area == AREA_SPACE) // The cave entrance is part of the map there
        sprite->invisible = TRUE;
    if (d->rarePortalSpriteId != MAX_SPRITES)
    {
        sprite = &gSprites[d->rarePortalSpriteId];
        PlaceSprite(sprite, d->rarePortalX, d->rarePortalY);
        sprite->oam.tileNum = GetSpriteTileStartByTag(TAG_PORTAL) + 16 + (d->frame / 8 % 2) * 16;
    }
    for (i = 0; i < MAX_ALLIES; i++)
        UpdateAllyBar(i, PX(d->allies[i].x), PX(d->allies[i].y) - 21);
    UpdateMarker();
    UpdateMap();
}

static void DrawAttackMenu(void)
{
    u32 i, y;
    u16 move;
    const u8 *color;

    CopyToWindowPixelBuffer(WIN_MENU, sHudMenuGfx, sizeof(sHudMenuGfx), 0);
    if (sRun.attackB != ATTACK_NONE) // B keeps the attack it has
    {
        Print(WIN_MENU, 8, 2, sTextYellow, sText_ChooseAttack);
        Print(WIN_MENU, 26 * 8 - 8 - GetStringWidth(FONT_SMALL_NARROW, sText_ChooseBack, 0), 2, sTextGray, sText_ChooseBack);
    }
    else
    {
        Print(WIN_MENU, GetStringCenterAlignXOffset(FONT_SMALL_NARROW, sText_ChooseAttack, 26 * 8), 2, sTextYellow, sText_ChooseAttack);
    }
    for (i = 0; i < sDungeon->choiceCount; i++)
    {
        move = sDungeon->choices[i];
        color = i == sDungeon->menuPos ? sTextWhite : sTextGray;
        y = 15 + i * 12;
        if (i == sDungeon->menuPos)
            Print(WIN_MENU, 6, y, sTextYellow, sText_Cursor);
        Print(WIN_MENU, 16, y, color, gInfinityAttacks[move].name);
        Print(WIN_MENU, 104, y, color, GetKitOfType(gInfinityAttacks[move].type)->name);
        if (GetAttackPattern(move) != PATTERN_HEAL)
        {
            ConvertIntToDecimalStringN(gStringVar4, gInfinityAttacks[move].power, STR_CONV_MODE_RIGHT_ALIGN, 3);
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
    const struct InfinityAttack *info = &gInfinityAttacks[move];
    u32 i;

    if (count == MAX_ATTACK_POOL || move == sRun.moves.automatic || move == GetMoveA() || move == sRun.attackB)
        return count;
    if (GetAttackPattern(move) == PATTERN_HEAL)
    {
        if (GetLevel() < 20)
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

// Collects the attacks that suit the level: what the Pokémon has learned by now, and what
// it can be taught up to a power that rises with the level. If that is not enough for a choice,
// relax allows weaker attacks first, then those of later evolutions, then everything.
static u32 AddMonAttacks(u16 *pool, u32 count, u16 species, u16 last, u32 relax)
{
    u32 i;
    u32 minPower = relax >= 1 ? 2 : min(40 + GetLevel() / 2, 70);
    u32 maxPower = relax >= 3 ? 255 : 50 + GetLevel() * 3 / 2;
    const struct InfinityMon *info;

    for (;;)
    {
        info = &gInfinityMons[species];
        for (i = 0; info->levelUp[i].attack != ATTACK_NONE; i++)
        {
            if (relax >= 3 || info->levelUp[i].level <= GetLevel())
                count = AddToAttackPool(pool, count, info->levelUp[i].attack, minPower, 255);
        }
        for (i = 0; info->teachable[i] != ATTACK_NONE; i++)
            count = AddToAttackPool(pool, count, info->teachable[i], minPower, maxPower);
        if ((species == last && relax < 2) || GetNextForm(species, sRun.evolutionSeed, &species) == 0)
            return count;
    }
}

// The starter, or the Pokémon itself if it was the partner of a fusion that was split
static u16 GetLineStart(void)
{
    u16 species = sRun.starter;
    u32 i;

    for (i = 0; i < 4 && species != sRun.species; i++)
    {
        if (GetNextForm(species, sRun.evolutionSeed, &species) == 0)
            break;
    }
    return species == sRun.species ? sRun.starter : sRun.species;
}

// A fusion can also use what its partner knows.
static u32 FillAttackPool(u16 *pool, u32 relax)
{
    u32 count = 0;

    if (sRunExtra.fusion != MON_NONE)
        count = AddMonAttacks(pool, count, sRunExtra.fusion, sRunExtra.fusion, relax);
    return AddMonAttacks(pool, count, GetLineStart(), sRun.species, relax);
}

// After a fusion or its end: the automatic attack and attack A come from the attacks of the main part, of
// the first type of the fusion. Attack B can be chosen again, with one of the type of the partner.
static void ReassignAttacks(void)
{
    struct StarterMoves moves;
    u16 main = sRun.species;
    u16 other = sRunExtra.fusion;
    u8 type = sKits[sRun.kit].type;

    if (sRunExtra.fusion != MON_NONE)
    {
        type = sPlayerTypes[0];
        if (sRunExtra.fusionMain)
        {
            main = sRunExtra.fusion;
            other = sRun.species;
        }
    }
    if (FindStarterMoves(main, type, sRun.evolutionSeed, &moves)
     || (other != MON_NONE && FindStarterMoves(other, type, sRun.evolutionSeed, &moves)))
        sRun.moves = moves;
    if (GetLevel() >= SPECIAL_B_LEVEL)
        sRun.canChooseAttack = TRUE;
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
    if (sRun.attackB != ATTACK_NONE)
        sDungeon->choices[offered++] = sRun.attackB;
    // One attack of the Pokémon's own type, if there is any. For a fusion, it is that of the partner
    if (sRunExtra.fusion != MON_NONE)
        type = sPlayerTypes[1];
    if (sRunExtra.tera)
        type = gInfinityPlayerMon.types[0];
    pick = count != 0 ? Random() % count : 0;
    for (i = 0; i < count && gInfinityAttacks[pool[pick]].type != type; i++)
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
    PlayInfinitySE(SE_SUCCESS);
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
        PlayInfinitySE(SE_SELECT);
        DrawAttackMenu();
    }
    else if (JOY_NEW(B_BUTTON) && sRun.attackB != ATTACK_NONE)
    {
        ClearWindowTilemap(WIN_MENU);
        CopyBgTilemapBufferToVram(0);
        d->phase = PHASE_PLAY;
        PlayInfinitySE(SE_SELECT);
        d->redrawBottom = TRUE;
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
            PlayInfinitySE(SE_EXP_MAX);
            ShowBanner(sText_NewAttack, gInfinityAttacks[sRun.attackB].name, 90);
        }
        else
        {
            PlayInfinitySE(SE_SELECT);
        }
        d->redrawBottom = TRUE;
    }
}

static bool32 CanFuse(void)
{
    return !sRun.normalMode && sRunExtra.splicers != 0;
}

static void PrintHelperTitle(const u8 *text)
{
    Print(WIN_HELPERS, GetStringCenterAlignXOffset(FONT_SMALL_NARROW, text, 26 * 8), 2, sTextYellow, text);
}

// Shows what the Pokémon would become together with the selected one.
static void DrawFusionPreview(void)
{
    struct InfinityMon fusion;
    u16 partner = sDungeon->npcs[sDungeon->menuPos].species;
    u8 *str;

    FusePlayerMon(&fusion, partner, sDungeon->fusionSwap);
    CopyToWindowPixelBuffer(WIN_HELPERS, sHudMenuGfx, sizeof(sHudMenuGfx), 0);
    PrintHelperTitle(sText_FusionTitle);
    str = StringCopy(gStringVar4, gInfinityMons[sDungeon->fusionSwap ? partner : sRun.species].name);
    str = StringCopy(str, sText_FusionPlus);
    StringCopy(str, gInfinityMons[sDungeon->fusionSwap ? sRun.species : partner].name);
    Print(WIN_HELPERS, 8, 17, sTextWhite, gStringVar4);
    str = StringCopy(gStringVar4, fusion.name);
    str = StringCopy(str, sText_Comma);
    str = StringCopy(str, GetKitOfType(fusion.types[0])->name);
    if (fusion.types[1] != fusion.types[0])
    {
        str = StringCopy(str, sText_Slash);
        StringCopy(str, GetKitOfType(fusion.types[1])->name);
    }
    Print(WIN_HELPERS, 8, 31, sTextGreen, gStringVar4);
    str = StringCopy(gStringVar4, sText_FusionStats);
    str = ConvertIntToDecimalStringN(str, SumBaseStats(&gInfinityPlayerMon), STR_CONV_MODE_LEFT_ALIGN, 4);
    str = StringCopy(str, sText_FusionTo);
    ConvertIntToDecimalStringN(str, SumBaseStats(&fusion), STR_CONV_MODE_LEFT_ALIGN, 4);
    Print(WIN_HELPERS, 8, 45, sTextWhite, gStringVar4);
    FillWindowPixelRect(WIN_HELPERS, PIXEL_FILL(COL_GLOW), 8, 64, 192, 1);
    Print(WIN_HELPERS, 8, 65, sTextWhite, sText_FusionHelp);
    CopyWindowToVram(WIN_HELPERS, COPYWIN_GFX);
}

static void DrawHelperMenu(void);

// Which part stays the Pokémon of the player when the fusion is split
static void DrawSplitPreview(void)
{
    u16 kept = sDungeon->fusionSwap ? sRunExtra.fusion : sRun.species;
    u16 other = sDungeon->fusionSwap ? sRun.species : sRunExtra.fusion;
    const struct InfinityMon *mon = &gInfinityMons[kept];
    u8 *str;

    CopyToWindowPixelBuffer(WIN_HELPERS, sHudMenuGfx, sizeof(sHudMenuGfx), 0);
    PrintHelperTitle(sText_SplitTitle);
    str = StringCopy(StringCopy(gStringVar4, sText_SplitKeep), mon->name);
    Print(WIN_HELPERS, 8, 17, sTextWhite, gStringVar4);
    str = StringCopy(gStringVar4, GetKitOfType(mon->types[0])->name);
    if (mon->types[1] != mon->types[0])
    {
        str = StringCopy(str, sText_Slash);
        StringCopy(str, GetKitOfType(mon->types[1])->name);
    }
    Print(WIN_HELPERS, 8, 31, sTextGreen, gStringVar4);
    StringCopy(StringCopy(gStringVar4, gInfinityMons[other].name), sText_SplitWaits);
    Print(WIN_HELPERS, 8, 45, sTextWhite, gStringVar4);
    FillWindowPixelRect(WIN_HELPERS, PIXEL_FILL(COL_GLOW), 8, 64, 192, 1);
    Print(WIN_HELPERS, 8, 65, sTextWhite, sText_SplitHelp);
    CopyWindowToVram(WIN_HELPERS, COPYWIN_GFX);
}

// Ends the fusion. The part that is kept becomes the Pokémon of the player, with the type and the attacks
// of that part. The other one lines up in the rest area and can come along as a helper.
static void SplitFusion(void)
{
    struct Dungeon *d = sDungeon;
    u16 kept = d->fusionSwap ? sRunExtra.fusion : sRun.species;
    u16 other = d->fusionSwap ? sRun.species : sRunExtra.fusion;
    u32 i;

    if (kept != sRun.species)
    {
        sRun.species = kept;
        sRun.kit = GetKitOfType(gInfinityMons[kept].types[0]) - sKits;
        sRun.shiny = FALSE; // The shiny one is the other part now
        AddToDex(DEX_OWNED, kept);
    }
    sRunExtra.fusion = MON_NONE;
    sRunExtra.fusionMain = FALSE;
    if (sRunExtra.mega && GetMegaForm(kept, sRun.evolutionSeed) == MON_NONE) // The mega part has gone
    {
        sRunExtra.mega = FALSE;
        sRunExtra.megaStone = FALSE;
        SetMegaFloors(0, 0);
    }
    SpawnNpc(d->choiceCount, NPC_RESCUED, other, 0);
    d->choiceCount++;
    for (i = 0; i < d->choiceCount; i++)
    {
        d->npcs[i].x = Q_8(MAP_SIZE * 8 - (d->choiceCount - 1) * 13 + i * 26);
        d->npcs[i].y = Q_8(15 * 16 + 14);
    }
    RenewPlayerSprite();
    ReassignAttacks();
    UpdateMaxHp();
    sRun.hp = d->maxHp;
    d->redrawTop = TRUE;
    d->redrawBottom = TRUE;
    PlayInfinityCry(kept);
    PlayInfinitySE(SE_EXP_MAX);
    BeginNormalPaletteFade(PALETTES_ALL, 1, 16, 0, RGB_WHITE);
    d->menuPos = d->choiceCount - 1;
    d->menuDelay = 40;
    DrawHelperMenu();
}

// The last choice is to go alone.
static void DrawHelperMenu(void)
{
    u32 i, x, y;
    const u8 *name;
    const struct InfinityMon *mon;
    u8 *str;

    CopyToWindowPixelBuffer(WIN_HELPERS, sHudMenuGfx, sizeof(sHudMenuGfx), 0);
    if (CanFuse())
    {
        ConvertIntToDecimalStringN(StringCopy(gStringVar4, sRunExtra.fusion != MON_NONE ? sText_FusionHintSplit : sText_FusionHint),
                                   sRunExtra.splicers, STR_CONV_MODE_LEFT_ALIGN, 1);
        PrintHelperTitle(gStringVar4);
    }
    else if (sRunExtra.fusion != MON_NONE)
    {
        PrintHelperTitle(sText_ChooseHelperSplit);
    }
    else
    {
        PrintHelperTitle(sText_ChooseHelper);
    }
    for (i = 0; i <= sDungeon->choiceCount; i++)
    {
        x = 8 + i % HELPER_COLUMNS * 96;
        y = 15 + i / HELPER_COLUMNS * 12;
        name = i < sDungeon->choiceCount ? gInfinityMons[sDungeon->npcs[i].species].name : sText_Nobody;
        if (i == sDungeon->menuPos)
            Print(WIN_HELPERS, x, y, sTextYellow, sText_Cursor);
        Print(WIN_HELPERS, x + 10, y, i == sDungeon->menuPos ? sTextWhite : sTextGray, name);
    }
    FillWindowPixelRect(WIN_HELPERS, PIXEL_FILL(COL_GLOW), 8, 64, 192, 1);
    if (sDungeon->menuPos < sDungeon->choiceCount)
    {
        mon = &gInfinityMons[sDungeon->npcs[sDungeon->menuPos].species];
        str = StringCopy(gStringVar4, GetKitOfType(mon->types[0])->name);
        StringCopy(str, sText_Comma);
        Print(WIN_HELPERS, 8, 65, sTextWhite, gStringVar4);
        Print(WIN_HELPERS, 8 + GetStringWidth(FONT_SMALL_NARROW, gStringVar4, 0), 65, sTextGreen,
              sRoles[sTypeRoles[mon->types[0]]].description);
    }
    else
    {
        Print(WIN_HELPERS, 8, 65, sTextWhite, sText_NobodyHelp);
    }
    CopyWindowToVram(WIN_HELPERS, COPYWIN_GFX);
}

// Everybody who walked with the player or was rescued lines up, and one of them comes along.
static void OpenHelperMenu(void)
{
    HideBanner();
    sDungeon->menuPos = 0;
    sDungeon->menuDelay = 25;
    sDungeon->phase = PHASE_HELPER;
    DrawHelperMenu();
    PutWindowTilemap(WIN_HELPERS);
    CopyBgTilemapBufferToVram(0);
    PlayInfinitySE(SE_SUCCESS);
}

static void CloseHelperMenu(void)
{
    ClearWindowTilemap(WIN_HELPERS);
    CopyBgTilemapBufferToVram(0);
    sDungeon->chooseHelper = FALSE;
    sDungeon->phase = PHASE_PLAY;
}

// The others move up. Returns whether somebody is left.
static bool32 RemoveHelperChoice(u32 pos)
{
    struct Dungeon *d = sDungeon;

    for (d->choiceCount--; pos < d->choiceCount; pos++)
        d->npcs[pos] = d->npcs[pos + 1];
    d->npcs[pos].kind = NPC_NONE;
    d->menuPos = 0;
    return d->choiceCount != 0;
}

// A later fusion replaces the partner of the one before, who then waits at its place in the rest area.
static void FuseWithChoice(void)
{
    struct Dungeon *d = sDungeon;
    struct Npc *npc = &d->npcs[d->menuPos];
    u16 old = sRunExtra.fusion;

    sRunExtra.fusion = npc->species;
    sRunExtra.fusionMain = d->fusionSwap;
    sRunExtra.splicers--;
    if (old != MON_NONE)
    {
        FreeAndDestroyMonIconSprite(&gSprites[npc->spriteId]);
        npc->species = old;
        npc->spriteId = CreateInfinityActor(old, FALSE);
    }
    else
    {
        RemoveNpc(npc);
    }
    RenewPlayerSprite();
    ReassignAttacks(); // Now with the attacks of the partner
    UpdateMaxHp();
    sRun.hp = d->maxHp;
    d->redrawTop = TRUE;
    UnlockAchievement(ACHIEVEMENT_FUSION);
    PlayInfinityCry(sRun.species);
    PlayInfinitySE(SE_EXP_MAX);
    BeginNormalPaletteFade(PALETTES_ALL, 1, 16, 0, RGB_WHITE);
    if (old != MON_NONE || RemoveHelperChoice(d->menuPos))
    {
        d->menuDelay = 40;
        DrawHelperMenu();
    }
    else
    {
        CloseHelperMenu();
        ShowBanner(gInfinityPlayerMon.name, sText_Fused, 150);
    }
}

static void UpdateHelperMenu(void)
{
    struct Dungeon *d = sDungeon;
    struct Npc *npc;
    u16 species;
    s32 pos = d->menuPos;

    if (d->menuDelay != 0)
    {
        d->menuDelay--;
        return;
    }

    if (d->confirmFusion)
    {
        if (JOY_NEW(A_BUTTON))
        {
            d->confirmFusion = FALSE;
            FuseWithChoice();
        }
        else if (JOY_NEW(DPAD_LEFT | DPAD_RIGHT)) // Which one is the main part
        {
            d->fusionSwap ^= TRUE;
            PlayInfinitySE(SE_SELECT);
            DrawFusionPreview();
        }
        else if (JOY_NEW(B_BUTTON | SELECT_BUTTON))
        {
            d->confirmFusion = FALSE;
            PlayInfinitySE(SE_SELECT);
            DrawHelperMenu();
        }
        return;
    }
    if (d->confirmSplit)
    {
        if (JOY_NEW(A_BUTTON))
        {
            d->confirmSplit = FALSE;
            SplitFusion();
        }
        else if (JOY_NEW(DPAD_LEFT | DPAD_RIGHT))
        {
            d->fusionSwap ^= TRUE;
            PlayInfinitySE(SE_SELECT);
            DrawSplitPreview();
        }
        else if (JOY_NEW(B_BUTTON | R_BUTTON))
        {
            d->confirmSplit = FALSE;
            PlayInfinitySE(SE_SELECT);
            DrawHelperMenu();
        }
        return;
    }
    if (JOY_NEW(R_BUTTON) && sRunExtra.fusion != MON_NONE)
    {
        if (d->choiceCount >= SHOP_NPC) // No room in the line
        {
            PlayInfinitySE(SE_FAILURE);
            return;
        }
        d->confirmSplit = TRUE;
        d->fusionSwap = sRunExtra.fusionMain; // The main part is kept, unless the player changes it
        PlayInfinitySE(SE_SELECT);
        DrawSplitPreview();
        return;
    }
    if (JOY_NEW(SELECT_BUTTON) && CanFuse() && pos < d->choiceCount)
    {
        d->confirmFusion = TRUE;
        d->fusionSwap = FALSE;
        PlayInfinitySE(SE_SELECT);
        DrawFusionPreview();
        return;
    }

    if (JOY_NEW(DPAD_LEFT))
        pos--;
    else if (JOY_NEW(DPAD_RIGHT))
        pos++;
    else if (JOY_NEW(DPAD_UP))
        pos -= HELPER_COLUMNS;
    else if (JOY_NEW(DPAD_DOWN))
        pos += HELPER_COLUMNS;

    if (pos != d->menuPos && pos >= 0 && pos <= d->choiceCount)
    {
        d->menuPos = pos;
        PlayInfinitySE(SE_SELECT);
        DrawHelperMenu();
    }
    else if (JOY_NEW(A_BUTTON) && pos == d->choiceCount)
    {
        PlayInfinitySE(SE_SELECT);
        CloseHelperMenu();
        if (sRun.allyCount == 0)
            ShowBanner(sText_AloneAhead, sText_AloneHelp, 120);
    }
    else if (JOY_NEW(A_BUTTON))
    {
        npc = &d->npcs[pos];
        species = npc->species;
        RemoveNpc(npc);
        AddAlly(species, npc->x, npc->y);
        PlayInfinityCry(species);
        if (sRun.allyCount < GetHelperCount() && d->choiceCount > 1) // There is room for another one
        {
            RemoveHelperChoice(pos);
            DrawHelperMenu();
            return;
        }
        CloseHelperMenu();
        ShowBanner(gInfinityMons[species].name, sText_Joined, 120);
    }
}

static const union AffineAnimCmd sAffineAnim_Pause[] =
{
    AFFINEANIMCMD_FRAME(0x200, 0x200, 0, 0),
    AFFINEANIMCMD_END,
};
static const union AffineAnimCmd *const sAffineAnims_Pause[] = {sAffineAnim_Pause};

// Labels of the boosts from chests, from CHEST_ATTACK_BOOST on
static const u8 *const sPauseBoostNames[CHEST_ITEM_COUNT - CHEST_ATTACK_BOOST] =
{
    sText_PauseBoostAttack,
    sText_PauseBoostDefense,
    sText_PauseBoostSpeed,
    sText_PauseBoostHp,
    sText_PauseBoostRevive,
};

// With the boosts from chests and the upgrades
static u32 GetShownStat(u32 base, u32 boost, u32 upgrade)
{
    return CalcStat(base, GetLevel()) * (10 + boost) / 10 * (20 + upgrade) / 20;
}

static void PrintPauseRight(u32 right, u32 y, const u8 *color, const u8 *text)
{
    Print(WIN_PAUSE, right - GetStringWidth(FONT_SMALL_NARROW, text, 0), y, color, text);
}

static void PrintPauseStat(u32 x, u32 y, const u8 *name, u32 value)
{
    Print(WIN_PAUSE, x, y, sTextGray, name);
    ConvertIntToDecimalStringN(gStringVar1, value, STR_CONV_MODE_LEFT_ALIGN, 5);
    PrintPauseRight(x + 60, y, sTextWhite, gStringVar1);
}

static void PrintPauseMove(u32 y, const u8 *label, u16 move)
{
    Print(WIN_PAUSE, 76, y, sTextGray, label);
    if (move == ATTACK_NONE)
    {
        Print(WIN_PAUSE, 86, y, sTextGray, sText_FromLevelShort);
        return;
    }
    PrintShort(WIN_PAUSE, 86, y, 76, sTextWhite, gInfinityAttacks[move].name);
    PrintPauseRight(202, y, sTextGray, GetKitOfType(gInfinityAttacks[move].type)->name);
}

// The Pokémon with its values, what it has found, and what it is still missing
static void DrawPauseMenu(void)
{
    const struct InfinityMon *mon = &gInfinityPlayerMon;
    u32 weak = 100 - sDungeon->trapWeak;
    u32 i, x, hp, maxHp, enemyWidth, luckWidth, typeWidth, boostsEnd;
    u32 abilityWidth = GetStringWidth(FONT_SMALL_NARROW, GetPinchAbilityName(), 0);
    bool32 abilityShown = FALSE;
    u8 *str;

    CopyToWindowPixelBuffer(WIN_PAUSE, sHudPauseGfx, sizeof(sHudPauseGfx), 0);
    PrintShort(WIN_PAUSE, 6, 1, 64, sTextYellow, mon->name);
    ConvertIntToDecimalStringN(StringCopy(gStringVar4, sText_Lv), GetLevel(), STR_CONV_MODE_LEFT_ALIGN, 4);
    Print(WIN_PAUSE, 74, 1, sTextYellow, gStringVar4);
    str = StringCopy(gStringVar4, GetKitOfType(mon->types[0])->name);
    if (mon->types[1] != mon->types[0])
        StringCopy(StringCopy(str, sText_Slash), GetKitOfType(mon->types[1])->name);
    PrintPauseRight(202, 1, sRunExtra.tera ? sTextGreen : sTextWhite, gStringVar4);
    // The ability of the player, green while it works: between the level and the types if there is room
    typeWidth = GetStringWidth(FONT_SMALL_NARROW, gStringVar4, 0);
    ConvertIntToDecimalStringN(StringCopy(gStringVar1, sText_Lv), GetLevel(), STR_CONV_MODE_LEFT_ALIGN, 4);
    if (74 + GetStringWidth(FONT_SMALL_NARROW, gStringVar1, 0) + 6 + abilityWidth + 6 + typeWidth <= 202)
    {
        PrintPauseRight(202 - typeWidth - 6, 1, IsInPinch() ? sTextGreen : sTextGray, GetPinchAbilityName());
        abilityShown = TRUE;
    }

    // The picture is a sprite in front of this
    FillWindowPixelRect(WIN_PAUSE, PIXEL_FILL(COL_GLOW), 5, 13, 66, 66);
    FillWindowPixelRect(WIN_PAUSE, PIXEL_FILL(COL_SLOT), 6, 14, 64, 64);

    hp = sRun.hp;
    maxHp = sDungeon->maxHp;
    Print(WIN_PAUSE, 76, 13, sTextGray, sText_PauseHp);
    DrawFramedBar(WIN_PAUSE, 90, 17, 48, 5, hp, maxHp, hp * 2 > maxHp ? COL_GREEN : hp * 5 > maxHp ? COL_YELLOW : COL_RED);
    str = ConvertIntToDecimalStringN(gStringVar4, hp, STR_CONV_MODE_LEFT_ALIGN, 5);
    str = StringCopy(str, sText_Slash);
    ConvertIntToDecimalStringN(str, maxHp, STR_CONV_MODE_LEFT_ALIGN, 5);
    PrintPauseRight(202, 13, sTextWhite, gStringVar4);
    PrintPauseStat(76, 25, sText_PauseAttack,
                   GetShownStat(mon->baseAttack, sRun.boosts[CHEST_ATTACK_BOOST], sSave.upgrades[UPGRADE_ATTACK]) * weak / 100);
    PrintPauseStat(142, 25, sText_PauseDefense,
                   GetShownStat(mon->baseDefense, sRun.boosts[CHEST_DEFENSE_BOOST], sSave.upgrades[UPGRADE_DEFENSE]));
    PrintPauseStat(76, 37, sText_PauseSpAttack,
                   GetShownStat(mon->baseSpAttack, sRun.boosts[CHEST_ATTACK_BOOST], sSave.upgrades[UPGRADE_ATTACK]) * weak / 100);
    PrintPauseStat(142, 37, sText_PauseSpDefense,
                   GetShownStat(mon->baseSpDefense, sRun.boosts[CHEST_DEFENSE_BOOST], sSave.upgrades[UPGRADE_DEFENSE]));
    PrintPauseStat(76, 49, sText_PauseSpeed, CalcStat(mon->baseSpeed, GetLevel())
                   * (20 + min(sRun.boosts[CHEST_SPEED_BOOST], MAX_SPEED_BOOSTS)) / 20 * (100 - sDungeon->trapSlow) / 100);
    Print(WIN_PAUSE, 142, 49, sTextGray, sText_PauseExp);
    if (GetLevel() >= GetMaxLevel())
    {
        StringCopy(gStringVar4, sText_PauseMax);
    }
    else
    {
        str = ConvertIntToDecimalStringN(gStringVar4, sRun.exp, STR_CONV_MODE_LEFT_ALIGN, 5);
        str = StringCopy(str, sText_Slash);
        ConvertIntToDecimalStringN(str, ExpToNextLevel(), STR_CONV_MODE_LEFT_ALIGN, 5);
    }
    PrintPauseRight(202, 49, sTextWhite, gStringVar4);
    PrintPauseMove(61, sText_PauseA, GetMoveA());
    PrintPauseMove(73, sText_PauseB, sRun.attackB);

    // Boosts from chests, and how much stronger the enemies are because of them
    str = gStringVar4;
    for (i = CHEST_ATTACK_BOOST; i < CHEST_ITEM_COUNT; i++)
    {
        str = StringCopy(str, sPauseBoostNames[i - CHEST_ATTACK_BOOST]);
        str = ConvertIntToDecimalStringN(str, sRun.boosts[i], STR_CONV_MODE_LEFT_ALIGN, 2);
    }
    Print(WIN_PAUSE, 6, 82, sTextWhite, gStringVar4);
    x = 6 + GetStringWidth(FONT_SMALL_NARROW, gStringVar4, 0);
    boostsEnd = x;
    str = ConvertIntToDecimalStringN(StringCopy(gStringVar1, sText_PauseEnemies), GetEnemyMegaPercent() - 100,
                                     STR_CONV_MODE_LEFT_ALIGN, 3);
    StringCopy(str, sText_Percent);
    enemyWidth = GetStringWidth(FONT_SMALL_NARROW, gStringVar1, 0);
    if (x + 6 + enemyWidth <= 202)
    {
        PrintPauseRight(202, 82, GetEnemyMegaPercent() != 100 ? sTextYellow : sTextGray, gStringVar1);
        enemyWidth = 0;
    }

    str = (u8 *)(GetMegaTarget() != MON_NONE ? GetTransformationText(FALSE) : sText_PauseNoMega);
    Print(WIN_PAUSE, 6, 94, sRunExtra.mega ? sTextGreen : sTextWhite, str);
    x = 6 + GetStringWidth(FONT_SMALL_NARROW, str, 0);
    str = ConvertIntToDecimalStringN(StringCopy(gStringVar4, sText_PauseLuck), GetLuck(), STR_CONV_MODE_LEFT_ALIGN, 1);
    if (!sRun.normalMode)
        ConvertIntToDecimalStringN(StringCopy(str, sText_PauseDna), sRunExtra.splicers, STR_CONV_MODE_LEFT_ALIGN, 1);
    PrintPauseRight(202, 94, sTextWhite, gStringVar4);
    // No room next to the boosts: next to the mega evolution then, if that is short enough
    luckWidth = GetStringWidth(FONT_SMALL_NARROW, gStringVar4, 0);
    if (enemyWidth != 0 && x + 8 + enemyWidth + 8 + luckWidth <= 202)
        PrintPauseRight(202 - luckWidth - 8, 94, GetEnemyMegaPercent() != 100 ? sTextYellow : sTextGray, gStringVar1);

    Print(WIN_PAUSE, 6, 106, sRunExtra.tera ? sTextGreen : sTextWhite, GetTransformationText(TRUE));
    if (CountTeraShards() >= 2)
    {
        x = 12 + GetStringWidth(FONT_SMALL_NARROW, gStringVar4, 0);
        str = StringCopy(gStringVar1, sText_ArrowLeft);
        str = StringCopy(str, sText_ArrowRight);
        *str++ = CHAR_SPACE;
        str = ConvertIntToDecimalStringN(str, CountTeraShards(), STR_CONV_MODE_LEFT_ALIGN, 2);
        StringCopy(str, sText_PauseShards);
        Print(WIN_PAUSE, x, 106, sTextYellow, gStringVar1);
        x += GetStringWidth(FONT_SMALL_NARROW, gStringVar1, 0);
    }
    else
    {
        x = 6 + GetStringWidth(FONT_SMALL_NARROW, GetTransformationText(TRUE), 0);
    }
    // Else next to the tera, or next to the boosts
    if (!abilityShown && x + 8 + abilityWidth <= 202)
    {
        PrintPauseRight(202, 106, IsInPinch() ? sTextGreen : sTextGray, GetPinchAbilityName());
        abilityShown = TRUE;
    }
    if (!abilityShown && boostsEnd + 8 + abilityWidth <= 202 && enemyWidth == 0)
        PrintPauseRight(202, 82, IsInPinch() ? sTextGreen : sTextGray, GetPinchAbilityName());
    CopyWindowToVram(WIN_PAUSE, COPYWIN_GFX);
}

static void DrawPauseHelp(void)
{
    const u8 *help;

    CopyToWindowPixelBuffer(WIN_BOTTOM, sHudBottomGfx, sizeof(sHudBottomGfx), 0);
    if (sRunExtra.tera || sRunExtra.teraOff)
        help = CountTeraShards() >= 2 ? sText_PauseHelpTeraR : sText_PauseHelpR;
    else
        help = CountTeraShards() >= 2 ? sText_PauseHelpTera : sText_PauseHelp;
    Print(WIN_BOTTOM, 4, 0, sTextWhite, help);
    StringCopyStardust(sText_StardustShort);
    if (4 + GetStringWidth(FONT_SMALL_NARROW, help, 0) + 8 + GetStringWidth(FONT_SMALL_NARROW, gStringVar4, 0) <= 236) // Else no room
        Print(WIN_BOTTOM, 236 - GetStringWidth(FONT_SMALL_NARROW, gStringVar4, 0), 0, sTextYellow, gStringVar4);
    CopyWindowToVram(WIN_BOTTOM, COPYWIN_GFX);
}

// The large picture with the colors of the player
static bool32 CreatePauseFront(void)
{
    struct InfinityMon part;
    u16 colors[16];
    u8 *buffer = Alloc(MON_FRONT_SIZE);

    if (buffer == NULL)
        return FALSE;
    MakeInfinityFront(buffer, colors, GetPlayerBody(), IsPlayerBodyMega(), GetPlayerColorSource(&part), GetPlayerTier());
    if (sRunExtra.tera)
        MakeInfinityTeraColors(colors, colors, sTeraColors[sRunExtra.teraType - 1]);
    return CreateDungeonFront(buffer, colors, 16 + 38, 24 + 46);
}

// In front of the window. If there is no room for the large picture, the one from the floor in twice its size
static void CreatePausePicture(void)
{
    struct Dungeon *d = sDungeon;
    struct Sprite *sprite;

    d->pauseFront = CreatePauseFront();
    if (d->pauseFront)
        return;
    if (d->walkPics != NULL)
        d->pauseSpriteId = CreateSprite(d->walkFlags & WALK_BIG ? &sWalkTemplateBig : &sWalkTemplate, 16 + 38, 24 + 46, 0);
    else
        d->pauseSpriteId = CreateInfinityMonIcon(MON_PLAYER, SpriteCallbackDummy, 16 + 38, 24 + 46, 0);
    if (d->pauseSpriteId == MAX_SPRITES)
        return;
    sprite = &gSprites[d->pauseSpriteId];
    if (d->walkPics != NULL)
        RequestSpriteCopy(d->walkPics, (u8 *)OBJ_VRAM0 + sprite->oam.tileNum * TILE_SIZE_4BPP, WALK_FRAME_SIZE(d->walkFlags));
    sprite->oam.priority = 0;
    sprite->oam.paletteNum = gSprites[d->playerSpriteId].oam.paletteNum;
    if (d->walkPics != NULL && d->walkFlags & WALK_BIG) // Fills the frame as it is
        return;
    sprite->oam.affineMode = ST_OAM_AFFINE_DOUBLE;
    sprite->affineAnims = sAffineAnims_Pause;
    CalcCenterToCornerVec(sprite, sprite->oam.shape, sprite->oam.size, ST_OAM_AFFINE_DOUBLE);
    InitSpriteAffineAnim(sprite);
}

// The window takes the tiles of the banner, the goal and the menus.
static void OpenPause(void)
{
    HideBanner();
    ClearWindowTilemap(WIN_GOAL);
    DrawPauseMenu();
    PutWindowTilemap(WIN_PAUSE);
    CopyBgTilemapBufferToVram(0);
    DrawPauseHelp();
    CreatePausePicture();
    sDungeon->pauseTeraType = sRunExtra.teraType;
    sDungeon->phase = PHASE_PAUSE;
}

static void ClosePause(void)
{
    DestroyPausePicture();
    // Once terastallized, the shard in use is spent when leaving with another one
    if ((sRunExtra.tera || sRunExtra.teraOff) && sDungeon->pauseTeraType != 0 && sRunExtra.teraType != sDungeon->pauseTeraType)
        sRunExtra2.teraShards &= ~(1 << (sDungeon->pauseTeraType - 1));
    ClearWindowTilemap(WIN_PAUSE);
    DrawGoalWindow();
    CopyBgTilemapBufferToVram(0);
    sDungeon->redrawBottom = TRUE;
    sDungeon->phase = PHASE_PLAY;
}

// Another one of the tera shards that were found. Does not heal like terastallizing does.
// Once terastallized, the shard in use is spent in ClosePause.
static void ChangeTeraType(s32 step)
{
    s32 count = ARRAY_COUNT(sKits);
    s32 old = sRunExtra.teraType - 1;
    s32 type = old;
    s32 i;

    if (CountTeraShards() < 2)
        return;
    for (i = 0; i < count; i++)
    {
        type = (type + step + count) % count;
        if (sRunExtra2.teraShards & (1 << type))
            break;
    }
    sRunExtra.teraType = type + 1;
    PlayInfinitySE(SE_SELECT);
    if (sRunExtra.tera)
    {
        DestroyPausePicture();
        RenewPlayerSprite();
        CreatePausePicture();
        sDungeon->redrawTop = TRUE;
    }
    DrawPauseMenu();
}

// Ends the tera or brings it back, without healing. Only after the first one.
static void ToggleTera(void)
{
    if (!sRunExtra.tera && !sRunExtra.teraOff)
        return;
    sRunExtra.tera ^= TRUE;
    sRunExtra.teraOff = !sRunExtra.tera;
    PlayInfinitySE(sRunExtra.tera ? SE_EXP_MAX : SE_SELECT);
    DestroyPausePicture();
    RenewPlayerSprite();
    CreatePausePicture();
    UpdateMaxHp();
    if (sRun.hp > sDungeon->maxHp)
        sRun.hp = sDungeon->maxHp;
    sDungeon->redrawTop = TRUE;
    DrawPauseMenu();
    DrawPauseHelp();
}

static void UpdatePause(void)
{
    if (sDungeon->pauseSpriteId != MAX_SPRITES && !sDungeon->pauseFront)
        UpdateMonIconFrame(&gSprites[sDungeon->pauseSpriteId]);
    if (JOY_NEW(START_BUTTON))
    {
        PlayInfinitySE(SE_SELECT);
        ClosePause();
    }
    else if (JOY_NEW(SELECT_BUTTON))
    {
        RecordFloor();
        EndRun();
    }
    else if (JOY_NEW(DPAD_LEFT))
    {
        ChangeTeraType(-1);
    }
    else if (JOY_NEW(DPAD_RIGHT))
    {
        ChangeTeraType(1);
    }
    else if (JOY_NEW(R_BUTTON))
    {
        ToggleTera();
    }
}

// Returns whether the player went through it.
static bool32 UpdateRarePortal(void)
{
    struct Dungeon *d = sDungeon;
    u32 distance = DistanceSquared(PX(d->playerX), PX(d->playerY), d->rarePortalX, d->rarePortalY);
    u8 *str;

    if (!d->rarePortalSeen && distance < 90 * 90 && d->bannerTimer == 0)
    {
        d->rarePortalSeen = TRUE;
        str = ConvertIntToDecimalStringN(StringCopy(gStringVar4, sText_RarePortalHelp), d->rarePortalSkip,
                                         STR_CONV_MODE_LEFT_ALIGN, 2);
        StringCopy(str, sText_RarePortalHelpEnd);
        PlayInfinitySE(SE_WARP_IN);
        ShowBanner(sText_RarePortal, gStringVar4, 150);
    }
    if (distance >= 12 * 12)
        return FALSE;
    CollectRemainingExp();
    sRun.floor += d->rarePortalSkip - 1;
    UnlockAchievement(ACHIEVEMENT_RARE_PORTAL);
    PlayInfinitySE(SE_WARP_OUT);
    BeginNormalPaletteFade(PALETTES_ALL, 1, 0, 16, RGB_WHITE);
    d->phase = PHASE_NEXT_FLOOR;
    return TRUE;
}

static void UpdateGameplay(void)
{
    u32 i, cell;

    if (sDungeon->chooseHelper) // Nobody moves until the choice is made
    {
        if (--sDungeon->bannerTimer < 50)
            OpenHelperMenu();
        return;
    }

    cell = (PX(sDungeon->playerY) >> 4) * MAP_SIZE + (PX(sDungeon->playerX) >> 4);
    if (cell != sDungeon->distCell && sDungeon->frame % 8 == 0)
    {
        sDungeon->distCell = cell;
        CalculateDistances(cell % MAP_SIZE, cell / MAP_SIZE);
        sDungeon->explorePending = TRUE;
    }
    else if (sDungeon->explorePending && sDungeon->frame % 8 == 4) // Not in the same frame as the distances
    {
        sDungeon->explorePending = FALSE;
        ExploreMap();
    }

    UpdatePlayer();
    sDungeon->crowd = CountCrowd();
    for (i = 0; i < sDungeon->enemyCount; i++)
    {
        if (sDungeon->enemies[i].active)
            UpdateEnemy(i);
    }
    UpdateProjectiles();
    UpdatePickups();
    UpdateNpcs();
    if (sDungeon->phase == PHASE_SHOP)
        return;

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
    if (sDungeon->rarePortalSkip != 0 && UpdateRarePortal())
        return;
    if (sDungeon->portalOpen
     && DistanceSquared(PX(sDungeon->playerX), PX(sDungeon->playerY), sDungeon->portalX, sDungeon->portalY) < 12 * 12)
    {
        CollectRemainingExp();
        if (sRun.area == AREA_DUNGEON && !sDungeon->wasHurt)
            UnlockAchievement(IsBossFloor() ? ACHIEVEMENT_UNHURT_BOSS : ACHIEVEMENT_UNHURT);
        PlayInfinitySE(SE_WARP_OUT);
        if (!HasCondition(CONDITION_NO_HEALING))
            HealPlayer(4);
        BeginNormalPaletteFade(PALETTES_ALL, 1, 0, 16, RGB_WHITE);
        sDungeon->phase = PHASE_NEXT_FLOOR;
    }
    else if (JOY_NEW(START_BUTTON))
    {
        PlayInfinitySE(SE_SELECT);
        OpenPause();
    }
    else if (JOY_NEW(SELECT_BUTTON) && sRun.area == AREA_DUNGEON)
    {
        PlayInfinitySE(SE_SELECT);
        *GetSettingPointer(OPTION_MAP) ^= MAP_OFF;
    }
    else if (sNewAchievements != 0 && sDungeon->bannerTimer == 0 && !sDungeon->shopPrompt)
    {
        ShowNextAchievement();
    }
    else if (sDungeon->bannerTimer == 0 && !sDungeon->shopPrompt && TellEndedMega())
    {
    }
    else if (sDungeon->bannerTimer == 0 && !sDungeon->shopPrompt && TryTransform())
    {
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
    else if (sBossRush && sRun.area == AREA_DUNGEON && sRun.floor % RUSH_REST_INTERVAL == 0)
    {
        sRun.area = AREA_REST;
    }
    else if (!sBossRush && sRun.area == AREA_DUNGEON && sRun.floor % FLOORS_PER_CAVE == 0)
    {
        sRun.area = AREA_SPACE;
    }
    else if (!sBossRush && sRun.area == AREA_DUNGEON && sRun.floor % FLOORS_PER_BLOCK == 0)
    {
        sRun.area = AREA_REST;
    }
    else
    {
        sRun.area = AREA_DUNGEON;
        sRun.floor++;
        CountMegaFloors();
    }
}

static void PrintVictoryLine(u32 y, const u8 *color, const u8 *text)
{
    Print(WIN_CHALLENGE, GetStringCenterAlignXOffset(FONT_SMALL_NARROW, text, 26 * 8), y, color, text);
}

static void RewardVictory(void)
{
    u32 *bestTime = &sSave.bestTimes[GetDifficulty()];

    sVictoryStardust = 0;
    sNewRecord = UpdateBestTime();
    if (sTimeMode == TIME_MODE_STOPWATCH)
    {
        sNewRecord = *bestTime == 0 || sRunTime < *bestTime;
        if (sNewRecord)
        {
            *bestTime = sRunTime;
            sVictoryStardust = STOPWATCH_STARDUST;
        }
    }
    else if (sBossRush)
    {
        sVictoryStardust = RUSH_STARDUST;
    }
    else if (!IsDailyRun())
    {
        sSave.hasRun = FALSE; // There is nothing left to continue
        sSave.victories = min(sSave.victories + 1, 999);
        sVictoryStardust = VICTORY_STARDUST;
        UnlockAchievement(ACHIEVEMENT_NORMAL_MODE);
        if (GetDifficulty() == DIFFICULTY_HARD)
            UnlockAchievement(ACHIEVEMENT_HARD_VICTORY);
        if (!sRun.hadHelper)
            UnlockAchievement(ACHIEVEMENT_ALONE_VICTORY);
    }
    else
    {
        memset(&sSave.dailyRun, 0, sizeof(sSave.dailyRun));
        if (sSave.dailyDone != sRunExtra.dailyDay) // Only once a day
        {
            sSave.dailyDone = sRunExtra.dailyDay;
            sSave.dailyCount = min(sSave.dailyCount + 1, 9999);
            sVictoryStardust = sDailyStardust[sRunExtra.dailyDifficulty];
            UnlockAchievement(ACHIEVEMENT_DAILY);
            if (sSave.dailyCount >= 7)
                UnlockAchievement(ACHIEVEMENT_DAILY_7);
        }
    }
    sSave.stardust = min(sSave.stardust + sVictoryStardust, MAX_STARDUST);
}

// The end of the normal mode, a daily challenge, the boss rush or a run with the stopwatch
static void CB2_InitVictory(void)
{
    u32 i;
    u32 count = sRun.allyCount + 1;
    u8 spriteId;
    u8 *str;

    RewardVictory();
    SetUpScreen(THEME_CRYSTAL, sChallengeWindows, TRUE);
    sNextScreen = NULL;
    RecordFloor();
    FreeDungeonPalettes();
    for (i = 0; i < count; i++)
    {
        spriteId = CreateInfinityMonIcon(i == 0 ? MON_PLAYER : sRun.allies[i - 1], SpriteCB_MonIcon,
                                         DISPLAY_WIDTH / 2 - (count - 1) * 20 + i * 40, 84, 1);
        gSprites[spriteId].oam.priority = 0; // In front of the window
        if (i == 0 && sRunExtra.fusion != MON_NONE) // The head has colors of its own
            gSprites[spriteId].oam.paletteNum = LoadInfinityFusionPalette(TAG_SHINY, GetPlayerTier());
        else if (i == 0 && sRun.shiny)
            MakeIconShiny(&gSprites[spriteId], MON_PLAYER, GetPlayerTier());
    }

    DrawHeader(IsDailyRun() ? sText_Daily : sBossRush ? sMenu_BossRush
               : sTimeMode == TIME_MODE_STOPWATCH ? sMenu_Stopwatch : sMenu_NormalMode);
    CopyWindowToVram(WIN_TOP, COPYWIN_GFX);
    CopyToWindowPixelBuffer(WIN_CHALLENGE, sHudMenuGfx, sizeof(sHudMenuGfx), 0);
    PrintVictoryLine(4, sTextYellow, sText_Victory);
    StringCopyTime(StringCopy(gStringVar4, sText_YourTime), sRunTime);
    PrintVictoryLine(18, sTextWhite, IsDailyRun() ? sText_DailyVictory1 : sBossRush ? sText_RushVictory1
                                     : sTimeMode == TIME_MODE_STOPWATCH ? sText_StopwatchVictory : sText_VictoryLine1);
    PrintVictoryLine(30, sTextWhite, sTimeMode == TIME_MODE_STOPWATCH ? gStringVar4 : sBossRush ? sText_RushVictory2 : !IsDailyRun() ? sText_VictoryLine2
                                     : RtcGetErrorStatus() & RTC_ERR_FLAG_MASK ? sText_DailyVictory2NoClock : sText_DailyVictory2);
    CopyWindowToVram(WIN_CHALLENGE, COPYWIN_GFX);

    CopyToWindowPixelBuffer(WIN_BOTTOM, sHudInfoGfx, sizeof(sHudInfoGfx), 0);
    str = ConvertIntToDecimalStringN(StringCopy(gStringVar4, sText_VictoryLevel), GetLevel(), STR_CONV_MODE_LEFT_ALIGN, 3);
    str = ConvertIntToDecimalStringN(StringCopy(str, sText_VictoryDefeated), sRun.defeated, STR_CONV_MODE_LEFT_ALIGN, 5);
    if (sTimeMode == TIME_MODE_NONE && sRunTime != UNTIMED)
        StringCopyTime(StringCopy(str, sText_VictoryTime), sRunTime);
    Print(WIN_BOTTOM, 6, 1, sTextWhite, gStringVar4);
    if (sVictoryStardust != 0)
    {
        str = gStringVar4;
        if (sTimeMode == TIME_MODE_STOPWATCH || (sBossRush && sNewRecord))
            str = StringCopy(str, sText_NewRecord);
        str = ConvertIntToDecimalStringN(StringCopy(str, sText_VictoryReward), sVictoryStardust, STR_CONV_MODE_LEFT_ALIGN, 4);
        str = StringCopy(str, sText_DailyStardust);
        if (!IsShortRun() && sSave.victories == 1)
            StringCopy(str, sText_VictoryUnlocked);
    }
    else if (sTimeMode == TIME_MODE_STOPWATCH)
    {
        StringCopyTime(StringCopy(gStringVar4, sText_BestTime), sSave.bestTimes[GetDifficulty()]);
    }
    else
    {
        StringCopy(gStringVar4, sText_DailyNoReward);
    }
    Print(WIN_BOTTOM, 6, 13, sTextYellow, gStringVar4);
    DrawButtonIcon(WIN_BOTTOM, 0, 6, 26);
    Print(WIN_BOTTOM, 21, 26, sTextWhite, sText_MainMenu);
    ConvertIntToDecimalStringN(StringCopy(gStringVar4, sText_VictoryCount),
                               IsDailyRun() ? sSave.dailyCount : sSave.victories, STR_CONV_MODE_LEFT_ALIGN, 4);
    if (sBossRush)
        StringCopyTime(StringCopy(gStringVar4, sText_BestTime), sSave.recordTimes[RECORD_RUSH][GetDifficulty()] & ~RECORD_WON);
    if (sTimeMode == TIME_MODE_NONE)
        Print(WIN_BOTTOM, sBossRush ? 160 : 180, 26, sTextWhite, gStringVar4);
    CopyWindowToVram(WIN_BOTTOM, COPYWIN_GFX);
    PutWindowTilemap(WIN_TOP);
    PutWindowTilemap(WIN_BOTTOM);
    PutWindowTilemap(WIN_CHALLENGE);
    CopyBgTilemapBufferToVram(0);

    PlaySongIfNew(MUS_INFINITY_SPACE);
    PlayInfinitySE(SE_SUCCESS);
    ShowScreen(CB2_Victory);
}

static void CB2_Victory(void)
{
    SetGpuReg(REG_OFFSET_BG2HOFS, gMain.vblankCounter1 >> 2);
    SetGpuReg(REG_OFFSET_BG2VOFS, 66);
    if (!gPaletteFade.active)
    {
        if (sNextScreen != NULL)
        {
            SetMainCallback2(sNextScreen);
            return;
        }
        if (JOY_NEW(A_BUTTON | START_BUTTON))
        {
            PlayInfinitySE(SE_SELECT);
            sMenuRow = IsDailyRun() ? ITEM_CHALLENGE : sBossRush ? ITEM_BOSS_RUSH
                       : sTimeMode == TIME_MODE_STOPWATCH ? ITEM_STOPWATCH : ITEM_NORMAL_MODE;
            LeaveScreenTo(CB2_InitInfinityMenu);
        }
    }
    RunScreen();
}

static void EndRun(void)
{
    BeginNormalPaletteFade(PALETTES_ALL, 1, 0, 16, RGB_BLACK);
    sDungeon->phase = PHASE_QUIT;
}

static void CB2_Dungeon(void)
{
    u8 *str;

    u8 frames = gMain.vblankCounter1 - sDungeon->frameVblank; // More than 1 after a frame that took too long

    sDungeon->frame++;
    sDungeon->frameVblank = gMain.vblankCounter1;
    if (sDungeon->phase == PHASE_PLAY && sRun.area == AREA_DUNGEON)
        UpdateClock(frames);
    switch (sDungeon->phase)
    {
    case PHASE_FADE_IN:
        if (gPaletteFade.active)
            break;
        if (sRun.area == AREA_DUNGEON && IsBossFloor())
            StartBossIntro();
        else
            sDungeon->phase = PHASE_PLAY;
        break;
    case PHASE_BOSS_INTRO:
        UpdateBossIntro();
        break;
    case PHASE_PLAY:
        UpdateGameplay();
        break;
    case PHASE_CHOICE:
        UpdateAttackMenu();
        break;
    case PHASE_HELPER:
        UpdateHelperMenu();
        break;
    case PHASE_SHOP:
        UpdateShop();
        break;
    case PHASE_PAUSE:
        UpdatePause();
        break;
    case PHASE_NEXT_FLOOR:
        if (!gPaletteFade.active)
        {
            if (IsFinalFloor())
            {
                SetMainCallback2(CB2_InitVictory);
                return;
            }
            GoToNextArea();
            SetMainCallback2(CB2_InitFloor);
            return;
        }
        break;
    case PHASE_DYING:
        sDungeon->hurtTimer = sDungeon->timer;
        if (--sDungeon->timer == 0)
        {
            RecordFloor();
            str = StringCopy(gStringVar1, sTimeMode == TIME_MODE_COUNTDOWN && sRunTime == 0 ? sText_TimeUp
                                           : sBossRush ? sText_RushDefeated : sText_Defeated);
            ConvertIntToDecimalStringN(str, sRun.floor, STR_CONV_MODE_LEFT_ALIGN, 4);
            StringCopy(StringCopyStardust(sText_Stardust), sText_PressAToGoOn);
            ShowBanner(gStringVar1, gStringVar4, 0);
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
            if (IsDailyRun())
            {
                SetMainCallback2(CB2_InitChallengeSelect);
            }
            else if (sLastCheckpoint != 0) // This run was saved
            {
                sMenuRow = ITEM_CONTINUE;
                SetMainCallback2(CB2_InitInfinityMenu);
            }
            else
            {
                SetMainCallback2(CB2_InitStarterSelect);
            }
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
    RedrawHud();
    RunScreen();
}
