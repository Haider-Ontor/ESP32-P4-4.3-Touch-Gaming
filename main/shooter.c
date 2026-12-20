/* STARFALL - an original vertical-scrolling space shooter for the arcade.
 *
 * Five sectors, each with its own scrolling backdrop and enemy mix, ending in a large multi-part boss
 * with phases and a health bar. Enemies drop coins and power-ups (weapon power, shield, bomb, hull
 * repair, rapid fire); coins buy permanent upgrades in the hangar between sectors. Drag anywhere to
 * fly (the ship moves with your finger, offset so it is never under it), fire is automatic, and the
 * bomb button clears the screen. Drawn at the panel's native 800x480: the play column is in the
 * middle with instrument panels either side. */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "esp_random.h"
#include "gfx.h"

#define PX0 100.0f              /* play column, logical */
#define PX1 300.0f
#define PCX 200.0f
#define TW 400                  /* backdrop tile, native pixels (seamless vertically) */
#define TH 960
#define PI 3.14159265f
#define BOMB_X 350
#define BOMB_Y 186
#define BOMB_R 30

static float frand(void) { return (esp_random() & 0xFFFF) / 65535.0f; }
static float frs(void) { return frand() * 2 - 1; }
static float clampf(float v, float a, float b) { return v < a ? a : v > b ? b : v; }
static float smooth(float t) { t = clampf(t, 0, 1); return t * t * (3 - 2 * t); }

/* ---------------- save: coins and upgrades ---------------- */
enum { UP_GUN, UP_SIDE, UP_MISSILE, UP_ARMOUR, UP_MAGNET, UP_BOMB, UP_N };
static const char *UP_NAME[UP_N] = { "MAIN GUN", "SIDE GUNS", "MISSILES", "ARMOUR", "MAGNET", "BOMBS" };
static const char *UP_DESC[UP_N] = { "START WITH MORE SHOTS", "WING PODS FIRE ANGLED", "HOMING ROCKETS", "MORE HULL", "PULLS IN PICKUPS", "MORE BOMBS PER SECTOR" };
static const uint8_t UP_MAX[UP_N] = { 4, 3, 3, 4, 3, 3 };
static const int UP_COST[5] = { 150, 350, 700, 1200, 1800 };
typedef struct { uint8_t ver, reached, up[UP_N]; int32_t coins, best; } save_t;
static save_t SV;
static void sv_save(void) { plat_save("sfall", &SV, sizeof SV); }

/* ---------------- sectors ---------------- */
typedef struct { const char *name, *boss; uint16_t c0, c1, c2, acc; float root; } sector_t;
static const sector_t SEC[5] = {
    { "OUTER RIM",     "THE WARDEN",      RGB(3, 5, 18),   RGB(28, 36, 104), RGB(130, 60, 170), RGB(90, 200, 255), 55.0f },
    { "ASTEROID BELT", "ROCKBREAKER",     RGB(10, 8, 8),   RGB(70, 52, 40),  RGB(150, 110, 70), RGB(255, 170, 70), 49.0f },
    { "GAS GIANT",     "STORMCALLER",     RGB(40, 14, 6),  RGB(170, 80, 30), RGB(240, 190, 120), RGB(255, 230, 120), 58.27f },
    { "FROST MOONS",   "GLACIER",         RGB(4, 14, 30),  RGB(40, 100, 150), RGB(200, 240, 255), RGB(140, 255, 240), 51.91f },
    { "HIVE CORE",     "THE HIVE QUEEN",  RGB(14, 2, 6),   RGB(90, 14, 30),  RGB(220, 70, 60),  RGB(255, 90, 140), 46.25f },
};
static int L;                   /* current sector 0..4 */

/* ---------------- backdrop: procedural tile, generated per sector ---------------- */
static uint16_t *s_tile, *s_hud;
static uint32_t hsh(int x, int y, int s)
{
    uint32_t h = (uint32_t)x * 374761393u + (uint32_t)y * 668265263u + (uint32_t)s * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return h ^ (h >> 16);
}
static float h01(int x, int y, int s) { return (hsh(x, y, s) & 0xFFFF) / 65535.0f; }
static float vn(float x, float y, int py, int s)          /* value noise, periodic in y with py cells */
{
    int ix = (int)floorf(x), iy = (int)floorf(y);
    float fx = x - ix, fy = y - iy;
    fx = fx * fx * (3 - 2 * fx); fy = fy * fy * (3 - 2 * fy);
    int y0 = ((iy % py) + py) % py, y1 = (y0 + 1) % py;
    float a = h01(ix, y0, s), b = h01(ix + 1, y0, s), c = h01(ix, y1, s), d = h01(ix + 1, y1, s);
    return a + (b - a) * fx + (c - a) * fy + (a - b - c + d) * fx * fy;
}
static float fbm(float x, float y, int py, int s)
{
    float t = 0, a = 0.5f;
    for (int o = 0; o < 4; o++) { t += a * vn(x, y, py, s + o * 31); x *= 2; y *= 2; py *= 2; a *= 0.5f; }
    return t / 0.9375f;
}
static void cellular(float x, float y, int py, int s, float *f1, float *f2)
{
    int ix = (int)floorf(x), iy = (int)floorf(y);
    float a = 9, b = 9;
    for (int j = -1; j <= 1; j++) for (int i = -1; i <= 1; i++) {
        int cx = ix + i, cy = iy + j, wy = ((cy % py) + py) % py;
        float px = cx + h01(cx, wy, s), qy = cy + h01(cx, wy, s + 7);
        float d = (px - x) * (px - x) + (qy - y) * (qy - y);
        if (d < a) { b = a; a = d; } else if (d < b) b = d;
    }
    *f1 = sqrtf(a); *f2 = sqrtf(b);
}
static void tile_disc(float cx, float cy, float r, uint16_t c, float shade)
{
    for (int y = (int)(cy - r); y <= (int)(cy + r); y++) {
        int wy = ((y % TH) + TH) % TH;
        for (int x = (int)(cx - r); x <= (int)(cx + r); x++) {
            if (x < 0 || x >= TW) continue;
            float dx = x - cx, dy = y - cy, d = dx * dx + dy * dy;
            if (d > r * r) continue;
            float lit = clampf(0.55f + (-dx - dy) / r * 0.35f * shade, 0.25f, 1.3f);
            s_tile[wy * TW + x] = shade565(c, lit);
        }
    }
}
static void build_tile(void)
{
    if (!s_tile) s_tile = malloc(TW * TH * 2);
    const sector_t *S = &SEC[L];
    for (int y = 0; y < TH; y++) {
        for (int x = 0; x < TW; x++) {
            float u = x / 120.0f, v = y / 120.0f;     /* 120-pixel cells: 8 per tile height, so it wraps */
            float n = fbm(u, v, 8, L * 101), m = fbm(u * 2 + 5, v * 2, 16, L * 101 + 9);
            uint16_t c;
            switch (L) {
            default:
            case 0: {                                           /* deep space with nebula */
                float neb = clampf((n - 0.42f) * 2.2f, 0, 1);
                c = lerp565(S->c0, S->c1, neb * 0.8f);
                c = lerp565(c, S->c2, clampf((m - 0.55f) * 2.5f, 0, 1) * neb);
                break;
            }
            case 1: {                                           /* dust lanes */
                float lane = 0.5f + 0.5f * sinf(x * 0.012f + n * 5);
                c = lerp565(S->c0, S->c1, clampf(n * lane * 1.2f - 0.15f, 0, 0.8f));
                c = lerp565(c, S->c2, clampf((m - 0.62f) * 2, 0, 0.5f));
                break;
            }
            case 2: {                                           /* gas giant cloud bands, flying over */
                float band = 0.5f + 0.5f * sinf(x * 0.03f + n * 6 + m * 2);
                c = lerp565(S->c0, S->c1, band * 0.85f);
                c = lerp565(c, S->c2, clampf((m - 0.5f) * 2.2f, 0, 1) * band);
                break;
            }
            case 3: {                                           /* ice sheet in plates */
                float f1, f2;
                cellular(x / 90.0f, y / 80.0f, 12, L * 7, &f1, &f2);
                float edge = clampf((f2 - f1) * 6, 0, 1);
                c = lerp565(S->c0, S->c1, 0.35f + n * 0.5f);
                c = lerp565(S->c2, c, 0.55f + 0.45f * edge);
                if (edge < 0.12f) c = shade565(c, 0.6f);
                break;
            }
            case 4: {                                           /* living hive: cells with membranes */
                float f1, f2;
                cellular(x / 60.0f, y / 60.0f, 16, L * 7, &f1, &f2);
                float edge = clampf((f2 - f1) * 5, 0, 1);
                c = lerp565(S->c1, S->c0, edge * 0.85f);
                c = lerp565(c, S->c2, clampf((0.15f - (f2 - f1)) * 5, 0, 1) * (0.4f + n * 0.6f));
                break;
            }
            }
            /* faint far stars baked in (not over the hive or the clouds) */
            if (L != 4 && L != 2 && (hsh(x, y, 77) & 1023) == 0) c = lerp565(c, WHITE, 0.4f + h01(x, y, 3) * 0.5f);
            s_tile[y * TW + x] = c;
        }
    }
    /* large set pieces */
    if (L == 0) { tile_disc(300, 300, 70, RGB(70, 90, 160), 1); tile_disc(80, 760, 26, RGB(160, 110, 90), 1); }
    if (L == 1) for (int k = 0; k < 9; k++) {
        float cx = h01(k, 1, 5) * TW, cy = h01(k, 2, 5) * TH, r = 18 + h01(k, 3, 5) * 40;
        tile_disc(cx, cy, r, RGB(90, 72, 58), 1);
        for (int q = 0; q < 4; q++) tile_disc(cx + (h01(k, q, 9) - 0.5f) * r, cy + (h01(k, q, 10) - 0.5f) * r, r * 0.18f, RGB(60, 48, 40), -1);
    }
    if (L == 3) tile_disc(90, 200, 54, RGB(170, 200, 220), 1);
}

/* side panels: brushed metal, drawn once */
static void build_hud(void)
{
    if (!s_hud) s_hud = malloc(800 * 480 * 2);
    for (int y = 0; y < 480; y++) for (int x = 0; x < 800; x++) {
        if (x >= 200 && x < 600) { s_hud[y * 800 + x] = 0; continue; }
        float n = h01(x / 3, y, 4) * 0.08f + h01(x, y / 9, 5) * 0.05f;
        uint16_t c = lerp565(RGB(22, 26, 36), RGB(34, 40, 54), n * 6 + (float)y / 2400);
        int ex = x < 200 ? 199 - x : x - 600;                  /* bevel next to the play column */
        if (ex < 3) c = RGB(90, 110, 140);
        else if (ex < 6) c = RGB(10, 12, 18);
        if ((x % 200 == 12 || x % 200 == 187) && (y % 120 == 14)) c = RGB(120, 130, 150);   /* rivets */
        s_hud[y * 800 + x] = c;
    }
}

