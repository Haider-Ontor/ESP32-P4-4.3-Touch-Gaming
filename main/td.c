/*
 * IRON BASTION - an original tower defense game.
 *
 * 62 levels in 4 regions (Classic, Snow, Jungle, Dune) on 15 maps, bosses and
 * semi-bosses, 7 turret types (incl. a flying Combat Drone) bought with in-level
 * CREDITS, 3 upgrade tiers, a periodic Overcharge, a finish-line tent that sends
 * out allied tanks, 3 difficulty tiers, and persistent GOLD spent in the ARMORY.
 *
 * Renders at 400x240. All art is drawn procedurally.
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "gfx.h"
#include "td_data.h"
#include "esp_random.h"
#define RAISE 7           /* tower pillar height (2.5D) */

/* the on-device self-test runs the simulation silently */
static bool td_mute;
static uint8_t td_opt_flags;      /* copy of sv.opt_flags (sv is declared further down) */
/* Small speaker: almost nothing below ~250 Hz is audible, and many of this game's effects
 * (explosions, cannon, tank) were 30-150 Hz. Lift low notes an octave or two and boost a bit. */
static float td_audible(float f) { while (f > 0 && f < 260) f *= 2; return f; }
static void td_snd(float f0, float f1, int ms, float noise, float vol)
{
    if (td_mute || (td_opt_flags & 1)) return;
    float v = vol * 1.4f;
    (snd_play)(td_audible(f0), td_audible(f1), ms < 40 ? 40 : ms, noise, v > 1 ? 1 : v);
}
#define snd_play td_snd

#define PI 3.14159265f
#define MAX_EN 96
#define MAX_TW 18
#define MAX_PR 96
#define MAX_PT 320
#define MAX_FT 24
#define DT (1.0f / 60.0f)

/* ======================================================================================
 *  Data: turrets
 * ==================================================================================== */
enum { T_GUN, T_SAW, T_FLAME, T_BOMB, T_LASER, T_ROCKET, T_DRONE, T_WALL, T_COUNT };
#define T_ARMORY 7     /* turrets with an armory card (the wall builder needs no unlock) */

typedef struct {
    const char *name;
    int cost;           /* credits to build (dearer = stronger) */
    float range;        /* pixels */
    float rate;         /* shots per second (0 = continuous) */
    float dmg;          /* per shot, or per second if continuous */
    float splash;
    bool air, ground;
    bool pierce;        /* ignores armour */
    int unlock_gold;    /* armory price */
    const char *desc;
} tdef_t;

static const tdef_t TDEF[T_COUNT] = {
    { "MACHINE GUN", 50,  62, 8.0f,   6, 0,  true,  true,  false, 0,   "FAST BULLETS. AIR + GROUND" },
    { "SAW",         80,  40, 0,     60, 0,  false, true,  false, 0,   "SHREDS ALL NEARBY. GROUND" },
    { "FLAMER",      120, 46, 0,     34, 0,  true,  true,  true,  60,  "CONE OF FIRE. BURNS. IGNORES ARMOR" },
    { "BOMB",        160, 78, 0.65f, 80, 26, false, true,  false, 120, "BIG SPLASH. GROUND ONLY" },
    { "LASER",       220, 84, 0,     80, 0,  true,  true,  true,  200, "BEAM HEATS UP. IGNORES ARMOR" },
    { "ROCKET",      320, 112, 0.9f, 95, 18, true,  true,  false, 300, "HOMING PAIR. AIR + GROUND" },
    { "DRONE",       200, DRONE_LEASH, 6.0f, 8, DRONE_SPLASH, true, true, false, 250, "FLIES 20S. FIRE ROUNDS+ROCKET" },
    { "WALL BUILDER", 140, 40, 0,     0, 0,  false, false, false, 0,   "WALL ON THE PATH. LV3: MINI GUNS" },
};

static int upgrade_cost(int type, int lvl) { return lvl == 1 ? TDEF[type].cost * 4 / 5 : TDEF[type].cost * 6 / 5; }
static float lvl_dmg(int lvl) { return lvl == 1 ? 1.0f : lvl == 2 ? 1.6f : 2.5f; }
static float lvl_range(int lvl) { return lvl == 1 ? 1.0f : lvl == 2 ? 1.1f : 1.2f; }

/* ======================================================================================
 *  Data: enemies
 * ==================================================================================== */
enum { E_GOBLIN, E_SKELETON, E_WOLF, E_BAT, E_ORC, E_KNIGHT, E_OGRE, E_DRAGON, E_LORD,
       E_MAGMA, E_YETI, E_TREANT, E_HARPY, E_COUNT };

typedef struct {
    const char *name;
    float hp, speed, armor;
    int reward;
    bool flying, boss;
    int min_level;
    int cost;           /* wave budget cost */
    bool semi;          /* semi-boss (round-ending mini boss) */
} edef_t;

static const edef_t EDEF[E_COUNT] = {
    { "GOBLIN",    32,  32, 0.0f, 4,   false, false, 1, 4, false },
    { "SKELETON",  58,  25, 0.1f, 6,   false, false, 1, 6, false },
    { "WOLF",      60,  48, 0.0f, 8,   false, false, 2, 8, false },
    { "BAT",       42,  40, 0.0f, 7,   true,  false, 3, 8, false },
    { "ORC",       150, 19, 0.3f, 12,  false, false, 4, 14, false },
    { "KNIGHT",    230, 17, 0.6f, 18,  false, false, 6, 22, false },
    { "OGRE KING", 2600, 11, 0.3f, 200, false, true, 4, 0, false },
    { "BONE DRAGON", 5200, 13, 0.2f, 300, true, true, 8, 0, false },
    { "DARK LORD", 10000, 10, 0.5f, 500, false, true, 12, 0, false },
    /* semi-bosses */
    { "MAGMA GOLEM",  3200, 12, 0.35f, 120, false, false, 99, 0, true },  /* resists fire 30% */
    { "FROST YETI",   3000, 14, 0.50f, 120, false, false, 99, 0, true },  /* aura slows turrets */
    { "THORN TREANT", 3600, 11, 0.20f, 130, false, false, 99, 0, true },  /* regenerates until burned */
    { "STORM HARPY",  2400, 30, 0.10f, 120, true,  false, 99, 0, true },  /* fast flyer */
};

static bool is_big(int type) { return EDEF[type].boss || EDEF[type].semi; }

/* ======================================================================================
 *  Save data (persistent)
 * ==================================================================================== */
/* v1 (12 levels): kept byte-for-byte so old saves can be read. Stored under "td_save". */
#define SAVE_MAGIC 0x49524E31u
typedef struct {
    uint32_t magic;
    int32_t gold;
    uint8_t stars[12];
    uint8_t unlocked;
    uint8_t tw_unlocked[6];
    uint8_t perk[3];
} save_v1_t;

/* v2 (62 levels): stored under "td_save2". The v1 record is never overwritten,
 * so it stays as a backup of the pre-update progress. */
#define SAVE2_MAGIC 0x49524E32u
#define SAVE_VERSION 2
typedef struct {
    uint32_t magic;
    uint16_t version;
    uint8_t difficulty;        /* TIERS index */
    uint8_t unlocked;          /* highest playable level index */
    int32_t gold;
    uint8_t stars[16];         /* 2 bits per level, 62 levels */
    uint8_t tw_unlocked[8];
    uint8_t perk[4];           /* damage, start credits, lives, (spare) */
    uint8_t tank_lvl;          /* armory: tank level 0..2 (shown as 1..3) */
    uint8_t trap_lvl;          /* armory: trap level 0..2: bear trap, mine, wide mine */
    uint8_t tw_rank[4];        /* armory: turret ranks, 2 bits per turret type */
    uint8_t opt_flags;         /* options: 1 sound off, 2 start at x2, 4 first wave starts itself */
    uint8_t opt_vals;          /* options: bits 0-1 health bars (hurt/always/off), bits 2-3 wave break (12/6/3 s) */
} save_t;

_Static_assert(sizeof(save_t) == 48, "save_t layout must not change size");
static save_t sv;

static int stars_get(int l) { return (sv.stars[l >> 2] >> ((l & 3) * 2)) & 3; }
static void stars_set(int l, int s)
{
    sv.stars[l >> 2] = (uint8_t)((sv.stars[l >> 2] & ~(3 << ((l & 3) * 2))) | ((s & 3) << ((l & 3) * 2)));
}

static int tw_rank(int t) { return (sv.tw_rank[t >> 2] >> ((t & 3) * 2)) & 3; }
static void tw_rank_set(int t, int r)
{
    sv.tw_rank[t >> 2] = (uint8_t)((sv.tw_rank[t >> 2] & ~(3 << ((t & 3) * 2))) | ((r & 3) << ((t & 3) * 2)));
}
#define TW_RANK_MAX 3
static float rank_mult(int t) { return 1.0f + 0.15f * tw_rank(t); }        /* +15% damage per rank */
static int rank_cost(int t, int r) { (void)t; return 150 * (r + 1); }
#define TANK_LVL_MAX 2
static const int TANK_LVL_COST[2] = { 250, 450 };
static const int TRAP_LVL_COST[2] = { 300, 500 };
static float tank_lvl_hp(void) { return sv.tank_lvl == 0 ? 1.0f : sv.tank_lvl == 1 ? 1.35f : 1.8f; }
static float tank_lvl_gun(void) { return sv.tank_lvl == 0 ? 1.0f : sv.tank_lvl == 1 ? 1.4f : 2.0f; }

static void save_store(void) { td_opt_flags = sv.opt_flags; plat_save("td_save2", &sv, sizeof(sv)); }
#define OPT_HPBAR (sv.opt_vals & 3)
static const int WAVE_BREAK_S[3] = { 12, 6, 3 };

static void save_fresh(void)
{
    memset(&sv, 0, sizeof(sv));
    sv.magic = SAVE2_MAGIC;
    sv.version = SAVE_VERSION;
    sv.tw_unlocked[T_GUN] = sv.tw_unlocked[T_SAW] = 1;
}

/* v1 -> v2: gold, stars, unlocked levels, turrets and perks carry over (sv must be fresh) */
static void migrate_v1(const save_v1_t *old)
{
    sv.gold = old->gold;
    for (int l = 0; l < 12; l++) stars_set(l, old->stars[l] > 3 ? 3 : old->stars[l]);
    sv.unlocked = old->unlocked > 11 ? 11 : old->unlocked;
    if (old->stars[11] > 0) sv.unlocked = 12;          /* beat the Dark Lord: Snow opens */
    for (int t = 0; t < 6; t++) sv.tw_unlocked[t] = old->tw_unlocked[t] ? 1 : 0;
    sv.tw_unlocked[T_GUN] = sv.tw_unlocked[T_SAW] = 1;
    for (int p = 0; p < 3; p++) sv.perk[p] = old->perk[p] > 5 ? 5 : old->perk[p];
}

/* returns 2 = v2 loaded, 1 = migrated from v1, 0 = fresh */
static int save_load(void)
{
    if (plat_load("td_save2", &sv, sizeof(sv)) && sv.magic == SAVE2_MAGIC && sv.version == SAVE_VERSION) {
        if (sv.unlocked >= NLEVELS) sv.unlocked = NLEVELS - 1;
        if (sv.difficulty > 2) sv.difficulty = 0;
        if (sv.tank_lvl > TANK_LVL_MAX) sv.tank_lvl = TANK_LVL_MAX;
        if (sv.trap_lvl > 2) sv.trap_lvl = 2;
        if ((sv.opt_vals & 3) > 2) sv.opt_vals &= ~3;
        if (((sv.opt_vals >> 2) & 3) > 2) sv.opt_vals &= ~12;
        td_opt_flags = sv.opt_flags;
        return 2;
    }
    save_v1_t old;
    save_fresh();
    if (plat_load("td_save", &old, sizeof(old)) && old.magic == SAVE_MAGIC) {
        migrate_v1(&old);
        save_store();
        return 1;
    }
    return 0;
}

static const char *PERK_NAME[3] = { "SHARPER AMMO", "WAR CHEST", "THICK WALLS" };
static const char *PERK_DESC[3] = { "+10% TURRET DAMAGE", "+30 STARTING CREDITS", "+3 LIVES" };
static const int PERK_MAX[3] = { 5, 4, 4 };
static int perk_cost(int p, int rank) { return (p == 0 ? 120 : 90) * (rank + 1); }

/* ======================================================================================
 *  Runtime state
 * ==================================================================================== */
typedef struct {
    bool alive;
    uint8_t type;
    float hp, maxhp;
    float s;            /* distance along path */
    float off;          /* lateral offset */
    float x, y;
    float speed;
    float burn_t, burn_dps;
    float flash;
    float anim;
    float summon_t;     /* dark lord summons, yeti aura pulse */
    float fire_t;       /* time since last fire damage (treant regen block) */
    float tank_cd;      /* tank contact cooldown */
    float hold;         /* caught in a bear trap */
    int dir;
} enemy_t;

enum { D_PAD, D_LAUNCH, D_PATROL, D_RETURN, D_REFUEL };

typedef struct {
    bool used;
    uint8_t type, lvl;
    int spot;
    float x, y;
    float angle;
    float cool;
    int target;
    float heat;         /* laser ramp */
    float fire_vis;     /* muzzle flash / beam visible timer */
    float spin;
    int invested;
    float build_anim;
    float slow_t;       /* frost yeti aura: fires at half rate */
    /* combat drone */
    uint8_t dstate;
    float dx, dy, alt;  /* drone position and altitude */
    float dtimer;       /* state timer (launch / refuel) */
    float fuel;         /* flight seconds left */
    float rcool;        /* rocket cooldown */
    float orbit;
    /* wall builder */
    float wall_s, wall_hp, wall_t;   /* wall position on the path, its HP, time until rebuilt */
    float wall_gcd[2], wall_tr[2], wall_tx[2], wall_ty[2], wall_ga[2];   /* lv3 mini turrets: cooldown, tracer, target, aim */
    bool wall_on;
} tower_t;

enum { P_BOMB, P_ROCKET, P_SHELL };
typedef struct {
    bool alive;
    uint8_t type;
    float x, y, vx, vy;
    float sx, sy, tx, ty, t, dur;   /* bomb arc */
    int target;
    float dmg, splash;
    float life;
    bool pierce;        /* drone rocket: armor piercing, full damage on the target */
    float burn;         /* mech rocket: sets the target burning for this many seconds */
} proj_t;

typedef struct {
    bool alive;
    float s, x, y, ang;
    float hp, maxhp;
    float flash;
    float gun_cd;       /* cannon reload */
    float turret;       /* cannon direction */
    bool traps;         /* carries the trap launcher */
    float next_drop;    /* path position of the next trap */
    bool mech;          /* walking mech instead of a tank */
    int mag;            /* mech: rounds left in the machine-gun magazines */
    float reload, rk_cd, mg_cd, tracer, tx, ty, walk;   /* mech: reload, rocket reload, next round, tracer flash and target, gait */
} tank_t;

typedef struct {
    bool alive;
    uint8_t kind;       /* 0 bear trap, 1 mine, 2 wide mine */
    float x, y, s;
    float arm;          /* seconds until armed */
    float snap;         /* bear trap: closed animation */
} trap_t;

typedef struct {
    float x, y, vx, vy, life, max;
    uint16_t c;
    uint8_t size;
    bool grav;
} part_t;

typedef struct { float x, y, life; char txt[16]; uint16_t c; } ftext_t;

static enemy_t en[MAX_EN];
static tower_t tw[MAX_TW];
static proj_t pr[MAX_PR];
static part_t pt[MAX_PT];
static int npt;
static ftext_t ft[MAX_FT];

static int level;               /* 0-based */
static map_t cur_map;           /* copy of the level's map (possibly mirrored) */
static const map_t *map = &cur_map;
static char level_name[32];
static float hp_mult;           /* level_hp_mult(level) * tier hp */
static float oc_timer;          /* overcharge cycle clock (game time, stops when paused) */
static bool oc_active;
static tank_t tanks[TANK_MAX];
typedef struct {
    bool alive;
    float s, off, x, y, hp, maxhp;
    float cd, reload, vis, anim, ang;
    int ammo, target;
} soldier_t;
static soldier_t soldiers[SOLDIER_MAX];
static void spawn_soldiers(float s0);
static trap_t traps[TRAP_MAX];
static bool tent_menu;           /* tent tapped: choose tank / tank + traps */
static float tank_cool;
static bool free_tank;          /* the level's free tank is still available */
static int tent_x, tent_y;
static float tank_scale(void) { return 1.0f + 0.5f * (level_hp_mult(level) - 1.0f); }
static float seg_len[10], path_len;
static pt_t spots[MAX_TW];
static int nspots;
static int spot_tower[MAX_TW];
static uint16_t *bg;            /* pre-rendered map */

static int credits, lives, max_lives;
static int wave, nwaves;
static float wave_timer;        /* countdown to next wave */
static bool wave_active;
static struct { uint8_t type; float delay; } spawnq[64];
static int nspawn, spawn_i;
static float spawn_t;
static int speed_mult = 1;
static bool paused;
static float banner_t;
static char banner[48];
static float shake_t;
static uint32_t rng = 0x2545F491;
static float game_time;

static uint32_t rnd(void) { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return rng; }
static float rndf(void) { return (rnd() & 0xFFFFFF) / 16777216.0f; }
static float rndr(float a, float b) { return a + (b - a) * rndf(); }

/* ======================================================================================
 *  Path helpers
 * ==================================================================================== */
static void path_init(void)
{
    path_len = 0;
    for (int i = 0; i < map->n - 1; i++) {
        float dx = map->p[i + 1].x - map->p[i].x, dy = map->p[i + 1].y - map->p[i].y;
        seg_len[i] = sqrtf(dx * dx + dy * dy);
        path_len += seg_len[i];
    }
}

static void path_at(float s, float *x, float *y, float *nx, float *ny)
{
    for (int i = 0; i < map->n - 1; i++) {
        if (s <= seg_len[i] || i == map->n - 2) {
            float t = seg_len[i] > 0 ? s / seg_len[i] : 0;
            float dx = map->p[i + 1].x - map->p[i].x, dy = map->p[i + 1].y - map->p[i].y;
            *x = map->p[i].x + dx * t;
            *y = map->p[i].y + dy * t;
            if (nx) { *nx = -dy / seg_len[i]; *ny = dx / seg_len[i]; }
            return;
        }
        s -= seg_len[i];
    }
}

static float path_dist(float x, float y)
{
    float best = 1e9f;
    for (int i = 0; i < map->n - 1; i++) {
        float ax = map->p[i].x, ay = map->p[i].y, bx = map->p[i + 1].x, by = map->p[i + 1].y;
        float dx = bx - ax, dy = by - ay;
        float t = ((x - ax) * dx + (y - ay) * dy) / (dx * dx + dy * dy);
        if (t < 0) t = 0;
        if (t > 1) t = 1;
        float px = ax + dx * t - x, py = ay + dy * t - y;
        float d = px * px + py * py;
        if (d < best) best = d;
    }
    return sqrtf(best);
}

/* ======================================================================================
 *  Effects
 * ==================================================================================== */
static void particle(float x, float y, float vx, float vy, float life, uint16_t c, int size, bool grav)
{
    part_t *p;
    if (npt < MAX_PT) p = &pt[npt++];
    else p = &pt[rnd() % MAX_PT];
    p->x = x; p->y = y; p->vx = vx; p->vy = vy;
    p->life = p->max = life;
    p->c = c;
    p->size = (uint8_t)size;
    p->grav = grav;
}

static void explosion(float x, float y, float r)
{
    int n = (int)(r * 1.2f);
    for (int i = 0; i < n; i++) {
        float a = rndf() * 2 * PI, sp = rndr(10, r * 3);
        uint16_t c = i % 3 == 0 ? RGB(255, 230, 90) : i % 3 == 1 ? RGB(255, 120, 20) : RGB(90, 80, 80);
        particle(x, y, cosf(a) * sp, sinf(a) * sp - 10, rndr(0.25f, 0.6f), c, 1 + (rnd() & 1) + (r > 20), false);
    }
    shake_t = fmaxf(shake_t, r > 20 ? 0.25f : 0.1f);
}

static void float_text(float x, float y, const char *s, uint16_t c)
{
    for (int i = 0; i < MAX_FT; i++) {
        if (ft[i].life > 0) continue;
        ft[i].x = x; ft[i].y = y; ft[i].life = 1.0f; ft[i].c = c;
        snprintf(ft[i].txt, sizeof(ft[i].txt), "%s", s);
        return;
    }
}

static void show_banner(const char *s)
{
    snprintf(banner, sizeof(banner), "%s", s);
    banner_t = 2.5f;
}

/* ======================================================================================
 *  Background pre-render
 * ==================================================================================== */
typedef struct { uint16_t g1, g2, g3, sand, sand_dark, leaf_dark, leaf, leaf_lite, trunk; } theme_t;
static const theme_t THEMES[BIOME_COUNT] = {
    { RGB(96,170,64), RGB(84,156,56), RGB(110,186,74), RGB(222,196,132), RGB(176,146,92), RGB(24,92,40), RGB(44,128,48), RGB(92,172,70), RGB(100,70,40) },
    { RGB(150,160,70), RGB(136,146,62), RGB(166,172,82), RGB(214,186,128), RGB(168,136,88), RGB(140,60,20), RGB(200,100,30), RGB(240,160,50), RGB(90,60,35) },
    { RGB(214,226,236), RGB(196,210,224), RGB(232,240,248), RGB(176,170,170), RGB(130,124,128), RGB(30,80,70), RGB(50,110,90), RGB(220,235,240), RGB(80,60,45) },
    /* jungle: deep greens, mud trail */
    { RGB(52,118,50), RGB(42,102,44), RGB(66,136,58), RGB(138,102,64), RGB(100,72,44), RGB(14,62,30), RGB(30,104,42), RGB(86,168,64), RGB(78,54,34) },
    /* dune: sand, packed-earth trail, cactus greens */
    { RGB(230,196,128), RGB(214,178,110), RGB(242,212,148), RGB(186,146,94), RGB(152,116,74), RGB(40,112,62), RGB(72,152,74), RGB(130,196,100), RGB(132,92,52) },
};

static void draw_cactus(int x, int y, int r, const theme_t *t)
{
    int h = r * 2;
    ellipse_blend(x + 3, y + 1, r / 2 + 3, 2, BLACK);
    rect(x - 2, y - h, 5, h, t->leaf_dark);
    rect(x - 1, y - h, 2, h, t->leaf);
    rect(x - 6, y - h * 2 / 3, 4, 3, t->leaf_dark);
    rect(x - 6, y - h * 2 / 3 - 5, 3, 6, t->leaf);
    rect(x + 3, y - h / 2, 4, 3, t->leaf_dark);
    rect(x + 5, y - h / 2 - 6, 3, 7, t->leaf);
    pset(x, y - h - 1, RGB(255, 120, 160));
}

static void draw_palm(int x, int y, int r, const theme_t *t)
{
    ellipse_blend(x + 4, y + 1, r, 3, BLACK);
    thick_line(x, y, x + 3, y - r * 2, 3, t->trunk);
    int tx = x + 3, ty = y - r * 2;
    for (int k = 0; k < 5; k++) {
        float a = -PI / 2 + (k - 2) * 0.7f;
        thick_line(tx, ty, tx + cosf(a) * (r + 4), ty + sinf(a) * (r * 0.5f) + 4, 2, k & 1 ? t->leaf : t->leaf_dark);
    }
    disc(tx, ty, 2, RGB(110, 80, 40));
}

static void draw_ruin(int x, int y)
{
    ellipse_blend(x + 2, y + 2, 10, 3, BLACK);
    rect(x - 8, y - 10, 6, 10, RGB(120, 124, 110));
    rect(x - 1, y - 6, 9, 6, RGB(108, 112, 98));
    rect(x - 8, y - 10, 6, 2, RGB(150, 156, 138));
    pset(x - 6, y - 6, RGB(60, 120, 50));
    pset(x + 2, y - 4, RGB(60, 120, 50));
}

static void draw_tent(int x, int y)
{
    ellipse_blend(x + 2, y + 2, 15, 4, BLACK);
    tri(x - 13, y + 1, x + 13, y + 1, x, y - 16, RGB(96, 110, 60));
    tri(x - 9, y + 1, x + 9, y + 1, x, y - 13, RGB(120, 136, 76));
    tri(x - 3, y + 1, x + 3, y + 1, x, y - 8, RGB(40, 44, 30));
    rect(x, y - 24, 1, 9, RGB(90, 70, 50));
    rect(x + 1, y - 24, 6, 4, RGB(220, 40, 40));
}

static uint32_t hash2(int x, int y) { uint32_t h = (uint32_t)x * 374761393u + (uint32_t)y * 668265263u; h = (h ^ (h >> 13)) * 1274126177u; return h ^ (h >> 16); }

static void draw_tree(int x, int y, int r, const theme_t *t)
{
    ellipse_blend(x + 3, y + r - 2, r + 2, r / 2 + 1, BLACK);
    rect(x - 2, y, 4, r - 1, t->trunk);
    disc(x, y - r / 3, r + 1, shade565(t->leaf_dark, 0.7f));
    disc(x, y - r / 3, r, t->leaf_dark);
    disc(x - r / 3, y - r / 2, r * 2 / 3, t->leaf);
    disc(x + r / 4, y - r / 3 - 1, r / 2, t->leaf);
    disc(x - r / 3 - 1, y - r / 2 - 2, r / 3, t->leaf_lite);
}

static void build_spot_gfx(int x, int y)
{
    ellipse_blend(x + 4, y + 4, 14, 6, BLACK);
    ellipse(x, y + 3, 12, 7, RGB(96, 80, 56));          /* slab edge */
    ellipse(x, y + 1, 12, 7, RGB(120, 100, 70));
    ellipse(x, y, 11, 6, RGB(160, 135, 95));
    for (int i = 0; i < 8; i++) {
        float a = i * PI / 4;
        ellipse((int)(x + cosf(a) * 10), (int)(y + sinf(a) * 5.5f), 3, 2, RGB(140, 140, 150));
    }
}

