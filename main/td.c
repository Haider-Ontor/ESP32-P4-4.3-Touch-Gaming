/*
 * IRON BASTION - an original tower defense game.
 *
 * 12 levels on 6 maps, a boss every 4th level, 6 turret types bought with in-level
 * CREDITS (dearer = stronger), 3 upgrade tiers, and persistent GOLD earned by winning
 * levels, spent in the ARMORY to unlock turrets and buy permanent perks.
 *
 * Renders at 400x240. All art is drawn procedurally.
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "gfx.h"

#define PI 3.14159265f
#define NLEVELS 12
#define MAX_EN 96
#define MAX_TW 18
#define MAX_PR 96
#define MAX_PT 320
#define MAX_FT 24
#define DT (1.0f / 60.0f)

/* ======================================================================================
 *  Data: turrets
 * ==================================================================================== */
enum { T_GUN, T_SAW, T_FLAME, T_BOMB, T_LASER, T_ROCKET, T_COUNT };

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
};

static int upgrade_cost(int type, int lvl) { return lvl == 1 ? TDEF[type].cost * 4 / 5 : TDEF[type].cost * 6 / 5; }
static float lvl_dmg(int lvl) { return lvl == 1 ? 1.0f : lvl == 2 ? 1.6f : 2.5f; }
static float lvl_range(int lvl) { return lvl == 1 ? 1.0f : lvl == 2 ? 1.1f : 1.2f; }

/* ======================================================================================
 *  Data: enemies
 * ==================================================================================== */
enum { E_GOBLIN, E_SKELETON, E_WOLF, E_BAT, E_ORC, E_KNIGHT, E_OGRE, E_DRAGON, E_LORD, E_COUNT };

typedef struct {
    const char *name;
    float hp, speed, armor;
    int reward;
    bool flying, boss;
    int min_level;
    int cost;           /* wave budget cost */
} edef_t;

static const edef_t EDEF[E_COUNT] = {
    { "GOBLIN",    32,  32, 0.0f, 4,   false, false, 1, 4 },
    { "SKELETON",  58,  25, 0.1f, 6,   false, false, 1, 6 },
    { "WOLF",      60,  48, 0.0f, 8,   false, false, 2, 8 },
    { "BAT",       42,  40, 0.0f, 7,   true,  false, 3, 8 },
    { "ORC",       150, 19, 0.3f, 12,  false, false, 4, 14 },
    { "KNIGHT",    230, 17, 0.6f, 18,  false, false, 6, 22 },
    { "OGRE KING", 2600, 11, 0.3f, 200, false, true, 4, 0 },
    { "BONE DRAGON", 5200, 13, 0.2f, 300, true, true, 8, 0 },
    { "DARK LORD", 10000, 10, 0.5f, 500, false, true, 12, 0 },
};

/* ======================================================================================
 *  Data: maps
 * ==================================================================================== */
typedef struct { int16_t x, y; } pt_t;
typedef struct {
    const char *name;
    int n;
    pt_t p[10];
    int theme;   /* 0 meadow, 1 autumn, 2 winter */
} map_t;

static const map_t MAPS[6] = {
    { "GREEN MEADOW", 8, {{-20,62},{90,62},{90,172},{220,172},{220,82},{320,82},{320,192},{420,192}}, 0 },
    { "TWIN BENDS",   8, {{-20,204},{70,204},{70,52},{170,52},{170,190},{270,190},{270,64},{420,64}}, 0 },
    { "SERPENT VALE", 8, {{200,-20},{200,52},{60,52},{60,122},{340,122},{340,196},{130,196},{130,260}}, 1 },
    { "LONG ROAD",    6, {{-20,44},{350,44},{350,114},{50,114},{50,194},{420,194}}, 1 },
    { "FROST PASS",   7, {{-20,132},{100,132},{100,44},{300,44},{300,200},{180,200},{180,260}}, 2 },
    { "THE SPIRAL",   8, {{420,36},{40,36},{40,210},{360,210},{360,96},{120,96},{120,156},{272,156}}, 2 },
};

static const char *LEVEL_NAMES[NLEVELS] = {
    "THE FIRST NIGHT", "GOBLIN RUSH", "WINGS AT DUSK", "OGRE KING",
    "AUTUMN RAID", "IRON KNIGHTS", "THE LONG MARCH", "BONE DRAGON",
    "FROSTBITE", "NO RETREAT", "LAST LIGHT", "DARK LORD",
};

/* ======================================================================================
 *  Save data (persistent)
 * ==================================================================================== */
#define SAVE_MAGIC 0x49524E31u
typedef struct {
    uint32_t magic;
    int32_t gold;
    uint8_t stars[NLEVELS];
    uint8_t unlocked;          /* highest playable level index */
    uint8_t tw_unlocked[T_COUNT];
    uint8_t perk[3];           /* damage, start credits, lives */
} save_t;

static save_t sv;

static void save_load(void)
{
    if (!plat_load("td_save", &sv, sizeof(sv)) || sv.magic != SAVE_MAGIC) {
        memset(&sv, 0, sizeof(sv));
        sv.magic = SAVE_MAGIC;
        sv.tw_unlocked[T_GUN] = sv.tw_unlocked[T_SAW] = 1;
    }
}

static void save_store(void) { plat_save("td_save", &sv, sizeof(sv)); }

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
    float summon_t;
    int dir;
} enemy_t;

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
} tower_t;