/* ---------------- entities ---------------- */
enum { E_DART, E_SWOOP, E_GUN, E_SPIN, E_MINE, E_ROCK, E_KAMI };
typedef struct { bool on; uint8_t type, flash; float x, y, vx, vy, t, a, a0; int hp, fire, par; } enemy_t;
typedef struct { bool on; uint8_t kind; float x, y, vx, vy; } bullet_t;
typedef struct { bool on; float x, y, vx, vy; float life; } missile_t;
enum { PT_SPARK, PT_DEBRIS, PT_SMOKE, PT_FLASH, PT_RING };
typedef struct { float x, y, vx, vy, life, maxl, sz, a; uint16_t c; uint8_t kind; } part_t;
enum { PK_COIN, PK_GEM, PK_POWER, PK_SHIELD, PK_BOMB, PK_HULL, PK_RAPID };
typedef struct { bool on; uint8_t kind; float x, y, vx, vy, t; } pick_t;
#define NEN 48
#define NEB 320
#define NPB 160
#define NMS 16
#define NPT 360
#define NPK 48
static enemy_t EN[NEN];
static bullet_t EB[NEB], PB[NPB];
static missile_t MS[NMS];
static part_t PT[NPT];
static pick_t PK[NPK];
static int pt_next;

static struct {
    float x, y, hp, hpmax, shield, inv, rapid, bank;
    int power, bombs, fire_t, side_t, miss_t;
    bool dead;
} PL;

typedef struct { float dx, dy, r; int hp, hpmax, fire; uint8_t flash; bool alive; } bpart_t;
static struct {
    bool on, dying;
    float x, y, t, rot, die_t;
    int phase, hp, hpmax, fire, fire2, np;
    uint8_t flash;
    bpart_t p[4];
} BS;

static int score, run_coins, sec_coins;
static float shake, wflash, lvl_t, lvl_len, wave_t, warn_t, star_y[3];
static int st_n;                /* frames since sector start */
static float scroll;
static enum { G_PLAY, G_WARN, G_BOSS, G_CLEAR, G_DEAD } gst;
static float gst_t;
static int bomb_ring_t;
static float bomb_ring_x, bomb_ring_y;
static float sx, sy;            /* shake offset for this frame */

/* ---------------- sound ---------------- */
static void sfx_boom(float size) { snd_play(160 - size * 40, 40, 200 + (int)(size * 220), 0.9f, 0.25f + size * 0.25f); }
static void sfx_pick(int k) { snd_play(900 + k * 120, 1800 + k * 150, 90, 0, 0.35f); }
static int mus_step;
static void music_tick(void)
{
    static const int8_t BASS[2][16] = {
        { 0, -99, 0, 12, -99, 0, 10, -99, 0, -99, 0, 12, 7, -99, 5, 3 },
        { 0, 0, 12, 0, 3, 3, 15, 3, 5, 5, 17, 5, 7, 7, 19, 6 },
    };
    static const int8_t LEAD[16] = { 12, -99, 15, -99, 19, -99, 17, 15, 12, -99, 10, -99, 7, -99, 10, -99 };
    bool boss = gst == G_BOSS || gst == G_WARN;
    int frames = boss ? 7 : 8;
    if (st_n % frames) return;
    int s = mus_step++ & 15, bar = (mus_step >> 4) & 3;
    float root = SEC[L].root;
    int n = BASS[boss][s];
    if (n != -99) snd_play(root * powf(2, n / 12.0f), root * powf(2, n / 12.0f), 110, 0, boss ? 0.2f : 0.15f);
    if ((s & 3) == 2) snd_play(7000, 6000, 22, 1, 0.05f);
    if ((bar & 1) && LEAD[s] != -99) { float f = root * 4 * powf(2, LEAD[s] / 12.0f); snd_play(f, f, 120, 0, 0.06f); }
}

/* ---------------- spawning ---------------- */
static void part(float x, float y, float vx, float vy, float life, float sz, uint16_t c, uint8_t kind)
{
    part_t *p = &PT[pt_next];
    pt_next = (pt_next + 1) % NPT;
    *p = (part_t){ .x = x, .y = y, .vx = vx, .vy = vy, .life = life, .maxl = life, .sz = sz, .a = frand() * 6, .c = c, .kind = kind };
}
static void explode(float x, float y, float size, uint16_t c)
{
    part(x, y, 0, 0, 10 + size * 6, 6 + size * 10, WHITE, PT_FLASH);
    part(x, y, 0, 0, 16 + size * 6, 4 + size * 14, c, PT_RING);
    int n = 8 + (int)(size * 14);
    for (int i = 0; i < n; i++) {
        float a = frand() * 2 * PI, v = (0.8f + frand() * 2.6f) * (0.7f + size * 0.4f);
        part(x, y, cosf(a) * v, sinf(a) * v, 14 + frand() * 18, 1, i & 1 ? c : RGB(255, 230, 150), PT_SPARK);
    }
    for (int i = 0; i < 3 + (int)(size * 5); i++) {
        float a = frand() * 2 * PI, v = 0.4f + frand() * 1.4f;
        part(x, y, cosf(a) * v, sinf(a) * v, 30 + frand() * 30, 1.5f + frand() * 2 * (0.5f + size), shade565(c, 0.6f), PT_DEBRIS);
    }
    for (int i = 0; i < 2 + (int)(size * 4); i++)
        part(x + frs() * 4 * size, y + frs() * 4 * size, frs() * 0.3f, -0.2f - frand() * 0.3f, 40 + frand() * 30, 3 + size * 5, RGB(70, 60, 60), PT_SMOKE);
    shake = fmaxf(shake, 1.5f + size * 3);
    sfx_boom(size);
}
static void eb_spawn(float x, float y, float vx, float vy, uint8_t kind)
{
    for (int i = 0; i < NEB; i++) if (!EB[i].on) { EB[i] = (bullet_t){ .on = true, .kind = kind, .x = x, .y = y, .vx = vx, .vy = vy }; return; }
}
static void pb_spawn(float x, float y, float vx, float vy, uint8_t kind)
{
    for (int i = 0; i < NPB; i++) if (!PB[i].on) { PB[i] = (bullet_t){ .on = true, .kind = kind, .x = x, .y = y, .vx = vx, .vy = vy }; return; }
}
static void aimed(float x, float y, float spd, int n, float spread, uint8_t kind)
{
    float a = atan2f(PL.y - y, PL.x - x);
    for (int k = 0; k < n; k++) { float aa = a + (k - (n - 1) * 0.5f) * spread; eb_spawn(x, y, cosf(aa) * spd, sinf(aa) * spd, kind); }
}
static void ringshot(float x, float y, float spd, int n, float off, uint8_t kind)
{
    for (int k = 0; k < n; k++) { float a = off + k * 2 * PI / n; eb_spawn(x, y, cosf(a) * spd, sinf(a) * spd, kind); }
}
static float bspd(void) { return 1.25f + L * 0.14f; }
static void pick_spawn(float x, float y, uint8_t kind)
{
    for (int i = 0; i < NPK; i++) if (!PK[i].on) { PK[i] = (pick_t){ .on = true, .kind = kind, .x = x, .y = y, .vx = frs() * 0.8f, .vy = -0.8f - frand() * 0.8f, .t = 0 }; return; }
}
static enemy_t *spawn(uint8_t type, float x, float y, float vx, float vy, int par)
{
    for (int i = 0; i < NEN; i++) if (!EN[i].on) {
        enemy_t *e = &EN[i];
        static const int HP[7] = { 3, 4, 30, 18, 6, 7, 5 };
        *e = (enemy_t){ .on = true, .type = type, .x = x, .y = y, .vx = vx, .vy = vy, .a0 = x, .par = par };
        e->hp = HP[type] + (type == E_GUN ? L * 7 : type == E_SPIN ? L * 4 : L / 2);
        if (type == E_ROCK && par) e->hp = 18 + L * 2;
        e->fire = type == E_DART || type == E_SWOOP ? (frand() < 0.25f + L * 0.15f ? 30 + (int)(frand() * 90) : 0) : 50 + (int)(frand() * 40);
        return e;
    }
    return NULL;
}
static void spawn_wave(void)
{
    /* weights by sector: line, snake, gunship, spinner, mines, rocks, kamikaze */
    static const uint8_t W[5][7] = {
        { 6, 5, 2, 1, 2, 0, 0 }, { 4, 3, 2, 1, 1, 6, 0 }, { 4, 5, 3, 3, 2, 0, 1 }, { 4, 4, 3, 3, 3, 2, 2 }, { 3, 4, 3, 3, 2, 0, 5 },
    };
    int tot = 0;
    for (int k = 0; k < 7; k++) tot += W[L][k];
    int r = (int)(frand() * tot), w = 0;
    while (r >= W[L][w]) r -= W[L][w++];
    float cx = PX0 + 30 + frand() * (PX1 - PX0 - 60);
    switch (w) {
    case 0: {                                                 /* V or line of darts */
        bool vee = frand() < 0.5f;
        int n = 5 + (L > 2);
        for (int i = 0; i < n; i++) {
            float o = (i - (n - 1) * 0.5f);
            spawn(E_DART, clampf(cx + o * 14, PX0 + 10, PX1 - 10), -10 - (vee ? fabsf(o) * 12 : 0), 0, 1.1f + L * 0.08f, i);
        }
        break;
    }
    case 1: {                                                 /* snake of swoopers */
        int dir = frand() < 0.5f ? 1 : -1;
        float x0 = dir > 0 ? PX0 + 40 : PX1 - 40;
        for (int i = 0; i < 6; i++) { enemy_t *e = spawn(E_SWOOP, x0, -10 - i * 18, 0, 1.15f, dir); if (e) e->t = -i * 6; }
        break;
    }
    case 2:
        spawn(E_GUN, cx, -24, 0, 0.9f, (int)(frand() * 30));
        spawn(E_DART, cx - 26, -40, 0, 1.2f, 0); spawn(E_DART, cx + 26, -40, 0, 1.2f, 1);
        break;
    case 3:
        spawn(E_SPIN, cx, -16, 0, 0.8f, 0);
        if (L >= 3) spawn(E_SPIN, cx > PCX ? cx - 70 : cx + 70, -40, 0, 0.8f, 1);
        break;
    case 4:
        for (int i = 0; i < 5; i++) spawn(E_MINE, PX0 + 15 + frand() * (PX1 - PX0 - 30), -10 - frand() * 60, frs() * 0.2f, 0.45f + frand() * 0.2f, 0);
        break;
    case 5:
        for (int i = 0; i < 6; i++) spawn(E_ROCK, PX0 + 10 + frand() * (PX1 - PX0 - 20), -14 - frand() * 80, frs() * 0.4f, 0.6f + frand() * 0.6f, frand() < 0.4f);
        break;
    case 6:
        for (int i = 0; i < 4; i++) spawn(E_KAMI, PX0 + 25 + i * 50 + frs() * 10, -10 - i * 10, 0, 1.6f, 0);
        break;
    }
}