static void prerender_map(void)
{
    const theme_t *t = &THEMES[map->theme];
    uint16_t *save = g_scr;
    g_scr = bg;
    /* ground at full buffer resolution; the path is a sunken trench lit from the top-left */
    const int S = g_gs, NW = g_gw, NH = g_gh;
    const float inv = 1.0f / S;
    for (int ny = 0; ny < NH; ny++) {
        for (int nx = 0; nx < NW; nx++) {
            float x = (nx + 0.5f) * inv, y = (ny + 0.5f) * inv;
            int lx = nx / S, ly = ny / S;
            float d = path_dist(x, y);
            uint32_t h = hash2(nx, ny);
            uint16_t c;
            if (d < 14) {
                float dl = path_dist(x - 3.0f, y - 3.0f);          /* towards the light */
                if (d < 11) {
                    c = (h & 15) == 0 ? t->sand_dark : ((h >> 4) & 7) == 0 ? shade565(t->sand, 1.06f) : t->sand;
                    if (dl > 11) c = shade565(c, 0.70f);              /* shadow of the near wall */
                    else if (d > 9.5f) c = shade565(c, 0.9f);
                } else {
                    /* trench wall: the far side faces the light */
                    c = dl < d ? shade565(t->sand, 1.15f) : shade565(t->sand_dark, 0.75f);
                    if ((h & 7) == 0) c = shade565(c, 0.92f);
                }
            } else if (map->theme == BIOME_DUNE) {
                /* wind ripples */
                int band = ((lx * 3 + ly * 7 + (int)(hash2(lx / 24, ly / 24) & 63)) / 16) % 6;
                c = band == 0 ? t->g2 : band == 3 ? t->g3 : t->g1;
                if ((h & 63) == 0) c = t->g2;
            } else {
                int blob = (int)(hash2(lx / 6, ly / 6) & 7);
                c = blob == 0 ? t->g2 : blob == 1 ? t->g3 : t->g1;
                if ((h & 31) == 0) c = t->g2;
                if ((h & 63) == 1) c = t->g3;
            }
            if (d >= 14 && d < 16) c = shade565(c, path_dist(x - 3.0f, y - 3.0f) < d ? 0.82f : 1.08f);   /* grass lip */
            bg[ny * NW + nx] = c;
        }
    }
    /* frozen lakes (snow) / an oasis (dune) */
    int lake_x = -100, lake_y = -100;
    if (map->theme == BIOME_SNOW || map->theme == BIOME_DUNE) {
        for (int tries = 0; tries < 200; tries++) {
            int x = 30 + rnd() % (SCR_W - 60), y = 40 + rnd() % (SCR_H - 70);
            if (path_dist(x, y) < 34) continue;
            bool ok = true;
            for (int i = 0; i < nspots && ok; i++) if (abs(spots[i].x - x) < 34 && abs(spots[i].y - y) < 26) ok = false;
            if (abs(tent_x - x) < 34 && abs(tent_y - y) < 26) ok = false;
            if (!ok) continue;
            lake_x = x; lake_y = y;
            break;
        }
        if (lake_x > 0) {
            bool ice = map->theme == BIOME_SNOW;
            ellipse(lake_x, lake_y, 20, 10, ice ? RGB(150, 190, 220) : RGB(200, 170, 110));
            ellipse(lake_x, lake_y, 18, 8, ice ? RGB(180, 220, 245) : RGB(60, 140, 200));
            line(lake_x - 10, lake_y - 3, lake_x - 2, lake_y - 3, WHITE);
            line(lake_x + 3, lake_y + 2, lake_x + 9, lake_y + 2, ice ? WHITE : RGB(140, 200, 240));
        }
    }
    /* grass tufts and flowers */
    for (int i = 0; i < 260; i++) {
        int x = rnd() % SCR_W, y = rnd() % SCR_H;
        if (path_dist(x, y) < 16) continue;
        if (map->theme == BIOME_DUNE) { if (i % 3 == 0) pset(x, y, t->sand_dark); continue; }
        if (i % 9 == 0) { pset(x, y, map->theme == BIOME_SNOW ? RGB(120, 140, 160) : map->theme == BIOME_JUNGLE ? RGB(240, 80, 120) : RGB(250, 240, 120)); pset(x + 1, y, RGB(255, 255, 255)); }
        else { pset(x, y, t->g2); pset(x + 1, y - 1, t->g2); pset(x + 2, y, t->g2); }
    }
    /* build spots */
    for (int i = 0; i < nspots; i++) build_spot_gfx(spots[i].x, spots[i].y);
    /* trees, sorted by y */
    int tx[90], ty[90], tr[90], nt = 0;
    int max_trees = map->theme == BIOME_JUNGLE ? 90 : map->theme == BIOME_DUNE ? 24 : 90;
    for (int tries = 0; tries < (map->theme == BIOME_JUNGLE ? 1600 : 900) && nt < max_trees; tries++) {
        int x = rnd() % (SCR_W + 20) - 10, y = rnd() % (SCR_H + 20) - 4;
        int r = 6 + rnd() % 6;
        if (path_dist(x, y) < r + 14 || path_dist(x, y + r) < r + 12) continue;
        bool ok = true;
        for (int i = 0; i < nspots && ok; i++) if (abs(spots[i].x - x) < 20 + r && abs(spots[i].y - y) < 18 + r) ok = false;
        for (int i = 0; i < nt && ok; i++) if (abs(tx[i] - x) < (r + tr[i]) * 0.8f && abs(ty[i] - y) < (r + tr[i]) * 0.7f) ok = false;
        if (abs(lake_x - x) < 26 + r && abs(lake_y - y) < 16 + r) ok = false;
        if (abs(tent_x - x) < 20 + r && abs(tent_y - y) < 20 + r) ok = false;
        if (!ok) continue;
        tx[nt] = x; ty[nt] = y; tr[nt] = r; nt++;
    }
    for (int i = 1; i < nt; i++) {   /* insertion sort by y */
        int a = tx[i], b = ty[i], c = tr[i], j = i - 1;
        while (j >= 0 && ty[j] > b) { tx[j + 1] = tx[j]; ty[j + 1] = ty[j]; tr[j + 1] = tr[j]; j--; }
        tx[j + 1] = a; ty[j + 1] = b; tr[j + 1] = c;
    }
    for (int i = 0; i < nt; i++) {
        if (map->theme == BIOME_DUNE) {
            if (i % 3 == 0) { ellipse(tx[i], ty[i], 7, 4, RGB(176, 120, 76)); ellipse(tx[i] - 1, ty[i] - 1, 5, 2, RGB(210, 156, 100)); }
            else if (lake_x > 0 && abs(tx[i] - lake_x) < 70 && abs(ty[i] - lake_y) < 50) draw_palm(tx[i], ty[i], tr[i], t);
            else draw_cactus(tx[i], ty[i], tr[i], t);
        } else if (map->theme == BIOME_JUNGLE && i % 7 == 3) {
            draw_ruin(tx[i], ty[i]);
        } else if (i % 5 == 4) {   /* bush / rock variety */
            if (map->theme == BIOME_SNOW) { ellipse(tx[i], ty[i], 6, 4, RGB(150, 150, 160)); ellipse(tx[i] - 1, ty[i] - 1, 4, 2, RGB(190, 190, 200)); }
            else { disc(tx[i], ty[i], 5, t->leaf_dark); disc(tx[i] - 1, ty[i] - 1, 3, t->leaf); }
        } else {
            draw_tree(tx[i], ty[i], map->theme == BIOME_JUNGLE ? tr[i] + 2 : tr[i], t);
        }
    }
    if (map->theme == BIOME_DUNE && lake_x > 0) { draw_palm(lake_x - 24, lake_y + 4, 8, t); draw_palm(lake_x + 22, lake_y - 2, 9, t); }
    /* entrance portal and exit gate */
    float sx = 0, sy = 0, ex = 0, ey = 0;
    path_at(14, &sx, &sy, NULL, NULL);
    for (float s = 0; s < path_len; s += 2) { path_at(s, &sx, &sy, NULL, NULL); if (sx >= 8 && sx < SCR_W - 8 && sy >= 20 && sy < SCR_H - 8) break; }
    for (float s = path_len; s > 0; s -= 2) { path_at(s, &ex, &ey, NULL, NULL); if (ex >= 10 && ex < SCR_W - 10 && ey >= 22 && ey < SCR_H - 10) break; }
    ring((int)sx, (int)sy, 9, RGB(180, 60, 200));
    ring((int)sx, (int)sy, 7, RGB(120, 30, 160));
    /* shield at the exit */
    int gx = (int)ex, gy = (int)ey;
    tri(gx - 8, gy - 8, gx + 8, gy - 8, gx, gy + 10, RGB(60, 60, 80));
    tri(gx - 6, gy - 7, gx + 6, gy - 7, gx, gy + 7, RGB(70, 110, 220));
    disc(gx, gy - 3, 2, RGB(255, 220, 60));
    draw_tent(tent_x, tent_y);
    g_scr = save;
}

/* last point of the path that is fully on screen (the exit gate) */
static float exit_s(void)
{
    float ex, ey, s;
    for (s = path_len; s > 0; s -= 2) { path_at(s, &ex, &ey, NULL, NULL); if (ex >= 10 && ex < SCR_W - 10 && ey >= 22 && ey < SCR_H - 10) break; }
    return s;
}

/* command tent: beside the path just before the gate, on the side with more room */
static void place_tent(void)
{
    float best = -1;
    tent_x = SCR_W / 2; tent_y = SCR_H / 2;
    float es = exit_s();
    for (float back = 22; back <= 70; back += 8) {
        float x, y, nx, ny;
        path_at(fmaxf(0, es - back), &x, &y, &nx, &ny);
        for (int side = -1; side <= 1; side += 2) {
            float cx = x + nx * side * 24, cy = y + ny * side * 24;
            if (cx < 18 || cx > SCR_W - 18 || cy < 44 || cy > SCR_H - 12) continue;
            if (cx < 104 && cy > SCR_H - 36) continue;        /* wave button */
            if (cx > SCR_W - 60 && cy < 34) continue;         /* pause / speed */
            float d = path_dist(cx, cy);
            if (d < 18) continue;
            float score = d - back * 0.3f;
            if (score > best) { best = score; tent_x = (int)cx; tent_y = (int)cy; }
        }
    }
}

static void find_spots(void)
{
    nspots = 0;
    for (float s = 18; s < path_len && nspots < MAX_TW; s += 5) {
        float x, y, nx, ny;
        path_at(s, &x, &y, &nx, &ny);
        for (int side = -1; side <= 1; side += 2) {
            float cx = x + nx * side * 28, cy = y + ny * side * 28;
            if (cx < 16 || cx > SCR_W - 16 || cy < 30 || cy > SCR_H - 14) continue;
            if (path_dist(cx, cy) < 24) continue;
            bool ok = true;
            for (int i = 0; i < nspots; i++) {
                float dx = spots[i].x - cx, dy = spots[i].y - cy;
                if (dx * dx + dy * dy < 44 * 44) { ok = false; break; }
            }
            /* keep the bottom-left corner free for buttons, and the tent clear */
            if (cx < 80 && cy > SCR_H - 34) ok = false;
            if (fabsf(cx - tent_x) < 30 && fabsf(cy - tent_y) < 30) ok = false;
            if (!ok || nspots >= MAX_TW) continue;
            spots[nspots].x = (int16_t)cx;
            spots[nspots].y = (int16_t)cy;
            nspots++;
        }
    }
}

/* ======================================================================================
 *  Level setup & waves
 * ==================================================================================== */
/* main boss of a boss level, and the semi-boss that joins it (or -1) */
static int level_boss(int l)
{
    if (l < 12) return l == 3 ? E_OGRE : l == 7 ? E_DRAGON : E_LORD;
    int r = level_region(l);
    return r == 1 ? E_OGRE : r == 2 ? E_DRAGON : E_LORD;
}

static int level_semi(int l)
{
    if (l < 12) return -1;
    int r = level_region(l);
    int themed = r == 1 ? E_YETI : r == 2 ? E_TREANT : E_MAGMA;
    if (level_kind(l) == LK_BOSS) return themed;
    int k = (l - REGIONS[r].first) / 4;      /* semi levels alternate themed / harpy */
    return (k & 1) ? E_HARPY : themed;
}

static void queue(int type, float delay)
{
    if (nspawn >= (int)(sizeof(spawnq) / sizeof(spawnq[0]))) return;
    spawnq[nspawn].type = (uint8_t)type;
    spawnq[nspawn++].delay = delay;
}

static void build_wave(int w)
{
    nspawn = 0;
    spawn_i = 0;
    spawn_t = 1.0f;
    bool last = (w == nwaves - 1);
    int kind = level_kind(level);
    int L = level + 1;
    if (last && kind != LK_NORMAL) {
        int escort = level >= 7 ? E_KNIGHT : E_ORC;
        for (int i = 0; i < 6; i++) queue(E_SKELETON, 0.7f);
        if (kind == LK_BOSS) queue(level_boss(level), 2.5f);
        int semi = level_semi(level);
        if (semi >= 0) queue(semi, 2.5f);
        if (level == NLEVELS - 1) queue(E_HARPY, 2.0f);      /* grand finale */
        for (int i = 0; i < 8; i++) queue(escort, 1.2f);
        if (semi == E_HARPY || level == NLEVELS - 1) for (int i = 0; i < 6; i++) queue(E_BAT, 0.5f);
        return;
    }
    int budget = 26 + w * 16 + level * 14 + (w * level * 2);
    /* each wave has a "theme" enemy plus fillers */
    int avail[E_COUNT], na = 0;
    for (int t = 0; t < E_OGRE; t++) if (EDEF[t].min_level <= level + 1) avail[na++] = t;
    int theme = avail[(w * 7 + level * 3) % na];
    /* later levels: more armored enemies and tighter spawns */
    int armored_pct = (L / 5) * 3;
    if (armored_pct > 36) armored_pct = 36;
    float tight = 1.0f - 0.015f * (L / 5);
    if (tight < 0.8f) tight = 0.8f;
    while (budget > 0 && nspawn < 60) {
        int t = (rnd() % 3 == 0) ? avail[rnd() % na] : theme;
        if (level >= 5 && (int)(rnd() % 100) < armored_pct) t = (rnd() & 1) ? E_KNIGHT : E_ORC;
        float delay = t == E_WOLF || t == E_GOBLIN ? 0.45f : t == E_KNIGHT || t == E_ORC ? 1.1f : 0.7f;
        queue(t, delay * tight);
        budget -= EDEF[t].cost;
    }
}

static float wave_scale(int type)
{
    return 1.0f + (is_big(type) ? WAVE_HP_STEP_BIG : WAVE_HP_STEP) * (wave > 0 ? wave - 1 : 0);
}

static void spawn_enemy(int type, float s)
{
    for (int i = 0; i < MAX_EN; i++) {
        if (en[i].alive) continue;
        enemy_t *e = &en[i];
        memset(e, 0, sizeof(*e));
        e->alive = true;
        e->type = (uint8_t)type;
        float scale = hp_mult * wave_scale(type);
        e->maxhp = e->hp = EDEF[type].hp * scale;
        e->s = s;
        e->off = is_big(type) ? 0 : rndr(-6, 6);
        e->speed = EDEF[type].speed * rndr(0.92f, 1.08f) * TIERS[sv.difficulty].speed
                 * (1.0f + WAVE_SPEED_STEP * (wave > 0 ? wave - 1 : 0));
        e->anim = rndf() * 10;
        e->summon_t = type == E_YETI ? 5 : 6;
        e->fire_t = 99;
        e->dir = 1;
        if (is_big(type)) {
            char b[32];
            snprintf(b, sizeof(b), EDEF[type].boss ? "BOSS INCOMING!" : "%s!", EDEF[type].name);
            show_banner(b);
            snd_play(120, 60, 900, 0.2f, 0.8f);
            snd_play(180, 90, 900, 0, 0.5f);
        }
        return;
    }
}

static void start_level(int l)
{
    level = l;
    int mirror;
    int m = level_map(l, &mirror);
    cur_map = MAPS[m];
    if (mirror) for (int i = 0; i < cur_map.n; i++) cur_map.p[i].x = (int16_t)(SCR_W - cur_map.p[i].x);
    if (l < 12) snprintf(level_name, sizeof(level_name), "%s", CLASSIC_NAMES[l]);
    else {
        const region_t *r = &REGIONS[level_region(l)];
        snprintf(level_name, sizeof(level_name), "%s %s", MAPS[m].name, ROMAN[((l - r->first) / r->nmaps) & 7]);
    }
    hp_mult = level_hp_mult(l) * TIERS[sv.difficulty].hp;
    path_init();
    rng = 0xA5A5 + l * 7919;
    place_tent();
    find_spots();
    prerender_map();
    memset(en, 0, sizeof(en));
    memset(tw, 0, sizeof(tw));
    memset(pr, 0, sizeof(pr));
    memset(ft, 0, sizeof(ft));
    memset(tanks, 0, sizeof(tanks));
    memset(traps, 0, sizeof(traps));
    memset(soldiers, 0, sizeof(soldiers));
    tent_menu = false;
    npt = 0;
    for (int i = 0; i < MAX_TW; i++) spot_tower[i] = -1;
    credits = 120 + 30 * sv.perk[1] + (l < 30 ? l : 30) * 25;
    max_lives = lives = 20 + 3 * sv.perk[2];
    nwaves = WAVES_MIN + (int)(esp_random() % (WAVES_MAX - WAVES_MIN + 1));   /* 6..12, new roll each try */
    wave = 0;
    wave_active = false;
    wave_timer = (sv.opt_flags & 4) ? 5 : -1;        /* wait for the player to press START, or count down */
    speed_mult = (sv.opt_flags & 2) ? 2 : 1;
    paused = false;
    banner_t = 0;
    game_time = 0;
    oc_timer = 0;
    oc_active = false;
    tank_cool = 0;
    free_tank = true;                   /* one free tank per level */
    char b[48];
    snprintf(b, sizeof(b), "%d. %s", l + 1, level_name);
    show_banner(b);
}

static void begin_next_wave(bool early)
{
    if (wave >= nwaves) return;
    if (early && wave_timer > 0) {
        int bonus = (int)(wave_timer * 3);
        credits += bonus;
        char b[16];
        sprintf(b, "+%d", bonus);
        float_text(60, 200, b, RGB(255, 220, 60));
    }
    build_wave(wave);
    wave++;
    wave_active = true;
    wave_timer = 0;
    char b[32];
    int kind = level_kind(level);
    if (wave == nwaves) sprintf(b, kind == LK_BOSS ? "FINAL WAVE - BOSS" : kind == LK_SEMI ? "FINAL WAVE - MINI BOSS" : "FINAL WAVE");
    else sprintf(b, "WAVE %d", wave);
    show_banner(b);
    snd_play(300, 600, 200, 0, 0.5f);
    snd_play(450, 900, 260, 0, 0.3f);
}

/* ======================================================================================
 *  Simulation
 * ==================================================================================== */
/* turret damage multiplier: Sharper Ammo perk x Overcharge */
static float dmg_mult(void) { return (1.0f + 0.1f * sv.perk[0]) * (oc_active ? OC_MULT : 1.0f); }

/* overcharge clock: OC_INTERVAL of normal fire, then OC_DURATION at +20% */
static void update_overcharge(float dt)
{
    if (wave == 0) return;                      /* starts with the first wave */
    oc_timer += dt;
#if OC_INSIDE_INTERVAL
    const float normal = OC_INTERVAL - OC_DURATION;
#else
    const float normal = OC_INTERVAL;
#endif
    bool was = oc_active;
    if (oc_timer >= normal + OC_DURATION) oc_timer -= normal + OC_DURATION;
    oc_active = oc_timer >= normal;
    if (oc_active && !was) { show_banner("OVERCHARGE +20%"); snd_play(400, 1600, 400, 0, 0.5f); }
}

static float oc_seconds_left(void)
{
#if OC_INSIDE_INTERVAL
    const float normal = OC_INTERVAL - OC_DURATION;
#else
    const float normal = OC_INTERVAL;
#endif
    return oc_active ? normal + OC_DURATION - oc_timer : normal - oc_timer;
}

static void yeti_pulse(enemy_t *e)
{
    for (int k = 0; k < MAX_TW; k++) {
        tower_t *t = &tw[k];
        if (!t->used) continue;
        float dx = t->x - e->x, dy = t->y - e->y;
        if (dx * dx + dy * dy < 75 * 75) t->slow_t = 2.5f;
    }
    for (int k = 0; k < 24; k++) {
        float a = k * PI / 12;
        particle(e->x, e->y - 8, cosf(a) * 70, sinf(a) * 70, 0.6f, RGB(190, 230, 255), 2, false);
    }
    snd_play(900, 300, 300, 0.6f, 0.4f);
}

static void kill_enemy(enemy_t *e)
{
    e->alive = false;
    const edef_t *d = &EDEF[e->type];
    /* rewards grow with level, but slower than HP */
    int reward = (int)(d->reward * (1.0f + 0.6f * (level_hp_mult(level) - 1.0f)) + 0.5f);
    credits += reward;
    char b[16];
    sprintf(b, "+%d", reward);
    float_text(e->x, e->y - 14, b, RGB(255, 220, 60));
    bool big = is_big(e->type);
    int n = big ? 60 : 10;
    for (int i = 0; i < n; i++) {
        float a = rndf() * 2 * PI, sp = rndr(10, big ? 80 : 40);
        particle(e->x, e->y - 4, cosf(a) * sp, sinf(a) * sp - 20, rndr(0.3f, 0.7f),
                 i & 1 ? RGB(230, 230, 210) : RGB(140, 130, 120), 1 + (big ? 1 : 0), true);
    }
    if (e->type == E_YETI) yeti_pulse(e);
    if (big) {
        explosion(e->x, e->y, d->boss ? 40 : 28);
        show_banner(d->boss ? "BOSS DEFEATED!" : "MINI BOSS DOWN!");
        snd_play(200, 40, 1200, 0.8f, 0.9f);
    } else {
        snd_play(500, 180, 90, 0.4f, 0.35f);
    }
}

static void damage_ex(enemy_t *e, float amt, bool pierce, bool fire)
{
    if (!e->alive) return;
    if (!pierce) amt *= 1.0f - EDEF[e->type].armor;
    if (fire) {
        e->fire_t = 0;
        if (e->type == E_MAGMA) amt *= 0.7f;        /* resists fire */
    }
    e->hp -= amt * dmg_mult();
    e->flash = 0.08f;
    if (e->hp <= 0) kill_enemy(e);
}

static void damage(enemy_t *e, float amt, bool pierce) { damage_ex(e, amt, pierce, false); }

static void splash_damage(float x, float y, float r, float dmg, bool hits_air)
{
    for (int i = 0; i < MAX_EN; i++) {
        enemy_t *e = &en[i];
        if (!e->alive) continue;
        if (EDEF[e->type].flying && !hits_air) continue;
        float dx = e->x - x, dy = e->y - y;
        float d2 = dx * dx + dy * dy;
        if (d2 < r * r) damage(e, dmg * (1.0f - 0.5f * sqrtf(d2) / r), false);
    }
}

/* drone incendiary rounds: small blast that sets enemies on fire */
static void incendiary(float x, float y, float r, float dmg, float burn_dps)
{
    for (int i = 0; i < MAX_EN; i++) {
        enemy_t *e = &en[i];
        if (!e->alive) continue;
        float dx = e->x - x, dy = e->y - y;
        if (dx * dx + dy * dy > r * r) continue;
        damage_ex(e, dmg, false, true);
        if (e->alive) { e->burn_t = 1.5f; e->burn_dps = fmaxf(e->burn_dps, burn_dps); }
    }
}

/* ---- wall builder: raises a wall across the nearest stretch of path ---- */
static int tank_target(float x, float y, float r);
static float wall_maxhp(int lvl) { return lvl >= 3 ? WALL_HP3 : lvl == 2 ? WALL_HP2 : WALL_HP1; }
static void update_wall(tower_t *t, float dt)
{
    if (t->wall_s <= 0) {                                   /* first frame: find the closest point of the path */
        float best = 1e9f;
        for (float s = 4; s < path_len - 4; s += 2) {
            float x, y;
            path_at(s, &x, &y, NULL, NULL);
            float d = (x - t->x) * (x - t->x) + (y - t->y) * (y - t->y);
            if (d < best) { best = d; t->wall_s = s; }
        }
        t->wall_on = false; t->wall_t = 0;
    }
    t->wall_t -= dt;
    float x, y;
    path_at(t->wall_s, &x, &y, NULL, NULL);
    if (t->wall_on) {
        if (t->wall_hp <= 0) {                              /* stands until the monsters beat it down */
            t->wall_on = false;
            t->wall_t = WALL_DOWN;
            for (int k = 0; k < 14; k++) particle(x + rndr(-8, 8), y - rndr(2, 10), rndr(-40, 40), rndr(-60, -10), 0.6f, rnd() & 1 ? RGB(150, 140, 120) : RGB(100, 92, 80), 2, true);
            snd_play(110, 50, 300, 0.9f, 0.5f);
        }
    } else if (t->wall_t <= 0) {                            /* rebuilt */
        t->wall_on = true;
        t->wall_t = 0;
        t->wall_hp = wall_maxhp(t->lvl);
        for (int k = 0; k < 8; k++) particle(x + rndr(-8, 8), y, rndr(-10, 10), rndr(-30, -10), 0.4f, RGB(200, 180, 140), 1, false);
        snd_play(180, 320, 200, 0.4f, 0.4f);
    }
    /* level 3: two mini turrets ride on the wall */
    if (t->wall_on && t->lvl >= 3) {
        float nx, ny;
        path_at(t->wall_s, &x, &y, &nx, &ny);
        for (int g = 0; g < 2; g++) {
            float gx = x + nx * (g ? 6 : -6), gy = y - 8 + ny * (g ? 6 : -6);
            if (t->wall_tr[g] > 0) t->wall_tr[g] -= dt;
            if (t->wall_gcd[g] > 0) { t->wall_gcd[g] -= dt; continue; }
            int k = tank_target(gx, gy, WALL_GUN_RANGE);
            if (k < 0) continue;
            t->wall_gcd[g] = 1.0f / WALL_GUN_RATE;
            t->wall_ga[g] = atan2f(en[k].y - 5 - gy, en[k].x - gx);
            t->wall_tx[g] = en[k].x; t->wall_ty[g] = en[k].y - 5; t->wall_tr[g] = 0.06f;
            damage(&en[k], WALL_GUN_DMG, false);
            particle(en[k].x + rndr(-2, 2), en[k].y - 5, rndr(-20, 20), rndr(-30, 0), 0.15f, RGB(255, 230, 140), 1, false);
            snd_play(1000, 500, 25, 0.5f, 0.12f);
        }
    }
}
/* an up wall stops ground enemies just short of it; they batter it while they wait */
static bool wall_blocks(enemy_t *e, float dt)
{
    if (EDEF[e->type].flying) return false;
    for (int i = 0; i < MAX_TW; i++) {
        tower_t *t = &tw[i];
        if (!t->used || t->type != T_WALL || !t->wall_on) continue;
        float stop = t->wall_s - 5;
        if (e->s > stop + 0.5f || e->s + e->speed * dt < stop) continue;
        if (e->s < stop) e->s = stop;
        t->wall_hp -= (is_big(e->type) ? WALL_HIT_BIG : WALL_HIT) * dt;
        return true;
    }
    return false;
}