enum { P_BOMB, P_ROCKET };
typedef struct {
    bool alive;
    uint8_t type;
    float x, y, vx, vy;
    float sx, sy, tx, ty, t, dur;   /* bomb arc */
    int target;
    float dmg, splash;
    float life;
} proj_t;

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
static const map_t *map;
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
static int boss_idx = -1;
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
static const theme_t THEMES[3] = {
    { RGB(96,170,64), RGB(84,156,56), RGB(110,186,74), RGB(222,196,132), RGB(176,146,92), RGB(24,92,40), RGB(44,128,48), RGB(92,172,70), RGB(100,70,40) },
    { RGB(150,160,70), RGB(136,146,62), RGB(166,172,82), RGB(214,186,128), RGB(168,136,88), RGB(140,60,20), RGB(200,100,30), RGB(240,160,50), RGB(90,60,35) },
    { RGB(214,226,236), RGB(196,210,224), RGB(232,240,248), RGB(176,170,170), RGB(130,124,128), RGB(30,80,70), RGB(50,110,90), RGB(220,235,240), RGB(80,60,45) },
};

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
    ellipse_blend(x + 1, y + 3, 13, 6, BLACK);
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
    for (int y = 0; y < SCR_H; y++) {
        for (int x = 0; x < SCR_W; x++) {
            float d = path_dist((float)x, (float)y);
            uint32_t h = hash2(x, y);
            uint16_t c;
            if (d < 11) {
                c = (h & 15) == 0 ? t->sand_dark : ((h >> 4) & 7) == 0 ? shade565(t->sand, 1.06f) : t->sand;
            } else if (d < 14) {
                c = ((h & 3) == 0) ? t->sand : t->sand_dark;
            } else {
                int blob = (int)(hash2(x / 6, y / 6) & 7);
                c = blob == 0 ? t->g2 : blob == 1 ? t->g3 : t->g1;
                if ((h & 31) == 0) c = t->g2;
                if ((h & 63) == 1) c = t->g3;
            }
            bg[y * SCR_W + x] = c;
        }
    }
    /* grass tufts and flowers */
    for (int i = 0; i < 260; i++) {
        int x = rnd() % SCR_W, y = rnd() % SCR_H;
        if (path_dist(x, y) < 16) continue;
        if (i % 9 == 0) { pset(x, y, map->theme == 2 ? RGB(120, 140, 160) : RGB(250, 240, 120)); pset(x + 1, y, RGB(255, 255, 255)); }
        else { pset(x, y, t->g2); pset(x + 1, y - 1, t->g2); pset(x + 2, y, t->g2); }
    }
    /* build spots */
    for (int i = 0; i < nspots; i++) build_spot_gfx(spots[i].x, spots[i].y);
    /* trees, sorted by y */
    int tx[90], ty[90], tr[90], nt = 0;
    for (int tries = 0; tries < 900 && nt < 90; tries++) {
        int x = rnd() % (SCR_W + 20) - 10, y = rnd() % (SCR_H + 20) - 4;
        int r = 6 + rnd() % 6;
        if (path_dist(x, y) < r + 14 || path_dist(x, y + r) < r + 12) continue;
        bool ok = true;
        for (int i = 0; i < nspots && ok; i++) if (abs(spots[i].x - x) < 20 + r && abs(spots[i].y - y) < 18 + r) ok = false;
        for (int i = 0; i < nt && ok; i++) if (abs(tx[i] - x) < (r + tr[i]) * 0.8f && abs(ty[i] - y) < (r + tr[i]) * 0.7f) ok = false;
        if (!ok) continue;
        tx[nt] = x; ty[nt] = y; tr[nt] = r; nt++;
    }
    for (int i = 1; i < nt; i++) {   /* insertion sort by y */
        int a = tx[i], b = ty[i], c = tr[i], j = i - 1;
        while (j >= 0 && ty[j] > b) { tx[j + 1] = tx[j]; ty[j + 1] = ty[j]; tr[j + 1] = tr[j]; j--; }
        tx[j + 1] = a; ty[j + 1] = b; tr[j + 1] = c;
    }
    for (int i = 0; i < nt; i++) {
        if (i % 5 == 4) {   /* bush / rock variety */
            if (map->theme == 2) { ellipse(tx[i], ty[i], 6, 4, RGB(150, 150, 160)); ellipse(tx[i] - 1, ty[i] - 1, 4, 2, RGB(190, 190, 200)); }
            else { disc(tx[i], ty[i], 5, t->leaf_dark); disc(tx[i] - 1, ty[i] - 1, 3, t->leaf); }
        } else {
            draw_tree(tx[i], ty[i], tr[i], t);
        }
    }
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
    g_scr = save;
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
            /* keep the bottom-left corner free for buttons */
            if (cx < 80 && cy > SCR_H - 34) ok = false;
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
static bool is_boss_level(int l) { return (l + 1) % 4 == 0; }