/* ---------------- boss ---------------- */
static void boss_start(void)
{
    memset(&BS, 0, sizeof BS);
    BS.on = true;
    BS.x = PCX; BS.y = -70;
    BS.np = L >= 3 ? 4 : L >= 1 ? 3 : 2;
    static const float LAY[4][2] = { { -38, 4 }, { 38, 4 }, { 0, 26 }, { 0, -22 } };
    for (int i = 0; i < BS.np; i++) {
        int hp = 140 + L * 70;
        BS.p[i] = (bpart_t){ .dx = LAY[i][0], .dy = LAY[i][1], .r = 9, .hp = hp, .hpmax = hp, .fire = 60 + i * 17, .alive = true };
    }
    if (BS.np == 3) { BS.p[2].dy = 24; }
    BS.hpmax = BS.hp = 520 + L * 330;
    BS.phase = 1;
}
static int boss_total(void)
{
    int t = BS.hp;
    for (int i = 0; i < BS.np; i++) if (BS.p[i].alive) t += BS.p[i].hp;
    return t;
}
static int boss_total_max(void)
{
    int t = BS.hpmax;
    for (int i = 0; i < BS.np; i++) t += BS.p[i].hpmax;
    return t;
}
static bool boss_parts_alive(void)
{
    for (int i = 0; i < BS.np; i++) if (BS.p[i].alive) return true;
    return false;
}
static void boss_kill(void)
{
    BS.dying = true; BS.die_t = 0;
    for (int i = 0; i < NEB; i++) EB[i].on = false;
}
static void boss_damage(int pi, int dmg, float hx, float hy)
{
    if (BS.dying || BS.y < 30) return;
    if (pi >= 0) {
        bpart_t *p = &BS.p[pi];
        p->hp -= dmg; p->flash = 3;
        if (p->hp <= 0) {
            p->alive = false;
            explode(BS.x + p->dx, BS.y + p->dy, 1.6f, SEC[L].acc);
            for (int k = 0; k < 6; k++) pick_spawn(BS.x + p->dx, BS.y + p->dy, PK_COIN);
            pick_spawn(BS.x + p->dx, BS.y + p->dy, frand() < 0.5f ? PK_POWER : PK_HULL);
            score += 500;
        }
        return;
    }
    if (boss_parts_alive()) {                                /* armoured until the turrets are down */
        part(hx, hy, frs(), -1, 8, 1, RGB(200, 200, 255), PT_SPARK);
        return;
    }
    BS.hp -= dmg; BS.flash = 3;
    if (BS.hp <= 0) { BS.hp = 0; boss_kill(); }
}
static void boss_update(void)
{
    if (!BS.on) return;
    BS.t += 1;
    if (BS.flash) BS.flash--;
    for (int i = 0; i < BS.np; i++) if (BS.p[i].flash) BS.p[i].flash--;
    if (BS.dying) {
        BS.die_t += 1;
        if ((int)BS.die_t % 7 == 0) explode(BS.x + frs() * 40, BS.y + frs() * 24, 1 + frand(), (int)BS.die_t & 8 ? WHITE : SEC[L].acc);
        if (BS.die_t > 120) {
            explode(BS.x, BS.y, 4, WHITE);
            wflash = 1;
            for (int k = 0; k < 30; k++) pick_spawn(BS.x + frs() * 30, BS.y + frs() * 20, k < 6 ? PK_GEM : PK_COIN);
            score += 5000 * (L + 1);
            BS.on = false;
            gst = G_CLEAR; gst_t = 0;
        }
        return;
    }
    if (BS.y < 54) { BS.y += 0.5f; return; }                 /* entry */
    float frac = (float)boss_total() / boss_total_max();
    BS.phase = boss_parts_alive() ? 1 : frac > 0.22f ? 2 : 3;
    float spd = BS.phase == 3 ? 0.018f : 0.010f;
    BS.x = PCX + sinf(BS.t * spd) * (BS.phase == 3 ? 62 : 48);
    BS.y = 54 + sinf(BS.t * 0.023f) * 6;
    float s = bspd();
    for (int i = 0; i < BS.np; i++) {                        /* turrets: aimed bursts */
        bpart_t *p = &BS.p[i];
        if (!p->alive) continue;
        if (--p->fire <= 0) {
            p->fire = 70 - L * 6 + (int)(frand() * 20);
            aimed(BS.x + p->dx, BS.y + p->dy + 6, s, 3, 0.2f, 1);
        }
    }
    if (--BS.fire <= 0) {
        if (BS.phase == 1) { BS.fire = 100 - L * 8; for (int k = 0; k < 7; k++) { float a = PI / 2 + (k - 3) * 0.2f; eb_spawn(BS.x, BS.y + 16, cosf(a) * s * 0.9f, sinf(a) * s * 0.9f, 0); } }
        else if (BS.phase == 2) { BS.fire = 5 - (L >= 3); float a = BS.rot; BS.rot += 0.33f; eb_spawn(BS.x, BS.y + 8, cosf(a) * s * 0.85f, sinf(a) * s * 0.85f, 0); if (L >= 2) eb_spawn(BS.x, BS.y + 8, cosf(a + PI) * s * 0.85f, sinf(a + PI) * s * 0.85f, 0); }
        else { BS.fire = 48 - L * 3; ringshot(BS.x, BS.y + 8, s * 0.9f, 14 + L * 2, BS.rot, 1); BS.rot += 0.2f; }
    }
    if (BS.phase >= 2 && --BS.fire2 <= 0) { BS.fire2 = 110 - L * 10; aimed(BS.x, BS.y + 14, s * 1.3f, BS.phase == 3 ? 5 : 3, 0.12f, 2); }
}

/* ---------------- player ---------------- */
static void player_reset(bool newrun)
{
    PL.hpmax = 100 + SV.up[UP_ARMOUR] * 30;
    PL.hp = PL.hpmax;
    if (newrun) PL.power = 1 + SV.up[UP_GUN];
    if (PL.power < 1 + SV.up[UP_GUN]) PL.power = 1 + SV.up[UP_GUN];
    PL.bombs = 1 + SV.up[UP_BOMB];
    PL.x = PCX; PL.y = 205;
    PL.shield = 0; PL.inv = 90; PL.rapid = 0; PL.dead = false; PL.bank = 0;
    PL.fire_t = PL.side_t = PL.miss_t = 0;
}
static void player_hurt(float dmg)
{
    if (PL.inv > 0 || PL.dead) return;
    if (PL.shield > 0) { PL.shield = fmaxf(PL.shield - 1.5f, 0); snd_play(1200, 400, 90, 0.2f, 0.3f); PL.inv = 20; return; }
    PL.hp -= dmg; PL.inv = 70; shake = fmaxf(shake, 4);
    snd_play(300, 80, 220, 0.6f, 0.5f);
    if (PL.power > 1 + SV.up[UP_GUN] && dmg >= 15) PL.power--;          /* a big hit costs a weapon level */
    if (PL.hp <= 0) {
        PL.hp = 0; PL.dead = true;
        explode(PL.x, PL.y, 3, RGB(120, 200, 255));
        gst = G_DEAD; gst_t = 0;
    }
}
static void do_bomb(void)
{
    if (PL.bombs <= 0 || PL.dead || gst == G_CLEAR) return;
    PL.bombs--;
    wflash = 0.8f;
    bomb_ring_t = 40; bomb_ring_x = PL.x; bomb_ring_y = PL.y;
    for (int i = 0; i < NEB; i++) if (EB[i].on) { part(EB[i].x, EB[i].y, 0, -0.5f, 12, 1, RGB(255, 220, 120), PT_SPARK); EB[i].on = false; }
    for (int i = 0; i < NEN; i++) if (EN[i].on && EN[i].y > -10) { EN[i].hp -= 40; EN[i].flash = 4; }
    if (BS.on && !BS.dying) {
        int best = -1;
        for (int i = 0; i < BS.np; i++) if (BS.p[i].alive) { best = i; break; }
        boss_damage(best, best >= 0 ? 90 : 110, BS.x, BS.y);
    }
    PL.inv = fmaxf(PL.inv, 60);
    shake = 8;
    snd_play(90, 30, 900, 1, 0.9f);
    snd_play(400, 60, 700, 0.3f, 0.6f);
}
static void player_fire(void)
{
    int rate = PL.rapid > 0 ? 4 : PL.power >= 5 ? 5 : 6;
    if (++PL.fire_t >= rate) {
        PL.fire_t = 0;
        float x = PL.x, y = PL.y - 9, v = -6.5f;
        switch (PL.power) {
        case 1: pb_spawn(x, y, 0, v, 0); break;
        case 2: pb_spawn(x - 3, y, 0, v, 0); pb_spawn(x + 3, y, 0, v, 0); break;
        case 3: pb_spawn(x, y - 2, 0, v, 0); pb_spawn(x - 5, y, 0, v, 0); pb_spawn(x + 5, y, 0, v, 0); break;
        case 4: pb_spawn(x - 3, y, 0, v, 0); pb_spawn(x + 3, y, 0, v, 0); pb_spawn(x - 6, y + 2, -0.7f, v, 0); pb_spawn(x + 6, y + 2, 0.7f, v, 0); break;
        default:
            pb_spawn(x, y - 2, 0, v, 0); pb_spawn(x - 5, y, 0, v, 0); pb_spawn(x + 5, y, 0, v, 0);
            pb_spawn(x - 7, y + 2, -0.8f, v, 0); pb_spawn(x + 7, y + 2, 0.8f, v, 0);
            pb_spawn(x - 8, y + 3, -1.6f, v * 0.95f, 0); pb_spawn(x + 8, y + 3, 1.6f, v * 0.95f, 0);
            break;
        }
        static int sn;
        if ((sn++ & 3) == 0) snd_play(1500, 700, 35, 0.15f, 0.08f);
    }
    int sl = SV.up[UP_SIDE];
    if (sl && ++PL.side_t >= (sl >= 3 ? 8 : 12)) {
        PL.side_t = 0;
        for (int d = -1; d <= 1; d += 2) {
            pb_spawn(PL.x + d * 14, PL.y - 2, d * 0.9f, -5.5f, 1);
            if (sl >= 2) pb_spawn(PL.x + d * 14, PL.y - 2, d * 0.2f, -6, 1);
        }
    }
    int ml = SV.up[UP_MISSILE];
    if (ml && ++PL.miss_t >= (ml == 1 ? 70 : ml == 2 ? 50 : 34)) {
        PL.miss_t = 0;
        for (int d = -1; d <= 1; d += 2)
            for (int i = 0; i < NMS; i++) if (!MS[i].on) { MS[i] = (missile_t){ .on = true, .x = PL.x + d * 8, .y = PL.y, .vx = d * 1.6f, .vy = 0.5f, .life = 150 }; break; }
        snd_play(500, 900, 120, 0.5f, 0.12f);
    }
}