static void update_enemies(float dt)
{
    for (int i = 0; i < MAX_EN; i++) {
        enemy_t *e = &en[i];
        if (!e->alive) continue;
        if (e->hold > 0) e->hold -= dt;
        else if (!wall_blocks(e, dt)) e->s += e->speed * dt;
        e->anim += dt * (e->speed / 6);
        if (e->flash > 0) e->flash -= dt;
        if (e->tank_cd > 0) e->tank_cd -= dt;
        e->fire_t += dt;
        if (e->burn_t > 0) {
            e->burn_t -= dt;
            e->fire_t = 0;
            e->hp -= e->burn_dps * dt * dmg_mult() * (e->type == E_MAGMA ? 0.7f : 1.0f);
            if (rnd() % 6 == 0) particle(e->x + rndr(-3, 3), e->y - 6, 0, -20, 0.3f, RGB(255, 140, 20), 1, false);
            if (e->hp <= 0) { kill_enemy(e); continue; }
        }
        /* treant: regrows bark unless it was burned in the last 3 s */
        if (e->type == E_TREANT && e->fire_t > 3.0f && e->hp < e->maxhp) {
            e->hp = fminf(e->maxhp, e->hp + e->maxhp * 0.025f * dt);
            if (rnd() % 10 == 0) particle(e->x + rndr(-8, 8), e->y - rndr(4, 20), 0, -15, 0.5f, RGB(120, 230, 90), 1, false);
        }
        /* magma golem: smoking trail */
        if (e->type == E_MAGMA && rnd() % 3 == 0)
            particle(e->x + rndr(-6, 6), e->y, rndr(-4, 4), -8, 0.8f, rnd() & 1 ? RGB(255, 110, 20) : RGB(90, 60, 50), 1, false);
        /* frost yeti: chilling roar every 6 s */
        if (e->type == E_YETI) {
            e->summon_t -= dt;
            if (e->summon_t <= 0) { e->summon_t = 6; yeti_pulse(e); }
        }
        if (e->s >= path_len) {
            e->alive = false;
            int cost = EDEF[e->type].boss ? 10 : EDEF[e->type].semi ? 5 : 1;
            lives -= cost;
            shake_t = 0.3f;
            snd_play(160, 80, 300, 0.3f, 0.7f);
            char b[8];
            sprintf(b, "-%d", cost);
            float_text(e->x, e->y - 10, b, RGB(255, 60, 60));
            continue;
        }
        float x, y, nx, ny, x2, y2;
        path_at(e->s, &x, &y, &nx, &ny);
        path_at(e->s + 2, &x2, &y2, NULL, NULL);
        e->x = x + nx * e->off;
        e->y = y + ny * e->off;
        if (fabsf(x2 - x) > 0.2f) e->dir = x2 > x ? 1 : -1;
        /* the dark lord raises skeletons */
        if (e->type == E_LORD) {
            e->summon_t -= dt;
            if (e->summon_t <= 0) {
                e->summon_t = 7;
                for (int k = 0; k < 3; k++) spawn_enemy(E_SKELETON, fmaxf(0, e->s - 10 - k * 8));
                for (int k = 0; k < 16; k++) particle(e->x, e->y - 10, rndr(-40, 40), rndr(-50, 0), 0.6f, RGB(180, 60, 255), 2, false);
                snd_play(300, 100, 500, 0.3f, 0.5f);
            }
        }
    }
}

static int find_target(tower_t *t, float range)
{
    const tdef_t *d = &TDEF[t->type];
    int best = -1;
    float best_s = -1;
    for (int i = 0; i < MAX_EN; i++) {
        enemy_t *e = &en[i];
        if (!e->alive) continue;
        bool fly = EDEF[e->type].flying;
        if ((fly && !d->air) || (!fly && !d->ground)) continue;
        float dx = e->x - t->x, dy = e->y - t->y;
        if (dx * dx + dy * dy > range * range) continue;
        float pri = e->s + (t->type == T_ROCKET && fly ? 1000 : 0);
        if (pri > best_s) { best_s = pri; best = i; }
    }
    return best;
}

static proj_t *fire_projectile_at(float ox, float oy, float ang, int type, int target, float dmg, float splash, bool pierce)
{
    for (int i = 0; i < MAX_PR; i++) {
        if (pr[i].alive) continue;
        proj_t *p = &pr[i];
        memset(p, 0, sizeof(*p));
        p->alive = true;
        p->type = (uint8_t)type;
        p->target = target;
        p->dmg = dmg;
        p->splash = splash;
        p->pierce = pierce;
        p->x = p->sx = ox;
        p->y = p->sy = oy;
        if (type == P_BOMB || type == P_SHELL) {
            enemy_t *e = &en[target];
            p->dur = type == P_SHELL ? 0.3f : 0.8f;
            /* lead the target a little */
            float lead = e->s + (e->hold > 0 ? 0 : e->speed * p->dur), lx, ly;
            path_at(lead < path_len ? lead : path_len, &lx, &ly, NULL, NULL);
            p->tx = lx; p->ty = ly;
        } else {
            float a = ang + rndr(-0.5f, 0.5f);
            p->vx = cosf(a) * 60;
            p->vy = sinf(a) * 60;
            p->life = 4;
        }
        return p;
    }
    return NULL;
}

static void fire_projectile(tower_t *t, int type, int target, float dmg, float splash)
{
    fire_projectile_at(t->x, t->y - 10 - RAISE, t->angle, type, target, dmg, splash, false);
}

/* ---- combat drone: IDLE_PAD -> LAUNCHING -> PATROL_COMBAT -> RETURNING -> REFUELING ---- */
static float drone_flight(const tower_t *t) { return t->lvl >= 2 ? DRONE_FLIGHT_L2 : DRONE_FLIGHT; }
static float drone_refuel(const tower_t *t) { return t->lvl >= 3 ? DRONE_REFUEL_L3 : DRONE_REFUEL; }

static void update_drone(tower_t *t, float dt, float rate_k)
{
    const tdef_t *d = &TDEF[T_DRONE];
    float leash = d->range * lvl_range(t->lvl);
    float padx = t->x, pady = t->y - 6 - RAISE;
    switch (t->dstate) {
    case D_PAD: {
        t->dx = padx; t->dy = pady; t->alt = 0;
        tower_t probe = { .type = T_DRONE, .x = padx, .y = pady };
        if (find_target(&probe, leash) >= 0) { t->dstate = D_LAUNCH; t->dtimer = 0.6f; snd_play(300, 900, 500, 0.4f, 0.3f); }
        break;
    }
    case D_LAUNCH:
        t->dtimer -= dt;
        t->alt = 16 * (1 - fmaxf(0, t->dtimer) / 0.6f);
        if (t->dtimer <= 0) { t->dstate = D_PATROL; t->fuel = drone_flight(t); t->alt = 16; t->target = -1; }
        break;
    case D_PATROL: {
        t->fuel -= dt;
        if (t->fuel <= 0) { t->fuel = 0; t->dstate = D_RETURN; t->target = -1; break; }
        /* keep the most advanced enemy within the leash */
        tower_t probe = { .type = T_DRONE, .x = padx, .y = pady };
        if (t->target < 0 || !en[t->target].alive) t->target = find_target(&probe, leash);
        else {
            float ex = en[t->target].x - padx, ey = en[t->target].y - pady;
            if (ex * ex + ey * ey > leash * leash) t->target = find_target(&probe, leash);
        }
        t->orbit += dt * 1.6f;
        float gx = padx + cosf(t->orbit) * 20, gy = pady + sinf(t->orbit) * 12;
        enemy_t *e = t->target >= 0 ? &en[t->target] : NULL;
        if (e) { gx = e->x + cosf(t->orbit) * 30; gy = e->y + sinf(t->orbit) * 18; }
        float vx = gx - t->dx, vy = gy - t->dy, dist = sqrtf(vx * vx + vy * vy);
        if (dist > 1) {
            float step = fminf(dist, DRONE_SPEED * dt);
            t->dx += vx / dist * step;
            t->dy += vy / dist * step;
        }
        if (!e) break;
        float ex = e->x - t->dx, ey = e->y - t->dy, ed = sqrtf(ex * ex + ey * ey);
        t->angle = atan2f(ey, ex);
        float dmg = d->dmg * lvl_dmg(t->lvl) * rank_mult(t->type);
        if (ed < DRONE_GUN_RANGE && t->cool <= 0) {
            t->cool = 1.0f / (d->rate * rate_k);
            float r = DRONE_SPLASH * (t->lvl >= 2 ? 1.25f : 1.0f);
            float burn = DRONE_BURN_DPS * lvl_dmg(t->lvl) * (t->lvl >= 3 ? 1.2f : 1.0f);
            incendiary(e->x, e->y - 4, r, dmg, burn);
            t->fire_vis = 0.06f;
            particle(e->x + rndr(-3, 3), e->y - 5, rndr(-20, 20), rndr(-30, -5), 0.25f, RGB(255, 160, 40), 2, false);
            if (rnd() % 3 == 0) snd_play(1500, 500, 30, 0.8f, 0.1f);
        }
        if (t->rcool > 0) t->rcool -= dt * rate_k;
        if (t->rcool <= 0 && ed < leash) {
            t->rcool = t->lvl >= 3 ? 2.0f : DRONE_ROCKET_CD;
            fire_projectile_at(t->dx, t->dy - t->alt, t->angle, P_ROCKET, t->target, DRONE_ROCKET_DMG * lvl_dmg(t->lvl) * rank_mult(T_DRONE), 8, true);
            snd_play(700, 200, 250, 0.7f, 0.3f);
        }
        break;
    }
    case D_RETURN: {
        float vx = padx - t->dx, vy = pady - t->dy, dist = sqrtf(vx * vx + vy * vy);
        if (dist <= 2) {
            t->dx = padx; t->dy = pady;
            t->alt -= dt * 30;
            if (t->alt <= 0) { t->alt = 0; t->dstate = D_REFUEL; t->dtimer = drone_refuel(t); }
        } else {
            float step = fminf(dist, DRONE_SPEED * 1.3f * dt);
            t->dx += vx / dist * step;
            t->dy += vy / dist * step;
            t->angle = atan2f(vy, vx);
        }
        break;
    }
    case D_REFUEL:
        t->dtimer -= dt;
        if (t->dtimer <= 0) { t->dtimer = 0; t->dstate = D_PAD; }
        break;
    }
}

static void update_towers(float dt)
{
    for (int i = 0; i < MAX_TW; i++) {
        tower_t *t = &tw[i];
        if (!t->used) continue;
        const tdef_t *d = &TDEF[t->type];
        if (t->build_anim > 0) { t->build_anim -= dt; continue; }
        float range = d->range * lvl_range(t->lvl);
        float dmg = d->dmg * lvl_dmg(t->lvl) * rank_mult(t->type);
        float rate_k = 1.0f;                     /* frost yeti aura halves fire rate */
        if (t->slow_t > 0) { t->slow_t -= dt; rate_k = 0.5f; }
        if (d->rate == 0) dmg *= rate_k;         /* continuous weapons: half damage instead */
        if (t->cool > 0) t->cool -= dt * rate_k;
        if (t->fire_vis > 0) t->fire_vis -= dt;
        if (oc_active && rnd() % 50 == 0) particle(t->x + rndr(-7, 7), t->y - rndr(6, 16), 0, -25, 0.4f, RGB(255, 190, 50), 1, false);
        t->spin += dt * (t->type == T_SAW ? 30 : 0);
        if (t->type == T_DRONE) {
            update_drone(t, dt, rate_k);
            continue;
        }
        if (t->type == T_WALL) {
            update_wall(t, dt);
            continue;
        }

        if (t->type == T_SAW) {
            /* hits every ground enemy in range */
            bool any = false;
            for (int k = 0; k < MAX_EN; k++) {
                enemy_t *e = &en[k];
                if (!e->alive || EDEF[e->type].flying) continue;
                float dx = e->x - t->x, dy = e->y - t->y;
                if (dx * dx + dy * dy > range * range) continue;
                damage(e, dmg * dt, false);
                t->angle = atan2f(dy, dx);
                any = true;
                if (rnd() % 4 == 0) particle(e->x, e->y - 4, rndr(-30, 30), rndr(-40, -10), 0.3f, RGB(255, 240, 160), 1, true);
            }
            t->fire_vis = any ? 0.1f : t->fire_vis;
            if (any && rnd() % 20 == 0) snd_play(900, 700, 60, 0.6f, 0.15f);
            continue;
        }

        if (t->target < 0 || !en[t->target].alive) { t->target = -1; t->heat = 0; }
        else {
            float dx = en[t->target].x - t->x, dy = en[t->target].y - t->y;
            if (dx * dx + dy * dy > range * range) { t->target = -1; t->heat = 0; }
        }
        if (t->target < 0) t->target = find_target(t, range);
        if (t->target < 0) continue;
        enemy_t *e = &en[t->target];
        float want = atan2f(e->y - 4 - (t->y - 10), e->x - t->x);
        float da = want - t->angle;
        while (da > PI) da -= 2 * PI;
        while (da < -PI) da += 2 * PI;
        t->angle += da * fminf(1, dt * 14);

        switch (t->type) {
        case T_GUN:
            if (t->cool <= 0) {
                t->cool = 1.0f / d->rate;
                damage(e, dmg, false);
                t->fire_vis = 0.05f;
                if (rnd() % 3 == 0) snd_play(1400, 300, 30, 0.7f, 0.12f);
            }
            break;
        case T_FLAME: {
            t->fire_vis = 0.1f;
            for (int k = 0; k < MAX_EN; k++) {
                enemy_t *o = &en[k];
                if (!o->alive) continue;
                float dx = o->x - t->x, dy = o->y - t->y;
                float dd = dx * dx + dy * dy;
                if (dd > range * range) continue;
                float a = atan2f(dy, dx) - t->angle;
                while (a > PI) a -= 2 * PI;
                while (a < -PI) a += 2 * PI;
                if (fabsf(a) > 0.45f) continue;
                damage_ex(o, dmg * dt, true, true);
                o->burn_t = 2.0f;
                o->burn_dps = dmg * 0.5f;
            }
            for (int k = 0; k < 2; k++) {
                float a = t->angle + rndr(-0.35f, 0.35f), sp = rndr(70, 120);
                particle(t->x + cosf(t->angle) * 8, t->y - 10 + sinf(t->angle) * 8, cosf(a) * sp, sinf(a) * sp,
                         range / sp, k ? RGB(255, 200, 40) : RGB(255, 90, 10), 2, false);
            }
            if (rnd() % 10 == 0) snd_play(200, 150, 80, 0.9f, 0.12f);
            break;
        }
        case T_BOMB:
            if (t->cool <= 0) {
                t->cool = 1.0f / d->rate;
                fire_projectile(t, P_BOMB, t->target, dmg, d->splash * (t->lvl == 3 ? 1.25f : 1));
                t->fire_vis = 0.15f;
                snd_play(180, 60, 160, 0.5f, 0.5f);
            }
            break;
        case T_LASER:
            t->heat = fminf(1, t->heat + dt * 0.5f);
            damage(e, dmg * (1 + t->heat) * dt, true);
            t->fire_vis = 0.05f;
            if (rnd() % 14 == 0) snd_play(1800 + t->heat * 800, 1700, 70, 0.05f, 0.1f);
            break;
        case T_ROCKET:
            if (t->cool <= 0) {
                t->cool = 1.0f / d->rate;
                fire_projectile(t, P_ROCKET, t->target, dmg, d->splash);
                fire_projectile(t, P_ROCKET, t->target, dmg, d->splash);
                t->fire_vis = 0.15f;
                snd_play(600, 150, 300, 0.7f, 0.35f);
            }
            break;
        }
    }
}

static void update_projectiles(float dt)
{
    for (int i = 0; i < MAX_PR; i++) {
        proj_t *p = &pr[i];
        if (!p->alive) continue;
        if (p->type == P_BOMB || p->type == P_SHELL) {
            bool shell = p->type == P_SHELL;
            p->t += dt;
            float k = p->t / p->dur;
            p->x = p->sx + (p->tx - p->sx) * k;
            p->y = p->sy + (p->ty - p->sy) * k - sinf(k * PI) * (shell ? 6 : 40);
            if (k >= 1) {
                p->alive = false;
                splash_damage(p->tx, p->ty, p->splash, p->dmg, shell);
                explosion(p->tx, p->ty, p->splash);
                if (shell) snd_play(220, 60, 160, 0.8f, 0.35f);
                else snd_play(150, 30, 350, 0.9f, 0.7f);
            }
        } else {
            enemy_t *e = (p->target >= 0 && en[p->target].alive) ? &en[p->target] : NULL;
            if (!e) p->target = find_target(&(tower_t){ .type = T_ROCKET, .x = p->x, .y = p->y }, 200);
            e = (p->target >= 0 && en[p->target].alive) ? &en[p->target] : NULL;
            float sp = sqrtf(p->vx * p->vx + p->vy * p->vy);
            sp = fminf(sp + dt * 300, 220);
            if (e) {
                float dx = e->x - p->x, dy = e->y - 5 - p->y;
                float d = sqrtf(dx * dx + dy * dy);
                if (d < 6) {
                    p->alive = false;
                    if (p->pierce) damage(e, p->dmg, true);     /* drone rocket: armor piercing */
                    else damage(e, p->dmg * 0.6f, false);
                    if (p->burn > 0 && e->alive) { e->burn_t = p->burn; e->burn_dps = fmaxf(e->burn_dps, MECH_BURN_DPS); e->fire_t = 0; }
                    splash_damage(p->x, p->y, p->splash, p->dmg * 0.4f, true);
                    explosion(p->x, p->y, 12);
                    snd_play(300, 60, 200, 0.9f, 0.4f);
                    continue;
                }
                float tvx = dx / d * sp, tvy = dy / d * sp;
                p->vx += (tvx - p->vx) * fminf(1, dt * 6);
                p->vy += (tvy - p->vy) * fminf(1, dt * 6);
            }
            p->x += p->vx * dt;
            p->y += p->vy * dt;
            p->life -= dt;
            if (rnd() & 1) particle(p->x, p->y, rndr(-5, 5), rndr(-5, 5), 0.4f, RGB(200, 200, 200), 1, false);
            if (p->life <= 0 || p->x < -20 || p->x > SCR_W + 20 || p->y < -20 || p->y > SCR_H + 20) p->alive = false;
        }
    }
}

static void update_particles(float dt)
{
    for (int i = 0; i < npt; i++) {
        part_t *p = &pt[i];
        p->life -= dt;
        if (p->life <= 0) { pt[i--] = pt[--npt]; continue; }
        p->x += p->vx * dt;
        p->y += p->vy * dt;
        if (p->grav) p->vy += 160 * dt;
        p->vx *= 0.97f;
        p->vy *= 0.97f;
    }
    for (int i = 0; i < MAX_FT; i++) if (ft[i].life > 0) { ft[i].life -= dt; ft[i].y -= 18 * dt; }
}

static bool any_enemies(void)
{
    for (int i = 0; i < MAX_EN; i++) if (en[i].alive) return true;
    return false;
}

/* ---- finish-line tent: allied tanks drive back down the path and crush monsters ---- */
static int tanks_alive(void)
{
    int n = 0;
    for (int i = 0; i < TANK_MAX; i++) n += tanks[i].alive;
    return n;
}

static bool spawn_tank_ex(bool with_traps)
{
    for (int i = 0; i < TANK_MAX; i++) {
        if (tanks[i].alive) continue;
        tank_t *k = &tanks[i];
        memset(k, 0, sizeof(*k));
        k->alive = true;
        k->s = exit_s();
        k->maxhp = k->hp = TANK_HP * tank_scale() * tank_lvl_hp();
        k->traps = with_traps;
        if (sv.tank_lvl >= 2) spawn_soldiers(k->s);
        k->next_drop = k->s - TRAP_GAP * 0.5f;
        k->gun_cd = 0.5f;
        path_at(k->s, &k->x, &k->y, NULL, NULL);
        for (int j = 0; j < 12; j++) particle(tent_x, tent_y - 4, rndr(-30, 30), rndr(-30, 0), 0.5f, RGB(200, 190, 160), 2, false);
        snd_play(90, 140, 600, 0.6f, 0.6f);
        show_banner(with_traps ? "TANK + TRAPS DEPLOYED!" : "TANK DEPLOYED!");
        return true;
    }
    return false;
}

static bool spawn_tank(void) { return spawn_tank_ex(false); }

/* mech: walks down the path with two machine guns and a shoulder rocket launcher */
static bool spawn_mech(void)
{
    for (int i = 0; i < TANK_MAX; i++) {
        if (tanks[i].alive) continue;
        tank_t *k = &tanks[i];
        memset(k, 0, sizeof(*k));
        k->alive = true;
        k->mech = true;
        k->s = exit_s();
        k->maxhp = k->hp = MECH_HP * tank_scale() * tank_lvl_hp();
        k->mag = MECH_MAG;
        k->rk_cd = 1.0f;
        path_at(k->s, &k->x, &k->y, NULL, NULL);
        for (int j = 0; j < 12; j++) particle(tent_x, tent_y - 4, rndr(-30, 30), rndr(-30, 0), 0.5f, RGB(200, 190, 160), 2, false);
        snd_play(70, 160, 700, 0.6f, 0.6f);
        show_banner("MECH DEPLOYED!");
        return true;
    }
    return false;
}

/* level-3 tank: four riflemen jump out behind it and advance down the path */
static void spawn_soldiers(float s0)
{
    int n = 0;
    for (int i = 0; i < SOLDIER_MAX && n < SOLDIERS_PER_TANK; i++) {
        if (soldiers[i].alive) continue;
        soldier_t *q = &soldiers[i];
        memset(q, 0, sizeof(*q));
        q->alive = true;
        q->s = s0 + 10 + n * 7;
        q->off = (n & 1) ? 4.5f : -4.5f;
        q->maxhp = q->hp = SOLDIER_HP * tank_scale();
        q->ammo = SOLDIER_MAG;
        q->target = -1;
        q->anim = n;
        n++;
    }
}

static void update_soldiers(float dt)
{
    for (int i = 0; i < SOLDIER_MAX; i++) {
        soldier_t *q = &soldiers[i];
        if (!q->alive) continue;
        if (q->vis > 0) q->vis -= dt;
        float px, py, tx, ty;
        path_at(q->s, &px, &py, &tx, &ty);
        q->x = px + tx * q->off;          /* tx, ty: path normal */
        q->y = py + ty * q->off;
        /* target: furthest-along enemy in range */
        int tg = -1;
        float bs = -1;
        for (int j = 0; j < MAX_EN; j++) {
            enemy_t *e = &en[j];
            if (!e->alive) continue;
            float dx = e->x - q->x, dy = e->y - q->y;
            if (dx * dx + dy * dy > SOLDIER_RANGE * SOLDIER_RANGE) continue;
            if (e->s > bs) { bs = e->s; tg = j; }
        }
        q->target = tg;
        if (tg < 0) {                                         /* advance down the path */
            q->s -= SOLDIER_SPEED * dt;
            q->anim += dt * 8;
            if (q->s <= 0) { q->alive = false; continue; }
        } else {
            q->ang = atan2f(en[tg].y - 5 - (q->y - 6), en[tg].x - q->x);
        }
        if (q->reload > 0) {
            q->reload -= dt;
            if (q->reload <= 0) q->ammo = SOLDIER_MAG;
        } else if (tg >= 0) {
            q->cd -= dt;
            if (q->cd <= 0) {
                q->cd += 1.0f / SOLDIER_RATE;
                damage(&en[tg], SOLDIER_DMG * tank_scale(), false);
                q->vis = 0.06f;
                if (rnd() % 3 == 0) snd_play(1400, 700, 25, 0.7f, 0.18f);
                if (--q->ammo <= 0) { q->reload = SOLDIER_RELOAD; q->cd = 0; snd_play(600, 900, 80, 0.2f, 0.2f); }
            }
        }
        /* ground enemies in contact hurt the soldier */
        for (int j = 0; j < MAX_EN; j++) {
            enemy_t *e = &en[j];
            if (!e->alive || EDEF[e->type].flying || fabsf(e->s - q->s) > 6) continue;
            q->hp -= (is_big(e->type) ? 120.0f : 30.0f) * hp_mult * dt;
        }
        if (q->hp <= 0) {
            q->alive = false;
            for (int p = 0; p < 6; p++) particle(q->x, q->y - 4, rndr(-30, 30), rndr(-40, -5), 0.4f, RGB(120, 30, 30), 1, true);
        }
    }
}

static void drop_trap(float s)
{
    for (int i = 0; i < TRAP_MAX; i++) {
        if (traps[i].alive) continue;
        trap_t *t = &traps[i];
        memset(t, 0, sizeof(*t));
        t->alive = true;
        t->kind = sv.trap_lvl;
        t->s = s;
        path_at(s, &t->x, &t->y, NULL, NULL);
        t->arm = 0.4f;
        snd_play(500, 300, 50, 0.3f, 0.25f);
        return;
    }
}

static void update_traps(float dt)
{
    float scale = tank_scale();
    for (int i = 0; i < TRAP_MAX; i++) {
        trap_t *t = &traps[i];
        if (!t->alive) continue;
        if (t->snap > 0) { t->snap -= dt; if (t->snap <= 0) t->alive = false; continue; }
        if (t->arm > 0) { t->arm -= dt; continue; }
        for (int j = 0; j < MAX_EN; j++) {
            enemy_t *e = &en[j];
            if (!e->alive || EDEF[e->type].flying) continue;
            float dx = e->x - t->x, dy = e->y - t->y;
            if (dx * dx + dy * dy > 7 * 7) continue;
            if (t->kind == 0) {                       /* bear trap: one enemy, held in place */
                damage(e, TRAP_BEAR_DMG * scale, true);
                if (e->alive && !is_big(e->type)) e->hold = TRAP_BEAR_HOLD;
                t->snap = 0.6f;
                for (int p = 0; p < 5; p++) particle(t->x, t->y - 2, rndr(-25, 25), rndr(-30, -5), 0.3f, RGB(200, 200, 210), 1, true);
                snd_play(900, 200, 90, 0.5f, 0.45f);
            } else {                                  /* mine: blast */
                float r = t->kind == 1 ? TRAP_MINE_R : TRAP_MINE3_R;
                splash_damage(t->x, t->y, r, TRAP_MINE_DMG * scale, false);
                explosion(t->x, t->y, r);
                snd_play(160, 40, 300, 0.9f, 0.6f);
                t->alive = false;
            }
            break;
        }
    }
}

/* nearest enemy to (x, y) within r, preferring the one furthest along the path */
static int tank_target(float x, float y, float r)
{
    int best = -1;
    float bs = -1;
    for (int i = 0; i < MAX_EN; i++) {
        enemy_t *e = &en[i];
        if (!e->alive) continue;
        float dx = e->x - x, dy = e->y - y;
        if (dx * dx + dy * dy > r * r) continue;
        if (e->s > bs) { bs = e->s; best = i; }
    }
    return best;
}

static void tank_explode(tank_t *k)
{
    k->alive = false;
    explosion(k->x, k->y, 22);
    snd_play(140, 30, 600, 0.9f, 0.8f);
}