static void build_wave(int w)
{
    nspawn = 0;
    spawn_i = 0;
    spawn_t = 1.0f;
    bool last = (w == nwaves - 1);
    if (last && is_boss_level(level)) {
        int boss = level == 3 ? E_OGRE : level == 7 ? E_DRAGON : E_LORD;
        for (int i = 0; i < 6; i++) { spawnq[nspawn].type = E_SKELETON; spawnq[nspawn++].delay = 0.7f; }
        spawnq[nspawn].type = (uint8_t)boss; spawnq[nspawn++].delay = 2.5f;
        for (int i = 0; i < 8; i++) { spawnq[nspawn].type = level >= 7 ? E_KNIGHT : E_ORC; spawnq[nspawn++].delay = 1.2f; }
        return;
    }
    int budget = 26 + w * 16 + level * 14 + (w * level * 2);
    /* each wave has a "theme" enemy plus fillers */
    int avail[E_COUNT], na = 0;
    for (int t = 0; t < E_OGRE; t++) if (EDEF[t].min_level <= level + 1) avail[na++] = t;
    int theme = avail[(w * 7 + level * 3) % na];
    while (budget > 0 && nspawn < 60) {
        int t = (rnd() % 3 == 0) ? avail[rnd() % na] : theme;
        spawnq[nspawn].type = (uint8_t)t;
        spawnq[nspawn].delay = t == E_WOLF || t == E_GOBLIN ? 0.45f : t == E_KNIGHT || t == E_ORC ? 1.1f : 0.7f;
        nspawn++;
        budget -= EDEF[t].cost;
    }
}

static void spawn_enemy(int type, float s)
{
    for (int i = 0; i < MAX_EN; i++) {
        if (en[i].alive) continue;
        enemy_t *e = &en[i];
        memset(e, 0, sizeof(*e));
        e->alive = true;
        e->type = (uint8_t)type;
        float scale = 1.0f + 0.2f * level + 0.04f * wave;
        e->maxhp = e->hp = EDEF[type].hp * (EDEF[type].boss ? (1.0f + 0.1f * level) : scale);
        e->s = s;
        e->off = EDEF[type].boss ? 0 : rndr(-6, 6);
        e->speed = EDEF[type].speed * rndr(0.92f, 1.08f);
        e->anim = rndf() * 10;
        e->summon_t = 6;
        e->dir = 1;
        if (EDEF[type].boss) {
            boss_idx = i;
            show_banner("BOSS INCOMING!");
            snd_play(120, 60, 900, 0.2f, 0.8f);
            snd_play(180, 90, 900, 0, 0.5f);
        }
        return;
    }
}

static void start_level(int l)
{
    level = l;
    map = &MAPS[l % 6];
    path_init();
    rng = 0xA5A5 + l * 7919;
    find_spots();
    prerender_map();
    memset(en, 0, sizeof(en));
    memset(tw, 0, sizeof(tw));
    memset(pr, 0, sizeof(pr));
    memset(ft, 0, sizeof(ft));
    npt = 0;
    for (int i = 0; i < MAX_TW; i++) spot_tower[i] = -1;
    credits = 120 + 30 * sv.perk[1] + l * 25;
    max_lives = lives = 20 + 3 * sv.perk[2];
    nwaves = 6 + l / 2;
    if (nwaves > 12) nwaves = 12;
    wave = 0;
    wave_active = false;
    wave_timer = -1;        /* wait for the player to press START */
    boss_idx = -1;
    speed_mult = 1;
    paused = false;
    banner_t = 0;
    game_time = 0;
    char b[40];
    snprintf(b, sizeof(b), "%d. %s", l + 1, LEVEL_NAMES[l]);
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
    if (wave == nwaves) sprintf(b, is_boss_level(level) ? "FINAL WAVE - BOSS" : "FINAL WAVE");
    else sprintf(b, "WAVE %d", wave);
    show_banner(b);
    snd_play(300, 600, 200, 0, 0.5f);
    snd_play(450, 900, 260, 0, 0.3f);
}

/* ======================================================================================
 *  Simulation
 * ==================================================================================== */
static float dmg_mult(void) { return 1.0f + 0.1f * sv.perk[0]; }

static void kill_enemy(enemy_t *e)
{
    e->alive = false;
    const edef_t *d = &EDEF[e->type];
    credits += d->reward;
    char b[16];
    sprintf(b, "+%d", d->reward);
    float_text(e->x, e->y - 14, b, RGB(255, 220, 60));
    int n = d->boss ? 60 : 10;
    for (int i = 0; i < n; i++) {
        float a = rndf() * 2 * PI, sp = rndr(10, d->boss ? 80 : 40);
        particle(e->x, e->y - 4, cosf(a) * sp, sinf(a) * sp - 20, rndr(0.3f, 0.7f),
                 i & 1 ? RGB(230, 230, 210) : RGB(140, 130, 120), 1 + (d->boss ? 1 : 0), true);
    }
    if (d->boss) {
        explosion(e->x, e->y, 40);
        boss_idx = -1;
        show_banner("BOSS DEFEATED!");
        snd_play(200, 40, 1200, 0.8f, 0.9f);
    } else {
        snd_play(500, 180, 90, 0.4f, 0.35f);
    }
}

static void damage(enemy_t *e, float amt, bool pierce)
{
    if (!e->alive) return;
    if (!pierce) amt *= 1.0f - EDEF[e->type].armor;
    e->hp -= amt * dmg_mult();
    e->flash = 0.08f;
    if (e->hp <= 0) kill_enemy(e);
}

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