/* ---------------- update ---------------- */
static void kill_enemy(enemy_t *e)
{
    e->on = false;
    float size = e->type == E_GUN ? 1.8f : e->type == E_SPIN ? 1.4f : e->type == E_ROCK && e->par ? 1.2f : 0.7f;
    explode(e->x, e->y, size, e->type == E_ROCK ? RGB(160, 120, 90) : SEC[L].acc);
    static const int PTS[7] = { 100, 120, 1000, 700, 150, 120, 200 };
    score += PTS[e->type];
    int coins = e->type == E_GUN ? 8 : e->type == E_SPIN ? 6 : 1 + (frand() < 0.4f);
    for (int k = 0; k < coins; k++) pick_spawn(e->x, e->y, PK_COIN);
    float r = frand();
    if (e->type == E_GUN || e->type == E_SPIN) r *= 0.3f;
    if (r < 0.06f) pick_spawn(e->x, e->y, PK_POWER);
    else if (r < 0.085f) pick_spawn(e->x, e->y, PK_SHIELD);
    else if (r < 0.105f) pick_spawn(e->x, e->y, PK_BOMB);
    else if (r < 0.135f) pick_spawn(e->x, e->y, PK_HULL);
    else if (r < 0.155f) pick_spawn(e->x, e->y, PK_RAPID);
    if (e->type == E_MINE && L >= 1) ringshot(e->x, e->y, bspd() * 0.8f, 8, frand(), 0);
    if (e->type == E_ROCK && e->par) for (int d = -1; d <= 1; d += 2) spawn(E_ROCK, e->x, e->y, d * 0.7f, e->vy * 0.8f, 0);
}
static void enemy_update(enemy_t *e)
{
    e->t += 1;
    if (e->flash) e->flash--;
    float s = bspd();
    switch (e->type) {
    case E_DART:
        e->y += e->vy; e->x += sinf(e->t * 0.05f + e->par) * 0.5f;
        if (e->fire && --e->fire == 0) aimed(e->x, e->y + 5, s, 1, 0, 0);
        break;
    case E_SWOOP:
        if (e->t < 0) break;
        e->y += e->vy; e->x = e->a0 + sinf(e->t * 0.035f) * 55 * e->par;
        e->a = cosf(e->t * 0.035f) * e->par;
        if (e->fire && --e->fire == 0) aimed(e->x, e->y + 5, s, 1, 0, 0);
        break;
    case E_GUN:
        if (e->t < 520) { e->y += (60 + e->par - e->y) * 0.02f; e->x = clampf(e->a0 + sinf(e->t * 0.012f) * 40, PX0 + 22, PX1 - 22); }
        else e->y += 1.0f;
        if (--e->fire <= 0) { e->fire = 75 - L * 7; aimed(e->x - 9, e->y + 10, s, 2, 0.15f, 1); aimed(e->x + 9, e->y + 10, s, 2, 0.15f, 1); }
        break;
    case E_SPIN:
        if (e->t < 330) e->y += (70 - e->y) * 0.025f; else e->y += 0.9f;
        e->a += 0.05f;
        if (e->t > 60 && e->t < 330 && --e->fire <= 0) { e->fire = 10 - (L >= 3) * 2; ringshot(e->x, e->y, s * 0.75f, L >= 3 ? 6 : 4, e->a, 0); }
        break;
    case E_MINE:
        e->x += e->vx; e->y += e->vy; e->a += 0.04f;
        break;
    case E_ROCK:
        e->x += e->vx; e->y += e->vy; e->a += 0.02f + e->vx * 0.02f;
        if (e->x < PX0 + 6 || e->x > PX1 - 6) e->vx = -e->vx;
        break;
    case E_KAMI:
        if (e->t < 45) e->y += e->vy * (1 - e->t / 45.0f);
        else if (e->t == 45) { float a = atan2f(PL.y - e->y, PL.x - e->x); e->vx = cosf(a) * 3.2f; e->vy = sinf(a) * 3.2f; snd_play(300, 900, 200, 0.3f, 0.15f); }
        else { e->x += e->vx; e->y += e->vy; if ((int)e->t % 2 == 0) part(e->x, e->y - 4, 0, -0.3f, 14, 2, RGB(255, 90, 60), PT_SMOKE); }
        break;
    }
    if (e->y > 262 || e->y < -140 || e->x < PX0 - 50 || e->x > PX1 + 50) e->on = false;
    if (e->hp <= 0 && e->on) kill_enemy(e);
}
static float erad(const enemy_t *e)
{
    switch (e->type) { case E_GUN: return 15; case E_SPIN: return 10; case E_ROCK: return e->par ? 11 : 6; case E_MINE: return 6; default: return 6; }
}
static void step(void)
{
    st_n++;
    music_tick();
    scroll += 1.2f + L * 0.1f;
    for (int k = 0; k < 3; k++) star_y[k] += 0.4f + k * 0.8f;
    if (shake > 0) shake *= 0.88f;
    if (wflash > 0) wflash -= 0.03f;
    if (bomb_ring_t > 0) bomb_ring_t--;
    gst_t += 1.0f / 60;

    /* sector timeline */
    if (gst == G_PLAY) {
        lvl_t += 1.0f / 60;
        if (lvl_t < lvl_len) {
            wave_t -= 1.0f / 60;
            float gap = clampf(3.4f - L * 0.25f - lvl_t / lvl_len * 1.0f, 1.4f, 4);
            if (wave_t <= 0) { spawn_wave(); wave_t = gap + frand() * 0.8f; }
        } else {
            int alive = 0;
            for (int i = 0; i < NEN; i++) alive += EN[i].on;
            if (!alive || lvl_t > lvl_len + 8) { gst = G_WARN; gst_t = 0; warn_t = 0; }
        }
    } else if (gst == G_WARN) {
        if (((int)(gst_t * 60)) % 40 == 0) snd_play(520, 880, 420, 0, 0.4f);
        if (gst_t > 3.2f) { gst = G_BOSS; gst_t = 0; boss_start(); }
    }

    /* player */
    if (!PL.dead) {
        if (PL.inv > 0) PL.inv -= 1;
        if (PL.shield > 0) PL.shield -= 1.0f / 60;
        if (PL.rapid > 0) PL.rapid -= 1.0f / 60;
        if (gst != G_CLEAR) player_fire();
        PL.bank *= 0.85f;
        if ((st_n & 1) == 0) part(PL.x + frs() * 1.5f, PL.y + 9, frs() * 0.2f, 1.6f, 9, 2.2f, RGB(120, 200, 255), PT_SMOKE);
    }
    for (int i = 0; i < NPB; i++) {
        bullet_t *b = &PB[i];
        if (!b->on) continue;
        b->x += b->vx; b->y += b->vy;
        if (b->y < -10 || b->x < PX0 - 10 || b->x > PX1 + 10) { b->on = false; continue; }
        int dmg = b->kind == 1 ? 1 : 1;
        for (int j = 0; j < NEN && b->on; j++) {
            enemy_t *e = &EN[j];
            if (!e->on || e->y < -6) continue;
            float r = erad(e);
            if (fabsf(b->x - e->x) < r && fabsf(b->y - e->y) < r + 3) {
                e->hp -= dmg; e->flash = 2; b->on = false;
                part(b->x, b->y, frs() * 0.8f, -0.5f, 7, 1, RGB(255, 240, 180), PT_SPARK);
                if (e->hp <= 0) kill_enemy(e);
            }
        }
        if (b->on && BS.on && !BS.dying) {
            for (int k = 0; k < BS.np && b->on; k++) {
                bpart_t *p = &BS.p[k];
                if (p->alive && fabsf(b->x - (BS.x + p->dx)) < p->r + 1 && fabsf(b->y - (BS.y + p->dy)) < p->r + 3) { boss_damage(k, dmg, b->x, b->y); b->on = false; }
            }
            if (b->on && fabsf(b->x - BS.x) < 26 && fabsf(b->y - BS.y) < 18) { boss_damage(-1, dmg, b->x, b->y); b->on = false; }
        }
    }
    for (int i = 0; i < NMS; i++) {                          /* homing missiles */
        missile_t *m = &MS[i];
        if (!m->on) continue;
        float tx = 0, ty = -999, bd = 1e9;
        for (int j = 0; j < NEN; j++) if (EN[j].on && EN[j].y > 0) {
            float d = (EN[j].x - m->x) * (EN[j].x - m->x) + (EN[j].y - m->y) * (EN[j].y - m->y);
            if (d < bd) { bd = d; tx = EN[j].x; ty = EN[j].y; }
        }
        if (BS.on && !BS.dying && BS.y > 30) {
            int k = -1;
            for (int q = 0; q < BS.np; q++) if (BS.p[q].alive) { k = q; break; }
            float bx = BS.x + (k >= 0 ? BS.p[k].dx : 0), by = BS.y + (k >= 0 ? BS.p[k].dy : 0);
            float d = (bx - m->x) * (bx - m->x) + (by - m->y) * (by - m->y);
            if (d < bd) { bd = d; tx = bx; ty = by; }
        }
        if (ty > -999) {
            float a = atan2f(ty - m->y, tx - m->x), v = 4.2f;
            m->vx += (cosf(a) * v - m->vx) * 0.12f; m->vy += (sinf(a) * v - m->vy) * 0.12f;
        } else m->vy -= 0.2f;
        m->x += m->vx; m->y += m->vy;
        if ((st_n & 1) == 0) part(m->x, m->y, 0, 0, 12, 1.6f, RGB(200, 200, 200), PT_SMOKE);
        if (--m->life <= 0 || m->y < -10 || m->y > 250) { m->on = false; continue; }
        for (int j = 0; j < NEN; j++) {
            enemy_t *e = &EN[j];
            if (e->on && fabsf(m->x - e->x) < erad(e) && fabsf(m->y - e->y) < erad(e)) { e->hp -= 4; e->flash = 3; m->on = false; explode(m->x, m->y, 0.3f, RGB(255, 200, 100)); if (e->hp <= 0) kill_enemy(e); break; }
        }
        if (m->on && BS.on && !BS.dying) {
            for (int k = 0; k < BS.np && m->on; k++) {
                bpart_t *p = &BS.p[k];
                if (p->alive && fabsf(m->x - (BS.x + p->dx)) < p->r + 2 && fabsf(m->y - (BS.y + p->dy)) < p->r + 2) { boss_damage(k, 4, m->x, m->y); m->on = false; explode(m->x, m->y, 0.3f, RGB(255, 200, 100)); }
            }
            if (m->on && fabsf(m->x - BS.x) < 26 && fabsf(m->y - BS.y) < 18) { boss_damage(-1, 4, m->x, m->y); m->on = false; explode(m->x, m->y, 0.3f, RGB(255, 200, 100)); }
        }
    }
    for (int i = 0; i < NEN; i++) {
        if (!EN[i].on) continue;
        enemy_update(&EN[i]);
        enemy_t *e = &EN[i];
        if (e->on && !PL.dead && fabsf(e->x - PL.x) < erad(e) + 4 && fabsf(e->y - PL.y) < erad(e) + 5) {
            player_hurt(25);
            if (e->type != E_GUN && e->type != E_SPIN) { e->hp = 0; kill_enemy(e); }
        }
    }
    boss_update();
    for (int i = 0; i < NEB; i++) {
        bullet_t *b = &EB[i];
        if (!b->on) continue;
        b->x += b->vx; b->y += b->vy;
        if (b->y > 250 || b->y < -20 || b->x < PX0 - 8 || b->x > PX1 + 8) { b->on = false; continue; }
        float r = b->kind == 1 ? 3.2f : b->kind == 2 ? 2.2f : 2.2f;
        if (!PL.dead && fabsf(b->x - PL.x) < r + 2.2f && fabsf(b->y - PL.y) < r + 2.6f) { b->on = false; player_hurt(b->kind == 1 ? 18 : 12); }
    }
    /* pickups */
    float mag = 22 + SV.up[UP_MAGNET] * 28;
    for (int i = 0; i < NPK; i++) {
        pick_t *p = &PK[i];
        if (!p->on) continue;
        p->t += 1;
        p->vy = fminf(p->vy + 0.04f, 0.9f); p->vx *= 0.96f;
        float dx = PL.x - p->x, dy = PL.y - p->y, d = sqrtf(dx * dx + dy * dy);
        if (!PL.dead && (d < mag || gst == G_CLEAR)) { float k = gst == G_CLEAR ? 0.18f : 0.12f; p->vx += dx / (d + 1) * 3.5f * k; p->vy += dy / (d + 1) * 3.5f * k; p->vx *= 0.9f; p->vy *= 0.9f; }
        p->x += p->vx; p->y += p->vy;
        if (p->y > 250) { p->on = false; continue; }
        if (!PL.dead && d < 9) {
            p->on = false;
            switch (p->kind) {
            case PK_COIN: run_coins += 5; sec_coins += 5; SV.coins += 5; snd_play(1800, 2400, 40, 0, 0.12f); break;
            case PK_GEM: run_coins += 40; sec_coins += 40; SV.coins += 40; sfx_pick(4); break;
            case PK_POWER: if (PL.power < 5) PL.power++; else score += 2000; sfx_pick(0); break;
            case PK_SHIELD: PL.shield = 9; sfx_pick(1); break;
            case PK_BOMB: if (PL.bombs < 9) PL.bombs++; sfx_pick(2); break;
            case PK_HULL: PL.hp = fminf(PL.hp + PL.hpmax * 0.3f, PL.hpmax); sfx_pick(3); break;
            case PK_RAPID: PL.rapid = 10; sfx_pick(5); break;
            }
            if (p->kind > PK_GEM) part(PL.x, PL.y, 0, 0, 16, 18, RGB(255, 255, 200), PT_RING);
        }
    }
    for (int i = 0; i < NPT; i++) {
        part_t *p = &PT[i];
        if (p->life <= 0) continue;
        p->life -= 1; p->x += p->vx; p->y += p->vy;
        if (p->kind == PT_DEBRIS) { p->vy += 0.02f; p->a += 0.2f; }
        if (p->kind == PT_SPARK) { p->vx *= 0.95f; p->vy *= 0.95f; }
        if (p->kind == PT_SMOKE) { p->vx *= 0.97f; p->vy *= 0.97f; }
    }
}