static void update_tanks(float dt)
{
    if (tank_cool > 0) tank_cool -= dt;
    /* one free tank per wave when the base is threatened */
    if (free_tank && wave_active) {
        for (int i = 0; i < MAX_EN; i++) {
            if (en[i].alive && !EDEF[en[i].type].flying && en[i].s > path_len * TANK_FREE_AT) {
                if (spawn_tank()) free_tank = false;
                break;
            }
        }
    }
    float speed = TANK_SPEED * (map->theme == BIOME_SNOW ? 0.85f : 1.0f);
    for (int i = 0; i < TANK_MAX; i++) {
        tank_t *k = &tanks[i];
        if (!k->alive) continue;
        if (k->flash > 0) k->flash -= dt;
        /* a boss or semi-boss in contact blocks the tank, and the tank holds it back */
        bool engaged = false;
        for (int j = 0; j < MAX_EN; j++) {
            enemy_t *e = &en[j];
            if (!e->alive || !is_big(e->type) || EDEF[e->type].flying || fabsf(e->s - k->s) > 9) continue;
            engaged = true;
            e->s = fmaxf(0, e->s - e->speed * dt);
        }
        if (!engaged) k->s -= speed * dt;
        if (k->s <= 0) { k->alive = false; continue; }   /* drove off the map */
        /* trap launcher: a trap every TRAP_GAP px for as long as the tank drives */
        if (k->traps && k->s <= k->next_drop) { drop_trap(k->s); k->next_drop -= TRAP_GAP; }
        if (k->mech) {
            k->walk += (engaged ? 0 : speed * dt);
            if (k->tracer > 0) k->tracer -= dt;
            if (k->reload > 0) { k->reload -= dt; if (k->reload <= 0) k->mag = MECH_MAG; }
            if (k->mg_cd > 0) k->mg_cd -= dt;
            if (k->rk_cd > 0) k->rk_cd -= dt;
            int mt = tank_target(k->x, k->y, MECH_GUN_RANGE);
            if (mt >= 0) {
                float want = atan2f(en[mt].y - 4 - (k->y - 12), en[mt].x - k->x);
                float da = want - k->turret;
                while (da > PI) da -= 2 * PI;
                while (da < -PI) da += 2 * PI;
                k->turret += da * fminf(1, dt * 12);
                /* twin machine guns: 8 rounds a second, then a 2 s reload */
                if (k->mag > 0 && k->mg_cd <= 0) {
                    k->mg_cd = 1.0f / MECH_GUN_RATE;
                    damage(&en[mt], MECH_GUN_DMG, false);
                    k->tracer = 0.05f; k->tx = en[mt].x; k->ty = en[mt].y - 5;
                    if (--k->mag == 0) k->reload = MECH_RELOAD;
                    particle(en[mt].x + rndr(-3, 3), en[mt].y - 5, rndr(-20, 20), rndr(-30, 0), 0.15f, RGB(255, 230, 140), 1, false);
                    snd_play(900, 400, 30, 0.6f, 0.15f);
                }
            }
            /* shoulder rocket: 1500 damage and sets the target burning, 15 s to reload */
            int rt = tank_target(k->x, k->y, MECH_RK_RANGE);
            if (rt >= 0 && k->rk_cd <= 0) {
                k->rk_cd = MECH_RK_RELOAD;
                float a = atan2f(en[rt].y - (k->y - 18), en[rt].x - k->x);
                proj_t *p = fire_projectile_at(k->x, k->y - 18, a, P_ROCKET, rt, MECH_RK_DMG, 10, true);
                if (p) p->burn = MECH_BURN_T;
                for (int q = 0; q < 8; q++) particle(k->x - cosf(a) * 6, k->y - 18 - sinf(a) * 6, rndr(-25, 25), rndr(-25, 5), 0.5f, RGB(210, 210, 210), 2, false);
                snd_play(260, 90, 400, 0.8f, 0.6f);
            }
        } else {
        /* poison gas: a toxic cloud around the tank eats every ground enemy inside it */
        for (int j = 0; j < MAX_EN; j++) {
            enemy_t *e = &en[j];
            if (!e->alive || EDEF[e->type].flying) continue;
            float dx = e->x - k->x, dy = e->y - k->y;
            if (dx * dx + dy * dy > TANK_GAS_R * TANK_GAS_R) continue;
            damage_ex(e, TANK_GAS_DPS * dt, true, false);
            if (rnd() % 8 == 0) particle(e->x + rndr(-3, 3), e->y - 6, 0, -12, 0.4f, RGB(150, 220, 80), 1, false);
        }
        if (rnd() % 2 == 0) {
            float a = rndr(0, 2 * PI), r = rndr(4, TANK_GAS_R);
            particle(k->x + cosf(a) * r, k->y - 3 + sinf(a) * r * 0.6f, rndr(-6, 6), rndr(-8, -2), 0.9f, rnd() & 1 ? RGB(120, 190, 60) : RGB(160, 210, 90), 2, false);
        }
        /* cannon: one shell a second */
        if (k->gun_cd > 0) k->gun_cd -= dt;
        int tg = tank_target(k->x, k->y, TANK_GUN_RANGE);
        if (tg >= 0) {
            float want = atan2f(en[tg].y - 4 - (k->y - 6), en[tg].x - k->x);
            float da = want - k->turret;
            while (da > PI) da -= 2 * PI;
            while (da < -PI) da += 2 * PI;
            k->turret += da * fminf(1, dt * 10);
            if (k->gun_cd <= 0) {
                k->gun_cd = TANK_GUN_RATE;
                fire_projectile_at(k->x + cosf(k->turret) * 10, k->y - 6 + sinf(k->turret) * 10, k->turret, P_SHELL, tg,
                                   TANK_GUN_DMG * tank_scale() * tank_lvl_gun(), TANK_GUN_SPLASH, false);
                for (int p = 0; p < 4; p++) particle(k->x + cosf(k->turret) * 12, k->y - 6 + sinf(k->turret) * 12, rndr(-15, 15), rndr(-15, 5), 0.25f, RGB(255, 200, 90), 1, false);
                snd_play(120, 50, 140, 0.7f, 0.4f);
            }
        } else {
            float da = k->ang - k->turret;
            while (da > PI) da -= 2 * PI;
            while (da < -PI) da += 2 * PI;
            k->turret += da * fminf(1, dt * 3);
        }
        }   /* end tank weapons */
        float x, y, x2, y2;
        path_at(k->s, &x, &y, NULL, NULL);
        path_at(fmaxf(0, k->s - 3), &x2, &y2, NULL, NULL);
        k->x = x; k->y = y;
        if (fabsf(x2 - x) + fabsf(y2 - y) > 0.1f) k->ang = atan2f(y2 - y, x2 - x);
        if (!k->mech && rnd() % 4 == 0) particle(x - cosf(k->ang) * 9, y - sinf(k->ang) * 9, rndr(-6, 6), rndr(-10, 0), 0.4f, RGB(150, 140, 120), 1, false);
        /* contact with ground enemies */
        for (int j = 0; j < MAX_EN && k->alive; j++) {
            enemy_t *e = &en[j];
            if (!e->alive || EDEF[e->type].flying || e->tank_cd > 0) continue;
            /* contact reach is a little longer than the 9 px hold-back distance, otherwise a
             * held boss settles exactly at the edge and the two never touch */
            if (fabsf(e->s - k->s) > 10.5f) continue;
            bool big = is_big(e->type);
            e->tank_cd = TANK_HIT_CD;
            damage(e, (big ? TANK_CRUSH_BIG : TANK_CRUSH) * tank_scale(), true);
            float left = e->alive ? e->hp : 0;
            if (e->alive && !big) e->s = fmaxf(0, e->s - 6);     /* knockback */
            float hurt = 14 + 0.35f * left * (1 + EDEF[e->type].armor);
            if (hurt > k->maxhp * 0.6f) hurt = k->maxhp * 0.6f;
            k->hp -= hurt;
            k->flash = 0.1f;
            for (int p = 0; p < 6; p++) particle(e->x, e->y - 4, rndr(-40, 40), rndr(-40, -5), 0.3f, RGB(255, 230, 120), 1, true);
            snd_play(160, 80, 120, 0.8f, 0.4f);
            if (k->hp <= 0) tank_explode(k);
        }
    }
}

static bool deploy_tank_manual(int opt)   /* 0 tank, 1 tank + traps, 2 mech */
{
    int cost = opt == 2 ? MECH_COST : TANK_COST + (opt == 1 ? TANK_TRAPS_COST : 0);
    if (tank_cool > 0 || credits < cost || tanks_alive() >= TANK_MAX) return false;
    if (!(opt == 2 ? spawn_mech() : spawn_tank_ex(opt == 1))) return false;
    credits -= cost;
    tank_cool = TANK_COOLDOWN;
    return true;
}

/* returns: 0 playing, 1 won, -1 lost */
static int sim_step(float dt)
{
    game_time += dt;
    if (banner_t > 0) banner_t -= dt;
    if (shake_t > 0) shake_t -= dt;

    if (wave_active) {
        if (spawn_i < nspawn) {
            spawn_t -= dt;
            if (spawn_t <= 0) {
                spawn_enemy(spawnq[spawn_i].type, 0);
                spawn_t = spawnq[spawn_i].delay;
                spawn_i++;
            }
        } else if (!any_enemies()) {
            wave_active = false;
            if (wave >= nwaves) return 1;
            int bonus = 10 + wave * 3;
            credits += bonus;
            char b[16];
            sprintf(b, "+%d", bonus);
            float_text(SCR_W / 2, 60, b, RGB(255, 220, 60));
            wave_timer = WAVE_BREAK_S[(sv.opt_vals >> 2) & 3];
        }
    } else if (wave_timer > 0) {
        wave_timer -= dt;
        if (wave_timer <= 0) begin_next_wave(false);
    }

    update_overcharge(dt);
    update_enemies(dt);
    update_tanks(dt);
    update_traps(dt);
    update_soldiers(dt);
    update_towers(dt);
    update_projectiles(dt);
    update_particles(dt);
    if (lives <= 0) { lives = 0; return -1; }
    return 0;
}

/* ======================================================================================
 *  Drawing: towers
 * ==================================================================================== */
/* towers stand on raised stone pillars (2.5D): light from the top-left */

/* pillar style shows the upgrade level: 1 stone, 2 steel-banded with a blue pennant,
 * 3 gold-trimmed with a red banner and glowing gems */
static void draw_base(int x, int y, int lvl)
{
    ellipse_blend(x + 6, y + 3, 15, 5, BLACK);                     /* long cast shadow */
    int top = y - 8 - RAISE, h = y + 2 - top;
    uint16_t face = lvl >= 3 ? RGB(132, 122, 112) : RGB(120, 115, 125);
    rect(x - 10, top, 20, h, face);                                  /* front face */
    rect(x + 4, top, 6, h, shade565(face, 0.78f));                   /* shaded side */
    rect(x - 10, top, 2, h, shade565(face, 1.25f));                  /* lit edge */
    for (int r = 0; r < 3; r++)
        for (int c = 0; c < 3; c++)
            rect_outline(x - 9 + c * 6 + (r & 1) * 3, top + 3 + r * 5, 6, 5, shade565(face, 0.7f));
    ellipse(x, y + 2, 10, 2, shade565(face, 0.85f));                 /* rounded foot */
    if (lvl >= 2) {                                                  /* steel bands */
        uint16_t band = lvl >= 3 ? RGB(220, 170, 40) : RGB(150, 160, 175);
        rect(x - 10, top + 2, 20, 2, band);
        rect(x - 10, y - 1, 20, 2, band);
        rect(x - 10, top + 2, 2, 2, lvl >= 3 ? RGB(255, 230, 120) : RGB(210, 220, 230));
        for (int k = -6; k <= 6; k += 6) pset(x + k, top + 3, RGB(60, 60, 70));
    }
    ellipse(x, top, 10, 4, lvl >= 3 ? RGB(200, 160, 50) : lvl >= 2 ? RGB(150, 156, 168) : RGB(150, 146, 156));   /* top slab */
    ellipse(x, top - 1, 8, 3, lvl >= 3 ? RGB(240, 200, 80) : lvl >= 2 ? RGB(186, 192, 204) : RGB(176, 172, 182));
    if (lvl >= 2) {                                                  /* pennant / banner on a pole */
        uint16_t flag = lvl >= 3 ? RGB(200, 30, 40) : RGB(50, 110, 220);
        thick_line(x - 9.5f, top - 1, x - 9.5f, top - 13, 1, RGB(90, 70, 50));
        float wv = sinf(game_time * 4 + x) * 1.5f;
        tri(x - 9, top - 13, x - 1, top - 11 + wv, x - 9, top - 8, flag);
        if (lvl >= 3) disc_f(x - 9.5f, top - 13.5f, 1, RGB(255, 220, 60));
    }
    if (lvl >= 3) {                                                  /* gems */
        float g = 0.5f + 0.5f * sinf(game_time * 3 + x * 0.1f);
        uint16_t gem = lerp565(RGB(180, 20, 60), RGB(255, 120, 160), g);
        disc_f(x - 4, top + 8, 1.3f, gem);
        disc_f(x + 2, top + 8, 1.3f, gem);
    }
    for (int i = 0; i < lvl; i++) disc_f(x - 4 + i * 4 + 0.5f, y - 1.5f, 1.2f, RGB(255, 220, 60));
}

static void draw_drone_sprite(float x, float y, float spin, bool firing, float ang)
{
    int cx = (int)x, cy = (int)y;
    for (int k = 0; k < 4; k++) {
        float a = PI / 4 + k * PI / 2;
        float ex = x + cosf(a) * 7, ey = y + sinf(a) * 5;
        thick_line(x, y, ex, ey, 2, RGB(50, 56, 64));
        float r = 4;
        float sp = spin * 3 + k;
        line((int)(ex - cosf(sp) * r), (int)(ey - sinf(sp) * r * 0.5f), (int)(ex + cosf(sp) * r), (int)(ey + sinf(sp) * r * 0.5f), RGB(200, 210, 220));
        pset((int)ex, (int)ey, RGB(30, 30, 30));
    }
    disc(cx, cy, 4, RGB(70, 84, 96));
    disc(cx - 1, cy - 1, 2, RGB(120, 140, 156));
    pset(cx + 2, cy - 2, ((int)(spin * 2) & 1) ? RGB(255, 60, 40) : RGB(120, 20, 10));
    if (firing) disc((int)(x + cosf(ang) * 6), (int)(y + sinf(ang) * 6), 2, RGB(255, 200, 60));
}

static void draw_tower(tower_t *t)
{
    int x = (int)t->x, y = (int)t->y;
    if (t->build_anim > 0) {
        draw_base(x, y, 0);
        int h = (int)(12 * (1 - t->build_anim / 0.6f));
        rect(x - 6, y - 8 - RAISE - h, 12, h, RGB(160, 120, 70));
        for (int i = 0; i < 3; i++) particle(x + rndr(-8, 8), y - 4, rndr(-10, 10), rndr(-20, -5), 0.3f, RGB(200, 180, 140), 1, false);
        return;
    }
    draw_base(x, y, t->lvl);
    float a = t->angle, ca = cosf(a), sa = sinf(a);
    int hx = x, hy = y - 11 - RAISE;
    if (oc_active) disc_blend(x, hy, 10, RGB(255, 170, 40));        /* overcharge glow */
    if (t->slow_t > 0) disc_blend(x, hy, 8, RGB(170, 220, 255));   /* frozen by a yeti */
    if (t->type != T_DRONE && t->lvl >= 2) {                        /* armoured collar under the head */
        ellipse_f(hx + 0.5f, hy + 3.5f, 8.5f, 3.5f, t->lvl >= 3 ? RGB(170, 130, 40) : RGB(90, 96, 108));
        ellipse_f(hx + 0.5f, hy + 3, 7.5f, 2.6f, t->lvl >= 3 ? RGB(230, 190, 70) : RGB(140, 148, 162));
    }
    switch (t->type) {
    case T_WALL: {
        /* a stack of blocks and a little crane arm pointing at its wall */
        uint16_t c = t->lvl >= 3 ? RGB(150, 150, 170) : t->lvl == 2 ? RGB(170, 150, 120) : RGB(160, 130, 90);
        rect(hx - 6, hy - 2, 12, 6, shade565(c, 0.7f));
        rect(hx - 5, hy - 6, 5, 4, c);
        rect(hx + 1, hy - 6, 5, 4, shade565(c, 1.15f));
        rect(hx - 2, hy - 10, 5, 4, c);
        thick_line(hx + 2, hy - 10, hx + 9, hy - 14, 1.2f, RGB(230, 180, 40));
        line(hx + 9, hy - 14, hx + 9, hy - 9, RGB(60, 60, 60));
        if (t->wall_s > 0 && !t->wall_on) {
            float k = 1 - t->wall_t / WALL_DOWN;
            rect(hx - 7, hy + 5, 14, 2, RGB(40, 30, 20));
            rect(hx - 7, hy + 5, (int)(14 * k + 0.5f), 2, RGB(120, 200, 255));
        }
        break;
    }
    case T_DRONE: {
        /* landing pad with an H; the drone sits on it while idle or refuelling */
        ellipse(hx, hy + 3, 9, 4, RGB(60, 66, 74));
        rect(hx - 4, hy + 1, 1, 5, RGB(255, 220, 60));
        rect(hx + 3, hy + 1, 1, 5, RGB(255, 220, 60));
        rect(hx - 4, hy + 3, 8, 1, RGB(255, 220, 60));
        if (t->dstate == D_PAD || t->dstate == D_REFUEL) draw_drone_sprite(hx, hy - 1, 0, false, 0);
        if (t->dstate == D_REFUEL) {
            float k = 1.0f - t->dtimer / drone_refuel(t);
            int n = (int)(24 * k);
            for (int i = 0; i < 24; i++) {
                float aa = -PI / 2 + i * PI / 12;
                pset((int)(hx + cosf(aa) * 13), (int)(hy + sinf(aa) * 9), i < n ? RGB(80, 220, 255) : RGB(40, 60, 80));
            }
        }
        break;
    }
    case T_GUN: {
        disc(hx, hy, 6, RGB(60, 70, 60));
        disc(hx - 1, hy - 1, 4, RGB(90, 105, 90));
        float px = -sa * 2, py = ca * 2;
        float bl = 11 + t->lvl;                                     /* longer barrels per level */
        thick_line(hx + px, hy + py, hx + px + ca * bl, hy + py + sa * bl, 2, RGB(30, 30, 30));
        thick_line(hx - px, hy - py, hx - px + ca * bl, hy - py + sa * bl, 2, RGB(30, 30, 30));
        if (t->lvl >= 2) thick_line(hx, hy, hx + ca * (bl + 1), hy + sa * (bl + 1), 2, RGB(45, 45, 50));   /* third barrel */
        if (t->lvl >= 3) { disc_f(hx + ca * 4 + 0.5f, hy + sa * 4 + 0.5f, 2.2f, RGB(200, 160, 40)); }   /* gold ammo drum */
        if (t->fire_vis > 0) {
            disc((int)(hx + ca * 13), (int)(hy + sa * 13), 3, RGB(255, 240, 120));
            if (t->target >= 0 && en[t->target].alive)
                line((int)(hx + ca * 13), (int)(hy + sa * 13), (int)en[t->target].x, (int)en[t->target].y - 5, RGB(255, 250, 180));
        }
        break;
    }
    case T_SAW: {
        float r = TDEF[T_SAW].range * lvl_range(t->lvl) * 0.45f;
        float bx = hx + ca * r * 0.5f, by = hy + 4 + sa * r * 0.35f;
        thick_line(hx, hy, bx, by, 3, RGB(110, 80, 50));
        disc(hx, hy, 4, RGB(90, 70, 50));
        disc((int)bx, (int)by, 7, t->lvl >= 3 ? RGB(230, 190, 80) : t->lvl >= 2 ? RGB(205, 215, 230) : RGB(190, 195, 205));
        for (int k = 0; k < 8; k++) {
            float ta = t->spin + k * PI / 4;
            tri(bx + cosf(ta) * 6, by + sinf(ta) * 6, bx + cosf(ta + 0.3f) * 9, by + sinf(ta + 0.3f) * 9,
                bx + cosf(ta + 0.55f) * 6, by + sinf(ta + 0.55f) * 6, RGB(220, 225, 235));
        }
        disc((int)bx, (int)by, 2, RGB(80, 80, 90));
        break;
    }
    case T_FLAME: {
        rect(hx - 5, hy - 6, 10, 10, RGB(170, 40, 30));
        rect(hx - 5, hy - 6, 3, 10, RGB(210, 70, 50));
        rect(hx - 5, hy - 2, 10, 1, RGB(60, 60, 60));
        for (int k = 1; k < t->lvl; k++) {                          /* extra fuel tanks */
            rect(hx - 9 + (k - 1) * 15, hy - 5, 3, 8, t->lvl >= 3 ? RGB(220, 170, 40) : RGB(120, 120, 130));
            rect(hx - 9 + (k - 1) * 15, hy - 5, 1, 8, WHITE);
        }
        thick_line(hx, hy, hx + ca * 10, hy + sa * 10, 3, RGB(70, 70, 75));
        if (t->fire_vis > 0) disc((int)(hx + ca * 11), (int)(hy + sa * 11), 2, RGB(255, 200, 60));
        break;
    }
    case T_BOMB: {
        float recoil = t->fire_vis > 0 ? 2 : 0;
        float bx = hx + ca * (7 - recoil), by = hy - 3 + sa * (5 - recoil) - 3;
        thick_line(hx, hy, bx, by, 7 + t->lvl, t->lvl >= 3 ? RGB(70, 56, 30) : RGB(40, 40, 48));
        disc((int)bx, (int)by, 3 + t->lvl / 2 + 1, RGB(25, 25, 30));
        if (t->lvl >= 2) ring((int)bx, (int)by, 4 + t->lvl / 2, t->lvl >= 3 ? RGB(230, 190, 60) : RGB(150, 150, 160));
        disc((int)bx, (int)by, 2, BLACK);
        disc(hx, hy + 1, 5, RGB(110, 80, 50));
        disc(hx - 1, hy, 3, RGB(140, 105, 70));
        break;
    }
    case T_LASER: {
        float glow = 0.5f + 0.5f * sinf(game_time * 6);
        rect(hx - 2, hy - 2, 4, 8, RGB(90, 90, 110));
        uint16_t cc = lerp565(RGB(60, 140, 255), RGB(160, 240, 255), glow);
        float cs = 1.0f + 0.2f * (t->lvl - 1);                      /* crystal grows with level */
        tri(hx, hy - 6 - 8 * cs, hx - 5 * cs, hy - 6, hx + 5 * cs, hy - 6, cc);
        if (t->lvl >= 3) disc_blend(hx, hy - 9, 7, RGB(80, 180, 255));
        tri(hx, hy + 1, hx - 5, hy - 6, hx + 5, hy - 6, shade565(cc, 0.7f));
        pset(hx - 1, hy - 10, WHITE);
        if (t->fire_vis > 0 && t->target >= 0 && en[t->target].alive) {
            enemy_t *e = &en[t->target];
            float w = 1.5f + t->heat * 2.5f;
            thick_line(hx, hy - 8, e->x, e->y - 5, w + 2, RGB(40, 120, 255));
            thick_line(hx, hy - 8, e->x, e->y - 5, w, RGB(200, 250, 255));
            disc((int)e->x, (int)e->y - 5, (int)(2 + t->heat * 2), WHITE);
        }
        break;
    }
    case T_ROCKET: {
        float px = -sa * 3, py = ca * 3;
        thick_line(hx + px, hy + py, hx + px + ca * 10, hy + py + sa * 10, 4, RGB(80, 100, 60));
        thick_line(hx - px, hy - py, hx - px + ca * 10, hy - py + sa * 10, 4, RGB(80, 100, 60));
        if (t->lvl >= 2) thick_line(hx, hy, hx + ca * 12, hy + sa * 12, 4, t->lvl >= 3 ? RGB(150, 120, 50) : RGB(95, 115, 70));
        disc(hx, hy, 5, RGB(100, 120, 75));
        disc((int)(hx + px + ca * 10), (int)(hy + py + sa * 10), 1, RGB(230, 60, 40));
        disc((int)(hx - px + ca * 10), (int)(hy - py + sa * 10), 1, RGB(230, 60, 40));
        break;
    }
    }
}

/* ======================================================================================
 *  Drawing: enemies
 * ==================================================================================== */
static void legs(int x, int y, float anim, uint16_t c, int h)
{
    int sw = (int)(sinf(anim) * 2);
    rect(x - 2 + sw, y - h, 2, h, c);
    rect(x + 1 - sw, y - h, 2, h, c);
}