static void update_enemies(float dt)
{
    for (int i = 0; i < MAX_EN; i++) {
        enemy_t *e = &en[i];
        if (!e->alive) continue;
        e->s += e->speed * dt;
        e->anim += dt * (e->speed / 6);
        if (e->flash > 0) e->flash -= dt;
        if (e->burn_t > 0) {
            e->burn_t -= dt;
            e->hp -= e->burn_dps * dt * dmg_mult();
            if (rnd() % 6 == 0) particle(e->x + rndr(-3, 3), e->y - 6, 0, -20, 0.3f, RGB(255, 140, 20), 1, false);
            if (e->hp <= 0) { kill_enemy(e); continue; }
        }
        if (e->s >= path_len) {
            e->alive = false;
            int cost = EDEF[e->type].boss ? 10 : 1;
            lives -= cost;
            if (EDEF[e->type].boss) boss_idx = -1;
            shake_t = 0.3f;
            snd_play(160, 80, 300, 0.3f, 0.7f);
            float_text(e->x, e->y - 10, cost > 1 ? "-10" : "-1", RGB(255, 60, 60));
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

static void fire_projectile(tower_t *t, int type, int target, float dmg, float splash)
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
        p->x = p->sx = t->x;
        p->y = p->sy = t->y - 10;
        if (type == P_BOMB) {
            enemy_t *e = &en[target];
            /* lead the target a little */
            float lead = e->s + e->speed * 0.8f, lx, ly;
            path_at(lead < path_len ? lead : path_len, &lx, &ly, NULL, NULL);
            p->tx = lx; p->ty = ly;
            p->dur = 0.8f;
        } else {
            float a = t->angle + rndr(-0.5f, 0.5f);
            p->vx = cosf(a) * 60;
            p->vy = sinf(a) * 60;
            p->life = 4;
        }
        return;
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
        float dmg = d->dmg * lvl_dmg(t->lvl);
        if (t->cool > 0) t->cool -= dt;
        if (t->fire_vis > 0) t->fire_vis -= dt;
        t->spin += dt * (t->type == T_SAW ? 30 : 0);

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
                damage(o, dmg * dt, true);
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
        if (p->type == P_BOMB) {
            p->t += dt;
            float k = p->t / p->dur;
            p->x = p->sx + (p->tx - p->sx) * k;
            p->y = p->sy + (p->ty - p->sy) * k - sinf(k * PI) * 40;
            if (k >= 1) {
                p->alive = false;
                splash_damage(p->tx, p->ty, p->splash, p->dmg, false);
                explosion(p->tx, p->ty, p->splash);
                snd_play(150, 30, 350, 0.9f, 0.7f);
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
                    damage(e, p->dmg * 0.6f, false);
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
            wave_timer = 12;
        }
    } else if (wave_timer > 0) {
        wave_timer -= dt;
        if (wave_timer <= 0) begin_next_wave(false);
    }

    update_enemies(dt);
    update_towers(dt);
    update_projectiles(dt);
    update_particles(dt);
    if (lives <= 0) { lives = 0; return -1; }
    return 0;
}

/* ======================================================================================
 *  Drawing: towers
 * ==================================================================================== */
static void draw_base(int x, int y, int lvl)
{
    ellipse_blend(x + 2, y + 3, 12, 5, BLACK);
    /* stone plinth */
    rect(x - 10, y - 8, 20, 10, RGB(120, 115, 125));
    for (int r = 0; r < 2; r++)
        for (int c = 0; c < 3; c++)
            rect_outline(x - 10 + c * 7 - (r & 1) * 3, y - 8 + r * 5, 8, 6, RGB(90, 86, 96));
    ellipse(x, y - 8, 10, 4, RGB(150, 146, 156));
    ellipse(x, y - 9, 8, 3, RGB(170, 166, 176));
    for (int i = 0; i < lvl; i++) disc(x - 4 + i * 4, y + 4, 1, RGB(255, 220, 60));
}

static void draw_tower(tower_t *t)
{
    int x = (int)t->x, y = (int)t->y;
    if (t->build_anim > 0) {
        draw_base(x, y, 0);
        int h = (int)(12 * (1 - t->build_anim / 0.6f));
        rect(x - 6, y - 8 - h, 12, h, RGB(160, 120, 70));
        for (int i = 0; i < 3; i++) particle(x + rndr(-8, 8), y - 4, rndr(-10, 10), rndr(-20, -5), 0.3f, RGB(200, 180, 140), 1, false);
        return;
    }
    draw_base(x, y, t->lvl);
    float a = t->angle, ca = cosf(a), sa = sinf(a);
    int hx = x, hy = y - 11;
    switch (t->type) {
    case T_GUN: {
        disc(hx, hy, 6, RGB(60, 70, 60));
        disc(hx - 1, hy - 1, 4, RGB(90, 105, 90));
        float px = -sa * 2, py = ca * 2;
        thick_line(hx + px, hy + py, hx + px + ca * 11, hy + py + sa * 11, 2, RGB(30, 30, 30));
        thick_line(hx - px, hy - py, hx - px + ca * 11, hy - py + sa * 11, 2, RGB(30, 30, 30));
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
        disc((int)bx, (int)by, 7, RGB(190, 195, 205));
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
        thick_line(hx, hy, hx + ca * 10, hy + sa * 10, 3, RGB(70, 70, 75));
        if (t->fire_vis > 0) disc((int)(hx + ca * 11), (int)(hy + sa * 11), 2, RGB(255, 200, 60));
        break;
    }
    case T_BOMB: {
        float recoil = t->fire_vis > 0 ? 2 : 0;
        float bx = hx + ca * (7 - recoil), by = hy - 3 + sa * (5 - recoil) - 3;
        thick_line(hx, hy, bx, by, 8, RGB(40, 40, 48));
        disc((int)bx, (int)by, 4, RGB(25, 25, 30));
        disc((int)bx, (int)by, 2, BLACK);
        disc(hx, hy + 1, 5, RGB(110, 80, 50));
        disc(hx - 1, hy, 3, RGB(140, 105, 70));
        break;
    }
    case T_LASER: {
        float glow = 0.5f + 0.5f * sinf(game_time * 6);
        rect(hx - 2, hy - 2, 4, 8, RGB(90, 90, 110));
        uint16_t cc = lerp565(RGB(60, 140, 255), RGB(160, 240, 255), glow);
        tri(hx, hy - 14, hx - 5, hy - 6, hx + 5, hy - 6, cc);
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
    case E_GOBLIN:
        ellipse_blend(x, y + 1, 5, 2, BLACK);
        legs(x, y, e->anim, C(RGB(70, 50, 30)), 3);
        rect(x - 3, y - 8, 6, 5, C(RGB(150, 90, 40)));
        disc(x, y - 11, 3, C(RGB(110, 190, 70)));
        tri(x - 3, y - 12, x - 7, y - 14, x - 3, y - 10, C(RGB(110, 190, 70)));
        tri(x + 3, y - 12, x + 7, y - 14, x + 3, y - 10, C(RGB(110, 190, 70)));
        pset(x + d, y - 11, RGB(255, 40, 40));
        rect(x + d * 4, y - 9, 1, 5, C(RGB(180, 180, 190)));
        break;
    case E_SKELETON:
        ellipse_blend(x, y + 1, 5, 2, BLACK);
        legs(x, y, e->anim, C(RGB(220, 220, 210)), 4);
        rect(x - 3, y - 10, 6, 6, C(RGB(225, 225, 215)));
        for (int i = 0; i < 3; i++) hspan(y - 9 + i * 2, x - 3, x + 3, C(RGB(150, 150, 140)));
        disc(x, y - 13, 3, C(RGB(240, 240, 230)));
        pset(x - 1 + d, y - 13, BLACK);
        pset(x + 1 + d, y - 13, BLACK);
        rect(x + d * 4, y - 12, 1, 8, C(RGB(130, 100, 60)));
        rect(x + d * 4 - 1, y - 12, 3, 1, C(RGB(130, 100, 60)));
        break;
    case E_WOLF: {
        ellipse_blend(x, y + 1, 7, 2, BLACK);
        int sw = (int)(sinf(e->anim * 1.5f) * 2);
        rect(x - 5 + sw, y - 3, 2, 3, C(RGB(80, 80, 90)));
        rect(x + 3 - sw, y - 3, 2, 3, C(RGB(80, 80, 90)));
        ellipse(x, y - 5, 7, 3, C(RGB(120, 120, 130)));
        disc(x + d * 7, y - 7, 3, C(RGB(130, 130, 140)));
        tri(x + d * 6, y - 9, x + d * 7, y - 13, x + d * 8, y - 9, C(RGB(110, 110, 120)));
        tri(x - d * 6, y - 6, x - d * 11, y - 9 + sw, x - d * 6, y - 4, C(RGB(110, 110, 120)));
        pset(x + d * 8, y - 8, RGB(255, 220, 0));
        break;
    }
    case E_BAT: {
        float fy = y - 14 + sinf(e->anim * 2) * 2;
        ellipse_blend(x, y + 1, 4, 1, BLACK);
        float wing = sinf(e->anim * 6) * 5;
        tri(x, fy, x - 9, fy - 2 - wing, x - 6, fy + 3, C(RGB(110, 60, 140)));
        tri(x, fy, x + 9, fy - 2 - wing, x + 6, fy + 3, C(RGB(110, 60, 140)));
        disc(x, (int)fy, 3, C(RGB(80, 40, 100)));
        pset(x - 1, (int)fy - 1, RGB(255, 60, 60));
        pset(x + 1, (int)fy - 1, RGB(255, 60, 60));
        break;
    }
    case E_ORC:
        ellipse_blend(x, y + 1, 7, 3, BLACK);
        legs(x, y, e->anim, C(RGB(70, 60, 40)), 4);
        rect(x - 5, y - 12, 10, 8, C(RGB(110, 80, 50)));
        disc(x, y - 15, 4, C(RGB(70, 140, 60)));
        pset(x + d, y - 16, RGB(255, 40, 40));
        pset(x + d * 2, y - 13, WHITE);
        thick_line(x + d * 5, y - 14, x + d * 8, y - 4, 2, C(RGB(110, 80, 50)));
        tri(x + d * 6, y - 16, x + d * 11, y - 15, x + d * 7, y - 11, C(RGB(190, 190, 200)));
        break;
    case E_KNIGHT:
        ellipse_blend(x, y + 1, 6, 2, BLACK);
        legs(x, y, e->anim, C(RGB(150, 150, 165)), 4);
        rect(x - 4, y - 12, 8, 8, C(RGB(175, 178, 190)));
        rect(x - 4, y - 12, 2, 8, C(RGB(210, 212, 225)));
        disc(x, y - 15, 4, C(RGB(185, 188, 200)));
        hspan(y - 15, x - 3 + d, x + 3 + d, BLACK);
        rect(x - 1, y - 21, 2, 3, C(RGB(220, 40, 40)));
        rect(x - d * 7, y - 12, 4, 7, C(RGB(60, 80, 170)));
        rect(x + d * 5, y - 18, 1, 12, C(RGB(220, 220, 230)));
        break;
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
    }
#undef C
    /* health bar */
    if (!EDEF[e->type].boss) {
        int top = y - (e->type == E_BAT ? 22 : e->type == E_ORC || e->type == E_KNIGHT ? 24 : 19);
        int w = 12;
        rect(x - w / 2, top, w, 2, RGB(60, 0, 0));
        rect(x - w / 2, top, (int)(w * fmaxf(0, e->hp) / e->maxhp + 0.5f), 2, RGB(230, 40, 40));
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

static void draw_world(void)
{
    blit(bg);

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

    /* projectiles */
    for (int i = 0; i < MAX_PR; i++) {
        proj_t *p = &pr[i];
        if (!p->alive) continue;
        if (p->type == P_BOMB) {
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
        ring((int)t->x, (int)t->y - 6, (int)(TDEF[t->type].range * lvl_range(t->lvl)), WHITE);
    }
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

    /* boss bar */
    if (boss_idx >= 0 && en[boss_idx].alive) {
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

/* build menu: 6 buttons in a 3x2 panel near the spot */
static void build_menu_rect(int *px, int *py)
{
    int x = spots[sel_spot].x - 54, y = spots[sel_spot].y - 82;
    if (y < 20) y = spots[sel_spot].y + 14;
    if (x < 2) x = 2;
    if (x > SCR_W - 110) x = SCR_W - 110;
    if (y > SCR_H - 74) y = SCR_H - 74;
    *px = x; *py = y;
}

static void draw_build_menu(void)
{
    int x0, y0;
    build_menu_rect(&x0, &y0);
    ring(spots[sel_spot].x, spots[sel_spot].y, 12, WHITE);
    round_rect(x0, y0, 108, 72, 6, RGB(70, 45, 25));
    round_rect(x0 + 2, y0 + 2, 104, 68, 5, RGB(110, 75, 45));
    for (int i = 0; i < T_COUNT; i++) {
        int bx = x0 + 4 + (i % 3) * 34, by = y0 + 4 + (i / 3) * 33;
        bool locked = !sv.tw_unlocked[i];
        bool afford = credits >= TDEF[i].cost;
        round_rect(bx, by, 32, 31, 4, locked ? RGB(50, 40, 35) : afford ? RGB(150, 110, 70) : RGB(90, 70, 55));
        if (!locked) draw_icon(i, bx + 16, by + 12, !afford);
        else text_center(bx + 16, by + 9, "?", 1, RGB(150, 150, 150));
        char b[16];
        sprintf(b, "%d", TDEF[i].cost);
        text(bx + 16 - text_width(b, 1) / 2, by + 23, b, 1, locked ? RGB(120, 120, 120) : afford ? RGB(255, 220, 60) : RGB(200, 90, 80));
    }
}

static void upgrade_menu_rect(int *px, int *py)
{
    tower_t *t = &tw[sel_tower];
    int x = (int)t->x - 60, y = (int)t->y - 78;
    if (y < 20) y = (int)t->y + 12;
    if (x < 2) x = 2;
    if (x > SCR_W - 122) x = SCR_W - 122;
    if (y > SCR_H - 64) y = SCR_H - 64;
    *px = x; *py = y;
}

static void draw_upgrade_menu(void)
{
    tower_t *t = &tw[sel_tower];
    int x0, y0;
    upgrade_menu_rect(&x0, &y0);
    round_rect(x0, y0, 120, 62, 6, RGB(70, 45, 25));
    round_rect(x0 + 2, y0 + 2, 116, 58, 5, RGB(110, 75, 45));
    char b[32];
    sprintf(b, "%s L%d", TDEF[t->type].name, t->lvl);
    text_shadow(x0 + 6, y0 + 6, b, 1, WHITE);
    if (t->lvl < 3) {
        int c = upgrade_cost(t->type, t->lvl);
        bool ok = credits >= c;
        round_rect(x0 + 6, y0 + 18, 108, 18, 4, ok ? RGB(40, 150, 60) : RGB(80, 80, 80));
        sprintf(b, "UPGRADE %d", c);
        text_shadow(x0 + 14, y0 + 24, b, 1, ok ? WHITE : RGB(180, 180, 180));
        draw_coin(x0 + 104, y0 + 27);
    } else {
        text_shadow(x0 + 26, y0 + 24, "MAX LEVEL", 1, RGB(255, 220, 60));
    }
    round_rect(x0 + 6, y0 + 39, 108, 18, 4, RGB(170, 50, 40));
    sprintf(b, "SELL +%d", t->invested * 7 / 10);
    text_shadow(x0 + 20, y0 + 45, b, 1, WHITE);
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

    if (sel_spot >= 0) {
        int x0, y0;
        build_menu_rect(&x0, &y0);
        if (x >= x0 && x < x0 + 108 && y >= y0 && y < y0 + 72) {
            int i = ((y - y0 - 4) / 33) * 3 + (x - x0 - 4) / 34;
            if (i >= 0 && i < T_COUNT) {
                if (!sv.tw_unlocked[i]) { show_banner("UNLOCK IN THE ARMORY"); snd_play(200, 150, 120, 0, 0.4f); }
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
        int x0, y0;
        upgrade_menu_rect(&x0, &y0);
        tower_t *t = &tw[sel_tower];
        if (x >= x0 && x < x0 + 120 && y >= y0 && y < y0 + 62) {
            if (y < y0 + 38 && t->lvl < 3) {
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
            } else if (y >= y0 + 38) {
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
static const pt_t NODES[NLEVELS] = {
    {40,190},{90,160},{60,115},{110,72},{170,96},{210,150},{260,190},{300,140},{260,92},{300,50},{350,84},{360,150},
};

static void parchment(void)
{
    for (int y = 0; y < SCR_H; y++) {
        for (int x = 0; x < SCR_W; x++) {
            uint32_t h = hash2(x / 3, y / 3);
            float vig = ((x - 200) * (x - 200)) / 60000.0f + ((y - 120) * (y - 120)) / 30000.0f;
            uint16_t c = lerp565(RGB(232, 210, 160), RGB(170, 130, 80), vig * 0.6f);
            if ((h & 7) == 0) c = shade565(c, 0.95f);
            g_scr[y * SCR_W + x] = c;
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

static int level_select(void)
{
    if (!menu_bg) {
        menu_bg = malloc(SCR_W * SCR_H * 2);
        uint16_t *s = g_scr;
        g_scr = menu_bg;
        parchment();
        for (int i = 0; i < NLEVELS - 1; i++) {
            for (int k = 0; k < 10; k += 2) {
                float t = k / 10.0f;
                disc((int)(NODES[i].x + (NODES[i + 1].x - NODES[i].x) * t), (int)(NODES[i].y + (NODES[i + 1].y - NODES[i].y) * t), 1, RGB(130, 90, 50));
            }
        }
        /* map doodles: trees and mountains */
        for (int i = 0; i < 26; i++) {
            int x = (int)(hash2(i, 1) % 380) + 10, y = (int)(hash2(i, 2) % 200) + 30;
            bool near = false;
            for (int k = 0; k < NLEVELS; k++) if (abs(NODES[k].x - x) < 22 && abs(NODES[k].y - y) < 22) near = true;
            if (near) continue;
            if (i & 1) { tri(x - 8, y + 6, x + 8, y + 6, x, y - 8, RGB(150, 120, 90)); tri(x - 3, y - 3, x + 3, y - 3, x, y - 8, RGB(240, 240, 240)); }
            else { disc(x, y, 5, RGB(90, 130, 60)); rect(x - 1, y + 4, 2, 4, RGB(110, 80, 50)); }
        }
        g_scr = s;
    }
    while (true) {
        input_update();
        blit(menu_bg);
        text_center(SCR_W / 2, 8, "IRON BASTION", 3, RGB(120, 40, 20));
        draw_gold(10, 226);
        for (int i = 0; i < NLEVELS; i++) {
            int x = NODES[i].x, y = NODES[i].y;
            bool open = i <= sv.unlocked;
            bool boss = is_boss_level(i);
            ellipse_blend(x + 2, y + 4, 11, 4, BLACK);
            disc(x, y, boss ? 11 : 9, open ? (boss ? RGB(170, 30, 30) : RGB(60, 110, 200)) : RGB(110, 100, 90));
            disc(x, y, boss ? 9 : 7, open ? (boss ? RGB(220, 60, 50) : RGB(90, 150, 240)) : RGB(140, 130, 120));
            char b[4];
            sprintf(b, "%d", i + 1);
            text_center(x, y - 3, open ? b : "?", 1, WHITE);
            if (boss) text_center(x, y - 20, "BOSS", 1, RGB(160, 30, 20));
            for (int s = 0; s < 3 && open; s++) draw_star(x - 8 + s * 8, y + 15, s < sv.stars[i]);
        }
        round_rect(SCR_W - 92, 204, 86, 30, 6, RGB(90, 55, 30));
        text_center(SCR_W - 49, 215, "ARMORY", 2, RGB(255, 220, 60));
        round_rect(4, 4, 50, 22, 6, RGB(90, 55, 30));
        text_center(29, 11, "< EXIT", 1, WHITE);
        plat_present();

        if (tap_in(0, 0, 60, 30)) return -1;
        if (tap_in(SCR_W - 96, 200, 96, 40)) return -2;
        for (int i = 0; i <= sv.unlocked && i < NLEVELS; i++) {
            if (tap_in(NODES[i].x - 14, NODES[i].y - 14, 28, 28)) { snd_play(600, 1200, 120, 0, 0.5f); return i; }
        }
    }
}

static void armory(void)
{
    int sel = 0;   /* 0..5 turrets, 6..8 perks */
    while (true) {
        input_update();
        blit(menu_bg);
        rect_dark(0, 0, SCR_W, SCR_H, 60);
        text_center(SCR_W / 2, 6, "ARMORY", 2, RGB(255, 230, 150));
        draw_gold(SCR_W - 90, 8);

        /* turret cards */
        for (int i = 0; i < T_COUNT; i++) {
            int x = 8 + (i % 3) * 64, y = 26 + (i / 3) * 62;
            bool own = sv.tw_unlocked[i];
            round_rect(x, y, 60, 58, 5, sel == i ? RGB(255, 220, 60) : RGB(70, 45, 25));
            round_rect(x + 2, y + 2, 56, 54, 4, own ? RGB(130, 95, 60) : RGB(80, 65, 50));
            draw_icon(i, x + 30, y + 22, !own);
            char b[12];
            if (own) sprintf(b, "%dC", TDEF[i].cost);
            else sprintf(b, "%dG", TDEF[i].unlock_gold);
            text_center(x + 30, y + 46, b, 1, own ? RGB(255, 255, 255) : RGB(255, 220, 60));
        }
        /* perks */
        for (int p = 0; p < 3; p++) {
            int x = 8 + p * 64, y = 152;
            round_rect(x, y, 60, 50, 5, sel == 6 + p ? RGB(255, 220, 60) : RGB(70, 45, 25));
            round_rect(x + 2, y + 2, 56, 46, 4, RGB(60, 70, 110));
            uint16_t col = p == 0 ? RGB(255, 120, 60) : p == 1 ? RGB(255, 220, 60) : RGB(240, 80, 90);
            if (p == 0) { thick_line(x + 22, y + 24, x + 38, y + 8, 4, col); disc(x + 38, y + 8, 3, WHITE); }
            else if (p == 1) { draw_coin(x + 24, y + 16); draw_coin(x + 34, y + 14); draw_coin(x + 29, y + 20); }
            else draw_heart(x + 30, y + 14);
            for (int r = 0; r < PERK_MAX[p]; r++) rect(x + 8 + r * 9, y + 30, 7, 4, r < sv.perk[p] ? col : RGB(40, 40, 60));
            char b[12];
            if (sv.perk[p] < PERK_MAX[p]) sprintf(b, "%dG", perk_cost(p, sv.perk[p]));
            else strcpy(b, "MAX");
            text_center(x + 30, y + 38, b, 1, RGB(255, 220, 60));
        }

        /* details panel */
        int px = 206, py = 26;
        round_rect(px, py, 188, 176, 6, RGB(70, 45, 25));
        round_rect(px + 2, py + 2, 184, 172, 5, RGB(240, 222, 180));
        char b[40];
        bool can = false;
        int price = 0;
        if (sel < T_COUNT) {
            const tdef_t *d = &TDEF[sel];
            text(px + 10, py + 10, d->name, 2, RGB(90, 40, 20));
            draw_icon(sel, px + 160, py + 30, false);
            sprintf(b, "BUILD COST  %d CREDITS", d->cost); text(px + 10, py + 52, b, 1, RGB(60, 40, 30));
            sprintf(b, "RANGE       %d", (int)d->range); text(px + 10, py + 64, b, 1, RGB(60, 40, 30));
            if (d->rate > 0) sprintf(b, "DAMAGE      %d X %.1f/S", (int)d->dmg, d->rate);
            else sprintf(b, "DAMAGE      %d PER SEC", (int)d->dmg);
            text(px + 10, py + 76, b, 1, RGB(60, 40, 30));
            if (d->splash > 0) { sprintf(b, "SPLASH      %d", (int)d->splash); text(px + 10, py + 88, b, 1, RGB(60, 40, 30)); }
            text(px + 10, py + 104, d->desc, 1, RGB(120, 60, 30));
            if (sv.tw_unlocked[sel]) text(px + 10, py + 150, "UNLOCKED", 2, RGB(40, 140, 60));
            else { can = sv.gold >= d->unlock_gold; price = d->unlock_gold; }
        } else {
            int p = sel - 6;
            text(px + 10, py + 10, PERK_NAME[p], 2, RGB(90, 40, 20));
            text(px + 10, py + 40, PERK_DESC[p], 1, RGB(60, 40, 30));
            text(px + 10, py + 52, "PER RANK. PERMANENT.", 1, RGB(60, 40, 30));
            sprintf(b, "RANK %d / %d", sv.perk[p], PERK_MAX[p]);
            text(px + 10, py + 70, b, 1, RGB(60, 40, 30));
            if (sv.perk[p] < PERK_MAX[p]) { price = perk_cost(p, sv.perk[p]); can = sv.gold >= price; }
            else text(px + 10, py + 150, "MAXED", 2, RGB(40, 140, 60));
        }
        if (price) {
            round_rect(px + 10, py + 140, 168, 26, 6, can ? RGB(40, 150, 60) : RGB(110, 110, 110));
            sprintf(b, "BUY  %d GOLD", price);
            text_center(px + 94, py + 149, b, 1, WHITE);
        }
        round_rect(8, 210, 70, 24, 6, RGB(90, 55, 30));
        text_center(43, 218, "< BACK", 1, WHITE);
        text(90, 212, "WIN LEVELS TO EARN GOLD.", 1, RGB(255, 240, 200));
        text(90, 224, "MORE STARS = MORE GOLD.", 1, RGB(255, 240, 200));
        plat_present();

        if (tap_in(0, 204, 84, 36)) return;
        for (int i = 0; i < T_COUNT; i++) if (tap_in(8 + (i % 3) * 64, 26 + (i / 3) * 62, 60, 58)) { sel = i; snd_play(900, 900, 30, 0, 0.3f); }
        for (int p = 0; p < 3; p++) if (tap_in(8 + p * 64, 152, 60, 50)) { sel = 6 + p; snd_play(900, 900, 30, 0, 0.3f); }
        if (price && tap_in(px + 10, py + 140, 168, 26)) {
            if (!can) { snd_play(200, 150, 150, 0, 0.4f); continue; }
            sv.gold -= price;
            if (sel < T_COUNT) sv.tw_unlocked[sel] = 1;
            else sv.perk[sel - 6]++;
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
            if (won) {
                stars = lives >= max_lives ? 3 : lives >= max_lives / 2 ? 2 : 1;
                gold = 40 + 15 * l + 15 * stars;
                if (sv.stars[l] >= stars) gold /= 2;          /* replays pay half */
                if (stars > sv.stars[l]) sv.stars[l] = (uint8_t)stars;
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
    if (!bg) bg = malloc(SCR_W * SCR_H * 2);
    while (true) {
        int l = level_select();
        if (l == -1) return;
        if (l == -2) { armory(); continue; }
        while (true) {
            int r = play_level(l);
            if (r == 0) break;
            if (r == 2) l++;
        }
    }
}