/* ---------------- drawing ---------------- */
static void draw_backdrop(void)
{
    int off = (int)(scroll * 2) % TH;
    for (int y = 0; y < 480; y++) {
        int sy2 = ((y - off) % TH + TH) % TH;
        memcpy(g_scr + y * 800 + 200, s_tile + sy2 * TW, TW * 2);
    }
    /* parallax stars over the backdrop */
    for (int k = 0; k < 3; k++) {
        uint16_t c = k == 0 ? RGB(110, 110, 140) : k == 1 ? RGB(180, 180, 210) : WHITE;
        for (int i = 0; i < 18; i++) {
            float x = PX0 + h01(i, k, 11) * (PX1 - PX0);
            float y = fmodf(h01(i, k, 12) * 240 + star_y[k], 240);
            if (k == 2) thick_line(x, y, x, y - 3, 0.6f, c);
            else pset_f(x, y, c);
        }
    }
}
static void draw_ship(float x, float y, float bank, float sc, bool blink)
{
    if (blink) return;
    uint16_t hull = RGB(200, 210, 225), dark = RGB(80, 90, 110), acc = RGB(40, 140, 255);
    float b = bank * 3 * sc;
    /* engine flame */
    float fl = 4 + (plat_ms() / 30 % 3);
    tri(x - 2.5f * sc, y + 6 * sc, x + 2.5f * sc, y + 6 * sc, x, y + (6 + fl) * sc, RGB(120, 200, 255));
    tri(x - 1.2f * sc, y + 6 * sc, x + 1.2f * sc, y + 6 * sc, x, y + (6 + fl * 0.6f) * sc, WHITE);
    /* wings */
    tri(x - 2 * sc, y - 2 * sc, x - (11 * sc - b), y + 5 * sc, x - 2 * sc, y + 6 * sc, dark);
    tri(x + 2 * sc, y - 2 * sc, x + (11 * sc + b), y + 5 * sc, x + 2 * sc, y + 6 * sc, dark);
    tri(x - 2 * sc, y - 1 * sc, x - (9.5f * sc - b), y + 4.5f * sc, x - 2 * sc, y + 5 * sc, hull);
    tri(x + 2 * sc, y - 1 * sc, x + (9.5f * sc + b), y + 4.5f * sc, x + 2 * sc, y + 5 * sc, hull);
    thick_line(x - (9 * sc - b), y + 4.2f * sc, x - 4 * sc, y + 2 * sc, 0.9f * sc, acc);
    thick_line(x + (9 * sc + b), y + 4.2f * sc, x + 4 * sc, y + 2 * sc, 0.9f * sc, acc);
    /* fuselage */
    tri(x, y - 10 * sc, x - 3.2f * sc, y + 6 * sc, x + 3.2f * sc, y + 6 * sc, hull);
    tri(x, y - 10 * sc, x - 1 * sc, y + 6 * sc, x + 3.2f * sc, y + 6 * sc, shade565(hull, 0.82f));
    ellipse_f(x, y - 3 * sc, 1.4f * sc, 2.8f * sc, RGB(30, 60, 120));
    ellipse_f(x - 0.4f * sc, y - 4 * sc, 0.6f * sc, 1.2f * sc, RGB(170, 220, 255));
}
static void draw_pods(void)
{
    if (!SV.up[UP_SIDE] || PL.dead) return;
    for (int d = -1; d <= 1; d += 2) {
        float x = PL.x + d * 14 + sx, y = PL.y + 2 + sinf(st_n * 0.08f + d) * 1.2f + sy;
        ellipse_f(x, y, 2.4f, 4, RGB(150, 160, 180));
        disc_f(x, y - 1, 1.2f, RGB(255, 180, 60));
        disc_blend_f(x, y + 5, 1.6f, RGB(120, 200, 255));
    }
}
static void draw_enemy(const enemy_t *e)
{
    float x = e->x + sx, y = e->y + sy;
    uint16_t acc = SEC[L].acc;
    bool f = e->flash > 0;
    uint16_t body = f ? WHITE : RGB(70, 76, 96), dk = f ? WHITE : RGB(36, 40, 54);
    switch (e->type) {
    case E_DART:
        tri(x, y + 8, x - 7, y - 5, x + 7, y - 5, dk);
        tri(x, y + 7, x - 5.5f, y - 4, x + 5.5f, y - 4, body);
        tri(x, y + 7, x - 1.5f, y - 4, x + 5.5f, y - 4, f ? WHITE : RGB(56, 60, 80));
        disc_f(x, y, 1.6f, f ? WHITE : acc);
        disc_blend_f(x, y - 6, 2, RGB(255, 120, 60));
        break;
    case E_SWOOP: {
        float w = 8 + e->a * 2;
        tri(x - w, y - 4, x, y + 2, x - 2, y + 7, body);
        tri(x + w, y - 4, x, y + 2, x + 2, y + 7, body);
        ellipse_f(x, y, 2.6f, 6, dk);
        disc_f(x, y + 2, 1.5f, f ? WHITE : RGB(255, 80, 80));
        thick_line(x - w, y - 4, x - 3, y, 0.8f, f ? WHITE : acc);
        thick_line(x + w, y - 4, x + 3, y, 0.8f, f ? WHITE : acc);
        break;
    }
    case E_GUN:
        tri(x - 17, y - 10, x + 17, y - 10, x, y + 14, dk);
        round_rect((int)x - 13, (int)y - 12, 26, 18, 4, body);
        rect((int)x - 11, (int)y - 4, 22, 2, f ? WHITE : acc);
        for (int d = -1; d <= 1; d += 2) {
            rect((int)(x + d * 9) - 2, (int)y + 2, 4, 10, f ? WHITE : RGB(50, 54, 70));
            disc_f(x + d * 9, y + 1, 3.4f, f ? WHITE : RGB(110, 116, 140));
        }
        disc_f(x, y - 6, 3, f ? WHITE : RGB(255, 210, 90));
        disc_blend_f(x - 8, y - 13, 2.4f, RGB(255, 120, 60));
        disc_blend_f(x + 8, y - 13, 2.4f, RGB(255, 120, 60));
        break;
    case E_SPIN:
        for (int k = 0; k < 4; k++) {
            float a = e->a + k * PI / 2;
            thick_line(x, y, x + cosf(a) * 12, y + sinf(a) * 12, 3, dk);
            disc_f(x + cosf(a) * 12, y + sinf(a) * 12, 2.6f, f ? WHITE : acc);
        }
        disc_f(x, y, 7, body);
        ring((int)x, (int)y, 7, f ? WHITE : acc);
        disc_f(x, y, 3, f ? WHITE : RGB(255, 240, 200));
        break;
    case E_MINE: {
        for (int k = 0; k < 8; k++) { float a = e->a + k * PI / 4; thick_line(x, y, x + cosf(a) * 7.5f, y + sinf(a) * 7.5f, 1.4f, dk); }
        disc_f(x, y, 5, body);
        bool on = (st_n / 12) & 1;
        disc_f(x, y, 2, f ? WHITE : on ? RGB(255, 60, 60) : RGB(90, 20, 20));
        if (on) disc_blend_f(x, y, 4, RGB(255, 60, 60));
        break;
    }
    case E_ROCK: {
        float r = e->par ? 11 : 6;
        uint16_t rc = f ? WHITE : RGB(110, 88, 70);
        disc_f(x + 1, y + 1, r, RGB(40, 32, 26));
        disc_f(x, y, r, rc);
        disc_f(x - r * 0.25f, y - r * 0.25f, r * 0.7f, f ? WHITE : RGB(132, 108, 86));
        for (int k = 0; k < 3; k++) {
            float a = e->a + k * 2.1f;
            disc_f(x + cosf(a) * r * 0.5f, y + sinf(a) * r * 0.5f, r * 0.2f, f ? WHITE : RGB(80, 64, 52));
        }
        break;
    }
    case E_KAMI: {
        float a = e->t >= 45 ? atan2f(e->vy, e->vx) : PI / 2;
        float c = cosf(a), s = sinf(a);
        tri(x + c * 8, y + s * 8, x - c * 5 - s * 6, y - s * 5 + c * 6, x - c * 5 + s * 6, y - s * 5 - c * 6, f ? WHITE : RGB(150, 30, 40));
        disc_f(x + c * 2, y + s * 2, 2, f ? WHITE : RGB(255, 200, 60));
        break;
    }
    }
}
static void draw_boss(void)
{
    if (!BS.on) return;
    float x = BS.x + sx, y = BS.y + sy;
    const sector_t *S = &SEC[L];
    bool f = BS.flash > 0;
    uint16_t hull = f ? WHITE : lerp565(RGB(70, 76, 96), S->c1, 0.35f), dk = f ? WHITE : RGB(30, 32, 44), acc = S->acc;
    /* silhouette varies by sector */
    switch (L) {
    case 0:  tri(x - 60, y - 14, x + 60, y - 14, x, y + 26, dk); tri(x - 54, y - 12, x + 54, y - 12, x, y + 22, hull); break;
    case 1:  for (int k = 0; k < 6; k++) { float a = k * PI / 3 + 0.5f; tri(x, y, x + cosf(a) * 40, y + sinf(a) * 30, x + cosf(a + 1.05f) * 40, y + sinf(a + 1.05f) * 30, k & 1 ? dk : hull); } break;
    case 2:  ellipse_f(x, y, 58, 14, dk); ellipse_f(x, y, 54, 11, f ? WHITE : RGB(150, 110, 70)); break;
    case 3:  for (int k = -3; k <= 3; k++) tri(x + k * 13 - 7, y - 6, x + k * 13 + 7, y - 6, x + k * 13, y + 24 - abs(k) * 4, k & 1 ? hull : (f ? WHITE : RGB(200, 240, 255))); break;
    default: for (int k = 0; k < 6; k++) { float a = PI * 0.15f + k * PI * 0.14f, w = sinf(BS.t * 0.05f + k) * 4; thick_line(x, y, x + cosf(a) * 50 + w, y + sinf(a) * 34, 5, dk); thick_line(x, y, x + cosf(a) * 48 + w, y + sinf(a) * 32, 3, hull); } break;
    }
    ellipse_f(x, y, 28, 20, dk);
    ellipse_f(x, y - 1, 26, 18, hull);
    ellipse_f(x, y - 6, 18, 6, f ? WHITE : shade565(hull, 1.25f));
    bool armoured = boss_parts_alive();
    float pulse = 0.5f + 0.5f * sinf(BS.t * 0.12f);
    uint16_t core = armoured ? RGB(90, 90, 110) : lerp565(acc, WHITE, pulse * 0.6f);
    if (!armoured) disc_blend_f(x, y + 2, 13 + pulse * 3, acc);
    disc_f(x, y + 2, 9, f ? WHITE : core);
    disc_f(x - 2, y, 3, armoured ? RGB(140, 140, 160) : WHITE);
    if (armoured) for (int k = 0; k < 4; k++) { float a = k * PI / 2 + PI / 4; thick_line(x + cosf(a) * 4, y + 2 + sinf(a) * 4, x + cosf(a) * 9, y + 2 + sinf(a) * 9, 1.6f, RGB(60, 60, 76)); }
    for (int i = 0; i < BS.np; i++) {
        bpart_t *p = &BS.p[i];
        float px = x + p->dx, py = y + p->dy;
        if (!p->alive) { disc_f(px, py, 6, RGB(30, 26, 26)); if ((st_n + i * 7) % 10 < 5) part(px + frs() * 3, py, frs() * 0.2f, -0.4f, 30, 3, RGB(60, 56, 56), PT_SMOKE); continue; }
        float a = atan2f(PL.y - py, PL.x - px);
        thick_line(px, py, px + cosf(a) * 13, py + sinf(a) * 13, 3.4f, p->flash ? WHITE : RGB(40, 42, 56));
        disc_f(px, py, p->r + 1, dk);
        disc_f(px, py, p->r, p->flash ? WHITE : RGB(120, 126, 150));
        disc_f(px - 2, py - 2, p->r * 0.4f, p->flash ? WHITE : acc);
    }
    if (BS.dying && ((int)BS.die_t & 4)) disc_blend_f(x, y, 34, WHITE);
}
static void draw_bullets(void)
{
    for (int i = 0; i < NPB; i++) {
        bullet_t *b = &PB[i];
        if (!b->on) continue;
        float x = b->x + sx, y = b->y + sy;
        uint16_t c = b->kind ? RGB(255, 190, 70) : PL.rapid > 0 ? RGB(255, 120, 220) : RGB(120, 230, 255);
        thick_line(x, y, x - b->vx * 0.9f, y + 6, 2.2f, c);
        thick_line(x, y + 1, x - b->vx * 0.6f, y + 4.5f, 0.8f, WHITE);
    }
    for (int i = 0; i < NMS; i++) {
        missile_t *m = &MS[i];
        if (!m->on) continue;
        float l = sqrtf(m->vx * m->vx + m->vy * m->vy) + 0.01f, dx = m->vx / l, dy = m->vy / l;
        thick_line(m->x + sx, m->y + sy, m->x + sx - dx * 6, m->y + sy - dy * 6, 2, RGB(220, 220, 230));
        disc_f(m->x + sx - dx * 7, m->y + sy - dy * 7, 1.6f, RGB(255, 170, 60));
    }
}
static void draw_ebullets(void)
{
    for (int i = 0; i < NEB; i++) {
        bullet_t *b = &EB[i];
        if (!b->on) continue;
        float x = b->x + sx, y = b->y + sy;
        if (b->kind == 2) {                                   /* needle */
            float l = sqrtf(b->vx * b->vx + b->vy * b->vy) + 0.01f;
            thick_line(x - b->vx / l * 4, y - b->vy / l * 4, x + b->vx / l * 4, y + b->vy / l * 4, 2.6f, RGB(255, 80, 60));
            thick_line(x - b->vx / l * 3, y - b->vy / l * 3, x + b->vx / l * 3, y + b->vy / l * 3, 0.9f, WHITE);
        } else {
            float r = b->kind == 1 ? 3.2f : 2.2f;
            uint16_t c = b->kind == 1 ? RGB(255, 70, 170) : RGB(255, 150, 50);
            disc_f(x, y, r + 0.9f, shade565(c, 0.5f));
            disc_f(x, y, r, c);
            disc_f(x, y, r * 0.5f, WHITE);
        }
    }
}
static void draw_picks(void)
{
    static const char *LBL[7] = { "", "", "P", "S", "B", "+", "R" };
    static const uint16_t COL[7] = { 0, 0, RGB(255, 80, 60), RGB(80, 160, 255), RGB(255, 200, 40), RGB(60, 220, 90), RGB(230, 90, 255) };
    for (int i = 0; i < NPK; i++) {
        pick_t *p = &PK[i];
        if (!p->on) continue;
        float x = p->x + sx, y = p->y + sy;
        if (p->kind == PK_COIN) {
            float w = fabsf(cosf(p->t * 0.12f)) * 2.6f + 0.4f;
            ellipse_f(x, y, w + 0.6f, 3.2f, RGB(150, 100, 20));
            ellipse_f(x, y, w, 2.6f, RGB(255, 210, 60));
        } else if (p->kind == PK_GEM) {
            tri(x, y - 5, x - 4, y, x + 4, y, RGB(120, 255, 220));
            tri(x, y + 5, x - 4, y, x + 4, y, RGB(40, 180, 160));
        } else {
            float pulse = 1 + 0.15f * sinf(p->t * 0.2f);
            disc_blend_f(x, y, 8 * pulse, COL[p->kind]);
            disc_f(x, y, 6, shade565(COL[p->kind], 0.6f));
            disc_f(x, y, 5, COL[p->kind]);
            text((int)x - 2, (int)y - 3, LBL[p->kind], 1, WHITE);
        }
    }
}
static void draw_parts(void)
{
    for (int i = 0; i < NPT; i++) {
        part_t *p = &PT[i];
        if (p->life <= 0) continue;
        float k = p->life / p->maxl, x = p->x + sx, y = p->y + sy;
        switch (p->kind) {
        case PT_SPARK: thick_line(x, y, x - p->vx * 2, y - p->vy * 2, 1.0f, lerp565(RGB(60, 20, 10), p->c, k)); break;
        case PT_DEBRIS: {
            float s = p->sz, c = cosf(p->a) * s, sn = sinf(p->a) * s;
            tri(x + c, y + sn, x - sn, y + c, x - c * 0.6f, y - sn * 0.6f, lerp565(RGB(20, 20, 20), p->c, k));
            break;
        }
        case PT_SMOKE: if (k > 0.15f) disc_blend_f(x, y, p->sz * (1.6f - k), p->c); break;
        case PT_FLASH: disc_f(x, y, p->sz * (0.4f + k), lerp565(SEC[L].acc, WHITE, k)); break;
        case PT_RING: {
            float r = p->sz * (1.2f - k);
            for (int q = 0; q < 20; q++) { float a = q * PI / 10; pset_f(x + cosf(a) * r, y + sinf(a) * r, p->c); pset_f(x + cosf(a + 0.15f) * r, y + sinf(a + 0.15f) * r, p->c); }
            break;
        }
        }
    }
}
static void bar(int x, int y, int w, int h, float f, uint16_t c, const char *lbl)
{
    rect(x - 1, y - 1, w + 2, h + 2, RGB(8, 10, 14));
    rect(x, y, w, h, RGB(30, 34, 44));
    int fw = (int)(w * clampf(f, 0, 1));
    rect(x, y, fw, h, c);
    rect(x, y, fw, 1, shade565(c, 1.3f));
    if (lbl) text(x, y - 9, lbl, 1, RGB(150, 160, 180));
}
static void draw_hud(void)
{
    for (int y = 0; y < 480; y++) {                          /* side panels over anything that strayed */
        memcpy(g_scr + y * 800, s_hud + y * 800, 200 * 2);
        memcpy(g_scr + y * 800 + 600, s_hud + y * 800 + 600, 200 * 2);
    }
    char b[32];
    text_center(50, 8, "STARFALL", 1, RGB(120, 200, 255));
    snprintf(b, sizeof b, "SECTOR %d", L + 1); text_center(50, 20, b, 1, RGB(150, 160, 180));
    text_center(50, 30, SEC[L].name, 1, SEC[L].acc);
    text(8, 48, "SCORE", 1, RGB(150, 160, 180));
    snprintf(b, sizeof b, "%d", score); text(8, 58, b, 2, WHITE);
    snprintf(b, sizeof b, "HI %ld", (long)(score > SV.best ? score : SV.best)); text(8, 76, b, 1, RGB(150, 160, 180));
    /* coin icon + count */
    ellipse_f(13, 95, 3.5f, 3.5f, RGB(255, 210, 60));
    snprintf(b, sizeof b, "%ld", (long)SV.coins); text(20, 92, b, 1, RGB(255, 220, 120));
    bar(8, 118, 84, 7, PL.hp / PL.hpmax, PL.hp < PL.hpmax * 0.3f ? RGB(240, 70, 50) : RGB(80, 220, 120), "HULL");
    text(8, 134, "POWER", 1, RGB(150, 160, 180));
    for (int i = 0; i < 5; i++) rect(8 + i * 17, 144, 14, 6, i < PL.power ? RGB(255, 120, 60) : RGB(40, 44, 56));
    if (PL.shield > 0) bar(8, 166, 84, 5, PL.shield / 9, RGB(80, 160, 255), "SHIELD");
    if (PL.rapid > 0) bar(8, 186, 84, 5, PL.rapid / 10, RGB(230, 90, 255), "RAPID");
    if (gst == G_PLAY || gst == G_WARN) bar(8, 214, 84, 4, lvl_t / lvl_len, SEC[L].acc, "TO BOSS");
    /* right panel: pause, kit, bomb */
    round_rect(318, 8, 64, 22, 5, RGB(50, 58, 76));
    text_center(350, 16, "PAUSE", 1, WHITE);
    int y = 44;
    static const char *KN[3] = { "PODS", "MISSILE", "MAGNET" };
    static const uint8_t KU[3] = { UP_SIDE, UP_MISSILE, UP_MAGNET };
    for (int k = 0; k < 3; k++, y += 18) {
        text(310, y, KN[k], 1, RGB(150, 160, 180));
        for (int i = 0; i < UP_MAX[KU[k]]; i++) rect(362 + i * 9, y, 6, 7, i < SV.up[KU[k]] ? RGB(120, 200, 255) : RGB(40, 44, 56));
    }
    bool can = PL.bombs > 0;
    disc(BOMB_X, BOMB_Y, BOMB_R + 2, RGB(10, 12, 16));
    disc(BOMB_X, BOMB_Y, BOMB_R, can ? RGB(200, 60, 40) : RGB(70, 50, 50));
    disc(BOMB_X - 6, BOMB_Y - 8, 10, can ? RGB(240, 110, 80) : RGB(90, 70, 70));
    text_center(BOMB_X, BOMB_Y - 10, "BOMB", 1, WHITE);
    snprintf(b, sizeof b, "X%d", PL.bombs); text_center(BOMB_X, BOMB_Y + 2, b, 2, WHITE);
    /* boss bar along the top of the play column */
    if (BS.on && BS.y > 0) {
        bar(108, 6, 184, 6, (float)boss_total() / boss_total_max(), RGB(255, 70, 90), NULL);
        text_center(PCX, 15, SEC[L].boss, 1, RGB(255, 180, 190));
    }
}
static void draw_frame(void)
{
    sx = shake > 0.3f ? frs() * shake : 0; sy = shake > 0.3f ? frs() * shake : 0;
    draw_backdrop();
    draw_picks();
    for (int i = 0; i < NEN; i++) if (EN[i].on) draw_enemy(&EN[i]);
    draw_boss();
    draw_bullets();
    draw_pods();
    if (!PL.dead) {
        bool blink = PL.inv > 0 && ((int)PL.inv / 4) % 2 == 0 && gst != G_CLEAR;
        draw_ship(PL.x + sx, PL.y + sy, PL.bank, 1, blink);
        if (PL.shield > 0) {
            float r = 13 + sinf(st_n * 0.2f) * 0.8f;
            if (PL.shield > 2 || (st_n / 5) % 2) for (int q = 0; q < 28; q++) { float a = q * PI / 14 + st_n * 0.03f; pset_f(PL.x + cosf(a) * r, PL.y + sinf(a) * r, RGB(120, 190, 255)); pset_f(PL.x + cosf(a) * (r - 0.5f), PL.y + sinf(a) * (r - 0.5f), RGB(60, 120, 255)); }
        }
        disc_f(PL.x + sx, PL.y + sy, 1.5f, WHITE);           /* the hit point */
    }
    draw_ebullets();
    draw_parts();
    if (bomb_ring_t > 0) {
        float r = (40 - bomb_ring_t) * 6.5f;
        for (int q = 0; q < 60; q++) { float a = q * PI / 30; float px = bomb_ring_x + cosf(a) * r, py = bomb_ring_y + sinf(a) * r; if (px > PX0 && px < PX1) disc_f(px, py, 1.6f, RGB(255, 230, 160)); }
    }
    if (wflash > 0) {                                         /* white-out after a bomb or a boss kill */
        int a = (int)(clampf(wflash, 0, 1) * 4);
        for (int k = 0; k < a; k++) rect_blend((int)PX0, 0, (int)(PX1 - PX0), 240, WHITE);
    }
    if (gst == G_WARN && ((int)(gst_t * 4) & 1)) {
        rect_dark((int)PX0, 96, (int)(PX1 - PX0), 46, 140);
        rect((int)PX0, 96, (int)(PX1 - PX0), 2, RGB(255, 60, 60));
        rect((int)PX0, 140, (int)(PX1 - PX0), 2, RGB(255, 60, 60));
        text_center(PCX, 104, "WARNING", 3, RGB(255, 70, 70));
        text_center(PCX, 128, SEC[L].boss, 1, RGB(255, 200, 200));
    }
    if (st_n < 150 && gst == G_PLAY) {
        char b[24];
        snprintf(b, sizeof b, "SECTOR %d", L + 1);
        text_center(PCX, 92, b, 2, WHITE);
        text_center(PCX, 112, SEC[L].name, 2, SEC[L].acc);
    }
    draw_hud();
}