static void draw_enemy(enemy_t *e)
{
    int x = (int)e->x, y = (int)e->y;
    int d = e->dir;
    bool fl = e->flash > 0;
#define C(col) (fl ? WHITE : (col))
    switch (e->type) {
    case E_GOBLIN: {   /* green imp: big ears, leather vest, rusty dagger */
        float bob = fabsf(sinf(e->anim)) * 0.8f;
        ellipse_blend_f(x + 0.5f, y + 1.2f, 5.5f, 1.8f, BLACK);
        legs(x, y, e->anim, C(RGB(70, 50, 30)), 3);
        rect(x - 3, y - 8, 6, 5, C(RGB(120, 70, 30)));
        rect(x - 3, y - 8, 2, 5, C(RGB(160, 100, 50)));
        rect(x - 3, y - 4, 6, 1, C(RGB(60, 40, 20)));                       /* belt */
        float hy = y - 11 - bob;
        tri(x - 2.5f, hy - 1, x - 8, hy - 4, x - 3, hy + 1.5f, C(RGB(90, 160, 60)));
        tri(x + 2.5f, hy - 1, x + 8, hy - 4, x + 3, hy + 1.5f, C(RGB(90, 160, 60)));
        disc_f(x + 0.5f, hy + 0.5f, 3.4f, C(RGB(110, 190, 70)));
        disc_f(x - 0.3f, hy - 0.4f, 2.0f, C(RGB(140, 215, 95)));             /* lit cheek */
        disc_f(x + d * 1.2f + 0.5f, hy, 0.9f, RGB(255, 230, 60));           /* eye */
        pset_f(x + d * 1.2f + 0.5f, hy, RGB(140, 0, 0));
        thick_line(x + d * 3.5f, y - 8, x + d * 5.5f, y - 3, 1.2f, C(RGB(190, 190, 200)));
        pset_f(x + d * 3.4f, y - 8.2f, C(RGB(120, 80, 40)));
        break;
    }
    case E_SKELETON: {   /* bones with rib shading, glowing eye sockets, bone club */
        ellipse_blend_f(x + 0.5f, y + 1.2f, 5.5f, 1.8f, BLACK);
        legs(x, y, e->anim, C(RGB(220, 220, 210)), 4);
        rect(x - 3, y - 10, 6, 6, C(RGB(70, 66, 60)));                       /* dark torso cavity */
        for (int r = 0; r < 3; r++) thick_line(x - 3, y - 9.5f + r * 2, x + 3, y - 9.5f + r * 2, 1, C(RGB(230, 228, 218)));
        rect(x, y - 10, 1, 6, C(RGB(240, 240, 230)));                         /* spine */
        disc_f(x + 0.5f, y - 12.8f, 3.4f, C(RGB(240, 240, 230)));
        ellipse_f(x + 0.5f, y - 10.6f, 2.2f, 1.0f, C(RGB(215, 215, 205)));    /* jaw */
        float g = 0.6f + 0.4f * sinf(game_time * 6 + x);
        uint16_t eye = lerp565(RGB(60, 120, 255), RGB(160, 230, 255), g);
        disc_f(x - 0.7f + d, y - 13, 0.9f, eye);
        disc_f(x + 1.7f + d, y - 13, 0.9f, eye);
        thick_line(x + d * 4, y - 13, x + d * 4, y - 4, 1.3f, C(RGB(225, 220, 200)));
        disc_f(x + d * 4 + 0.5f, y - 13.5f, 1.5f, C(RGB(235, 230, 210)));
        break;
    }
    case E_WOLF: {   /* grey dire wolf with mane, snout and bushy tail */
        ellipse_blend_f(x + 0.5f, y + 1.2f, 8, 2, BLACK);
        float sw = sinf(e->anim * 1.5f) * 2;
        thick_line(x - 4 + sw, y - 4, x - 4 + sw * 1.4f, y, 1.6f, C(RGB(80, 80, 90)));
        thick_line(x + 4 - sw, y - 4, x + 4 - sw * 1.4f, y, 1.6f, C(RGB(80, 80, 90)));
        thick_line(x - d * 6, y - 6, x - d * 11, y - 9 + sw * 0.5f, 3, C(RGB(110, 110, 122)));   /* tail */
        ellipse_f(x + 0.5f, y - 5, 7, 3.2f, C(RGB(115, 115, 128)));
        ellipse_f(x + 0.5f, y - 6, 6, 1.8f, C(RGB(150, 150, 162)));         /* back highlight */
        ellipse_f(x + d * 4 + 0.5f, y - 6.5f, 3.5f, 3.2f, C(RGB(100, 100, 112)));   /* mane */
        disc_f(x + d * 7 + 0.5f, y - 7.5f, 2.8f, C(RGB(135, 135, 148)));
        ellipse_f(x + d * 9.5f + 0.5f, y - 6.5f, 2.2f, 1.3f, C(RGB(150, 150, 160)));   /* snout */
        pset_f(x + d * 11.3f, y - 6.8f, BLACK);
        tri(x + d * 6, y - 9, x + d * 6.5f, y - 13, x + d * 8, y - 9.5f, C(RGB(100, 100, 112)));
        disc_f(x + d * 8 + 0.5f, y - 8.3f, 0.8f, RGB(255, 210, 0));
        break;
    }
    case E_BAT: {   /* membrane wings with finger bones, fangs */
        float fy = y - 14 + sinf(e->anim * 2) * 2;
        ellipse_blend_f(x + 0.5f, y + 1, 4, 1.2f, BLACK);
        float wing = sinf(e->anim * 6) * 5;
        tri(x, fy, x - 10, fy - 3 - wing, x - 6, fy + 3, C(RGB(100, 50, 130)));
        tri(x, fy, x + 10, fy - 3 - wing, x + 6, fy + 3, C(RGB(100, 50, 130)));
        thick_line(x, fy, x - 10, fy - 3 - wing, 0.8f, C(RGB(60, 30, 80)));
        thick_line(x, fy, x + 10, fy - 3 - wing, 0.8f, C(RGB(60, 30, 80)));
        disc_f(x + 0.5f, fy + 0.5f, 3.2f, C(RGB(75, 38, 95)));
        disc_f(x, fy - 0.3f, 1.8f, C(RGB(110, 60, 135)));
        tri(x - 2, fy - 2, x - 3, fy - 5, x - 0.5f, fy - 2.5f, C(RGB(75, 38, 95)));    /* ears */
        tri(x + 3, fy - 2, x + 4, fy - 5, x + 1.5f, fy - 2.5f, C(RGB(75, 38, 95)));
        disc_f(x - 0.6f, fy - 0.5f, 0.8f, RGB(255, 60, 60));
        disc_f(x + 1.6f, fy - 0.5f, 0.8f, RGB(255, 60, 60));
        pset_f(x, fy + 2, WHITE); pset_f(x + 1, fy + 2, WHITE);
        break;
    }
    case E_ORC: {   /* broad orc: shoulder pads, tusks, cleaver */
        ellipse_blend_f(x + 0.5f, y + 1.5f, 7.5f, 2.6f, BLACK);
        legs(x, y, e->anim, C(RGB(70, 60, 40)), 4);
        rect(x - 5, y - 12, 10, 8, C(RGB(100, 72, 45)));
        rect(x - 5, y - 12, 3, 8, C(RGB(130, 96, 60)));
        rect(x - 5, y - 6, 10, 2, C(RGB(60, 44, 28)));                       /* belt */
        disc_f(x - 4.5f, y - 11.5f, 2.6f, C(RGB(120, 120, 130)));           /* shoulder pads */
        disc_f(x + 5.5f, y - 11.5f, 2.6f, C(RGB(120, 120, 130)));
        pset_f(x - 5, y - 12.5f, C(RGB(200, 200, 210)));
        disc_f(x + 0.5f, y - 15, 4.2f, C(RGB(70, 140, 60)));
        disc_f(x - 0.5f, y - 16, 2.6f, C(RGB(96, 170, 80)));
        rect(x - 3, y - 17, 7, 1, C(RGB(40, 80, 34)));                       /* brow */
        disc_f(x + d * 1.3f + 0.5f, y - 15.8f, 0.8f, RGB(255, 40, 40));
        pset_f(x + d * 2.2f, y - 13, WHITE);                                 /* tusks */
        pset_f(x - d * 0.4f, y - 13, WHITE);
        thick_line(x + d * 5, y - 14, x + d * 8, y - 4, 2, C(RGB(110, 80, 50)));
        tri(x + d * 6, y - 16, x + d * 11.5f, y - 15, x + d * 7, y - 10.5f, C(RGB(190, 190, 200)));
        thick_line(x + d * 6.5f, y - 15.5f, x + d * 11, y - 14.8f, 0.7f, C(RGB(240, 240, 250)));
        break;
    }
    case E_KNIGHT: {   /* plate armour with plume, heater shield with crest, longsword */
        ellipse_blend_f(x + 0.5f, y + 1.2f, 6.5f, 2.2f, BLACK);
        legs(x, y, e->anim, C(RGB(140, 140, 155)), 4);
        rect(x - 4, y - 12, 8, 8, C(RGB(165, 168, 182)));
        rect(x - 4, y - 12, 2, 8, C(RGB(215, 218, 230)));
        rect(x + 2, y - 12, 2, 8, C(RGB(130, 132, 146)));
        rect(x - 4, y - 7, 8, 1, C(RGB(110, 112, 126)));
        disc_f(x + 0.5f, y - 14.8f, 4.2f, C(RGB(180, 183, 196)));
        disc_f(x - 0.6f, y - 16, 2.2f, C(RGB(225, 228, 238)));
        thick_line(x - 3 + d, y - 15, x + 3 + d, y - 15, 1, BLACK);         /* visor slit */
        float pw = sinf(e->anim * 0.8f) * 1.2f;
        thick_line(x, y - 19, x - d * 4, y - 22 + pw, 2, C(RGB(220, 40, 40)));   /* plume */
        disc_f(x - d * 4 + 0.5f, y - 22 + pw, 1.4f, C(RGB(240, 70, 60)));
        /* shield */
        float sx = x - d * 6;
        tri(sx - 3, y - 12, sx + 3, y - 12, sx, y - 3, C(RGB(40, 70, 170)));
        rect((int)sx - 3, y - 13, 6, 4, C(RGB(40, 70, 170)));
        thick_line(sx, y - 12, sx, y - 5, 1, C(RGB(240, 210, 60)));
        thick_line(sx - 2, y - 10, sx + 2, y - 10, 1, C(RGB(240, 210, 60)));
        /* sword */
        thick_line(x + d * 5, y - 7, x + d * 5, y - 19, 1.2f, C(RGB(225, 228, 240)));
        thick_line(x + d * 3.5f, y - 8, x + d * 6.5f, y - 8, 1, C(RGB(200, 160, 50)));
        break;
    }
    case E_OGRE: {
        ellipse_blend(x, y + 2, 16, 5, BLACK);
        int sw = (int)(sinf(e->anim) * 3);
        rect(x - 7 + sw, y - 10, 6, 10, C(RGB(110, 90, 60)));
        rect(x + 2 - sw, y - 10, 6, 10, C(RGB(110, 90, 60)));
        ellipse(x, y - 20, 13, 12, C(RGB(190, 150, 110)));
        rect(x - 12, y - 14, 24, 5, C(RGB(120, 70, 40)));
        disc(x + d * 2, y - 34, 7, C(RGB(200, 160, 120)));
        pset(x + d * 4, y - 35, BLACK);
        pset(x + d * 1, y - 35, BLACK);
        /* crown */
        rect(x - 5 + d * 2, y - 42, 11, 3, C(RGB(255, 210, 40)));
        for (int i = 0; i < 3; i++) tri(x - 5 + d * 2 + i * 5, y - 42, x - 3 + d * 2 + i * 5, y - 46, x - 1 + d * 2 + i * 5, y - 42, C(RGB(255, 210, 40)));
        /* club */
        thick_line(x + d * 12, y - 22, x + d * 18, y - 40, 5, C(RGB(110, 75, 40)));
        disc(x + d * 18, y - 40, 5, C(RGB(120, 85, 50)));
        break;
    }
    case E_DRAGON: {
        float fy = y - 26 + sinf(e->anim) * 3;
        ellipse_blend(x, y + 2, 18, 5, BLACK);
        float wing = sinf(e->anim * 2.5f) * 10;
        tri(x - 4, fy - 4, x - 28, fy - 16 - wing, x - 14, fy + 6, C(RGB(200, 195, 180)));
        tri(x + 4, fy - 4, x + 28, fy - 16 - wing, x + 14, fy + 6, C(RGB(200, 195, 180)));
        for (int i = 0; i < 3; i++) {
            line(x - 4, (int)fy - 4, x - 28 + i * 6, (int)(fy - 16 - wing + i * 7), C(RGB(120, 110, 100)));
            line(x + 4, (int)fy - 4, x + 28 - i * 6, (int)(fy - 16 - wing + i * 7), C(RGB(120, 110, 100)));
        }
        ellipse(x, (int)fy, 10, 6, C(RGB(225, 220, 205)));
        for (int i = -6; i <= 6; i += 3) rect(x + i, (int)fy - 2, 1, 5, C(RGB(150, 145, 130)));
        thick_line(x - d * 9, fy + 2, x - d * 20, fy + 8, 3, C(RGB(210, 205, 190)));
        disc(x + d * 12, (int)fy - 6, 5, C(RGB(235, 230, 215)));
        tri(x + d * 14, fy - 9, x + d * 22, fy - 4, x + d * 14, fy - 3, C(RGB(235, 230, 215)));
        pset(x + d * 13, (int)fy - 7, RGB(80, 255, 120));
        pset(x + d * 14, (int)fy - 7, RGB(80, 255, 120));
        break;
    }
    case E_LORD: {
        ellipse_blend(x, y + 2, 14, 4, BLACK);
        float bob = sinf(e->anim * 0.7f) * 2;
        tri(x - 13, y, x + 13, y, x, y - 30 + bob, C(RGB(70, 30, 110)));
        tri(x - 9, y, x + 9, y, x, y - 26 + bob, C(RGB(100, 50, 150)));
        disc(x, (int)(y - 32 + bob), 6, C(RGB(40, 20, 60)));
        disc(x - 2 + d, (int)(y - 33 + bob), 1, RGB(255, 60, 200));
        disc(x + 2 + d, (int)(y - 33 + bob), 1, RGB(255, 60, 200));
        tri(x - 7, y - 36 + bob, x - 3, y - 44 + bob, x, y - 37 + bob, C(RGB(60, 30, 90)));
        tri(x + 7, y - 36 + bob, x + 3, y - 44 + bob, x, y - 37 + bob, C(RGB(60, 30, 90)));
        rect(x + d * 12, (int)(y - 34 + bob), 2, 34, C(RGB(90, 70, 50)));
        disc_blend(x + d * 13, (int)(y - 36 + bob), 6, RGB(200, 80, 255));
        disc(x + d * 13, (int)(y - 36 + bob), 3, RGB(240, 180, 255));
        break;
    }
    case E_MAGMA: {   /* hulking rock body with glowing cracks */
        ellipse_blend(x, y + 2, 13, 4, BLACK);
        int sw = (int)(sinf(e->anim) * 2);
        rect(x - 7 + sw, y - 8, 5, 8, C(RGB(70, 50, 45)));
        rect(x + 2 - sw, y - 8, 5, 8, C(RGB(70, 50, 45)));
        ellipse(x, y - 17, 11, 10, C(RGB(84, 60, 52)));
        ellipse(x - 2, y - 19, 7, 6, C(RGB(104, 76, 64)));
        float glow = 0.5f + 0.5f * sinf(game_time * 5);
        uint16_t lava = lerp565(RGB(255, 90, 10), RGB(255, 220, 60), glow);
        line(x - 6, y - 20, x - 1, y - 14, lava);
        line(x - 1, y - 14, x + 5, y - 18, lava);
        line(x + 2, y - 24, x + 4, y - 19, lava);
        disc(x + d * 3, y - 29, 5, C(RGB(90, 64, 54)));
        pset(x + d * 5, y - 30, RGB(255, 200, 40));
        pset(x + d * 2, y - 30, RGB(255, 200, 40));
        disc(x - d * 12, y - 16, 4, C(RGB(84, 60, 52)));
        disc(x + d * 12, y - 14, 4, C(RGB(84, 60, 52)));
        break;
    }
    case E_YETI: {   /* white fur, blue face, icy horns */
        ellipse_blend(x, y + 2, 12, 4, BLACK);
        int sw = (int)(sinf(e->anim) * 2);
        rect(x - 6 + sw, y - 8, 5, 8, C(RGB(210, 220, 230)));
        rect(x + 1 - sw, y - 8, 5, 8, C(RGB(210, 220, 230)));
        ellipse(x, y - 17, 11, 11, C(RGB(236, 242, 248)));
        ellipse(x + d * 2, y - 15, 6, 6, C(RGB(200, 212, 226)));
        disc(x + d * 3, y - 28, 6, C(RGB(240, 245, 250)));
        disc(x + d * 5, y - 27, 3, C(RGB(110, 150, 200)));
        pset(x + d * 5, y - 28, BLACK);
        tri(x - 3, y - 32, x - 7, y - 39, x - 1, y - 33, C(RGB(170, 220, 255)));
        tri(x + 5, y - 32, x + 9, y - 39, x + 3, y - 33, C(RGB(170, 220, 255)));
        rect(x - d * 12, y - 20, 4, 12, C(RGB(225, 232, 240)));
        rect(x + d * 10, y - 20, 4, 12, C(RGB(225, 232, 240)));
        if (e->summon_t < 0.8f) ring(x, y - 12, (int)(10 + (0.8f - e->summon_t) * 70), RGB(170, 220, 255));
        break;
    }
    case E_TREANT: {   /* walking tree with a mossy crown */
        ellipse_blend(x, y + 2, 13, 4, BLACK);
        int sw = (int)(sinf(e->anim) * 2);
        thick_line(x - 4, y - 10, x - 7 + sw, y, 3, C(RGB(90, 62, 38)));
        thick_line(x + 4, y - 10, x + 7 - sw, y, 3, C(RGB(90, 62, 38)));
        rect(x - 5, y - 26, 10, 18, C(RGB(110, 76, 46)));
        rect(x - 5, y - 26, 3, 18, C(RGB(132, 94, 58)));
        pset(x + d * 2, y - 20, RGB(255, 230, 80));
        pset(x + d * 2 + 2, y - 20, RGB(255, 230, 80));
        thick_line(x, y - 22, x - 13, y - 30, 2, C(RGB(100, 70, 42)));
        thick_line(x, y - 22, x + 13, y - 31, 2, C(RGB(100, 70, 42)));
        disc(x, y - 33, 10, C(RGB(36, 110, 44)));
        disc(x - 9, y - 30, 6, C(RGB(50, 136, 54)));
        disc(x + 9, y - 31, 6, C(RGB(50, 136, 54)));
        disc(x - 2, y - 37, 5, C(RGB(90, 176, 70)));
        pset(x - 5, y - 34, RGB(240, 80, 120));
        pset(x + 6, y - 32, RGB(240, 80, 120));
        if (e->fire_t < 3.0f) disc_blend(x, y - 30, 6, RGB(255, 120, 20));
        break;
    }
    case E_HARPY: {   /* storm bird-woman with lightning wings */
        float fy = y - 24 + sinf(e->anim * 1.5f) * 3;
        ellipse_blend(x, y + 2, 12, 3, BLACK);
        float wing = sinf(e->anim * 5) * 8;
        tri(x - 3, fy - 2, x - 22, fy - 10 - wing, x - 10, fy + 6, C(RGB(70, 80, 140)));
        tri(x + 3, fy - 2, x + 22, fy - 10 - wing, x + 10, fy + 6, C(RGB(70, 80, 140)));
        tri(x - 3, fy, x - 16, fy - 6 - wing, x - 8, fy + 4, C(RGB(110, 130, 200)));
        tri(x + 3, fy, x + 16, fy - 6 - wing, x + 8, fy + 4, C(RGB(110, 130, 200)));
        ellipse(x, (int)fy, 5, 7, C(RGB(150, 120, 170)));
        disc(x + d * 2, (int)fy - 9, 4, C(RGB(220, 190, 170)));
        rect(x - 4 + d * 2, (int)fy - 13, 8, 2, C(RGB(230, 230, 250)));
        pset(x + d * 3, (int)fy - 9, RGB(255, 255, 120));
        thick_line(x - 2, fy + 6, x - 4, fy + 11, 1, C(RGB(240, 200, 60)));
        thick_line(x + 2, fy + 6, x + 4, fy + 11, 1, C(RGB(240, 200, 60)));
        if (((int)(game_time * 6) % 5) == 0) line(x - 20, (int)(fy - 12 - wing), x - 14, (int)(fy - 4), RGB(255, 255, 160));
        break;
    }
    }
#undef C
    /* health bar */
    if (!is_big(e->type)) {
        int top = y - (e->type == E_BAT ? 22 : e->type == E_ORC || e->type == E_KNIGHT ? 24 : 19);
        int w = 12;
        float k = fmaxf(0, e->hp) / e->maxhp;
        if (OPT_HPBAR != 2 && (k < 0.999f || OPT_HPBAR == 1)) {   /* by default only once hurt: less clutter */
            rect(x - w / 2 - 1, top - 1, w + 2, 4, RGB(20, 10, 10));
            rect(x - w / 2, top, w, 2, RGB(70, 10, 10));
            rect(x - w / 2, top, (int)(w * k + 0.5f), 2, k > 0.5f ? RGB(80, 210, 60) : k > 0.25f ? RGB(240, 190, 40) : RGB(235, 50, 40));
        }
    }
}

/* ======================================================================================
 *  Drawing: frame
 * ==================================================================================== */
static int sel_spot = -1;        /* build menu open on this spot */
static int sel_tower = -1;       /* upgrade menu open for this tower */

static void draw_coin(int x, int y)
{
    disc(x, y, 4, RGB(200, 150, 20));
    disc(x, y, 3, RGB(255, 210, 50));
    rect(x - 1, y - 2, 1, 4, RGB(255, 245, 160));
}

static void draw_heart(int x, int y)
{
    disc(x - 2, y - 1, 2, RGB(230, 40, 50));
    disc(x + 2, y - 1, 2, RGB(230, 40, 50));
    tri(x - 4, y, x + 4, y, x, y + 4, RGB(230, 40, 50));
}

static void draw_icon(int type, int x, int y, bool dim)
{
    /* small turret glyph for menus (centre x,y) */
    tower_t t = { .used = true, .type = (uint8_t)type, .lvl = 0, .x = (float)x, .y = (float)y + 8, .angle = -0.6f, .target = -1 };
    draw_tower(&t);
    if (dim) rect_dark(x - 14, y - 14, 28, 26, 150);
}

static void quad(float cx, float cy, float ang, float hl, float hw, uint16_t c)
{
    float ca = cosf(ang), sa = sinf(ang);
    float ax = cx + ca * hl - sa * hw, ay = cy + sa * hl + ca * hw;
    float bx = cx + ca * hl + sa * hw, by = cy + sa * hl - ca * hw;
    float qx = cx - ca * hl + sa * hw, qy = cy - sa * hl - ca * hw;
    float dx = cx - ca * hl - sa * hw, dy = cy - sa * hl + ca * hw;
    tri(ax, ay, bx, by, qx, qy, c);
    tri(ax, ay, qx, qy, dx, dy, c);
}

static void draw_mech(const tank_t *k)
{
    bool fl = k->flash > 0;
    float x = k->x, y = k->y;
    float ph = k->walk * 0.35f;
    int fc = cosf(k->turret) >= 0 ? 1 : -1;
    uint16_t body = fl ? WHITE : RGB(110, 120, 136), dark = RGB(50, 54, 62), lite = RGB(160, 170, 186);
    ellipse_blend_f(x + 2, y + 2, 10, 4, BLACK);
    for (int l = -1; l <= 1; l += 2) {                                           /* two stomping legs */
        float sw = sinf(ph + (l > 0 ? PI : 0)) * 4, lift = fmaxf(0, cosf(ph + (l > 0 ? PI : 0))) * 2;
        float hx = x + l * 3, hy = y - 10, fx = x + l * 3 + sw, fy = y - lift;
        float kx = (hx + fx) / 2 - fc * 2, ky = (hy + fy) / 2;
        thick_line(hx, hy, kx, ky, 2.2f, dark);
        thick_line(kx, ky, fx, fy, 2.0f, dark);
        rect((int)fx - 2, (int)fy - 1, 5, 2, RGB(36, 38, 44));
    }
    rect((int)x - 6, (int)y - 19, 12, 9, body);                                 /* torso */
    rect((int)x - 6, (int)y - 19, 12, 2, lite);
    rect((int)x + (fc > 0 ? 0 : -5), (int)y - 17, 5, 3, RGB(120, 220, 255));    /* cockpit glass */
    float tc = cosf(k->turret), ts = sinf(k->turret);
    for (int g = -1; g <= 1; g += 2) {                                           /* twin machine guns */
        float gx = x + g * 6, gy = y - 14;
        thick_line(gx, gy, gx + tc * 9, gy + ts * 9, 1.6f, RGB(36, 40, 46));
        if (k->tracer > 0 && ((g > 0) == (k->mag & 1))) {
            disc_f(gx + tc * 10, gy + ts * 10, 1.6f, RGB(255, 230, 120));
            line((int)(gx + tc * 10), (int)(gy + ts * 10), (int)k->tx, (int)k->ty, RGB(255, 220, 120));
        }
    }
    rect((int)x - fc * 4 - 3, (int)y - 25, 6, 6, k->rk_cd <= 0 ? RGB(190, 60, 40) : RGB(120, 60, 50));   /* rocket pod */
    for (int q = 0; q < 2; q++) disc_f(x - fc * 4 - 1 + q * 2, y - 22, 0.8f, RGB(30, 30, 30));
    if (k->reload > 0) {                                                         /* reload bar */
        int w = (int)(12 * (1 - k->reload / MECH_RELOAD));
        rect((int)x - 6, (int)y - 30, 12, 1, RGB(40, 30, 20));
        rect((int)x - 6, (int)y - 30, w, 1, RGB(255, 200, 60));
    }
    int w = 16;
    rect((int)x - w / 2, (int)y - 28, w, 2, RGB(0, 40, 0));
    rect((int)x - w / 2, (int)y - 28, (int)(w * fmaxf(0, k->hp) / k->maxhp + 0.5f), 2, RGB(60, 220, 80));
}

static void draw_walls(void)
{
    for (int i = 0; i < MAX_TW; i++) {
        const tower_t *t = &tw[i];
        if (!t->used || t->type != T_WALL || t->wall_s <= 0) continue;
        float x, y, nx, ny;
        path_at(t->wall_s, &x, &y, &nx, &ny);
        float a = atan2f(ny, nx);
        if (t->wall_on) {
            uint16_t c = t->lvl >= 3 ? RGB(150, 150, 170) : t->lvl == 2 ? RGB(170, 150, 120) : RGB(160, 130, 90);
            quad(x, y - 1, a, 11, 2.6f, shade565(c, 0.6f));
            quad(x, y - 4, a, 11, 2.4f, c);
            quad(x, y - 6, a, 11, 1.4f, shade565(c, 1.25f));
            for (int k = -2; k <= 2; k++) disc_f(x + nx * k * 4.4f, y - 4 + ny * k * 4.4f, 0.6f, shade565(c, 0.5f));
            if (t->lvl >= 3) {
                for (int g = 0; g < 2; g++) {
                    float gx = x + nx * (g ? 6 : -6), gy = y - 8 + ny * (g ? 6 : -6);
                    float ca = cosf(t->wall_ga[g]), sa = sinf(t->wall_ga[g]);
                    disc_f(gx, gy, 2.2f, RGB(60, 66, 76));
                    thick_line(gx, gy, gx + ca * 5, gy + sa * 5, 1.2f, RGB(30, 32, 38));
                    disc_f(gx, gy - 0.5f, 1.0f, RGB(120, 130, 150));
                    if (t->wall_tr[g] > 0) {
                        disc_f(gx + ca * 6, gy + sa * 6, 1.3f, RGB(255, 230, 120));
                        line((int)(gx + ca * 6), (int)(gy + sa * 6), (int)t->wall_tx[g], (int)t->wall_ty[g], RGB(255, 220, 120));
                    }
                }
            }
            float f = fmaxf(0, t->wall_hp) / wall_maxhp(t->lvl);
            rect((int)x - 8, (int)y - 15, 16, 2, RGB(40, 20, 10));
            rect((int)x - 8, (int)y - 15, (int)(16 * f + 0.5f), 2, f > 0.35f ? RGB(220, 200, 90) : RGB(230, 90, 60));
        } else {
            for (int k = -2; k <= 2; k++) disc_f(x + nx * k * 4.2f + (k & 1), y - 1 + ny * k * 4.2f, 1.6f, RGB(110, 100, 86));   /* rubble */
            char b[12];
            sprintf(b, "%d", (int)t->wall_t + 1);
            text(x - text_width(b, 1) / 2, y - 12, b, 1, RGB(230, 220, 200));
        }
    }
}

static void draw_tank(const tank_t *k)
{
    if (k->mech) { draw_mech(k); return; }
    ellipse_blend_f(k->x, k->y - 2, TANK_GAS_R, TANK_GAS_R * 0.55f, RGB(110, 180, 60));   /* gas cloud */
    bool fl = k->flash > 0;
    float x = k->x, y = k->y, ca = cosf(k->ang), sa = sinf(k->ang);
    ellipse_blend_f(x + 3, y + 3, 12, 5, BLACK);
    quad(x, y - 2, k->ang, 11, 8, fl ? WHITE : RGB(40, 44, 32));                   /* track base */
    quad(x, y - 4, k->ang, 11, 8, fl ? WHITE : RGB(62, 66, 48));                   /* tracks */
    for (int w = -2; w <= 2; w++) {                                                 /* road wheels */
        disc_f(x + ca * w * 4 + sa * 6.5f, y - 4 + sa * w * 4 - ca * 6.5f, 1.3f, RGB(30, 32, 26));
        disc_f(x + ca * w * 4 - sa * 6.5f, y - 4 + sa * w * 4 + ca * 6.5f, 1.3f, RGB(30, 32, 26));
    }
    quad(x, y - 6, k->ang, 9, 5.5f, fl ? WHITE : RGB(80, 98, 56));                 /* hull */
    quad(x - 1, y - 7, k->ang, 7, 4, fl ? WHITE : RGB(100, 120, 70));             /* hull top (lit) */
    if (k->traps) {                                                                 /* trap launcher at the back */
        quad(x - ca * 8, y - 7 - sa * 8, k->ang, 2.5f, 4, RGB(120, 90, 40));
        disc_f(x - ca * 9, y - 8 - sa * 9, 1.2f, RGB(220, 200, 80));
    }
    float tc = cosf(k->turret), ts = sinf(k->turret);
    thick_line(x, y - 10, x + tc * 13, y - 10 + ts * 13, 2.2f, RGB(36, 40, 30));    /* cannon */
    disc_f(x + tc * 13, y - 10 + ts * 13, 1.4f, RGB(20, 20, 20));
    disc_f(x, y - 9, 5, RGB(70, 86, 50));                                          /* turret */
    disc_f(x - 0.8f, y - 10.2f, 4, RGB(108, 130, 76));
    disc_f(x - 2, y - 11.5f, 1.2f, RGB(200, 220, 160));
    int w = 16;
    rect((int)x - w / 2, (int)y - 20, w, 2, RGB(0, 40, 0));
    rect((int)x - w / 2, (int)y - 20, (int)(w * fmaxf(0, k->hp) / k->maxhp + 0.5f), 2, RGB(60, 220, 80));
}

