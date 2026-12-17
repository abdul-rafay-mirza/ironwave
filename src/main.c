/******************************************************************************
 *  IRONWAVE  —  a top-down pixel-art arena wave shooter
 *  Written in C with raylib.  See README.md for controls and build notes.
 ******************************************************************************/
#include "raylib.h"
#include "raymath.h"
#include "font.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <time.h>

#if defined(PLATFORM_WEB)
#include <emscripten/emscripten.h>

/* Mobile touch controls: the HTML shell writes joystick/button/aim-stick state
 * and desktop-web aim settings into window.__iwTouch; these helpers read it. */
EM_JS(float, WebTouchGet, (int idx), {
    var t = window.__iwTouch || {};
    if (idx === 0) return t.active ? 1.0 : 0.0;
    if (idx === 1) return t.moveX || 0.0;
    if (idx === 2) return t.moveY || 0.0;
    if (idx === 3) return t.manual ? 1.0 : 0.0;
    if (idx === 4) return t.aiming ? 1.0 : 0.0;
    if (idx === 5) return t.aimX || 0.0;
    if (idx === 6) return t.aimY || 0.0;
    if (idx === 7) return t.desktopAuto ? 1.0 : 0.0;
    if (idx === 8) return t.aimDirX || 0.0;
    if (idx === 9) return t.aimDirY || 0.0;
    /* 10 = touch overlay layout active (fullscreen adaptive canvas like Android). */
    if (idx === 10) {
        var b = document.body;
        return (b && b.classList.contains('touch-mode')) ? 1.0 : 0.0;
    }
    return 0.0;
});
EM_JS(int, WebTouchConsume, (int idx), {
    var t = window.__iwTouch || {};
    var k = (idx === 1) ? 'dash' : (idx === 2) ? 'pickup' : (idx === 3) ? 'swap' : (idx === 4) ? 'pause' : '';
    if (k && t[k]) { t[k] = 0; return 1; }
    return 0;
});
EM_JS(void, WebSetUiMode, (int state), {
    var b = document.body;
    if (!b) return;
    var names = ['menu', 'playing', 'upgrade', 'paused', 'gameover'];
    var name = (state >= 0 && state < names.length) ? names[state] : 'menu';
    b.classList.toggle('in-menu', state === 0);
    b.classList.toggle('in-game', state === 1);
    b.classList.toggle('in-upgrade', state === 2);
    b.classList.toggle('in-pause', state === 3);
    b.classList.toggle('in-gameover', state === 4);
    b.setAttribute('data-state', name);
});
EM_JS(void, WebRequestFullscreen, (void), {
    if (typeof window.__iwToggleFullscreen === 'function') window.__iwToggleFullscreen();
});
#else
static inline float WebTouchGet(int idx) { (void)idx; return 0.0f; }
static inline int WebTouchConsume(int idx) { (void)idx; return 0; }
#endif

#if defined(PLATFORM_ANDROID)
/* Native Android activity glue (used for the writable internal save directory) and
 * raylib's accessor for the current android_app instance (defined in rcore_android.c). */
#include <android_native_app_glue.h>
extern struct android_app *GetAndroidApp(void);
#endif

/* ------------------------------------------------------------------------- */
/*  Configuration                                                             */
/* ------------------------------------------------------------------------- */
#define VW 640
#define VH 360
#define WORLD_W 1600
#define WORLD_H 1024
#define WALL_T 32
#define PILLAR_R 15.0f
#define PILLAR_COUNT 4

#define MAX_BULLETS 512
#define MAX_ENEMIES 96
#define MAX_RIFTS 64
#define MAX_DROPS 320
#define MAX_PARTICLES 900
#define MAX_TEXTS 128
#define MAX_SPAWN_QUEUE 256
#define MAX_UPGRADE_CHOICES 3
#define MAX_BOSS_HITS 10

#define RGB(r,g,b)      (Color){(unsigned char)(r),(unsigned char)(g),(unsigned char)(b),255}
#define RGBA(r,g,b,a)   (Color){(unsigned char)(r),(unsigned char)(g),(unsigned char)(b),(unsigned char)(a)}
#define C_INK           RGB(20,18,28)
#define C_DEEP          RGB(15,13,22)
#define C_CREAM         RGB(245,238,220)
#define C_AMBER         RGB(255,188,74)
#define C_ORANGE        RGB(255,138,61)
#define C_CYAN          RGB(78,230,211)
#define C_RED           RGB(255,78,94)
#define C_GREEN         RGB(138,230,92)
#define C_PINK          RGB(255,95,210)
#define C_YELLOW        RGB(255,214,102)
#define C_VIOLET        RGB(176,120,255)
#define C_STEEL         RGB(110,128,158)
#define C_PANEL         RGBA(17,15,26,232)
#define C_PANEL_LIGHT   RGBA(35,32,50,240)
#define C_BORDER        RGBA(92,86,120,255)
#define C_MUTED         RGBA(160,154,184,255)
#define C_DIM           RGBA(105,100,128,255)

#define SAVE_FILE "ironwave.sav"
#define SAVE_MAGIC 0x49525731 /* IRW1 */

/* ------------------------------------------------------------------------- */
/*  Types                                                                     */
/* ------------------------------------------------------------------------- */
typedef enum { ST_MENU, ST_PLAYING, ST_UPGRADE, ST_PAUSED, ST_GAMEOVER, ST_SETTINGS } GameState;
typedef enum { EN_GRUNT, EN_RUNNER, EN_SPITTER, EN_SPLITTER, EN_BRUTE, EN_BOSS, EN_MINI, EN_TYPE_COUNT } EnemyType;
typedef enum { WPN_PISTOL, WPN_SCATTER, WPN_SMG, WPN_RAIL, WPN_CANNON, WPN_COUNT } WeaponType;
typedef enum {
    UP_DAMAGE, UP_FIRERATE, UP_MULTISHOT, UP_PIERCE, UP_CRIT, UP_SPEED, UP_MAXHP,
    UP_DASH, UP_MAGNET, UP_LIFESTEAL, UP_EXPLOSIVE, UP_REGEN, UP_VELOCITY, UP_COUNT
} UpgradeId;
typedef enum { DROP_SCRAP, DROP_HEALTH, DROP_WEAPON } DropType;
typedef enum { PT_SQUARE, PT_STREAK, PT_RING, PT_GHOST, PT_SMOKE, PT_SPARKLE, PT_POLYGON } ParticleType;
typedef enum {
    SFX_SHOOT_PISTOL, SFX_SHOOT_SHOTGUN, SFX_SHOOT_SMG, SFX_SHOOT_RAIL, SFX_SHOOT_CANNON,
    SFX_HIT, SFX_ENEMY_DIE, SFX_EXPLOSION, SFX_PLAYER_HURT, SFX_DASH,
    SFX_PICKUP_WEAPON, SFX_PICKUP_SCRAP, SFX_PICKUP_HEALTH, SFX_UPGRADE_PICK,
    SFX_WAVE_START, SFX_WAVE_CLEAR, SFX_BOSS_ROAR, SFX_BOSS_DIE, SFX_UI_CLICK,
    SFX_UI_HOVER, SFX_EMPTY, SFX_GAME_OVER, SFX_DASH_READY, SFX_COUNT
} SfxId;
typedef enum { MUS_MENU = 0, MUS_BATTLE = 1, MUS_BOSS = 2, MUS_COUNT = 3 } MusicId;

typedef struct { Vector2 pos; float radius; } Pillar;

typedef struct {
    bool active;
    Vector2 pos, vel;
    float radius, damage, life, maxLife, knockback;
    float explodeRadius, explodeDamage;
    int pierce, hitCount, hits[MAX_BOSS_HITS];
    int weapon;          /* WeaponType for player bullets, -1 for enemy bullets */
    bool fromPlayer, explosive, crit;
    Color color;
} Bullet;

typedef struct {
    bool active;
    EnemyType type;
    int id;
    Vector2 pos, vel, knock, chargeDir;
    float hp, maxHp, radius, speed, damage;
    float angle, animT, hitFlash, contactCd, seed;
    float aiTimer, aiState, stateTimer, fireTimer;
    bool elite, enraged, didEnrage;
    int scrap, score;
    int attackCounter;
    float age;
} Enemy;

typedef struct {
    bool active;
    Vector2 pos;
    float timer, duration;
    EnemyType type;
    bool elite;
} Rift;

typedef struct {
    bool active;
    DropType type;
    Vector2 pos, vel;
    float age, life, bob, delay, angle;
    int value, weapon;
} Drop;

typedef struct {
    bool active;
    ParticleType type;
    Vector2 pos, vel;
    float life, maxLife, size, endSize, drag, rot, rotSpeed;
    Color color;
} Particle;

typedef struct {
    bool active;
    Vector2 pos, vel;
    float life, maxLife;
    char text[32];
    Color color;
    int scale;
} FloatText;

typedef struct {
    const char *name, *desc;
    int maxLevel;
} UpgradeDef;

typedef struct {
    const char *name;
    float damage, fireRate, spread, speed, life, shake, knockback;
    int pellets, pierce, ammo;
    float bulletRadius, recoilVis;
    SfxId sfx;
} WeaponDef;

typedef struct {
    Vector2 pos, vel, knock, dashDir, aimTarget, muzzle;
    float hp, aimAngle, fireCd, invuln, dashTimer, dashCd, dashCdMax;
    float recoil, muzzleFlash, walkT, regenAcc, hitFlash, aimWobble;
    bool dashing, moving;
    WeaponType weapon;          /* 0 = pistol, 1 = special */
    bool hasSpecial;
    WeaponType special;
    int specialAmmo;
    int upgrade[UP_COUNT];
} Player;

typedef struct {
    bool enabled, god, autoStart, autoPick;
    float strafeDir, strafeTimer, dashTimer;
    bool pickupRequested, upgradeRequested;
    float upgradeDelay;
} BotState;

typedef struct {
    Sound sfx[SFX_COUNT];
    bool sfxOk[SFX_COUNT];
    Music music[MUS_COUNT];
    bool musicOk[MUS_COUNT];
    int currentMusic;
    bool muted;
} AudioState;

typedef struct {
    Texture2D player, grunt, runner, spitter, splitter, brute, boss;
    Texture2D pickupShotgun, pickupSmg, pickupRailgun, pickupCannon, pickupHealth;
    Texture2D tiles, wall, pillar, logo;
    bool playerOk, gruntOk, runnerOk, spitterOk, splitterOk, bruteOk, bossOk, logoOk;
    bool pickupShotgunOk, pickupSmgOk, pickupRailgunOk, pickupCannonOk, pickupHealthOk;
    bool tilesOk, wallOk, pillarOk;
} Assets;

typedef struct {
    unsigned int magic;
    int highScore;
    int bestWave;
    int totalRuns;
    int totalKills;
} SaveData;

/* ------------------------------------------------------------------------- */
/*  Globals                                                                   */
/* ------------------------------------------------------------------------- */
static GameState gameState = ST_MENU;
static int menuPage = 0;                /* 0 = title, 1 = how to play */
static float stateTime = 0.0f;
static float globalTime = 0.0f;
static float runTime = 0.0f;

static Player player;
static Enemy enemies[MAX_ENEMIES];
static Bullet bullets[MAX_BULLETS];
static Rift rifts[MAX_RIFTS];
static Drop drops[MAX_DROPS];
static Particle particles[MAX_PARTICLES];
static FloatText texts[MAX_TEXTS];
static int textNext = 0;

/* wave state */
static int wave = 0;
static int waveSpawnType[MAX_SPAWN_QUEUE];
static bool waveSpawnElite[MAX_SPAWN_QUEUE];
static int spawnQueueCount = 0, spawnQueueIndex = 0;
static float spawnTimer = 0.0f, spawnInterval = 1.0f;
static float waveBannerTimer = 0.0f;
static int waveBannerWave = 0;
static int waveMarksCleared = 0;
static bool waveBannerBoss = false;
static float waveClearDelay = 0.0f;
static int bossId = -1;
static int bossTier = 1;
static float bossIntroTimer = 0.0f;

/* run stats */
static int score = 0;
static int kills = 0;
static int scrapAll = 0;
static bool newHighScore = false;
static int scoreShown = 0;

/* upgrade overlay */
static int upgradeChoices[MAX_UPGRADE_CHOICES];
static float upgradeInputDelay = 0.0f;
static float upgradeAnim = 0.0f;
static int upgradeHover = -1;
static float upgradePickFlash = 0.0f;

/* camera / screen fx */
static Vector2 cameraTopLeft = { 480.0f, 332.0f };
static Vector2 camDraw = { 480.0f, 332.0f };
static Vector2 cameraFocus = { 800.0f, 512.0f };
static float cameraShake = 0.0f;
static float screenFlash = 0.0f;
static Color screenFlashColor = { 255, 78, 94, 255 };
static float waveBannerPulse = 0.0f;
static float hintTimer = 0.0f;

/* menu / misc fx */
static float gameOverTimer = 0.0f;
static float scrapSfxCd = 0.0f;
static float hitSfxCd = 0.0f;
static float uiHoverCd = 0.0f;
static int menuHoverPrev = -1;
static int menuSelection = 0;
static bool bossBonusCrate = false;
static bool playerDeadHandled = false;
static float upgradePickTimer = 0.0f;

/* input abstraction (mouse + optional automated test bot) */
static Vector2 virtualMouse = { 320.0f, 180.0f };
static Vector2 botMoveInput = { 0 };
static float screenBleed = 0.0f;
static bool appShouldQuit = false;
static Vector2 windowMouseRaw = { 0.0f, 0.0f };
static Rectangle gameViewport = { 0, 0, 1280, 720 };
static float gameViewScale = 2.0f;

/* saved data */
static SaveData saveData = { SAVE_MAGIC, 0, 0, 0, 0 };

/* rng */
static unsigned int rngState = 0x1a2b3c4du;

/* pillars */
static const Pillar pillars[PILLAR_COUNT] = {
    { { 560.0f, 340.0f }, PILLAR_R },
    { { 1040.0f, 340.0f }, PILLAR_R },
    { { 560.0f, 684.0f }, PILLAR_R },
    { { 1040.0f, 684.0f }, PILLAR_R },
};

/* audio, assets, bot */
static AudioState audioState;
static Assets assets;
static BotState bot;
static bool showDebugOverlay = false;
static RenderTexture2D renderTarget;
/* Logical render canvas width. Always VW (640) on desktop/web; on Android it is
 * widened to match the display aspect so gameplay fills the whole screen. */
static int viewW = VW;
/* Horizontal offset that centres the 640x360 menu/overlay layouts on a wide canvas. */
static float uiOffX = 0.0f;
static bool webTouchActive = false;

/* UI clickable bounds (virtual coordinates) filled by render, consumed by input */
static Rectangle uiStartBtn = { 0 };
static Rectangle uiHowBtn = { 0 };
static Rectangle uiQuitBtn = { 0 };
#if !defined(PLATFORM_WEB)
static Rectangle uiSettingsBtn = { 0 };
#endif
static Rectangle uiBackBtn = { 0 };
static Rectangle uiResumeBtn = { 0 };
static Rectangle uiRestartBtn = { 0 };
static Rectangle uiMenuBtn = { 0 };
static Rectangle uiRetryBtn = { 0 };
static Rectangle uiGameOverMenuBtn = { 0 };
static Rectangle uiCardRect[MAX_UPGRADE_CHOICES];
static Rectangle uiFullscreenBtn = { 0 };
#if !defined(PLATFORM_WEB)
/* Native settings screen controls */
static Rectangle uiAimAutoBtn = { 0 };
static Rectangle uiAimManualBtn = { 0 };
static Rectangle uiSettingsBackBtn = { 0 };

/* Native aim mode: 0 = automatic, 1 = manual.
 * Android defaults to automatic; native desktop defaults to manual (mouse aim).
 * The web build keeps its own HTML settings and never enters ST_SETTINGS. */
static int nativeAimMode = 0;
static GameState settingsReturnState = ST_MENU;
#endif

/* fullscreen handling */
static bool fsConsumedEnter = false;
static bool fsWindowedState = false;
static Rectangle fsWindowedRect = { 0, 0, 1280, 720 };
static bool fsSwitched = false; /* true = using manual borderless/restore path */

/* ------------------------------------------------------------------------- */
/*  Tables                                                                    */
/* ------------------------------------------------------------------------- */
static const WeaponDef WEAPONS[WPN_COUNT] = {
    /* name           dmg  rate  spread speed life  shake knock  pel pierce ammo radius recoil sfx */
    { "RIVET PISTOL",  9.0f, 4.8f, 0.035f, 400.0f, 0.80f, 0.55f, 30.0f, 1, 0,   0, 1.35f, 2.0f, SFX_SHOOT_PISTOL },
    { "SCATTERGUN",    6.0f, 1.55f, 0.36f, 350.0f, 0.40f, 3.80f, 55.0f, 6, 0,  20, 1.40f, 5.0f, SFX_SHOOT_SHOTGUN },
    { "RATTLER SMG",   4.5f, 11.0f, 0.14f, 440.0f, 0.62f, 0.45f, 18.0f, 1, 0, 120, 1.30f, 1.2f, SFX_SHOOT_SMG },
    { "RAIL DRIVER",  48.0f, 1.20f, 0.005f, 900.0f, 0.80f, 4.20f, 90.0f, 1, 3,  14, 2.40f, 5.0f, SFX_SHOOT_RAIL },
    { "BOOM LOBBER",  14.0f, 1.15f, 0.03f, 270.0f, 1.50f, 4.80f, 40.0f, 1, 0,   9, 3.20f, 5.0f, SFX_SHOOT_CANNON },
};

static const UpgradeDef UPGRADES[UP_COUNT] = {
    { "SHARP ROUNDS",    "ALL DAMAGE +20%",                  5 },
    { "OILED TRIGGER",   "FIRE RATE +15%",                   5 },
    { "TWIN BARREL",     "FIRE +1 PROJECTILE PER SHOT",      2 },
    { "AP CORE",         "BULLETS PIERCE +1 ENEMY",          3 },
    { "LUCKY LENS",      "CRIT CHANCE +10% (X2 DAMAGE)",     5 },
    { "LIGHT FRAME",     "MOVE SPEED +10%",                  4 },
    { "PLATE ARMOR",     "MAX HP +25 AND HEAL 25",           5 },
    { "QUICK DASH",      "DASH COOLDOWN -15%",               4 },
    { "MAGNET COIL",     "SCRAP PULL +40%, VALUE +10%",      3 },
    { "VAMPIRIC GEAR",   "6% CHANCE TO HEAL 3 ON HIT",       3 },
    { "VOLATILE CORE",   "+12% CHANCE SHOTS EXPLODE",        4 },
    { "NANITE REPAIR",   "REGEN 0.5 HP/S, +12 WAVE HEAL",    4 },
    { "TUNGSTEN TIPS",   "BULLET SPEED +20%",                3 },
};

static const char *SFX_NAMES[SFX_COUNT] = {
    "shoot_pistol", "shoot_shotgun", "shoot_smg", "shoot_rail", "shoot_cannon",
    "hit", "enemy_die", "explosion", "player_hurt", "dash",
    "pickup_weapon", "pickup_scrap", "pickup_health", "upgrade_pick",
    "wave_start", "wave_clear", "boss_roar", "boss_die", "ui_click",
    "ui_hover", "empty", "game_over", "dash_ready"
};

static const float SFX_BASE_VOL[SFX_COUNT] = {
    0.80f, 0.85f, 0.36f, 0.80f, 0.80f,
    0.42f, 0.62f, 0.85f, 0.80f, 0.60f,
    0.80f, 0.26f, 0.75f, 0.85f,
    0.72f, 0.80f, 0.90f, 0.95f, 0.55f,
    0.30f, 0.55f, 0.85f, 0.50f
};

static const char *MUSIC_NAMES[MUS_COUNT] = { "music_menu", "music_battle", "music_boss" };

/* ------------------------------------------------------------------------- */
/*  Forward declarations                                                      */
/* ------------------------------------------------------------------------- */
static void StartRun(void);
static void StartWave(int n);
static void EnterUpgradeState(void);
static void PickUpgrade(int choiceIdx);
static void Explode(Vector2 pos, float radius, float damage, bool fromPlayer, Color color, bool big);
static void HurtEnemy(Enemy *e, float dmg, Vector2 hitPos, bool crit, float knockback, Color sparkColor, bool allowLifesteal);
static void KillEnemy(Enemy *e);
static void DamagePlayer(float dmg, Vector2 sourcePos);
static void FireWeapon(void);
static void UpdateAudio(void);
static void DrawGame(void);
static int WaveClearCount(void);

/* ------------------------------------------------------------------------- */
/*  Small helpers                                                             */
/* ------------------------------------------------------------------------- */
static inline Vector2 V2(float x, float y) { return (Vector2){ x, y }; }
static inline Vector2 V2Add(Vector2 a, Vector2 b) { return (Vector2){ a.x + b.x, a.y + b.y }; }
static inline Vector2 V2Sub(Vector2 a, Vector2 b) { return (Vector2){ a.x - b.x, a.y - b.y }; }
static inline Vector2 V2Scale(Vector2 a, float s) { return (Vector2){ a.x * s, a.y * s }; }
static inline float V2Dot(Vector2 a, Vector2 b) { return a.x * b.x + a.y * b.y; }
static inline float V2Len(Vector2 a) { return sqrtf(a.x * a.x + a.y * a.y); }
static inline float Dist2(Vector2 a, Vector2 b) { float dx = a.x - b.x, dy = a.y - b.y; return dx * dx + dy * dy; }
static inline float Dist(Vector2 a, Vector2 b) { return sqrtf(Dist2(a, b)); }
static inline Vector2 V2Norm(Vector2 a) { float l = sqrtf(a.x * a.x + a.y * a.y); if (l < 0.0001f) return V2(1.0f, 0.0f); return V2(a.x / l, a.y / l); }
static inline Vector2 V2FromAngle(float a) { return (Vector2){ cosf(a), sinf(a) }; }
static inline Vector2 V2Perp(Vector2 a) { return (Vector2){ -a.y, a.x }; }
static inline float Clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }
static inline float Lerpf(float a, float b, float t) { return a + (b - a) * t; }
static inline float ApproachAngle(float from, float to, float rate, float dt) {
    float d = to - from;
    while (d > PI) d -= 2.0f * PI;
    while (d < -PI) d += 2.0f * PI;
    return from + d * fminf(1.0f, rate * dt);
}
static inline float Rand01(void) {
    rngState ^= rngState << 13; rngState ^= rngState >> 17; rngState ^= rngState << 5;
    return (float)(rngState & 0x00FFFFFFu) / 16777216.0f;
}
static inline float RandF(float a, float b) { return a + (b - a) * Rand01(); }
static inline int RandI(int a, int b) { return a + (int)(Rand01() * (float)(b - a + 1)); }
static inline float RandSign(void) { return (Rand01() < 0.5f) ? -1.0f : 1.0f; }
static Vector2 RandUnit(void) { float a = RandF(0.0f, 2.0f * PI); return V2(cosf(a), sinf(a)); }

static inline Color FadeC(Color c, float a) { c.a = (unsigned char)(Clampf(a, 0.0f, 1.0f) * (float)c.a); return c; }
static inline Color MixColor(Color a, Color b, float t) {
    return (Color){
        (unsigned char)(a.r + (b.r - a.r) * t), (unsigned char)(a.g + (b.g - a.g) * t),
        (unsigned char)(a.b + (b.b - a.b) * t), (unsigned char)(a.a + (b.a - a.a) * t)
    };
}

static Color WeaponColor(WeaponType w) {
    switch (w) {
        case WPN_PISTOL: return C_YELLOW;
        case WPN_SCATTER: return C_ORANGE;
        case WPN_SMG: return C_CYAN;
        case WPN_RAIL: return C_PINK;
        case WPN_CANNON: return C_AMBER;
        default: return C_CREAM;
    }
}

static Color WeaponColorAlt(WeaponType w) {
    switch (w) {
        case WPN_PISTOL: return RGB(160, 130, 70);
        case WPN_SCATTER: return RGB(160, 70, 35);
        case WPN_SMG: return RGB(35, 120, 118);
        case WPN_RAIL: return RGB(130, 45, 120);
        case WPN_CANNON: return RGB(150, 90, 30);
        default: return C_MUTED;
    }
}

static Color EnemyColor(EnemyType t) {
    switch (t) {
        case EN_GRUNT: return RGB(222, 86, 64);
        case EN_RUNNER: return RGB(150, 224, 74);
        case EN_SPITTER: return RGB(170, 110, 246);
        case EN_SPLITTER: return RGB(255, 144, 48);
        case EN_BRUTE: return RGB(112, 140, 176);
        case EN_BOSS: return RGB(236, 168, 62);
        case EN_MINI: return RGB(255, 174, 72);
        default: return C_CREAM;
    }
}

static Color UpgradeColor(int id) {
    switch (id) {
        case UP_DAMAGE: return C_ORANGE;
        case UP_FIRERATE: return C_CYAN;
        case UP_MULTISHOT: return C_YELLOW;
        case UP_PIERCE: return C_PINK;
        case UP_CRIT: return C_YELLOW;
        case UP_SPEED: return C_GREEN;
        case UP_MAXHP: return C_RED;
        case UP_DASH: return C_CYAN;
        case UP_MAGNET: return C_AMBER;
        case UP_LIFESTEAL: return C_RED;
        case UP_EXPLOSIVE: return C_ORANGE;
        case UP_REGEN: return C_GREEN;
        case UP_VELOCITY: return C_PINK;
        default: return C_CREAM;
    }
}

static const char *BossName(void) {
    switch (bossTier) {
        case 1: return "THE FOREMAN";
        case 2: return "FOREMAN MK-II";
        case 3: return "FOREMAN PRIME";
        default: return "FOREMAN OMEGA";
    }
}

static const char *WaveSubtitle(int n) {
    if (n % 5 == 0) return "WARNING: THE FOREMAN APPROACHES";
    switch (n) {
        case 1: return "THE FOUNDRY STIRS";
        case 2: return "RUNNERS ON THE LINE";
        case 3: return "SPITTERS IN THE RAFTERS";
        case 4: return "SPLITTERS AND STEEL";
        case 6: return "HEAVY METAL INBOUND";
        case 7: return "NO PLACE TO HIDE";
        case 8: return "STEAM AND STATIC";
        case 9: return "THE LINE IS BENDING";
        default: return "THE SWARM INTENSIFIES";
    }
}

static inline bool PointInRect(Vector2 p, Rectangle r) {
    return p.x >= r.x && p.y >= r.y && p.x <= r.x + r.width && p.y <= r.y + r.height;
}
static bool InArena(Vector2 pos) {
    return pos.x >= WALL_T && pos.x <= WORLD_W - WALL_T && pos.y >= WALL_T && pos.y <= WORLD_H - WALL_T;
}

/* Menus/overlays keep their original 640x360 layout; on Android's and touch
 * web's wider adaptive canvas they are centred horizontally as a group (input
 * uses the same offset). Desktop web keeps uiOffX = 0. */
static void BeginUiSpace(void) {
#if defined(PLATFORM_ANDROID) || defined(PLATFORM_WEB)
    if (uiOffX != 0.0f) {
        Camera2D cam = { .offset = { uiOffX, 0.0f }, .target = { 0.0f, 0.0f }, .rotation = 0.0f, .zoom = 1.0f };
        BeginMode2D(cam);
    }
#else
    (void)uiOffX;
#endif
}
static void EndUiSpace(void) {
#if defined(PLATFORM_ANDROID) || defined(PLATFORM_WEB)
    if (uiOffX != 0.0f) EndMode2D();
#endif
}

#if defined(PLATFORM_WEB)
/* Touch web mirrors Android's edge-to-edge adaptive canvas width (360 high). */
static int WebCalcViewW(int sw, int sh) {
    if (sw < 1) sw = 1;
    if (sh < 1) sh = 1;
    int w = (int)lroundf(360.0f * (float)sw / (float)sh);
    if (w < 640) w = 640;
    if (w > 1000) w = 1000;
    return w;
}
#endif

/* ------------------------------------------------------------------------- */
/*  Native Android touch controls (overlaid on the fullscreen game)           */
/* ------------------------------------------------------------------------- */
#if defined(PLATFORM_ANDROID)
#define ANDROID_MAX_TOUCHES 16
#define ANDROID_VIEW_W_MIN 640
#define ANDROID_VIEW_W_MAX 1000

typedef struct {
    float vpX, vpY, vpW, vpH;      /* visible game viewport in window coordinates */
    Vector2 joyCenter;
    float joyRadius;
    Vector2 aimCenter;             /* manual-mode right AIM joystick (upper-right) */
    float aimRadius;
    Rectangle btnRect[4];          /* 0 SWAP, 1 GUN, 2 DASH, 3 PAUSE */
    float btnPad;                  /* extra hit-test padding around each button */
} AndroidControls;

static AndroidControls androidCtl;
static int androidPrevIds[ANDROID_MAX_TOUCHES];
static int androidPrevCount = 0;
static bool androidMouseDown = false;
static bool androidMousePressed = false;
static bool androidMouseReleased = false;
static Vector2 androidMousePos = { 640.0f, 360.0f };
static int androidCanvasTouchId = -1;
static int androidJoyId = -1;
static int androidBtnTouchId[4] = { -1, -1, -1, -1 };
static int androidAimId = -1;          /* manual-mode AIM joystick touch pointer id */
static float androidMoveX = 0.0f, androidMoveY = 0.0f;
static float androidAimX = 0.0f, androidAimY = 0.0f;
static bool androidPulseDash = false;
static bool androidPulsePickup = false;
static bool androidPulseSwap = false;
static bool androidPulsePause = false;

/* Adaptive logical canvas width matching the display aspect (360 high). */
static int AndroidCalcViewW(int sw, int sh) {
    if (sw < 1) sw = 1;
    if (sh < 1) sh = 1;
    int w = (int)lroundf(360.0f * (float)sw / (float)sh);
    if (w < ANDROID_VIEW_W_MIN) w = ANDROID_VIEW_W_MIN;
    if (w > ANDROID_VIEW_W_MAX) w = ANDROID_VIEW_W_MAX;
    return w;
}

static bool AndroidIdInList(int id, const int *list, int count) {
    for (int i = 0; i < count; ++i) if (list[i] == id) return true;
    return false;
}

/* Geometry shared by input hit-testing and the overlay renderer. The controls
 * sit over the game but clear all HUD panels: joystick bottom ~80.5% height
 * (weapons panel starts 86%), action pad bottom 78% height (minimap starts 83%). */
static void AndroidComputeControls(Rectangle vp) {
    androidCtl.vpX = vp.x;
    androidCtl.vpY = vp.y;
    androidCtl.vpW = vp.width;
    androidCtl.vpH = vp.height;
    float vw = vp.width, vh = vp.height;
    androidCtl.joyCenter = V2(vp.x + vw * 0.16f, vp.y + vh * 0.69f);
    androidCtl.joyRadius = vh * 0.115f;
    float btnH = vh * 0.175f;
    float gap = vh * 0.02f;
    float right = vp.x + vw * 0.975f;
    float bottom = vp.y + vh * 0.78f;
    float gridW = btnH * 2.0f + gap;
    float gridH = btnH * 2.0f + gap;
    float gx = right - gridW;
    float gy = bottom - gridH;
    /* Manual-mode AIM joystick: right side, directly above the 2x2 action pad
     * (centred over the pad), between the score panel and the buttons. The
     * 0.10 H radius keeps both the hit zone (r*1.15) clear of the pad and the
     * "AIM" label clear of the top-right score panel. */
    androidCtl.aimCenter = V2(right - gridW * 0.5f, vp.y + vh * 0.285f);
    androidCtl.aimRadius = vh * 0.10f;
    androidCtl.btnRect[0] = (Rectangle){ gx, gy, btnH, btnH };
    androidCtl.btnRect[1] = (Rectangle){ gx + btnH + gap, gy, btnH, btnH };
    androidCtl.btnRect[2] = (Rectangle){ gx, gy + btnH + gap, btnH, btnH };
    androidCtl.btnRect[3] = (Rectangle){ gx + btnH + gap, gy + btnH + gap, btnH, btnH };
    androidCtl.btnPad = btnH * 0.03f;
}

static void AndroidResetJoystick(void) {
    androidJoyId = -1;
    androidMoveX = 0.0f;
    androidMoveY = 0.0f;
}

static void AndroidResetAimJoystick(void) {
    androidAimId = -1;
    androidAimX = 0.0f;
    androidAimY = 0.0f;
}

/* Shared virtual-stick mapping: clamp((p-center)/radius) with a 0.16 deadzone,
 * storing a direction * scaled magnitude (0..1). */
static void AndroidStickVector(Vector2 center, float radius, Vector2 p, float *outX, float *outY) {
    float dx = (p.x - center.x) / radius;
    float dy = (p.y - center.y) / radius;
    float len = sqrtf(dx * dx + dy * dy);
    if (len <= 0.16f) { *outX = 0.0f; *outY = 0.0f; return; }
    if (len > 1.0f) { dx /= len; dy /= len; len = 1.0f; }
    float mag = (len - 0.16f) / (1.0f - 0.16f);
    if (mag < 0.0f) mag = 0.0f;
    if (mag > 1.0f) mag = 1.0f;
    float inv = 1.0f / sqrtf(dx * dx + dy * dy);
    *outX = dx * inv * mag;
    *outY = dy * inv * mag;
}

static void AndroidUpdateJoystick(Vector2 p) {
    AndroidStickVector(androidCtl.joyCenter, androidCtl.joyRadius, p, &androidMoveX, &androidMoveY);
}

static void AndroidUpdateAimJoystick(Vector2 p) {
    AndroidStickVector(androidCtl.aimCenter, androidCtl.aimRadius, p, &androidAimX, &androidAimY);
}

static bool AndroidInStickZone(Vector2 p, Vector2 center, float radius) {
    float r = radius * 1.15f;
    float dx = p.x - center.x;
    float dy = p.y - center.y;
    return dx * dx + dy * dy <= r * r;
}

/* True while the manual AIM joystick is deflected past its deadzone; outputs
 * the normalized aim direction. Released/centred sticks return false. */
static bool AndroidAimStickDir(Vector2 *outDir) {
    float mag = sqrtf(androidAimX * androidAimX + androidAimY * androidAimY);
    if (mag <= 0.001f) return false;
    if (outDir) *outDir = V2(androidAimX / mag, androidAimY / mag);
    return true;
}

static int AndroidHitButton(Vector2 p) {
    for (int i = 0; i < 4; ++i) {
        Rectangle r = androidCtl.btnRect[i];
        float pad = androidCtl.btnPad;
        Rectangle hit = { r.x - pad, r.y - pad, r.width + pad * 2.0f, r.height + pad * 2.0f };
        if (PointInRect(p, hit)) return i;
    }
    return -1;
}

/* Poll raylib's multi-touch state once per frame and translate it into:
 *  - while playing: a MOVE joystick + 2x2 action pad, plus (manual aim mode)
 *    an upper-right AIM joystick; touches outside sticks/buttons do nothing
 *  - in menus/overlays: a synthetic mouse for the 640x360 UI content. */
static void AndroidUpdateTouch(void) {
    int tc = GetTouchPointCount();
    if (tc < 0) tc = 0;
    if (tc > ANDROID_MAX_TOUCHES) tc = ANDROID_MAX_TOUCHES;
    int ids[ANDROID_MAX_TOUCHES];
    Vector2 pos[ANDROID_MAX_TOUCHES];
    for (int i = 0; i < tc; ++i) {
        ids[i] = GetTouchPointId(i);
        pos[i] = GetTouchPosition(i);
    }

    androidMousePressed = false;
    androidMouseReleased = false;
    androidPulseDash = false;
    androidPulsePickup = false;
    androidPulseSwap = false;
    androidPulsePause = false;

    bool playing = (gameState == ST_PLAYING);
    if (playing) {
        /* Gameplay: only overlay controls receive input. */
        androidCanvasTouchId = -1;
        androidMouseDown = false;
        if (androidJoyId >= 0 && !AndroidIdInList(androidJoyId, ids, tc)) AndroidResetJoystick();
        for (int b = 0; b < 4; ++b) {
            if (androidBtnTouchId[b] >= 0 && !AndroidIdInList(androidBtnTouchId[b], ids, tc)) androidBtnTouchId[b] = -1;
        }
        if (androidAimId >= 0 && !AndroidIdInList(androidAimId, ids, tc)) AndroidResetAimJoystick();
        for (int i = 0; i < tc; ++i) {
            int id = ids[i];
            Vector2 p = pos[i];
            bool isNew = !AndroidIdInList(id, androidPrevIds, androidPrevCount);
            if (id == androidJoyId) { AndroidUpdateJoystick(p); continue; }
            if (id == androidAimId) { AndroidUpdateAimJoystick(p); continue; }
            bool onHeldButton = false;
            for (int b = 0; b < 4; ++b) if (androidBtnTouchId[b] == id) { onHeldButton = true; break; }
            if (onHeldButton || !isNew) continue;
            if (AndroidInStickZone(p, androidCtl.joyCenter, androidCtl.joyRadius)) {
                if (androidJoyId < 0) {
                    androidJoyId = id;
                    AndroidUpdateJoystick(p);
                }
                continue;
            }
            if (nativeAimMode == 1 && AndroidInStickZone(p, androidCtl.aimCenter, androidCtl.aimRadius)) {
                if (androidAimId < 0) {
                    androidAimId = id;
                    AndroidUpdateAimJoystick(p);
                }
                continue;
            }
            int btn = AndroidHitButton(p);
            if (btn >= 0) {
                if (androidBtnTouchId[btn] < 0) {
                    androidBtnTouchId[btn] = id;
                    if (btn == 0) androidPulseSwap = true;
                    else if (btn == 1) androidPulsePickup = true;
                    else if (btn == 2) androidPulseDash = true;
                    else androidPulsePause = true;
                }
                continue;
            }
            /* Touches outside the sticks/buttons do nothing during gameplay. */
        }
    } else {
        /* Menus / overlays: any touch drives the synthetic canvas mouse. */
        AndroidResetJoystick();
        AndroidResetAimJoystick();
        for (int b = 0; b < 4; ++b) androidBtnTouchId[b] = -1;
        bool canvasStillDown = (androidCanvasTouchId >= 0 && AndroidIdInList(androidCanvasTouchId, ids, tc));
        if (androidCanvasTouchId >= 0 && !canvasStillDown) {
            androidCanvasTouchId = -1;
            androidMouseDown = false;
            androidMouseReleased = true;
        }
        androidMouseDown = canvasStillDown;
        for (int i = 0; i < tc; ++i) {
            int id = ids[i];
            Vector2 p = pos[i];
            bool isNew = !AndroidIdInList(id, androidPrevIds, androidPrevCount);
            if (id == androidCanvasTouchId) {
                androidMousePos = p;
                androidMouseDown = true;
                continue;
            }
            if (isNew && androidCanvasTouchId < 0) {
                androidCanvasTouchId = id;
                androidMousePos = p;
                androidMouseDown = true;
                androidMousePressed = true;
            }
        }
    }

    androidPrevCount = tc;
    for (int i = 0; i < tc; ++i) androidPrevIds[i] = ids[i];
}

static void AndroidDrawCenteredText(const char *text, Vector2 center, float fontSize, float spacing, Color color) {
    Vector2 size = MeasureTextEx(GetFontDefault(), text, fontSize, spacing);
    DrawTextEx(GetFontDefault(), text, (Vector2){ center.x - size.x * 0.5f, center.y - size.y * 0.5f }, fontSize, spacing, color);
}

/* Translucent touch controls drawn straight over the fullscreen game; only
 * visible during ST_PLAYING and laid out to never overlap HUD panels. */
static void DrawAndroidTouchControls(void) {
    if (gameState != ST_PLAYING) return;
    float vh = androidCtl.vpH;
    if (vh < 1.0f) return;

    Color amber = RGB(255, 188, 74);
    Color cream = RGB(245, 238, 220);
    Color ink = RGB(20, 18, 28);
    Color cyan = RGB(78, 230, 211);
    Color baseFill = RGBA(12, 10, 20, 145);

    /* --- manual-mode aim feedback: dashed line + reticle along AIM stick direction --- */
    float labelSize = fmaxf(12.0f, fminf(vh * 0.028f, 34.0f));
    Vector2 aimDir = { 0.0f, 0.0f };
    bool aimDeflected = (nativeAimMode == 1) && AndroidAimStickDir(&aimDir);
    if (aimDeflected) {
        Vector2 ps = { gameViewport.x + (player.pos.x - camDraw.x) * gameViewScale,
                       gameViewport.y + (player.pos.y - camDraw.y) * gameViewScale };
        float aimDist = 108.0f * gameViewScale; /* ~108 virtual px along the aim direction */
        Vector2 ret = V2Add(ps, V2Scale(aimDir, aimDist));
        float rr = fmaxf(20.0f, 10.0f * gameViewScale);
        float dashLen = fmaxf(14.0f, vh * 0.024f);
        float gapLen = dashLen * 0.65f;
        float thick = fmaxf(3.0f, vh * 0.0045f);
        float start = fmaxf(0.0f, vh * 0.035f);
        float end = aimDist - rr * 0.9f;
        Color lineCol = RGBA(255, 188, 74, 170);
        for (float t = start; t + 1.0f < end; t += dashLen + gapLen) {
            float t2 = fminf(t + dashLen, end);
            DrawLineEx(V2Add(ps, V2Scale(aimDir, t)), V2Add(ps, V2Scale(aimDir, t2)), thick, lineCol);
        }
        Color rc = RGBA(78, 230, 211, 235);
        float tick = rr * 0.38f;
        float lineT = fmaxf(3.0f, vh * 0.005f);
        DrawRing(ret, rr * 0.78f, rr, 0.0f, 360.0f, 48, rc);
        DrawCircleV(ret, fmaxf(3.0f, vh * 0.007f), rc);
        DrawLineEx(V2(ret.x - rr - tick, ret.y), V2(ret.x - rr * 0.94f, ret.y), lineT, rc);
        DrawLineEx(V2(ret.x + rr * 0.94f, ret.y), V2(ret.x + rr + tick, ret.y), lineT, rc);
        DrawLineEx(V2(ret.x, ret.y - rr - tick), V2(ret.x, ret.y - rr * 0.94f), lineT, rc);
        DrawLineEx(V2(ret.x, ret.y + rr * 0.94f), V2(ret.x, ret.y + rr + tick), lineT, rc);
    }

    /* --- bottom-left: MOVE joystick (amber), above the weapons HUD panel --- */
    AndroidDrawCenteredText("MOVE", V2(androidCtl.joyCenter.x, androidCtl.joyCenter.y - androidCtl.joyRadius - labelSize * 0.95f),
                            labelSize, labelSize * 0.08f, RGBA(255, 188, 74, 190));
    DrawCircleV(androidCtl.joyCenter, androidCtl.joyRadius, baseFill);
    float ringThick = fmaxf(3.0f, androidCtl.joyRadius * 0.07f);
    DrawRing(androidCtl.joyCenter, androidCtl.joyRadius - ringThick, androidCtl.joyRadius, 0.0f, 360.0f, 64, RGBA(255, 188, 74, 165));
    DrawCircleV(androidCtl.joyCenter, androidCtl.joyRadius * 0.62f, RGBA(12, 10, 20, 70));
    Vector2 nubPos = { androidCtl.joyCenter.x + androidMoveX * androidCtl.joyRadius * 0.55f,
                       androidCtl.joyCenter.y + androidMoveY * androidCtl.joyRadius * 0.55f };
    float nubR = androidCtl.joyRadius * 0.36f;
    bool joyActive = (androidJoyId >= 0) && (fabsf(androidMoveX) > 0.001f || fabsf(androidMoveY) > 0.001f);
    DrawCircleV(nubPos, nubR, joyActive ? RGBA(255, 188, 74, 235) : RGBA(255, 188, 74, 180));
    DrawRing(nubPos, nubR - fmaxf(2.0f, nubR * 0.10f), nubR, 0.0f, 360.0f, 40, RGBA(20, 18, 28, 150));
    DrawCircleV(nubPos, nubR * 0.40f, RGBA(20, 18, 28, 160));

    /* --- manual mode only: upper-right AIM joystick (cyan) --- */
    if (nativeAimMode == 1) {
        AndroidDrawCenteredText("AIM", V2(androidCtl.aimCenter.x, androidCtl.aimCenter.y - androidCtl.aimRadius - labelSize * 0.95f),
                                labelSize, labelSize * 0.08f, RGBA(78, 230, 211, 200));
        DrawCircleV(androidCtl.aimCenter, androidCtl.aimRadius, baseFill);
        float ringThickA = fmaxf(3.0f, androidCtl.aimRadius * 0.07f);
        DrawRing(androidCtl.aimCenter, androidCtl.aimRadius - ringThickA, androidCtl.aimRadius, 0.0f, 360.0f, 64, RGBA(78, 230, 211, 170));
        DrawCircleV(androidCtl.aimCenter, androidCtl.aimRadius * 0.62f, RGBA(12, 10, 20, 70));
        Vector2 aimNub = { androidCtl.aimCenter.x + androidAimX * androidCtl.aimRadius * 0.55f,
                           androidCtl.aimCenter.y + androidAimY * androidCtl.aimRadius * 0.55f };
        float aimNubR = androidCtl.aimRadius * 0.36f;
        bool aimActive = (androidAimId >= 0) && (fabsf(androidAimX) > 0.001f || fabsf(androidAimY) > 0.001f);
        DrawCircleV(aimNub, aimNubR, aimActive ? RGBA(78, 230, 211, 235) : RGBA(78, 230, 211, 180));
        DrawRing(aimNub, aimNubR - fmaxf(2.0f, aimNubR * 0.10f), aimNubR, 0.0f, 360.0f, 40, RGBA(20, 18, 28, 150));
        DrawCircleV(aimNub, aimNubR * 0.40f, RGBA(20, 18, 28, 160));
    }

    /* --- right side: 2x2 action pad, above the minimap --- */
    const char *labels[4] = { "SWAP", "GUN", "DASH", "II" };
    Color accents[4] = { cyan, cyan, amber, cream };
    for (int i = 0; i < 4; ++i) {
        Rectangle r = androidCtl.btnRect[i];
        bool down = androidBtnTouchId[i] >= 0;
        bool primary = (i == 2);
        Color accent = accents[i];
        Color fill, txt, edge;
        if (primary) {
            fill = down ? RGBA(255, 188, 74, 235) : RGBA(255, 188, 74, 58);
            txt = down ? ink : amber;
            edge = down ? cream : amber;
        } else {
            fill = down ? RGBA(accent.r, accent.g, accent.b, 230) : RGBA(12, 10, 20, 165);
            txt = down ? ink : cream;
            edge = down ? accent : RGBA(accent.r, accent.g, accent.b, 190);
        }
        DrawRectangleRec(r, fill);
        DrawRectangleLinesEx(r, fmaxf(2.0f, r.height * 0.035f), edge);
        float fs = fmaxf(12.0f, fminf(r.height * 0.30f, r.width * 0.32f));
        AndroidDrawCenteredText(labels[i], V2(r.x + r.width * 0.5f, r.y + r.height * 0.5f), fs, fs * 0.06f, txt);
    }
}
#endif /* PLATFORM_ANDROID */

/* Desktop mouse or synthetic Android touch-mouse for canvas UI/aim/fire. On
 * Android raylib maps every touch to the mouse button, so we only use the
 * viewport-filtered synthetic state there (rail touches must not click the UI). */
static bool InputMouseDown(void) {
#if defined(PLATFORM_ANDROID)
    return androidMouseDown;
#else
    return IsMouseButtonDown(MOUSE_BUTTON_LEFT);
#endif
}
static bool InputMousePressed(void) {
#if defined(PLATFORM_ANDROID)
    return androidMousePressed;
#else
    return IsMouseButtonPressed(MOUSE_BUTTON_LEFT);
#endif
}
static bool InputMouseReleased(void) {
#if defined(PLATFORM_ANDROID)
    return androidMouseReleased;
#else
    return IsMouseButtonReleased(MOUSE_BUTTON_LEFT);
#endif
}

/* Mobile virtual joystick vector: web shell state or Android native touch rails. */
static float TouchGet(int idx) {
#if defined(PLATFORM_WEB)
    return WebTouchGet(idx);
#elif defined(PLATFORM_ANDROID)
    if (idx == 0) return (webTouchActive || gameState == ST_PLAYING) ? 1.0f : 0.0f;
    if (idx == 1) return androidMoveX;
    if (idx == 2) return androidMoveY;
    return 0.0f;
#else
    (void)idx;
    return 0.0f;
#endif
}

/* Live touch-control state from the HTML shell (web) or native Android rails.
 * On web it is not sticky: touching enables it, trusted mouse activity disables it. */
static bool WebTouchMode(void) {
#if defined(PLATFORM_WEB)
    webTouchActive = WebTouchGet(0) > 0.5f;
#elif defined(PLATFORM_ANDROID)
    webTouchActive = true;
#endif
    return webTouchActive;
}
static bool WebTouchPulse(int idx) {
#if defined(PLATFORM_WEB)
    return WebTouchConsume(idx) != 0;
#elif defined(PLATFORM_ANDROID)
    bool v = false;
    switch (idx) {
        case 1: v = androidPulseDash; androidPulseDash = false; break;
        case 2: v = androidPulsePickup; androidPulsePickup = false; break;
        case 3: v = androidPulseSwap; androidPulseSwap = false; break;
        case 4: v = androidPulsePause; androidPulsePause = false; break;
        default: break;
    }
    return v;
#else
    (void)idx;
    return false;
#endif
}
/* Tell the HTML shell the current game state (touch controls only while playing,
 * settings button only on menu/pause, modal/sheet state syncing). */
static void WebNotifyState(int state) {
#if defined(PLATFORM_WEB)
    static int last = -1;
    if (state != last) {
        last = state;
        WebSetUiMode(state);
    }
#else
    (void)state;
#endif
}

/* ------------------------------------------------------------------------- */
/*  Asset path resolution                                                     */
/* ------------------------------------------------------------------------- */
/* Assets are looked up relative to: CWD, the executable directory, its two
 * parent directories (build/../.. etc.), and finally the absolute project
 * directory.  This keeps the game working from any launch location. */
#define PROJECT_FALLBACK_DIR "/home/rafay/Projects/ironwave/"

static bool TryAssetCandidate(const char *rel, const char *dir, const char *prefix, char *out, size_t outSize, bool logResolved) {
    char cand[1536];
    if (dir && dir[0]) {
        size_t l = strlen(dir);
        while (l > 1 && dir[l - 1] == '/') l--;
        snprintf(cand, sizeof(cand), "%.*s/%s%s", (int)l, dir, prefix ? prefix : "", rel);
    } else if (prefix && prefix[0]) {
        snprintf(cand, sizeof(cand), "%s%s", prefix, rel);
    } else {
        snprintf(cand, sizeof(cand), "%s", rel);
    }
    if (!FileExists(cand)) return false;
    size_t cl = strlen(cand);
    if (cl >= outSize) cl = outSize - 1;
    memcpy(out, cand, cl);
    out[cl] = '\0';
    if (logResolved) TraceLog(LOG_INFO, "IRONWAVE: resolved asset '%s' -> '%s'", rel, out);
    return true;
}

static bool ResolveAssetPath(const char *rel, char *out, size_t outSize) {
    if (!rel || !rel[0] || outSize == 0) return false;
#if defined(PLATFORM_ANDROID)
    /* Android: files live inside the APK under assets/ and are opened through
     * raylib's --wrap=fopen/AAssetManager hook. The APK stores the project tree
     * under assets/assets/..., so the project-relative path (e.g. "assets/logo.png")
     * is passed through unchanged and FileExists() must not be consulted. */
    size_t acl = strlen(rel);
    if (acl >= outSize) acl = outSize - 1;
    memcpy(out, rel, acl);
    out[acl] = '\0';
    return true;
#else
    /* 1. current working directory (project root, extracted zip, web MEMFS, ...) */
    if (FileExists(rel)) {
        size_t cl = strlen(rel);
        if (cl >= outSize) cl = outSize - 1;
        memcpy(out, rel, cl);
        out[cl] = '\0';
        return true;
    }
    /* 2. next to the executable and its parent directories (portable zip / build/..) */
    char exeDir[1024];
    const char *appDir = GetApplicationDirectory();
    if (appDir && appDir[0]) snprintf(exeDir, sizeof(exeDir), "%s", appDir);
    else exeDir[0] = '\0';
    static const char *prefixes[] = { "", "/../", "/../../", "/../share/ironwave/", "/../../share/ironwave/" };
    for (int i = 0; i < 5; ++i) {
        if (TryAssetCandidate(rel, exeDir, prefixes[i], out, outSize, true)) return true;
    }
    /* 3. standard system install locations (Arch package, Flatpak, /usr/local) */
    static const char *systemPrefixes[] = { "/usr/share/ironwave/", "/usr/local/share/ironwave/", "/app/share/ironwave/" };
    for (int i = 0; i < 3; ++i) {
        if (TryAssetCandidate(rel, NULL, systemPrefixes[i], out, outSize, true)) return true;
    }
#if defined(PLATFORM_WEB)
    (void)PROJECT_FALLBACK_DIR;
#else
    /* 4. developer fallback for this machine */
    if (TryAssetCandidate(rel, PROJECT_FALLBACK_DIR, "", out, outSize, true)) return true;
#endif
    TraceLog(LOG_WARNING, "IRONWAVE: missing asset '%s' (searched CWD, executable dir '%s', parent/share dirs, /usr/share/ironwave and /app/share/ironwave)",
             rel, exeDir[0] ? exeDir : "<unknown>");
    return false;
#endif
}

/* ------------------------------------------------------------------------- */
/*  Audio                                                                     */
/* ------------------------------------------------------------------------- */
#define MUSIC_BASE_VOL 0.60f

static void AudioInit(void) {
    memset(&audioState, 0, sizeof(audioState));
    audioState.currentMusic = -1;
    audioState.muted = false;
    SetMasterVolume(1.0f);
    if (!IsAudioDeviceReady()) {
        TraceLog(LOG_WARNING, "IRONWAVE: audio device is NOT ready - output will be silent");
    }
    int sfxLoaded = 0, musLoaded = 0;
    for (int i = 0; i < SFX_COUNT; ++i) {
        char rel[128], path[1280];
        snprintf(rel, sizeof(rel), "assets/audio/%s.wav", SFX_NAMES[i]);
        if (ResolveAssetPath(rel, path, sizeof(path))) {
            audioState.sfx[i] = LoadSound(path);
            audioState.sfxOk[i] = (audioState.sfx[i].frameCount > 0);
            if (audioState.sfxOk[i]) { SetSoundVolume(audioState.sfx[i], SFX_BASE_VOL[i]); sfxLoaded++; }
            else TraceLog(LOG_WARNING, "IRONWAVE: failed to load sound '%s'", path);
        }
    }
    for (int i = 0; i < MUS_COUNT; ++i) {
        char rel[128], path[1280];
        snprintf(rel, sizeof(rel), "assets/audio/%s.wav", MUSIC_NAMES[i]);
        if (ResolveAssetPath(rel, path, sizeof(path))) {
            audioState.music[i] = LoadMusicStream(path);
            audioState.musicOk[i] = (audioState.music[i].ctxData != NULL);
            if (audioState.musicOk[i]) { audioState.music[i].looping = true; musLoaded++; }
            else TraceLog(LOG_WARNING, "IRONWAVE: failed to load music '%s'", path);
        }
    }
    if (sfxLoaded == 0 || musLoaded == 0) {
        TraceLog(LOG_WARNING, "IRONWAVE: audio assets incomplete (sfx=%d/%d music=%d/%d) - check assets/audio", sfxLoaded, SFX_COUNT, musLoaded, MUS_COUNT);
    }
    TraceLog(LOG_INFO, "IRONWAVE: audio init deviceReady=%d sfx=%d/%d music=%d/%d master=1.00 musicVol=%.2f muted=0",
             (int)IsAudioDeviceReady(), sfxLoaded, SFX_COUNT, musLoaded, MUS_COUNT, MUSIC_BASE_VOL);
}

static void AudioShutdown(void) {
    for (int i = 0; i < SFX_COUNT; ++i) if (audioState.sfxOk[i]) UnloadSound(audioState.sfx[i]);
    for (int i = 0; i < MUS_COUNT; ++i) if (audioState.musicOk[i]) UnloadMusicStream(audioState.music[i]);
}

static void PlaySfxVol(SfxId id, float pitch, float vol) {
    if (audioState.muted || !audioState.sfxOk[id]) return;
    if (pitch < 0.55f) pitch = 0.55f;
    if (pitch > 1.65f) pitch = 1.65f;
    SetSoundPitch(audioState.sfx[id], pitch);
    SetSoundVolume(audioState.sfx[id], SFX_BASE_VOL[id] * vol);
    PlaySound(audioState.sfx[id]);
}

static void PlaySfx(SfxId id, float pitch) { PlaySfxVol(id, pitch, 1.0f); }

static void SetMusicTrack(int idx) {
    if (audioState.currentMusic == idx) {
        if (idx >= 0 && audioState.musicOk[idx] && !IsMusicStreamPlaying(audioState.music[idx])) {
            ResumeMusicStream(audioState.music[idx]);
        }
        return;
    }
    if (audioState.currentMusic >= 0 && audioState.musicOk[audioState.currentMusic]) {
        StopMusicStream(audioState.music[audioState.currentMusic]);
    }
    audioState.currentMusic = idx;
    if (idx >= 0 && audioState.musicOk[idx]) {
        SetMusicVolume(audioState.music[idx], MUSIC_BASE_VOL);
        PlayMusicStream(audioState.music[idx]);
        TraceLog(LOG_INFO, "IRONWAVE: music track -> %s", MUSIC_NAMES[idx]);
    }
}

static void SetMusicDuck(float duck) {
    int idx = audioState.currentMusic;
    if (idx >= 0 && audioState.musicOk[idx]) SetMusicVolume(audioState.music[idx], MUSIC_BASE_VOL * duck);
}

static void UpdateAudio(void) {
    for (int i = 0; i < MUS_COUNT; ++i) {
        if (audioState.musicOk[i]) UpdateMusicStream(audioState.music[i]);
    }
}

static void ToggleMute(void) {
    audioState.muted = !audioState.muted;
    SetMasterVolume(audioState.muted ? 0.0f : 1.0f);
    TraceLog(LOG_INFO, "IRONWAVE: mute %s", audioState.muted ? "ON (master 0.0)" : "OFF (master 1.0)");
}

/* ------------------------------------------------------------------------- */
/*  Assets                                                                    */
/* ------------------------------------------------------------------------- */
static bool LoadTexAsset(Texture2D *tex, const char *rel) {
    char path[1280];
    if (!ResolveAssetPath(rel, path, sizeof(path))) return false;
    *tex = LoadTexture(path);
    if (tex->id == 0) {
        TraceLog(LOG_WARNING, "IRONWAVE: failed to load texture '%s'", path);
        return false;
    }
    SetTextureFilter(*tex, TEXTURE_FILTER_POINT);
    return true;
}

static void LoadAssets(void) {
    memset(&assets, 0, sizeof(assets));
    assets.playerOk = LoadTexAsset(&assets.player, "assets/sprites/player.png");
    assets.gruntOk = LoadTexAsset(&assets.grunt, "assets/sprites/grunt.png");
    assets.runnerOk = LoadTexAsset(&assets.runner, "assets/sprites/runner.png");
    assets.spitterOk = LoadTexAsset(&assets.spitter, "assets/sprites/spitter.png");
    assets.splitterOk = LoadTexAsset(&assets.splitter, "assets/sprites/splitter.png");
    assets.bruteOk = LoadTexAsset(&assets.brute, "assets/sprites/brute.png");
    assets.bossOk = LoadTexAsset(&assets.boss, "assets/sprites/boss.png");
    assets.pickupShotgunOk = LoadTexAsset(&assets.pickupShotgun, "assets/sprites/pickup_shotgun.png");
    assets.pickupSmgOk = LoadTexAsset(&assets.pickupSmg, "assets/sprites/pickup_smg.png");
    assets.pickupRailgunOk = LoadTexAsset(&assets.pickupRailgun, "assets/sprites/pickup_railgun.png");
    assets.pickupCannonOk = LoadTexAsset(&assets.pickupCannon, "assets/sprites/pickup_cannon.png");
    assets.pickupHealthOk = LoadTexAsset(&assets.pickupHealth, "assets/sprites/pickup_health.png");
    assets.tilesOk = LoadTexAsset(&assets.tiles, "assets/sprites/tiles.png");
    assets.wallOk = LoadTexAsset(&assets.wall, "assets/sprites/wall.png");
    assets.pillarOk = LoadTexAsset(&assets.pillar, "assets/sprites/pillar.png");
    assets.logoOk = LoadTexAsset(&assets.logo, "assets/logo.png");
}

static void UnloadAssets(void) {
    if (assets.playerOk) UnloadTexture(assets.player);
    if (assets.gruntOk) UnloadTexture(assets.grunt);
    if (assets.runnerOk) UnloadTexture(assets.runner);
    if (assets.spitterOk) UnloadTexture(assets.spitter);
    if (assets.splitterOk) UnloadTexture(assets.splitter);
    if (assets.bruteOk) UnloadTexture(assets.brute);
    if (assets.bossOk) UnloadTexture(assets.boss);
    if (assets.pickupShotgunOk) UnloadTexture(assets.pickupShotgun);
    if (assets.pickupSmgOk) UnloadTexture(assets.pickupSmg);
    if (assets.pickupRailgunOk) UnloadTexture(assets.pickupRailgun);
    if (assets.pickupCannonOk) UnloadTexture(assets.pickupCannon);
    if (assets.pickupHealthOk) UnloadTexture(assets.pickupHealth);
    if (assets.tilesOk) UnloadTexture(assets.tiles);
    if (assets.wallOk) UnloadTexture(assets.wall);
    if (assets.pillarOk) UnloadTexture(assets.pillar);
    if (assets.logoOk) UnloadTexture(assets.logo);
}

/* ------------------------------------------------------------------------- */
/*  Save data                                                                 */
/* ------------------------------------------------------------------------- */
static char saveFilePath[1024] = SAVE_FILE;

/* Pick a writable save location:
 *  - Windows: %APPDATA%/IRONWAVE/ironwave.sav
 *  - Linux / Flatpak: $XDG_DATA_HOME/ironwave/ironwave.sav (usually ~/.local/share/ironwave/)
 *  - Web: browser localStorage (see WebLoadSave / WebStoreSave below)
 *  - Fallback (no HOME/APPDATA): ./ironwave.sav */
static void InitSavePath(void) {
#if defined(PLATFORM_ANDROID)
    struct android_app *app = GetAndroidApp();
    if (app && app->activity && app->activity->internalDataPath) {
        snprintf(saveFilePath, sizeof(saveFilePath), "%s/ironwave.sav", app->activity->internalDataPath);
        return;
    }
#elif defined(_WIN32)
    const char *appdata = getenv("APPDATA");
    if (appdata && appdata[0]) {
        char dir[900];
        snprintf(dir, sizeof(dir), "%s/IRONWAVE", appdata);
        MakeDirectory(dir);
        snprintf(saveFilePath, sizeof(saveFilePath), "%s/ironwave.sav", dir);
        return;
    }
#elif !defined(PLATFORM_WEB)
    const char *xdg = getenv("XDG_DATA_HOME");
    const char *home = getenv("HOME");
    char dir[900];
    if (xdg && xdg[0]) snprintf(dir, sizeof(dir), "%s/ironwave", xdg);
    else if (home && home[0]) snprintf(dir, sizeof(dir), "%s/.local/share/ironwave", home);
    else dir[0] = '\0';
    if (dir[0]) {
        MakeDirectory(dir);
        snprintf(saveFilePath, sizeof(saveFilePath), "%s/ironwave.sav", dir);
        return;
    }
#endif
    snprintf(saveFilePath, sizeof(saveFilePath), "%s", SAVE_FILE);
}

/* ------------------------------------------------------------------------- */
/*  Native aim-mode settings persistence (ironwave_aim.cfg)                   */
/* ------------------------------------------------------------------------- */
#if !defined(PLATFORM_WEB)
static char aimConfigPath[1024] = "ironwave_aim.cfg";
static void InitAimConfigPath(void) {
#if defined(PLATFORM_ANDROID)
    struct android_app *app = GetAndroidApp();
    if (app && app->activity && app->activity->internalDataPath) {
        snprintf(aimConfigPath, sizeof(aimConfigPath), "%s/ironwave_aim.cfg", app->activity->internalDataPath);
        return;
    }
#endif
    /* Native desktop: same user data directory as ironwave.sav (derived from saveFilePath). */
    const char *sep = strrchr(saveFilePath, '/');
    const char *sep2 = strrchr(saveFilePath, '\\');
    if (sep2 && (!sep || sep2 > sep)) sep = sep2;
    if (sep) {
        size_t len = (size_t)(sep - saveFilePath);
        if (len > sizeof(aimConfigPath) - 19) len = sizeof(aimConfigPath) - 19;
        memcpy(aimConfigPath, saveFilePath, len);
        aimConfigPath[len] = '\0';
        strncat(aimConfigPath, "/ironwave_aim.cfg", sizeof(aimConfigPath) - len - 1);
    } else {
        snprintf(aimConfigPath, sizeof(aimConfigPath), "%s", "ironwave_aim.cfg");
    }
}
static const char *AimModeLogName(void) {
#if defined(PLATFORM_ANDROID)
    return nativeAimMode ? "manual" : "auto";
#else
    return nativeAimMode ? "manual" : "automatic";
#endif
}
static void LoadAimMode(void) {
#if defined(PLATFORM_ANDROID)
    nativeAimMode = 0; /* Android default: automatic aim */
#else
    nativeAimMode = 1; /* Native desktop default: manual mouse aim + hold-click fire */
#endif
    FILE *f = fopen(aimConfigPath, "rb");
    if (!f) {
        TraceLog(LOG_INFO, "IRONWAVE: aim mode default %s", AimModeLogName());
        return;
    }
    char buf[32];
    memset(buf, 0, sizeof(buf));
    size_t n = fread(buf, 1, sizeof(buf) - 1, f);
    fclose(f);
    if (n > 0 && strstr(buf, "manual")) nativeAimMode = 1;
    else if (n > 0 && (strstr(buf, "auto") || strstr(buf, "automatic"))) nativeAimMode = 0;
    TraceLog(LOG_INFO, "IRONWAVE: aim mode loaded -> %s", AimModeLogName());
}
static void SaveAimMode(void) {
    FILE *f = fopen(aimConfigPath, "wb");
    if (!f) {
        TraceLog(LOG_WARNING, "IRONWAVE: failed to save aim mode to %s", aimConfigPath);
        return;
    }
    fprintf(f, "%s\n", nativeAimMode ? "manual" : "auto");
    fclose(f);
    TraceLog(LOG_INFO, "IRONWAVE: aim mode saved -> %s", AimModeLogName());
}
static void SetAimMode(int mode) {
    mode = mode ? 1 : 0;
    if (mode == nativeAimMode) return;
    nativeAimMode = mode;
    SaveAimMode();
}
#endif /* !PLATFORM_WEB */

#if defined(PLATFORM_WEB)
EM_JS(int, WebLoadSave, (char *buf, int maxLen), {
    try {
        var s = localStorage.getItem('ironwave_save_v1');
        if (!s) return 0;
        var arr = JSON.parse(s);
        if (!arr || arr.length > maxLen) return 0;
        for (var i = 0; i < arr.length; i++) HEAPU8[buf + i] = arr[i] & 255;
        return arr.length;
    } catch (e) { return 0; }
});
EM_JS(void, WebStoreSave, (const char *buf, int len), {
    try {
        var arr = [];
        for (var i = 0; i < len; i++) arr.push(HEAPU8[buf + i]);
        localStorage.setItem('ironwave_save_v1', JSON.stringify(arr));
    } catch (e) {}
});
#endif

static void LoadSave(void) {
#if defined(PLATFORM_WEB)
    SaveData d;
    if (WebLoadSave((char *)&d, (int)sizeof(d)) == (int)sizeof(d) && d.magic == SAVE_MAGIC) {
        saveData = d;
        if (saveData.highScore < 0) saveData.highScore = 0;
        if (saveData.bestWave < 0) saveData.bestWave = 0;
    }
#else
    FILE *f = fopen(saveFilePath, "rb");
    if (!f) return;
    SaveData d;
    if (fread(&d, sizeof(d), 1, f) == 1 && d.magic == SAVE_MAGIC) {
        saveData = d;
        if (saveData.highScore < 0) saveData.highScore = 0;
        if (saveData.bestWave < 0) saveData.bestWave = 0;
    }
    fclose(f);
#endif
}

static void SaveGameData(void) {
    saveData.magic = SAVE_MAGIC;
#if defined(PLATFORM_WEB)
    WebStoreSave((const char *)&saveData, (int)sizeof(saveData));
#else
    FILE *f = fopen(saveFilePath, "wb");
    if (!f) return;
    fwrite(&saveData, sizeof(saveData), 1, f);
    fclose(f);
#endif
}

/* ------------------------------------------------------------------------- */
/*  Player derived stats                                                      */
/* ------------------------------------------------------------------------- */
static int PlayerMaxHp(void) { return 100 + 25 * player.upgrade[UP_MAXHP]; }
static float PlayerDamageMult(void) { return 1.0f + 0.20f * (float)player.upgrade[UP_DAMAGE]; }
static float PlayerFireRateMult(void) { return 1.0f + 0.15f * (float)player.upgrade[UP_FIRERATE]; }
static int PlayerMultishot(void) { return player.upgrade[UP_MULTISHOT]; }
static int PlayerPierceBonus(void) { return player.upgrade[UP_PIERCE]; }
static float PlayerCritChance(void) { return 0.10f * (float)player.upgrade[UP_CRIT]; }
static float PlayerMoveSpeed(void) { return 135.0f * (1.0f + 0.10f * (float)player.upgrade[UP_SPEED]); }
static float PlayerDashCooldown(void) { return 1.10f * powf(0.85f, (float)player.upgrade[UP_DASH]); }
static float PlayerMagnetRadius(void) { return 58.0f * (1.0f + 0.40f * (float)player.upgrade[UP_MAGNET]); }
static float PlayerScrapMult(void) { return 1.0f + 0.10f * (float)player.upgrade[UP_MAGNET]; }
static float PlayerLifestealChance(void) { return 0.06f * (float)player.upgrade[UP_LIFESTEAL]; }
static float PlayerExplosiveChance(void) { return 0.12f * (float)player.upgrade[UP_EXPLOSIVE]; }
static float PlayerRegenPerSec(void) { return 0.5f * (float)player.upgrade[UP_REGEN]; }
static float PlayerBulletSpeedMult(void) { return 1.0f + 0.20f * (float)player.upgrade[UP_VELOCITY]; }

/* ------------------------------------------------------------------------- */
/*  World collision                                                           */
/* ------------------------------------------------------------------------- */
static void ResolveCircleWorld(Vector2 *pos, float radius) {
    float minX = WALL_T + radius, maxX = WORLD_W - WALL_T - radius;
    float minY = WALL_T + radius, maxY = WORLD_H - WALL_T - radius;
    if (pos->x < minX) pos->x = minX;
    if (pos->x > maxX) pos->x = maxX;
    if (pos->y < minY) pos->y = minY;
    if (pos->y > maxY) pos->y = maxY;
    for (int i = 0; i < PILLAR_COUNT; ++i) {
        float dx = pos->x - pillars[i].pos.x, dy = pos->y - pillars[i].pos.y;
        float rr = pillars[i].radius + radius;
        float d2 = dx * dx + dy * dy;
        if (d2 < rr * rr) {
            float d = sqrtf(d2);
            if (d < 0.001f) { dx = 1.0f; dy = 0.0f; d = 1.0f; }
            pos->x = pillars[i].pos.x + dx / d * rr;
            pos->y = pillars[i].pos.y + dy / d * rr;
        }
    }
    if (pos->x < minX) pos->x = minX;
    if (pos->x > maxX) pos->x = maxX;
    if (pos->y < minY) pos->y = minY;
    if (pos->y > maxY) pos->y = maxY;
}

static bool BlockedByWorld(Vector2 pos, float radius) {
    if (pos.x < WALL_T + radius || pos.x > WORLD_W - WALL_T - radius) return true;
    if (pos.y < WALL_T + radius || pos.y > WORLD_H - WALL_T - radius) return true;
    for (int i = 0; i < PILLAR_COUNT; ++i) {
        float rr = pillars[i].radius + radius;
        if (Dist2(pos, pillars[i].pos) < rr * rr) return true;
    }
    return false;
}

static bool ValidOpenSpot(Vector2 pos, float clearance) {
    if (pos.x < WALL_T + clearance || pos.x > WORLD_W - WALL_T - clearance) return false;
    if (pos.y < WALL_T + clearance || pos.y > WORLD_H - WALL_T - clearance) return false;
    for (int i = 0; i < PILLAR_COUNT; ++i) {
        if (Dist2(pos, pillars[i].pos) < (PILLAR_R + clearance) * (PILLAR_R + clearance)) return false;
    }
    return true;
}

static Vector2 FindOpenSpot(float clearance, float minPlayerDist, float maxPlayerDist) {
    Vector2 best = V2(WORLD_W * 0.5f, WORLD_H * 0.5f);
    for (int attempt = 0; attempt < 120; ++attempt) {
        Vector2 p = V2(RandF(WALL_T + clearance + 12, WORLD_W - WALL_T - clearance - 12),
                       RandF(WALL_T + clearance + 12, WORLD_H - WALL_T - clearance - 12));
        if (!ValidOpenSpot(p, clearance + 8)) continue;
        float dp = Dist(p, player.pos);
        if (dp < minPlayerDist) continue;
        best = p;
        if (maxPlayerDist <= 0.0f || dp <= maxPlayerDist) return p;
    }
    return best;
}

/* ------------------------------------------------------------------------- */
/*  Particles and floating text                                               */
/* ------------------------------------------------------------------------- */
static Particle *NextParticle(void) {
    static int cursor = 0;
    for (int i = 0; i < MAX_PARTICLES; ++i) {
        cursor = (cursor + 1) % MAX_PARTICLES;
        if (!particles[cursor].active) return &particles[cursor];
    }
    /* recycle oldest-ish slot */
    cursor = (cursor + 1) % MAX_PARTICLES;
    return &particles[cursor];
}

static Particle *SpawnParticle(ParticleType type, Vector2 pos, Vector2 vel, float life, float size, Color color) {
    Particle *p = NextParticle();
    p->active = true;
    p->type = type;
    p->pos = pos; p->vel = vel;
    p->life = p->maxLife = life;
    p->size = size; p->endSize = size;
    p->drag = 2.0f;
    p->rot = RandF(0.0f, 2.0f * PI);
    p->rotSpeed = RandF(-8.0f, 8.0f);
    p->color = color;
    return p;
}

static void AddRing(Vector2 pos, float r0, float r1, float life, Color color, float thickness) {
    Particle *p = SpawnParticle(PT_RING, pos, V2(0, 0), life, r0, color);
    p->endSize = r1;
    p->rot = thickness > 0 ? thickness : 1.5f; /* store line thickness in rot */
    p->rotSpeed = 0.0f;
}

static void AddBurst(Vector2 pos, int count, float smin, float smax, Color color, float lmin, float lmax, float pmin, float pmax, ParticleType type) {
    for (int i = 0; i < count; ++i) {
        Vector2 dir = RandUnit();
        float sp = RandF(smin, smax);
        Particle *p = SpawnParticle(type, pos, V2Scale(dir, sp), RandF(lmin, lmax), RandF(pmin, pmax), color);
        p->endSize = p->size;
    }
}

static void AddText(const char *text, Vector2 pos, Color color, int scale) {
    FloatText *t = &texts[textNext];
    textNext = (textNext + 1) % MAX_TEXTS;
    t->active = true;
    t->pos = pos;
    t->vel = V2(RandF(-6.0f, 6.0f), -32.0f);
    t->life = t->maxLife = scale > 1 ? 0.85f : 0.65f;
    snprintf(t->text, sizeof(t->text), "%s", text);
    t->color = color;
    t->scale = scale;
}

static void AddDamageText(float dmg, Vector2 pos, bool crit) {
    char buf[24];
    int v = (int)roundf(dmg);
    if (v < 1) v = 1;
    snprintf(buf, sizeof(buf), "%d%s", v, crit ? "!" : "");
    AddText(buf, V2(pos.x + RandF(-5, 5), pos.y - 10.0f), crit ? C_YELLOW : C_CREAM, crit ? 2 : 1);
}

static void AddToastText(const char *text, Color color) {
    AddText(text, V2(player.pos.x, player.pos.y - 24.0f), color, 1);
}

/* ------------------------------------------------------------------------- */
/*  Drops                                                                     */
/* ------------------------------------------------------------------------- */
static Drop *SpawnDrop(DropType type, Vector2 pos, Vector2 vel) {
    for (int i = 0; i < MAX_DROPS; ++i) {
        if (!drops[i].active) {
            Drop *d = &drops[i];
            memset(d, 0, sizeof(*d));
            d->active = true;
            d->type = type;
            d->pos = pos; d->vel = vel;
            d->age = 0.0f; d->life = 30.0f; d->bob = RandF(0.0f, 6.28f);
            d->angle = RandF(0.0f, 6.28f);
            d->value = 1;
            return d;
        }
    }
    return NULL;
}

static int CountActiveType(DropType type) {
    int n = 0;
    for (int i = 0; i < MAX_DROPS; ++i) if (drops[i].active && drops[i].type == type) n++;
    return n;
}

static void SpawnScrap(Vector2 pos, int count, int value, bool scatter) {
    for (int i = 0; i < count; ++i) {
        Vector2 off = RandUnit();
        off = V2Scale(off, scatter ? RandF(2.0f, 16.0f) : RandF(1.0f, 6.0f));
        Vector2 vel = scatter ? V2Scale(RandUnit(), RandF(25.0f, 85.0f)) : V2(RandF(-15, 15), RandF(-15, 15));
        Drop *d = SpawnDrop(DROP_SCRAP, V2Add(pos, off), vel);
        if (!d) return;
        d->value = value;
        d->delay = 0.28f + RandF(0.0f, 0.12f);
        d->bob = RandF(0.0f, 6.28f);
    }
}

static void SpawnHealthDrop(Vector2 pos, Vector2 vel) {
    if (CountActiveType(DROP_HEALTH) >= 5) {
        Drop *d = SpawnDrop(DROP_SCRAP, pos, vel);
        if (d) { d->value = 3; d->delay = 0.2f; }
        return;
    }
    Drop *d = SpawnDrop(DROP_HEALTH, pos, vel);
    if (d) d->delay = 0.35f;
}

static void SpawnWeaponCrateAt(WeaponType w, Vector2 pos) {
    Drop *d = SpawnDrop(DROP_WEAPON, pos, V2(0, 0));
    if (!d) return;
    d->weapon = (int)w;
    d->life = 99999.0f;
    d->delay = 0.0f;
    d->angle = RandF(0.0f, 6.28f);
}

static void SpawnWeaponCrate(WeaponType w, Vector2 around) {
    Vector2 pos = FindOpenSpot(26.0f, 0.0f, 0.0f);
    if (around.x > 0) {
        pos = V2(around.x + RandF(-28, 28), around.y + RandF(-28, 28));
        pos.x = Clampf(pos.x, WALL_T + 30, WORLD_W - WALL_T - 30);
        pos.y = Clampf(pos.y, WALL_T + 30, WORLD_H - WALL_T - 30);
        if (!ValidOpenSpot(pos, 26.0f)) pos = FindOpenSpot(26.0f, 40.0f, 0.0f);
    }
    SpawnWeaponCrateAt(w, pos);
}

static void SpawnWaveCrates(int count) {
    for (int i = 0; i < MAX_DROPS; ++i) {
        if (drops[i].active && drops[i].type == DROP_WEAPON) drops[i].active = false;
    }
    WeaponType types[4] = { WPN_SCATTER, WPN_SMG, WPN_RAIL, WPN_CANNON };
    for (int i = 3; i > 0; --i) {
        int j = RandI(0, i);
        WeaponType tmp = types[i]; types[i] = types[j]; types[j] = tmp;
    }
    int spawned = 0;
    for (int attempt = 0; attempt < 80 && spawned < count; ++attempt) {
        Vector2 pos = V2(RandF(WALL_T + 70.0f, WORLD_W - WALL_T - 70.0f), RandF(WALL_T + 70.0f, WORLD_H - WALL_T - 70.0f));
        if (!ValidOpenSpot(pos, 34.0f)) continue;
        float dp = Dist(pos, player.pos);
        if (dp < 105.0f || dp > 360.0f) continue;
        bool tooClose = false;
        for (int i = 0; i < MAX_DROPS; ++i) {
            if (drops[i].active && drops[i].type == DROP_WEAPON && Dist(drops[i].pos, pos) < 95.0f) { tooClose = true; break; }
        }
        if (tooClose) continue;
        SpawnWeaponCrateAt(types[spawned % 4], pos);
        spawned++;
    }
    while (spawned < count) {
        Vector2 pos = FindOpenSpot(30.0f, 90.0f, 0.0f);
        SpawnWeaponCrateAt(types[spawned % 4], pos);
        spawned++;
    }
}

static Drop *NearestWeaponCrate(float maxDist) {
    Drop *best = NULL;
    float bd = maxDist * maxDist;
    for (int i = 0; i < MAX_DROPS; ++i) {
        if (!drops[i].active || drops[i].type != DROP_WEAPON) continue;
        float d2 = Dist2(drops[i].pos, player.pos);
        if (d2 < bd) { bd = d2; best = &drops[i]; }
    }
    return best;
}

static void PickupWeapon(Drop *d) {
    if (!d || !d->active || d->type != DROP_WEAPON) return;
    WeaponType w = (WeaponType)d->weapon;
    player.hasSpecial = true;
    player.special = w;
    player.specialAmmo = WEAPONS[w].ammo;
    player.weapon = 1;
    d->active = false;
    AddRing(d->pos, 4.0f, 26.0f, 0.28f, WeaponColor(w), 2.0f);
    AddBurst(d->pos, 12, 30, 110, WeaponColor(w), 0.25f, 0.5f, 2.0f, 3.0f, PT_SQUARE);
    AddText(WEAPONS[w].name, V2(player.pos.x, player.pos.y - 22.0f), WeaponColor(w), 1);
    PlaySfx(SFX_PICKUP_WEAPON, 1.0f);
    cameraShake = fminf(cameraShake + 2.0f, 12.0f);
}

static void UpdateDrops(float dt) {
    if (scrapSfxCd > 0) scrapSfxCd -= dt;
    float magnetR = PlayerMagnetRadius();
    for (int i = 0; i < MAX_DROPS; ++i) {
        Drop *d = &drops[i];
        if (!d->active) continue;
        d->age += dt;
        d->bob += dt * 3.2f;

        if (d->type == DROP_SCRAP) {
            Vector2 toP = V2Sub(player.pos, d->pos);
            float dist = V2Len(toP);
            bool homing = false;
            if (d->age > d->delay && dist < magnetR + 12.0f) homing = true;
            if (homing) {
                Vector2 dir = dist > 0.001f ? V2Scale(toP, 1.0f / dist) : V2(1, 0);
                float speed = 120.0f + fmaxf(0.0f, d->age - d->delay) * 260.0f;
                d->vel = V2Scale(dir, fminf(speed, 560.0f));
            } else {
                d->vel = V2Scale(d->vel, expf(-2.6f * dt));
            }
            d->pos = V2Add(d->pos, V2Scale(d->vel, dt));
            d->pos.x = Clampf(d->pos.x, WALL_T + 3, WORLD_W - WALL_T - 3);
            d->pos.y = Clampf(d->pos.y, WALL_T + 3, WORLD_H - WALL_T - 3);

            if (dist < 9.0f) {
                int gain = (int)roundf((float)d->value * PlayerScrapMult());
                if (gain < 1) gain = 1;
                score += gain;
                scrapAll += d->value;
                d->active = false;
                SpawnParticle(PT_SPARKLE, player.pos, V2(RandF(-20, 20), RandF(-40, -15)), 0.28f, 3.0f, C_YELLOW);
                if (scrapSfxCd <= 0.0f) {
                    PlaySfxVol(SFX_PICKUP_SCRAP, RandF(0.92f, 1.22f), 0.78f);
                    scrapSfxCd = 0.045f;
                }
            }
        } else if (d->type == DROP_HEALTH) {
            d->life -= dt;
            if (d->life <= 0.0f) { d->active = false; continue; }
            d->vel = V2Scale(d->vel, expf(-3.5f * dt));
            d->pos = V2Add(d->pos, V2Scale(d->vel, dt));
            float dist = Dist(d->pos, player.pos);
            if (d->age > d->delay && player.hp < (float)PlayerMaxHp() - 0.5f) {
                if (dist < 68.0f) {
                    Vector2 dir = V2Norm(V2Sub(player.pos, d->pos));
                    d->pos = V2Add(d->pos, V2Scale(dir, (70.0f + (68.0f - dist) * 4.0f) * dt));
                }
                if (dist < 16.0f) {
                    float before = player.hp;
                    player.hp = fminf((float)PlayerMaxHp(), player.hp + 20.0f);
                    char buf[24];
                    snprintf(buf, sizeof(buf), "+%d HP", (int)roundf(player.hp - before));
                    AddText(buf, V2(player.pos.x, player.pos.y - 20.0f), C_GREEN, 1);
                    AddBurst(player.pos, 8, 20, 70, C_GREEN, 0.3f, 0.55f, 2.0f, 3.0f, PT_SQUARE);
                    PlaySfx(SFX_PICKUP_HEALTH, RandF(0.96f, 1.06f));
                    d->active = false;
                    continue;
                }
            }
            d->pos.x = Clampf(d->pos.x, WALL_T + 8, WORLD_W - WALL_T - 8);
            d->pos.y = Clampf(d->pos.y, WALL_T + 8, WORLD_H - WALL_T - 8);
        } else if (d->type == DROP_WEAPON) {
            /* static, picked up with [E] */
        }
    }
}

/* ------------------------------------------------------------------------- */
/*  Enemy tables and spawning                                                 */
/* ------------------------------------------------------------------------- */
static float EnemyHpScale(void) {
    float w = (float)(wave > 0 ? wave - 1 : 0);
    return 1.0f + 0.10f * w + 0.0085f * w * w;
}

static float EnemyDmgScale(void) {
    float w = (float)(wave > 0 ? wave - 1 : 0);
    return fminf(2.6f, 1.0f + 0.045f * w);
}

static float BaseEnemyHp(EnemyType t) {
    switch (t) {
        case EN_GRUNT: return 22.0f;
        case EN_RUNNER: return 12.0f;
        case EN_SPITTER: return 30.0f;
        case EN_SPLITTER: return 34.0f;
        case EN_BRUTE: return 140.0f;
        case EN_BOSS: return 760.0f;
        case EN_MINI: return 8.0f;
        default: return 20.0f;
    }
}
static float BaseEnemySpeed(EnemyType t) {
    switch (t) {
        case EN_GRUNT: return 52.0f;
        case EN_RUNNER: return 104.0f;
        case EN_SPITTER: return 56.0f;
        case EN_SPLITTER: return 44.0f;
        case EN_BRUTE: return 34.0f;
        case EN_BOSS: return 32.0f;
        case EN_MINI: return 94.0f;
        default: return 50.0f;
    }
}
static float BaseEnemyRadius(EnemyType t) {
    switch (t) {
        case EN_GRUNT: return 6.5f;
        case EN_RUNNER: return 6.0f;
        case EN_SPITTER: return 7.5f;
        case EN_SPLITTER: return 8.5f;
        case EN_BRUTE: return 12.5f;
        case EN_BOSS: return 22.0f;
        case EN_MINI: return 4.5f;
        default: return 7.0f;
    }
}
static float BaseEnemyDamage(EnemyType t) {
    switch (t) {
        case EN_GRUNT: return 10.0f;
        case EN_RUNNER: return 7.0f;
        case EN_SPITTER: return 8.0f;
        case EN_SPLITTER: return 8.0f;
        case EN_BRUTE: return 18.0f;
        case EN_BOSS: return 22.0f;
        case EN_MINI: return 5.0f;
        default: return 8.0f;
    }
}
static int BaseEnemyScrap(EnemyType t) {
    switch (t) {
        case EN_GRUNT: return 2;
        case EN_RUNNER: return 2;
        case EN_SPITTER: return 4;
        case EN_SPLITTER: return 4;
        case EN_BRUTE: return 10;
        case EN_BOSS: return 22;
        case EN_MINI: return 1;
        default: return 2;
    }
}
static int BaseEnemyScore(EnemyType t) {
    switch (t) {
        case EN_GRUNT: return 10;
        case EN_RUNNER: return 12;
        case EN_SPITTER: return 20;
        case EN_SPLITTER: return 18;
        case EN_BRUTE: return 50;
        case EN_BOSS: return 500;
        case EN_MINI: return 4;
        default: return 10;
    }
}

static int CountEnemies(void) {
    int n = 0;
    for (int i = 0; i < MAX_ENEMIES; ++i) if (enemies[i].active) n++;
    return n;
}
static int CountRifts(void) {
    int n = 0;
    for (int i = 0; i < MAX_RIFTS; ++i) if (rifts[i].active) n++;
    return n;
}

static Enemy *FindEnemyById(int id) {
    if (id < 0) return NULL;
    for (int i = 0; i < MAX_ENEMIES; ++i) if (enemies[i].active && enemies[i].id == id) return &enemies[i];
    return NULL;
}

static Enemy *SpawnEnemyNow(EnemyType type, Vector2 pos, bool elite) {
    Enemy *e = NULL;
    for (int i = 0; i < MAX_ENEMIES; ++i) {
        if (!enemies[i].active) { e = &enemies[i]; break; }
    }
    if (!e) return NULL;
    memset(e, 0, sizeof(*e));
    e->active = true;
    e->type = type;
    static int nextId = 1;
    e->id = nextId++;
    e->pos = pos;
    ResolveCircleWorld(&e->pos, BaseEnemyRadius(type) + 1.0f);
    e->elite = elite;
    e->radius = BaseEnemyRadius(type) * (elite ? 1.15f : 1.0f);
    e->speed = BaseEnemySpeed(type);
    e->hp = BaseEnemyHp(type) * EnemyHpScale() * (elite ? 2.2f : 1.0f);
    if (type == EN_BOSS) {
        if (bossId >= 0) {
            Enemy *old = FindEnemyById(bossId);
            if (old) old->active = false;
        }
        bossId = e->id;
        bossTier = wave / 5;
        if (bossTier < 1) bossTier = 1;
        e->hp = BaseEnemyHp(EN_BOSS) * EnemyHpScale();
        e->hp *= 1.0f + 0.05f * (float)(bossTier - 1);
        e->speed = 31.0f + 2.0f * (float)bossTier;
        e->damage = 22.0f * EnemyDmgScale();
        e->scrap = 22 + bossTier * 3;
        e->score = 500 * bossTier;
        e->aiTimer = 1.6f;
        e->aiState = 0;
        e->seed = RandF(0.0f, 6.28f);
        e->maxHp = e->hp;
        e->angle = atan2f(player.pos.y - e->pos.y, player.pos.x - e->pos.x);
        PlaySfx(SFX_BOSS_ROAR, 0.92f);
        cameraShake = fminf(cameraShake + 6.0f, 16.0f);
        return e;
    }
    e->maxHp = e->hp;
    e->damage = BaseEnemyDamage(type) * EnemyDmgScale() * (elite ? 1.25f : 1.0f);
    e->scrap = BaseEnemyScrap(type) * (elite ? 2 : 1);
    e->score = BaseEnemyScore(type) * (elite ? 3 : 1);
    e->seed = RandF(0.0f, 100.0f);
    e->angle = atan2f(player.pos.y - e->pos.y, player.pos.x - e->pos.x);
    e->fireTimer = RandF(0.9f, 2.0f);
    e->aiTimer = RandF(2.0f, 3.6f);
    e->stateTimer = 0.0f;
    e->aiState = 0;
    return e;
}

/* ------------------------------------------------------------------------- */
/*  Wave construction                                                         */
/* ------------------------------------------------------------------------- */
static void QueueAdd(EnemyType type, bool elite) {
    if (spawnQueueCount >= MAX_SPAWN_QUEUE) return;
    waveSpawnType[spawnQueueCount] = (int)type;
    waveSpawnElite[spawnQueueCount] = elite;
    spawnQueueCount++;
}

static void BuildWave(int n) {
    spawnQueueCount = 0;
    spawnQueueIndex = 0;
    bossIntroTimer = 0.0f;
    float eliteChance = (n >= 4) ? fminf(0.30f, 0.05f + 0.015f * (float)n) : 0.0f;

    if (n % 5 == 0) {
        int tier = n / 5;
        QueueAdd(EN_BOSS, false);
        int g = 4 + tier * 2;
        int r = 2 + tier;
        int s = 1 + tier;
        int br = tier >= 2 ? tier - 1 : 0;
        for (int i = 0; i < g; ++i) QueueAdd(EN_GRUNT, Rand01() < eliteChance * 0.5f);
        for (int i = 0; i < r; ++i) QueueAdd(EN_RUNNER, false);
        for (int i = 0; i < s; ++i) QueueAdd(EN_SPITTER, false);
        for (int i = 0; i < br; ++i) QueueAdd(EN_BRUTE, false);
        return;
    }

    int grunts = 5 + n;
    int runners = n >= 2 ? 2 + (n - 1) : 0;
    int spitters = n >= 3 ? 1 + (n - 1) / 2 : 0;
    int splitters = n >= 4 ? 1 + (n - 4) / 2 : 0;
    int brutes = n >= 6 ? 1 + (n - 6) / 4 : 0;

    /* Interleave the roster a little so waves don't arrive in rigid blocks. */
    int types[5] = { EN_GRUNT, EN_RUNNER, EN_SPITTER, EN_SPLITTER, EN_BRUTE };
    int counts[5] = { grunts, runners, spitters, splitters, brutes };
    bool first = true;
    while (true) {
        bool any = false;
        for (int t = 0; t < 5; ++t) {
            if (counts[t] > 0) {
                int take = (t == EN_GRUNT) ? 2 : 1;
                if (first) take = 1;
                for (int k = 0; k < take && counts[t] > 0; ++k) {
                    bool el = (Rand01() < eliteChance);
                    QueueAdd((EnemyType)types[t], el);
                    counts[t]--;
                }
                if (counts[t] > 0) any = true;
            }
        }
        first = false;
        if (!any) break;
    }
}

static bool AddRift(EnemyType type, bool elite) {
    Rift *r = NULL;
    for (int i = 0; i < MAX_RIFTS; ++i) if (!rifts[i].active) { r = &rifts[i]; break; }
    if (!r) return false;
    float clearance = type == EN_BOSS ? 44.0f : 20.0f;
    Vector2 pos = FindOpenSpot(clearance, type == EN_BOSS ? 190.0f : 130.0f, 0.0f);
    r->active = true;
    r->pos = pos;
    r->type = type;
    r->elite = elite;
    r->duration = type == EN_BOSS ? 1.35f : (elite ? 0.85f : 0.72f);
    r->timer = r->duration;
    if (type == EN_BOSS) {
        PlaySfx(SFX_BOSS_ROAR, 0.82f);
        cameraShake = fminf(cameraShake + 7.0f, 18.0f);
        AddRing(pos, 60.0f, 12.0f, 0.9f, C_ORANGE, 3.0f);
    }
    return true;
}

static void SpawnBossAdds(Enemy *boss) {
    int tier = bossTier;
    int count = 2 + tier;
    for (int i = 0; i < count; ++i) {
        EnemyType t = (i % 3 == 0) ? EN_RUNNER : ((i % 3 == 1) ? EN_GRUNT : EN_SPITTER);
        Vector2 off = V2FromAngle(2.0f * PI * ((float)i / (float)count) + RandF(0.0f, 0.6f));
        Vector2 pos = V2Add(boss->pos, V2Scale(off, RandF(52.0f, 86.0f)));
        pos.x = Clampf(pos.x, WALL_T + 24.0f, WORLD_W - WALL_T - 24.0f);
        pos.y = Clampf(pos.y, WALL_T + 24.0f, WORLD_H - WALL_T - 24.0f);
        if (!ValidOpenSpot(pos, 22.0f)) pos = boss->pos;
        Rift *r = NULL;
        for (int k = 0; k < MAX_RIFTS; ++k) if (!rifts[k].active) { r = &rifts[k]; break; }
        if (!r) break;
        r->active = true; r->pos = pos; r->type = t; r->elite = false;
        r->duration = 0.55f; r->timer = 0.55f;
    }
}

static void UpdateRifts(float dt) {
    for (int i = 0; i < MAX_RIFTS; ++i) {
        Rift *r = &rifts[i];
        if (!r->active) continue;
        r->timer -= dt;
        if (r->timer <= 0.0f) {
            Vector2 pos = r->pos;
            Enemy *e = SpawnEnemyNow(r->type, pos, r->elite);
            if (e) {
                AddRing(pos, 4.0f, BaseEnemyRadius(r->type) + 14.0f, 0.25f, r->elite ? C_YELLOW : EnemyColor(r->type), 2.0f);
                AddBurst(pos, 8, 25, 80, EnemyColor(r->type), 0.2f, 0.4f, 2.0f, 3.0f, PT_SQUARE);
            }
            r->active = false;
        }
    }
}

/* ------------------------------------------------------------------------- */
/*  Enemy damage and death                                                    */
/* ------------------------------------------------------------------------- */
static void Explode(Vector2 pos, float radius, float damage, bool fromPlayer, Color color, bool big) {
    AddRing(pos, 5.0f, radius, big ? 0.34f : 0.26f, color, big ? 3.0f : 2.0f);
    AddRing(pos, 2.0f, radius * 0.6f, 0.20f, C_CREAM, 1.5f);
    AddBurst(pos, big ? 22 : 12, 35.0f, big ? 220.0f : 160.0f, color, 0.22f, 0.52f, 2.0f, 4.0f, PT_SQUARE);
    AddBurst(pos, big ? 8 : 4, 60.0f, 200.0f, C_YELLOW, 0.15f, 0.3f, 1.0f, 2.0f, PT_STREAK);
    for (int i = 0; i < (big ? 5 : 3); ++i) {
        Particle *p = SpawnParticle(PT_SMOKE, pos, V2Scale(RandUnit(), RandF(8.0f, 35.0f)), RandF(0.35f, 0.65f), RandF(4.0f, 8.0f), RGBA(40, 36, 48, 150));
        p->endSize = p->size * 2.4f;
        p->drag = 1.8f;
    }
    cameraShake = fminf(cameraShake + (big ? 6.0f : 3.0f), 16.0f);
    PlaySfxVol(SFX_EXPLOSION, RandF(0.9f, 1.15f), big ? 0.85f : 0.55f);

    if (fromPlayer) {
        for (int i = 0; i < MAX_ENEMIES; ++i) {
            Enemy *e = &enemies[i];
            if (!e->active) continue;
            float rr = radius + e->radius * 0.7f;
            if (Dist2(e->pos, pos) <= rr * rr) {
                HurtEnemy(e, damage, pos, false, 130.0f, color, true);
            }
        }
    } else {
        if (Dist(player.pos, pos) <= radius + 5.0f) DamagePlayer(damage, pos);
    }
}

static void DropLoot(Enemy *e) {
    Color col = EnemyColor(e->type);
    (void)col;
    if (e->type == EN_BOSS) {
        int value = 2 + (bossTier >= 3 ? 1 : 0);
        SpawnScrap(e->pos, 18 + bossTier * 4, value, true);
        SpawnHealthDrop(V2Add(e->pos, V2(-20.0f, 8.0f)), V2(-35.0f, -20.0f));
        SpawnHealthDrop(V2Add(e->pos, V2(22.0f, -8.0f)), V2(35.0f, 20.0f));
        bossBonusCrate = true; /* the next wave starts with an extra supply crate */
        return;
    }
    int value = (e->elite || e->type == EN_BRUTE) ? 2 : 1;
    SpawnScrap(e->pos, e->scrap, value, true);

    float hpChance = 0.055f;
    if (e->elite) hpChance += 0.15f;
    if (e->type == EN_BRUTE) hpChance += 0.34f;
    if (Rand01() < hpChance) {
        Vector2 off = V2Scale(RandUnit(), RandF(4.0f, 18.0f));
        SpawnHealthDrop(V2Add(e->pos, off), V2Scale(RandUnit(), RandF(20.0f, 60.0f)));
    }
}

static void HurtEnemy(Enemy *e, float dmg, Vector2 hitPos, bool crit, float knockback, Color sparkColor, bool allowLifesteal) {
    if (!e->active) return;
    e->hp -= dmg;
    e->hitFlash = 0.09f;
    Vector2 push = V2Sub(e->pos, hitPos);
    if (V2Len(push) < 0.001f) push = RandUnit();
    float kb = knockback;
    if (e->type == EN_BOSS) kb *= 0.12f;
    else if (e->type == EN_BRUTE) kb *= 0.45f;
    else if (e->type == EN_SPLITTER) kb *= 0.7f;
    e->knock = V2Add(e->knock, V2Scale(V2Norm(push), kb * 3.2f));
    AddDamageText(dmg, e->pos, crit);
    AddBurst(hitPos, (e->type == EN_BOSS || e->type == EN_BRUTE) ? 3 : 2, 30.0f, 130.0f, sparkColor, 0.12f, 0.28f, 1.5f, 2.5f, PT_STREAK);
    if (hitSfxCd <= 0.0f) {
        PlaySfxVol(SFX_HIT, RandF(0.9f, 1.2f), (e->type == EN_BOSS) ? 0.8f : 1.0f);
        hitSfxCd = 0.04f;
    }
    if (allowLifesteal && player.hp < (float)PlayerMaxHp() - 0.5f && Rand01() < PlayerLifestealChance()) {
        player.hp = fminf((float)PlayerMaxHp(), player.hp + 3.0f);
        AddText("+3", V2(player.pos.x + RandF(-8, 8), player.pos.y - 16.0f), C_GREEN, 1);
        SpawnParticle(PT_SPARKLE, player.pos, V2(0, -30), 0.35f, 4.0f, C_GREEN);
    }
    if (e->hp <= 0.0f) KillEnemy(e);
}

static void KillEnemy(Enemy *e) {
    if (!e->active) return;
    EnemyType type = e->type;
    Vector2 pos = e->pos;
    Color col = EnemyColor(type);
    bool elite = e->elite;
    int gainedScore = e->score;
    int scraps = e->scrap;

    e->active = false;
    kills++;
    score += gainedScore;

    if (type == EN_BOSS) {
        if (bossId == e->id) bossId = -1;
        cameraShake = 18.0f;
        screenFlash = 0.30f;
        screenFlashColor = C_CREAM;
        PlaySfxVol(SFX_BOSS_DIE, 1.0f, 1.0f);
        for (int i = 0; i < 9; ++i) {
            Vector2 off = V2(RandF(-44, 44), RandF(-44, 44));
            Vector2 p = V2Add(pos, off);
            AddRing(p, 3.0f, RandF(22.0f, 46.0f), RandF(0.25f, 0.55f), (i % 2) ? C_ORANGE : C_YELLOW, 2.5f);
            AddBurst(p, 10, 40, 230, (i % 2) ? C_ORANGE : C_YELLOW, 0.25f, 0.6f, 2.0f, 4.5f, PT_SQUARE);
        }
        for (int i = 0; i < 14; ++i) {
            Particle *p = SpawnParticle(PT_SMOKE, V2Add(pos, V2(RandF(-30, 30), RandF(-30, 30))),
                                        V2Scale(RandUnit(), RandF(10, 45)), RandF(0.5f, 1.0f), RandF(5.0f, 11.0f), RGBA(46, 40, 50, 170));
            p->endSize = p->size * 2.6f;
            p->drag = 1.5f;
        }
        AddText("FOREMAN SCRAPPED!", V2(pos.x, pos.y - 30.0f), C_YELLOW, 2);
        DropLoot(e);
        if (waveSpawnType[0] == EN_BOSS) SetMusicTrack(MUS_BATTLE);
        TraceLog(LOG_INFO, "IRONWAVE: boss defeated on wave %d (score %d)", wave, score);
        return;
    }

    AddBurst(pos, elite ? 18 : 11, 30.0f, 160.0f, col, 0.2f, 0.5f, 2.0f, 3.5f, PT_SQUARE);
    AddBurst(pos, 4, 50.0f, 140.0f, C_CREAM, 0.12f, 0.25f, 1.2f, 2.0f, PT_STREAK);
    AddRing(pos, 3.0f, (type == EN_BRUTE ? 34.0f : 14.0f) + (elite ? 6.0f : 0.0f), 0.22f, col, 1.5f);
    PlaySfxVol(SFX_ENEMY_DIE, RandF(0.88f, 1.18f), 0.9f);
    if (type == EN_BRUTE) {
        cameraShake = fminf(cameraShake + 4.0f, 16.0f);
        PlaySfxVol(SFX_EXPLOSION, RandF(0.85f, 1.0f), 0.5f);
    }
    (void)scraps;

    DropLoot(e);

    if (type == EN_SPLITTER) {
        for (int k = 0; k < 2; ++k) {
            float ang = RandF(0.0f, 2.0f * PI);
            Vector2 mp = V2Add(pos, V2Scale(V2FromAngle(ang), 9.0f));
            Enemy *m = SpawnEnemyNow(EN_MINI, mp, false);
            if (m) {
                m->knock = V2Scale(V2FromAngle(ang), RandF(110.0f, 170.0f));
                AddRing(mp, 2.0f, 12.0f, 0.2f, EnemyColor(EN_MINI), 1.5f);
            }
        }
    }
}

/* ------------------------------------------------------------------------- */
/*  Player damage and death                                                   */
/* ------------------------------------------------------------------------- */
static void SaveRunBest(void) {
    newHighScore = score > saveData.highScore;
    if (newHighScore) saveData.highScore = score;
    int reached = wave > 0 ? wave : 1;
    if (reached > saveData.bestWave) saveData.bestWave = reached;
    saveData.totalRuns++;
    saveData.totalKills += kills;
    SaveGameData();
}

static void Die(void) {
    if (playerDeadHandled) return;
    playerDeadHandled = true;
    player.hp = 0.0f;
    gameState = ST_GAMEOVER;
    stateTime = 0.0f;
    gameOverTimer = 0.0f;
    ShowCursor();
    SaveRunBest();
    SetMusicTrack(-1);
    PlaySfx(SFX_GAME_OVER, 1.0f);
    PlaySfxVol(SFX_EXPLOSION, 0.8f, 0.9f);
    AddRing(player.pos, 5.0f, 58.0f, 0.55f, C_ORANGE, 3.0f);
    AddBurst(player.pos, 28, 40.0f, 240.0f, C_AMBER, 0.3f, 0.8f, 2.0f, 4.5f, PT_SQUARE);
    AddBurst(player.pos, 12, 50.0f, 210.0f, C_CYAN, 0.25f, 0.6f, 2.0f, 3.0f, PT_STREAK);
    for (int i = 0; i < 7; ++i) {
        Particle *p = SpawnParticle(PT_SMOKE, V2Add(player.pos, V2(RandF(-8, 8), RandF(-8, 8))),
                                    V2Scale(RandUnit(), RandF(8, 30)), RandF(0.4f, 0.8f), RandF(4.0f, 8.0f), RGBA(40, 36, 48, 160));
        p->endSize = p->size * 2.4f;
    }
    screenFlash = 0.45f;
    screenFlashColor = C_RED;
    cameraShake = 14.0f;
    TraceLog(LOG_INFO, "IRONWAVE: run ended wave=%d score=%d kills=%d time=%.1f", wave, score, kills, runTime);
}

static void DamagePlayer(float dmg, Vector2 sourcePos) {
    if (gameState != ST_PLAYING || player.invuln > 0.0f || playerDeadHandled) return;
    if (bot.god) {
        player.invuln = 0.25f;
        return;
    }
    player.hp -= dmg;
    player.invuln = 0.80f;
    player.hitFlash = 0.25f;
    player.knock = V2Add(player.knock, V2Scale(V2Norm(V2Sub(player.pos, sourcePos)), 190.0f));
    cameraShake = fminf(cameraShake + 6.0f, 16.0f);
    screenFlash = 0.30f;
    screenFlashColor = C_RED;
    screenBleed = 0.0f;
    AddText(TextFormat("-%d", (int)roundf(dmg)), V2(player.pos.x + RandF(-5, 5), player.pos.y - 18.0f), C_RED, 1);
    AddBurst(player.pos, 10, 30.0f, 140.0f, C_RED, 0.2f, 0.45f, 2.0f, 3.5f, PT_SQUARE);
    PlaySfx(SFX_PLAYER_HURT, RandF(0.92f, 1.06f));
    if (player.hp <= 0.0f) {
        player.hp = 0.0f;
        Die();
    }
}

/* ------------------------------------------------------------------------- */
/*  Bullets                                                                   */
/* ------------------------------------------------------------------------- */
static Bullet *SpawnBullet(void) {
    for (int i = 0; i < MAX_BULLETS; ++i) {
        if (!bullets[i].active) {
            Bullet *b = &bullets[i];
            memset(b, 0, sizeof(*b));
            b->active = true;
            b->weapon = -1;
            return b;
        }
    }
    return NULL;
}

static void SpawnEnemyBullet(Vector2 pos, Vector2 vel, float radius, float damage, Color color) {
    Bullet *b = SpawnBullet();
    if (!b) return;
    b->fromPlayer = false;
    b->pos = pos;
    b->vel = vel;
    b->radius = radius;
    b->damage = damage;
    b->life = 4.0f;
    b->maxLife = 4.0f;
    b->weapon = -1;
    b->color = color;
}

static void FireEnemyBullet(Enemy *e, Vector2 target, float speed, float radius, float damage, Color color) {
    Vector2 dir = V2Norm(V2Sub(target, e->pos));
    Vector2 start = V2Add(e->pos, V2Scale(dir, e->radius + 4.0f));
    SpawnEnemyBullet(start, V2Scale(dir, speed), radius, damage, color);
}

static void FireWeapon(void) {
    WeaponType wt = (player.weapon == 1 && player.hasSpecial) ? player.special : WPN_PISTOL;
    const WeaponDef *wd = &WEAPONS[wt];
    float rate = wd->fireRate * PlayerFireRateMult();
    player.fireCd = 1.0f / rate;

    int total = wd->pellets + PlayerMultishot();
    Color shotColor = WeaponColor(wt);
    float spread = wd->spread;
    if (wd->pellets == 1) spread += 0.105f * (float)PlayerMultishot();
    float baseAim = player.aimAngle;
    Vector2 aimDir = V2FromAngle(baseAim);
    Vector2 muzzle = V2Add(player.pos, V2Scale(aimDir, 13.0f));

    for (int i = 0; i < total; ++i) {
        float off;
        if (total == 1) {
            off = RandF(-1.0f, 1.0f) * spread * 0.5f;
        } else {
            off = Lerpf(-spread, spread, (float)i / (float)(total - 1));
            off += RandF(-1.0f, 1.0f) * spread * (wd->pellets > 1 ? 0.10f : 0.35f);
        }
        float a = baseAim + off;
        Vector2 dir = V2FromAngle(a);
        bool crit = Rand01() < PlayerCritChance();
        float baseDmg = wd->damage * PlayerDamageMult();
        float dmg = baseDmg * (crit ? 2.0f : 1.0f);
        bool explosive = (wt == WPN_CANNON) || (Rand01() < PlayerExplosiveChance());

        Bullet *b = SpawnBullet();
        if (!b) break;
        b->fromPlayer = true;
        b->pos = V2Add(player.pos, V2Scale(dir, 11.0f));
        float sp = wd->speed * PlayerBulletSpeedMult();
        if (wd->pellets > 1) sp *= RandF(0.88f, 1.08f);
        b->vel = V2Scale(dir, sp);
        b->radius = wd->bulletRadius;
        b->damage = dmg;
        b->life = b->maxLife = wd->life;
        b->knockback = wd->knockback;
        b->pierce = wd->pierce + PlayerPierceBonus();
        b->explosive = explosive;
        b->crit = crit;
        b->weapon = (int)wt;
        b->color = WeaponColor(wt);
        if (wt == WPN_CANNON) {
            b->explodeRadius = 36.0f + 4.0f * (float)player.upgrade[UP_EXPLOSIVE];
            b->explodeDamage = 34.0f * PlayerDamageMult();
        } else if (explosive) {
            b->explodeRadius = 22.0f + 5.0f * (float)player.upgrade[UP_EXPLOSIVE];
            b->explodeDamage = dmg * 0.70f;
        }
    }

    /* visual & audio feedback */
    player.muzzle = muzzle;
    player.muzzleFlash = 0.065f;
    player.recoil = wd->recoilVis;
    cameraShake = fminf(cameraShake + wd->shake * 0.55f + (wd->shake > 2.0f ? 1.2f : 0.0f), 12.0f);
    int sparks = wd->pellets > 1 ? 6 : (wt == WPN_CANNON ? 5 : 3);
    for (int i = 0; i < sparks; ++i) {
        float sa = baseAim + RandF(-1.0f, 1.0f) * (wd->pellets > 1 ? 0.5f : 0.28f);
        Particle *p = SpawnParticle(PT_STREAK, muzzle, V2Scale(V2FromAngle(sa), RandF(70.0f, 190.0f)), RandF(0.08f, 0.18f), RandF(1.4f, 2.4f), shotColor);
        (void)p;
    }
    if (wt != WPN_RAIL && wt != WPN_CANNON) {
        Vector2 perp = V2Perp(aimDir);
        Vector2 cv = V2Add(V2Scale(perp, RandSign() * RandF(28.0f, 55.0f)), V2Scale(aimDir, RandF(-12.0f, 6.0f)));
        Particle *casing = SpawnParticle(PT_POLYGON, V2Add(player.pos, V2Scale(aimDir, 3.0f)), cv, 0.38f, 2.0f, RGB(232, 190, 92));
        casing->drag = 2.8f;
    }
    PlaySfxVol(wd->sfx, RandF(0.95f, 1.05f), 1.0f);

    if (wt != WPN_PISTOL) {
        player.specialAmmo--;
        if (player.specialAmmo <= 0) {
            player.specialAmmo = 0;
            player.hasSpecial = false;
            player.weapon = WPN_PISTOL;
            AddText("OUT OF AMMO!", V2(player.pos.x, player.pos.y - 24.0f), C_ORANGE, 1);
            PlaySfx(SFX_EMPTY, 1.0f);
        }
    }
}

static void UpdateBullets(float dt) {
    for (int i = 0; i < MAX_BULLETS; ++i) {
        Bullet *b = &bullets[i];
        if (!b->active) continue;
        b->pos = V2Add(b->pos, V2Scale(b->vel, dt));
        b->life -= dt;

        if (b->life <= 0.0f || b->pos.x < -20 || b->pos.x > WORLD_W + 20 || b->pos.y < -20 || b->pos.y > WORLD_H + 20) {
            if (b->fromPlayer && b->explosive && b->weapon == WPN_CANNON) {
                Explode(b->pos, b->explodeRadius, b->explodeDamage, true, b->color, true);
            }
            b->active = false;
            continue;
        }
        if (BlockedByWorld(b->pos, b->radius)) {
            if (b->fromPlayer && b->explosive) {
                Explode(b->pos, b->explodeRadius, b->explodeDamage, true, b->color, b->weapon == WPN_CANNON);
            } else {
                AddBurst(b->pos, 3, 20.0f, 90.0f, b->fromPlayer ? b->color : C_ORANGE, 0.1f, 0.22f, 1.5f, 2.2f, PT_STREAK);
            }
            b->active = false;
            continue;
        }

        if (b->fromPlayer) {
            for (int j = 0; j < MAX_ENEMIES && b->active; ++j) {
                Enemy *e = &enemies[j];
                if (!e->active) continue;
                bool alreadyHit = false;
                for (int h = 0; h < b->hitCount; ++h) if (b->hits[h] == e->id) { alreadyHit = true; break; }
                if (alreadyHit) continue;
                float rr = b->radius + e->radius;
                if (Dist2(e->pos, b->pos) > rr * rr) continue;

                HurtEnemy(e, b->damage, b->pos, b->crit, b->knockback, b->color, true);
                if (b->explosive) {
                    Explode(b->pos, b->explodeRadius, b->explodeDamage, true, b->color, b->weapon == WPN_CANNON);
                    b->active = false;
                    break;
                }
                if (b->pierce > 0 && b->hitCount < MAX_BOSS_HITS) {
                    b->hits[b->hitCount++] = e->id;
                    b->pierce--;
                } else {
                    b->active = false;
                    break;
                }
            }
        } else {
            float rr = b->radius + 5.5f;
            if (player.invuln <= 0.0f && Dist2(player.pos, b->pos) <= rr * rr) {
                DamagePlayer(b->damage, V2Sub(b->pos, b->vel));
                if (b->active) {
                    AddBurst(b->pos, 5, 25.0f, 100.0f, b->color, 0.12f, 0.25f, 1.5f, 2.5f, PT_STREAK);
                    b->active = false;
                }
            }
        }
    }
}

/* ------------------------------------------------------------------------- */
/*  Enemy AI                                                                  */
/* ------------------------------------------------------------------------- */
static void UpdateEnemySpitter(Enemy *e, Vector2 toPlayer, float dist, float dt, float timeAlive) {
    Vector2 dir = dist > 0.001f ? V2Scale(toPlayer, 1.0f / dist) : V2(1, 0);
    Vector2 perp = V2Perp(dir);
    float strafeSign = (e->seed > 50.0f) ? 1.0f : -1.0f;
    if (e->aiState == 1) {
        /* winding up a shot */
        e->stateTimer -= dt;
        e->vel = V2(0, 0);
        if (e->stateTimer <= 0.0f) {
            float dmg = 9.0f * EnemyDmgScale() * (e->elite ? 1.25f : 1.0f);
            float bspeed = 132.0f + fminf(34.0f, (float)wave * 0.9f);
            if (e->elite) {
                Vector2 base = V2Norm(toPlayer);
                for (int k = -1; k <= 1; ++k) {
                    Vector2 d2 = V2FromAngle(atan2f(base.y, base.x) + (float)k * 0.22f);
                    Vector2 start = V2Add(e->pos, V2Scale(d2, e->radius + 3.0f));
                    SpawnEnemyBullet(start, V2Scale(d2, bspeed), 3.0f, dmg, EnemyColor(e->type));
                }
            } else {
                FireEnemyBullet(e, player.pos, bspeed, 3.2f, dmg, EnemyColor(e->type));
            }
            PlaySfxVol(SFX_EMPTY, 1.35f, 0.45f);
            AddRing(e->pos, 3.0f, 10.0f, 0.18f, EnemyColor(e->type), 1.5f);
            e->aiState = 0;
            e->fireTimer = fmaxf(1.25f, 2.05f - (float)wave * 0.035f) + RandF(0.0f, 0.5f);
        }
        return;
    }
    e->fireTimer -= dt;
    float radial = 0.0f;
    if (dist < 125.0f) radial = -1.0f;
    else if (dist > 210.0f) radial = 1.0f;
    Vector2 move = V2Add(V2Scale(dir, radial), V2Scale(perp, strafeSign * 0.75f));
    if (V2Len(move) > 0.01f) move = V2Norm(move);
    e->vel = V2Scale(move, e->speed * (1.0f + 0.1f * sinf(timeAlive * 2.0f + e->seed)));
    if (e->fireTimer <= 0.0f && dist < 330.0f) {
        e->aiState = 1;
        e->stateTimer = 0.42f;
        e->vel = V2(0, 0);
    }
}

static void UpdateEnemyBrute(Enemy *e, Vector2 toPlayer, float dist, float dt, float timeAlive) {
    Vector2 dir = dist > 0.001f ? V2Scale(toPlayer, 1.0f / dist) : V2(1, 0);
    if (e->aiState == 0) {
        e->vel = V2Scale(dir, e->speed);
        e->aiTimer -= dt;
        e->angle = ApproachAngle(e->angle, atan2f(dir.y, dir.x), 5.0f, dt);
        if (e->aiTimer <= 0.0f && dist < 340.0f && dist > 36.0f) {
            e->aiState = 1;
            e->stateTimer = e->elite ? 0.52f : 0.68f;
            e->vel = V2(0, 0);
            PlaySfxVol(SFX_WAVE_START, 1.55f, 0.35f);
        }
    } else if (e->aiState == 1) {
        e->stateTimer -= dt;
        e->vel = V2(0, 0);
        e->angle = ApproachAngle(e->angle, atan2f(dir.y, dir.x), 6.0f, dt);
        if (e->stateTimer <= 0.0f) {
            e->aiState = 2;
            e->stateTimer = 0.55f;
            e->chargeDir = dir;
            e->contactCd = 0.0f;
            PlaySfxVol(SFX_DASH, 0.65f, 0.8f);
        }
    } else {
        e->stateTimer -= dt;
        e->vel = V2Scale(e->chargeDir, e->speed * 5.2f);
        if (Rand01() < dt * 30.0f) {
            SpawnParticle(PT_SMOKE, V2Add(e->pos, V2(RandF(-6, 6), RandF(-6, 6))), V2Scale(e->chargeDir, -RandF(10, 25)), 0.35f, RandF(3.0f, 5.0f), RGBA(90, 96, 112, 120));
        }
        if (e->stateTimer <= 0.0f) {
            e->aiState = 0;
            e->aiTimer = RandF(2.8f, 3.8f);
            e->vel = V2(0, 0);
            AddRing(e->pos, 4.0f, 18.0f, 0.2f, EnemyColor(e->type), 1.5f);
        }
    }
    (void)timeAlive;
}

static void UpdateEnemyBoss(Enemy *e, Vector2 toPlayer, float dist, float dt, float timeAlive) {
    Vector2 dir = dist > 0.001f ? V2Scale(toPlayer, 1.0f / dist) : V2(1, 0);
    float enrageMult = e->enraged ? 0.72f : 1.0f;
    float speedMult = e->enraged ? 1.30f : 1.0f;

    if (!e->didEnrage && e->hp < e->maxHp * 0.5f) {
        e->didEnrage = true;
        e->enraged = true;
        e->aiState = 0;
        e->stateTimer = 0.0f;
        e->aiTimer = 0.55f;
        e->contactCd = 0.0f;
        e->knock = V2(0, 0);
        AddRing(e->pos, 10.0f, 130.0f, 0.5f, C_ORANGE, 4.0f);
        AddRing(e->pos, 10.0f, 90.0f, 0.4f, C_YELLOW, 2.0f);
        AddBurst(e->pos, 26, 50.0f, 240.0f, C_ORANGE, 0.25f, 0.65f, 2.0f, 4.0f, PT_SQUARE);
        AddText("OVERDRIVE!", V2(e->pos.x, e->pos.y - 36.0f), C_ORANGE, 2);
        PlaySfx(SFX_BOSS_ROAR, 1.05f);
        cameraShake = fminf(cameraShake + 9.0f, 18.0f);
        SpawnBossAdds(e);
    }

    if (e->aiState == 0) {
        /* advancing / repositioning */
        if (dist > 95.0f) {
            float weave = sinf(timeAlive * 0.8f + e->seed) * 0.35f;
            Vector2 moveDir = V2FromAngle(atan2f(dir.y, dir.x) + weave);
            e->vel = V2Scale(moveDir, e->speed * speedMult);
        } else {
            e->vel = V2Scale(V2Perp(dir), e->speed * 0.6f * speedMult * ((e->seed > 50.0f) ? 1.0f : -1.0f));
        }
        e->angle = ApproachAngle(e->angle, atan2f(dir.y, dir.x), 3.5f, dt);
        e->aiTimer -= dt;
        if (e->aiTimer <= 0.0f) {
            /* Rotate through a predictable attack pattern. Tier 1 bosses have no summon;
               from tier 2 onward the Foreman calls in reinforcements. */
            static const int seqT1[6] = { 1, 2, 3, 1, 2, 3 };
            static const int seqT2[8] = { 1, 2, 3, 4, 1, 2, 3, 4 };
            int choice;
            if (bossTier >= 2) choice = seqT2[e->attackCounter % 8];
            else choice = seqT1[e->attackCounter % 6];
            e->attackCounter++;
            if (choice == 4) {
                e->aiState = 5;                 /* summon windup */
                e->stateTimer = 0.90f * enrageMult;
                PlaySfxVol(SFX_BOSS_ROAR, 1.15f, 0.5f);
            } else {
                e->aiState = choice;            /* 1 = radial, 2 = fan, 3 = charge windup */
                e->stateTimer = (choice == 1) ? 0.72f : (choice == 2) ? 0.62f : 0.74f;
                e->stateTimer *= enrageMult;
                if (choice == 3) PlaySfxVol(SFX_BOSS_ROAR, 1.3f, 0.55f);
            }
            e->chargeDir = dir;
            e->vel = V2(0, 0);
        }
    } else if (e->aiState == 1) {
        /* radial burst windup */
        e->stateTimer -= dt;
        e->vel = V2(0, 0);
        e->angle = ApproachAngle(e->angle, atan2f(dir.y, dir.x), 4.0f, dt);
        if (e->stateTimer <= 0.0f) {
            int n = 12 + bossTier * 2 + (e->enraged ? 4 : 0);
            if (n > 26) n = 26;
            float dmg = 10.0f * EnemyDmgScale();
            float bspeed = 118.0f + fminf(45.0f, (float)wave * 1.4f) + (e->enraged ? 18.0f : 0.0f);
            float base = RandF(0.0f, 2.0f * PI);
            for (int k = 0; k < n; ++k) {
                float a = base + (float)k * (2.0f * PI / (float)n);
                Vector2 d2 = V2FromAngle(a);
                Vector2 start = V2Add(e->pos, V2Scale(d2, e->radius - 3.0f));
                SpawnEnemyBullet(start, V2Scale(d2, bspeed), 3.6f, dmg, C_ORANGE);
            }
            if (e->enraged) {
                int n2 = n / 2;
                float off = base + PI / (float)n2;
                for (int k = 0; k < n2; ++k) {
                    float a = off + (float)k * (2.0f * PI / (float)n2);
                    Vector2 d2 = V2FromAngle(a);
                    Vector2 start = V2Add(e->pos, V2Scale(d2, e->radius - 3.0f));
                    SpawnEnemyBullet(start, V2Scale(d2, bspeed * 0.72f), 3.2f, dmg, C_YELLOW);
                }
            }
            PlaySfxVol(SFX_SHOOT_CANNON, 0.62f, 1.0f);
            AddRing(e->pos, 10.0f, 58.0f, 0.3f, C_ORANGE, 2.5f);
            cameraShake = fminf(cameraShake + 4.0f, 16.0f);
            e->aiState = 0;
            e->aiTimer = RandF(1.25f, 1.65f) * enrageMult;
        }
    } else if (e->aiState == 2) {
        /* aimed fan windup */
        e->stateTimer -= dt;
        e->vel = V2(0, 0);
        e->angle = ApproachAngle(e->angle, atan2f(dir.y, dir.x), 5.0f, dt);
        if (e->stateTimer <= 0.0f) {
            int fan = 5 + (e->enraged ? 2 : 0);
            float step = 0.15f;
            float base = atan2f(dir.y, dir.x);
            float dmg = 9.0f * EnemyDmgScale();
            float bspeed = 155.0f + fminf(40.0f, (float)wave * 1.0f) + (e->enraged ? 20.0f : 0.0f);
            for (int k = 0; k < fan; ++k) {
                float a = base + ((float)k - (float)(fan - 1) * 0.5f) * step;
                Vector2 d2 = V2FromAngle(a);
                Vector2 start = V2Add(e->pos, V2Scale(d2, e->radius - 3.0f));
                SpawnEnemyBullet(start, V2Scale(d2, bspeed), 3.2f, dmg, C_PINK);
            }
            PlaySfxVol(SFX_SHOOT_RAIL, 0.75f, 0.8f);
            e->aiState = 0;
            e->aiTimer = RandF(1.1f, 1.5f) * enrageMult;
        }
    } else if (e->aiState == 3) {
        /* charge windup */
        e->stateTimer -= dt;
        e->chargeDir = V2Norm(V2Add(e->chargeDir, V2Scale(dir, 2.4f * dt))); /* slowly tracks the player */
        e->angle = ApproachAngle(e->angle, atan2f(e->chargeDir.y, e->chargeDir.x), 6.0f, dt);
        e->vel = V2(0, 0);
        if (e->stateTimer <= 0.0f) {
            e->aiState = 4;
            e->stateTimer = 0.62f * (e->enraged ? 0.92f : 1.0f);
            e->contactCd = 0.0f;
            PlaySfxVol(SFX_DASH, 0.55f, 1.0f);
        }
    } else if (e->aiState == 4) {
        /* charging */
        e->stateTimer -= dt;
        e->vel = V2Scale(e->chargeDir, (e->enraged ? 292.0f : 250.0f));
        if (Rand01() < dt * 38.0f) {
            SpawnParticle(PT_SMOKE, V2Add(e->pos, V2(RandF(-14, 14), RandF(-14, 14))), V2Scale(e->chargeDir, -RandF(20, 50)), RandF(0.3f, 0.6f), RandF(5.0f, 9.0f), RGBA(90, 86, 98, 130));
        }
        Vector2 next = V2Add(e->pos, V2Scale(e->vel, dt));
        bool hitWall = next.x < WALL_T + e->radius || next.x > WORLD_W - WALL_T - e->radius ||
                       next.y < WALL_T + e->radius || next.y > WORLD_H - WALL_T - e->radius;
        if (!hitWall) {
            for (int i = 0; i < PILLAR_COUNT; ++i) {
                if (Dist2(next, pillars[i].pos) < (e->radius + pillars[i].radius) * (e->radius + pillars[i].radius)) { hitWall = true; break; }
            }
        }
        if (hitWall) {
            e->stateTimer = 0.0f;
            cameraShake = fminf(cameraShake + 8.0f, 18.0f);
            AddRing(e->pos, 8.0f, 46.0f, 0.3f, C_ORANGE, 2.5f);
            AddBurst(e->pos, 10, 50.0f, 180.0f, C_ORANGE, 0.2f, 0.4f, 2.0f, 3.0f, PT_SQUARE);
            PlaySfxVol(SFX_EXPLOSION, 1.1f, 0.6f);
        }
        if (e->stateTimer <= 0.0f) {
            e->aiState = 0;
            e->aiTimer = RandF(1.0f, 1.35f) * enrageMult;
            e->vel = V2(0, 0);
        }
    } else if (e->aiState == 5) {
        /* summon windup (unused value-safe state) */
        e->stateTimer -= dt;
        e->vel = V2(0, 0);
        if (e->stateTimer <= 0.0f) { SpawnBossAdds(e); e->aiState = 0; e->aiTimer = 1.2f * enrageMult; }
    }
    (void)timeAlive;
}

static void UpdateEnemies(float dt) {
    if (hitSfxCd > 0) hitSfxCd -= dt;

    for (int i = 0; i < MAX_ENEMIES; ++i) {
        Enemy *e = &enemies[i];
        if (!e->active) continue;
        e->age += dt;
        e->animT += dt * (0.7f + e->speed / 80.0f) * (e->aiState == 0 ? 1.0f : 0.3f);
        if (e->hitFlash > 0) e->hitFlash -= dt;
        if (e->contactCd > 0) e->contactCd -= dt;

        Vector2 toPlayer = V2Sub(player.pos, e->pos);
        float dist = V2Len(toPlayer);
        Vector2 dir = dist > 0.001f ? V2Scale(toPlayer, 1.0f / dist) : V2(1, 0);

        switch (e->type) {
            case EN_GRUNT: {
                float wob = sinf(e->age * 3.2f + e->seed) * 0.22f;
                Vector2 md = V2FromAngle(atan2f(dir.y, dir.x) + wob);
                e->vel = V2Scale(md, e->speed * (0.92f + 0.12f * fabsf(wob)));
                e->angle = ApproachAngle(e->angle, atan2f(md.y, md.x), 8.0f, dt);
            } break;
            case EN_MINI: {
                float wob = sinf(e->age * 7.0f + e->seed) * 0.45f;
                Vector2 md = V2FromAngle(atan2f(dir.y, dir.x) + wob);
                e->vel = V2Scale(md, e->speed);
                e->angle = ApproachAngle(e->angle, atan2f(md.y, md.x), 11.0f, dt);
            } break;
            case EN_RUNNER: {
                float wob = sinf(e->age * 5.4f + e->seed) * 0.62f;
                Vector2 md = V2FromAngle(atan2f(dir.y, dir.x) + wob);
                e->vel = V2Scale(md, e->speed * (0.9f + 0.12f * sinf(e->age * 9.0f + e->seed)));
                e->angle = ApproachAngle(e->angle, atan2f(md.y, md.x), 12.0f, dt);
            } break;
            case EN_SPITTER: {
                UpdateEnemySpitter(e, toPlayer, dist, dt, e->age);
                e->angle = ApproachAngle(e->angle, atan2f(dir.y, dir.x), 6.0f, dt);
            } break;
            case EN_SPLITTER: {
                float wob = sinf(e->age * 2.6f + e->seed) * 0.4f;
                Vector2 md = V2FromAngle(atan2f(dir.y, dir.x) + wob);
                float pulse = 1.0f + 0.22f * fmaxf(0.0f, sinf(e->age * 5.0f + e->seed));
                e->vel = V2Scale(md, e->speed * pulse);
                e->angle = ApproachAngle(e->angle, atan2f(md.y, md.x), 6.0f, dt);
            } break;
            case EN_BRUTE: {
                UpdateEnemyBrute(e, toPlayer, dist, dt, e->age);
            } break;
            case EN_BOSS: {
                UpdateEnemyBoss(e, toPlayer, dist, dt, e->age);
            } break;
            default: break;
        }

        /* apply knockback then AI velocity */
        e->pos = V2Add(e->pos, V2Scale(V2Add(e->vel, e->knock), dt));
        e->knock = V2Scale(e->knock, expf(-9.0f * dt));
        if (V2Len(e->knock) < 1.0f) e->knock = V2(0, 0);

        /* contact with player */
        float pr = 5.5f + e->radius;
        bool charging = (e->type == EN_BRUTE && e->aiState == 2) || (e->type == EN_BOSS && e->aiState == 4);
        float contactR = charging ? pr + 3.0f : pr;
        if (Dist2(e->pos, player.pos) < contactR * contactR && e->contactCd <= 0.0f) {
            e->contactCd = 0.55f;
            if (player.invuln <= 0.0f) DamagePlayer(e->damage * (charging ? 1.15f : 1.0f), e->pos);
            if (e->type != EN_BOSS && !charging) {
                e->knock = V2Scale(V2Norm(V2Sub(e->pos, player.pos)), 90.0f);
            }
        }
    }

    /* solid objects push enemies out */
    for (int i = 0; i < MAX_ENEMIES; ++i) {
        Enemy *e = &enemies[i];
        if (!e->active) continue;
        ResolveCircleWorld(&e->pos, e->radius);
    }

    /* soft separation so the swarm doesn't stack into one blob */
    for (int i = 0; i < MAX_ENEMIES; ++i) {
        Enemy *a = &enemies[i];
        if (!a->active) continue;
        for (int j = i + 1; j < MAX_ENEMIES; ++j) {
            Enemy *b = &enemies[j];
            if (!b->active) continue;
            if (a->type == EN_BOSS && b->type == EN_BOSS) continue;
            Vector2 d = V2Sub(b->pos, a->pos);
            float minD = (a->radius + b->radius) * 0.88f;
            float d2 = d.x * d.x + d.y * d.y;
            if (d2 >= minD * minD || d2 < 0.0001f) continue;
            float dl = sqrtf(d2);
            Vector2 n = V2(d.x / dl, d.y / dl);
            float overlap = minD - dl;
            if (a->type == EN_BOSS) {
                b->pos = V2Add(b->pos, V2Scale(n, overlap));
            } else if (b->type == EN_BOSS) {
                a->pos = V2Sub(a->pos, V2Scale(n, overlap));
            } else {
                a->pos = V2Sub(a->pos, V2Scale(n, overlap * 0.5f));
                b->pos = V2Add(b->pos, V2Scale(n, overlap * 0.5f));
            }
        }
    }
    for (int i = 0; i < MAX_ENEMIES; ++i) {
        Enemy *e = &enemies[i];
        if (e->active) ResolveCircleWorld(&e->pos, e->radius);
    }
}

/* ------------------------------------------------------------------------- */
/*  Wave flow                                                                 */
/* ------------------------------------------------------------------------- */
static void SpawnTick(float dt) {
    if (spawnQueueIndex >= spawnQueueCount) return;
    spawnTimer -= dt;
    if (spawnTimer > 0.0f) return;
    int pending = CountRifts();
    int alive = CountEnemies();
    int cap = 28 + (wave / 2 > 10 ? 10 : wave / 2);
    if (wave % 5 == 0) cap -= 4;
    if (pending >= 4 || alive + pending >= cap) {
        spawnTimer = 0.12f;
        return;
    }
    int batch = 1 + (Rand01() < 0.55f ? 1 : 0) + (wave >= 6 && Rand01() < 0.35f ? 1 : 0);
    if (wave % 5 == 0) batch = 1;
    int added = 0;
    while (added < batch && spawnQueueIndex < spawnQueueCount) {
        EnemyType type = (EnemyType)waveSpawnType[spawnQueueIndex];
        bool elite = waveSpawnElite[spawnQueueIndex];
        if (type == EN_BOSS) {
            if (added > 0) break;
            if (AddRift(type, false)) { spawnQueueIndex++; added++; }
            spawnTimer = 2.2f;
            break;
        }
        if (!AddRift(type, elite)) break;
        spawnQueueIndex++;
        added++;
    }
    if (added > 0) spawnTimer = spawnInterval * RandF(0.82f, 1.22f);
}

static int WaveClearCount(void) {
    return CountEnemies() + CountRifts() + (spawnQueueCount - spawnQueueIndex);
}

static void EnterUpgradeState(void) {
    gameState = ST_UPGRADE;
    stateTime = 0.0f;
    upgradeInputDelay = 0.42f;
    upgradeAnim = 0.0f;
    upgradeHover = -1;
    upgradePickFlash = 0.0f;
    upgradePickTimer = 0.0f;
    ShowCursor();
    waveMarksCleared = wave;

    /* vacuum remaining scrap into the score and grant regen wave-clear healing */
    int collected = 0;
    for (int i = 0; i < MAX_DROPS; ++i) {
        Drop *d = &drops[i];
        if (!d->active || d->type != DROP_SCRAP) continue;
        int gain = (int)roundf((float)d->value * PlayerScrapMult());
        if (gain < 1) gain = 1;
        score += gain;
        scrapAll += d->value;
        collected++;
        SpawnParticle(PT_SPARKLE, d->pos, V2(RandF(-10, 10), RandF(-30, -10)), 0.3f, 3.0f, C_YELLOW);
        d->active = false;
    }
    int regenLv = player.upgrade[UP_REGEN];
    if (regenLv > 0 && player.hp < (float)PlayerMaxHp()) {
        float heal = fminf(12.0f * (float)regenLv, (float)PlayerMaxHp() - player.hp);
        player.hp += heal;
        AddText(TextFormat("+%d REPAIRED", (int)roundf(heal)), V2(player.pos.x, player.pos.y - 20.0f), C_GREEN, 1);
    }

    /* build three distinct upgrade choices */
    int pool[UP_COUNT];
    int n = 0;
    for (int i = 0; i < UP_COUNT; ++i) if (player.upgrade[i] < UPGRADES[i].maxLevel) pool[n++] = i;
    for (int i = n - 1; i > 0; --i) {
        int j = RandI(0, i);
        int tmp = pool[i]; pool[i] = pool[j]; pool[j] = tmp;
    }
    for (int i = 0; i < MAX_UPGRADE_CHOICES; ++i) {
        if (i < n) upgradeChoices[i] = pool[i];
        else upgradeChoices[i] = -1 - (i - n); /* -1 = field repair, -2 = scrap bonus */
        if (upgradeChoices[i] < -2) upgradeChoices[i] = -2;
    }

    SetMusicDuck(0.32f);
    PlaySfx(SFX_WAVE_CLEAR, 1.0f);
    waveBannerTimer = 0.0f;
    TraceLog(LOG_INFO, "IRONWAVE: wave %d cleared (enemies=%d scrap=%d score=%d hp=%.0f)", wave, kills, scrapAll, score, player.hp);
    (void)collected;
}

static void ApplyUpgrade(int idx) {
    if (idx == -1) {
        float before = player.hp;
        player.hp = fminf((float)PlayerMaxHp(), player.hp + 40.0f);
        AddText(TextFormat("+%d HP", (int)roundf(player.hp - before)), V2(player.pos.x, player.pos.y - 22.0f), C_GREEN, 1);
        return;
    }
    if (idx == -2) {
        score += 500;
        AddText("+500 SCRAP BONUS", V2(player.pos.x, player.pos.y - 22.0f), C_YELLOW, 1);
        return;
    }
    player.upgrade[idx]++;
    if (idx == UP_MAXHP) {
        player.hp = fminf((float)PlayerMaxHp(), player.hp + 25.0f);
    }
    AddText(UPGRADES[idx].name, V2(player.pos.x, player.pos.y - 22.0f), UpgradeColor(idx), 1);
}

static void PickUpgrade(int choiceIdx) {
    if (gameState != ST_UPGRADE) return;
    if (choiceIdx < 0 || choiceIdx >= MAX_UPGRADE_CHOICES) return;
    if (upgradeInputDelay > 0.0f) return;
    int chosen = upgradeChoices[choiceIdx];
    ApplyUpgrade(chosen);
    PlaySfx(SFX_UPGRADE_PICK, 1.0f);
    AddRing(player.pos, 6.0f, 52.0f, 0.4f, chosen >= 0 ? UpgradeColor(chosen) : C_GREEN, 2.5f);
    AddBurst(player.pos, 16, 30.0f, 140.0f, chosen >= 0 ? UpgradeColor(chosen) : C_GREEN, 0.3f, 0.6f, 2.0f, 3.5f, PT_SQUARE);
    cameraShake = fminf(cameraShake + 2.0f, 10.0f);
    upgradePickTimer = 0.20f;
    upgradePickFlash = 1.0f;
    HideCursor();
    SetMusicDuck(1.0f);
    gameState = ST_PLAYING;
    stateTime = 0.0f;
    StartWave(wave + 1);
}

static void StartWave(int n) {
    wave = n;
    if (n == 1) waveMarksCleared = 0;
    BuildWave(n);
    spawnTimer = 1.35f;
    spawnInterval = fmaxf(0.40f, 1.06f - 0.035f * (float)n);
    waveBannerTimer = 2.25f;
    waveBannerWave = n;
    waveBannerPulse = 0.0f;
    waveBannerBoss = (n % 5 == 0);
    waveClearDelay = 0.55f;
    upgradePickTimer = 0.0f;
    hintTimer = (n == 1) ? 14.0f : fmaxf(0.0f, hintTimer);
    spawnQueueIndex = 0;
    if (waveBannerBoss) {
        bossTier = n / 5;
        SetMusicTrack(MUS_BOSS);
        PlaySfx(SFX_WAVE_START, 0.82f);
    } else {
        SetMusicTrack(MUS_BATTLE);
        PlaySfx(SFX_WAVE_START, 1.0f);
    }
    int crateCount = (n % 5 == 0) ? 3 : (bossBonusCrate ? 3 : 2);
    bossBonusCrate = false;
    SpawnWaveCrates(crateCount);
    TraceLog(LOG_INFO, "IRONWAVE: wave %d start (queue=%d hp=%.0f score=%d)", n, spawnQueueCount, player.hp, score);
}

static void StartRun(void) {
    memset(&player, 0, sizeof(player));
    memset(enemies, 0, sizeof(enemies));
    memset(bullets, 0, sizeof(bullets));
    memset(rifts, 0, sizeof(rifts));
    memset(drops, 0, sizeof(drops));
    memset(particles, 0, sizeof(particles));
    memset(texts, 0, sizeof(texts));
    textNext = 0;
    player.pos = V2(WORLD_W * 0.5f, WORLD_H * 0.5f);
    player.hp = 100.0f;
    player.weapon = WPN_PISTOL;
    player.hasSpecial = false;
    player.aimAngle = 0.0f;
    player.aimTarget = V2(player.pos.x + 100.0f, player.pos.y);
    player.dashCdMax = 1.1f;

    wave = 0; score = 0; kills = 0; scrapAll = 0; runTime = 0.0f; scoreShown = 0;
    bossId = -1; bossTier = 1; bossIntroTimer = 0.0f;
    bossBonusCrate = false; menuHoverPrev = -1;
    spawnQueueCount = spawnQueueIndex = 0;
    waveBannerTimer = 0.0f; waveClearDelay = 0.55f;
    cameraShake = 0.0f; screenFlash = 0.0f; screenBleed = 0.0f;
    playerDeadHandled = false; newHighScore = false;
    cameraFocus = player.pos;
    cameraTopLeft = V2(Clampf(player.pos.x - viewW * 0.5f, 0.0f, WORLD_W - viewW), Clampf(player.pos.y - VH * 0.5f, 0.0f, WORLD_H - VH));
    gameState = ST_PLAYING;
    stateTime = 0.0f;
    gameOverTimer = 0.0f;
    upgradePickTimer = 0.0f;
    hintTimer = 14.0f;
    bot.pickupRequested = false;
    bot.upgradeRequested = false;
    HideCursor();
    SetMusicTrack(MUS_BATTLE);
    if (bot.enabled) TraceLog(LOG_INFO, "IRONWAVE: BOT run start (wave target=%d god=%d)", wave, bot.god);
    StartWave(1);
}

/* ------------------------------------------------------------------------- */
/*  Player update                                                             */
/* ------------------------------------------------------------------------- */
static void BotThink(float dt) {
    Vector2 move = V2(0, 0);
    float px = player.pos.x, py = player.pos.y;

    /* nearest enemy and nearest crate / health */
    Enemy *nearest = NULL; float nd = 1e9f;
    for (int i = 0; i < MAX_ENEMIES; ++i) {
        if (!enemies[i].active) continue;
        float d = Dist2(enemies[i].pos, player.pos);
        if (d < nd) { nd = d; nearest = &enemies[i]; }
    }
    nd = sqrtf(nd);

    Drop *crate = NULL; float cd = 1e9f;
    Drop *health = NULL; float hd = 1e9f;
    for (int i = 0; i < MAX_DROPS; ++i) {
        if (!drops[i].active) continue;
        float d = Dist2(drops[i].pos, player.pos);
        if (drops[i].type == DROP_WEAPON && d < cd) { cd = d; crate = &drops[i]; }
        if (drops[i].type == DROP_HEALTH && d < hd) { hd = d; health = &drops[i]; }
    }
    cd = sqrtf(cd); hd = sqrtf(hd);

    bot.upgradeRequested = false;
    bot.pickupRequested = false;

    if (gameState == ST_PLAYING) {
        if (player.hasSpecial) bot.upgradeRequested = false; /* not used here */
        bool wantCrate = (!player.hasSpecial || player.specialAmmo < WEAPONS[player.special].ammo / 3) && crate && cd < 420.0f;
        bool wantHealth = health && player.hp < (float)PlayerMaxHp() * 0.6f && hd < 380.0f;
        if (wantHealth) {
            move = V2Norm(V2Sub(health->pos, player.pos));
            if (hd < 22.0f) move = V2(0, 0);
        } else if (wantCrate && (!nearest || cd < 180.0f || nd > 90.0f)) {
            move = V2Norm(V2Sub(crate->pos, player.pos));
            if (cd < 20.0f) { bot.pickupRequested = true; move = V2(0, 0); }
        }
        if (nearest) {
            Vector2 to = V2Sub(nearest->pos, player.pos);
            Vector2 dir = V2Norm(to);
            float d = nd;
            Vector2 orbit = V2(0, 0);
            if (d < 115.0f) {
                orbit = V2Add(V2Scale(dir, -1.0f), V2Scale(V2Perp(dir), bot.strafeDir * 0.7f));
            } else if (d > 195.0f) {
                orbit = V2Add(V2Scale(dir, 0.85f), V2Scale(V2Perp(dir), bot.strafeDir * 0.45f));
            } else {
                orbit = V2Add(V2Scale(V2Perp(dir), bot.strafeDir), V2Scale(dir, (d - 155.0f) * 0.012f));
            }
            if (!wantCrate && !wantHealth) move = orbit;
            else move = V2Add(V2Scale(move, 0.75f), V2Scale(orbit, 0.45f));

            /* aim directly at the closest threat */
            player.aimTarget = V2Add(nearest->pos, V2(0, -nearest->radius * 0.2f));
        } else {
            /* walk toward the nearest crate or drift toward the arena center */
            if (!wantCrate && crate && cd < 900.0f && !player.hasSpecial) {
                move = V2Norm(V2Sub(crate->pos, player.pos));
                if (cd < 20.0f) { bot.pickupRequested = true; move = V2(0, 0); }
            } else if (Dist2(player.pos, V2(WORLD_W * 0.5f, WORLD_H * 0.5f)) > 80.0f * 80.0f) {
                move = V2Norm(V2Sub(V2(WORLD_W * 0.5f, WORLD_H * 0.5f), player.pos));
            } else {
                move = V2(0, 0);
            }
            player.aimTarget = V2Add(player.pos, V2(cosf((float)globalTime), sinf((float)globalTime)));
        }
        /* stay away from walls */
        if (px < 85.0f) move.x += 0.9f;
        if (px > WORLD_W - 85.0f) move.x -= 0.9f;
        if (py < 85.0f) move.y += 0.9f;
        if (py > WORLD_H - 85.0f) move.y -= 0.9f;

        bot.strafeTimer -= dt;
        if (bot.strafeTimer <= 0.0f) {
            bot.strafeTimer = RandF(1.4f, 2.8f);
            bot.strafeDir = RandSign();
        }
        bot.dashTimer -= dt;
        if (bot.dashTimer <= 0.0f && nearest && nd < 70.0f && player.dashCd <= 0.0f) {
            bot.dashTimer = 1.5f;
            player.dashDir = V2Len(move) > 0.01f ? V2Norm(move) : V2Scale(V2Norm(V2Sub(player.pos, nearest->pos)), 1.0f);
            player.dashing = true; player.dashTimer = 0.16f; player.dashCd = PlayerDashCooldown();
            player.invuln = fmaxf(player.invuln, 0.28f);
            PlaySfx(SFX_DASH, RandF(0.95f, 1.05f));
        }
    } else if (gameState == ST_UPGRADE) {
        bot.upgradeDelay -= dt;
        if (bot.upgradeDelay <= 0.0f) { bot.upgradeRequested = true; bot.upgradeDelay = 0.35f; }
    }
    if (V2Len(move) > 0.01f) botMoveInput = V2Norm(move);
    else botMoveInput = V2(0, 0);
}

static void UpdatePlayer(float dt) {
    /* timers */
    if (player.fireCd > 0) player.fireCd -= dt;
    if (player.invuln > 0) player.invuln -= dt;
    if (player.dashCd > 0) {
        player.dashCd -= dt;
        if (player.dashCd <= 0.0f) {
            player.dashCd = 0.0f;
            PlaySfxVol(SFX_DASH_READY, 1.0f, 0.55f);
        }
    }
    if (player.muzzleFlash > 0) player.muzzleFlash -= dt;
    if (player.hitFlash > 0) player.hitFlash -= dt;
    if (player.recoil > 0) player.recoil = fmaxf(0.0f, player.recoil - dt * 26.0f);
    if (player.aimWobble > 0) player.aimWobble -= dt;
    if (player.dashCd < 0.0f) player.dashCd = 0.0f;

    bool touchMode = !bot.enabled && WebTouchMode();
#if defined(PLATFORM_WEB)
    /* Web touch manual aim (Settings -> MANUAL AIM): finger state from the shell. */
    bool webManualAim = touchMode && WebTouchGet(3) > 0.5f;
    bool webAimHeld = webManualAim && WebTouchGet(4) > 0.5f;
    Vector2 webAimDir = V2(WebTouchGet(8), WebTouchGet(9));
    /* Desktop/laptop web automatic aim (WebTouchGet(7)); ignored while touch controls are active. */
    bool webDesktopAutoAim = !touchMode && WebTouchGet(7) > 0.5f;
#endif
    Vector2 moveIn = V2(0, 0);
    bool firing = false;
    bool dashPressed = false;
    bool wantPickup = false;
    if (bot.enabled) {
        BotThink(dt);
        moveIn = botMoveInput;
        firing = true; /* bot always fires while playing */
        wantPickup = bot.pickupRequested;
    } else {
        if (IsKeyDown(KEY_A) || IsKeyDown(KEY_LEFT)) moveIn.x -= 1.0f;
        if (IsKeyDown(KEY_D) || IsKeyDown(KEY_RIGHT)) moveIn.x += 1.0f;
        if (IsKeyDown(KEY_W) || IsKeyDown(KEY_UP)) moveIn.y -= 1.0f;
        if (IsKeyDown(KEY_S) || IsKeyDown(KEY_DOWN)) moveIn.y += 1.0f;
        if (touchMode) {
            /* on-screen joystick (web build on phones/tablets) */
            moveIn.x += TouchGet(1);
            moveIn.y += TouchGet(2);
        }
        firing = InputMouseDown();
#if defined(PLATFORM_ANDROID)
        /* Native touch mode relies on auto-aim + auto-fire in range below;
         * a stray canvas touch must not force manual fire at a distant target. */
        if (touchMode) firing = false;
#endif
#if defined(PLATFORM_WEB)
        /* Manual touch aim fires only while the aim finger is held on the arena. */
        if (webManualAim) firing = webAimHeld;
        /* Desktop web automatic aim ignores mouse firing; auto-fire is set below. */
        if (webDesktopAutoAim) firing = false;
#endif
        dashPressed = IsKeyPressed(KEY_SPACE) || IsKeyPressed(KEY_LEFT_SHIFT);
        wantPickup = IsKeyPressed(KEY_E);
        if (touchMode) {
            if (WebTouchPulse(1)) dashPressed = true;
            if (WebTouchPulse(2)) wantPickup = true;
        }
    }
    if (V2Len(moveIn) > 0.01f) moveIn = V2Norm(moveIn);

    /* aiming */
    if (bot.enabled) {
        /* aimTarget set in BotThink */
    } else {
        bool manualAimHandled = false;
#if defined(PLATFORM_ANDROID)
        if (touchMode && nativeAimMode == 1) {
            /* Manual aim (dual sticks): push the right AIM joystick to aim + fire.
             * Released/centred keeps the last aim angle and stops firing. */
            Vector2 aimDir;
            if (AndroidAimStickDir(&aimDir)) {
                player.aimTarget = V2Add(player.pos, V2Scale(aimDir, 100.0f));
                firing = true;
            } else {
                player.aimTarget = V2Add(player.pos, V2Scale(V2FromAngle(player.aimAngle), 100.0f));
                firing = false;
            }
            manualAimHandled = true;
        }
#endif
#if defined(PLATFORM_WEB)
        if (!manualAimHandled && webManualAim) {
            /* Manual touch aim (right AIM joystick): aim from the player along the
               normalized stick direction while held, hold-to-fire, no lock-on. */
            if (webAimHeld) {
                player.aimTarget = V2Add(player.pos, V2Scale(webAimDir, 100.0f));
                firing = true;
            } else {
                firing = false;
                player.aimTarget = V2Add(player.pos, V2FromAngle(player.aimAngle));
            }
            manualAimHandled = true;
        }
        if (!manualAimHandled && webDesktopAutoAim) {
            /* Desktop web automatic aim (Settings -> Automatic Aim): lock onto the
               nearest active enemy and auto-fire only within range. Out of range or
               with no enemies, keep the last aim direction and hold fire. */
            Enemy *nearest = NULL;
            float bestD2 = 1e30f;
            for (int i = 0; i < MAX_ENEMIES; ++i) {
                Enemy *e = &enemies[i];
                if (!e->active) continue;
                float d2 = Dist2(e->pos, player.pos);
                if (d2 < bestD2) { bestD2 = d2; nearest = e; }
            }
            if (nearest && bestD2 < 330.0f * 330.0f) {
                player.aimTarget = nearest->pos;
                firing = true;
            } else {
                firing = false;
                player.aimTarget = V2Add(player.pos, V2FromAngle(player.aimAngle));
            }
            manualAimHandled = true;
        }
#endif
#if !defined(PLATFORM_WEB) && !defined(PLATFORM_ANDROID)
        if (!manualAimHandled && !touchMode && nativeAimMode == 0) {
            /* Native desktop automatic aim: lock the nearest active enemy and
             * auto-fire inside the same 330px range used by touch auto-aim.
             * With no enemy in range keep the last aim direction and hold fire. */
            Enemy *nearest = NULL;
            float bestD2 = 1e30f;
            for (int i = 0; i < MAX_ENEMIES; ++i) {
                Enemy *e = &enemies[i];
                if (!e->active) continue;
                float d2 = Dist2(e->pos, player.pos);
                if (d2 < bestD2) { bestD2 = d2; nearest = e; }
            }
            if (nearest && bestD2 < 330.0f * 330.0f) {
                player.aimTarget = nearest->pos;
                firing = true;
            } else {
                firing = false;
                player.aimTarget = V2Add(player.pos, V2Scale(V2FromAngle(player.aimAngle), 100.0f));
            }
            manualAimHandled = true;
        }
#endif
        if (!manualAimHandled) {
            bool autoAim = false;
            if (touchMode) {
                /* Touch mode: auto-aim at the nearest enemy and auto-fire in range so the
                   game is comfortably playable with one thumb + a Dash button. */
                Enemy *nearest = NULL;
                float bestD2 = 1e30f;
                for (int i = 0; i < MAX_ENEMIES; ++i) {
                    Enemy *e = &enemies[i];
                    if (!e->active) continue;
                    float d2 = Dist2(e->pos, player.pos);
                    if (d2 < bestD2) { bestD2 = d2; nearest = e; }
                }
                if (nearest) {
                    player.aimTarget = nearest->pos;
                    autoAim = true;
                    if (bestD2 < 330.0f * 330.0f) firing = true;
                }
            }
            if (!autoAim) {
                player.aimTarget = V2Add(cameraTopLeft, virtualMouse);
                if (windowMouseRaw.x < gameViewport.x || windowMouseRaw.x > gameViewport.x + gameViewport.width ||
                    windowMouseRaw.y < gameViewport.y || windowMouseRaw.y > gameViewport.y + gameViewport.height) {
                    /* mouse outside the rendered canvas: keep last aim / face movement in touch mode */
                    if (touchMode && V2Len(moveIn) > 0.01f) player.aimTarget = V2Add(player.pos, V2Scale(moveIn, 100.0f));
                    else player.aimTarget = V2Add(player.pos, V2FromAngle(player.aimAngle));
                }
            }
        }
    }
    Vector2 aimVec = V2Sub(player.aimTarget, player.pos);
    if (V2Len(aimVec) > 0.01f) player.aimAngle = atan2f(aimVec.y, aimVec.x);

    /* weapon swap */
    bool swapPressed = IsKeyPressed(KEY_Q) || WebTouchPulse(3);
    if (!bot.enabled && swapPressed) {
        if (player.hasSpecial) {
            player.weapon = (player.weapon == 1) ? WPN_PISTOL : (int)1;
            PlaySfx(SFX_UI_CLICK, (player.weapon == 1) ? 1.25f : 1.05f);
        } else {
            PlaySfx(SFX_EMPTY, 1.05f);
            AddText("NO SPECIAL GUN", V2(player.pos.x, player.pos.y - 22.0f), C_MUTED, 1);
        }
    }

    /* weapon crate pickup */
    if (wantPickup) {
        Drop *crate = NearestWeaponCrate(27.0f);
        if (crate) PickupWeapon(crate);
        else if (!bot.enabled) { /* nothing near */ }
    }

    /* dash */
    if (player.dashing) {
        player.dashTimer -= dt;
        player.dashCd = fmaxf(player.dashCd, 0.0f);
        if (player.dashTimer <= 0.0f) player.dashing = false;
    } else {
        if (dashPressed && player.dashCd <= 0.0f) {
            player.dashDir = V2Len(moveIn) > 0.01f ? moveIn : V2FromAngle(player.aimAngle);
            player.dashing = true;
            player.dashTimer = 0.16f;
            player.dashCd = PlayerDashCooldown();
            player.dashCdMax = player.dashCd;
            player.invuln = fmaxf(player.invuln, 0.28f);
            PlaySfx(SFX_DASH, RandF(0.95f, 1.08f));
            AddRing(player.pos, 4.0f, 20.0f, 0.2f, C_CYAN, 1.8f);
            AddBurst(player.pos, 8, 25.0f, 90.0f, C_CYAN, 0.18f, 0.35f, 2.0f, 3.0f, PT_SQUARE);
        }
    }
    if (!bot.enabled && (IsKeyPressed(KEY_LEFT_CONTROL) || IsKeyPressed(KEY_RIGHT_CONTROL)) && player.dashCd > 0.0f) {
        /* intentionally unused alternate dash key */
    }

    /* movement */
    float speed = PlayerMoveSpeed();
    if (player.dashing) {
        Vector2 before = player.pos;
        player.pos = V2Add(player.pos, V2Scale(player.dashDir, 480.0f * dt));
        player.moving = true;
        player.walkT += dt * 3.2f;
        player.knock = V2(0, 0);
        if (Rand01() < dt * 60.0f) {
            Particle *g = SpawnParticle(PT_GHOST, before, V2(0, 0), 0.22f, 8.0f, C_CYAN);
            g->rot = player.aimAngle;
        }
        if (Rand01() < dt * 35.0f) {
            SpawnParticle(PT_SQUARE, before, V2(RandF(-15, 15), RandF(-15, 15)), 0.25f, 2.0f, C_CYAN);
        }
    } else {
        player.vel = V2Scale(moveIn, speed);
        player.pos = V2Add(player.pos, V2Scale(player.vel, dt));
        player.moving = V2Len(moveIn) > 0.05f;
        if (player.moving) player.walkT += dt * 11.0f;
        else player.walkT += dt * 2.0f;
    }
    /* knockback */
    player.pos = V2Add(player.pos, V2Scale(player.knock, dt));
    player.knock = V2Scale(player.knock, expf(-9.0f * dt));
    if (V2Len(player.knock) < 1.0f) player.knock = V2(0, 0);
    ResolveCircleWorld(&player.pos, 5.5f);

    /* regen */
    int regenLv = player.upgrade[UP_REGEN];
    if (regenLv > 0 && player.hp > 0.0f && player.hp < (float)PlayerMaxHp()) {
        float before = player.hp;
        player.hp = fminf((float)PlayerMaxHp(), player.hp + PlayerRegenPerSec() * dt);
        player.regenAcc += player.hp - before;
    }

    /* shooting */
    if (firing && player.fireCd <= 0.0f) {
        if (player.weapon == 1 && !player.hasSpecial) player.weapon = WPN_PISTOL;
        FireWeapon();
    }

    /* camera look-ahead */
    Vector2 aimDir = V2FromAngle(player.aimAngle);
    cameraFocus = V2Add(player.pos, V2Scale(aimDir, 24.0f));
}

/* ------------------------------------------------------------------------- */
/*  Menu / UI input helpers                                                   */
/* ------------------------------------------------------------------------- */
static void GoToMenu(void) {
    gameState = ST_MENU;
    stateTime = 0.0f;
    menuPage = 0;
    menuSelection = 0;
    menuHoverPrev = -1;
    ShowCursor();
    SetMusicTrack(MUS_MENU);
    PlaySfx(SFX_UI_CLICK, 1.0f);
}

/* ------------------------------------------------------------------------- */
/*  Fullscreen (global, every game state)                                     */
/* ------------------------------------------------------------------------- */
static void ToggleAppFullscreen(void) {
    if (!fsSwitched) {
        /* Restore the windowed geometry we captured before entering fullscreen. */
        if (IsWindowFullscreen() && fsWindowedState) {
            ToggleFullscreen();
            if (!IsWindowFullscreen()) {
                fsWindowedState = false;
                if (fsWindowedRect.width > 0 && fsWindowedRect.height > 0) {
                    SetWindowSize((int)fsWindowedRect.width, (int)fsWindowedRect.height);
                    SetWindowPosition((int)fsWindowedRect.x, (int)fsWindowedRect.y);
                }
                TraceLog(LOG_INFO, "IRONWAVE: fullscreen OFF (%dx%d)", GetScreenWidth(), GetScreenHeight());
                return;
            }
        } else if (!IsWindowFullscreen()) {
            fsWindowedRect = (Rectangle){ (float)GetWindowPosition().x, (float)GetWindowPosition().y,
                                          (float)GetScreenWidth(), (float)GetScreenHeight() };
            fsWindowedState = true;
            ToggleFullscreen();
            if (IsWindowFullscreen()) {
                TraceLog(LOG_INFO, "IRONWAVE: fullscreen ON (%dx%d)", GetScreenWidth(), GetScreenHeight());
                return;
            }
        }
    }
    /* Fallback path (WM refused ToggleFullscreen): manual borderless window. */
    if (IsWindowFullscreen()) {
        ClearWindowState(FLAG_WINDOW_UNDECORATED);
        ToggleFullscreen();
        if (!IsWindowFullscreen()) {
            fsSwitched = false;
            if (fsWindowedState && fsWindowedRect.width > 0 && fsWindowedRect.height > 0) {
                SetWindowSize((int)fsWindowedRect.width, (int)fsWindowedRect.height);
                SetWindowPosition((int)fsWindowedRect.x, (int)fsWindowedRect.y);
                fsWindowedState = false;
            }
            TraceLog(LOG_INFO, "IRONWAVE: fullscreen OFF (%dx%d)", GetScreenWidth(), GetScreenHeight());
            return;
        }
    }
    if (!fsSwitched && !IsWindowFullscreen() && !IsWindowState(FLAG_WINDOW_UNDECORATED)) {
        fsWindowedRect = (Rectangle){ (float)GetWindowPosition().x, (float)GetWindowPosition().y,
                                      (float)GetScreenWidth(), (float)GetScreenHeight() };
        fsSwitched = true;
    }
    if (fsSwitched) {
        if (IsWindowState(FLAG_WINDOW_UNDECORATED)) {
            ClearWindowState(FLAG_WINDOW_UNDECORATED);
            SetWindowSize((int)fsWindowedRect.width, (int)fsWindowedRect.height);
            SetWindowPosition((int)fsWindowedRect.x, (int)fsWindowedRect.y);
            fsSwitched = false;
            TraceLog(LOG_INFO, "IRONWAVE: fullscreen OFF (%dx%d)", GetScreenWidth(), GetScreenHeight());
        } else {
            int mon = GetCurrentMonitor();
            int mw = GetMonitorWidth(mon), mh = GetMonitorHeight(mon);
            if (mw < 1) mw = 1920;
            if (mh < 1) mh = 1080;
            SetWindowState(FLAG_WINDOW_UNDECORATED);
            SetWindowSize(mw, mh);
            SetWindowPosition(0, 0);
            TraceLog(LOG_INFO, "IRONWAVE: fullscreen ON (%dx%d, borderless fallback)", GetScreenWidth(), GetScreenHeight());
        }
        return;
    }
    /* Last resort: just try raylib toggle again. */
    ToggleFullscreen();
    TraceLog(LOG_INFO, "IRONWAVE: fullscreen %s (%dx%d)", IsWindowFullscreen() ? "ON" : "OFF", GetScreenWidth(), GetScreenHeight());
}

static void UpdateFullscreenHotkeys(void) {
    fsConsumedEnter = false;
    bool shift = IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT);
    bool alt = IsKeyDown(KEY_LEFT_ALT) || IsKeyDown(KEY_RIGHT_ALT);
    bool enter = IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER);
    bool shiftEnter = shift && enter;
    bool altEnter = alt && !shift && enter;
    bool f11 = IsKeyPressed(KEY_F11);
    bool click = false;
    if ((gameState == ST_MENU && menuPage == 0) || gameState == ST_PAUSED) {
        if (uiFullscreenBtn.width > 0.0f && uiFullscreenBtn.height > 0.0f) {
            click = InputMousePressed() && PointInRect(virtualMouse, uiFullscreenBtn);
        }
    }
    if (shiftEnter || altEnter) fsConsumedEnter = true;
    if (f11 || shiftEnter || altEnter || click) {
#if defined(PLATFORM_WEB)
        /* The browser requires its own Fullscreen API; the HTML shell owns it. */
        WebRequestFullscreen();
#else
        ToggleAppFullscreen();
#endif
        PlaySfx(SFX_UI_CLICK, 1.02f);
    }
}

static void TogglePause(void) {
    if (gameState == ST_PLAYING) {
        gameState = ST_PAUSED;
        stateTime = 0.0f;
        ShowCursor();
        int idx = audioState.currentMusic;
        if (idx >= 0 && audioState.musicOk[idx]) PauseMusicStream(audioState.music[idx]);
#if defined(PLATFORM_ANDROID)
        TraceLog(LOG_INFO, "IRONWAVE: pause game");
#endif
        PlaySfx(SFX_UI_CLICK, 1.0f);
    } else if (gameState == ST_PAUSED) {
        gameState = ST_PLAYING;
        stateTime = 0.0f;
        HideCursor();
        int idx = audioState.currentMusic;
        if (idx >= 0 && audioState.musicOk[idx]) ResumeMusicStream(audioState.music[idx]);
#if defined(PLATFORM_ANDROID)
        TraceLog(LOG_INFO, "IRONWAVE: resume game");
#endif
        PlaySfx(SFX_UI_CLICK, 1.1f);
    }
}

static void RequestQuit(void) {
#if defined(PLATFORM_WEB)
    /* A browser tab cannot be closed by script; reloading returns to the title screen. */
    emscripten_run_script("if (typeof window !== 'undefined' && window.location) window.location.reload();");
#else
    appShouldQuit = true;
#endif
}

/* ------------------------------------------------------------------------- */
/*  Native Settings screen (aim mode)                                         */
/* ------------------------------------------------------------------------- */
#if !defined(PLATFORM_WEB)
static void OpenSettings(GameState from) {
    settingsReturnState = (from == ST_PAUSED) ? ST_PAUSED : ST_MENU;
    gameState = ST_SETTINGS;
    stateTime = 0.0f;
    menuHoverPrev = -1;
    TraceLog(LOG_INFO, "IRONWAVE: settings open from %s", settingsReturnState == ST_PAUSED ? "pause" : "title");
    PlaySfx(SFX_UI_CLICK, 1.05f);
}

static void CloseSettings(void) {
    PlaySfx(SFX_UI_CLICK, 1.0f);
    gameState = settingsReturnState;
    stateTime = 0.0f;
    menuHoverPrev = -1;
    if (gameState == ST_MENU) {
        menuPage = 0;
        menuSelection = 2; /* keep highlight on SETTINGS */
    }
    TraceLog(LOG_INFO, "IRONWAVE: settings closed -> %s", gameState == ST_PAUSED ? "pause" : "title");
}

static void UpdateSettings(float dt) {
    stateTime += dt;
    if (IsKeyPressed(KEY_ESCAPE) || IsKeyPressed(KEY_BACK) || IsKeyPressed(KEY_BACKSPACE)) {
        CloseSettings();
        return;
    }
    bool click = InputMousePressed();
    int hov = -1;
    if (PointInRect(virtualMouse, uiAimAutoBtn)) hov = 0;
    else if (PointInRect(virtualMouse, uiAimManualBtn)) hov = 1;
    else if (PointInRect(virtualMouse, uiSettingsBackBtn)) hov = 2;
    if (hov != menuHoverPrev && hov >= 0) PlaySfx(SFX_UI_HOVER, 1.0f + 0.06f * (float)hov);
    menuHoverPrev = hov;
    if (click) {
        if (hov == 0) {
            PlaySfx(SFX_UI_CLICK, 1.0f);
            SetAimMode(0);
        } else if (hov == 1) {
            PlaySfx(SFX_UI_CLICK, 1.12f);
            SetAimMode(1);
        } else if (hov == 2) {
            CloseSettings();
        }
    }
}
#endif /* !PLATFORM_WEB */

static void UpdateMenu(float dt) {
    stateTime += dt;
    if (menuPage == 0) {
        bool click = InputMousePressed();
        int hovMouse = -1;
        if (PointInRect(virtualMouse, uiStartBtn)) hovMouse = 0;
        else if (PointInRect(virtualMouse, uiHowBtn)) hovMouse = 1;
#if !defined(PLATFORM_WEB)
        else if (PointInRect(virtualMouse, uiSettingsBtn)) hovMouse = 2;
        else if (PointInRect(virtualMouse, uiQuitBtn)) hovMouse = 3;
        int itemCount = 4;
#else
        else if (PointInRect(virtualMouse, uiQuitBtn)) hovMouse = 2;
        else if (uiFullscreenBtn.width > 0.0f && PointInRect(virtualMouse, uiFullscreenBtn)) hovMouse = 3;
        int itemCount = 3;
#endif

        int oldSel = menuSelection;
        if (IsKeyPressed(KEY_DOWN) || IsKeyPressed(KEY_S)) menuSelection = (menuSelection + 1) % itemCount;
        else if (IsKeyPressed(KEY_UP) || IsKeyPressed(KEY_W)) menuSelection = (menuSelection + itemCount - 1) % itemCount;
        Vector2 md = GetMouseDelta();
        if (hovMouse >= 0 && hovMouse < itemCount && (fabsf(md.x) > 0.5f || fabsf(md.y) > 0.5f)) menuSelection = hovMouse;
        if (menuSelection != oldSel) PlaySfx(SFX_UI_HOVER, 1.0f + 0.06f * (float)menuSelection);

        bool enterPressed = !fsConsumedEnter && (IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER));
        if (click && hovMouse == 0) {
            PlaySfx(SFX_UI_CLICK, 1.0f);
            StartRun();
        } else if (click && hovMouse == 1) {
            menuPage = 1;
            PlaySfx(SFX_UI_CLICK, 1.1f);
        }
#if !defined(PLATFORM_WEB)
        else if (click && hovMouse == 2) {
            OpenSettings(ST_MENU);
        } else if (click && hovMouse == 3) {
            RequestQuit();
        }
#else
        else if (click && hovMouse == 2) {
            RequestQuit();
        }
#endif
        else if (enterPressed) {
            if (menuSelection == 0) {
                PlaySfx(SFX_UI_CLICK, 1.0f);
                StartRun();
            } else if (menuSelection == 1) {
                menuPage = 1;
                PlaySfx(SFX_UI_CLICK, 1.1f);
            }
#if !defined(PLATFORM_WEB)
            else if (menuSelection == 2) {
                OpenSettings(ST_MENU);
            } else {
                RequestQuit();
            }
#else
            else {
                RequestQuit();
            }
#endif
        }
        int soundSel = (click ? hovMouse : menuSelection);
        if (soundSel != menuHoverPrev && soundSel >= 0 && soundSel < itemCount) PlaySfx(SFX_UI_HOVER, 1.0f + 0.06f * (float)soundSel);
        menuHoverPrev = soundSel;
    } else {
        if (IsKeyPressed(KEY_ESCAPE) || (!fsConsumedEnter && IsKeyPressed(KEY_ENTER)) || IsKeyPressed(KEY_BACKSPACE) ||
            (InputMousePressed() && PointInRect(virtualMouse, uiBackBtn))) {
            menuPage = 0;
            menuSelection = 1;
            PlaySfx(SFX_UI_CLICK, 1.0f);
            menuHoverPrev = -1;
        }
    }
}

static void UpdateUpgrade(float dt) {
    if (upgradeInputDelay > 0.0f) upgradeInputDelay -= dt;
    upgradeAnim = fminf(1.0f, upgradeAnim + dt * 5.5f);
    if (upgradePickTimer > 0.0f) {
        upgradePickTimer -= dt;
        if (upgradePickTimer <= 0.0f) { /* transition handled in PickUpgrade */ }
    }
    int hov = -1;
    for (int i = 0; i < MAX_UPGRADE_CHOICES; ++i) {
        if (PointInRect(virtualMouse, uiCardRect[i])) hov = i;
    }
    if (hov != upgradeHover && hov >= 0) PlaySfx(SFX_UI_HOVER, 1.0f);
    upgradeHover = hov;

    if (upgradeInputDelay > 0.0f) return;
    if (bot.enabled && bot.autoPick) {
        bot.upgradeDelay -= dt;
        if (bot.upgradeDelay <= 0.0f) {
            bot.upgradeDelay = 0.20f;
            PickUpgrade(0);
        }
        return;
    }
    /* With IRONWAVE_BOT_PICK=0 the bot holds the overlay but manual keys/clicks still work. */
    if (IsKeyPressed(KEY_ONE) || IsKeyPressed(KEY_KP_1)) PickUpgrade(0);
    else if (IsKeyPressed(KEY_TWO) || IsKeyPressed(KEY_KP_2)) PickUpgrade(1);
    else if (IsKeyPressed(KEY_THREE) || IsKeyPressed(KEY_KP_3)) PickUpgrade(2);
    else if (InputMousePressed() && upgradeHover >= 0) PickUpgrade(upgradeHover);
}

static void UpdatePaused(float dt) {
    stateTime += dt;
    if (WebTouchPulse(4)) { TogglePause(); return; }
    int m = 0;
    if (PointInRect(virtualMouse, uiResumeBtn)) m = 1;
    else if (PointInRect(virtualMouse, uiRestartBtn)) m = 2;
    else if (PointInRect(virtualMouse, uiMenuBtn)) m = 3;
#if defined(PLATFORM_WEB)
    else if (uiFullscreenBtn.width > 0.0f && PointInRect(virtualMouse, uiFullscreenBtn)) m = 4;
#else
    else if (PointInRect(virtualMouse, uiSettingsBtn)) m = 4;
#endif
    if (m != menuHoverPrev && m != 0) PlaySfx(SFX_UI_HOVER, 1.0f);
    menuHoverPrev = m;

    if (IsKeyPressed(KEY_ESCAPE) || IsKeyPressed(KEY_P) || (InputMousePressed() && m == 1)) {
        TogglePause();
    } else if (IsKeyPressed(KEY_R) || (InputMousePressed() && m == 2)) {
        PlaySfx(SFX_UI_CLICK, 1.1f);
        int idx = audioState.currentMusic;
        if (idx >= 0 && audioState.musicOk[idx]) ResumeMusicStream(audioState.music[idx]);
        StartRun();
    } else if (InputMousePressed() && m == 3) {
        if (score > 0 || kills > 0) SaveRunBest();
        int idx = audioState.currentMusic;
        if (idx >= 0 && audioState.musicOk[idx]) { StopMusicStream(audioState.music[idx]); }
        audioState.currentMusic = -1;
        GoToMenu();
    }
#if !defined(PLATFORM_WEB)
    else if (InputMousePressed() && m == 4) {
        OpenSettings(ST_PAUSED);
    }
#endif
}

static void UpdateGameOver(float dt) {
    gameOverTimer += dt;
    stateTime += dt;
    if (bot.enabled) {
        if (gameOverTimer > 2.0f) {
            StartRun();
        }
        return;
    }
    int m = 0;
    if (PointInRect(virtualMouse, uiRetryBtn)) m = 1;
    else if (PointInRect(virtualMouse, uiGameOverMenuBtn)) m = 2;
    if (m != menuHoverPrev && m != 0) PlaySfx(SFX_UI_HOVER, 1.0f);
    menuHoverPrev = m;

    if (gameOverTimer > 0.55f) {
        bool enterPressed = !fsConsumedEnter && (IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER));
        if (enterPressed || IsKeyPressed(KEY_R) || (InputMousePressed() && m == 1)) {
            PlaySfx(SFX_UI_CLICK, 1.1f);
            StartRun();
        } else if (IsKeyPressed(KEY_ESCAPE) || (InputMousePressed() && m == 2)) {
            GoToMenu();
        }
    }
}

static void UpdateFx(float dt) {
    /* screen shake & flashes */
    cameraShake = fmaxf(0.0f, cameraShake - dt * (8.0f + cameraShake * 4.0f));
    if (cameraShake < 0.05f) cameraShake = 0.0f;
    if (screenFlash > 0.0f) screenFlash = fmaxf(0.0f, screenFlash - dt * 2.2f);
    if (screenBleed > 0.0f) screenBleed = fmaxf(0.0f, screenBleed - dt * 0.2f);
    if (waveBannerTimer > 0.0f) waveBannerTimer -= dt;
    if (hintTimer > 0.0f && !bot.enabled) hintTimer -= dt;
    if (uiHoverCd > 0.0f) uiHoverCd -= dt;

    /* particles */
    for (int i = 0; i < MAX_PARTICLES; ++i) {
        Particle *p = &particles[i];
        if (!p->active) continue;
        p->life -= dt;
        if (p->life <= 0.0f) { p->active = false; continue; }
        if (p->type == PT_RING) continue;
        float decay = expf(-p->drag * dt);
        p->vel = V2Scale(p->vel, decay);
        p->pos = V2Add(p->pos, V2Scale(p->vel, dt));
        p->rot += p->rotSpeed * dt;
        if (p->type == PT_SMOKE) {
            float t = 1.0f - p->life / p->maxLife;
            p->size = Lerpf(p->size, p->endSize, fminf(1.0f, dt * 4.0f + t * 0.02f));
        }
    }
    /* floating text */
    for (int i = 0; i < MAX_TEXTS; ++i) {
        FloatText *t = &texts[i];
        if (!t->active) continue;
        t->life -= dt;
        if (t->life <= 0.0f) { t->active = false; continue; }
        t->pos = V2Add(t->pos, V2Scale(t->vel, dt));
        t->vel = V2Scale(t->vel, expf(-3.0f * dt));
    }
}

static void UpdateGameCamera(float dt, bool playing) {
    if (playing) {
        float k = 1.0f - expf(-9.0f * dt);
        cameraTopLeft.x = Lerpf(cameraTopLeft.x, cameraFocus.x - viewW * 0.5f, k);
        cameraTopLeft.y = Lerpf(cameraTopLeft.y, cameraFocus.y - VH * 0.5f, k);
    }
    cameraTopLeft.x = Clampf(cameraTopLeft.x, 0.0f, (float)WORLD_W - viewW);
    cameraTopLeft.y = Clampf(cameraTopLeft.y, 0.0f, (float)WORLD_H - VH);
}

/* ------------------------------------------------------------------------- */
/*  Wave lifecycle update                                                     */
/* ------------------------------------------------------------------------- */
static void UpdatePlaying(float dt) {
    stateTime += dt;
    runTime += dt;
    UpdatePlayer(dt);
    if (gameState != ST_PLAYING) return;

    SpawnTick(dt);
    UpdateRifts(dt);
    UpdateEnemies(dt);
    if (gameState != ST_PLAYING) return;
    UpdateBullets(dt);
    UpdateDrops(dt);
    if (gameState != ST_PLAYING) return;

    if (spawnQueueIndex >= spawnQueueCount && CountEnemies() == 0 && CountRifts() == 0) {
        waveClearDelay -= dt;
        if (waveClearDelay <= 0.0f && player.hp > 0.0f) {
            EnterUpgradeState();
            return;
        }
    } else {
        waveClearDelay = 0.55f;
    }

    if (WebTouchPulse(4) || IsKeyPressed(KEY_ESCAPE) || IsKeyPressed(KEY_P)) TogglePause();
    if (IsKeyPressed(KEY_F12)) {
        const char *shot = TextFormat("screenshots/ironwave_%u.png", (unsigned int)time(NULL));
        TakeScreenshot(shot);
    }
    if (IsKeyPressed(KEY_F3)) showDebugOverlay = !showDebugOverlay;
    if (IsKeyPressed(KEY_G) && IsKeyDown(KEY_LEFT_CONTROL) && IsKeyDown(KEY_LEFT_SHIFT)) bot.god = !bot.god;
}

/* ------------------------------------------------------------------------- */
/*  Placeholder marker: DRAWING SECTION FOLLOWS                               */
/* ------------------------------------------------------------------------- */
/* ========================================================================= */
/*  RENDERING — world                                                         */
/* ========================================================================= */
static inline Vector2 W2S(Vector2 world) { return (Vector2){ world.x - camDraw.x, world.y - camDraw.y }; }
static inline bool OnScreen(Vector2 world, float margin) {
    Vector2 s = W2S(world);
    return s.x > -margin && s.x < viewW + margin && s.y > -margin && s.y < VH + margin;
}

static void DrawRotRect(Vector2 center, float angle, float length, float width, Color col) {
    DrawRectanglePro((Rectangle){ center.x, center.y, length, width }, (Vector2){ length * 0.5f, width * 0.5f }, angle * RAD2DEG, col);
}

static void DrawGear(Vector2 c, float r, int teeth, float rot, Color col, Color hubCol) {
    DrawRing(c, r * 0.58f, r * 0.86f, 0.0f, 360.0f, 48, col);
    for (int i = 0; i < teeth; ++i) {
        float a = rot + (float)i * (2.0f * PI / (float)teeth);
        Vector2 tc = V2(c.x + cosf(a) * r * 0.94f, c.y + sinf(a) * r * 0.94f);
        DrawRotRect(tc, a, r * 0.34f, r * 0.22f, col);
    }
    for (int i = 0; i < 5; ++i) {
        float a = rot + (float)i * (2.0f * PI / 5.0f) + 0.3f;
        Vector2 sc = V2(c.x + cosf(a) * r * 0.48f, c.y + sinf(a) * r * 0.48f);
        DrawRotRect(sc, a, r * 0.30f, r * 0.12f, col);
    }
    DrawRing(c, r * 0.27f, r * 0.40f, 0.0f, 360.0f, 28, col);
    if (hubCol.a > 0) DrawCircleV(c, r * 0.17f, hubCol);
}

static void DrawPanelBox(int x, int y, int w, int h, Color fill, Color border, Color accent) {
    DrawRectangle(x + 2, y + 2, w, h, RGBA(0, 0, 0, 80));
    DrawRectangle(x, y, w, h, fill);
    DrawRectangle(x, y, w, 1, border);
    DrawRectangle(x, y + h - 1, w, 1, border);
    DrawRectangle(x, y, 1, h, border);
    DrawRectangle(x + w - 1, y, 1, h, border);
    if (accent.a > 0) {
        DrawRectangle(x, y, 9, 1, accent);
        DrawRectangle(x, y, 1, 9, accent);
        DrawRectangle(x + w - 9, y + h - 1, 9, 1, accent);
        DrawRectangle(x + w - 1, y + h - 9, 1, 9, accent);
    }
}

static void DrawBarRaw(int x, int y, int w, int h, float frac, Color fill, Color bg) {
    frac = Clampf(frac, 0.0f, 1.0f);
    DrawRectangle(x - 1, y - 1, w + 2, h + 2, C_INK);
    DrawRectangle(x, y, w, h, bg);
    int fw = (int)roundf((float)w * frac);
    if (fw > 0) {
        DrawRectangle(x, y, fw, h, fill);
        if (h >= 3) DrawRectangle(x, y, fw, 1, FadeC(C_CREAM, 0.28f));
        if (h >= 7) DrawRectangle(x, y + h - 1, fw, 1, FadeC(C_INK, 0.35f));
    }
}

/* Decorative static floor decals (deterministic, generated once). */
typedef struct { Vector2 pos; int type; float size, rot; } FloorDecal;
static FloorDecal floorDecals[46];
static bool floorDecalsReady = false;

static void InitFloorDecals(void) {
    if (floorDecalsReady) return;
    floorDecalsReady = true;
    unsigned int s = 0xC0FFEE11u;
    for (int i = 0; i < 46; ++i) {
        s ^= s << 13; s ^= s >> 17; s ^= s << 5; float rx = (float)(s & 0xFFFF) / 65535.0f;
        s ^= s << 13; s ^= s >> 17; s ^= s << 5; float ry = (float)(s & 0xFFFF) / 65535.0f;
        s ^= s << 13; s ^= s >> 17; s ^= s << 5; float rs = (float)(s & 0xFFFF) / 65535.0f;
        s ^= s << 13; s ^= s >> 17; s ^= s << 5; float rr = (float)(s & 0xFFFF) / 65535.0f;
        floorDecals[i].pos = V2(Lerpf(WALL_T + 36.0f, WORLD_W - WALL_T - 36.0f, rx), Lerpf(WALL_T + 36.0f, WORLD_H - WALL_T - 36.0f, ry));
        floorDecals[i].type = i % 4;
        floorDecals[i].size = (i % 4 == 0) ? Lerpf(9.0f, 19.0f, rs) : Lerpf(7.0f, 15.0f, rs);
        floorDecals[i].rot = rr * 6.28f;
    }
}

static void DrawFloorDecals(void) {
    for (int i = 0; i < 46; ++i) {
        Vector2 wp = floorDecals[i].pos;
        if (!OnScreen(wp, 30.0f)) continue;
        Vector2 s = W2S(wp);
        float sz = floorDecals[i].size;
        switch (floorDecals[i].type) {
            case 0: { /* oil stain */
                DrawEllipse((int)s.x, (int)s.y, sz, sz * 0.58f, RGBA(13, 12, 20, 105));
                DrawEllipse((int)(s.x + sz * 0.45f), (int)(s.y - sz * 0.18f), sz * 0.34f, sz * 0.22f, RGBA(13, 12, 20, 90));
                DrawEllipse((int)(s.x - sz * 0.25f), (int)(s.y + sz * 0.6f), sz * 0.25f, sz * 0.14f, RGBA(56, 53, 74, 90));
            } break;
            case 1: { /* scratch cluster */
                float a = floorDecals[i].rot;
                DrawRotRect(V2(s.x, s.y), a, sz * 1.6f, 1.2f, RGBA(64, 60, 86, 170));
                DrawRotRect(V2(s.x + cosf(a + 1.5f) * sz * 0.35f, s.y + sinf(a + 1.5f) * sz * 0.35f), a + 0.35f, sz * 1.1f, 1.0f, RGBA(52, 49, 70, 170));
                DrawRotRect(V2(s.x - cosf(a) * sz * 0.35f, s.y - sinf(a) * sz * 0.35f - 3.0f), a - 0.22f, sz * 0.8f, 1.0f, RGBA(58, 54, 78, 160));
            } break;
            case 2: { /* floor grate */
                int gw = (int)(sz * 1.8f), gh = (int)(sz * 1.05f);
                DrawRectangle((int)s.x - gw / 2, (int)s.y - gh / 2, gw, gh, RGBA(15, 14, 23, 160));
                DrawRectangleLines((int)s.x - gw / 2, (int)s.y - gh / 2, gw, gh, RGBA(62, 58, 84, 180));
                for (int k = -1; k <= 1; ++k) DrawRectangle((int)s.x - gw / 2 + 3, (int)s.y + k * (gh / 4), gw - 6, 1, RGBA(70, 66, 96, 160));
            } break;
            default: { /* hazard tile: worn yellow corner marker */
                float a = floorDecals[i].rot * 0.5f;
                DrawRotRect(V2(s.x, s.y), a, sz * 1.4f, 2.0f, RGBA(115, 88, 42, 120));
                DrawRotRect(V2(s.x, s.y), a + 1.0f, sz * 1.4f, 2.0f, RGBA(115, 88, 42, 120));
                DrawRectangle((int)s.x - 2, (int)s.y - 2, 4, 4, RGBA(80, 72, 92, 160));
            } break;
        }
    }
}

static int FloorVariantAt(int tx, int ty) {
    unsigned int h = (unsigned int)(tx * 374761393 + ty * 668265263);
    h = (h ^ (h >> 13)) * 1274126177u;
    h ^= h >> 16;
    int r = (int)(h % 10u);
    return r < 5 ? 0 : (r < 7 ? 1 : (r < 9 ? 2 : 3));
}

static void DrawFloorLayer(void) {
    InitFloorDecals();
    int tx0 = (int)floorf(camDraw.x / 16.0f), tx1 = (int)floorf((camDraw.x + viewW) / 16.0f);
    int ty0 = (int)floorf(camDraw.y / 16.0f), ty1 = (int)floorf((camDraw.y + VH) / 16.0f);
    if (tx0 < 0) tx0 = 0;
    if (ty0 < 0) ty0 = 0;
    if (tx1 > WORLD_W / 16 - 1) tx1 = WORLD_W / 16 - 1;
    if (ty1 > WORLD_H / 16 - 1) ty1 = WORLD_H / 16 - 1;
    for (int ty = ty0; ty <= ty1; ++ty) {
        for (int tx = tx0; tx <= tx1; ++tx) {
            int sx = tx * 16 - (int)camDraw.x, sy = ty * 16 - (int)camDraw.y;
            int v = FloorVariantAt(tx, ty);
            if (assets.tilesOk) {
                DrawTextureRec(assets.tiles, (Rectangle){ (float)(v * 16), 0, 16, 16 }, V2((float)sx, (float)sy), WHITE);
            } else {
                Color base = (v == 0) ? RGB(36, 34, 49) : (v == 1 ? RGB(33, 32, 46) : (v == 2 ? RGB(39, 36, 52) : RGB(34, 33, 47)));
                DrawRectangle(sx, sy, 16, 16, base);
                DrawRectangle(sx, sy, 16, 1, RGB(25, 24, 36)); DrawRectangle(sx, sy, 1, 16, RGB(25, 24, 36));
                DrawRectangle(sx + 3, sy + 3, 1, 1, RGB(56, 53, 74)); DrawRectangle(sx + 12, sy + 12, 1, 1, RGB(56, 53, 74));
            }
        }
    }
    DrawFloorDecals();

    /* Foundry emblem in the middle of the arena */
    Vector2 c = W2S(V2(WORLD_W * 0.5f, WORLD_H * 0.5f));
    if (c.x > -170 && c.x < viewW + 170 && c.y > -170 && c.y < VH + 170) {
        DrawGear(c, 108.0f, 16, 0.0f, RGB(48, 45, 67), RGB(38, 36, 53));
        DrawGear(c, 72.0f, 12, 0.26f, RGB(42, 40, 60), RGB(58, 52, 74));
        DrawCircleV(c, 18.0f, RGB(46, 43, 64));
        DrawCircleV(c, 10.0f, RGB(34, 32, 48));
        DrawRing(c, 11.0f, 13.0f, 0.0f, 360.0f, 24, RGB(88, 72, 48));
        for (int i = 0; i < 16; ++i) {
            float a = (float)i * (2.0f * PI / 16.0f) + 0.19f;
            Vector2 p = V2(c.x + cosf(a) * 121.0f, c.y + sinf(a) * 121.0f);
            DrawRotRect(p, a, (i % 4 == 0) ? 10.0f : 6.0f, 2.0f, (i % 4 == 0) ? RGB(118, 88, 44) : RGB(62, 56, 78));
        }
        /* faint hazard stripes across the lower emblem */
        for (int i = -2; i <= 2; ++i) {
            DrawRotRect(V2(c.x + (float)i * 15.0f, c.y + 58.0f), -0.7f, 10.0f, 3.0f, RGBA(130, 96, 46, 70));
        }
    }
}

static void DrawHazardStrip(Vector2 a, Vector2 b, bool horizontal, float thickness) {
    /* a..b in world coords, along either x or y, drawn in screen coords */
    float x0 = fminf(a.x, b.x), x1 = fmaxf(a.x, b.x), y0 = fminf(a.y, b.y), y1 = fmaxf(a.y, b.y);
    if (horizontal) {
        if (x1 < camDraw.x - 8 || x0 > camDraw.x + viewW + 8) return;
        int sx0 = (int)fmaxf((float)((int)camDraw.x - 12), x0), sx1 = (int)fminf((float)((int)camDraw.x + viewW + 12), x1);
        sx0 = (sx0 / 10) * 10; if (sx0 < (int)x0) sx0 += 10;
        for (int x = sx0; x < sx1; x += 10) {
            int block = (x / 10) & 1;
            Color col = block ? RGB(96, 74, 36) : RGB(36, 32, 40);
            DrawRectangle(x - (int)camDraw.x, (int)(y0 - camDraw.y), 10, (int)thickness, col);
        }
    } else {
        if (y1 < camDraw.y - 8 || y0 > camDraw.y + VH + 8) return;
        int sy0 = (int)fmaxf((float)((int)camDraw.y - 12), y0), sy1 = (int)fminf((float)((int)camDraw.y + VH + 12), y1);
        sy0 = (sy0 / 10) * 10; if (sy0 < (int)y0) sy0 += 10;
        for (int y = sy0; y < sy1; y += 10) {
            int block = (y / 10) & 1;
            Color col = block ? RGB(96, 74, 36) : RGB(36, 32, 40);
            DrawRectangle((int)(x0 - camDraw.x), y - (int)camDraw.y, (int)thickness, 10, col);
        }
    }
}

static void DrawWallsLayer(void) {
    int cols = WORLD_W / 16, rows = WORLD_H / 16;
    int tx0 = (int)floorf(camDraw.x / 16.0f), tx1 = (int)floorf((camDraw.x + viewW) / 16.0f);
    int ty0 = (int)floorf(camDraw.y / 16.0f), ty1 = (int)floorf((camDraw.y + VH) / 16.0f);
    if (tx0 < 0) tx0 = 0;
    if (ty0 < 0) ty0 = 0;
    if (tx1 > cols - 1) tx1 = cols - 1;
    if (ty1 > rows - 1) ty1 = rows - 1;
    for (int ty = ty0; ty <= ty1; ++ty) {
        for (int tx = tx0; tx <= tx1; ++tx) {
            if (!(tx < 2 || tx >= cols - 2 || ty < 2 || ty >= rows - 2)) continue;
            int sx = tx * 16 - (int)camDraw.x, sy = ty * 16 - (int)camDraw.y;
            if (assets.wallOk) {
                DrawTextureRec(assets.wall, (Rectangle){ 0, 0, 16, 16 }, V2((float)sx, (float)sy), WHITE);
            } else {
                DrawRectangle(sx, sy, 16, 16, RGB(43, 40, 58));
                DrawRectangle(sx, sy, 16, 1, RGB(28, 26, 40)); DrawRectangle(sx, sy, 1, 16, RGB(28, 26, 40));
                DrawRectangle(sx + 2, sy + 2, 12, 1, RGB(58, 54, 78));
                DrawRectangle(sx + 4, sy + 4, 1, 1, RGB(22, 20, 32)); DrawRectangle(sx + 11, sy + 11, 1, 1, RGB(22, 20, 32));
            }
        }
    }
    /* inner arena hazard border + drop shadow line */
    int x0 = WALL_T, y0 = WALL_T, x1 = WORLD_W - WALL_T, y1 = WORLD_H - WALL_T;
    int sx0 = x0 - (int)camDraw.x, sy0 = y0 - (int)camDraw.y, sx1 = x1 - (int)camDraw.x, sy1 = y1 - (int)camDraw.y;
    DrawRectangle(sx0, sy0, sx1 - sx0, 1, RGBA(0, 0, 0, 110));
    DrawRectangle(sx0, sy1, sx1 - sx0, 1, RGBA(0, 0, 0, 130));
    DrawRectangle(sx0, sy0, 1, sy1 - sy0, RGBA(0, 0, 0, 110));
    DrawRectangle(sx1, sy0, 1, sy1 - sy0, RGBA(0, 0, 0, 130));
    DrawHazardStrip(V2(x0, y0 - 5), V2(x1, y0 - 5), true, 4.0f);
    DrawHazardStrip(V2(x0, y0 + 1), V2(x1, y0 + 1), true, 0.0f);
    DrawHazardStrip(V2(x0, y1 + 2), V2(x1, y1 + 2), true, 4.0f);
    DrawHazardStrip(V2(x0 - 5, y0), V2(x0 - 5, y1), false, 4.0f);
    DrawHazardStrip(V2(x1 + 2, y0), V2(x1 + 2, y1), false, 4.0f);
}

static void DrawPillarAt(Vector2 wp) {
    if (!OnScreen(wp, 40.0f)) return;
    Vector2 s = W2S(wp);
    DrawEllipse((int)s.x + 3, (int)s.y + 6, 17, 9, RGBA(0, 0, 0, 95));
    if (assets.pillarOk) {
        DrawTexture(assets.pillar, (int)s.x - 16, (int)s.y - 16, WHITE);
    } else {
        DrawGear(s, 16.0f, 10, globalTime * 0.35f, RGB(52, 49, 72), RGB(18, 17, 28));
        float pu = 0.5f + 0.5f * sinf(globalTime * 3.0f + wp.x);
        DrawCircleV(s, 5.0f, RGB(24, 22, 36));
        DrawCircleV(s, 3.2f, MixColor(RGB(40, 130, 134), C_CYAN, pu));
        DrawCircleV(s, 1.4f, C_CREAM);
    }
    /* pulsing core glint (drawn additively-ish with alpha) */
    float pu = 0.5f + 0.5f * sinf(globalTime * 2.2f + wp.x * 0.01f + wp.y * 0.01f);
    DrawRing(s, 5.0f + pu * 2.0f, 5.8f + pu * 2.0f, 0.0f, 360.0f, 18, FadeC(C_CYAN, 0.10f + 0.12f * pu));
}

static void DrawBackdropWorld(void) {
    DrawFloorLayer();
    DrawWallsLayer();
    for (int i = 0; i < PILLAR_COUNT; ++i) DrawPillarAt(pillars[i].pos);
}

/* ------------------------------------------------------------------------- */
/*  Drops, rifts, crates                                                      */
/* ------------------------------------------------------------------------- */
static void DrawScrapDrop(Drop *d, Vector2 s) {
    float bob = sinf(d->bob) * 1.6f;
    float x = floorf(s.x), y = floorf(s.y + bob);
    Color gold = (d->value >= 2) ? C_AMBER : C_YELLOW;
    DrawEllipse((int)s.x, (int)(s.y + 4), 4, 2, RGBA(0, 0, 0, 70));
    float tw = 0.5f + 0.5f * sinf(d->bob * 2.3f + d->angle);
    if (d->value >= 2) {
        DrawRectangle((int)x - 3, (int)y - 1, 7, 3, C_INK);
        DrawRectangle((int)x - 1, (int)y - 3, 3, 7, C_INK);
        DrawRectangle((int)x - 2, (int)y - 1, 5, 3, gold);
        DrawRectangle((int)x - 1, (int)y - 2, 3, 5, gold);
        DrawRectangle((int)x - 1, (int)y - 1, 2, 2, C_CREAM);
    } else {
        DrawRectangle((int)x - 2, (int)y, 5, 1, C_INK);
        DrawRectangle((int)x, (int)y - 2, 1, 5, C_INK);
        DrawRectangle((int)x - 1, (int)y, 3, 1, gold);
        DrawRectangle((int)x, (int)y - 1, 1, 3, gold);
        if (tw > 0.72f) DrawRectangle((int)x - 1, (int)y - 1, 1, 1, C_CREAM);
    }
}

static bool CrateTexture(WeaponType w, Texture2D **tex) {
    switch (w) {
        case WPN_SCATTER: *tex = &assets.pickupShotgun; return assets.pickupShotgunOk;
        case WPN_SMG: *tex = &assets.pickupSmg; return assets.pickupSmgOk;
        case WPN_RAIL: *tex = &assets.pickupRailgun; return assets.pickupRailgunOk;
        case WPN_CANNON: *tex = &assets.pickupCannon; return assets.pickupCannonOk;
        default: *tex = NULL; return false;
    }
}

static void DrawCrateFallback(WeaponType w, Vector2 center) {
    Color col = WeaponColor(w);
    int x = (int)center.x - 8, y = (int)center.y - 8;
    DrawRectangle(x, y, 16, 16, C_INK);
    DrawRectangle(x + 1, y + 1, 14, 14, RGB(52, 48, 68));
    DrawRectangle(x + 2, y + 2, 12, 3, col);
    DrawRectangle(x + 2, y + 11, 12, 3, col);
    DrawRectangle(x + 3, y + 6, 10, 3, WeaponColorAlt(w));
    DrawRectangle(x + 6, y + 5, 6, 2, col);
    DrawRectangle(x + 3, y + 6, 2, 4, C_INK);
    DrawRectangle(x + 11, y + 6, 2, 3, C_INK);
}

static void DrawDropsLayer(void) {
    for (int i = 0; i < MAX_DROPS; ++i) {
        Drop *d = &drops[i];
        if (!d->active) continue;
        if (!OnScreen(d->pos, 40.0f)) continue;
        Vector2 s = W2S(d->pos);
        if (d->type == DROP_SCRAP) {
            DrawScrapDrop(d, s);
        } else if (d->type == DROP_HEALTH) {
            if (d->life < 6.0f && ((int)(globalTime * 12.0f) & 1)) continue;
            float bob = sinf(d->bob) * 1.8f;
            DrawEllipse((int)s.x, (int)(s.y + 6), 7, 3, RGBA(0, 0, 0, 90));
            DrawRing(s, 9.0f, 10.5f, 0.0f, 360.0f, 20, FadeC(C_GREEN, 0.22f + 0.12f * (0.5f + 0.5f * sinf(globalTime * 5.0f))));
            if (assets.pickupHealthOk) DrawTexture(assets.pickupHealth, (int)s.x - 8, (int)(s.y - 8 + bob), WHITE);
            else {
                DrawRectangle((int)s.x - 6, (int)(s.y - 6 + bob), 12, 12, C_INK);
                DrawRectangle((int)s.x - 5, (int)(s.y - 5 + bob), 10, 10, C_CREAM);
                DrawRectangle((int)s.x - 1, (int)(s.y - 4 + bob), 2, 8, C_RED);
                DrawRectangle((int)s.x - 4, (int)(s.y - 1 + bob), 8, 2, C_RED);
            }
        } else if (d->type == DROP_WEAPON) {
            WeaponType w = (WeaponType)d->weapon;
            Color col = WeaponColor(w);
            float bob = sinf(d->bob * 0.85f + d->angle) * 1.6f;
            float pulse = 0.5f + 0.5f * sinf(globalTime * 3.4f + d->angle);
            DrawEllipse((int)s.x, (int)s.y + 7, 9, 4, RGBA(0, 0, 0, 95));
            /* light pillar */
            DrawRectangle((int)s.x - 5, (int)s.y - 26, 10, 22, FadeC(col, 0.06f + 0.04f * pulse));
            DrawRectangle((int)s.x - 1, (int)s.y - 30, 2, 26, FadeC(col, 0.22f + 0.12f * pulse));
            DrawRing(s, 10.0f + pulse * 1.5f, 11.5f + pulse * 1.5f, 0.0f, 360.0f, 24, FadeC(col, 0.30f + 0.20f * pulse));
            Texture2D *tex = NULL;
            if (CrateTexture(w, &tex)) {
                DrawTexture(*tex, (int)s.x - 8, (int)(s.y - 8 + bob), WHITE);
            } else {
                DrawCrateFallback(w, V2(s.x, s.y + bob));
            }
            /* floating name tag */
            const char *name = WEAPONS[w].name;
            int tw = TextWidthPx(name, 1);
            DrawRectangle((int)s.x - tw / 2 - 3, (int)s.y - 28, tw + 6, 10, RGBA(12, 11, 20, 175));
            DrawTextPx(name, (int)s.x - tw / 2, (int)s.y - 26, 1, col);
            /* tiny sparkles orbiting the crate */
            for (int k = 0; k < 2; ++k) {
                float a = globalTime * 1.6f + (float)k * PI + d->angle;
                Vector2 sp = V2(s.x + cosf(a) * 12.0f, s.y - 3.0f + sinf(a) * 4.0f);
                DrawRectangle((int)sp.x, (int)sp.y, 2, 2, FadeC(C_CREAM, 0.5f + 0.4f * sinf(globalTime * 6.0f + (float)k)));
            }
        }
    }
}

static void DrawRiftsLayer(void) {
    for (int i = 0; i < MAX_RIFTS; ++i) {
        Rift *r = &rifts[i];
        if (!r->active) continue;
        if (!OnScreen(r->pos, 80.0f)) continue;
        Vector2 s = W2S(r->pos);
        float prog = 1.0f - r->timer / r->duration;
        bool boss = (r->type == EN_BOSS);
        Color col = r->elite ? C_YELLOW : EnemyColor(r->type);
        float R = boss ? 31.0f : (r->elite ? 15.0f : 12.0f);
        float pulse = 0.5f + 0.5f * sinf(globalTime * 16.0f + (float)i);
        DrawCircleV(s, R * 0.68f, RGBA(12, 8, 16, 165));
        DrawRing(s, R * 0.68f, R * (0.78f + 0.07f * pulse), 0.0f, 360.0f, 28, FadeC(C_RED, 0.72f));
        /* rotating seal arcs */
        for (int k = 0; k < 3; ++k) {
            float a = globalTime * 2.6f * ((k & 1) ? -1.0f : 1.0f) + (float)k * 2.094f;
            DrawRing(s, R * (1.04f + 0.06f * pulse), R * (1.04f + 0.06f * pulse) + 2.0f, a * RAD2DEG, (a + 0.9f) * RAD2DEG, 10, FadeC(col, 0.85f));
        }
        /* closing ring */
        float shrink = R * (2.3f - 1.55f * prog);
        DrawRing(s, shrink, shrink + 1.5f, 0.0f, 360.0f, 28, FadeC(C_ORANGE, 0.8f));
        /* danger teeth */
        int teeth = boss ? 10 : 6;
        for (int k = 0; k < teeth; ++k) {
            float a = (float)k * (2.0f * PI / (float)teeth) + globalTime * 0.7f;
            Vector2 p = V2(s.x + cosf(a) * R * 1.22f, s.y + sinf(a) * R * 1.22f);
            DrawRotRect(p, a, R * 0.28f, 2.0f, FadeC(C_RED, 0.55f + 0.35f * pulse));
        }
        if (boss) {
            DrawTextPxCenteredShadow("!!", s.x, s.y - 7, 2, C_CREAM, C_INK);
            DrawTextPxCenteredShadow("DANGER", s.x, s.y + R + 10.0f, 1, C_ORANGE, C_INK);
        } else {
            DrawTextPxCenteredShadow("!", s.x, s.y - 7, 2, C_CREAM, C_INK);
        }
    }
}

/* ------------------------------------------------------------------------- */
/*  Enemy sprites and telegraphs                                              */
/* ------------------------------------------------------------------------- */
static bool EnemyTexture(EnemyType t, Texture2D **tex, int *fw, int *frames) {
    switch (t) {
        case EN_GRUNT: *tex = &assets.grunt; *fw = 16; *frames = 2; return assets.gruntOk;
        case EN_RUNNER: *tex = &assets.runner; *fw = 16; *frames = 2; return assets.runnerOk;
        case EN_SPITTER: *tex = &assets.spitter; *fw = 16; *frames = 2; return assets.spitterOk;
        case EN_SPLITTER: *tex = &assets.splitter; *fw = 16; *frames = 2; return assets.splitterOk;
        case EN_BRUTE: *tex = &assets.brute; *fw = 24; *frames = 2; return assets.bruteOk;
        case EN_BOSS: *tex = &assets.boss; *fw = 48; *frames = 2; return assets.bossOk;
        case EN_MINI: *tex = &assets.splitter; *fw = 16; *frames = 2; return assets.splitterOk;
        default: return false;
    }
}

static void DrawEnemyFallback(Enemy *e, Vector2 s, float angleDeg) {
    float r = e->radius;
    Color col = EnemyColor(e->type);
    switch (e->type) {
        case EN_RUNNER:
            DrawPoly(s, 4, r + 2.0f, angleDeg + 45.0f, C_INK);
            DrawPoly(s, 4, r, angleDeg + 45.0f, col);
            DrawCircleV(V2(s.x + cosf(e->angle) * r * 0.4f, s.y + sinf(e->angle) * r * 0.4f), 1.5f, C_CREAM);
            break;
        case EN_SPITTER:
            DrawCircleV(s, r + 1.5f, C_INK); DrawCircleV(s, r, col);
            DrawCircleV(s, r * 0.45f, C_CREAM);
            DrawRotRect(V2(s.x + cosf(e->angle) * (r + 2.0f), s.y + sinf(e->angle) * (r + 2.0f)), e->angle, 5.0f, 4.0f, C_INK);
            break;
        case EN_SPLITTER:
        case EN_MINI: {
            Vector2 a = V2(s.x - cosf(e->angle) * r * 0.25f, s.y - r * 0.25f);
            Vector2 b = V2(s.x + cosf(e->angle) * r * 0.25f, s.y + r * 0.25f);
            float rr = r * 0.85f;
            DrawCircleV(a, rr + 1.5f, C_INK); DrawCircleV(b, rr + 1.5f, C_INK);
            DrawCircleV(a, rr, col); DrawCircleV(b, rr, col);
            DrawCircleV(V2(s.x, s.y), r * 0.4f, C_INK);
            DrawCircleV(V2(s.x + cosf(e->angle) * r * 0.45f, s.y + sinf(e->angle) * r * 0.45f), 1.3f, C_CREAM);
        } break;
        case EN_BOSS:
            DrawGear(s, r + 5.0f, 12, globalTime * 0.5f, C_INK, RGBA(0, 0, 0, 0));
            DrawGear(s, r + 2.5f, 12, globalTime * 0.5f, RGB(70, 74, 96), RGB(16, 15, 24));
            DrawCircleV(s, r * 0.52f, C_INK);
            DrawCircleV(s, r * 0.42f, e->enraged ? C_RED : C_ORANGE);
            DrawCircleV(s, r * 0.22f, C_YELLOW);
            DrawCircleV(V2(s.x + cosf(e->angle) * r * 0.55f, s.y + sinf(e->angle) * r * 0.55f), 2.5f, C_CREAM);
            break;
        case EN_BRUTE:
            DrawCircleV(s, r + 2.0f, C_INK); DrawCircleV(s, r, col);
            DrawCircleV(V2(s.x - 3, s.y - 3), r * 0.55f, RGB(150, 172, 200));
            DrawRotRect(V2(s.x + cosf(e->angle) * r * 0.5f, s.y + sinf(e->angle) * r * 0.5f), e->angle, r * 0.8f, r * 0.5f, RGB(60, 68, 90));
            DrawCircleV(V2(s.x + cosf(e->angle) * r * 0.65f, s.y + sinf(e->angle) * r * 0.65f), 2.0f, C_ORANGE);
            break;
        default:
            DrawCircleV(s, r + 1.5f, C_INK); DrawCircleV(s, r, col);
            DrawCircleV(V2(s.x - 2, s.y - 2), r * 0.45f, MixColor(col, C_CREAM, 0.35f));
            DrawCircleV(V2(s.x + cosf(e->angle) * r * 0.55f, s.y + sinf(e->angle) * r * 0.55f), 1.6f, C_YELLOW);
            DrawRotRect(V2(s.x + cosf(e->angle + 0.6f) * (r + 2.0f), s.y + sinf(e->angle + 0.6f) * (r + 2.0f)), e->angle + 0.6f, 5.0f, 2.0f, C_INK);
            DrawRotRect(V2(s.x + cosf(e->angle - 0.6f) * (r + 2.0f), s.y + sinf(e->angle - 0.6f) * (r + 2.0f)), e->angle - 0.6f, 5.0f, 2.0f, C_INK);
            break;
    }
}

static void DrawLineTelegraph(Vector2 from, Vector2 dir, float length, float progress, Color col, float width) {
    Vector2 end = V2Add(from, V2Scale(dir, length));
    DrawLineEx(from, end, width + 3.0f, RGBA(0, 0, 0, (unsigned char)(70 + 60 * progress)));
    DrawLineEx(from, end, width, FadeC(col, 0.35f + 0.45f * progress));
    /* animated chevrons marching along the line */
    float march = fmodf(globalTime * 90.0f, 28.0f);
    for (float d = 18.0f + march; d < length - 8.0f; d += 28.0f) {
        Vector2 p = V2Add(from, V2Scale(dir, d));
        Vector2 perp = V2Perp(dir);
        Vector2 c1 = V2Add(p, V2Add(V2Scale(dir, 5.0f), V2Scale(perp, 5.0f)));
        Vector2 c2 = V2Add(p, V2Add(V2Scale(dir, 5.0f), V2Scale(perp, -5.0f)));
        DrawLineEx(p, c1, 1.6f, FadeC(C_CREAM, 0.55f + 0.3f * progress));
        DrawLineEx(p, c2, 1.6f, FadeC(C_CREAM, 0.55f + 0.3f * progress));
    }
}

static void DrawEnemyTelegraph(Enemy *e, Vector2 s, Vector2 playerS, float progress) {
    Vector2 toPlayer = V2Sub(player.pos, e->pos);
    float dist = V2Len(toPlayer);
    Vector2 dir = dist > 0.001f ? V2Scale(toPlayer, 1.0f / dist) : V2(1, 0);

    if (e->type == EN_SPITTER && e->aiState == 1) {
        Vector2 md = V2Add(s, V2Scale(V2FromAngle(e->angle), e->radius + 5.0f));
        DrawCircleV(md, 2.5f + progress * 2.2f, FadeC(EnemyColor(e->type), 0.9f));
        DrawRing(md, 4.0f + progress * 3.0f, 5.2f + progress * 3.0f, 0.0f, 360.0f, 16, FadeC(C_CREAM, 0.55f));
        DrawRing(md, 6.5f + progress * 4.0f, 7.2f + progress * 4.0f, 0.0f, 360.0f, 16, FadeC(EnemyColor(e->type), 0.35f));
    }
    if (e->type == EN_BRUTE) {
        if (e->aiState == 1) {
            DrawLineTelegraph(s, V2FromAngle(e->angle), 118.0f, progress, C_RED, 3.0f);
            Vector2 end = V2Add(s, V2Scale(V2FromAngle(e->angle), 118.0f));
            DrawRing(end, 5.0f, 6.5f, 0.0f, 360.0f, 16, FadeC(C_RED, 0.55f + 0.35f * progress));
        } else if (e->aiState == 2) {
            Vector2 back = V2Scale(e->chargeDir, -1.0f);
            for (int k = 0; k < 3; ++k) {
                Vector2 off = V2Scale(V2Perp(e->chargeDir), (float)(k - 1) * 7.0f);
                Vector2 a = V2Add(V2Add(s, off), V2Scale(back, e->radius + 2.0f));
                Vector2 b = V2Add(a, V2Scale(back, 14.0f + (float)k * 4.0f));
                DrawLineEx(a, b, 2.0f, FadeC(C_ORANGE, 0.45f));
            }
        }
    }
    if (e->type == EN_BOSS) {
        if (e->aiState == 1) {
            int n = 12 + bossTier * 2 + (e->enraged ? 4 : 0);
            if (n > 26) n = 26;
            float r1 = e->radius + 9.0f + 28.0f * (1.0f - progress);
            DrawRing(s, r1, r1 + 2.0f, 0.0f, 360.0f, 44, FadeC(C_ORANGE, 0.35f + 0.35f * progress));
            DrawRing(s, e->radius + 5.0f, e->radius + 7.0f, 0.0f, 360.0f, 40, FadeC(C_YELLOW, 0.30f + 0.35f * progress));
            for (int k = 0; k < n; ++k) {
                float a = (float)k * (2.0f * PI / (float)n);
                Vector2 d = V2FromAngle(a);
                Vector2 p1 = V2Add(s, V2Scale(d, e->radius + 12.0f));
                Vector2 p2 = V2Add(s, V2Scale(d, e->radius + 22.0f + 8.0f * progress));
                DrawLineEx(p1, p2, 2.0f, FadeC(C_RED, 0.45f + 0.35f * progress));
            }
        } else if (e->aiState == 2) {
            int fan = 5 + (e->enraged ? 2 : 0);
            float step = 0.15f;
            float base = atan2f(dir.y, dir.x);
            for (int k = 0; k < fan; ++k) {
                float a = base + ((float)k - (float)(fan - 1) * 0.5f) * step;
                Vector2 d = V2FromAngle(a);
                Vector2 p1 = V2Add(s, V2Scale(d, e->radius + 4.0f));
                Vector2 p2 = V2Add(s, V2Scale(d, e->radius + 54.0f + 22.0f * progress));
                DrawLineEx(p1, p2, 1.6f, FadeC(C_PINK, 0.30f + 0.45f * progress));
                DrawCircleV(p2, 2.0f, FadeC(C_PINK, 0.5f + 0.4f * progress));
            }
            float arcR = e->radius + 40.0f;
            DrawRing(s, arcR, arcR + 1.5f, (base - 0.4f) * RAD2DEG, (base + 0.4f) * RAD2DEG, 20, FadeC(C_PINK, 0.35f + 0.3f * progress));
        } else if (e->aiState == 3) {
            DrawLineTelegraph(s, e->chargeDir, 230.0f, progress, C_RED, 6.0f);
            Vector2 end = V2Add(s, V2Scale(e->chargeDir, 230.0f));
            DrawRing(end, 8.0f + progress * 4.0f, 10.0f + progress * 4.0f, 0.0f, 360.0f, 20, FadeC(C_RED, 0.5f + 0.4f * progress));
        } else if (e->aiState == 4) {
            Vector2 back = V2Scale(e->chargeDir, -1.0f);
            for (int k = 0; k < 5; ++k) {
                Vector2 off = V2Scale(V2Perp(e->chargeDir), (float)(k - 2) * 9.0f);
                Vector2 a = V2Add(V2Add(s, off), V2Scale(back, e->radius + 4.0f));
                DrawLineEx(a, V2Add(a, V2Scale(back, 22.0f + (float)(k % 2) * 12.0f)), 2.0f, FadeC(C_ORANGE, 0.45f));
            }
        } else if (e->aiState == 5) {
            float r1 = e->radius + 8.0f + progress * 16.0f;
            DrawRing(s, r1, r1 + 2.5f, 0.0f, 360.0f, 44, FadeC(C_ORANGE, 0.45f + 0.35f * sinf(globalTime * 18.0f)));
            DrawRing(s, r1 + 7.0f, r1 + 9.0f, 0.0f, 360.0f, 44, FadeC(C_YELLOW, 0.25f + 0.25f * progress));
            int count = 2 + bossTier;
            for (int i = 0; i < count; ++i) {
                float a = 2.0f * PI * ((float)i / (float)count) + RandF(0.0f, 0.0f) + 0.2f;
                Vector2 pos = V2(s.x + cosf(a) * (e->radius + 34.0f), s.y + sinf(a) * (e->radius + 34.0f));
                DrawRing(pos, 7.0f + 3.0f * sinf(globalTime * 10.0f + (float)i), 9.0f, 0.0f, 360.0f, 18, FadeC(C_RED, 0.70f));
            }
        }
    }
    (void)playerS;
}

static void DrawEnemy(Enemy *e) {
    Vector2 s = W2S(e->pos);
    float radius = e->radius;
    Color col = EnemyColor(e->type);

    /* shadow */
    DrawEllipse((int)s.x + 2, (int)(s.y + radius * 0.72f), radius * 0.95f, radius * 0.42f, RGBA(0, 0, 0, 205));
    if (e->type == EN_BOSS) DrawEllipse((int)s.x + 3, (int)(s.y + radius * 0.8f), radius * 1.25f, radius * 0.55f, RGBA(0, 0, 0, 120));

    /* elite & enrage auras */
    if (e->elite) {
        float p = 0.5f + 0.5f * sinf(globalTime * 5.0f + e->seed);
        DrawRing(s, radius + 2.5f + p * 0.8f, radius + 4.0f + p * 0.8f, 0.0f, 360.0f, 24, FadeC(C_YELLOW, 0.45f + 0.25f * p));
    }
    if (e->type == EN_BOSS) {
        float cha = (e->aiState > 0) ? (0.5f + 0.5f * sinf(globalTime * 16.0f)) : 0.35f;
        Color aura = e->enraged ? C_RED : C_ORANGE;
        DrawCircleV(s, radius + 5.0f, FadeC(aura, 0.08f + 0.06f * cha));
        DrawRing(s, radius + 4.0f, radius + 6.0f, 0.0f, 360.0f, 40, FadeC(aura, 0.35f + 0.25f * cha));
    }

    /* attack telegraphs drawn underneath the sprites */
    float progress = 1.0f;
    if (e->aiState == 1 || e->aiState == 2 || e->aiState == 3 || e->aiState == 5) progress = Clampf(1.0f - e->stateTimer / ((e->type == EN_BOSS) ? 0.75f : 0.65f), 0.0f, 1.0f);
    DrawEnemyTelegraph(e, s, W2S(player.pos), progress);

    Texture2D *tex = NULL;
    int fw = 16, frames = 2;
    bool hasTex = EnemyTexture(e->type, &tex, &fw, &frames);
    float destSize = (float)fw;
    if (e->type == EN_MINI) destSize = 10.0f;
    int frame = ((int)(e->animT * 5.0f)) % frames;
    float angleDeg = e->angle * RAD2DEG; /* asset frames face +X; DrawTexturePro rotates clockwise */
    Color tint = e->elite ? RGB(255, 246, 214) : WHITE;
    if (e->hitFlash > 0.0f) {
        float k = Clampf(e->hitFlash / 0.09f, 0.0f, 1.0f);
        tint = MixColor(tint, RGB(255, 255, 255), 0.55f * k);
    }
    if (hasTex) {
        DrawTexturePro(*tex, (Rectangle){ (float)(frame * fw), 0, (float)fw, (float)fw }, (Rectangle){ s.x, s.y, destSize, destSize },
                       (Vector2){ destSize * 0.5f, destSize * 0.5f }, angleDeg, tint);
    } else {
        DrawEnemyFallback(e, s, angleDeg);
    }
    if (e->hitFlash > 0.0f) {
        float k = Clampf(e->hitFlash / 0.09f, 0.0f, 1.0f);
        DrawCircleV(s, radius * 0.72f, FadeC(C_CREAM, 0.30f * k));
    }

    /* health bar for wounded enemies */
    if (e->type != EN_BOSS && e->hp < e->maxHp - 0.01f) {
        int bw = (int)fmaxf(14.0f, radius * 2.3f);
        int bx = (int)s.x - bw / 2;
        int by = (int)(s.y - radius - 10.0f);
        DrawRectangle(bx - 1, by - 1, bw + 2, 4, RGBA(15, 13, 22, 220));
        DrawRectangle(bx, by, bw, 2, RGBA(60, 26, 34, 255));
        int fw2 = (int)roundf((float)bw * Clampf(e->hp / e->maxHp, 0.0f, 1.0f));
        DrawRectangle(bx, by, fw2, 2, e->elite ? C_YELLOW : col);
    }
}

static void DrawEnemiesLayer(void) {
    for (int pass = 0; pass < 2; ++pass) {
        for (int i = 0; i < MAX_ENEMIES; ++i) {
            Enemy *e = &enemies[i];
            if (!e->active) continue;
            if ((e->type == EN_BOSS) != (pass == 1)) continue;
            if (!OnScreen(e->pos, 90.0f)) continue;
            DrawEnemy(e);
        }
    }
}

/* ------------------------------------------------------------------------- */
/*  Player, guns, particles, bullets                                          */
/* ------------------------------------------------------------------------- */
static void DrawPlayerGun(WeaponType wt, Vector2 worldCenter, float angle, float recoilPx) {
    Vector2 s = W2S(worldCenter);
    Vector2 dir = V2FromAngle(angle);
    Vector2 perp = V2Perp(dir);
    /* apply recoil along the aim direction */
    Vector2 base = V2Add(s, V2Scale(dir, -recoilPx * 0.65f));
    Color body = WeaponColorAlt(wt);
    Color accent = WeaponColor(wt);
    Color ink = C_INK;
    #define GUNRECT(along, across, len, wid, col) DrawRotRect(V2Add(base, V2Add(V2Scale(dir, (along)), V2Scale(perp, (across)))), angle, (len), (wid), (col))
    switch (wt) {
        case WPN_PISTOL:
            GUNRECT(5.0f, 0.8f, 10.0f, 5.0f, ink);
            GUNRECT(5.5f, 0.8f, 8.0f, 3.0f, body);
            GUNRECT(8.0f, 0.2f, 4.0f, 1.0f, accent);
            GUNRECT(10.5f, 0.8f, 2.5f, 3.2f, ink);
            break;
        case WPN_SCATTER:
            GUNRECT(7.0f, 0.8f, 14.0f, 7.0f, ink);
            GUNRECT(7.2f, 0.8f, 12.0f, 5.0f, body);
            GUNRECT(11.0f, -0.8f, 6.0f, 1.2f, accent);
            GUNRECT(11.0f, 1.6f, 6.0f, 1.2f, C_CREAM);
            GUNRECT(1.5f, 1.6f, 5.0f, 4.0f, ink);
            GUNRECT(1.8f, 1.6f, 4.0f, 2.4f, RGB(110, 70, 44));
            break;
        case WPN_SMG:
            GUNRECT(6.0f, 0.8f, 12.0f, 6.0f, ink);
            GUNRECT(6.2f, 0.8f, 10.0f, 4.0f, body);
            GUNRECT(8.5f, 0.2f, 5.0f, 1.0f, accent);
            GUNRECT(5.0f, 3.0f, 3.0f, 5.0f, ink);
            GUNRECT(5.2f, 3.0f, 2.2f, 4.0f, RGB(80, 92, 110));
            GUNRECT(11.6f, 0.8f, 2.4f, 2.2f, ink);
            break;
        case WPN_RAIL:
            GUNRECT(9.0f, 0.8f, 20.0f, 6.0f, ink);
            GUNRECT(9.0f, 0.8f, 18.0f, 3.6f, body);
            GUNRECT(4.0f, 0.8f, 2.0f, 6.0f, accent);
            GUNRECT(8.0f, 0.8f, 2.0f, 6.0f, accent);
            GUNRECT(12.0f, 0.8f, 2.0f, 6.0f, accent);
            GUNRECT(16.5f, 0.8f, 2.6f, 2.6f, C_CREAM);
            GUNRECT(18.5f, 0.2f, 3.0f, 1.0f, accent);
            break;
        case WPN_CANNON:
            GUNRECT(6.0f, 0.8f, 12.0f, 9.0f, ink);
            GUNRECT(6.0f, 0.8f, 10.0f, 7.0f, body);
            GUNRECT(9.0f, 0.8f, 4.0f, 2.0f, accent);
            GUNRECT(11.0f, 0.8f, 4.0f, 6.0f, RGB(72, 56, 46));
            DrawCircleV(V2Add(base, V2Scale(dir, 13.0f)), 2.3f, ink);
            DrawCircleV(V2Add(base, V2Scale(dir, 13.0f)), 1.3f, accent);
            break;
        default: break;
    }
    #undef GUNRECT
}

static void DrawPlayerLayer(void) {
    if (gameState == ST_GAMEOVER || playerDeadHandled || player.hp <= 0.0f) return;
    Vector2 s = W2S(player.pos);
    Vector2 aimDir = V2FromAngle(player.aimAngle);
    float aimDeg = player.aimAngle * RAD2DEG;

    /* dash afterimages first */
    for (int i = 0; i < MAX_PARTICLES; ++i) {
        Particle *p = &particles[i];
        if (!p->active || p->type != PT_GHOST) continue;
        Vector2 gs = W2S(p->pos);
        float a = Clampf(p->life / p->maxLife, 0.0f, 1.0f) * 0.55f;
        if (assets.playerOk) {
            DrawTexturePro(assets.player, (Rectangle){ 0, 0, 16, 16 }, (Rectangle){ gs.x, gs.y, 16, 16 }, V2(8, 8), p->rot * RAD2DEG, FadeC(C_CYAN, a));
        } else {
            DrawCircleV(gs, 7.0f, FadeC(C_CYAN, a));
        }
    }

    DrawEllipse((int)s.x + 1, (int)(s.y + 7.0f), 7.0f, 3.2f, RGBA(0, 0, 0, 105));

    /* readiness ring under player */
    if (player.dashCd <= 0.0f && !player.dashing) {
        float pu = 0.5f + 0.5f * sinf(globalTime * 4.0f);
        DrawRing(s, 10.0f, 11.0f, 0.0f, 360.0f, 22, FadeC(C_CYAN, 0.10f + 0.10f * pu));
    }

    float blink = 1.0f;
    if (player.invuln > 0.0f) blink = (((int)(globalTime * 22.0f)) & 1) ? 0.55f : 1.0f;
    Color tint = WHITE;
    if (player.hitFlash > 0.0f) tint = RGB(255, 190, 180);
    float bob = player.moving && !player.dashing ? sinf(player.walkT) * 0.7f : 0.0f;
    int frame = (int)(player.walkT * 0.9f) & 1;
    if (!player.moving) frame = 0;

    if (assets.playerOk) {
        DrawTexturePro(assets.player, (Rectangle){ (float)(frame * 16), 0, 16, 16 },
                       (Rectangle){ s.x, s.y + bob, 16, 16 }, V2(8, 8), aimDeg, FadeC(tint, blink));
    } else {
        DrawCircleV(s, 7.5f, C_INK);
        DrawCircleV(s, 6.2f, C_AMBER);
        DrawCircleV(V2(s.x - 2, s.y - 2), 3.0f, RGB(255, 222, 150));
        DrawRotRect(V2(s.x + aimDir.x * 4.5f, s.y + aimDir.y * 4.5f), player.aimAngle, 4.0f, 4.5f, C_CYAN);
    }

    /* gun above body */
    DrawPlayerGun((player.weapon == 1 && player.hasSpecial) ? player.special : WPN_PISTOL, player.pos, player.aimAngle, player.recoil);

    /* muzzle flash */
    if (player.muzzleFlash > 0.0f) {
        Vector2 m = W2S(player.muzzle);
        float k = Clampf(player.muzzleFlash / 0.065f, 0.0f, 1.0f);
        Color fc = WeaponColor((player.weapon == 1 && player.hasSpecial) ? player.special : WPN_PISTOL);
        Vector2 a = V2Add(m, V2Scale(aimDir, 5.0f + 4.0f * k));
        Vector2 b = V2Add(m, V2Scale(aimDir, -2.0f));
        DrawLineEx(b, a, 4.0f, FadeC(fc, 0.85f * k));
        DrawLineEx(b, a, 1.8f, FadeC(C_CREAM, k));
        Vector2 perp = V2Perp(aimDir);
        DrawLineEx(V2Add(m, V2Scale(perp, 4.0f + 2.5f * k)), V2Add(m, V2Scale(perp, -4.0f - 2.5f * k)), 2.0f, FadeC(C_YELLOW, 0.8f * k));
        DrawCircleV(m, 2.0f + 1.5f * k, FadeC(C_CREAM, 0.8f * k));
    }
    if (player.hitFlash > 0.0f) {
        DrawCircleV(s, 8.0f, FadeC(C_RED, Clampf(player.hitFlash / 0.25f, 0.0f, 1.0f) * 0.30f));
    }
    (void)aimDir;
}

static void DrawParticlesLayer(void) {
    for (int i = 0; i < MAX_PARTICLES; ++i) {
        Particle *p = &particles[i];
        if (!p->active || p->type == PT_GHOST) continue;
        Vector2 s = W2S(p->pos);
        if (s.x < -80 || s.x > viewW + 80 || s.y < -80 || s.y > VH + 80) continue;
        float t = Clampf(p->life / p->maxLife, 0.0f, 1.0f);
        switch (p->type) {
            case PT_SQUARE: {
                float sz = p->size * (0.5f + 0.5f * t);
                if (sz < 1.0f) sz = 1.0f;
                DrawRectangle((int)(s.x - sz * 0.5f), (int)(s.y - sz * 0.5f), (int)ceilf(sz), (int)ceilf(sz), FadeC(p->color, t));
            } break;
            case PT_STREAK: {
                Vector2 dir = V2Len(p->vel) > 0.01f ? V2Norm(p->vel) : V2(1, 0);
                Vector2 tail = V2Sub(s, V2Scale(dir, p->size * 4.5f));
                DrawLineEx(tail, s, p->size, FadeC(p->color, t));
            } break;
            case PT_RING: {
                float u = 1.0f - t;
                float ease = 1.0f - u * u; /* fast expansion, soft landing */
                float radius = Lerpf(p->size, p->endSize, ease);
                float thick = fmaxf(1.0f, p->rot);
                if (radius > thick * 0.5f + 0.5f) {
                    DrawRing(s, radius - thick * 0.5f, radius + thick * 0.5f, 0.0f, 360.0f, 44, FadeC(p->color, t * 0.92f));
                }
            } break;
            case PT_SMOKE: {
                DrawCircleV(s, p->size, FadeC(p->color, t * 0.85f));
            } break;
            case PT_SPARKLE: {
                float sz = p->size * (0.4f + 0.6f * t);
                int len = (int)fmaxf(2.0f, sz * 2.0f);
                DrawRectangle((int)s.x - len, (int)s.y, len * 2 + 1, 1, FadeC(p->color, t));
                DrawRectangle((int)s.x, (int)s.y - len, 1, len * 2 + 1, FadeC(p->color, t));
                DrawRectangle((int)s.x - 1, (int)s.y - 1, 3, 3, FadeC(C_CREAM, t));
            } break;
            case PT_POLYGON: {
                DrawRotRect(s, p->rot, 3.0f, 2.0f, C_INK);
                DrawRotRect(s, p->rot, 2.2f, 1.2f, FadeC(p->color, fminf(1.0f, t * 1.5f)));
            } break;
            default: break;
        }
    }
}

static void DrawBulletsLayer(void) {
    for (int i = 0; i < MAX_BULLETS; ++i) {
        Bullet *b = &bullets[i];
        if (!b->active) continue;
        if (!OnScreen(b->pos, 30.0f)) continue;
        Vector2 s = W2S(b->pos);
        if (b->fromPlayer) {
            Vector2 dir = V2Norm(b->vel);
            Color col = b->color;
            if (b->crit) col = MixColor(col, C_CREAM, 0.55f);
            if (b->weapon == WPN_RAIL) {
                Vector2 tail = V2Sub(s, V2Scale(dir, 22.0f));
                DrawLineEx(tail, s, 6.0f, C_INK);
                DrawLineEx(tail, s, 3.6f, FadeC(C_PINK, 0.55f));
                DrawLineEx(V2Sub(s, V2Scale(dir, 10.0f)), s, 2.4f, C_PINK);
                DrawLineEx(V2Sub(s, V2Scale(dir, 14.0f)), s, 1.2f, C_CREAM);
                DrawCircleV(s, 2.2f, C_INK);
                DrawCircleV(s, 1.3f, col);
            } else if (b->weapon == WPN_CANNON) {
                Vector2 tail = V2Sub(s, V2Scale(dir, 8.0f));
                DrawLineEx(tail, s, 4.0f, FadeC(C_ORANGE, 0.35f));
                DrawCircleV(s, b->radius + 1.8f, C_INK);
                DrawCircleV(s, b->radius + 0.6f, col);
                DrawCircleV(V2(s.x - 0.8f, s.y - 0.8f), b->radius * 0.5f, C_CREAM);
            } else {
                float len = (b->weapon == WPN_SMG) ? 6.0f : (b->weapon == WPN_SCATTER ? 5.0f : 8.0f);
                Vector2 tail = V2Sub(s, V2Scale(dir, len + (b->crit ? 2.0f : 0.0f)));
                DrawLineEx(tail, s, b->radius * 2.0f + 2.4f, C_INK);
                DrawLineEx(tail, s, b->radius * 2.0f, col);
                DrawLineEx(V2Sub(s, V2Scale(dir, len * 0.55f)), s, 1.2f, FadeC(C_CREAM, 0.85f));
                if (b->explosive) DrawCircleV(s, b->radius + 1.0f, C_ORANGE);
            }
        } else {
            float pu = 1.0f + 0.08f * sinf(globalTime * 14.0f + (float)i);
            DrawCircleV(s, (b->radius + 1.8f) * pu, C_INK);
            DrawCircleV(s, (b->radius + 0.8f) * pu, b->color);
            DrawCircleV(V2(s.x - b->radius * 0.35f, s.y - b->radius * 0.35f), b->radius * 0.42f, C_CREAM);
            DrawRing(s, b->radius + 3.0f, b->radius + 4.0f, 0.0f, 360.0f, 16, FadeC(b->color, 0.20f));
        }
    }
}

static void DrawFloatTextsLayer(void) {
    for (int i = 0; i < MAX_TEXTS; ++i) {
        FloatText *t = &texts[i];
        if (!t->active) continue;
        Vector2 s = W2S(t->pos);
        if (s.x < -80 || s.x > viewW + 80 || s.y < -30 || s.y > VH + 30) continue;
        float a = Clampf(t->life / 0.28f, 0.0f, 1.0f);
        int w = TextWidthPx(t->text, t->scale);
        DrawTextPx(t->text, s.x - w * 0.5f + 1, s.y + 1, t->scale, FadeC(C_INK, a));
        DrawTextPx(t->text, s.x - w * 0.5f, s.y, t->scale, FadeC(t->color, a));
    }
}

static void DrawCratePrompt(void) {
    if (gameState != ST_PLAYING) return;
    Drop *crate = NearestWeaponCrate(27.0f);
    if (!crate) return;
    WeaponType w = (WeaponType)crate->weapon;
    Color col = WeaponColor(w);
    char line1[64], line2[64];
    snprintf(line1, sizeof(line1), "[E] TAKE %s", WEAPONS[w].name);
    if (player.hasSpecial) snprintf(line2, sizeof(line2), "REPLACES %s", WEAPONS[player.special].name);
    else snprintf(line2, sizeof(line2), "FILLS YOUR SPECIAL SLOT");
    int w1 = TextWidthPx(line1, 1), w2 = TextWidthPx(line2, 1);
    int pw = (w1 > w2 ? w1 : w2) + 18;
    int px = (int)W2S(crate->pos).x - pw / 2;
    px = px < 8 ? 8 : (px > viewW - pw - 8 ? viewW - pw - 8 : px);
    int py = (int)W2S(crate->pos).y - 56;
    if (py < 52) py = (int)W2S(crate->pos).y + 22;
    DrawPanelBox(px, py, pw, 28, C_PANEL, col, col);
    DrawTextPx(line1, px + 9, py + 5, 1, C_CREAM);
    DrawTextPx(line2, px + 9, py + 16, 1, C_MUTED);
}

/* ========================================================================= */
/*  RENDERING — HUD, menus and overlays                                       */
/* ========================================================================= */
static void DrawRectOutline(int x, int y, int w, int h, Color c, int t) {
    DrawRectangle(x, y, w, t, c);
    DrawRectangle(x, y + h - t, w, t, c);
    DrawRectangle(x, y, t, h, c);
    DrawRectangle(x + w - t, y, t, h, c);
}

static void DrawHeartIcon(float cx, float cy, int scale, Color col) {
    static const char *rows[6] = {
        "0110110", "1111111", "1111111", "0111110", "0011100", "0001000"
    };
    int ox = (int)(cx - 3.5f * scale), oy = (int)(cy - 3.0f * scale);
    for (int r = 0; r < 6; ++r)
        for (int c = 0; c < 7; ++c)
            if (rows[r][c] == '1') DrawRectangle(ox + c * scale, oy + r * scale, scale, scale, col);
}

static int DrawWrappedTextPx(const char *text, float x, float y, int maxW, Color col, int lineH, int maxLines) {
    char line[96] = "";
    int lines = 0;
    const char *p = text;
    while (*p && lines < maxLines) {
        while (*p == ' ') p++;
        char word[32];
        int wi = 0;
        while (*p && *p != ' ' && wi < 31) word[wi++] = *p++;
        word[wi] = '\0';
        if (wi == 0) break;
        char candidate[96];
        if (line[0]) snprintf(candidate, sizeof(candidate), "%s %s", line, word);
        else snprintf(candidate, sizeof(candidate), "%s", word);
        if (line[0] && TextWidthPx(candidate, 1) > maxW) {
            DrawTextPx(line, x, y + (float)(lines * lineH), 1, col);
            lines++;
            snprintf(line, sizeof(line), "%s", word);
        } else {
            snprintf(line, sizeof(line), "%s", candidate);
        }
    }
    if (line[0] && lines < maxLines) {
        DrawTextPx(line, x, y + (float)(lines * lineH), 1, col);
        lines++;
    }
    return lines;
}

static int DrawWrappedCenteredPx(const char *text, float cx, float y, int maxW, Color col, int lineH, int maxLines) {
    char linesBuf[4][96];
    int lines = 0;
    char line[96] = "";
    const char *p = text;
    while (*p && lines < maxLines) {
        while (*p == ' ') p++;
        char word[32];
        int wi = 0;
        while (*p && *p != ' ' && wi < 31) word[wi++] = *p++;
        word[wi] = '\0';
        if (wi == 0) break;
        char candidate[96];
        if (line[0]) snprintf(candidate, sizeof(candidate), "%s %s", line, word);
        else snprintf(candidate, sizeof(candidate), "%s", word);
        if (line[0] && TextWidthPx(candidate, 1) > maxW) {
            snprintf(linesBuf[lines], sizeof(linesBuf[lines]), "%s", line);
            lines++;
            snprintf(line, sizeof(line), "%s", word);
        } else {
            snprintf(line, sizeof(line), "%s", candidate);
        }
    }
    if (line[0] && lines < maxLines) {
        snprintf(linesBuf[lines], sizeof(linesBuf[lines]), "%s", line);
        lines++;
    }
    for (int i = 0; i < lines; ++i) {
        DrawTextPxCentered(linesBuf[i], cx, y + (float)(i * lineH), 1, col);
    }
    return lines;
}

static void DrawButton(Rectangle r, const char *label, Color accent, bool primary, bool hovered, int scale) {
    int ty = (int)(r.y + (r.height - 7 * scale) * 0.5f);
    int cx = (int)(r.x + r.width * 0.5f);
    if (primary) {
        Color fill = hovered ? C_CREAM : accent;
        Color txt = C_INK;
        DrawRectangle((int)r.x + 3, (int)r.y + 4, (int)r.width, (int)r.height, RGBA(0, 0, 0, 120));
        if (!hovered) {
            DrawRectangle((int)r.x + 2, (int)r.y + 3, (int)r.width, (int)r.height, RGB(110, 70, 36));
        }
        DrawRectangle((int)r.x, (int)r.y, (int)r.width, (int)r.height, fill);
        DrawRectangle((int)r.x, (int)r.y, (int)r.width, 2, FadeC(C_CREAM, 0.45f));
        DrawRectangle((int)r.x, (int)r.y + (int)r.height - 2, (int)r.width, 2, FadeC(C_INK, 0.20f));
        DrawRectangle((int)r.x - 1, (int)r.y - 1, (int)r.width + 2, 1, C_INK);
        DrawRectangle((int)r.x - 1, (int)r.y + (int)r.height, (int)r.width + 2, 1, C_INK);
        DrawRectangle((int)r.x - 1, (int)r.y, 1, (int)r.height, C_INK);
        DrawRectangle((int)r.x + (int)r.width, (int)r.y, 1, (int)r.height, C_INK);
        DrawTextPxCentered(label, (float)cx, (float)ty, scale, txt);
        DrawTextPx(">", r.x + 11.0f, (float)ty, scale, txt);
        DrawTextPx("<", r.x + r.width - 11.0f - 5.0f * scale, (float)ty, scale, txt);
    } else {
        Color fill = hovered ? accent : C_PANEL;
        Color txt = hovered ? C_INK : C_CREAM;
        Color border = hovered ? C_CREAM : C_BORDER;
        DrawRectangle((int)r.x + 2, (int)r.y + 3, (int)r.width, (int)r.height, RGBA(0, 0, 0, 100));
        DrawRectangle((int)r.x, (int)r.y, (int)r.width, (int)r.height, fill);
        DrawRectOutline((int)r.x, (int)r.y, (int)r.width, (int)r.height, border, 1);
        if (hovered) {
            DrawTextPx(">", r.x + 7.0f, (float)ty, scale, txt);
            DrawTextPx("<", r.x + r.width - 7.0f - 5.0f * scale, (float)ty, scale, txt);
        }
        DrawTextPxCentered(label, (float)cx, (float)ty, scale, txt);
    }
}

/* ------------------------------------------------------------------------- */
/*  HUD                                                                       */
/* ------------------------------------------------------------------------- */
static void DrawHudWeaponIcon(WeaponType w, int x, int y, Color col) {
    Color hi = FadeC(C_CREAM, 0.80f);
    switch (w) {
        case WPN_PISTOL:
            DrawRectangle(x + 1, y + 1, 10, 3, C_INK);
            DrawRectangle(x + 2, y + 2, 7, 1, col);
            DrawRectangle(x + 2, y + 4, 3, 2, C_INK);
            DrawRectangle(x + 10, y + 2, 2, 1, hi);
            break;
        case WPN_SCATTER:
            DrawRectangle(x, y + 2, 14, 2, C_INK);
            DrawRectangle(x + 1, y + 1, 12, 1, col);
            DrawRectangle(x + 1, y + 3, 9, 1, col);
            DrawRectangle(x + 4, y + 4, 4, 2, C_INK);
            DrawRectangle(x + 5, y + 4, 2, 1, hi);
            break;
        case WPN_SMG:
            DrawRectangle(x + 1, y + 1, 12, 3, C_INK);
            DrawRectangle(x + 2, y + 2, 9, 1, col);
            DrawRectangle(x + 6, y + 4, 3, 3, C_INK);
            DrawRectangle(x + 7, y + 4, 1, 2, hi);
            DrawRectangle(x, y + 2, 2, 3, C_INK);
            break;
        case WPN_RAIL:
            DrawRectangle(x, y + 2, 16, 3, C_INK);
            DrawRectangle(x + 2, y + 3, 11, 1, col);
            DrawRectangle(x + 4, y + 2, 1, 3, hi);
            DrawRectangle(x + 8, y + 2, 1, 3, hi);
            DrawRectangle(x + 12, y + 2, 1, 3, hi);
            DrawRectangle(x + 15, y + 3, 1, 1, C_CREAM);
            break;
        case WPN_CANNON:
            DrawRectangle(x + 1, y + 1, 10, 5, C_INK);
            DrawRectangle(x + 2, y + 2, 7, 3, col);
            DrawRectangle(x + 3, y + 3, 3, 1, hi);
            DrawCircleV(V2((float)x + 12.0f, (float)y + 3.5f), 2.4f, C_INK);
            DrawCircleV(V2((float)x + 12.0f, (float)y + 3.5f), 1.2f, col);
            DrawRectangle(x, y + 5, 4, 2, C_INK);
            break;
        default: break;
    }
}

static void DrawMinimap(void) {
    const int pw = 82, ph = 54;
    const int px = viewW - 10 - pw, py = VH - 8 - ph;
    DrawPanelBox(px, py, pw, ph, C_PANEL, C_BORDER, C_CYAN);
    int mx = px + 9, my = py + 6, mw = 64, mh = 41;
    DrawRectangle(mx, my, mw, mh, RGB(12, 11, 20));
    DrawRectOutline(mx - 1, my - 1, mw + 2, mh + 2, C_BORDER, 1);
    float sc = 0.04f;
    /* walls & pillars */
    DrawRectangleLinesEx((Rectangle){ mx + WALL_T * sc, my + WALL_T * sc, (WORLD_W - 2 * WALL_T) * sc, (WORLD_H - 2 * WALL_T) * sc }, 1.0f, RGB(58, 54, 80));
    for (int i = 0; i < PILLAR_COUNT; ++i) {
        DrawRectangle((int)(mx + pillars[i].pos.x * sc) - 1, (int)(my + pillars[i].pos.y * sc) - 1, 3, 3, RGB(104, 120, 148));
    }
    /* drops */
    for (int i = 0; i < MAX_DROPS; ++i) {
        Drop *d = &drops[i];
        if (!d->active) continue;
        int dx = mx + (int)(d->pos.x * sc), dy = my + (int)(d->pos.y * sc);
        if (d->type == DROP_WEAPON) DrawRectangle(dx - 1, dy - 1, 3, 3, WeaponColor((WeaponType)d->weapon));
        else if (d->type == DROP_HEALTH) DrawRectangle(dx - 1, dy - 1, 2, 2, C_GREEN);
    }
    /* enemies */
    for (int i = 0; i < MAX_ENEMIES; ++i) {
        Enemy *e = &enemies[i];
        if (!e->active) continue;
        int ex = mx + (int)(e->pos.x * sc), ey = my + (int)(e->pos.y * sc);
        if (e->type == EN_BOSS) {
            int sz = 3 + (((int)(globalTime * 6.0f)) & 1);
            DrawRectangle(ex - sz, ey - sz, sz * 2 + 1, sz * 2 + 1, e->enraged ? C_RED : C_ORANGE);
        } else {
            DrawRectangle(ex - 1, ey - 1, 2, 2, e->elite ? C_YELLOW : (e->type == EN_SPITTER ? C_VIOLET : C_RED));
        }
    }
    /* rifts */
    for (int i = 0; i < MAX_RIFTS; ++i) {
        if (!rifts[i].active) continue;
        int rx = mx + (int)(rifts[i].pos.x * sc), ry = my + (int)(rifts[i].pos.y * sc);
        if (((int)(globalTime * 10.0f) & 1)) DrawRectangle(rx - 1, ry - 1, 2, 2, C_RED);
    }
    /* viewport rectangle */
    DrawRectangleLinesEx((Rectangle){ mx + cameraTopLeft.x * sc, my + cameraTopLeft.y * sc, (float)viewW * sc, VH * sc }, 1.0f, FadeC(C_CREAM, 0.28f));
    /* player */
    int plx = mx + (int)(player.pos.x * sc), ply = my + (int)(player.pos.y * sc);
    DrawRectangle(plx - 2, ply - 2, 5, 5, C_INK);
    DrawRectangle(plx - 1, ply - 1, 3, 3, C_CYAN);
    DrawRectangle(plx, ply, 1, 1, C_CREAM);
}

static void DrawHud(void) {
    float maxHp = (float)PlayerMaxHp();
    float hpFrac = Clampf(player.hp / maxHp, 0.0f, 1.0f);
    Color hpCol = hpFrac > 0.5f ? C_GREEN : (hpFrac > 0.25f ? C_AMBER : C_RED);
    if (hpFrac <= 0.25f) hpCol = (((int)(globalTime * 8.0f)) & 1) ? C_RED : C_ORANGE;

    /* ---- top-left: health + dash ---- */
    DrawPanelBox(10, 8, 186, 40, C_PANEL, C_BORDER, C_AMBER);
    DrawHeartIcon(23.0f, 20.5f, 2, C_INK);
    DrawHeartIcon(23.0f, 19.5f, 2, hpCol);
    DrawBarRaw(36, 17, 92, 9, hpFrac, hpCol, RGB(52, 24, 34));
    char buf[64];
    snprintf(buf, sizeof(buf), "%d/%d", (int)ceilf(player.hp), PlayerMaxHp());
    DrawTextPxRight(buf, 188.0f, 18.0f, 1, hpFrac <= 0.25f ? C_RED : C_CREAM);
    DrawTextPx("DASH", 18.0f, 33.0f, 1, player.dashCd <= 0.0f ? C_CYAN : C_MUTED);
    float dashFrac = (player.dashCd <= 0.0f) ? 1.0f : 1.0f - Clampf(player.dashCd / fmaxf(0.01f, player.dashCdMax), 0.0f, 1.0f);
    DrawBarRaw(48, 35, 64, 5, dashFrac, player.dashCd <= 0.0f ? C_CYAN : C_STEEL, RGB(26, 26, 42));
    if (player.dashCd <= 0.0f) DrawTextPx("READY", 120.0f, 33.0f, 1, C_CYAN);
    else DrawTextPx("CHARGING", 120.0f, 33.0f, 1, C_DIM);

    /* ---- top-right: score ---- */
    DrawPanelBox(viewW - 10 - 186, 8, 186, 40, C_PANEL, C_BORDER, C_AMBER);
    if (scoreShown < score) {
        int diff = score - scoreShown;
        scoreShown += (diff > 100 ? diff / 8 : (diff > 10 ? 7 : 2));
        if (scoreShown > score) scoreShown = score;
    }
    DrawTextPx("SCORE", (float)(viewW - 10 - 186 + 10), 16.0f, 1, C_CYAN);
    snprintf(buf, sizeof(buf), "%07d", score);
    DrawTextPxRight(buf, (float)(viewW - 20), 16.0f, 1, C_CREAM);
    int bestNow = score > saveData.highScore ? score : saveData.highScore;
    DrawTextPx("BEST", (float)(viewW - 10 - 186 + 10), 31.0f, 1, C_DIM);
    snprintf(buf, sizeof(buf), "%07d", bestNow);
    DrawTextPxRight(buf, (float)(viewW - 20), 31.0f, 1, score > saveData.highScore ? C_YELLOW : C_MUTED);

    /* ---- top-center: wave / boss bar (centred on the active canvas width) ---- */
    float hudCx = (float)viewW * 0.5f;
    Enemy *boss = FindEnemyById(bossId);
    if (boss) {
        int bx = (int)(hudCx - 118.0f);
        DrawPanelBox(bx, 6, 236, 42, C_PANEL, boss->enraged ? C_RED : C_ORANGE, C_ORANGE);
        DrawTextPxCenteredShadow(BossName(), hudCx, 11.0f, 1, boss->enraged ? C_RED : C_ORANGE, C_INK);
        float bf = Clampf(boss->hp / boss->maxHp, 0.0f, 1.0f);
        DrawBarRaw(bx + 26, 25, 160, 9, bf, boss->enraged ? C_RED : C_ORANGE, RGB(52, 24, 30));
        snprintf(buf, sizeof(buf), "%d%%", (int)ceilf(bf * 100.0f));
        DrawTextPxRight(buf, (float)(bx + 228), 26.0f, 1, C_CREAM);
    } else {
        DrawPanelBox((int)(hudCx - 58.0f), 8, 116, 38, C_PANEL, C_BORDER, C_AMBER);
        snprintf(buf, sizeof(buf), "WAVE %02d", wave);
        DrawTextPxCentered(buf, hudCx, 12.0f, 2, C_CREAM);
        int remaining = WaveClearCount();
        if (remaining < 0) remaining = 0;
        snprintf(buf, sizeof(buf), "HOSTILES %02d", remaining);
        DrawTextPxCentered(buf, hudCx, 32.0f, 1, remaining > 0 ? C_AMBER : C_GREEN);
    }

    /* ---- bottom-left: weapons ---- */
    {
        int wx = 10, wy = VH - 8 - 42, ww = 214;
        DrawPanelBox(wx, wy, ww, 42, C_PANEL, C_BORDER, C_AMBER);
        bool specActive = (player.weapon == 1 && player.hasSpecial);
        for (int row = 0; row < 2; ++row) {
            int ry = wy + 5 + row * 16;
            bool active = (row == 0) ? !specActive : specActive;
            if (row == 0) {
                if (active) DrawRectangle(wx + 4, ry, 2, 11, C_YELLOW);
                DrawHudWeaponIcon(WPN_PISTOL, wx + 12, ry + 2, active ? C_YELLOW : RGB(108, 100, 82));
                DrawTextPx("RIVET PISTOL", (float)(wx + 35), (float)ry + 1.0f, 1, active ? C_CREAM : C_DIM);
                DrawTextPxRight("INF", (float)(wx + ww - 8), (float)ry + 1.0f, 1, active ? C_CREAM : C_DIM);
            } else if (player.hasSpecial) {
                Color wc = WeaponColor(player.special);
                if (active) DrawRectangle(wx + 4, ry, 2, 11, wc);
                DrawHudWeaponIcon(player.special, wx + 12, ry + 2, active ? wc : WeaponColorAlt(player.special));
                DrawTextPx(WEAPONS[player.special].name, (float)(wx + 35), (float)ry + 1.0f, 1, active ? C_CREAM : C_MUTED);
                snprintf(buf, sizeof(buf), "%d/%d", player.specialAmmo, WEAPONS[player.special].ammo);
                DrawTextPxRight(buf, (float)(wx + ww - 8), (float)ry + 1.0f, 1, active ? wc : C_DIM);
            } else {
                DrawTextPx("NO SPECIAL GUN", (float)(wx + 35), (float)ry + 1.0f, 1, C_DIM);
                DrawTextPxRight("[E] CRATE", (float)(wx + ww - 8), (float)ry + 1.0f, 1, C_DIM);
            }
        }
    }

    /* ---- minimap ---- */
    DrawMinimap();

    /* ---- first-run hint strip ---- */
    if (hintTimer > 0.0f && gameState == ST_PLAYING && !bot.enabled) {
        float a = Clampf(hintTimer, 0.0f, 1.0f);
        bool topTouchHint = false;
#if defined(PLATFORM_ANDROID)
        topTouchHint = true;
#elif defined(PLATFORM_WEB)
        topTouchHint = (WebTouchGet(10) > 0.5f);
#endif
        (void)topTouchHint;
#if defined(PLATFORM_ANDROID) || defined(PLATFORM_WEB)
        if (topTouchHint) {
            /* Touch layouts (Android / mobile web): centred just below the wave
             * panel so overlay controls, HUD panels and gesture areas never cover it. */
#if defined(PLATFORM_ANDROID)
            const char *hintText = webTouchActive
                ? ((nativeAimMode == 1) ? "L STICK MOVE // R STICK AIM+FIRE // DASH // GUN // SWAP"
                                         : "JOYSTICK MOVE  //  AUTO-AIM FIRE  //  DASH  //  GUN  //  SWAP")
                : "WASD MOVE  LMB FIRE  SPACE DASH  E TAKE GUN  Q SWAP";
#else
            const char *hintText = (WebTouchGet(3) > 0.5f)
                ? "L STICK MOVE // R STICK AIM+FIRE // DASH // GUN // SWAP"
                : "JOYSTICK MOVE  //  AUTO-AIM FIRE  //  DASH  //  GUN  //  SWAP";
#endif
            float hintCx = (float)viewW * 0.5f;
            int hintW = TextWidthPx(hintText, 1) + 14;
            if (hintW < 320) hintW = 320;
            if (hintW > viewW - 16) hintW = viewW - 16;
            int hintY = 56;
            DrawPanelBox((int)(hintCx - (float)hintW * 0.5f), hintY, hintW, 15, FadeC(C_PANEL, a * 0.92f), FadeC(C_BORDER, a), FadeC(C_AMBER, a));
            DrawTextPxCentered(hintText, hintCx, (float)hintY + 4.0f, 1, FadeC(C_CREAM, a * 0.92f));
        } else
#endif
        {
            float hintCx = 384.0f;
            int hintW = 320;
            int hintY = 338;
            DrawPanelBox((int)(hintCx - (float)hintW * 0.5f), hintY, hintW, 15, FadeC(C_PANEL, a * 0.92f), FadeC(C_BORDER, a), FadeC(C_AMBER, a));
#if defined(PLATFORM_WEB)
            if (!webTouchActive && WebTouchGet(7) > 0.5f) DrawTextPxCentered("WASD MOVE  AUTO-AIM FIRE  SPACE DASH  E GUN  Q SWAP", hintCx, (float)hintY + 4.0f, 1, FadeC(C_CREAM, a * 0.92f));
            else if (webTouchActive && WebTouchGet(3) > 0.5f) DrawTextPxCentered("LEFT MOVE // R STICK AIM+FIRE // DASH // GUN // SWAP", hintCx, (float)hintY + 4.0f, 1, FadeC(C_CREAM, a * 0.92f));
            else if (webTouchActive) DrawTextPxCentered("JOYSTICK MOVE  //  AUTO-AIM FIRE  //  DASH  //  GUN  //  SWAP", hintCx, (float)hintY + 4.0f, 1, FadeC(C_CREAM, a * 0.92f));
            else DrawTextPxCentered("WASD MOVE  LMB FIRE  SPACE DASH  E TAKE GUN  Q SWAP", hintCx, (float)hintY + 4.0f, 1, FadeC(C_CREAM, a * 0.92f));
#else
            if (nativeAimMode == 0) DrawTextPxCentered("WASD MOVE  AUTO-AIM  SPACE DASH  E TAKE GUN  Q SWAP", hintCx, (float)hintY + 4.0f, 1, FadeC(C_CREAM, a * 0.92f));
            else DrawTextPxCentered("WASD MOVE  LMB FIRE  SPACE DASH  E TAKE GUN  Q SWAP", hintCx, (float)hintY + 4.0f, 1, FadeC(C_CREAM, a * 0.92f));
#endif
        }
    }

    /* ---- debug overlay (F3) ---- */
    if (showDebugOverlay) {
        int y = 56;
        DrawRectangle(8, y - 3, 180, 78, RGBA(8, 8, 14, 190));
        DrawTextPx(TextFormat("ENEMIES %d  RIFTS %d  QUEUE %d/%d", CountEnemies(), CountRifts(), spawnQueueIndex, spawnQueueCount), 12.0f, (float)y, 1, C_CYAN); y += 11;
        int nb = 0; for (int i = 0; i < MAX_BULLETS; ++i) if (bullets[i].active) nb++;
        int np = 0; for (int i = 0; i < MAX_PARTICLES; ++i) if (particles[i].active) np++;
        DrawTextPx(TextFormat("PROJECTILES %d  FX %d  GOD %d", nb, np, bot.god ? 1 : 0), 12.0f, (float)y, 1, C_CYAN); y += 11;
        DrawTextPx(TextFormat("PLAYER %.0f,%.0f  WAVE HP X%.2f", player.pos.x, player.pos.y, EnemyHpScale()), 12.0f, (float)y, 1, C_MUTED); y += 11;
        DrawTextPx(TextFormat("DAMAGE X%.2f  RATE X%.2f  CRIT %.0f%%", PlayerDamageMult(), PlayerFireRateMult(), PlayerCritChance() * 100.0f), 12.0f, (float)y, 1, C_MUTED);
    }
}

static void DrawCrosshair(void) {
    if (bot.enabled || webTouchActive) return; /* touch mode uses auto-aim; hide the mouse reticle */
#if defined(PLATFORM_WEB)
    if (WebTouchGet(7) > 0.5f) return; /* desktop web automatic aim draws its own target ring */
#elif !defined(PLATFORM_ANDROID)
    if (nativeAimMode == 0) return; /* desktop automatic aim hides the mouse reticle */
#endif
    float mx = virtualMouse.x, my = virtualMouse.y;
    if (mx < -10 || mx > (float)viewW + 10 || my < -10 || my > VH + 10) return;
    Vector2 wp = V2Add(cameraTopLeft, virtualMouse);
    bool onTarget = false;
    for (int i = 0; i < MAX_ENEMIES; ++i) {
        Enemy *e = &enemies[i];
        if (!e->active) continue;
        float rr = e->radius + 3.0f;
        if (Dist2(e->pos, wp) <= rr * rr) { onTarget = true; break; }
    }
    Color col = onTarget ? C_RED : C_CREAM;
    int cx = (int)floorf(mx), cy = (int)floorf(my);
    int gap = 3 + (int)(player.recoil * 0.45f);
    int len = 5;
    /* left */
    DrawRectangle(cx - gap - len - 1, cy - 1, len + 2, 3, C_INK);
    DrawRectangle(cx - gap - len, cy, len, 1, col);
    /* right */
    DrawRectangle(cx + gap, cy - 1, len + 2, 3, C_INK);
    DrawRectangle(cx + gap + 1, cy, len, 1, col);
    /* top */
    DrawRectangle(cx - 1, cy - gap - len - 1, 3, len + 2, C_INK);
    DrawRectangle(cx, cy - gap - len, 1, len, col);
    /* bottom */
    DrawRectangle(cx - 1, cy + gap, 3, len + 2, C_INK);
    DrawRectangle(cx, cy + gap + 1, 1, len, col);
    /* dot */
    DrawRectangle(cx - 1, cy - 1, 3, 3, C_INK);
    DrawRectangle(cx, cy, 1, 1, col);
}

#if !defined(PLATFORM_WEB) && !defined(PLATFORM_ANDROID)
/* Subtle target ring around the enemy locked by native desktop automatic aim. */
static void DrawNativeAutoAimReticle(void) {
    if (bot.enabled || gameState != ST_PLAYING || nativeAimMode != 0) return;
    Enemy *nearest = NULL;
    float bestD2 = 1e30f;
    for (int i = 0; i < MAX_ENEMIES; ++i) {
        Enemy *e = &enemies[i];
        if (!e->active) continue;
        float d2 = Dist2(e->pos, player.pos);
        if (d2 < bestD2) { bestD2 = d2; nearest = e; }
    }
    if (!nearest || bestD2 >= 330.0f * 330.0f) return;
    Vector2 s = W2S(nearest->pos);
    float r = nearest->radius + 7.0f + 1.2f * sinf(globalTime * 8.0f);
    Color c = C_AMBER;
    DrawRing(s, r, r + 1.2f, 0.0f, 360.0f, 32, FadeC(c, 0.75f));
    float tick = 4.0f;
    DrawLineEx(V2(s.x - r - tick, s.y), V2(s.x - r + 1.0f, s.y), 1.5f, FadeC(c, 0.85f));
    DrawLineEx(V2(s.x + r - 1.0f, s.y), V2(s.x + r + tick, s.y), 1.5f, FadeC(c, 0.85f));
    DrawLineEx(V2(s.x, s.y - r - tick), V2(s.x, s.y - r + 1.0f), 1.5f, FadeC(c, 0.85f));
    DrawLineEx(V2(s.x, s.y + r - 1.0f), V2(s.x, s.y + r + tick), 1.5f, FadeC(c, 0.85f));
}
#endif

#if defined(PLATFORM_WEB)
/* Manual touch aim feedback (right AIM joystick): dashed aim line from the player
 * along the stick direction + amber/cyan ring reticle ~110 virtual px out. */
static void DrawWebManualAim(void) {
    if (gameState != ST_PLAYING || bot.enabled || !webTouchActive) return;
    if (WebTouchGet(3) <= 0.5f || WebTouchGet(4) <= 0.5f) return;
    Vector2 aimDir = V2(WebTouchGet(8), WebTouchGet(9));
    float aimLen = V2Len(aimDir);
    if (aimLen < 0.01f) return;
    aimDir = V2Scale(aimDir, 1.0f / aimLen);
    Vector2 from = W2S(player.pos);
    Vector2 aim = V2(Clampf(from.x + aimDir.x * 110.0f, 14.0f, (float)viewW - 14.0f),
                      Clampf(from.y + aimDir.y * 110.0f, 14.0f, (float)VH - 14.0f));
    Vector2 d = V2Sub(aim, from);
    float len = V2Len(d);
    if (len > 16.0f) {
        Vector2 dir = V2Scale(d, 1.0f / len);
        for (float t = 12.0f; t < len - 12.0f; t += 11.0f) {
            float t2 = fminf(t + 5.0f, len - 12.0f);
            Vector2 a = V2Add(from, V2Scale(dir, t));
            Vector2 b = V2Add(from, V2Scale(dir, t2));
            DrawLineEx(V2Add(a, V2(1.0f, 1.0f)), V2Add(b, V2(1.0f, 1.0f)), 2.0f, RGBA(20, 18, 28, 190));
            DrawLineEx(a, b, 2.0f, FadeC(C_CYAN, 0.85f));
        }
    }
    DrawRing(aim, 9.0f, 11.5f, 0.0f, 360.0f, 28, C_INK);
    DrawRing(aim, 9.5f, 10.5f, 0.0f, 360.0f, 28, C_AMBER);
    DrawCircleV(aim, 4.5f, C_INK);
    DrawCircleV(aim, 2.6f, C_CYAN);
    int ax = (int)floorf(aim.x), ay = (int)floorf(aim.y);
    DrawRectangle(ax - 17, ay - 1, 5, 3, C_INK);
    DrawRectangle(ax - 16, ay, 3, 1, C_AMBER);
    DrawRectangle(ax + 13, ay - 1, 5, 3, C_INK);
    DrawRectangle(ax + 14, ay, 3, 1, C_AMBER);
    DrawRectangle(ax - 1, ay - 17, 3, 5, C_INK);
    DrawRectangle(ax, ay - 16, 1, 3, C_AMBER);
    DrawRectangle(ax - 1, ay + 13, 3, 5, C_INK);
    DrawRectangle(ax, ay + 14, 1, 3, C_AMBER);
}

/* Subtle amber target ring around the auto-aimed enemy for desktop web automatic aim.
 * Drawn before the HUD so panels never get covered by the ring. */
static void DrawWebDesktopAutoTarget(void) {
    if (gameState != ST_PLAYING || bot.enabled || webTouchActive) return;
    if (WebTouchGet(7) <= 0.5f) return;
    Enemy *nearest = NULL;
    float bestD2 = 1e30f;
    for (int i = 0; i < MAX_ENEMIES; ++i) {
        Enemy *e = &enemies[i];
        if (!e->active) continue;
        float d2 = Dist2(e->pos, player.pos);
        if (d2 < bestD2) { bestD2 = d2; nearest = e; }
    }
    if (!nearest || bestD2 >= 330.0f * 330.0f) return;
    Vector2 s = W2S(nearest->pos);
    if (s.x < -24.0f || s.x > (float)viewW + 24.0f || s.y < -24.0f || s.y > (float)VH + 24.0f) return;
    float r = nearest->radius + 6.0f + sinf(globalTime * 6.0f) * 1.2f;
    DrawRing(s, r - 2.0f, r, 0.0f, 360.0f, 24, RGBA(20, 18, 28, 160));
    DrawRing(s, r - 1.5f, r - 0.5f, 0.0f, 360.0f, 24, FadeC(C_AMBER, 0.85f));
    DrawRectangle((int)floorf(s.x - r) - 3, (int)floorf(s.y), 3, 1, C_AMBER);
    DrawRectangle((int)floorf(s.x + r) + 1, (int)floorf(s.y), 3, 1, C_AMBER);
    DrawRectangle((int)floorf(s.x), (int)floorf(s.y - r) - 3, 1, 3, C_AMBER);
    DrawRectangle((int)floorf(s.x), (int)floorf(s.y + r) + 1, 1, 3, C_AMBER);
}
#endif

static void DrawWaveBanner(void) {
    if (waveBannerTimer <= 0.0f || gameState != ST_PLAYING) return;
    float elapsed = 2.25f - waveBannerTimer;
    float alpha = 1.0f;
    if (elapsed < 0.22f) alpha = elapsed / 0.22f;
    else if (waveBannerTimer < 0.45f) alpha = waveBannerTimer / 0.45f;
    alpha = Clampf(alpha, 0.0f, 1.0f);
    float ease = 1.0f - powf(1.0f - Clampf(elapsed / 0.3f, 0.0f, 1.0f), 3.0f);
    int slide = (int)((1.0f - ease) * -18.0f);
    bool boss = waveBannerBoss;

    int bandY = boss ? 88 : 96;
    int bandH = boss ? 80 : 62;
    float wcx = (float)viewW * 0.5f;
    DrawRectangle(0, bandY + slide, viewW, bandH, FadeC(RGBA(10, 9, 18, 190), alpha));
    DrawRectangle(0, bandY + slide, viewW, 1, FadeC(C_AMBER, alpha * 0.85f));
    DrawRectangle(0, bandY + slide + bandH - 1, viewW, 1, FadeC(C_AMBER, alpha * 0.85f));
    DrawRectangle(0, bandY + slide + 2, viewW, 1, FadeC(C_AMBER, alpha * 0.25f));
    DrawRectangle(0, bandY + slide + bandH - 3, viewW, 1, FadeC(C_AMBER, alpha * 0.25f));

    char buf[64];
    if (boss) {
        Color titleCol = bossTier >= 2 ? C_RED : C_ORANGE;
        DrawTextPxCenteredShadow("WARNING", wcx, (float)(bandY + 7 + slide), 4, FadeC(titleCol, alpha), FadeC(C_INK, alpha));
        DrawTextPxCenteredShadow(BossName(), wcx, (float)(bandY + 40 + slide), 2, FadeC(C_CREAM, alpha), FadeC(C_INK, alpha));
        snprintf(buf, sizeof(buf), "BOSS WAVE %02d", wave);
        DrawTextPxCentered(buf, wcx, (float)(bandY + 63 + slide), 1, FadeC(C_YELLOW, alpha));
    } else {
        snprintf(buf, sizeof(buf), "WAVE %02d", waveBannerWave);
        /* thick shadow for the big text */
        DrawTextPxCentered(buf, wcx + 3.0f, (float)(bandY + 10 + slide + 3), 4, FadeC(C_INK, alpha));
        DrawTextPxCentered(buf, wcx, (float)(bandY + 10 + slide), 4, FadeC(C_CREAM, alpha));
        DrawTextPxCentered(WaveSubtitle(waveBannerWave), wcx, (float)(bandY + 42 + slide), 2, FadeC(C_AMBER, alpha));
    }
}

/* ------------------------------------------------------------------------- */
/*  Upgrade icons & cards                                                     */
/* ------------------------------------------------------------------------- */
static void DrawUpgradeIcon(int id, int cx, int cy, Color col) {
    Color ink = C_INK;
    switch (id) {
        case UP_DAMAGE: {
            /* bold arrow + side sparks */
            DrawTriangle(V2((float)cx - 12, (float)cy - 2), V2((float)cx + 12, (float)cy - 2), V2((float)cx + 2, (float)cy - 16), ink);
            DrawRectangle(cx - 5, cy - 3, 12, 16, ink);
            DrawTriangle(V2((float)cx - 10, (float)cy - 4), V2((float)cx + 10, (float)cy - 4), V2((float)cx, (float)cy - 14), col);
            DrawRectangle(cx - 3, cy - 3, 6, 13, col);
            DrawRectangle(cx - 1, cy - 9, 2, 12, FadeC(C_CREAM, 0.65f));
            DrawRectangle(cx - 14, cy - 6, 3, 3, col); DrawRectangle(cx + 11, cy + 1, 3, 3, col);
            DrawRectangle(cx - 13, cy + 5, 2, 2, FadeC(col, 0.7f)); DrawRectangle(cx + 12, cy - 8, 2, 2, FadeC(col, 0.7f));
        } break;
        case UP_FIRERATE: {
            /* lightning bolt */
            DrawRectangle(cx - 1, cy - 16, 10, 10, ink); DrawRectangle(cx - 8, cy - 8, 16, 5, ink);
            DrawRectangle(cx - 4, cy - 4, 9, 8, ink); DrawRectangle(cx - 9, cy - 10, 5, 5, ink);
            DrawRectangle(cx - 2, cy - 15, 7, 8, col); DrawRectangle(cx - 8, cy - 8, 13, 3, col);
            DrawRectangle(cx - 4, cy - 5, 6, 7, col); DrawRectangle(cx - 8, cy - 10, 4, 4, col);
            DrawRectangle(cx, cy - 14, 2, 5, FadeC(C_CREAM, 0.7f));
        } break;
        case UP_MULTISHOT: {
            float angs[3] = { -PI * 0.5f - 0.36f, -PI * 0.5f, -PI * 0.5f + 0.36f };
            Vector2 offs[3] = { V2(-8, 4), V2(0, 2), V2(8, 4) };
            for (int k = 0; k < 3; ++k) {
                Vector2 c = V2((float)cx + offs[k].x, (float)cy + offs[k].y);
                Vector2 back = V2Sub(c, V2Scale(V2FromAngle(angs[k]), 10.0f));
                DrawLineEx(back, c, 7.0f, ink);
                DrawLineEx(V2Add(c, V2Scale(V2FromAngle(angs[k]), 3.0f)), V2Sub(c, V2Scale(V2FromAngle(angs[k]), 9.0f)), 4.0f, col);
                DrawCircleV(V2Add(c, V2Scale(V2FromAngle(angs[k]), 5.0f)), 3.0f, FadeC(C_CREAM, 0.85f));
            }
        } break;
        case UP_PIERCE: {
            /* arrow through two plates */
            DrawRectangle(cx - 9, cy - 13, 5, 26, ink); DrawRectangle(cx + 4, cy - 13, 5, 26, ink);
            DrawRectangle(cx - 8, cy - 12, 3, 24, col); DrawRectangle(cx + 5, cy - 12, 3, 24, col);
            DrawLineEx(V2((float)cx - 16, (float)cy), V2((float)cx + 12, (float)cy), 5.0f, ink);
            DrawLineEx(V2((float)cx - 16, (float)cy), V2((float)cx + 10, (float)cy), 2.5f, C_CREAM);
            DrawTriangle(V2((float)cx + 7, (float)cy - 7), V2((float)cx + 7, (float)cy + 7), V2((float)cx + 17, (float)cy), ink);
            DrawTriangle(V2((float)cx + 6, (float)cy - 4), V2((float)cx + 6, (float)cy + 4), V2((float)cx + 13, (float)cy), col);
        } break;
        case UP_CRIT: {
            DrawRing(V2((float)cx, (float)cy), 9.0f, 13.0f, 0.0f, 360.0f, 28, ink);
            DrawRing(V2((float)cx, (float)cy), 9.5f, 11.0f, 0.0f, 360.0f, 28, col);
            DrawRectangle(cx - 2, cy - 17, 5, 9, ink); DrawRectangle(cx - 2, cy + 9, 5, 9, ink);
            DrawRectangle(cx - 17, cy - 2, 9, 5, ink); DrawRectangle(cx + 9, cy - 2, 9, 5, ink);
            DrawRectangle(cx - 1, cy - 16, 3, 8, col); DrawRectangle(cx - 1, cy + 9, 3, 8, col);
            DrawRectangle(cx - 16, cy - 1, 8, 3, col); DrawRectangle(cx + 9, cy - 1, 8, 3, col);
            DrawRectangle(cx - 2, cy - 2, 5, 5, C_CREAM);
        } break;
        case UP_SPEED: {
            for (int k = 0; k < 2; ++k) {
                int ox = cx - 12 + k * 11;
                DrawLineEx(V2((float)ox - 2, (float)cy - 10), V2((float)ox + 8, (float)cy), 7.0f, ink);
                DrawLineEx(V2((float)ox + 8, (float)cy), V2((float)ox - 2, (float)cy + 10), 7.0f, ink);
                DrawLineEx(V2((float)ox - 1, (float)cy - 10), V2((float)ox + 8, (float)cy), 3.5f, col);
                DrawLineEx(V2((float)ox + 8, (float)cy), V2((float)ox - 1, (float)cy + 10), 3.5f, col);
            }
            DrawRectangle(cx - 17, cy - 12, 3, 3, FadeC(col, 0.7f)); DrawRectangle(cx - 17, cy + 9, 3, 3, FadeC(col, 0.7f));
        } break;
        case UP_MAXHP: {
            DrawHeartIcon((float)cx + 2.0f, (float)cy + 2.0f, 4, ink);
            DrawHeartIcon((float)cx, (float)cy, 4, col);
            DrawRectangle(cx - 7, cy - 8, 3, 3, FadeC(C_CREAM, 0.75f));
        } break;
        case UP_DASH: {
            /* three speed lines + double chevron */
            for (int k = -1; k <= 1; ++k) DrawRectangle(cx - 18, cy + k * 7 - 1, 10, 3, FadeC(col, 0.8f));
            DrawLineEx(V2((float)cx - 3, (float)cy - 10), V2((float)cx + 8, (float)cy), 7.0f, ink);
            DrawLineEx(V2((float)cx + 8, (float)cy), V2((float)cx - 3, (float)cy + 10), 7.0f, ink);
            DrawLineEx(V2((float)cx - 2, (float)cy - 10), V2((float)cx + 8, (float)cy), 3.5f, col);
            DrawLineEx(V2((float)cx + 8, (float)cy), V2((float)cx - 2, (float)cy + 10), 3.5f, col);
            DrawLineEx(V2((float)cx + 3, (float)cy - 7), V2((float)cx + 10, (float)cy), 5.0f, ink);
            DrawLineEx(V2((float)cx + 10, (float)cy), V2((float)cx + 3, (float)cy + 7), 5.0f, ink);
            DrawLineEx(V2((float)cx + 3, (float)cy - 7), V2((float)cx + 10, (float)cy), 2.5f, FadeC(C_CREAM, 0.8f));
            DrawLineEx(V2((float)cx + 10, (float)cy), V2((float)cx + 3, (float)cy + 7), 2.5f, FadeC(C_CREAM, 0.8f));
        } break;
        case UP_MAGNET: {
            /* horseshoe magnet, glowing tips */
            DrawRectangle(cx - 13, cy - 14, 10, 24, ink); DrawRectangle(cx + 3, cy - 14, 10, 24, ink);
            DrawRectangle(cx - 13, cy + 4, 26, 10, ink);
            DrawRectangle(cx - 11, cy - 12, 6, 20, col); DrawRectangle(cx + 5, cy - 12, 6, 20, col);
            DrawRectangle(cx - 11, cy + 5, 22, 6, col);
            DrawRectangle(cx - 11, cy - 14, 6, 4, C_CREAM); DrawRectangle(cx + 5, cy - 14, 6, 4, C_CREAM);
            DrawRectangle(cx - 2, cy + 2, 4, 4, C_INK);
            DrawRectangle(cx - 17, cy - 18, 3, 3, C_CYAN); DrawRectangle(cx + 14, cy - 17, 3, 3, C_CYAN); DrawRectangle(cx + 15, cy + 2, 2, 2, FadeC(C_CYAN, 0.7f));
        } break;
        case UP_LIFESTEAL: {
            /* droplet with fang */
            DrawCircleV(V2((float)cx + 2.0f, (float)cy + 4.0f), 12.0f, ink);
            DrawTriangle(V2((float)cx - 9, (float)cy), V2((float)cx + 13, (float)cy), V2((float)cx + 3, (float)cy - 16), ink);
            DrawCircleV(V2((float)cx, (float)cy + 3.0f), 9.0f, col);
            DrawTriangle(V2((float)cx - 6, (float)cy - 1), V2((float)cx + 6, (float)cy - 1), V2((float)cx, (float)cy - 13), col);
            DrawRectangle(cx - 4, cy - 9, 2, 5, FadeC(C_CREAM, 0.7f));
            DrawRectangle(cx - 1, cy + 1, 2, 7, C_CREAM); DrawRectangle(cx - 3, cy + 3, 6, 2, C_CREAM);
        } break;
        case UP_EXPLOSIVE: {
            DrawCircleV(V2((float)cx + 2.0f, (float)cy + 3.0f), 14.0f, ink);
            DrawCircleV(V2((float)cx, (float)cy + 2.0f), 11.0f, col);
            DrawCircleV(V2((float)cx - 4.0f, (float)cy - 2.0f), 3.0f, FadeC(C_CREAM, 0.75f));
            DrawLineEx(V2((float)cx + 6, (float)cy - 8), V2((float)cx + 12, (float)cy - 15), 4.0f, ink);
            DrawLineEx(V2((float)cx + 6, (float)cy - 8), V2((float)cx + 11, (float)cy - 14), 2.0f, RGB(190, 150, 100));
            DrawRectangle(cx + 10, cy - 19, 4, 4, C_YELLOW); DrawRectangle(cx + 14, cy - 15, 3, 3, C_ORANGE); DrawRectangle(cx + 8, cy - 17, 2, 2, C_CREAM);
        } break;
        case UP_REGEN: {
            DrawRing(V2((float)cx, (float)cy), 11.0f, 15.0f, 0.0f, 360.0f, 28, ink);
            DrawRing(V2((float)cx, (float)cy), 11.5f, 13.5f, 0.0f, 360.0f, 28, col);
            DrawRectangle(cx - 2, cy - 9, 4, 18, C_CREAM); DrawRectangle(cx - 9, cy - 2, 18, 4, C_CREAM);
            DrawRectangle(cx - 10, cy - 3, 20, 6, ink); DrawRectangle(cx - 3, cy - 10, 6, 20, ink);
            DrawRectangle(cx - 2, cy - 9, 4, 18, col); DrawRectangle(cx - 9, cy - 2, 18, 4, col);
            DrawRectangle(cx - 1, cy - 7, 2, 5, FadeC(C_CREAM, 0.8f));
        } break;
        case UP_VELOCITY: {
            for (int k = -1; k <= 1; ++k) DrawRectangle(cx - 18, cy + k * 8 - 1, 9, 3, FadeC(col, 0.75f));
            Vector2 a = V2((float)cx - 4, (float)cy + 2), b = V2((float)cx + 16, (float)cy - 8);
            DrawLineEx(a, b, 10.0f, ink);
            DrawLineEx(a, b, 6.0f, col);
            DrawLineEx(V2Add(a, V2(1, -1)), V2Add(b, V2(-2, 1)), 2.0f, FadeC(C_CREAM, 0.8f));
            DrawCircleV(b, 4.5f, ink); DrawCircleV(b, 2.6f, C_CREAM);
        } break;
        default: {
            if (id == -1) {
                DrawHeartIcon((float)cx + 2.0f, (float)cy + 2.0f, 4, ink);
                DrawHeartIcon((float)cx, (float)cy, 4, col);
                DrawRectangle(cx - 2, cy - 8, 4, 12, C_CREAM); DrawRectangle(cx - 6, cy - 4, 12, 4, C_CREAM);
            } else {
                DrawRectangle(cx - 9, cy - 9, 18, 18, ink); DrawRectangle(cx - 7, cy - 7, 14, 14, col);
                DrawRectangle(cx - 2, cy - 10, 4, 20, ink); DrawRectangle(cx - 10, cy - 2, 20, 4, ink);
                DrawRectangle(cx - 1, cy - 8, 2, 16, C_CREAM); DrawRectangle(cx - 8, cy - 1, 16, 2, C_CREAM);
            }
        } break;
    }
}

static void DrawUpgradeCard(int index, Rectangle r, bool hovered, int choice, float reveal) {
    if (reveal <= 0.0f) return;
    Color accent = choice >= 0 ? UpgradeColor(choice) : (choice == -1 ? C_GREEN : C_YELLOW);
    float ease = 1.0f - powf(1.0f - Clampf(reveal, 0.0f, 1.0f), 3.0f);
    int x = (int)r.x, w = (int)r.width, h = (int)r.height;
    int y = (int)r.y + (int)((1.0f - ease) * 34.0f) - (hovered ? 4 : 0);

    DrawRectangle(x + 3, y + 4, w, h, RGBA(0, 0, 0, 100));
    DrawRectangle(x, y, w, h, hovered ? RGBA(33, 29, 48, 252) : RGBA(20, 17, 31, 250));
    DrawRectangle(x + 1, y + 1, w - 2, 3, FadeC(accent, hovered ? 0.95f : 0.55f));

    Color bcol = hovered ? accent : MixColor(C_BORDER, accent, 0.20f);
    int bt = hovered ? 2 : 1;
    DrawRectOutline(x, y, w, h, bcol, bt);
    if (hovered) {
        Color bc = accent;
        DrawRectangle(x - 3, y - 3, 11, 2, bc); DrawRectangle(x - 3, y - 3, 2, 11, bc);
        DrawRectangle(x + w + 1, y + h + 1, 11, 2, bc); DrawRectangle(x + w + 1, y + h - 8, 2, 11, bc);
        DrawRectangle(x + w + 1, y - 3, 11, 2, FadeC(bc, 0.35f)); DrawRectangle(x - 3, y + h + 1, 11, 2, FadeC(bc, 0.35f));
    }

    /* number badge */
    char num[8];
    snprintf(num, sizeof(num), "%d", index + 1);
    DrawRectangle(x + 8, y + 8, 16, 12, FadeC(accent, 0.95f));
    DrawTextPxCentered(num, (float)(x + 16), (float)(y + 11), 1, C_INK);

    /* level pips top-right */
    bool numeric = (choice >= 0);
    if (numeric) {
        int maxL = UPGRADES[choice].maxLevel;
        int curL = player.upgrade[choice];
        int totalW = maxL * 8 - 2;
        int px = x + w - 10 - totalW, py = y + 12;
        for (int k = 0; k < maxL; ++k) {
            Color pc = (k < curL) ? accent : ((k == curL) ? FadeC(accent, 0.45f) : RGB(48, 44, 64));
            DrawRectangle(px + k * 8, py, 6, 5, pc);
            if (k < curL) DrawRectangle(px + k * 8, py, 6, 1, FadeC(C_CREAM, 0.35f));
        }
    }

    /* icon and name */
    DrawUpgradeIcon(choice, x + w / 2, y + 38, accent);
    const char *name = numeric ? UPGRADES[choice].name : (choice == -1 ? "FIELD REPAIR" : "SCRAP CACHE");
    int nScale = 2;
    if (TextWidthPx(name, 2) > w - 16) nScale = 1;
    int nameY = (nScale == 2) ? y + 57 : y + 62;
    DrawTextPxCentered(name, (float)(x + w / 2), (float)nameY, nScale, C_CREAM);

    DrawRectangle(x + 12, y + 79, w - 24, 1, FadeC(accent, 0.45f));

    const char *desc = numeric ? UPGRADES[choice].desc : (choice == -1 ? "RESTORE 40 HP INSTANTLY" : "ADD 500 BONUS SCORE");
    DrawWrappedCenteredPx(desc, (float)(x + w / 2), (float)(y + 87), w - 28, C_MUTED, 12, 3);

    char lvl[64];
    if (numeric) {
        int curL = player.upgrade[choice];
        if (curL == 0) snprintf(lvl, sizeof(lvl), "NEW  //  LEVEL 1 OF %d", UPGRADES[choice].maxLevel);
        else snprintf(lvl, sizeof(lvl), "LEVEL %d > %d", curL + 1, UPGRADES[choice].maxLevel);
    } else {
        snprintf(lvl, sizeof(lvl), "%s", choice == -1 ? "INSTANT USE" : "INSTANT BONUS");
    }
    DrawTextPxCentered(lvl, (float)(x + w / 2), (float)(y + 146), 1, accent);

    if (numeric) {
        int maxL = UPGRADES[choice].maxLevel;
        int curL = player.upgrade[choice];
        int totalW = maxL * 14 - 3;
        int px = x + (w - totalW) / 2, py = y + 160;
        for (int k = 0; k < maxL; ++k) {
            DrawRectangle(px + k * 14, py, 11, 6, C_INK);
            Color pc = (k < curL) ? accent : ((k == curL) ? FadeC(accent, 0.55f) : RGB(46, 42, 62));
            DrawRectangle(px + k * 14 + 1, py + 1, 9, 4, pc);
        }
    } else {
        DrawRectangle(x + w / 2 - 12, y + 160, 24, 6, FadeC(accent, 0.7f));
    }

    char hint[32];
    snprintf(hint, sizeof(hint), "%s [%d]", hovered ? "CLICK TO TAKE" : "PRESS", index + 1);
    if (hovered) {
        DrawRectangle(x + 22, y + 180, w - 44, 14, FadeC(accent, 0.92f));
        DrawTextPxCentered(hint, (float)(x + w / 2), (float)(y + 184), 1, C_INK);
    } else {
        DrawTextPxCentered(hint, (float)(x + w / 2), (float)(y + 184), 1, C_DIM);
    }
}

static void DrawUpgradeOverlay(void) {
    DrawRectangle(0, 0, viewW, VH, RGBA(9, 8, 16, 178));
    DrawRectangle(0, 0, viewW, 4, C_AMBER);
    DrawRectangle(0, VH - 4, viewW, 4, C_AMBER);
    BeginUiSpace();

    char line[64];
    snprintf(line, sizeof(line), "WAVE %02d CLEARED", wave);
    DrawTextPxCenteredShadow(line, 320.0f, 18.0f, 1, C_CYAN, C_INK);
    DrawTextPxCentered("CHOOSE AN UPGRADE", 323.0f, 38.0f, 3, C_INK);
    DrawTextPxCentered("CHOOSE AN UPGRADE", 320.0f, 35.0f, 3, C_CREAM);
    DrawTextPxCentered("PICK ONE  //  CLICK OR PRESS [1] [2] [3]", 320.0f, 67.0f, 1, C_MUTED);

    for (int i = 0; i < MAX_UPGRADE_CHOICES; ++i) {
        uiCardRect[i] = (Rectangle){ 46.0f + (float)i * 186.0f, 86.0f, 176.0f, 208.0f };
        float rev = Clampf((upgradeAnim - (float)i * 0.10f) / 0.65f, 0.0f, 1.0f);
        DrawUpgradeCard(i, uiCardRect[i], upgradeHover == i && upgradeInputDelay <= 0.0f, upgradeChoices[i], rev);
    }
    if (upgradeInputDelay > 0.0f) {
        DrawTextPxCentered("SYNCING UPGRADE CHOICES...", 320.0f, 304.0f, 1, FadeC(C_CYAN, 0.6f + 0.3f * sinf(globalTime * 14.0f)));
    } else {
        DrawTextPxCentered("UPGRADES STACK FOR THE REST OF THE RUN  //  CHOOSE WISELY", 320.0f, 308.0f, 1, C_DIM);
    }
    DrawTextPxCentered("HP IS RESTORED BY FIELD REPAIR AND NANITE REPAIR", 320.0f, 322.0f, 1, RGBA(105, 100, 128, 220));
    EndUiSpace();
}

/* ------------------------------------------------------------------------- */
/*  Pause & game over overlays                                                */
/* ------------------------------------------------------------------------- */
static void DrawPauseOverlay(void) {
    DrawRectangle(0, 0, viewW, VH, RGBA(9, 8, 16, 188));
    BeginUiSpace();
    DrawPanelBox(110, 36, 420, 280, C_PANEL, C_BORDER, C_AMBER);
    DrawTextPxCentered("PAUSED", 323.0f, 51.0f, 3, C_INK);
    DrawTextPxCentered("PAUSED", 320.0f, 48.0f, 3, C_CREAM);
    DrawTextPxCentered("SIMULATION FROZEN", 320.0f, 74.0f, 1, C_CYAN);
    DrawRectangle(128, 86, 384, 1, C_BORDER);

    char line[128];
    int mins = (int)(runTime / 60.0f), secs = (int)runTime % 60;
    int drawn = 0;
#if !defined(PLATFORM_WEB)
    uiResumeBtn = (Rectangle){ 240.0f, 92.0f, 160.0f, 22.0f };
    uiSettingsBtn = (Rectangle){ 240.0f, 118.0f, 160.0f, 20.0f };
    uiRestartBtn = (Rectangle){ 240.0f, 142.0f, 160.0f, 20.0f };
    uiMenuBtn = (Rectangle){ 240.0f, 166.0f, 160.0f, 20.0f };
    DrawButton(uiResumeBtn, "RESUME [ESC]", C_AMBER, true, PointInRect(virtualMouse, uiResumeBtn), 1);
    DrawButton(uiSettingsBtn, "SETTINGS", C_CYAN, false, PointInRect(virtualMouse, uiSettingsBtn), 1);
    DrawButton(uiRestartBtn, "RESTART RUN [R]", C_CYAN, false, PointInRect(virtualMouse, uiRestartBtn), 1);
    DrawButton(uiMenuBtn, "QUIT TO MENU", C_RED, false, PointInRect(virtualMouse, uiMenuBtn), 1);
#if defined(PLATFORM_ANDROID)
    uiFullscreenBtn = (Rectangle){ 0 }; /* not relevant on Android */
#else
    uiFullscreenBtn = (Rectangle){ 414.0f, 44.0f, 106.0f, 14.0f };
    {
        bool hfs = PointInRect(virtualMouse, uiFullscreenBtn);
        DrawRectangle((int)uiFullscreenBtn.x, (int)uiFullscreenBtn.y, (int)uiFullscreenBtn.width, (int)uiFullscreenBtn.height, hfs ? C_AMBER : RGBA(35, 32, 50, 240));
        DrawRectOutline((int)uiFullscreenBtn.x, (int)uiFullscreenBtn.y, (int)uiFullscreenBtn.width, (int)uiFullscreenBtn.height, hfs ? C_CREAM : C_BORDER, 1);
        DrawTextPxCentered("FULLSCREEN [F11]", 467.0f, 48.0f, 1, hfs ? C_INK : C_CYAN);
    }
#endif

    snprintf(line, sizeof(line), "WAVE %02d  //  SCORE %07d  //  %d KILLS  //  %02d:%02d", wave, score, kills, mins, secs);
    DrawTextPxCentered(line, 320.0f, 193.0f, 1, C_CREAM);
    DrawRectangle(128, 205, 384, 1, C_BORDER);
    DrawTextPx("CURRENT BUILD", 128.0f, 211.0f, 1, C_AMBER);
    for (int i = 0; i < UP_COUNT; ++i) {
        int lv = player.upgrade[i];
        if (lv <= 0) continue;
        int col = drawn & 1;
        int row = drawn >> 1;
        float x = col == 0 ? 128.0f : 328.0f;
        float y = 223.0f + (float)row * 11.0f;
        Color uc = UpgradeColor(i);
        DrawTextPx(UPGRADES[i].name, x, y, 1, uc);
        DrawTextPx(TextFormat("%d/%d", lv, UPGRADES[i].maxLevel), x + 116.0f, y, 1, C_CREAM);
        drawn++;
    }
    if (drawn == 0) DrawTextPx("NO UPGRADES YET - CLEAR A WAVE TO PICK ONE.", 128.0f, 223.0f, 1, C_MUTED);
#if defined(PLATFORM_ANDROID)
    DrawTextPxCentered("TAP TO CHOOSE  //  M MUTE  //  SETTINGS OPENS AIM OPTIONS", 320.0f, 328.0f, 1, C_MUTED);
#else
    DrawTextPxCentered("ESC RESUME  R RESTART  M MUTE  F11 / SHIFT+ENTER FULLSCREEN", 320.0f, 328.0f, 1, C_MUTED);
#endif
#else
    uiResumeBtn = (Rectangle){ 240.0f, 94.0f, 160.0f, 24.0f };
    uiRestartBtn = (Rectangle){ 240.0f, 124.0f, 160.0f, 21.0f };
    uiMenuBtn = (Rectangle){ 240.0f, 151.0f, 160.0f, 21.0f };
    DrawButton(uiResumeBtn, "RESUME [ESC]", C_AMBER, true, PointInRect(virtualMouse, uiResumeBtn), 1);
    DrawButton(uiRestartBtn, "RESTART RUN [R]", C_CYAN, false, PointInRect(virtualMouse, uiRestartBtn), 1);
    DrawButton(uiMenuBtn, "QUIT TO MENU", C_RED, false, PointInRect(virtualMouse, uiMenuBtn), 1);
    uiFullscreenBtn = (Rectangle){ 414.0f, 44.0f, 106.0f, 14.0f };
    {
        bool hfs = PointInRect(virtualMouse, uiFullscreenBtn);
        DrawRectangle((int)uiFullscreenBtn.x, (int)uiFullscreenBtn.y, (int)uiFullscreenBtn.width, (int)uiFullscreenBtn.height, hfs ? C_AMBER : RGBA(35, 32, 50, 240));
        DrawRectOutline((int)uiFullscreenBtn.x, (int)uiFullscreenBtn.y, (int)uiFullscreenBtn.width, (int)uiFullscreenBtn.height, hfs ? C_CREAM : C_BORDER, 1);
        DrawTextPxCentered("FULLSCREEN [F11]", 467.0f, 48.0f, 1, hfs ? C_INK : C_CYAN);
    }

    snprintf(line, sizeof(line), "WAVE %02d  //  SCORE %07d  //  %d KILLS  //  %02d:%02d", wave, score, kills, mins, secs);
    DrawTextPxCentered(line, 320.0f, 182.0f, 1, C_CREAM);
    DrawRectangle(128, 196, 384, 1, C_BORDER);
    DrawTextPx("CURRENT BUILD", 128.0f, 204.0f, 1, C_AMBER);
    for (int i = 0; i < UP_COUNT; ++i) {
        int lv = player.upgrade[i];
        if (lv <= 0) continue;
        int col = drawn & 1;
        int row = drawn >> 1;
        float x = col == 0 ? 128.0f : 328.0f;
        float y = 218.0f + (float)row * 11.0f;
        Color uc = UpgradeColor(i);
        DrawTextPx(UPGRADES[i].name, x, y, 1, uc);
        DrawTextPx(TextFormat("%d/%d", lv, UPGRADES[i].maxLevel), x + 116.0f, y, 1, C_CREAM);
        drawn++;
    }
    if (drawn == 0) DrawTextPx("NO UPGRADES YET - CLEAR A WAVE TO PICK ONE.", 128.0f, 218.0f, 1, C_MUTED);
    if (drawn > 14) { /* 7 rows fit in the panel; 13 upgrades max so this is just a safety net */ }

    DrawTextPxCentered("ESC RESUME  R RESTART  M MUTE  F11 / SHIFT+ENTER FULLSCREEN", 320.0f, 328.0f, 1, C_MUTED);
#endif
    EndUiSpace();
}

static void DrawGameOverOverlay(void) {
    float fade = Clampf(gameOverTimer / 0.4f, 0.0f, 1.0f);
    DrawRectangle(0, 0, viewW, VH, FadeC(RGBA(10, 5, 10, 185), fade));
    DrawRectangle(0, 0, viewW, 5, FadeC(C_RED, fade));
    DrawRectangle(0, VH - 5, viewW, 5, FadeC(C_RED, fade));
    BeginUiSpace();
    DrawPanelBox(120, 34, 400, 280, C_PANEL, RGB(118, 44, 54), C_RED);

    DrawTextPxCentered("RUN TERMINATED  //  FOUNDRY OVERRUN", 320.0f, 46.0f, 1, C_RED);
    DrawTextPxCentered("SCRAPPED!", 323.0f, 65.0f, 4, C_INK);
    DrawTextPxCentered("SCRAPPED!", 320.0f, 62.0f, 4, C_RED);
    DrawTextPxCentered("SCRAPPED!", 320.0f, 60.0f, 4, C_AMBER);
    DrawRectangle(142, 94, 356, 1, RGB(118, 44, 54));

    if (newHighScore) {
        float pu = 0.65f + 0.35f * sinf(globalTime * 7.0f);
        DrawTextPxCentered("NEW HIGH SCORE!", 320.0f, 101.0f, 1, FadeC(C_YELLOW, pu));
    } else {
        DrawTextPxCentered("THE FOUNDRY REMEMBERS ITS FALLEN.", 320.0f, 101.0f, 1, C_DIM);
    }

    int mins = (int)(runTime / 60.0f), secs = (int)runTime % 60;
    const char *labels[5] = { "WAVE REACHED", "FINAL SCORE", "ENEMIES SCRAPPED", "SCRAP RECOVERED", "TIME SURVIVED" };
    char values[5][32];
    snprintf(values[0], sizeof(values[0]), "WAVE %02d", wave);
    snprintf(values[1], sizeof(values[1]), "%07d", score);
    snprintf(values[2], sizeof(values[2]), "%d", kills);
    snprintf(values[3], sizeof(values[3]), "%d", scrapAll);
    snprintf(values[4], sizeof(values[4]), "%02d:%02d", mins, secs);
    for (int i = 0; i < 5; ++i) {
        float y = 116.0f + (float)i * 13.0f;
        DrawTextPx(labels[i], 148.0f, y, 1, C_MUTED);
        Color vc = (i == 1) ? C_AMBER : (i == 0 ? C_CYAN : C_CREAM);
        DrawTextPxRight(values[i], 492.0f, y, 1, vc);
    }
    DrawRectangle(142, 185, 356, 1, RGB(76, 40, 52));
    char best[96];
    snprintf(best, sizeof(best), "BEST SCORE %07d  //  BEST WAVE %02d", saveData.highScore, saveData.bestWave);
    DrawTextPxCentered(best, 320.0f, 193.0f, 1, C_YELLOW);

    uiRetryBtn = (Rectangle){ 176.0f, 214.0f, 140.0f, 26.0f };
    uiGameOverMenuBtn = (Rectangle){ 328.0f, 214.0f, 140.0f, 26.0f };
    DrawButton(uiRetryBtn, "RETRY [ENTER]", C_AMBER, true, PointInRect(virtualMouse, uiRetryBtn), 1);
    DrawButton(uiGameOverMenuBtn, "MAIN MENU [ESC]", C_CYAN, false, PointInRect(virtualMouse, uiGameOverMenuBtn), 1);
    DrawTextPxCentered("DASH THROUGH BULLETS - YOU CANNOT BE HIT MID-DASH.", 320.0f, 254.0f, 1, C_DIM);
    DrawTextPxCentered("CLICK A BUTTON OR USE THE KEYS ABOVE", 320.0f, 270.0f, 1, RGBA(105, 100, 128, 210));
    DrawTextPxCentered("IRONWAVE  //  RUN ENDED", 320.0f, 328.0f, 1, RGBA(140, 120, 130, 210));
    EndUiSpace();
    (void)fade;
}

/* ------------------------------------------------------------------------- */
/*  Native settings overlay (aim mode)                                        */
/* ------------------------------------------------------------------------- */
#if !defined(PLATFORM_WEB)
static void DrawAimOptionCard(Rectangle r, const char *title, const char *desc, bool active, bool hovered, Color accent) {
    Color fill = active ? RGBA(31, 28, 46, 250) : (hovered ? RGBA(26, 23, 38, 238) : RGBA(17, 15, 26, 230));
    Color border = active ? accent : (hovered ? C_CREAM : C_BORDER);
    DrawPanelBox((int)r.x, (int)r.y, (int)r.width, (int)r.height, fill, border, accent);
    if (active) {
        DrawRectOutline((int)r.x - 1, (int)r.y - 1, (int)r.width + 2, (int)r.height + 2, accent, 1);
    }
    DrawTextPxCentered(title, r.x + r.width * 0.5f, r.y + 13.0f, 2, active ? accent : C_CREAM);
    /* selection indicator box (top-right) */
    int ix = (int)(r.x + r.width - 27.0f), iy = (int)(r.y + 10.0f);
    DrawRectOutline(ix, iy, 15, 15, active ? accent : C_BORDER, 1);
    if (active) DrawRectangle(ix + 4, iy + 4, 7, 7, accent);
    DrawWrappedTextPx(desc, r.x + 14.0f, r.y + 42.0f, (int)r.width - 28, active ? C_CREAM : C_MUTED, 11, 5);
    int sy = (int)(r.y + r.height - 27.0f);
    if (active) {
        DrawRectangle((int)r.x + 8, sy, (int)r.width - 16, 19, FadeC(accent, 0.24f));
        DrawRectOutline((int)r.x + 8, sy, (int)r.width - 16, 19, accent, 1);
        DrawTextPxCentered("ACTIVE", r.x + r.width * 0.5f, (float)sy + 6.0f, 1, accent);
    } else {
#if defined(PLATFORM_ANDROID)
        DrawTextPxCentered("TAP TO SELECT", r.x + r.width * 0.5f, (float)sy + 6.0f, 1, hovered ? C_CREAM : C_DIM);
#else
        DrawTextPxCentered("CLICK TO SELECT", r.x + r.width * 0.5f, (float)sy + 6.0f, 1, hovered ? C_CREAM : C_DIM);
#endif
    }
}

static void DrawSettingsOverlay(void) {
    DrawRectangle(0, 0, viewW, VH, RGBA(8, 7, 14, 216));
    BeginUiSpace();
    DrawPanelBox(60, 16, 520, 328, C_PANEL, C_BORDER, C_AMBER);
    DrawTextPxCentered("SETTINGS", 321.0f, 25.0f, 2, C_INK);
    DrawTextPxCentered("SETTINGS", 320.0f, 23.0f, 2, C_CREAM);
    DrawTextPxCentered("CONTROL OPTIONS  //  AIMING MODE", 320.0f, 42.0f, 1, C_CYAN);
    DrawRectangle(78, 53, 484, 1, C_BORDER);
    DrawTextPx("AIMING", 82.0f, 61.0f, 1, C_AMBER);
    DrawTextPxRight("CHOOSE HOW YOU AIM AND FIRE", 558.0f, 61.0f, 1, C_DIM);

    uiAimAutoBtn = (Rectangle){ 84.0f, 74.0f, 226.0f, 146.0f };
    uiAimManualBtn = (Rectangle){ 330.0f, 74.0f, 226.0f, 146.0f };
    bool hoverAuto = PointInRect(virtualMouse, uiAimAutoBtn);
    bool hoverManual = PointInRect(virtualMouse, uiAimManualBtn);
#if defined(PLATFORM_ANDROID)
    const char *autoDesc = "JOYSTICK MOVES. THE GAME AIMS AND FIRES AT THE NEAREST ENEMY AUTOMATICALLY.";
    const char *manualDesc = "MOVE WITH THE LEFT JOYSTICK. PUSH THE RIGHT AIM JOYSTICK TO AIM AND FIRE. RELEASE IT TO STOP SHOOTING.";
#else
    const char *autoDesc = "WASD MOVES. THE GAME AIMS AND FIRES AT THE NEAREST ENEMY AUTOMATICALLY.";
    const char *manualDesc = "MOUSE AIMS. HOLD LEFT CLICK TO FIRE AT WILL.";
#endif
    DrawAimOptionCard(uiAimAutoBtn, "AUTOMATIC AIM", autoDesc, nativeAimMode == 0, hoverAuto, C_AMBER);
    DrawAimOptionCard(uiAimManualBtn, "MANUAL AIM", manualDesc, nativeAimMode == 1, hoverManual, C_CYAN);

    char cur[64];
    snprintf(cur, sizeof(cur), "ACTIVE MODE: %s", nativeAimMode ? "MANUAL AIM" : "AUTOMATIC AIM");
    DrawTextPxCentered(cur, 320.0f, 229.0f, 1, nativeAimMode ? C_CYAN : C_AMBER);
#if defined(PLATFORM_ANDROID)
    DrawTextPxCentered("TAP AN OPTION TO SWITCH IMMEDIATELY  //  SAVED ON THIS DEVICE", 320.0f, 241.0f, 1, C_DIM);
#else
    DrawTextPxCentered("CLICK AN OPTION TO SWITCH IMMEDIATELY  //  SAVED ON THIS DEVICE", 320.0f, 241.0f, 1, C_DIM);
#endif
    uiSettingsBackBtn = (Rectangle){ 240.0f, 260.0f, 160.0f, 28.0f };
    DrawButton(uiSettingsBackBtn, "BACK [ESC]", C_AMBER, true, PointInRect(virtualMouse, uiSettingsBackBtn), 1);
    DrawTextPxCentered("RETURNS TO TITLE OR PAUSE  //  [ESC]", 320.0f, 297.0f, 1, C_MUTED);
#if defined(PLATFORM_ANDROID)
    DrawTextPxCentered(nativeAimMode
        ? "MANUAL: LEFT STICK MOVES  //  RIGHT STICK AIMS + FIRES"
        : "AUTOMATIC: JOYSTICK MOVES  //  AUTO-AIM + FIRE IN RANGE",
        320.0f, 316.0f, 1, RGBA(140, 132, 160, 220));
#else
    DrawTextPxCentered(nativeAimMode
        ? "MANUAL: MOUSE AIMS  //  HOLD LEFT CLICK TO FIRE"
        : "AUTOMATIC: WASD MOVES  //  AUTO-AIM + FIRE IN RANGE",
        320.0f, 316.0f, 1, RGBA(140, 132, 160, 220));
#endif
    EndUiSpace();
}
#endif /* !PLATFORM_WEB */

/* ------------------------------------------------------------------------- */
/*  Title / how-to-play                                                       */
/* ------------------------------------------------------------------------- */
static float Hash01(int i) {
    float v = sinf((float)i * 12.9898f + 78.233f) * 43758.5453f;
    return v - floorf(v);
}

static void DrawMenuBackdrop(void) {
    camDraw.x = floorf(Clampf(480.0f + sinf(globalTime * 0.10f) * 16.0f, 0.0f, WORLD_W - viewW));
    camDraw.y = floorf(Clampf(332.0f + cosf(globalTime * 0.083f) * 9.0f, 0.0f, WORLD_H - VH));
    DrawBackdropWorld();

    /* dark veil */
    DrawRectangle(0, 0, viewW, VH, RGBA(10, 9, 18, 168));
    for (int i = 0; i < 8; ++i) {
        int a = 26 - i * 3;
        DrawRectangle(0, i * 3, viewW, 3, RGBA(8, 7, 14, (unsigned char)a));
        DrawRectangle(0, VH - (i + 1) * 3, viewW, 3, RGBA(8, 7, 14, (unsigned char)a));
    }

    /* giant slow gears framing the screen */
    DrawGear(V2(60.0f, 304.0f), 92.0f, 14, globalTime * 0.10f, RGBA(46, 41, 68, 170), RGBA(22, 20, 34, 200));
    DrawRing(V2(60.0f, 304.0f), 92.0f * 0.58f, 92.0f * 0.60f, 0.0f, 360.0f, 48, RGBA(255, 188, 74, 44));
    DrawGear(V2((float)viewW - 46.0f, 62.0f), 58.0f, 12, -globalTime * 0.14f, RGBA(46, 41, 68, 160), RGBA(22, 20, 34, 190));
    DrawGear(V2((float)viewW - 74.0f, 252.0f), 34.0f, 10, globalTime * 0.24f, RGBA(44, 39, 64, 130), RGBA(22, 20, 34, 160));

    /* drifting embers */
    for (int i = 0; i < 34; ++i) {
        float hx = Hash01(i * 3 + 1), hy = Hash01(i * 3 + 2), hs = Hash01(i * 3 + 3);
        float phase = fmodf(globalTime * (0.035f + 0.045f * hs) + hy, 1.0f);
        float x = hx * viewW + sinf(globalTime * (0.5f + hs) + (float)i) * 14.0f;
        float y = VH + 12.0f - phase * (VH + 24.0f);
        float a = sinf(phase * PI);
        int sz = (i % 6 == 0) ? 2 : 1;
        Color c = (i % 3 == 0) ? C_CYAN : ((i % 3 == 1) ? C_AMBER : C_ORANGE);
        DrawRectangle((int)x, (int)y, sz, sz, FadeC(c, a * 0.65f));
    }
}

static void DrawMainMenu(void) {
    bool hasLogo = assets.logoOk;

    if (!hasLogo) {
        /* top tagline (fallback when the custom logo texture is unavailable) */
        DrawTextPxCentered("FOUNDRY DEFENSE INITIATIVE  //  COG-7 DISTRICT", 320.0f, 23.0f, 1, C_MUTED);
        DrawTextPxCentered("A TOP-DOWN PIXEL ARENA SHOOTER", 320.0f, 34.0f, 1, C_CYAN);

        /* title with chunky extruded shadows */
        int ts = 7, tx = 155, ty = 50;
        int waveX = tx + 4 * 6 * ts;
        DrawTextPx("IRON", tx + 5, ty + 5, ts, RGBA(0, 0, 0, 150));
        DrawTextPx("WAVE", waveX + 5, ty + 5, ts, RGBA(0, 0, 0, 150));
        DrawTextPx("IRON", tx + 3, ty + 3, ts, RGB(112, 58, 42));
        DrawTextPx("WAVE", waveX + 3, ty + 3, ts, RGB(150, 74, 36));
        DrawTextPx("IRON", tx + 1, ty + 1, ts, RGB(196, 120, 62));
        DrawTextPx("WAVE", waveX + 1, ty + 1, ts, RGB(220, 136, 52));
        DrawTextPx("IRON", tx, ty, ts, C_CREAM);
        DrawTextPx("WAVE", waveX, ty, ts, C_AMBER);
        /* glint sweep across the title every few seconds */
        float sweep = fmodf(globalTime * 0.35f, 2.2f);
        if (sweep < 0.9f) {
            int gx = tx - 20 + (int)(sweep / 0.9f * (float)(TextWidthPx("IRONWAVE", ts) + 40));
            for (int k = 0; k < 6; ++k) {
                DrawRectangle(gx + k * 2, ty, 1, 5 * ts, RGBA(255, 255, 255, 32));
                DrawRectangle(gx + k * 2, ty + 5 * ts, 1, 2 * ts, RGBA(255, 255, 255, 32));
            }
        }
    } else {
        /* top taglines + the custom pixel-art logo (384x104, native 1:1 virtual pixel scale) */
        DrawTextPxCentered("FOUNDRY DEFENSE INITIATIVE  //  COG-7 DISTRICT", 320.0f, 7.0f, 1, C_MUTED);
        DrawTextPxCentered("A TOP-DOWN PIXEL ARENA SHOOTER", 320.0f, 17.0f, 1, C_CYAN);
        DrawTexture(assets.logo, 128, 29, WHITE);
    }

    /* flanking rotating gears and rules */
    float gearY = hasLogo ? 83.0f : 76.0f;
    float gearLx = hasLogo ? 86.0f : 103.0f;
    float gearRx = hasLogo ? 554.0f : 537.0f;
    DrawGear(V2(gearLx, gearY), 15.0f, 9, globalTime * 0.9f, C_AMBER, C_INK);
    DrawCircleV(V2(gearLx, gearY), 2.5f, C_RED);
    DrawGear(V2(gearRx, gearY), 15.0f, 9, -globalTime * 0.9f, C_CYAN, C_INK);
    DrawCircleV(V2(gearRx, gearY), 2.5f, C_RED);
    if (hasLogo) {
        DrawRectangle(38, (int)gearY, 28, 1, C_BORDER);
        DrawRectangle(574, (int)gearY, 28, 1, C_BORDER);
    } else {
        DrawRectangle(52, 76, 36, 1, C_BORDER);
        DrawRectangle(552, 76, 36, 1, C_BORDER);
    }

    /* subtitle */
    float subY = hasLogo ? 128.0f : 112.0f;
    DrawTextPxCentered("LAST STAND OF THE FOUNDRY", 321.0f, subY + 1.0f, 2, C_INK);
    DrawTextPxCentered("LAST STAND OF THE FOUNDRY", 320.0f, subY, 2, C_CYAN);
    DrawTextPxCentered("THE SWARM IS COMING. THE FORGE IS YOURS.", 320.0f, hasLogo ? 145.0f : 133.0f, 1, C_MUTED);

    /* buttons + lower info layout */
    float recY, promptY, audioY;
#if !defined(PLATFORM_WEB)
    /* Native (Android + desktop): 4-button title stack (Start / How To / Settings / Quit) */
    uiStartBtn = (Rectangle){ 226.0f, 154.0f, 188.0f, 27.0f };
    uiHowBtn = (Rectangle){ 250.0f, 188.0f, 140.0f, 19.0f };
    uiSettingsBtn = (Rectangle){ 250.0f, 211.0f, 140.0f, 19.0f };
    uiQuitBtn = (Rectangle){ 270.0f, 234.0f, 100.0f, 18.0f };
    bool hStart = (menuSelection == 0);
    bool hHow = (menuSelection == 1);
    bool hSet = (menuSelection == 2);
    bool hQuit = (menuSelection == 3);
    DrawButton(uiStartBtn, "START RUN", C_AMBER, true, hStart, 2);
    DrawButton(uiHowBtn, "HOW TO PLAY", C_CYAN, false, hHow, 1);
    DrawButton(uiSettingsBtn, "SETTINGS", C_CYAN, false, hSet, 1);
    DrawButton(uiQuitBtn, "QUIT", C_RED, false, hQuit, 1);
    recY = 256.0f;
    promptY = 267.0f;
    audioY = 279.0f;
#else
    float startY = hasLogo ? 156.0f : 152.0f;
    float howY = hasLogo ? 192.0f : 193.0f;
    float quitY = hasLogo ? 218.0f : 220.0f;
    uiStartBtn = (Rectangle){ 226.0f, startY, 188.0f, 30.0f };
    uiHowBtn = (Rectangle){ 250.0f, howY, 140.0f, 21.0f };
    uiQuitBtn = (Rectangle){ 270.0f, quitY, 100.0f, 19.0f };
    bool hStart = (menuSelection == 0);
    bool hHow = (menuSelection == 1);
    bool hQuit = (menuSelection == 2);
    DrawButton(uiStartBtn, "START RUN", C_AMBER, true, hStart, 2);
    DrawButton(uiHowBtn, "HOW TO PLAY", C_CYAN, false, hHow, 1);
    DrawButton(uiQuitBtn, "QUIT", C_RED, false, hQuit, 1);
    recY = hasLogo ? 245.0f : 251.0f;
    promptY = hasLogo ? 259.0f : 268.0f;
    audioY = hasLogo ? 276.0f : 285.0f;
#endif

    /* record + blinking prompt */
    if (saveData.highScore > 0) {
        char rec[96];
        snprintf(rec, sizeof(rec), "BEST SCORE %07d   //   BEST WAVE %02d", saveData.highScore, saveData.bestWave);
        DrawTextPxCentered(rec, 320.0f, recY, 1, C_YELLOW);
    } else {
        DrawTextPxCentered("NO RECORDS YET - FORGE THE FIRST ONE", 320.0f, recY, 1, C_MUTED);
    }
    float blink = 0.45f + 0.55f * (0.5f + 0.5f * sinf(globalTime * 4.0f));
    DrawTextPxCentered("UP / DOWN CHOOSE  //  ENTER CONFIRM  //  OR CLICK", 320.0f, promptY, 1, FadeC(C_AMBER, blink));

    /* audio status line (visible feedback for M mute / missing device) */
    {
        char audioLine[128];
        Color ac = C_GREEN;
        if (!IsAudioDeviceReady()) {
            snprintf(audioLine, sizeof(audioLine), "AUDIO: DEVICE NOT READY - SOUND UNAVAILABLE");
            ac = C_RED;
        } else if (!audioState.musicOk[MUS_MENU] || !audioState.sfxOk[SFX_UI_CLICK]) {
            snprintf(audioLine, sizeof(audioLine), "AUDIO: FILES MISSING - CHECK ASSETS/AUDIO");
            ac = C_ORANGE;
        } else if (audioState.muted) {
            snprintf(audioLine, sizeof(audioLine), "AUDIO: OFF [M]");
            ac = C_RED;
        } else {
            snprintf(audioLine, sizeof(audioLine), "AUDIO: ON [M]");
            ac = C_GREEN;
        }
        DrawTextPxCentered(audioLine, 320.0f, audioY, 1, ac);
    }

    /* footer control strip */
    DrawPanelBox(24, 312, 592, 34, RGBA(13, 12, 22, 225), C_BORDER, C_AMBER);
#if defined(PLATFORM_ANDROID)
    uiFullscreenBtn = (Rectangle){ 0 };
    {
        char modeLine[128];
        snprintf(modeLine, sizeof(modeLine), "AIM MODE: %s  //  CHANGE IN SETTINGS", nativeAimMode ? "MANUAL" : "AUTOMATIC");
        DrawTextPxCentered(modeLine, 320.0f, 318.0f, 1, nativeAimMode ? C_CYAN : C_CREAM);
        DrawTextPxCentered("PAUSE TO OPEN SETTINGS ANYTIME  //  JOYSTICK + BUTTONS ON TOUCH", 320.0f, 332.0f, 1, C_DIM);
    }
#elif !defined(PLATFORM_WEB)
    /* Native desktop: keep clickable FULLSCREEN [F11] + aim-mode line in footer */
    DrawTextPxCentered(nativeAimMode
        ? "WASD MOVE  //  MOUSE AIM + FIRE  //  SPACE DASH  //  E TAKE GUN  //  Q SWAP"
        : "WASD MOVE  //  AUTO-AIM FIRE  //  SPACE DASH  //  E TAKE GUN  //  Q SWAP",
        320.0f, 318.0f, 1, C_CREAM);
    {
        char modeLine[64];
        snprintf(modeLine, sizeof(modeLine), "AIM: %s  //  ESC PAUSE  //  M MUTE", nativeAimMode ? "MANUAL" : "AUTOMATIC");
        DrawTextPx(modeLine, 34.0f, 332.0f, 1, nativeAimMode ? C_CYAN : C_DIM);
    }
    DrawTextPx("C + RAYLIB V1.0", 352.0f, 332.0f, 1, C_DIM);
    uiFullscreenBtn = (Rectangle){ 498.0f, 328.0f, 106.0f, 14.0f };
    {
        bool hfs = PointInRect(virtualMouse, uiFullscreenBtn) && menuPage == 0;
        DrawRectangle((int)uiFullscreenBtn.x, (int)uiFullscreenBtn.y, (int)uiFullscreenBtn.width, (int)uiFullscreenBtn.height, hfs ? C_AMBER : RGBA(35, 32, 50, 240));
        DrawRectOutline((int)uiFullscreenBtn.x, (int)uiFullscreenBtn.y, (int)uiFullscreenBtn.width, (int)uiFullscreenBtn.height, hfs ? C_CREAM : C_BORDER, 1);
        DrawTextPxCentered("FULLSCREEN [F11]", 551.0f, 332.0f, 1, hfs ? C_INK : C_CYAN);
    }
#else
    DrawTextPxCentered("WASD MOVE  //  MOUSE AIM + FIRE  //  SPACE DASH  //  E TAKE GUN  //  Q SWAP", 320.0f, 318.0f, 1, C_CREAM);
    DrawTextPx("ESC PAUSE // M MUTE // F11 / SHIFT+ENTER FULLSCREEN", 34.0f, 332.0f, 1, C_DIM);
    DrawTextPx("C + RAYLIB V1.0", 352.0f, 332.0f, 1, C_DIM);
    uiFullscreenBtn = (Rectangle){ 498.0f, 328.0f, 106.0f, 14.0f };
    {
        bool hfs = PointInRect(virtualMouse, uiFullscreenBtn) && menuPage == 0;
        DrawRectangle((int)uiFullscreenBtn.x, (int)uiFullscreenBtn.y, (int)uiFullscreenBtn.width, (int)uiFullscreenBtn.height, hfs ? C_AMBER : RGBA(35, 32, 50, 240));
        DrawRectOutline((int)uiFullscreenBtn.x, (int)uiFullscreenBtn.y, (int)uiFullscreenBtn.width, (int)uiFullscreenBtn.height, hfs ? C_CREAM : C_BORDER, 1);
        DrawTextPxCentered("FULLSCREEN [F11]", 551.0f, 332.0f, 1, hfs ? C_INK : C_CYAN);
    }
#endif
}

static void DrawHowToEnemy(EnemyType type, Vector2 center, float size) {
    Texture2D *tex = NULL; int fw = 16, frames = 2;
    bool ok = EnemyTexture(type, &tex, &fw, &frames);
    if (ok) {
        DrawTexturePro(*tex, (Rectangle){ 0, 0, (float)fw, (float)fw }, (Rectangle){ center.x, center.y, size, size },
                       V2(size * 0.5f, size * 0.5f), 0.0f, WHITE);
    } else {
        Enemy tmp; memset(&tmp, 0, sizeof(tmp));
        tmp.type = type; tmp.radius = size * 0.35f; tmp.angle = 0.0f;
        DrawEnemyFallback(&tmp, center, 0.0f);
    }
}

static void DrawHowToOverlay(void) {
    uiFullscreenBtn = (Rectangle){ 0 };
    DrawPanelBox(36, 20, 568, 322, C_PANEL, C_BORDER, C_AMBER);
    DrawTextPxCentered("HOW TO PLAY", 320.0f, 30.0f, 2, C_CREAM);
    DrawTextPxCentered("FIELD MANUAL 01  //  SURVIVAL PROTOCOL", 320.0f, 48.0f, 1, C_CYAN);
    DrawRectangle(50, 59, 540, 1, C_BORDER);

    /* left column: controls */
    DrawTextPx("CONTROLS", 56.0f, 67.0f, 1, C_AMBER);
    static const char *acts[9] = { "MOVE", "AIM", "FIRE", "DASH (I-FRAMES)", "SWAP GUNS", "TAKE GUN CRATE", "PAUSE", "MUTE / FULLSCREEN", "PICK UPGRADE" };
    static const char *keys[9] = { "WASD / ARROWS", "MOUSE", "HOLD LEFT MOUSE", "SPACE / SHIFT", "Q", "E", "ESC / P", "M / F11 / SHIFT+ENTER", "CLICK / 1 2 3" };
    for (int i = 0; i < 9; ++i) {
        float y = 81.0f + (float)i * 12.0f;
        DrawTextPx(acts[i], 56.0f, y, 1, C_CREAM);
        DrawTextPxRight(keys[i], 298.0f, y, 1, C_CYAN);
    }
    DrawRectangle(56, 194, 242, 1, RGB(60, 56, 82));
    DrawTextPx("THE LOOP", 56.0f, 202.0f, 1, C_AMBER);
    static const char *loop[5] = {
        "1. SURVIVE EACH WAVE. GRAB THE SCRAP.",
        "2. TAKE A NEW GUN FROM CRATES [E].",
        "3. PICK 1 OF 3 UPGRADES AFTER EACH WAVE.",
        "4. EVERY 5TH WAVE: A BOSS. DODGE RED!",
        "5. DASHING MAKES YOU INVULNERABLE."
    };
    for (int i = 0; i < 5; ++i) {
        DrawTextPx(loop[i], 56.0f, 216.0f + (float)i * 11.0f, 1, C_MUTED);
    }

    /* divider */
    for (int y = 66; y < 300; y += 6) DrawRectangle(308, y, 1, 3, RGB(64, 60, 86));

    /* right column: enemies */
    DrawTextPx("KNOW YOUR SWARM", 322.0f, 67.0f, 1, C_AMBER);
    static const EnemyType types[6] = { EN_GRUNT, EN_RUNNER, EN_SPITTER, EN_SPLITTER, EN_BRUTE, EN_BOSS };
    static const char *names[6] = { "GRUNT", "RUNNER", "SPITTER", "SPLITTER", "BRUTE", "THE FOREMAN" };
    static const char *descs[6] = {
        "CHASES YOU. DROPS SCRAP. EASY TARGET.",
        "FAST WEAVING DRONE. FRAGILE AND QUICK.",
        "KEEPS ITS DISTANCE AND FIRES ORBS. DODGE OR DASH.",
        "SPLITS INTO TWO MINI SWARMERS WHEN KILLED.",
        "ARMORED CHARGER. SIDESTEP THE RED TELEGRAPH LINE.",
        "BOSS EVERY 5TH WAVE. RADIAL BURSTS, FAN SHOTS, CHARGES AND SUMMONS."
    };
    for (int i = 0; i < 6; ++i) {
        float ry = 80.0f + (float)i * 36.0f;
        DrawRectangle(320, (int)ry - 2, 270, 34, (i & 1) ? RGBA(255, 255, 255, 7) : RGBA(0, 0, 0, 40));
        float sz = (types[i] == EN_BOSS) ? 34.0f : ((types[i] == EN_BRUTE) ? 30.0f : 28.0f);
        DrawHowToEnemy(types[i], V2(340.0f, ry + 15.0f), sz);
        Color nc = (types[i] == EN_BOSS) ? C_ORANGE : EnemyColor(types[i]);
        DrawTextPx(names[i], 368.0f, ry + 1.0f, 1, nc);
        DrawWrappedTextPx(descs[i], 368.0f, ry + 11.0f, 214, C_MUTED, 10, 2);
    }

    uiBackBtn = (Rectangle){ 254.0f, 306.0f, 132.0f, 23.0f };
    DrawButton(uiBackBtn, "BACK [ESC]", C_AMBER, true, PointInRect(virtualMouse, uiBackBtn), 1);
}

static void DrawMenu(void) {
    DrawMenuBackdrop();
    BeginUiSpace();
    if (menuPage == 0) DrawMainMenu();
    else DrawHowToOverlay();
    EndUiSpace();
}

/* ------------------------------------------------------------------------- */
/*  Master scene draw                                                         */
/* ------------------------------------------------------------------------- */
static void DrawLowHpVignette(void) {
    float frac = Clampf(player.hp / (float)PlayerMaxHp(), 0.0f, 1.0f);
    if (frac >= 0.30f || playerDeadHandled) return;
    float k = (0.30f - frac) / 0.30f;
    float pulse = 0.65f + 0.35f * sinf(globalTime * 5.5f);
    int a = (int)(k * pulse * 105.0f);
    if (a <= 0) return;
    Color c = RGBA(255, 48, 70, (unsigned char)a);
    DrawRectangle(0, 0, viewW, 16, c);
    DrawRectangle(0, VH - 16, viewW, 16, c);
    DrawRectangle(0, 16, 10, VH - 32, c);
    DrawRectangle(viewW - 10, 16, 10, VH - 32, c);
}

static void DrawOffscreenBossIndicator(void) {
    if (gameState != ST_PLAYING) return;
    Enemy *boss = FindEnemyById(bossId);
    if (!boss) return;
    Vector2 s = W2S(boss->pos);
    /* keep well clear of the HUD panels */
    if (s.x >= 26.0f && s.x <= (float)viewW - 26.0f && s.y >= 56.0f && s.y <= VH - 68.0f) return;

    Vector2 center = V2((float)viewW * 0.5f, 175.0f);
    Vector2 dir = V2Norm(V2Sub(s, center));
    float hw = (float)viewW * 0.5f - 66.0f, hh = 116.0f;
    float tx = fabsf(dir.x) > 0.0001f ? hw / fabsf(dir.x) : 100000.0f;
    float ty = fabsf(dir.y) > 0.0001f ? hh / fabsf(dir.y) : 100000.0f;
    float t = fminf(tx, ty);
    Vector2 p = V2(center.x + dir.x * t, center.y + dir.y * t);
    Vector2 perp = V2Perp(dir);
    float pulse = 0.5f + 0.5f * sinf(globalTime * 8.0f);
    Color col = boss->enraged ? C_RED : C_ORANGE;

    Vector2 tip = V2Add(p, V2Scale(dir, 12.0f + pulse * 2.0f));
    Vector2 base = V2Sub(p, V2Scale(dir, 5.0f));
    Vector2 b1 = V2Add(base, V2Scale(perp, 8.0f));
    Vector2 b2 = V2Sub(base, V2Scale(perp, 8.0f));
    Vector2 itip = V2Add(tip, V2Scale(dir, 2.5f));
    Vector2 ib1 = V2Add(b1, V2Add(V2Scale(dir, -2.0f), V2Scale(perp, 2.5f)));
    Vector2 ib2 = V2Add(b2, V2Add(V2Scale(dir, -2.0f), V2Scale(perp, -2.5f)));
    DrawTriangle(itip, ib1, ib2, C_INK);
    DrawTriangle(tip, b1, b2, col);
    DrawLineEx(V2Add(p, V2Scale(dir, -1.0f)), V2Add(p, V2Scale(dir, 4.0f)), 2.0f, C_CREAM);

    char label[32];
    snprintf(label, sizeof(label), "FOREMAN");
    Vector2 lp = V2Sub(p, V2Scale(dir, 18.0f));
    lp.x = Clampf(lp.x, 30.0f, (float)viewW - 30.0f);
    lp.y = Clampf(lp.y, 60.0f, VH - 72.0f);
    int tw = TextWidthPx(label, 1);
    DrawRectangle((int)lp.x - tw / 2 - 4, (int)lp.y - 3, tw + 8, 11, RGBA(14, 12, 22, 225));
    DrawRectangle((int)lp.x - tw / 2 - 4, (int)lp.y - 3, tw + 8, 1, col);
    DrawTextPxCentered(label, lp.x, lp.y, 1, col);
}

static void DrawGame(void) {
    if (gameState == ST_MENU) {
        DrawMenu();
        return;
    }
#if !defined(PLATFORM_WEB)
    if (gameState == ST_SETTINGS && settingsReturnState == ST_MENU) {
        /* Opened from the title: keep the animated menu backdrop behind settings. */
        DrawMenuBackdrop();
        DrawSettingsOverlay();
        return;
    }
#endif

    float shake = cameraShake;
    float shx = sinf(globalTime * 137.0f) * shake * 0.9f + sinf(globalTime * 71.0f) * shake * 0.35f;
    float shy = cosf(globalTime * 113.0f) * shake * 0.9f + cosf(globalTime * 61.0f) * shake * 0.35f;
    camDraw.x = floorf(Clampf(cameraTopLeft.x + shx, 0.0f, (float)WORLD_W - viewW));
    camDraw.y = floorf(Clampf(cameraTopLeft.y + shy, 0.0f, (float)WORLD_H - VH));

    DrawBackdropWorld();
    DrawDropsLayer();
    DrawRiftsLayer();
    DrawEnemiesLayer();
    DrawPlayerLayer();
    DrawParticlesLayer();
    DrawBulletsLayer();
    DrawFloatTextsLayer();
    if (gameState == ST_PLAYING) { DrawCratePrompt(); DrawOffscreenBossIndicator(); }
#if defined(PLATFORM_WEB)
    DrawWebDesktopAutoTarget();
#endif

    if (gameState != ST_GAMEOVER) DrawHud();
    if (gameState == ST_PLAYING) {
        DrawWaveBanner();
        DrawCrosshair();
#if defined(PLATFORM_WEB)
        DrawWebManualAim();
#elif !defined(PLATFORM_ANDROID)
        DrawNativeAutoAimReticle();
#endif
    }
    if (gameState == ST_PLAYING || gameState == ST_UPGRADE || gameState == ST_PAUSED) DrawLowHpVignette();
    if (screenFlash > 0.0f) {
        DrawRectangle(0, 0, viewW, VH, FadeC(screenFlashColor, Clampf(screenFlash * 0.55f, 0.0f, 0.5f)));
    }

    if (gameState == ST_UPGRADE) DrawUpgradeOverlay();
    else if (gameState == ST_PAUSED) DrawPauseOverlay();
    else if (gameState == ST_GAMEOVER) DrawGameOverOverlay();
#if !defined(PLATFORM_WEB)
    else if (gameState == ST_SETTINGS) DrawSettingsOverlay();
#endif
}


/* ========================================================================= */
/*  Main loop                                                                 */
/* ========================================================================= */
static void StartRunAtWave(int startWave) {
    StartRun();
    if (startWave <= 1) return;
    /* Developer/testing shortcut: jump straight to a chosen wave with a clean arena. */
    memset(enemies, 0, sizeof(enemies));
    memset(rifts, 0, sizeof(rifts));
    memset(bullets, 0, sizeof(bullets));
    for (int i = 0; i < MAX_DROPS; ++i) drops[i].active = false;
    bossId = -1;
    player.pos = V2(WORLD_W * 0.5f, WORLD_H * 0.5f);
    cameraFocus = player.pos;
    cameraTopLeft = V2(Clampf(player.pos.x - viewW * 0.5f, 0.0f, WORLD_W - viewW), Clampf(player.pos.y - VH * 0.5f, 0.0f, WORLD_H - VH));
    wave = startWave - 1;
    StartWave(startWave);
    TraceLog(LOG_INFO, "IRONWAVE: jumped to wave %d via IRONWAVE_WAVE", startWave);
}

static void GameFrame(void) {
    float dt = GetFrameTime();
    if (dt > 0.05f) dt = 0.05f;
    if (dt < 0.0f) dt = 0.0f;
    globalTime += dt;

    /* Keep the 640x360 canvas letterboxed and pixel-perfect in the window. */
    int sw = GetScreenWidth(), sh = GetScreenHeight();
    if (sw < 1) sw = 1;
    if (sh < 1) sh = 1;
#if defined(PLATFORM_ANDROID)
    /* Edge-to-edge fullscreen: adaptive canvas width matching the display aspect
     * (e.g. 780 at 20:9, 800 at 2400x1080, 640 at 16:9). Rebuild the render
     * target if the screen size/aspect changed. */
    int wantW = AndroidCalcViewW(sw, sh);
    if (wantW != viewW || renderTarget.texture.width != wantW) {
        viewW = wantW;
        if (renderTarget.texture.id != 0) UnloadRenderTexture(renderTarget);
        renderTarget = LoadRenderTexture(viewW, VH);
        SetTextureFilter(renderTarget.texture, TEXTURE_FILTER_POINT);
    }
    uiOffX = (float)(viewW - VW) * 0.5f;
    gameViewScale = fminf((float)sw / (float)viewW, (float)sh / (float)VH);
    if (gameViewScale < 0.01f) gameViewScale = 0.01f;
    gameViewport.width = (float)viewW * gameViewScale;
    gameViewport.height = (float)VH * gameViewScale;
    gameViewport.x = ((float)sw - gameViewport.width) * 0.5f;
    gameViewport.y = ((float)sh - gameViewport.height) * 0.5f;
    AndroidComputeControls(gameViewport);
    AndroidUpdateTouch();
    windowMouseRaw = androidMousePos;
#else
#if defined(PLATFORM_WEB)
    /* Mobile/tablet web mirrors the Android APK: full-viewport adaptive canvas
     * whose width tracks the screen aspect (clamped 640..1000). Desktop web
     * keeps the fixed 640x360 canvas inside its 16:9 stage. */
    bool webTouchLayout = WebTouchGet(10) > 0.5f;
    int wantW = webTouchLayout ? WebCalcViewW(sw, sh) : VW;
    if (wantW != viewW || renderTarget.texture.width != wantW) {
        viewW = wantW;
        if (renderTarget.texture.id != 0) UnloadRenderTexture(renderTarget);
        renderTarget = LoadRenderTexture(viewW, VH);
        SetTextureFilter(renderTarget.texture, TEXTURE_FILTER_POINT);
    }
    uiOffX = webTouchLayout ? (float)(viewW - VW) * 0.5f : 0.0f;
#else
    viewW = VW;
    uiOffX = 0.0f;
#endif
#if defined(PLATFORM_WEB)
    gameViewScale = fminf((float)sw / (float)viewW, (float)sh / (float)VH);
    if (gameViewScale < 0.01f) gameViewScale = 0.01f;
    windowMouseRaw = GetMousePosition();
    if (webTouchLayout) {
        /* Touch stage fills the window with the same aspect as the canvas
         * buffer: uniform-fit centered (landscape fills edge-to-edge; very
         * tall portrait letterboxes the 16:9-style view without squashing). */
        gameViewport.width = (float)viewW * gameViewScale;
        gameViewport.height = (float)VH * gameViewScale;
        gameViewport.x = ((float)sw - gameViewport.width) * 0.5f;
        gameViewport.y = ((float)sh - gameViewport.height) * 0.5f;
        virtualMouse = V2((windowMouseRaw.x - gameViewport.x) / gameViewScale,
                          (windowMouseRaw.y - gameViewport.y) / gameViewScale);
    } else {
        /* Desktop web: draw the virtual canvas across the whole Emscripten
         * buffer and let CSS fit the buffer into the 16:9 stage; mapping the
         * mouse with separate axis scales keeps aiming/clicking exact. */
        gameViewport = (Rectangle){ 0.0f, 0.0f, (float)sw, (float)sh };
        float webScaleX = (float)sw / (float)viewW;
        float webScaleY = (float)sh / (float)VH;
        if (webScaleX < 0.01f) webScaleX = 0.01f;
        if (webScaleY < 0.01f) webScaleY = 0.01f;
        virtualMouse = V2(windowMouseRaw.x / webScaleX, windowMouseRaw.y / webScaleY);
    }
#else
    gameViewScale = fminf((float)sw / (float)viewW, (float)sh / (float)VH);
    if (gameViewScale < 0.01f) gameViewScale = 0.01f;
    gameViewport.width = (float)viewW * gameViewScale;
    gameViewport.height = (float)VH * gameViewScale;
    gameViewport.x = ((float)sw - gameViewport.width) * 0.5f;
    gameViewport.y = ((float)sh - gameViewport.height) * 0.5f;
    windowMouseRaw = GetMousePosition();
    virtualMouse = V2((windowMouseRaw.x - gameViewport.x) / gameViewScale,
                      (windowMouseRaw.y - gameViewport.y) / gameViewScale);
#endif
#endif
#if defined(PLATFORM_ANDROID) || defined(PLATFORM_WEB)
    /* Menus/overlays are drawn in the 640x360 layout space shifted by uiOffX. */
    if (gameState != ST_PLAYING) virtualMouse.x -= uiOffX;
#endif

    UpdateFullscreenHotkeys();
    if (IsKeyPressed(KEY_M)) ToggleMute();
    UpdateAudio();
    switch (gameState) {
        case ST_MENU:
            UpdateMenu(dt);
            UpdateFx(dt);
            break;
        case ST_PLAYING:
            UpdatePlaying(dt);
            UpdateFx(dt);
            UpdateGameCamera(dt, gameState == ST_PLAYING);
            break;
        case ST_UPGRADE:
            stateTime += dt;
            UpdateUpgrade(dt);
            UpdateFx(dt);
            UpdateGameCamera(dt, false);
            break;
        case ST_PAUSED:
            UpdatePaused(dt);
#if defined(PLATFORM_ANDROID)
            UpdateGameCamera(dt, false); /* keep camera clamped if the canvas resized */
#endif
            break;
        case ST_GAMEOVER:
            UpdateGameOver(dt);
            UpdateFx(dt);
            UpdateGameCamera(dt, false);
            break;
        case ST_SETTINGS:
#if !defined(PLATFORM_WEB)
            UpdateSettings(dt);
            UpdateGameCamera(dt, false); /* keep camera clamped if the window/canvas resized */
#endif
            break;
    }

    WebNotifyState(gameState);

    BeginTextureMode(renderTarget);
    ClearBackground(C_DEEP);
    DrawGame();
    EndTextureMode();

    BeginDrawing();
    ClearBackground(BLACK);
    DrawTexturePro(renderTarget.texture, (Rectangle){ 0, 0, (float)viewW, -(float)VH }, gameViewport, V2(0, 0), 0.0f, WHITE);
#if defined(PLATFORM_ANDROID)
    DrawAndroidTouchControls();
#endif
    EndDrawing();
}

int main(void) {
    unsigned int seed = (unsigned int)time(NULL);
    rngState = seed ^ 0x9E3779B9u;
    if (rngState == 0) rngState = 0x1234567u;

    SetConfigFlags(FLAG_WINDOW_RESIZABLE | FLAG_VSYNC_HINT);
#if defined(PLATFORM_ANDROID)
    /* 0x0 asks raylib to use the native display resolution/fullscreen surface
     * instead of letterboxing a fixed 1280x720 16:9 framebuffer. */
    InitWindow(0, 0, "IRONWAVE");
#else
    InitWindow(1280, 720, "IRONWAVE");
#endif
    {
        char iconPath[1280];
        if (ResolveAssetPath("assets/icon.png", iconPath, sizeof(iconPath))) {
            Image icon = LoadImage(iconPath);
            if (icon.data != NULL) {
                ImageFormat(&icon, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
                SetWindowIcon(icon);
                UnloadImage(icon);
            }
        }
    }
    SetExitKey(KEY_NULL);
    SetTargetFPS(60);
    MakeDirectory("screenshots");

    InitAudioDevice();
    InitSavePath();
#if !defined(PLATFORM_WEB)
    InitAimConfigPath();
    LoadAimMode();
#endif
    LoadSave();
    LoadAssets();
    AudioInit();

    /* Developer / QA environment flags (see README). */
    {
        const char *e = getenv("IRONWAVE_BOT");
        bot.enabled = (e && e[0] == '1');
        e = getenv("IRONWAVE_GOD");
        bot.god = (e && e[0] == '1');
        e = getenv("IRONWAVE_AUTOSTART");
        bot.autoStart = (e && e[0] == '1');
        e = getenv("IRONWAVE_MUTE");
        if (e && e[0] == '1') {
            audioState.muted = true;
            SetMasterVolume(0.0f);
            TraceLog(LOG_WARNING, "IRONWAVE: IRONWAVE_MUTE=1 test flag active - master volume forced to 0.0 (silent)");
        }
        e = getenv("IRONWAVE_DEBUG");
        if (e && e[0] == '1') showDebugOverlay = true;
        bot.autoPick = true;
        e = getenv("IRONWAVE_BOT_PICK");
        if (e && e[0] == '0') bot.autoPick = false;
    }
    int startWaveOverride = 1;
    {
        const char *e = getenv("IRONWAVE_WAVE");
        if (e) {
            int v = atoi(e);
            if (v >= 1 && v <= 999) startWaveOverride = v;
        }
    }

    TraceLog(LOG_INFO, "IRONWAVE: flags bot=%d god=%d autostart=%d waveOverride=%d", (int)bot.enabled, (int)bot.god, (int)bot.autoStart, startWaveOverride);
#if defined(PLATFORM_ANDROID)
    viewW = AndroidCalcViewW(GetScreenWidth(), GetScreenHeight());
    uiOffX = (float)(viewW - VW) * 0.5f;
    renderTarget = LoadRenderTexture(viewW, VH);
    TraceLog(LOG_INFO, "IRONWAVE: android fullscreen canvas %dx%d (screen %dx%d)", viewW, VH, GetScreenWidth(), GetScreenHeight());
#else
    renderTarget = LoadRenderTexture(VW, VH);
#endif
    SetTextureFilter(renderTarget.texture, TEXTURE_FILTER_POINT);

    gameState = ST_MENU;
    stateTime = 0.0f;
    ShowCursor();
#if defined(PLATFORM_ANDROID)
    /* Native Android is always a touch device: enable the touch HUD hint and
     * hide the mouse crosshair from the very first frame. */
    webTouchActive = true;
#endif
    SetMusicTrack(MUS_MENU);
    if (bot.enabled || bot.autoStart) {
        StartRunAtWave(bot.enabled ? startWaveOverride : 1);
    }

#if defined(PLATFORM_WEB)
    /* The browser owns the main loop; Emscripten calls GameFrame once per animation frame. */
    emscripten_set_main_loop(GameFrame, 0, 1);
#else
    while (!WindowShouldClose() && !appShouldQuit) {
        GameFrame();
    }

    SaveGameData();
    SetMusicTrack(-1);
    AudioShutdown();
    UnloadAssets();
    UnloadRenderTexture(renderTarget);
    CloseAudioDevice();
    CloseWindow();
#endif
    return 0;
}