/* ---------------- screens ---------------- */
static void btn(int x, int y, int w, int h, const char *s, uint16_t c)
{
    round_rect(x + 2, y + 3, w, h, 6, RGB(6, 8, 12));
    round_rect(x, y, w, h, 6, c);
    rect(x + 4, y + 2, w - 8, 2, shade565(c, 1.3f));
    text_center(x + w / 2, y + h / 2 - 7, s, 2, WHITE);
}
static void space_bg(float t)
{
    gfx_clear(RGB(3, 4, 14));
    for (int k = 0; k < 3; k++)
        for (int i = 0; i < 40; i++) {
            float x = h01(i, k, 21) * 400, y = fmodf(h01(i, k, 22) * 240 + t * (10 + k * 25), 240);
            if (k == 2) thick_line(x, y, x, y - 3, 0.7f, WHITE);
            else pset_f(x, y, k ? RGB(170, 170, 200) : RGB(90, 90, 120));
        }
}
static void title_text(int y)
{
    text_center(203, y + 3, "STARFALL", 5, RGB(10, 30, 80));
    text_center(200, y, "STARFALL", 5, RGB(120, 200, 255));
    text_center(200, y + 2, "STARFALL", 5, RGB(200, 235, 255));
    text_center(200, y + 4, "STARFALL", 5, RGB(120, 200, 255));
}
/* 0 start, 1 continue, 2 hangar, -1 exit */
static int title_screen(void)
{
    uint32_t t0 = plat_ms();
    while (true) {
        input_update();
        float t = (plat_ms() - t0) / 1000.0f;
        space_bg(t);
        title_text(26);
        draw_ship(200 + sinf(t * 1.3f) * 60, 92 + sinf(t * 2.1f) * 4, cosf(t * 1.3f), 2.2f, false);
        char b[40];
        btn(130, 122, 140, 26, "START", RGB(40, 120, 200));
        if (SV.reached > 0) { snprintf(b, sizeof b, "SECTOR %d", SV.reached + 1); btn(130, 152, 140, 26, b, RGB(60, 90, 150)); }
        btn(130, 182, 140, 26, "HANGAR", RGB(150, 100, 40));
        btn(8, 208, 70, 24, "EXIT", RGB(90, 50, 50));
        snprintf(b, sizeof b, "BEST %ld", (long)SV.best); text(300, 210, b, 1, RGB(150, 160, 180));
        snprintf(b, sizeof b, "COINS %ld", (long)SV.coins); text(300, 222, b, 1, RGB(255, 220, 120));
        plat_present();
        if (tap_in(130, 122, 140, 26)) return 0;
        if (SV.reached > 0 && tap_in(130, 152, 140, 26)) return 1;
        if (tap_in(130, 182, 140, 26)) return 2;
        if (tap_in(8, 208, 70, 24)) return -1;
    }
}
static void up_icon(int k, int x, int y)
{
    switch (k) {
    case UP_GUN: for (int i = -1; i <= 1; i++) thick_line(x + i * 5, y + 8, x + i * 5 + i * 2, y - 8, 2.4f, RGB(120, 230, 255)); break;
    case UP_SIDE: ellipse_f(x - 8, y, 3, 6, RGB(150, 160, 180)); ellipse_f(x + 8, y, 3, 6, RGB(150, 160, 180)); thick_line(x - 8, y - 6, x - 12, y - 12, 1.6f, RGB(255, 190, 70)); thick_line(x + 8, y - 6, x + 12, y - 12, 1.6f, RGB(255, 190, 70)); break;
    case UP_MISSILE: thick_line(x - 4, y + 8, x + 4, y - 8, 3, RGB(220, 220, 230)); disc_f(x - 5, y + 10, 2.4f, RGB(255, 170, 60)); break;
    case UP_ARMOUR: tri(x - 9, y - 8, x + 9, y - 8, x, y + 10, RGB(80, 220, 120)); tri(x - 6, y - 6, x + 6, y - 6, x, y + 6, RGB(40, 140, 80)); break;
    case UP_MAGNET: thick_line(x - 7, y - 8, x - 7, y + 2, 4, RGB(220, 60, 60)); thick_line(x + 7, y - 8, x + 7, y + 2, 4, RGB(220, 60, 60)); for (int i = 0; i < 8; i++) { float a = PI * i / 7; pset_f(x - cosf(a) * 7, y + 2 + sinf(a) * 7, WHITE); disc_f(x - cosf(a) * 7, y + 2 + sinf(a) * 7, 2, RGB(220, 60, 60)); } break;
    case UP_BOMB: disc_f(x, y + 2, 8, RGB(200, 60, 40)); thick_line(x + 4, y - 5, x + 8, y - 10, 1.6f, RGB(200, 200, 200)); disc_f(x + 9, y - 11, 1.8f, RGB(255, 220, 80)); break;
    }
}
/* returns true to launch, false to go back */
static bool hangar(bool between)
{
    uint32_t t0 = plat_ms();
    int msg_t = 0;
    const char *msg = "";
    while (true) {
        input_update();
        float t = (plat_ms() - t0) / 1000.0f;
        space_bg(t * 0.3f);
        rect_dark(0, 0, 400, 240, 90);
        text(10, 8, "HANGAR", 3, RGB(255, 200, 120));
        char b[48];
        ellipse_f(300, 16, 5, 5, RGB(255, 210, 60));
        snprintf(b, sizeof b, "%ld", (long)SV.coins); text(310, 10, b, 2, RGB(255, 220, 120));
        draw_ship(250, 18, sinf(t * 2) * 0.6f, 1.2f, false);
        for (int k = 0; k < UP_N; k++) {
            int x = 8 + (k % 3) * 130, y = 36 + (k / 3) * 84, lv = SV.up[k];
            bool max = lv >= UP_MAX[k];
            int cost = max ? 0 : UP_COST[lv];
            bool afford = !max && SV.coins >= cost;
            round_rect(x, y, 124, 78, 6, RGB(26, 32, 46));
            round_rect(x + 1, y + 1, 122, 76, 6, afford ? RGB(36, 48, 70) : RGB(30, 34, 46));
            up_icon(k, x + 18, y + 22);
            text(x + 36, y + 8, UP_NAME[k], 1, WHITE);
            for (int i = 0; i < UP_MAX[k]; i++) rect(x + 36 + i * 14, y + 20, 11, 6, i < lv ? RGB(120, 200, 255) : RGB(50, 56, 70));
            text(x + 6, y + 42, UP_DESC[k], 1, RGB(140, 150, 170));
            if (max) text(x + 6, y + 60, "MAX", 1, RGB(120, 255, 160));
            else { snprintf(b, sizeof b, "BUY %d", cost); text(x + 6, y + 60, b, 1, afford ? RGB(255, 220, 120) : RGB(120, 90, 80)); }
        }
        btn(250, 206, 142, 28, between ? "LAUNCH" : "BACK", RGB(40, 120, 200));
        if (msg_t > 0) { msg_t--; text_center(120, 214, msg, 1, RGB(255, 200, 120)); }
        plat_present();
        int x, y;
        if (tap(&x, &y)) {
            if (x >= 250 && y >= 206) return between;
            for (int k = 0; k < UP_N; k++) {
                int cx = 8 + (k % 3) * 130, cy = 36 + (k / 3) * 84;
                if (x < cx || x >= cx + 124 || y < cy || y >= cy + 78) continue;
                int lv = SV.up[k];
                if (lv >= UP_MAX[k]) { msg = "ALREADY AT MAX"; msg_t = 60; break; }
                if (SV.coins < UP_COST[lv]) { msg = "NOT ENOUGH COINS"; msg_t = 60; snd_play(200, 150, 120, 0.2f, 0.3f); break; }
                SV.coins -= UP_COST[lv]; SV.up[k]++; sv_save();
                snd_play(700, 1400, 120, 0, 0.5f); snd_play(1050, 2100, 160, 0, 0.4f);
                msg = "UPGRADED"; msg_t = 50;
                break;
            }
        }
    }
}
/* pause: true = quit */
static bool pause_menu(void)
{
    while (true) {
        input_update();
        draw_frame();
        rect_dark(0, 0, 400, 240, 150);
        text_center(200, 60, "PAUSED", 3, WHITE);
        btn(130, 100, 140, 30, "RESUME", RGB(40, 120, 200));
        btn(130, 140, 140, 30, "QUIT", RGB(150, 60, 50));
        plat_present();
        if (tap_in(130, 100, 140, 30)) return false;
        if (tap_in(130, 140, 140, 30)) return true;
    }
}
static void clear_world(void)
{
    memset(EN, 0, sizeof EN); memset(EB, 0, sizeof EB); memset(PB, 0, sizeof PB);
    memset(MS, 0, sizeof MS); memset(PT, 0, sizeof PT); memset(PK, 0, sizeof PK);
    memset(&BS, 0, sizeof BS);
}
static void loading(void)
{
    space_bg(0);
    char b[24];
    snprintf(b, sizeof b, "SECTOR %d", L + 1);
    text_center(200, 96, b, 3, WHITE);
    text_center(200, 124, SEC[L].name, 2, SEC[L].acc);
    text_center(200, 150, "PLOTTING COURSE...", 1, RGB(150, 160, 180));
    plat_present();
}
/* plays one sector: 1 cleared, 0 died, -1 quit */
static int play_sector(void)
{
    loading();
    build_tile();
    clear_world();
    gst = G_PLAY; gst_t = 0; st_n = 0; lvl_t = 0; wave_t = 2.5f; sec_coins = 0;
    lvl_len = 62 + L * 8;
    shake = wflash = 0; bomb_ring_t = 0;
    uint32_t last = plat_ms();
    float acc = 0;
    int mx = -1, my = -1;
    bool bomb_held = false;
    while (true) {
        input_update();
        uint32_t now = plat_ms();
        acc += (now - last) / 1000.0f; last = now;
        if (acc > 0.07f) acc = 0.07f;
        /* controls: drag anywhere (except the buttons) to fly; any finger on BOMB fires one */
        touch_state_t ts;
        input_touches(&ts);
        bool inbomb = false;
        int fx = -1, fy = -1;
        for (int i = 0; i < ts.n; i++) {
            int dx = ts.x[i] - BOMB_X, dy = ts.y[i] - BOMB_Y;
            if (dx * dx + dy * dy < (BOMB_R + 6) * (BOMB_R + 6)) inbomb = true;
            else if (fx < 0 && !(ts.x[i] > 312 && ts.y[i] < 34)) { fx = ts.x[i]; fy = ts.y[i]; }
        }
        if (inbomb && !bomb_held) do_bomb();
        bomb_held = inbomb;
        if (fx >= 0 && mx >= 0 && !PL.dead && gst != G_CLEAR) {
            float k = PL.rapid > 0 ? 1.6f : 1.35f;
            float dx = (fx - mx) * k, dy = (fy - my) * k;
            PL.x = clampf(PL.x + dx, PX0 + 9, PX1 - 9);
            PL.y = clampf(PL.y + dy, 24, 228);
            PL.bank = clampf(PL.bank + dx * 0.25f, -1, 1);
        }
        mx = fx; my = fy;
        if (tap_in(312, 4, 76, 30)) {
            if (pause_menu()) { if (score > SV.best) SV.best = score; sv_save(); return -1; }
            last = plat_ms(); mx = -1;
        }
        while (acc >= 1.0f / 60) { step(); acc -= 1.0f / 60; }
        draw_frame();
        if (gst == G_CLEAR && gst_t > 2.5f) {
            rect_dark((int)PX0, 70, (int)(PX1 - PX0), 100, 160);
            text_center(PCX, 80, "SECTOR CLEAR", 2, RGB(120, 255, 160));
            char b[40];
            int bonus = (int)(PL.hp / PL.hpmax * 2000);
            snprintf(b, sizeof b, "HULL BONUS %d", bonus); text_center(PCX, 104, b, 1, WHITE);
            snprintf(b, sizeof b, "COINS +%d", sec_coins); text_center(PCX, 118, b, 1, RGB(255, 220, 120));
            text_center(PCX, 146, "TAP TO CONTINUE", 1, ((st_n / 20) & 1) ? WHITE : RGB(150, 160, 180));
            plat_present();
            if (tap(NULL, NULL)) { score += bonus; return 1; }
            continue;
        }
        if (gst == G_DEAD && gst_t > 2.2f) {
            rect_dark((int)PX0, 80, (int)(PX1 - PX0), 80, 170);
            text_center(PCX, 92, "GAME OVER", 3, RGB(255, 80, 80));
            char b[40];
            snprintf(b, sizeof b, "SCORE %d", score); text_center(PCX, 120, b, 1, WHITE);
            text_center(PCX, 140, "TAP TO CONTINUE", 1, ((st_n / 20) & 1) ? WHITE : RGB(150, 160, 180));
            plat_present();
            if (tap(NULL, NULL)) return 0;
            continue;
        }
        plat_present();
    }
}
static void victory(void)
{
    uint32_t t0 = plat_ms();
    while (true) {
        input_update();
        float t = (plat_ms() - t0) / 1000.0f;
        space_bg(t);
        title_text(30);
        text_center(200, 84, "THE HIVE IS DESTROYED", 2, RGB(120, 255, 160));
        char b[40];
        snprintf(b, sizeof b, "FINAL SCORE %d", score); text_center(200, 112, b, 2, WHITE);
        draw_ship(200, 160 - fmodf(t * 30, 40), 0, 2, false);
        text_center(200, 214, "TAP TO RETURN", 1, RGB(150, 160, 180));
        plat_present();
        if (t > 1.5f && tap(NULL, NULL)) return;
    }
}

void shooter_run(void)
{
    if (!plat_load("sfall", &SV, sizeof SV) || SV.ver != 1) { memset(&SV, 0, sizeof SV); SV.ver = 1; }
    if (SV.reached > 4) SV.reached = 4;
    plat_set_hires(true);
    build_hud();
    while (true) {
        int c = title_screen();
        if (c < 0) break;
        if (c == 2) { hangar(false); continue; }
        L = c == 1 ? SV.reached : 0;
        score = 0; run_coins = 0;
        player_reset(true);
        while (true) {
            int r = play_sector();
            if (score > SV.best) SV.best = score;
            sv_save();
            if (r != 1) break;
            if (L >= 4) { victory(); break; }
            L++;
            if (L > SV.reached) SV.reached = (uint8_t)L;
            sv_save();
            hangar(true);
            int pw = PL.power;
            player_reset(false);
            PL.power = pw > PL.power ? pw : PL.power;
        }
    }
    free(s_tile); s_tile = NULL;
    free(s_hud); s_hud = NULL;
}