static void draw_soldier(const soldier_t *q)
{
    float x = q->x, y = q->y;
    int d = (q->target >= 0 ? cosf(q->ang) : -1.0f) >= 0 ? 1 : -1;
    ellipse_blend_f(x + 0.5f, y + 1, 3.5f, 1.3f, BLACK);
    float sw = q->target >= 0 ? 0 : sinf(q->anim) * 1.5f;
    thick_line(x - 1, y - 3, x - 1 + sw, y, 1.2f, RGB(50, 60, 40));          /* legs */
    thick_line(x + 1, y - 3, x + 1 - sw, y, 1.2f, RGB(50, 60, 40));
    rect((int)x - 2, (int)y - 7, 4, 4, RGB(80, 100, 60));                      /* body */
    disc_f(x + 0.5f, y - 8.5f, 1.8f, RGB(230, 190, 150));                      /* face */
    ellipse_f(x + 0.5f, y - 9.5f, 2.4f, 1.4f, RGB(70, 90, 50));                /* helmet */
    float a = q->target >= 0 ? q->ang : (d > 0 ? 0 : PI);
    thick_line(x, y - 5.5f, x + cosf(a) * 6, y - 5.5f + sinf(a) * 6, 1.1f, RGB(30, 30, 30));   /* rifle */
    if (q->vis > 0) {
        disc_f(x + cosf(a) * 7, y - 5.5f + sinf(a) * 7, 1.3f, RGB(255, 230, 120));
        if (q->target >= 0 && en[q->target].alive)
            line((int)(x + cosf(a) * 7), (int)(y - 5.5f + sinf(a) * 7), (int)en[q->target].x, (int)en[q->target].y - 5, RGB(255, 240, 170));
    }
    if (q->reload > 0) {                                                        /* reload bar */
        float k = 1 - q->reload / SOLDIER_RELOAD;
        rect((int)x - 4, (int)y - 14, 8, 1, RGB(40, 40, 40));
        rect((int)x - 4, (int)y - 14, (int)(8 * k + 0.5f), 1, RGB(255, 200, 60));
    } else if (q->hp < q->maxhp) {
        rect((int)x - 4, (int)y - 14, 8, 1, RGB(60, 0, 0));
        rect((int)x - 4, (int)y - 14, (int)(8 * fmaxf(0, q->hp) / q->maxhp + 0.5f), 1, RGB(60, 220, 80));
    }
}

static void draw_trap_icon(float x, float y, int kind, bool armed)
{
    if (kind == 0) {                                                  /* bear trap: steel jaws */
        ellipse_blend_f(x + 1, y + 1, 5, 2, BLACK);
        ellipse_f(x, y, 5, 2.5f, RGB(90, 90, 100));
        ellipse_f(x, y, 3.5f, 1.6f, RGB(60, 50, 40));
        for (int t = -2; t <= 2; t++) { pset_f(x + t * 1.6f, y - 2.2f, RGB(220, 220, 230)); pset_f(x + t * 1.6f, y + 2.2f, RGB(220, 220, 230)); }
        disc_f(x, y, 0.9f, armed ? RGB(255, 210, 60) : RGB(120, 110, 90));
    } else {                                                          /* mine */
        float r = kind == 1 ? 3.5f : 4.5f;
        ellipse_blend_f(x + 1, y + 1, r + 1, r * 0.5f + 0.5f, BLACK);
        ellipse_f(x, y, r, r * 0.6f, kind == 1 ? RGB(70, 76, 60) : RGB(90, 60, 50));
        ellipse_f(x - 0.5f, y - 0.6f, r * 0.7f, r * 0.4f, kind == 1 ? RGB(100, 110, 84) : RGB(130, 84, 70));
        disc_f(x, y - 1, 0.9f, armed && ((int)(game_time * 3) & 1) ? RGB(255, 50, 40) : RGB(110, 40, 30));
    }
}

static void draw_traps(void)
{
    for (int i = 0; i < TRAP_MAX; i++) {
        const trap_t *t = &traps[i];
        if (!t->alive) continue;
        if (t->kind == 0 && t->snap > 0) {                           /* snapped shut */
            ellipse_f(t->x, t->y, 4, 1.5f, RGB(120, 120, 130));
            thick_line(t->x - 4, t->y - 1, t->x + 4, t->y - 1, 1, RGB(210, 210, 220));
            continue;
        }
        draw_trap_icon(t->x, t->y, t->kind, t->arm <= 0);
    }
}

#define TM_W 160
#define TM_H 42
static void tent_menu_rect(int *x, int *y)
{
    int mx = tent_x - TM_W / 2, my = tent_y - 36 - TM_H - 2;
    if (my < 26) my = tent_y + 8;
    if (mx < 2) mx = 2;
    if (mx + TM_W > SCR_W - 2) mx = SCR_W - 2 - TM_W;
    *x = mx; *y = my;
}

static void draw_world(void)
{
    blit(bg);
    draw_traps();
    draw_walls();
    for (int i = 0; i < TANK_MAX; i++) if (tanks[i].alive) draw_tank(&tanks[i]);
    for (int i = 0; i < SOLDIER_MAX; i++) if (soldiers[i].alive) draw_soldier(&soldiers[i]);

    /* depth sort towers and enemies together */
    int order[MAX_EN + MAX_TW], n = 0;
    float keys[MAX_EN + MAX_TW];
    for (int i = 0; i < MAX_TW; i++) if (tw[i].used) { order[n] = 1000 + i; keys[n++] = tw[i].y; }
    for (int i = 0; i < MAX_EN; i++) if (en[i].alive) { order[n] = i; keys[n++] = en[i].y + (EDEF[en[i].type].flying ? 40 : 0); }
    for (int i = 1; i < n; i++) {
        int o = order[i]; float k = keys[i]; int j = i - 1;
        while (j >= 0 && keys[j] > k) { order[j + 1] = order[j]; keys[j + 1] = keys[j]; j--; }
        order[j + 1] = o; keys[j + 1] = k;
    }
    for (int i = 0; i < n; i++) {
        if (order[i] >= 1000) draw_tower(&tw[order[i] - 1000]);
        else draw_enemy(&en[order[i]]);
    }

    /* airborne drones with their shadow and fuel bar */
    for (int i = 0; i < MAX_TW; i++) {
        tower_t *t = &tw[i];
        if (!t->used || t->type != T_DRONE || t->dstate == D_PAD || t->dstate == D_REFUEL || t->build_anim > 0) continue;
        ellipse_blend((int)t->dx, (int)t->dy + 2, 6, 2, BLACK);
        float y = t->dy - t->alt;
        draw_drone_sprite(t->dx, y, game_time * 8, t->fire_vis > 0, t->angle);
        if (t->fire_vis > 0 && t->target >= 0 && en[t->target].alive)
            line((int)t->dx, (int)y, (int)en[t->target].x, (int)en[t->target].y - 5, RGB(255, 180, 60));
        if (t->dstate == D_PATROL) {
            float k = t->fuel / drone_flight(t);
            rect((int)t->dx - 7, (int)y + 7, 14, 2, RGB(40, 30, 20));
            rect((int)t->dx - 7, (int)y + 7, (int)(14 * k + 0.5f), 2, k > 0.25f ? RGB(80, 220, 255) : RGB(255, 120, 40));
        }
    }

    /* tent: deploy button with price / cooldown; tapping opens the tank / tank+traps menu */
    if (tent_menu) {
        int mx, my;
        tent_menu_rect(&mx, &my);
        round_rect(mx, my, TM_W, TM_H, 5, RGB(70, 45, 25));
        round_rect(mx + 2, my + 2, TM_W - 4, TM_H - 4, 4, RGB(240, 222, 180));
        const char *lbl[3] = { "TANK", "+TRAPS", "MECH" };
        int cost[3] = { TANK_COST, TANK_COST + TANK_TRAPS_COST, MECH_COST };
        for (int o = 0; o < 3; o++) {
            int bx = mx + 4 + o * 52, by = my + 4;
            bool ok = credits >= cost[o] && tank_cool <= 0 && tanks_alive() < TANK_MAX;
            round_rect(bx, by, 48, 34, 4, ok ? RGB(60, 120, 50) : RGB(120, 110, 100));
            text_center(bx + 24, by + 6, lbl[o], 1, WHITE);
            if (o == 0) {
                quad(bx + 24, by + 17, 0, 7, 4, RGB(62, 66, 48));
                quad(bx + 24, by + 16, 0, 5, 3, RGB(100, 120, 70));
                thick_line(bx + 24, by + 15, bx + 33, by + 15, 1.5f, RGB(36, 40, 30));
            } else if (o == 1) draw_trap_icon(bx + 24, by + 17, sv.trap_lvl, true);
            else {                                                                     /* little mech */
                thick_line(bx + 21, by + 18, bx + 19, by + 22, 1.4f, RGB(50, 54, 62));
                thick_line(bx + 27, by + 18, bx + 29, by + 22, 1.4f, RGB(50, 54, 62));
                rect(bx + 19, by + 12, 10, 7, RGB(110, 120, 136));
                rect(bx + 21, by + 13, 4, 2, RGB(120, 220, 255));
                rect(bx + 29, by + 14, 5, 2, RGB(40, 44, 50));
                rect(bx + 17, by + 10, 4, 4, RGB(170, 60, 40));
            }
            char b[12];
            sprintf(b, "%d", cost[o]);
            text_center(bx + 24, by + 24, b, 1, ok ? RGB(255, 230, 120) : RGB(220, 210, 200));
        }
    }
    {
        bool ready = tank_cool <= 0 && credits >= TANK_COST && tanks_alive() < TANK_MAX;
        int bx = tent_x, by = tent_y - 34;
        round_rect(bx - 15, by - 1, 30, 10, 3, ready ? RGB(40, 120, 50) : RGB(70, 60, 50));
        char b[12];
        if (tank_cool > 0) sprintf(b, "%d", (int)tank_cool + 1);
        else sprintf(b, "%d", TANK_COST);
        text(bx - text_width(b, 1) / 2, by + 1, b, 1, ready ? WHITE : RGB(190, 180, 170));
    }

    /* projectiles */
    for (int i = 0; i < MAX_PR; i++) {
        proj_t *p = &pr[i];
        if (!p->alive) continue;
        if (p->type == P_SHELL) {
            disc_f(p->x, p->y, 1.6f, RGB(255, 220, 120));
            disc_f(p->x, p->y, 0.9f, WHITE);
        } else if (p->type == P_BOMB) {
            float k = p->t / p->dur;
            ellipse_blend((int)(p->sx + (p->tx - p->sx) * k), (int)(p->sy + (p->ty - p->sy) * k) + 10, 3, 1, BLACK);
            disc((int)p->x, (int)p->y, 3, RGB(30, 30, 35));
            pset((int)p->x - 1, (int)p->y - 1, RGB(120, 120, 130));
        } else {
            float a = atan2f(p->vy, p->vx);
            thick_line(p->x - cosf(a) * 4, p->y - sinf(a) * 4, p->x + cosf(a) * 2, p->y + sinf(a) * 2, 2, RGB(220, 220, 220));
            pset((int)(p->x - cosf(a) * 5), (int)(p->y - sinf(a) * 5), RGB(255, 160, 40));
        }
    }
    /* particles */
    for (int i = 0; i < npt; i++) {
        part_t *p = &pt[i];
        float k = p->life / p->max;
        uint16_t c = p->c;
        if (k < 0.4f) c = lerp565(RGB(80, 70, 70), c, k / 0.4f);
        if (p->size <= 1) pset((int)p->x, (int)p->y, c);
        else disc((int)p->x, (int)p->y, p->size - 1 + (k > 0.6f), c);
    }
    for (int i = 0; i < MAX_FT; i++) if (ft[i].life > 0) text_shadow((int)ft[i].x - text_width(ft[i].txt, 1) / 2, (int)ft[i].y, ft[i].txt, 1, ft[i].c);

    /* range circle for the selected tower */
    if (sel_tower >= 0) {
        tower_t *t = &tw[sel_tower];
        ring((int)t->x, (int)t->y - 6 - RAISE, (int)(TDEF[t->type].range * lvl_range(t->lvl)), WHITE);
    }
}

/* boss bar target: an alive boss first, else a semi-boss */
static int find_boss(void)
{
    int semi = -1;
    for (int i = 0; i < MAX_EN; i++) {
        if (!en[i].alive) continue;
        if (EDEF[en[i].type].boss) return i;
        if (EDEF[en[i].type].semi && semi < 0) semi = i;
    }
    return semi;
}

static void draw_hud(void)
{
    char b[32];
    /* wooden top bar like a plank */
    round_rect(110, 0, 180, 18, 4, RGB(90, 55, 30));
    rect(112, 1, 176, 1, RGB(140, 95, 55));
    draw_coin(122, 9);
    sprintf(b, "%d", credits);
    text_shadow(129, 6, b, 1, RGB(255, 220, 60));
    sprintf(b, "WAVE %d/%d", wave, nwaves);
    text_shadow(176, 6, b, 1, WHITE);
    draw_heart(250, 8);
    sprintf(b, "%d", lives);
    text_shadow(257, 6, b, 1, RGB(255, 120, 120));

    /* pause + speed */
    round_rect(SCR_W - 24, 2, 22, 18, 4, RGB(90, 55, 30));
    rect(SCR_W - 17, 6, 3, 10, WHITE);
    rect(SCR_W - 12, 6, 3, 10, WHITE);
    round_rect(SCR_W - 50, 2, 24, 18, 4, speed_mult > 1 ? RGB(200, 120, 30) : RGB(90, 55, 30));
    text_shadow(SCR_W - 45, 7, speed_mult > 1 ? "X2" : "X1", 1, WHITE);

    /* back to menu */
    round_rect(2, 2, 22, 18, 4, RGB(90, 55, 30));
    text_shadow(10, 7, "<", 1, WHITE);

    /* next wave / start */
    if (!wave_active && wave < nwaves) {
        bool first = wave_timer < 0;
        int pulse = (int)(sinf(game_time * 5) * 2);
        round_rect(4, SCR_H - 26, 92, 22, 6, first ? RGB(40, 160, 60) : RGB(160, 110, 30));
        if (first) text_shadow(18 + pulse, SCR_H - 19, "START WAVE", 1, WHITE);
        else {
            sprintf(b, "NEXT %d +%d", (int)wave_timer + 1, (int)(wave_timer * 3));
            text_shadow(10, SCR_H - 19, b, 1, WHITE);
        }
    }

    /* overcharge badge (left of the plank) */
    if (wave > 0) {
        float left = oc_seconds_left();
        if (oc_active) {
            float pulse = 0.5f + 0.5f * sinf(game_time * 8);
            round_rect(28, 2, 80, 18, 4, lerp565(RGB(180, 100, 10), RGB(255, 170, 40), pulse));
            sprintf(b, "OC+20%% %d", (int)left + 1);
            text_shadow(33, 7, b, 1, WHITE);
        } else {
            round_rect(28, 2, 80, 18, 4, RGB(70, 50, 30));
            sprintf(b, "OC IN %d", (int)left + 1);
            text_shadow(36, 7, b, 1, left < 5 ? RGB(255, 200, 80) : RGB(200, 180, 150));
        }
    }

    /* boss bar */
    int boss_idx = find_boss();
    if (boss_idx >= 0) {
        enemy_t *e = &en[boss_idx];
        rect(100, 24, 200, 8, RGB(40, 0, 0));
        rect(100, 24, (int)(200 * fmaxf(0, e->hp) / e->maxhp), 8, RGB(200, 30, 50));
        rect_outline(99, 23, 202, 10, RGB(255, 220, 60));
        text_center(SCR_W / 2, 35, EDEF[e->type].name, 1, RGB(255, 220, 60));
    }

    if (banner_t > 0) {
        int y = 96;
        rect_dark(0, y - 6, SCR_W, 26, 120);
        text_center(SCR_W / 2, y, banner, 2, RGB(255, 230, 120));
    }
}

/* build menu: 7 buttons in a 4x2 panel near the spot */
/* build and upgrade menus: large centred panels with names (easy to hit on the touchscreen) */
#define BM_COLS 4
#define BM_CW 52
#define BM_CH 56
#define BM_W (4 + BM_COLS * (BM_CW + 2) + 2)
#define BM_H (18 + 2 * (BM_CH + 2) + 4)
#define BM_X ((SCR_W - BM_W) / 2)
#define BM_Y ((SCR_H - BM_H) / 2 + 6)
static const char *TW_SHORT[T_COUNT] = { "M.GUN", "SAW", "FLAMER", "BOMB", "LASER", "ROCKET", "DRONE", "WALL" };

static void build_cell(int i, int *bx, int *by)
{
    *bx = BM_X + 4 + (i % BM_COLS) * (BM_CW + 2);
    *by = BM_Y + 18 + (i / BM_COLS) * (BM_CH + 2);
}

static void draw_build_menu(void)
{
    ring(spots[sel_spot].x, spots[sel_spot].y, 12, WHITE);
    rect_dark(0, 0, SCR_W, SCR_H, 70);
    round_rect(BM_X, BM_Y, BM_W, BM_H, 7, RGB(70, 45, 25));
    round_rect(BM_X + 2, BM_Y + 2, BM_W - 4, BM_H - 4, 6, RGB(110, 75, 45));
    text_shadow(BM_X + 8, BM_Y + 6, "BUILD A TURRET", 1, RGB(255, 230, 150));
    text_shadow(BM_X + BM_W - 14, BM_Y + 6, "X", 1, WHITE);
    for (int i = 0; i < T_COUNT; i++) {
        int bx, by;
        build_cell(i, &bx, &by);
        bool locked = !sv.tw_unlocked[i] && i != T_WALL;
        bool afford = credits >= TDEF[i].cost;
        round_rect(bx, by, BM_CW, BM_CH, 5, locked ? RGB(50, 40, 35) : afford ? RGB(160, 118, 76) : RGB(90, 70, 55));
        round_rect(bx + 2, by + 2, BM_CW - 4, 30, 4, locked ? RGB(40, 32, 28) : RGB(200, 170, 120));
        if (!locked) draw_icon(i, bx + BM_CW / 2, by + 17, !afford);
        else text_center(bx + BM_CW / 2, by + 13, "?", 2, RGB(150, 150, 150));
        text_center(bx + BM_CW / 2, by + 35, TW_SHORT[i], 1, locked ? RGB(140, 140, 140) : WHITE);
        char b[16];
        if (locked) strcpy(b, "LOCKED");
        else sprintf(b, "%d", TDEF[i].cost);
        text_center(bx + BM_CW / 2, by + 45, b, 1, locked ? RGB(120, 120, 120) : afford ? RGB(255, 220, 60) : RGB(230, 100, 90));
    }
}

#define UM_W 190
#define UM_H 116
#define UM_X ((SCR_W - UM_W) / 2)
#define UM_Y ((SCR_H - UM_H) / 2 + 6)
static void draw_upgrade_menu(void)
{
    tower_t *t = &tw[sel_tower];
    const tdef_t *d = &TDEF[t->type];
    ring((int)t->x, (int)t->y - 6 - RAISE, (int)(d->range * lvl_range(t->lvl)), WHITE);
    round_rect(UM_X, UM_Y, UM_W, UM_H, 7, RGB(70, 45, 25));
    round_rect(UM_X + 2, UM_Y + 2, UM_W - 4, UM_H - 4, 6, RGB(110, 75, 45));
    round_rect(UM_X + 6, UM_Y + 6, 38, 38, 5, RGB(200, 170, 120));
    draw_icon(t->type, UM_X + 25, UM_Y + 24, false);
    text_shadow(UM_X + 50, UM_Y + 8, d->name, 1, WHITE);
    text_shadow(UM_X + UM_W - 14, UM_Y + 8, "X", 1, WHITE);
    for (int k = 0; k < 3; k++)
        round_rect(UM_X + 50 + k * 16, UM_Y + 20, 13, 6, 2, k < t->lvl ? RGB(255, 210, 50) : RGB(60, 45, 30));
    char b[40];
    float dm = d->dmg * rank_mult(t->type);
    if (t->lvl < 3) sprintf(b, "DMG %d > %d", (int)(dm * lvl_dmg(t->lvl) + 0.5f), (int)(dm * lvl_dmg(t->lvl + 1) + 0.5f));
    else sprintf(b, "DMG %d", (int)(dm * lvl_dmg(t->lvl) + 0.5f));
    text(UM_X + 50, UM_Y + 30, b, 1, RGB(255, 240, 210));
    if (t->lvl < 3) sprintf(b, "RANGE %d > %d", (int)(d->range * lvl_range(t->lvl)), (int)(d->range * lvl_range(t->lvl + 1)));
    else sprintf(b, "RANGE %d", (int)(d->range * lvl_range(t->lvl)));
    text(UM_X + 50, UM_Y + 40, b, 1, RGB(255, 240, 210));
    if (t->lvl < 3) {
        int c = upgrade_cost(t->type, t->lvl);
        bool ok = credits >= c;
        round_rect(UM_X + 6, UM_Y + 52, UM_W - 12, 26, 5, ok ? RGB(40, 150, 60) : RGB(80, 80, 80));
        sprintf(b, "UPGRADE TO LEVEL %d  %d", t->lvl + 1, c);
        text_center(UM_X + UM_W / 2 - 6, UM_Y + 61, b, 1, ok ? WHITE : RGB(180, 180, 180));
        draw_coin(UM_X + UM_W - 18, UM_Y + 65);
    } else {
        round_rect(UM_X + 6, UM_Y + 52, UM_W - 12, 26, 5, RGB(90, 70, 30));
        text_center(UM_X + UM_W / 2, UM_Y + 61, "MAX LEVEL", 1, RGB(255, 220, 60));
    }
    round_rect(UM_X + 6, UM_Y + 83, UM_W - 12, 26, 5, RGB(170, 50, 40));
    sprintf(b, "SELL  +%d", t->invested * 7 / 10);
    text_center(UM_X + UM_W / 2, UM_Y + 92, b, 1, WHITE);
}

/* ======================================================================================
 *  Input in the level
 * ==================================================================================== */
enum { R_NONE, R_MENU };

static int level_input(void)
{
    int x, y;
    if (!tap(&x, &y)) return R_NONE;

    if (x >= SCR_W - 26 && y < 24) { paused = true; return R_NONE; }
    if (x >= SCR_W - 52 && x < SCR_W - 26 && y < 24) { speed_mult = speed_mult == 1 ? 2 : 1; snd_play(700, 700, 40, 0, 0.3f); return R_NONE; }
    if (x < 28 && y < 24) { paused = true; return R_NONE; }

    if (tent_menu) {
        int mx, my;
        tent_menu_rect(&mx, &my);
        tent_menu = false;
        for (int o = 0; o < 3; o++) {
            if (x < mx + 4 + o * 52 || x >= mx + 4 + o * 52 + 48 || y < my + 4 || y >= my + 38) continue;
            if (deploy_tank_manual(o)) return R_NONE;
            if (tanks_alive() >= TANK_MAX) show_banner("TANKS ALREADY OUT");
            else if (tank_cool > 0) show_banner("TANK RELOADING");
            else show_banner("NOT ENOUGH CREDITS");
            snd_play(200, 150, 120, 0, 0.4f);
            return R_NONE;
        }
        if (x >= mx && x < mx + TM_W && y >= my && y < my + TM_H) return R_NONE;
    }

    if (sel_spot >= 0) {
        if (x >= BM_X && x < BM_X + BM_W && y >= BM_Y && y < BM_Y + BM_H) {
            int col = (x - BM_X - 4) / (BM_CW + 2), row = (y - BM_Y - 18) / (BM_CH + 2);
            int i = row * BM_COLS + col;
            if (y >= BM_Y + 18 && col >= 0 && col < BM_COLS && row >= 0 && row < 2 && i < T_COUNT) {
                if (!sv.tw_unlocked[i] && i != T_WALL) { show_banner("UNLOCK IN THE ARMORY"); snd_play(200, 150, 120, 0, 0.4f); }
                else if (credits < TDEF[i].cost) { show_banner("NOT ENOUGH CREDITS"); snd_play(200, 150, 120, 0, 0.4f); }
                else {
                    for (int k = 0; k < MAX_TW; k++) {
                        if (tw[k].used) continue;
                        tower_t *t = &tw[k];
                        memset(t, 0, sizeof(*t));
                        t->used = true;
                        t->type = (uint8_t)i;
                        t->lvl = 1;
                        t->spot = sel_spot;
                        t->x = spots[sel_spot].x;
                        t->y = spots[sel_spot].y + 2;
                        t->target = -1;
                        t->angle = PI / 2;
                        t->invested = TDEF[i].cost;
                        t->build_anim = 0.6f;
                        credits -= TDEF[i].cost;
                        spot_tower[sel_spot] = k;
                        snd_play(300, 500, 150, 0.3f, 0.5f);
                        break;
                    }
                }
            }
            sel_spot = -1;
            return R_NONE;
        }
        sel_spot = -1;
    }
    if (sel_tower >= 0) {
        tower_t *t = &tw[sel_tower];
        if (x >= UM_X && x < UM_X + UM_W && y >= UM_Y && y < UM_Y + UM_H) {
            if (y < UM_Y + 50) return R_NONE;                       /* info area */
            if (y < UM_Y + 80 && t->lvl < 3) {
                int c = upgrade_cost(t->type, t->lvl);
                if (credits >= c) {
                    credits -= c;
                    t->invested += c;
                    t->lvl++;
                    t->build_anim = 0.4f;
                    snd_play(400, 1000, 250, 0, 0.5f);
                } else {
                    show_banner("NOT ENOUGH CREDITS");
                }
            } else if (y >= UM_Y + 81) {
                credits += t->invested * 7 / 10;
                spot_tower[t->spot] = -1;
                t->used = false;
                for (int k = 0; k < 10; k++) particle(t->x, t->y - 6, rndr(-30, 30), rndr(-40, 0), 0.5f, RGB(200, 180, 140), 2, true);
                snd_play(600, 300, 150, 0.3f, 0.4f);
            }
            sel_tower = -1;
            return R_NONE;
        }
        sel_tower = -1;
    }

    if (!wave_active && wave < nwaves && x < 100 && y > SCR_H - 30) {
        begin_next_wave(wave_timer > 0);
        return R_NONE;
    }

    /* command tent (and its price tag above it): choose tank or tank + traps */
    if (abs(x - tent_x) < 16 && y > tent_y - 36 && y < tent_y + 6) {
        tent_menu = true;
        sel_spot = sel_tower = -1;
        snd_play(900, 900, 30, 0, 0.3f);
        return R_NONE;
    }

    for (int i = 0; i < nspots; i++) {
        int dx = x - spots[i].x, dy = y - spots[i].y + 6;
        if (dx * dx + dy * dy < 16 * 16) {
            if (spot_tower[i] >= 0) sel_tower = spot_tower[i];
            else sel_spot = i;
            snd_play(900, 900, 30, 0, 0.3f);
            return R_NONE;
        }
    }
    return R_NONE;
}

/* ======================================================================================
 *  Menus
 * ==================================================================================== */
static const pt_t CLASSIC_NODES[12] = {
    {40,190},{90,160},{60,115},{110,72},{170,96},{210,150},{260,190},{300,140},{260,92},{300,50},{350,84},{360,150},
};

/* node position of level l on its region page */
static pt_t node_pos(int l)
{
    int r = level_region(l);
    if (r == 0) return CLASSIC_NODES[l];
    int i = l - REGIONS[r].first;
    int row = i / 6, col = i % 6;
    if (row & 1) col = 5 - col;                     /* serpentine */
    pt_t p = { (int16_t)(52 + col * 59), (int16_t)(66 + row * 56) };
    return p;
}

static const uint16_t PARCH[NREGIONS][2] = {
    { RGB(232, 210, 160), RGB(170, 130, 80) },
    { RGB(222, 232, 240), RGB(130, 150, 176) },
    { RGB(200, 222, 160), RGB(90, 120, 60) },
    { RGB(240, 214, 160), RGB(190, 130, 70) },
};

static void parchment(int region)
{
    for (int ny = 0; ny < g_gh; ny++) {
        for (int nx = 0; nx < g_gw; nx++) {
            int x = nx / g_gs, y = ny / g_gs;
            uint32_t h = hash2(nx / 3, ny / 3);
            float vig = ((x - 200) * (x - 200)) / 60000.0f + ((y - 120) * (y - 120)) / 30000.0f;
            uint16_t c = lerp565(PARCH[region][0], PARCH[region][1], vig * 0.6f);
            if ((h & 7) == 0) c = shade565(c, 0.95f);
            g_scr[ny * g_gw + nx] = c;
        }
    }
}

static void draw_gold(int x, int y)
{
    char b[16];
    draw_coin(x, y + 3);
    sprintf(b, "%ld GOLD", (long)sv.gold);
    text_shadow(x + 8, y, b, 1, RGB(255, 220, 60));
}

static void draw_star(int x, int y, bool on)
{
    uint16_t c = on ? RGB(255, 210, 40) : RGB(120, 100, 70);
    tri(x, y - 4, x - 4, y + 3, x + 4, y + 3, c);
    tri(x, y + 5, x - 4, y - 1, x + 4, y - 1, c);
}

/* returns level index to play, -1 = back to desktop, -2 = armory */
static uint16_t *menu_bg;
static int menu_region = -1;    /* region drawn into menu_bg */
static int page = -1;           /* region shown on the world map */

static void render_menu_bg(int region)
{
    uint16_t *s = g_scr;
    g_scr = menu_bg;
    parchment(region);
    const region_t *rg = &REGIONS[region];
    for (int i = rg->first; i < rg->first + rg->count - 1; i++) {
        pt_t a = node_pos(i), b = node_pos(i + 1);
        for (int k = 0; k < 10; k += 2) {
            float t = k / 10.0f;
            disc((int)(a.x + (b.x - a.x) * t), (int)(a.y + (b.y - a.y) * t), 1, RGB(130, 90, 50));
        }
    }
    /* map doodles: trees / mountains / pines / palms per region */
    for (int i = 0; i < 26; i++) {
        int x = (int)(hash2(i, 1 + region) % 340) + 30, y = (int)(hash2(i, 2 + region) % 160) + 40;
        bool near = false;
        for (int k = rg->first; k < rg->first + rg->count; k++) { pt_t p = node_pos(k); if (abs(p.x - x) < 24 && abs(p.y - y) < 26) near = true; }
        if (near) continue;
        if (i & 1) { tri(x - 8, y + 6, x + 8, y + 6, x, y - 8, region == 3 ? RGB(200, 150, 90) : RGB(150, 120, 90)); tri(x - 3, y - 3, x + 3, y - 3, x, y - 8, region == 3 ? RGB(230, 190, 120) : RGB(240, 240, 240)); }
        else if (region == 1) { tri(x - 5, y + 4, x + 5, y + 4, x, y - 8, RGB(40, 90, 80)); rect(x - 1, y + 4, 2, 3, RGB(110, 80, 50)); }
        else if (region == 3) { rect(x - 1, y - 6, 3, 10, RGB(60, 130, 70)); rect(x - 4, y - 3, 3, 2, RGB(60, 130, 70)); }
        else { disc(x, y, 5, region == 2 ? RGB(40, 110, 50) : RGB(90, 130, 60)); rect(x - 1, y + 4, 2, 4, RGB(110, 80, 50)); }
    }
    g_scr = s;
    menu_region = region;
}

static bool region_open(int r) { return sv.unlocked >= REGIONS[r].first; }

static void options_screen(void)
{
    static const char *HPB[3] = { "WHEN HURT", "ALWAYS", "OFF" };
    static const char *BRK[3] = { "12 SEC", "6 SEC", "3 SEC" };
    while (true) {
        input_update();
        blit(menu_bg);
        rect_dark(0, 0, SCR_W, SCR_H, 150);
        text_center(SCR_W / 2, 8, "OPTIONS", 2, RGB(255, 220, 120));
        const char *lab[6] = { "DIFFICULTY", "SOUND EFFECTS", "START SPEED", "FIRST WAVE", "ENEMY HEALTH BARS", "BREAK BETWEEN WAVES" };
        const char *val[6] = {
            TIERS[sv.difficulty].name, (sv.opt_flags & 1) ? "OFF" : "ON", (sv.opt_flags & 2) ? "X2" : "X1",
            (sv.opt_flags & 4) ? "AUTO (5 SEC)" : "TAP START", HPB[sv.opt_vals & 3], BRK[(sv.opt_vals >> 2) & 3] };
        for (int i = 0; i < 6; i++) {
            int y = 32 + i * 29;
            round_rect(40, y, 320, 25, 6, RGB(60, 40, 25));
            text(52, y + 9, lab[i], 1, RGB(240, 225, 200));
            round_rect(232, y + 3, 120, 19, 6, RGB(150, 95, 40));
            text_center(292, y + 9, val[i], 1, WHITE);
            if (!tap_in(40, y, 320, 25)) continue;
            switch (i) {
            case 0: sv.difficulty = (uint8_t)((sv.difficulty + 1) % 3); break;
            case 1: sv.opt_flags ^= 1; break;
            case 2: sv.opt_flags ^= 2; break;
            case 3: sv.opt_flags ^= 4; break;
            case 4: sv.opt_vals = (uint8_t)((sv.opt_vals & ~3) | (((sv.opt_vals & 3) + 1) % 3)); break;
            case 5: sv.opt_vals = (uint8_t)((sv.opt_vals & ~12) | (((((sv.opt_vals >> 2) & 3) + 1) % 3) << 2)); break;
            }
            save_store();
            snd_play(700, 900, 60, 0, 0.4f);
        }
        text_center(SCR_W / 2, 210, "TAP A ROW TO CHANGE IT", 1, RGB(200, 180, 150));
        round_rect(SCR_W / 2 - 40, 220, 80, 18, 6, RGB(90, 55, 30));
        text_center(SCR_W / 2, 225, "DONE", 1, WHITE);
        plat_present();
        if (tap_in(SCR_W / 2 - 60, 214, 120, 26) || tap_in(0, 0, 60, 30)) return;
    }
}

static int level_select(void)
{
    if (!menu_bg) menu_bg = malloc(SCR_W * SCR_H * 4 * 2);
    if (!menu_bg) return -1;
    if (page < 0) page = level_region(sv.unlocked);
    while (true) {
        if (menu_region != page) render_menu_bg(page);
        input_update();
        blit(menu_bg);
        const region_t *rg = &REGIONS[page];
        text_center(SCR_W / 2, 6, "IRON BASTION", 2, RGB(120, 40, 20));
        char b[40];
        snprintf(b, sizeof(b), "%s  %d-%d", rg->name, rg->first + 1, rg->first + rg->count);
        text_center(SCR_W / 2, 24, b, 1, RGB(90, 50, 20));
        draw_gold(10, 226);
        for (int i = rg->first; i < rg->first + rg->count; i++) {
            pt_t p = node_pos(i);
            int x = p.x, y = p.y;
            bool open = i <= sv.unlocked;
            int kind = level_kind(i);
            bool boss = kind == LK_BOSS, semi = kind == LK_SEMI;
            uint16_t c1 = boss ? RGB(170, 30, 30) : semi ? RGB(150, 80, 20) : RGB(60, 110, 200);
            uint16_t c2 = boss ? RGB(220, 60, 50) : semi ? RGB(230, 130, 40) : RGB(90, 150, 240);
            ellipse_blend(x + 2, y + 4, 11, 4, BLACK);
            disc(x, y, boss ? 11 : 9, open ? c1 : RGB(110, 100, 90));
            disc(x, y, boss ? 9 : 7, open ? c2 : RGB(140, 130, 120));
            sprintf(b, "%d", i + 1);
            text_center(x, y - 3, open ? b : "?", 1, WHITE);
            if (boss) text_center(x, y - 20, "BOSS", 1, RGB(160, 30, 20));
            else if (semi) text_center(x, y - 19, "MINI", 1, RGB(150, 70, 10));
            for (int s = 0; s < 3 && open; s++) draw_star(x - 8 + s * 8, y + 15, s < stars_get(i));
        }
        if (!region_open(page)) {
            rect_dark(0, 40, SCR_W, 160, 110);
            snprintf(b, sizeof(b), "BEAT LEVEL %d TO OPEN", rg->first);
            text_center(SCR_W / 2, 112, b, 2, WHITE);
        }
        /* region arrows */
        if (page > 0) { round_rect(4, 104, 22, 30, 5, RGB(90, 55, 30)); text_center(15, 115, "<", 1, WHITE); }
        if (page < NREGIONS - 1) { round_rect(SCR_W - 26, 104, 22, 30, 5, RGB(90, 55, 30)); text_center(SCR_W - 15, 115, ">", 1, WHITE); }
        /* difficulty */
        const tier_t *tr = &TIERS[sv.difficulty];
        uint16_t tc = sv.difficulty == 0 ? RGB(40, 130, 60) : sv.difficulty == 1 ? RGB(180, 110, 20) : RGB(170, 40, 40);
        round_rect(120, 211, 146, 27, 6, tc);
        text_center(193, 214, tr->name, 1, WHITE);
        snprintf(b, sizeof(b), "HP X%.2f  GOLD X%.2f", tr->hp, tr->gold);
        text_center(193, 226, b, 1, RGB(255, 240, 200));
        round_rect(SCR_W - 92, 204, 86, 30, 6, RGB(90, 55, 30));
        text_center(SCR_W - 49, 215, "ARMORY", 2, RGB(255, 220, 60));
        round_rect(4, 4, 50, 22, 6, RGB(90, 55, 30));
        text_center(29, 11, "< EXIT", 1, WHITE);
        round_rect(SCR_W - 66, 4, 62, 22, 6, RGB(90, 55, 30));
        text_center(SCR_W - 35, 11, "OPTIONS", 1, WHITE);
        plat_present();

        if (tap_in(0, 0, 60, 30)) return -1;
        if (tap_in(SCR_W - 70, 0, 70, 30)) { options_screen(); continue; }
        if (tap_in(SCR_W - 96, 200, 96, 40)) return -2;
        if (tap_in(116, 208, 154, 32)) { sv.difficulty = (uint8_t)((sv.difficulty + 1) % 3); save_store(); snd_play(700, 900, 60, 0, 0.4f); }
        if (page > 0 && tap_in(0, 96, 34, 46)) { page--; snd_play(500, 700, 60, 0, 0.3f); continue; }
        if (page < NREGIONS - 1 && tap_in(SCR_W - 34, 96, 34, 46)) { page++; snd_play(500, 700, 60, 0, 0.3f); continue; }
        for (int i = rg->first; i <= sv.unlocked && i < rg->first + rg->count; i++) {
            pt_t p = node_pos(i);
            if (tap_in(p.x - 14, p.y - 14, 28, 28)) { snd_play(600, 1200, 120, 0, 0.5f); return i; }
        }
    }
}

#define SEL_PERK T_ARMORY          /* 7..9 */
#define SEL_TANK (T_ARMORY + 3)    /* 10 */
#define SEL_TRAP (T_ARMORY + 4)    /* 11 */
static const char *TRAP_NAME[3] = { "BEAR TRAP", "LAND MINE", "WIDE MINE" };

static void card_pos(int sel, int *x, int *y, int *h)
{
    int col, row;
    if (sel < T_ARMORY) { col = sel % 4; row = sel / 4; }
    else if (sel < SEL_TANK) { col = sel - SEL_PERK; row = 2; }
    else if (sel == SEL_TANK) { col = 3; row = 1; }
    else { col = 3; row = 2; }
    *x = 8 + col * 49;
    *y = 26 + row * 62;
    *h = row == 2 ? 52 : 58;
}

static void draw_pips(int x, int y, int n, int max, uint16_t on)
{
    for (int r = 0; r < max; r++) rect(x + r * 7, y, 5, 3, r < n ? on : RGB(40, 40, 60));
}

static void armory(void)
{
    int sel = 0;
    while (true) {
        input_update();
        blit(menu_bg);
        rect_dark(0, 0, SCR_W, SCR_H, 60);
        text_center(SCR_W / 2, 6, "ARMORY", 2, RGB(255, 230, 150));
        draw_gold(SCR_W - 90, 8);

        for (int c = 0; c <= SEL_TRAP; c++) {
            int x, y, h;
            card_pos(c, &x, &y, &h);
            uint16_t face = c < T_ARMORY ? (sv.tw_unlocked[c] ? RGB(130, 95, 60) : RGB(80, 65, 50))
                          : c < SEL_TANK ? RGB(60, 70, 110) : RGB(70, 90, 60);
            round_rect(x, y, 46, h, 5, sel == c ? RGB(255, 220, 60) : RGB(70, 45, 25));
            round_rect(x + 2, y + 2, 42, h - 4, 4, face);
            char b[12];
            if (c < T_ARMORY) {
                bool own = sv.tw_unlocked[c];
                draw_icon(c, x + 23, y + 22, !own);
                if (own) { draw_pips(x + 13, y + 39, tw_rank(c), TW_RANK_MAX, RGB(255, 200, 60)); sprintf(b, "%dC", TDEF[c].cost); }
                else sprintf(b, "%dG", TDEF[c].unlock_gold);
                text_center(x + 23, y + 46, b, 1, own ? WHITE : RGB(255, 220, 60));
            } else if (c < SEL_TANK) {
                int p = c - SEL_PERK;
                uint16_t col = p == 0 ? RGB(255, 120, 60) : p == 1 ? RGB(255, 220, 60) : RGB(240, 80, 90);
                if (p == 0) { thick_line(x + 16, y + 24, x + 30, y + 10, 3, col); disc(x + 30, y + 10, 2, WHITE); }
                else if (p == 1) { draw_coin(x + 17, y + 16); draw_coin(x + 27, y + 14); draw_coin(x + 22, y + 20); }
                else draw_heart(x + 23, y + 15);
                draw_pips(x + 6, y + 30, sv.perk[p], PERK_MAX[p], col);
                if (sv.perk[p] < PERK_MAX[p]) sprintf(b, "%dG", perk_cost(p, sv.perk[p]));
                else strcpy(b, "MAX");
                text_center(x + 23, y + 38, b, 1, RGB(255, 220, 60));
            } else if (c == SEL_TANK) {
                tank_t demo = { .alive = true, .x = (float)x + 23, .y = (float)y + 30, .ang = 0, .turret = -0.3f, .hp = 1, .maxhp = 1 };
                draw_tank(&demo);
                draw_pips(x + 13, y + 39, sv.tank_lvl + 1, 3, RGB(120, 230, 90));
                text_center(x + 23, y + 46, "TANK", 1, WHITE);
            } else {
                draw_trap_icon(x + 23, y + 18, sv.trap_lvl, true);
                draw_pips(x + 13, y + 30, sv.trap_lvl + 1, 3, RGB(120, 230, 90));
                text_center(x + 23, y + 38, "TRAPS", 1, WHITE);
            }
        }

        /* details panel */
        int px = 206, py = 26;
        round_rect(px, py, 188, 176, 6, RGB(70, 45, 25));
        round_rect(px + 2, py + 2, 184, 172, 5, RGB(240, 222, 180));
        char b[48];
        bool can = false;
        int price = 0;
        const uint16_t ink = RGB(60, 40, 30), head = RGB(90, 40, 20), note = RGB(120, 60, 30);
        if (sel < T_ARMORY) {
            const tdef_t *d = &TDEF[sel];
            int rk = tw_rank(sel);
            text(px + 10, py + 10, d->name, 2, head);
            draw_icon(sel, px + 160, py + 30, false);
            sprintf(b, "BUILD COST  %d CREDITS", d->cost); text(px + 10, py + 52, b, 1, ink);
            sprintf(b, "RANGE       %d", (int)d->range); text(px + 10, py + 64, b, 1, ink);
            float dm = d->dmg * rank_mult(sel);
            if (d->rate > 0) sprintf(b, "DAMAGE      %d X %.1f/S", (int)(dm + 0.5f), d->rate);
            else sprintf(b, "DAMAGE      %d PER SEC", (int)(dm + 0.5f));
            text(px + 10, py + 76, b, 1, ink);
            if (d->splash > 0) { sprintf(b, "SPLASH      %d", (int)d->splash); text(px + 10, py + 88, b, 1, ink); }
            text(px + 10, py + 102, d->desc, 1, note);
            if (!sv.tw_unlocked[sel]) { can = sv.gold >= d->unlock_gold; price = d->unlock_gold; }
            else {
                sprintf(b, "WEAPON LEVEL %d / %d", rk + 1, TW_RANK_MAX + 1);
                text(px + 10, py + 116, b, 1, ink);
                text(px + 10, py + 126, "+15% DAMAGE PER LEVEL", 1, note);
                if (rk < TW_RANK_MAX) { price = rank_cost(sel, rk); can = sv.gold >= price; }
                else text(px + 10, py + 150, "MAX LEVEL", 2, RGB(40, 140, 60));
            }
        } else if (sel < SEL_TANK) {
            int p = sel - SEL_PERK;
            text(px + 10, py + 10, PERK_NAME[p], 2, head);
            text(px + 10, py + 40, PERK_DESC[p], 1, ink);
            text(px + 10, py + 52, "PER RANK. PERMANENT.", 1, ink);
            sprintf(b, "RANK %d / %d", sv.perk[p], PERK_MAX[p]);
            text(px + 10, py + 70, b, 1, ink);
            if (sv.perk[p] < PERK_MAX[p]) { price = perk_cost(p, sv.perk[p]); can = sv.gold >= price; }
            else text(px + 10, py + 150, "MAXED", 2, RGB(40, 140, 60));
        } else if (sel == SEL_TANK) {
            int lv = sv.tank_lvl;
            text(px + 10, py + 10, "TANK", 2, head);
            sprintf(b, "LEVEL %d / 3", lv + 1); text(px + 10, py + 34, b, 1, ink);
            sprintf(b, "ARMOR      %d HP", (int)(TANK_HP * tank_lvl_hp())); text(px + 10, py + 50, b, 1, ink);
            sprintf(b, "CANNON     %d X 1/S", (int)(TANK_GUN_DMG * tank_lvl_gun() + 0.5f)); text(px + 10, py + 62, b, 1, ink);
            sprintf(b, "COST       %d CREDITS", TANK_COST); text(px + 10, py + 74, b, 1, ink);
            sprintf(b, "+%d FOR THE TRAP LAUNCHER", TANK_TRAPS_COST); text(px + 10, py + 86, b, 1, ink);
            text(px + 10, py + 102, "TAP THE TENT IN A LEVEL.", 1, note);
            text(px + 10, py + 112, "DRIVES DOWN THE PATH AND", 1, note);
            text(px + 10, py + 122, "SHELLS ENEMIES IN RANGE.", 1, note);
            text(px + 10, py + 132, lv >= 2 ? "+4 RIFLEMEN (30 RDS, 4/S)" : "LEVEL 3: +4 RIFLEMEN", 1, lv >= 2 ? RGB(40, 130, 50) : note);
            if (lv < TANK_LVL_MAX) { price = TANK_LVL_COST[lv]; can = sv.gold >= price; }
            else text(px + 10, py + 150, "MAX LEVEL", 2, RGB(40, 140, 60));
        } else {
            int lv = sv.trap_lvl;
            text(px + 10, py + 10, TRAP_NAME[lv], 2, head);
            draw_trap_icon(px + 165, py + 18, lv, true);
            sprintf(b, "LEVEL %d / 3", lv + 1); text(px + 10, py + 34, b, 1, ink);
            if (lv == 0) {
                sprintf(b, "%d DAMAGE, ONE ENEMY", (int)TRAP_BEAR_DMG); text(px + 10, py + 50, b, 1, ink);
                text(px + 10, py + 62, "HOLDS IT FOR 1.2 S", 1, ink);
            } else {
                sprintf(b, "%d DAMAGE BLAST", (int)TRAP_MINE_DMG); text(px + 10, py + 50, b, 1, ink);
                sprintf(b, "RADIUS %d", (int)(lv == 1 ? TRAP_MINE_R : TRAP_MINE3_R)); text(px + 10, py + 62, b, 1, ink);
            }
            text(px + 10, py + 80, "A TANK WITH THE LAUNCHER", 1, note);
            text(px + 10, py + 90, "LAYS ONE EVERY FEW STEPS", 1, note);
            text(px + 10, py + 100, "FOR AS FAR AS IT DRIVES.", 1, note);
            if (lv < 2) {
                sprintf(b, "NEXT: %s", TRAP_NAME[lv + 1]); text(px + 10, py + 118, b, 1, ink);
                text(px + 10, py + 128, lv == 0 ? "80 DAMAGE BLAST" : "WIDER BLAST RADIUS", 1, ink);
                price = TRAP_LVL_COST[lv]; can = sv.gold >= price;
            } else text(px + 10, py + 150, "MAX LEVEL", 2, RGB(40, 140, 60));
        }
        if (price) {
            round_rect(px + 10, py + 140, 168, 26, 6, can ? RGB(40, 150, 60) : RGB(110, 110, 110));
            bool unlock = sel < T_ARMORY && !sv.tw_unlocked[sel];
            sprintf(b, unlock || (sel >= SEL_PERK && sel < SEL_TANK) ? "BUY  %d GOLD" : "UPGRADE  %d GOLD", price);
            text_center(px + 94, py + 149, b, 1, WHITE);
        }
        round_rect(8, 210, 70, 24, 6, RGB(90, 55, 30));
        text_center(43, 218, "< BACK", 1, WHITE);
        text(90, 212, "WIN LEVELS TO EARN GOLD.", 1, RGB(255, 240, 200));
        text(90, 224, "UNUSED CREDITS ARE BANKED.", 1, RGB(255, 240, 200));
        plat_present();

        if (tap_in(0, 204, 84, 36)) return;
        for (int c = 0; c <= SEL_TRAP; c++) {
            int x, y, h;
            card_pos(c, &x, &y, &h);
            if (tap_in(x, y, 46, h)) { sel = c; snd_play(900, 900, 30, 0, 0.3f); }
        }
        if (price && tap_in(px + 10, py + 140, 168, 26)) {
            if (!can) { snd_play(200, 150, 150, 0, 0.4f); continue; }
            sv.gold -= price;
            if (sel < T_ARMORY) {
                if (!sv.tw_unlocked[sel]) sv.tw_unlocked[sel] = 1;
                else tw_rank_set(sel, tw_rank(sel) + 1);
            } else if (sel < SEL_TANK) sv.perk[sel - SEL_PERK]++;
            else if (sel == SEL_TANK) sv.tank_lvl++;
            else sv.trap_lvl++;
            save_store();
            snd_play(500, 1500, 300, 0, 0.5f);
        }
    }
}

/* ======================================================================================
 *  Level loop
 * ==================================================================================== */
static void pause_overlay(void)
{
    rect_dark(0, 0, SCR_W, SCR_H, 140);
    text_center(SCR_W / 2, 50, "PAUSED", 3, WHITE);
    round_rect(140, 95, 120, 28, 6, RGB(40, 150, 60));
    text_center(200, 105, "RESUME", 2, WHITE);
    round_rect(140, 133, 120, 28, 6, RGB(160, 110, 30));
    text_center(200, 143, "RESTART", 2, WHITE);
    round_rect(140, 171, 120, 28, 6, RGB(170, 50, 40));
    text_center(200, 181, "QUIT", 2, WHITE);
}

/* returns true to play again / next, false to go to the menu */
static int banked;     /* credits moved to gold at the end of the last level */
static int result_screen(bool won, int stars, int gold)
{
    uint32_t t0 = plat_ms();
    while (true) {
        input_update();
        draw_world();
        rect_dark(0, 0, SCR_W, SCR_H, 120);
        round_rect(90, 30, 220, 180, 10, RGB(70, 45, 25));
        round_rect(93, 33, 214, 174, 8, RGB(240, 222, 180));
        text_center(SCR_W / 2, 44, won ? "VICTORY!" : "DEFEAT", 3, won ? RGB(40, 140, 60) : RGB(180, 40, 30));
        char b[32];
        if (won) {
            for (int s = 0; s < 3; s++) {
                int x = 160 + s * 40, y = 92;
                bool on = s < stars && plat_ms() - t0 > 300u + s * 300u;
                uint16_t c = on ? RGB(255, 210, 40) : RGB(150, 130, 100);
                tri(x, y - 14, x - 13, y + 9, x + 13, y + 9, c);
                tri(x, y + 15, x - 13, y - 5, x + 13, y - 5, c);
            }
            sprintf(b, "+%d GOLD", gold);
            text_center(SCR_W / 2, 122, b, 2, RGB(200, 140, 20));
            if (banked > 0) {
                snprintf(b, sizeof(b), "+%d FROM UNUSED CREDITS", banked);
                text_center(SCR_W / 2, 142, b, 1, RGB(90, 60, 30));
            }
        } else {
            text_center(SCR_W / 2, 90, "THE GATE HAS FALLEN", 1, RGB(90, 40, 20));
            sprintf(b, "REACHED WAVE %d OF %d", wave, nwaves);
            text_center(SCR_W / 2, 106, b, 1, RGB(90, 40, 20));
            sprintf(b, "+%d GOLD", gold);
            text_center(SCR_W / 2, 124, b, 2, RGB(200, 140, 20));
        }
        bool next = won && level + 1 < NLEVELS;
        round_rect(108, 160, 88, 30, 6, RGB(160, 110, 30));
        text_center(152, 171, "MAP", 2, WHITE);
        round_rect(204, 160, 88, 30, 6, RGB(40, 150, 60));
        text_center(248, 171, next ? "NEXT" : "RETRY", 2, WHITE);
        plat_present();
        if (plat_ms() - t0 < 600) continue;
        if (tap_in(108, 160, 88, 30)) return 0;
        if (tap_in(204, 160, 88, 30)) return next ? 2 : 1;
    }
}

/* 0 = menu, 1 = retry, 2 = next */
static int play_level(int l)
{
    start_level(l);
    sel_spot = sel_tower = -1;
    uint32_t last = plat_ms();
    float acc = 0;
    while (true) {
        input_update();
        uint32_t now = plat_ms();
        float frame = (now - last) / 1000.0f;
        last = now;
        if (frame > 0.1f) frame = 0.1f;

        if (paused) {
            draw_world();
            draw_hud();
            pause_overlay();
            plat_present();
            if (tap_in(140, 95, 120, 28)) paused = false;
            if (tap_in(140, 133, 120, 28)) return 1;
            if (tap_in(140, 171, 120, 28)) return 0;
            continue;
        }

        level_input();
        acc += frame * speed_mult;
        int result = 0;
        while (acc >= DT && result == 0) {
            result = sim_step(DT);
            acc -= DT;
        }

        int ox = 0, oy = 0;
        draw_world();
        if (shake_t > 0) { ox = (int)rndr(-2, 2); oy = (int)rndr(-2, 2); (void)ox; (void)oy; }
        draw_hud();
        if (sel_spot >= 0) draw_build_menu();
        if (sel_tower >= 0) draw_upgrade_menu();
        plat_present();

        if (result != 0) {
            bool won = result > 0;
            int stars = 0, gold;
            banked = 0;
            if (won) {
                stars = lives >= max_lives ? 3 : lives >= max_lives / 2 ? 2 : 1;
                gold = (l < 12 ? 40 + 15 * l : 220 + 6 * (l - 12)) + 15 * stars;
                gold = (int)(gold * TIERS[sv.difficulty].gold + 0.5f);
                if (stars_get(l) >= stars) gold /= 2;         /* replays pay half */
                banked = (int)(credits * BANK_RATE);          /* unused credits go to the central gold */
                gold += banked;
                if (stars > stars_get(l)) stars_set(l, stars);
                if (l + 1 > sv.unlocked && l + 1 < NLEVELS) sv.unlocked = (uint8_t)(l + 1);
                snd_play(523, 523, 150, 0, 0.5f);
                snd_play(659, 1046, 500, 0, 0.4f);
            } else {
                gold = 5 * wave;
                snd_play(300, 80, 900, 0.2f, 0.6f);
            }
            sv.gold += gold;
            save_store();
            return result_screen(won, stars, gold);
        }
    }
}

void td_run(void)
{
    save_load();
    plat_set_hires(true);
    if (!bg) bg = malloc(SCR_W * SCR_H * 4 * 2);
    while (true) {
        int l = level_select();
        if (l == -1) { plat_set_hires(false); return; }
        if (l == -2) { armory(); continue; }
        while (true) {
            int r = play_level(l);
            if (r == 0) break;
            if (r == 2) l++;
        }
        page = level_region(l);
    }
}

/* ======================================================================================
 *  On-device self-test. Started from the desktop with the serial command "X" (quick)
 *  or "XF" (adds a bot soak of all 62 levels). Silent, never writes the save; prints
 *  "TEST ..." lines and "SELFTEST DONE fails=N".
 * ==================================================================================== */
static int st_fail;
#define CHECK(cond, ...) do { if (!(cond)) { st_fail++; printf("  FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static void st_build(int spot, int type, int lvl)
{
    tower_t *t = &tw[spot];
    memset(t, 0, sizeof(*t));
    t->used = true; t->type = (uint8_t)type; t->lvl = (uint8_t)lvl; t->spot = spot;
    t->x = spots[spot].x; t->y = spots[spot].y + 2; t->target = -1; t->angle = PI / 2;
    t->invested = TDEF[type].cost;
    spot_tower[spot] = spot;
}

static void st_save(void)
{
    int f0 = st_fail;
    save_v1_t old;
    memset(&old, 0, sizeof(old));
    old.magic = SAVE_MAGIC; old.gold = 1234; old.unlocked = 11;
    for (int l = 0; l < 12; l++) old.stars[l] = (uint8_t)(l % 3 + 1);
    uint8_t tws[6] = { 1, 1, 1, 0, 1, 0 };
    memcpy(old.tw_unlocked, tws, 6);
    old.perk[0] = 3; old.perk[1] = 2; old.perk[2] = 4;
    save_fresh();
    migrate_v1(&old);
    CHECK(sv.magic == SAVE2_MAGIC && sv.version == SAVE_VERSION, "header");
    CHECK(sv.gold == 1234, "gold %ld", (long)sv.gold);
    for (int l = 0; l < 12; l++) CHECK(stars_get(l) == l % 3 + 1, "stars L%d = %d", l + 1, stars_get(l));
    for (int l = 12; l < NLEVELS; l++) CHECK(stars_get(l) == 0, "stars L%d not zero", l + 1);
    CHECK(sv.unlocked == 12, "beat L12 -> snow open (unlocked=%d)", sv.unlocked);
    for (int t = 0; t < 6; t++) CHECK(sv.tw_unlocked[t] == tws[t], "turret %d", t);
    CHECK(sv.tw_unlocked[T_DRONE] == 0, "drone must start locked");
    CHECK(sv.perk[0] == 3 && sv.perk[1] == 2 && sv.perk[2] == 4, "perks");
    CHECK(sv.difficulty == 0, "difficulty");
    old.stars[11] = 0; old.unlocked = 7;
    save_fresh();
    migrate_v1(&old);
    CHECK(sv.unlocked == 7, "partial progress unlocked=%d", sv.unlocked);
    save_fresh();
    for (int l = 0; l < NLEVELS; l++) stars_set(l, (l * 7) % 4);
    for (int l = 0; l < NLEVELS; l++) CHECK(stars_get(l) == (l * 7) % 4, "star packing L%d", l + 1);
    printf("TEST save-migration %s (v1 %u bytes -> v2 %u bytes)\n", st_fail == f0 ? "PASS" : "FAIL",
           (unsigned)sizeof(save_v1_t), (unsigned)sizeof(save_t));
}

static void st_levels(void)
{
    int f0 = st_fail, kinds[3] = { 0 };
    for (int l = 0; l < NLEVELS; l++) {
        start_level(l);
        kinds[level_kind(l)]++;
        CHECK(nspots >= 8, "L%d only %d build spots", l + 1, nspots);
        CHECK(path_dist(tent_x, tent_y) >= 16, "L%d tent on the path", l + 1);
        for (int i = 0; i < nspots; i++) {
            CHECK(path_dist(spots[i].x, spots[i].y) >= 22.5f, "L%d spot %d on path", l + 1, i);
            CHECK(abs(spots[i].x - tent_x) >= 30 || abs(spots[i].y - tent_y) >= 30, "L%d spot %d on tent", l + 1, i);
        }
        float hm = level_hp_mult(l);
        printf("  L%-2d %-18s %-6s spots %2d kind %s hp x%.2f path %d\n", l + 1, level_name, REGIONS[level_region(l)].name,
               nspots, level_kind(l) == LK_BOSS ? "BOSS" : level_kind(l) == LK_SEMI ? "SEMI" : "-   ", hm, (int)path_len);
    }
    CHECK(kinds[LK_BOSS] == 6, "boss levels %d", kinds[LK_BOSS]);
    CHECK(kinds[LK_SEMI] == 11, "semi levels %d", kinds[LK_SEMI]);
    printf("TEST level-table %s (%d normal, %d semi, %d boss)\n", st_fail == f0 ? "PASS" : "FAIL", kinds[0], kinds[1], kinds[2]);
}

static void st_overcharge(void)
{
    int f0 = st_fail;
    start_level(12);
    wave = 1;                         /* clock runs from the first wave; no spawns queued */
    sv.perk[0] = 5;
    float t = 0, on1 = -1, off1 = -1, on2 = -1, mult_on = 0, mult_off = 0;
    bool prev = false;
    for (int i = 0; i < 140 * 60; i++) {
        sim_step(DT);
        t += DT;
        if (oc_active && !prev) { if (on1 < 0) on1 = t; else if (on2 < 0) on2 = t; }
        if (!oc_active && prev && off1 < 0) off1 = t;
        if (i == 30 * 60) mult_off = dmg_mult();
        if (i == 64 * 60) mult_on = dmg_mult();
        prev = oc_active;
    }
#if OC_INSIDE_INTERVAL
    const float e_on = OC_INTERVAL - OC_DURATION, e_cycle = OC_INTERVAL;
#else
    const float e_on = OC_INTERVAL, e_cycle = OC_INTERVAL + OC_DURATION;
#endif
    CHECK(fabsf(on1 - e_on) < 0.05f, "first overcharge at %.2f s, want %.1f", on1, e_on);
    CHECK(fabsf(off1 - (e_on + OC_DURATION)) < 0.05f, "overcharge ended at %.2f s", off1);
    CHECK(fabsf(on2 - (e_on + e_cycle)) < 0.05f, "second overcharge at %.2f s", on2);
    CHECK(fabsf(mult_off - 1.5f) < 0.001f && fabsf(mult_on - 1.8f) < 0.001f, "sharper ammo x overcharge = %.3f / %.3f", mult_off, mult_on);
    /* paused: frames are drawn but the sim is not stepped, so the clock must not move */
    float before = oc_timer;
    for (int i = 0; i < 20; i++) { draw_world(); draw_hud(); }
    CHECK(oc_timer == before, "overcharge clock moved while paused");
    printf("TEST overcharge %s (on %.2fs, off %.2fs, again %.2fs, mult %.2f -> %.2f)\n", st_fail == f0 ? "PASS" : "FAIL",
           on1, off1, on2, mult_off, mult_on);
}

/* keep a goblin near the pad so the drone always has work */
static void st_feed(float near_s)
{
    for (int i = 0; i < MAX_EN; i++) if (en[i].alive) return;
    spawn_enemy(E_GOBLIN, fmaxf(0, near_s - 30));
}

static void st_drone(void)
{
    int f0 = st_fail;
    start_level(12);
    st_build(0, T_DRONE, 1);
    tower_t *d = &tw[0];
    float best = 1e9f, near_s = 0;
    for (float s = 0; s < path_len; s += 2) {
        float x, y;
        path_at(s, &x, &y, NULL, NULL);
        float dd = (x - d->x) * (x - d->x) + (y - d->y) * (y - d->y);
        if (dd < best) { best = dd; near_s = s; }
    }
    lives = 100000;
    int c0 = credits;
    float t = 0, enter[5][3];
    int cycle = 0;
    for (int i = 0; i < 5; i++) for (int k = 0; k < 3; k++) enter[i][k] = -1;
    uint8_t prev = d->dstate;
    for (int i = 0; i < 120 * 60 && cycle < 2; i++) {
        st_feed(near_s);
        sim_step(DT);
        t += DT;
        if (d->dstate != prev) {
            enter[d->dstate][cycle] = t;
            if (d->dstate == D_REFUEL) {
                /* "pause" mid-refuel for 20 drawn frames */
                if (cycle == 0) {
                    float before = d->dtimer;
                    for (int k = 0; k < 20; k++) { draw_world(); draw_hud(); }
                    CHECK(d->dtimer == before, "refuel timer moved while paused");
                }
            }
            if (d->dstate == D_PAD && prev == D_REFUEL) { cycle++; if (cycle == 1) d->lvl = 3; }
            prev = d->dstate;
        }
    }
    for (int c = 0; c < 2; c++) {
        float patrol = enter[D_RETURN][c] - enter[D_PATROL][c];
        float want_p = c == 0 ? DRONE_FLIGHT : DRONE_FLIGHT_L2;
        CHECK(fabsf(patrol - want_p) < 0.05f, "cycle %d flight %.2f s, want %.1f", c + 1, patrol, want_p);
        printf("  drone cycle %d (L%d): launch %.2f  patrol %.2f s  return %.2f  refuel at %.2f\n", c + 1, c == 0 ? 1 : 3,
               enter[D_LAUNCH][c], patrol, enter[D_RETURN][c], enter[D_REFUEL][c]);
    }
    /* refuel durations (the PAD entry is stored before the cycle counter moves on) */
    float r1 = enter[D_PAD][0] - enter[D_REFUEL][0];
    float r2 = enter[D_PAD][1] - enter[D_REFUEL][1];
    CHECK(fabsf(r1 - DRONE_REFUEL) < 0.05f, "L1 refuel %.2f s, want %.1f", r1, DRONE_REFUEL);
    CHECK(fabsf(r2 - DRONE_REFUEL_L3) < 0.05f, "L3 refuel %.2f s, want %.1f", r2, DRONE_REFUEL_L3);
    CHECK(credits > c0, "drone killed nothing");
    printf("TEST drone %s (refuel %.2f s / %.2f s, credits +%d)\n", st_fail == f0 ? "PASS" : "FAIL", r1, r2, credits - c0);
}

static void st_tank(void)
{
    int f0 = st_fail;
    start_level(15);                                   /* L16: frost yeti */
    CHECK(level_kind(15) == LK_SEMI && level_semi(15) == E_YETI, "L16 should be a yeti level");
    lives = 1000;
    spawn_enemy(E_YETI, exit_s() * 0.45f);
    enemy_t *y = NULL;
    for (int i = 0; i < MAX_EN; i++) if (en[i].alive && en[i].type == E_YETI) y = &en[i];
    CHECK(y != NULL, "no yeti");
    if (!y) return;
    float hp0 = y->hp;
    spawn_tank();
    tank_t *k = &tanks[0];
    float t = 0, last_hit = -10, min_gap = 99, khp = k->hp;
    int hits = 0;
    for (int i = 0; i < 60 * 60 && k->alive && y->alive; i++) {
        sim_step(DT);
        t += DT;
        if (k->hp < khp) { hits++; if (t - last_hit < min_gap) min_gap = t - last_hit; last_hit = t; khp = k->hp; }
    }
    float chunk = (hp0 - (y->alive ? y->hp : 0)) / hp0;
    printf("  tank-vs-semi: t %.1f s, tank s %.0f hp %.0f/%.0f alive %d, yeti s %.0f hp %.0f alive %d type %d\n",
           t, k->s, k->hp, k->maxhp, k->alive, y->s, y->hp, y->alive, y->type);
    CHECK(hits >= 2, "tank hit the yeti %d times", hits);
    CHECK(min_gap >= TANK_HIT_CD - DT * 1.5f, "double hit: gap %.3f s", min_gap);
    CHECK(chunk > 0.03f, "tank only took %.0f%% off the yeti", chunk * 100);   /* weaker tank: a dent, not a kill */
    CHECK(!k->alive, "tank survived a semi-boss");
    printf("TEST tank-vs-semi %s (%d hits, min gap %.2f s, yeti -%.0f%%)\n", st_fail == f0 ? "PASS" : "FAIL", hits, min_gap, chunk * 100);

    /* tank vs a goblin pack */
    f0 = st_fail;
    start_level(15);
    lives = 1000;
    for (int i = 0; i < 10; i++) spawn_enemy(E_GOBLIN, exit_s() * 0.5f - i * 6);
    spawn_tank();
    int kills = 0;
    for (int i = 0; i < 30 * 60 && tanks[0].alive; i++) {
        int before = 0, after = 0;
        for (int j = 0; j < MAX_EN; j++) before += en[j].alive;
        sim_step(DT);
        for (int j = 0; j < MAX_EN; j++) after += en[j].alive;
        if (after < before) kills += before - after;
    }
    CHECK(kills >= 4, "tank crushed only %d goblins", kills);
    printf("TEST tank-vs-pack %s (%d crushed)\n", st_fail == f0 ? "PASS" : "FAIL", kills);

    /* base leaks: normal -1, semi -5, boss -10 */
    f0 = st_fail;
    start_level(15);
    int l0 = lives;
    spawn_enemy(E_GOBLIN, path_len - 0.1f);
    sim_step(DT);
    CHECK(lives == l0 - 1, "goblin leak %d", l0 - lives);
    spawn_enemy(E_YETI, path_len - 0.1f);
    sim_step(DT);
    CHECK(lives == l0 - 6, "yeti leak %d", l0 - 1 - lives);
    spawn_enemy(E_OGRE, path_len - 0.1f);
    sim_step(DT);
    CHECK(lives == l0 - 16, "boss leak %d", l0 - 6 - lives);
    printf("TEST leak-scoring %s\n", st_fail == f0 ? "PASS" : "FAIL");
}

static void st_semis(void)
{
    int f0 = st_fail;
    /* magma golem resists fire by 30% */
    start_level(47);
    spawn_enemy(E_MAGMA, 50);
    spawn_enemy(E_TREANT, 50);
    enemy_t *m = NULL, *tr = NULL;
    for (int i = 0; i < MAX_EN; i++) { if (en[i].alive && en[i].type == E_MAGMA) m = &en[i]; if (en[i].alive && en[i].type == E_TREANT) tr = &en[i]; }
    if (m && tr) {
        float a = m->hp;
        damage_ex(m, 100, true, true);
        float fire = a - m->hp;
        a = m->hp;
        damage_ex(m, 100, true, false);
        CHECK(fabsf(fire / (a - m->hp) - 0.7f) < 0.01f, "magma fire ratio %.2f", fire / (a - m->hp));
        /* treant regrows unless burned */
        damage(tr, tr->maxhp * 0.3f, true);
        float h1 = tr->hp;
        tr->fire_t = 99;
        for (int i = 0; i < 60; i++) sim_step(DT);
        CHECK(tr->hp > h1, "treant did not regenerate");
        float h2 = tr->hp;
        damage_ex(tr, 1, true, true);
        for (int i = 0; i < 60; i++) sim_step(DT);
        CHECK(tr->hp <= h2, "treant regenerated while burning");
    } else CHECK(false, "spawn failed");
    /* yeti aura slows turrets */
    start_level(15);
    st_build(0, T_GUN, 1);
    spawn_enemy(E_YETI, 0);
    enemy_t *y = NULL;
    for (int i = 0; i < MAX_EN; i++) if (en[i].alive && en[i].type == E_YETI) y = &en[i];
    if (y) { y->x = tw[0].x; y->y = tw[0].y; yeti_pulse(y); CHECK(tw[0].slow_t > 0, "yeti pulse missed the turret"); }
    /* harpy flies: saw and bomb cannot target it */
    start_level(50);
    st_build(0, T_SAW, 1);
    spawn_enemy(E_HARPY, 0);
    tower_t probe = { .type = T_BOMB, .x = 0, .y = 0 };
    for (int i = 0; i < MAX_EN; i++) if (en[i].alive && en[i].type == E_HARPY) { probe.x = en[i].x; probe.y = en[i].y; }
    CHECK(find_target(&probe, 500) < 0, "bomb can target the harpy");
    printf("TEST semi-bosses %s\n", st_fail == f0 ? "PASS" : "FAIL");
}

/* simple bot: build on every spot (cycling turret types), then upgrade; waves start at once */
static void st_bot(void)
{
    int need = -1;
    for (int s = 0; s < nspots; s++) if (spot_tower[s] < 0) { need = s; break; }
    if (need >= 0) {
        int type = (need * 3 + level) % T_COUNT;
        if (credits >= TDEF[type].cost) st_build(need, type, 1), credits -= TDEF[type].cost;
        return;
    }
    for (int lv = 1; lv < 3; lv++)
        for (int i = 0; i < MAX_TW; i++)
            if (tw[i].used && tw[i].lvl == lv && credits >= upgrade_cost(tw[i].type, lv)) {
                credits -= upgrade_cost(tw[i].type, lv);
                tw[i].lvl++;
                return;
            }
}

static void st_soak(void)
{
    int f0 = st_fail, wins = 0;
    for (int t = 0; t < T_COUNT; t++) sv.tw_unlocked[t] = 1;
    sv.perk[0] = sv.perk[1] = sv.perk[2] = 0;
    uint32_t worst_frame = 0;
    for (int l = 0; l < NLEVELS; l++) {
        sv.difficulty = l == NLEVELS - 1 ? 2 : 0;
        start_level(l);
        int result = 0, max_alive = 0;
        uint32_t t0 = plat_ms();
        float t = 0;
        for (int i = 0; i < 1500 * 60 && result == 0; i++) {
            if (i % 30 == 0) st_bot();
            if (!wave_active && wave < nwaves) begin_next_wave(wave_timer > 0);
            if (tank_cool <= 0) for (int j = 0; j < MAX_EN; j++) if (en[j].alive && en[j].s > path_len * 0.85f) { deploy_tank_manual(false); break; }
            result = sim_step(DT);
            t += DT;
            if (i % 60 == 0) {
                int alive = 0;
                for (int j = 0; j < MAX_EN; j++) if (en[j].alive) {
                    alive++;
                    CHECK(isfinite(en[j].hp) && isfinite(en[j].x) && isfinite(en[j].y), "L%d NaN enemy", l + 1);
                }
                if (alive > max_alive) max_alive = alive;
                CHECK(credits >= 0, "L%d negative credits", l + 1);
            }
            if (i % 120 == 0) {          /* draw a frame now and then: exercises the renderer, shows progress */
                uint32_t f = plat_ms();
                draw_world();
                draw_hud();
                plat_present();
                uint32_t ms = plat_ms() - f;
                if (ms > worst_frame) worst_frame = ms;
            }
        }
        wins += result > 0;
        printf("  L%-2d %-18s %s %s wave %2d/%2d lives %2d/%2d t %4.0fs peak %2d enemies (%lu ms)\n", l + 1, level_name,
               TIERS[sv.difficulty].name, result > 0 ? "WIN " : result < 0 ? "LOSS" : "TIME", wave, nwaves, lives, max_lives,
               t, max_alive, (unsigned long)(plat_ms() - t0));
    }
    printf("TEST soak %s (bot won %d/%d, worst draw+present %lu ms)\n", st_fail == f0 ? "PASS" : "FAIL", wins, NLEVELS,
           (unsigned long)worst_frame);
}

/* tank cannon, trap launcher and traps, wave count and per-wave scaling, turret ranks */
static void st_tank_kit(void)
{
    int f0 = st_fail;
    /* waves: always 6..12 */
    int lo = 99, hi = 0;
    for (int i = 0; i < 40; i++) { start_level(3); if (nwaves < lo) lo = nwaves; if (nwaves > hi) hi = nwaves; }
    CHECK(lo >= WAVES_MIN && hi <= WAVES_MAX, "wave count %d..%d", lo, hi);
    CHECK(hi > lo, "wave count never changes (%d)", lo);
    printf("TEST wave-count %s (%d..%d over 40 rolls)\n", st_fail == f0 ? "PASS" : "FAIL", lo, hi);

    /* enemies get stronger every wave */
    f0 = st_fail;
    start_level(20);
    wave = 1; spawn_enemy(E_GOBLIN, 5);
    wave = 8; spawn_enemy(E_GOBLIN, 5);
    float h1 = 0, h8 = 0;
    for (int i = 0; i < MAX_EN; i++) if (en[i].alive) { if (h1 == 0) h1 = en[i].maxhp; else h8 = en[i].maxhp; }
    CHECK(h8 > h1 * 1.4f, "wave 8 goblin %.0f HP vs wave 1 %.0f", h8, h1);
    printf("TEST wave-scaling %s (wave1 %.0f HP, wave8 %.0f HP)\n", st_fail == f0 ? "PASS" : "FAIL", h1, h8);

    /* the cannon fires about once a second */
    f0 = st_fail;
    start_level(15);
    lives = 1000;
    spawn_tank_ex(false);
    tank_t *k = &tanks[0];
    float ks = k->s;
    spawn_enemy(E_ORC, ks - 40);                         /* a target that stays in range */
    enemy_t *tgt = NULL;
    for (int i = 0; i < MAX_EN; i++) if (en[i].alive) tgt = &en[i];
    int shots = 0;
    for (int i = 0; i < 60 * 5 && tgt; i++) {
        tgt->hp = tgt->maxhp = 1e9f;                     /* keep it alive and in place */
        tgt->hold = 1;
        tgt->s = ks - 40;
        k->s = ks;                                       /* keep the tank in place */
        float cd = k->gun_cd;
        sim_step(DT);
        if (k->gun_cd > cd + 0.5f) shots++;
        if (!k->alive) break;
    }
    CHECK(shots >= 3 && shots <= 6, "tank fired %d shells in 5 s", shots);
    printf("TEST tank-cannon %s (%d shells in 5 s)\n", st_fail == f0 ? "PASS" : "FAIL", shots);

    /* trap launcher: traps keep coming along the whole route, bear trap = 50 x scale and holds */
    f0 = st_fail;
    start_level(0);
    sv.trap_lvl = 0;
    credits = 1000;
    CHECK(deploy_tank_manual(true), "could not deploy tank + traps");
    CHECK(credits == 1000 - TANK_COST - TANK_TRAPS_COST, "tank + traps cost %d", 1000 - credits);
    int ntr = 0;
    for (int i = 0; i < 60 * 40 && tanks[0].alive; i++) sim_step(DT);
    for (int i = 0; i < TRAP_MAX; i++) ntr += traps[i].alive;
    int expect = (int)(exit_s() / TRAP_GAP);
    CHECK(ntr >= expect - 2, "tank laid %d traps, expected about %d", ntr, expect);
    printf("TEST trap-laying %s (%d traps over %.0f px)\n", st_fail == f0 ? "PASS" : "FAIL", ntr, exit_s());

    f0 = st_fail;
    int ti = -1;
    for (int i = 0; i < TRAP_MAX; i++) if (traps[i].alive) { ti = i; break; }
    if (ti >= 0) {
        spawn_enemy(E_ORC, traps[ti].s - 2);
        enemy_t *e = NULL;
        for (int i = 0; i < MAX_EN; i++) if (en[i].alive) e = &en[i];
        float hp0 = e ? e->hp : 0;
        for (int i = 0; i < 20 && e && e->hold <= 0 && e->alive; i++) sim_step(DT);
        CHECK(e && (hp0 - e->hp) >= TRAP_BEAR_DMG * tank_scale() * 0.9f * (1 - EDEF[E_ORC].armor) - 1, "bear trap did %.0f", e ? hp0 - e->hp : 0);
        CHECK(e && e->hold > 0, "bear trap did not hold the orc");
    } else CHECK(0, "no trap to test");
    printf("TEST bear-trap %s\n", st_fail == f0 ? "PASS" : "FAIL");

    /* mines: level 3 hits a wider area than level 2 */
    f0 = st_fail;
    int hit[3] = { 0 };
    for (int lv = 1; lv <= 2; lv++) {
        start_level(0);
        sv.trap_lvl = (uint8_t)lv;
        float s0 = path_len * 0.4f;
        drop_trap(s0);
        traps[0].arm = 0;
        for (int i = 0; i < 6; i++) spawn_enemy(E_SKELETON, s0 - 4 - i * 4);
        for (int i = 0; i < 30; i++) sim_step(DT);
        for (int i = 0; i < MAX_EN; i++) if (en[i].alive && en[i].hp < en[i].maxhp) hit[lv]++;
        for (int i = 0; i < MAX_EN; i++) if (!en[i].alive) hit[lv]++;
    }
    CHECK(hit[2] > hit[1], "wide mine hit %d, mine hit %d", hit[2], hit[1]);
    printf("TEST mines %s (mine %d hit, wide mine %d hit)\n", st_fail == f0 ? "PASS" : "FAIL", hit[1], hit[2]);
    sv.trap_lvl = 0;

    /* turret ranks: packed 2 bits each, +15% damage per rank */
    f0 = st_fail;
    uint8_t keep_r[4];
    memcpy(keep_r, sv.tw_rank, 4);
    memset(sv.tw_rank, 0, 4);
    tw_rank_set(T_LASER, 3); tw_rank_set(T_GUN, 1);
    CHECK(tw_rank(T_LASER) == 3 && tw_rank(T_GUN) == 1 && tw_rank(T_SAW) == 0 && tw_rank(T_DRONE) == 0, "rank packing");
    CHECK(fabsf(rank_mult(T_LASER) - 1.45f) < 0.01f, "rank mult %.2f", rank_mult(T_LASER));
    memcpy(sv.tw_rank, keep_r, 4);
    printf("TEST turret-ranks %s\n", st_fail == f0 ? "PASS" : "FAIL");
}

void td_selftest(bool full)
{
    save_t keep = sv;                 /* the real save is restored afterwards and never written */
    if (!bg) bg = malloc(SCR_W * SCR_H * 4 * 2);
    if (!bg) { printf("SELFTEST no memory\n"); return; }
    td_mute = true;
    st_fail = 0;
    printf("SELFTEST BEGIN\n");
    st_save();
    sv = keep; sv.difficulty = 0; sv.perk[0] = 0; sv.opt_flags = sv.opt_vals = 0;
    st_levels();
    st_overcharge();
    sv.perk[0] = 0;
    st_drone();
    st_tank();
    st_tank_kit();
    st_semis();
    if (full) st_soak();
    printf("SELFTEST DONE fails=%d\n", st_fail);
    sv = keep;
    td_mute = false;
}
