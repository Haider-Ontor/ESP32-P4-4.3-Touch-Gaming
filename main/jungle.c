/* HOLLOWROOT - jungle survival.
 * Gather by day, build a house, craft swords / shields / armour, survive the nights.
 * World 1200x960 logical px (60x48 tiles of 20), ground pre-rendered at native resolution. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "esp_heap_caps.h"
#include "gfx.h"

#define PIF 3.14159265f
#define TS 20
#define GW 60
#define GH 48
#define WW (GW * TS)
#define WH (GH * TS)
#define MAXN 1000
#define MAXM 20
#define MAXP 160
#define MAXFT 14
#define MAXSAVEB 420

enum { R_WOOD, R_STONE, R_IRON, R_FIBER, R_HIDE, R_BERRY, R_MEAT, R_GLOW, R_N };
static const char *RNAME[R_N] = { "WOOD", "STONE", "IRON", "FIBER", "HIDE", "BERRY", "MEAT", "GLOW" };

/* gatherable things and scenery */
enum { N_TREE, N_ROCK, N_IRON, N_FERN, N_BERRY, N_SHROOM, N_CRATE, N_PILLAR, N_STATUE, N_JEEP, N_TENT, N_ALTAR, N_BLOCK, N_KINDS };
static const struct { const char *name; int hp; float r; int res, per; } ND[N_KINDS] = {
    { "TREE", 5, 5, R_WOOD, 2 },   { "ROCK", 5, 7, R_STONE, 2 },  { "IRON VEIN", 6, 7, R_IRON, 1 },
    { "FERN", 1, 0, R_FIBER, 2 },  { "BERRIES", 1, 0, R_BERRY, 2 }, { "GLOWCAP", 2, 0, R_GLOW, 1 },
    { "CRATE", 2, 6, -1, 0 },      { "PILLAR", 0, 6, -1, 0 },     { "STATUE", 0, 9, -1, 0 },
    { "JEEP", 0, 15, -1, 0 },      { "TENT", 0, 13, -1, 0 },      { "ALTAR", 0, 11, -1, 0 },
    { "RUIN", 0, 8, -1, 0 },
};
typedef struct { float x, y; uint8_t kind, var, hp, away; float shake; } node_t;   /* away: days until it grows back, 255 = never */

/* buildings */
enum { B_NONE, B_WALL, B_SWALL, B_DOOR, B_FLOOR, B_FIRE, B_TORCH, B_SPIKE, B_BENCH, B_FORGE, B_BED, B_HUT, B_REMOVE, B_N };
static const struct { const char *name; int hp; bool sp, sm; uint8_t c[R_N]; const char *info; } BD[B_N] = {
    { "", 0, 0, 0, { 0 }, "" },
    { "LOG WALL", 40, 1, 1, { 2 }, "KEEPS THEM OUT" },
    { "STONE WALL", 120, 1, 1, { 0, 3 }, "THREE TIMES TOUGHER" },
    { "DOOR", 40, 0, 1, { 3 }, "ONLY YOU CAN OPEN IT" },
    { "FLOOR", 0, 0, 0, { 1 }, "DRY BOARDS" },
    { "CAMPFIRE", 30, 0, 0, { 5, 3 }, "LIGHT. HEALS YOU, BURNS THEM" },
    { "TORCH", 15, 0, 0, { 1, 0, 0, 1 }, "HOLDS BACK THE DARK" },
    { "SPIKES", 40, 0, 0, { 3, 1 }, "HURTS WHAT WALKS OVER" },
    { "WORKBENCH", 50, 1, 1, { 8 }, "FOR STONE GEAR" },
    { "FORGE", 90, 1, 1, { 4, 14 }, "FOR IRON GEAR" },
    { "BED", 30, 0, 0, { 6, 0, 0, 6 }, "WAKE UP HERE. HEALS INDOORS" },
    { "HUT 5X4", 0, 0, 0, { 32 }, "A WHOLE HOUSE. TAP TWICE" },
    { "REMOVE", 0, 0, 0, { 0 }, "GET HALF BACK" },
};

/* crafting */
enum { C_SWORD, C_SHIELD, C_ARMOR, C_AXE, C_PICK, C_SALVE };
typedef struct { const char *name; uint8_t cat, lvl, station; uint8_t c[R_N]; const char *info; } recipe_t;
static const recipe_t RC[] = {
    { "WOOD SWORD", C_SWORD, 1, 0, { 6, 0, 0, 2 }, "DAMAGE 2" },
    { "STONE SWORD", C_SWORD, 2, 1, { 4, 8, 0, 2 }, "DAMAGE 5" },
    { "IRON SWORD", C_SWORD, 3, 2, { 4, 0, 8 }, "DAMAGE 10" },
    { "GLOWBLADE", C_SWORD, 4, 2, { 0, 0, 8, 0, 2, 0, 0, 10 }, "DAMAGE 16, SHINES" },
    { "SALVE", C_SALVE, 0, 0, { 0, 0, 0, 3, 0, 2 }, "HEALS 4 BARS NOW" },
    { "WOOD SHIELD", C_SHIELD, 1, 0, { 10, 0, 0, 2 }, "BLOCKS 20%" },
    { "STONE SHIELD", C_SHIELD, 2, 1, { 6, 12 }, "BLOCKS 35%" },
    { "IRON SHIELD", C_SHIELD, 3, 2, { 4, 0, 12 }, "BLOCKS 50%" },
    { "AXE", C_AXE, 1, 0, { 4, 4, 0, 2 }, "DOUBLE WOOD" },
    { "PICK", C_PICK, 1, 0, { 4, 6, 0, 2 }, "IRON, DOUBLE STONE" },
    { "HIDE ARMOR", C_ARMOR, 1, 0, { 0, 0, 0, 4, 5 }, "TAKES OFF 10%" },
    { "WOOD ARMOR", C_ARMOR, 2, 1, { 14, 0, 0, 6 }, "TAKES OFF 15%" },
    { "STONE ARMOR", C_ARMOR, 3, 1, { 0, 18, 0, 0, 4 }, "TAKES OFF 25%" },
    { "IRON ARMOR", C_ARMOR, 4, 2, { 0, 0, 16, 0, 4 }, "TAKES OFF 35%" },
};
#define NRC (int)(sizeof RC / sizeof RC[0])
static const float SWORD_DMG[5] = { 1, 2, 5, 10, 16 };
static const float SHIELD_K[4] = { 0, 0.20f, 0.35f, 0.50f };
static const float ARMOR_K[5] = { 0, 0.10f, 0.15f, 0.25f, 0.35f };
static const uint16_t METAL[5] = { RGB(120, 90, 60), RGB(168, 122, 72), RGB(150, 154, 158), RGB(214, 222, 232), RGB(110, 255, 214) };

/* creatures */
enum { M_SHADE, M_GNARL, M_BRUTE, M_WISP, M_KING, M_DEER, M_BOAR, M_KINDS };
static const struct { float hp, spd, dmg, r, cd; } MD[M_KINDS] = {
    { 6, 38, 1.0f, 5, 1.6f },  { 15, 30, 1.5f, 6, 1.9f }, { 36, 23, 2.5f, 9, 1.8f }, { 4, 44, 0.5f, 4, 1.0f },
    { 160, 27, 3.0f, 12, 1.7f }, { 5, 60, 0, 5, 1 },      { 12, 46, 1.0f, 6, 1.2f },
};
typedef struct { bool on; uint8_t kind; float x, y, hp, cd, flash, dirt, dir, anim, kx, ky, ang, mad, atk; } mon_t;
typedef struct { float x, y, z, vx, vy, vz, t; uint16_t c; uint8_t r; } part_t;
typedef struct { float x, y, t; uint16_t c; char s[20]; } ftxt_t;
typedef struct { int w, h; float ox, oy; uint16_t *px; int16_t *l, *r; int16_t *run; int32_t *row; } spr_t;     /* run: start, end pairs of opaque pixels; row: index of each line's first pair */

typedef struct {
    uint32_t ver, seed;
    uint16_t day, kills, best;
    float tod, px, py, hp;
    uint16_t inv[R_N];
    uint8_t sword, shield, armor, axe, pick, pages, king, nb;
    uint8_t away[MAXN];
    int16_t bedx, bedy;
    uint16_t nbld;
    struct { uint16_t pos; uint8_t b, hp; } bld[MAXSAVEB];
} save_t;

typedef struct {
    node_t nd[MAXN];
    int nn;
    int16_t ni[GH][GW];
    uint8_t gm[GH][GW], bt[GH][GW], fl[GH][GW], rf[GH][GW];
    float bh[GH][GW], bs[GH][GW];            /* building HP, shake */
    uint16_t mini[GH][GW];
    uint8_t seen[GH][GW];
    mon_t mn[MAXM];
    part_t pt[MAXP];
    ftxt_t ft[MAXFT];
    uint8_t mist[64][64];
    int16_t lg[62][102];
    uint16_t qbt[MAXSAVEB];
    save_t s;
} world_t;
static world_t *W;
#define S (W->s)

static uint16_t *s_gnd;                       /* 2400x1920 native */
enum { SP_TREE0, SP_PALM = 5, SP_DEAD, SP_STUMP, SP_ROCK0, SP_ROCK1, SP_IRON, SP_FERN, SP_BERRY, SP_SHROOM, SP_CRATE, SP_PILLAR, SP_PILLAR2,
       SP_STATUE, SP_JEEP, SP_TENT, SP_ALTAR, SP_BLOCK, SP_N };
static spr_t SPR[SP_N];
#define KEY 0xF81F

static float s_cx, s_cy, s_face, s_swing, s_swingcd, s_hurt, s_walk, s_shake, s_clock, s_banner_t, s_spawn_t, s_amb_t, s_eat_t;
static int s_left, s_king_on;
static bool s_inside, s_swung;
static char s_banner[64];

/* ---------------- helpers ---------------- */
static uint32_t s_r = 1;
static uint32_t rn(void) { s_r ^= s_r << 13; s_r ^= s_r >> 17; s_r ^= s_r << 5; return s_r; }
static float rf01(void) { return (rn() & 0xFFFF) / 65536.0f; }
static float rr(float a, float b) { return a + (b - a) * rf01(); }
static float cl(float v, float a, float b) { return v < a ? a : v > b ? b : v; }
static uint32_t h2(int x, int y) { uint32_t h = (uint32_t)x * 374761393u + (uint32_t)y * 668265263u; h = (h ^ (h >> 13)) * 1274126177u; return h ^ (h >> 16); }
static float vn(float x, float y)
{
    int ix = (int)floorf(x), iy = (int)floorf(y);
    float fx = x - ix, fy = y - iy;
    fx = fx * fx * (3 - 2 * fx); fy = fy * fy * (3 - 2 * fy);
    float a = (h2(ix, iy) & 255), b = (h2(ix + 1, iy) & 255), c = (h2(ix, iy + 1) & 255), d = (h2(ix + 1, iy + 1) & 255);
    return (a + (b - a) * fx + (c - a) * fy + (a - b - c + d) * fx * fy) / 255.0f;
}
/* rectangle with half-pixel precision */
static void fr(float x, float y, float w, float h, uint16_t c)
{
    int x0 = (int)floorf(x * g_gs + 0.5f), x1 = (int)floorf((x + w) * g_gs + 0.5f), y0 = (int)floorf(y * g_gs + 0.5f), y1 = (int)floorf((y + h) * g_gs + 0.5f);
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > g_gw) x1 = g_gw;
    if (y1 > g_gh) y1 = g_gh;
    if (y0 < g_clip0) y0 = g_clip0;
    if (y1 > g_clip1) y1 = g_clip1;
    for (int j = y0; j < y1; j++) { uint16_t *p = g_scr + j * g_gw; for (int i = x0; i < x1; i++) p[i] = c; }
}
static void puff(float x, float y, float z, uint16_t c, int n, float sp)
{
    for (int i = 0; i < MAXP && n > 0; i++) {
        part_t *p = &W->pt[i];
        if (p->t > 0) continue;
        *p = (part_t){ x + rr(-3, 3), y + rr(-2, 2), z + rr(-3, 3), rr(-sp, sp), rr(-sp, sp) * 0.5f, rr(10, 10 + sp), rr(0.3f, 0.8f), c, (uint8_t)(rn() & 1) };
        n--;
    }
}
static void floatt(float x, float y, const char *s, uint16_t c)
{
    int b = 0;
    for (int i = 0; i < MAXFT; i++) { if (W->ft[i].t <= 0) { b = i; break; } if (W->ft[i].t < W->ft[b].t) b = i; }
    ftxt_t *f = &W->ft[b];
    f->x = x; f->y = y; f->t = 1.2f; f->c = c;
    snprintf(f->s, sizeof f->s, "%s", s);
}
static void banner(const char *s) { snprintf(s_banner, sizeof s_banner, "%s", s); s_banner_t = 3.2f; }
static void gain(int r, int n, float x, float y)
{
    int v = S.inv[r] + n;
    S.inv[r] = (uint16_t)(v > 999 ? 999 : v);
    char b[32];
    snprintf(b, sizeof b, "+%d %s", n, RNAME[r]);
    floatt(x, y, b, RGB(230, 240, 180));
}
static bool afford(const uint8_t *c) { for (int i = 0; i < R_N; i++) if (S.inv[i] < c[i]) return false; return true; }
static void pay(const uint8_t *c) { for (int i = 0; i < R_N; i++) S.inv[i] = (uint16_t)(S.inv[i] - c[i]); }

/* ---------------- world shape ---------------- */
#define BRY 410.0f
static float river_x(float y) { return 780 + 60 * sinf(y * 0.008f) + 30 * sinf(y * 0.021f); }
static float river_d(float x, float y) { return fabsf(x - river_x(y)) - (24 + 6 * vn(3, y / 40)); }     /* <0 inside */
static bool on_bridge(float x, float y) { return fabsf(y - BRY) < 12 && fabsf(x - river_x(BRY)) < 44; }
static bool is_water(float x, float y) { return river_d(x, y) < -3 && !on_bridge(x, y); }
static float seg_d(float px, float py, float ax, float ay, float bx, float by)
{
    float dx = bx - ax, dy = by - ay, t = cl(((px - ax) * dx + (py - ay) * dy) / (dx * dx + dy * dy), 0, 1);
    return hypotf(px - ax - dx * t, py - ay - dy * t);
}
static const int16_t ROAD[7][2] = { { 60, 590 }, { 300, 480 }, { 480, 505 }, { 640, 415 }, { 774, 410 }, { 900, 400 }, { 985, 385 } };
static float road_d(float x, float y)
{
    float d = 1e9f;
    for (int i = 0; i < 6; i++) d = fminf(d, seg_d(x, y, ROAD[i][0], ROAD[i][1], ROAD[i + 1][0], ROAD[i + 1][1]));
    d = fminf(d, seg_d(x, y, 300, 480, 190, 190));
    return fminf(d, seg_d(x, y, 480, 505, 560, 730));
}
#define RX0 890
#define RY0 290
#define RX1 1110
#define RY1 460
static float ruin_d(float x, float y) { return fmaxf(fmaxf(RX0 - x, x - RX1), fmaxf(RY0 - y, y - RY1)); }

/* ---------------- sprites ---------------- */
static uint16_t *sv_scr; static int sv_w, sv_h;
static bool spr_begin(int id, int w, int h, float ox, float oy)
{
    spr_t *s = &SPR[id];
    s->w = w * 2; s->h = h * 2; s->ox = ox; s->oy = oy;
    s->px = malloc((size_t)s->w * s->h * 2);
    s->l = malloc((size_t)s->h * 2 * sizeof(int16_t));
    if (!s->px || !s->l) { free(s->px); free(s->l); s->px = NULL; s->l = NULL; return false; }
    s->r = s->l + s->h;
    for (int i = 0; i < s->w * s->h; i++) s->px[i] = KEY;
    sv_scr = g_scr; sv_w = g_gw; sv_h = g_gh;
    g_scr = s->px; g_gw = s->w; g_gh = s->h;
    return true;
}
static void spr_end(int id)
{
    spr_t *s = &SPR[id];
    g_scr = sv_scr; g_gw = sv_w; g_gh = sv_h;
    for (int y = 0; y < s->h; y++) {
        const uint16_t *p = s->px + y * s->w;
        int a = 0, b = s->w;
        while (a < s->w && p[a] == KEY) a++;
        while (b > a && p[b - 1] == KEY) b--;
        s->l[y] = (int16_t)a; s->r[y] = (int16_t)b;
    }
    int n = 0;
    for (int pass = 0; pass < 2; pass++) {
        n = 0;
        for (int y = 0; y < s->h; y++) {
            const uint16_t *p = s->px + y * s->w;
            if (pass) s->row[y] = n;
            for (int x = 0; x < s->w;) {
                while (x < s->w && p[x] == KEY) x++;
                int a = x;
                while (x < s->w && p[x] != KEY) x++;
                if (x > a) { if (pass) { s->run[n * 2] = (int16_t)a; s->run[n * 2 + 1] = (int16_t)x; } n++; }
            }
        }
        if (!pass) { s->run = malloc((size_t)(n + 1) * 4); s->row = malloc((size_t)(s->h + 1) * 4); if (!s->run || !s->row) { free(s->run); free(s->row); s->run = NULL; s->row = NULL; return; } }
    }
    s->row[s->h] = n;
}
static void spr_draw(int id, float x, float y, int mode)     /* mode 0 solid, 1 see-through, 2 white flash */
{
    const spr_t *s = &SPR[id];
    if (!s->px) return;
    int X = (int)floorf((x - s->ox) * 2), Y = (int)floorf((y - s->oy) * 2);
    if (X >= g_gw || X + s->w <= 0) return;
    for (int j = Y < g_clip0 ? g_clip0 - Y : 0; j < s->h; j++) {
        int yy = Y + j;
        if (yy >= g_gh || yy >= g_clip1) break;
        int a = s->l[j], b = s->r[j];
        if (X + a < 0) a = -X;
        if (X + b > g_gw) b = g_gw - X;
        const uint16_t *p = s->px + j * s->w;
        uint16_t *d = g_scr + yy * g_gw + X;
        if (mode == 0 && s->run) {
            for (int k = s->row[j]; k < s->row[j + 1]; k++) {
                int u = s->run[k * 2], v = s->run[k * 2 + 1];
                if (u < a) u = a;
                if (v > b) v = b;
                if (v - u > 6) memcpy(d + u, p + u, (size_t)(v - u) * 2); else for (; u < v; u++) d[u] = p[u];
            }
        } else if (mode == 0) { for (int i = a; i < b; i++) if (p[i] != KEY) d[i] = p[i]; }
        else if (mode == 1) { for (int i = a; i < b; i++) if (p[i] != KEY) d[i] = blend50(d[i], blend50(d[i], p[i])); }
        else for (int i = a; i < b; i++) if (p[i] != KEY) d[i] = blend50(p[i], WHITE);
    }
}
static void leaves(float cx, float cy, float rx, float ry, uint16_t dark, uint16_t mid, uint16_t lite, int n)
{
    for (int i = 0; i < 16; i++) {                                /* mass of the canopy */
        float a = i * 2.4f, k = sqrtf(i / 16.0f);
        disc_f(cx + cosf(a) * rx * k * 0.78f, cy + 2 + sinf(a) * ry * k * 0.78f, rr(5, 7), dark);
    }
    for (int i = 0; i < 9; i++) {
        float a = i * 2.4f + 1, k = sqrtf(i / 9.0f);
        disc_f(cx - 1.5f + cosf(a) * rx * k * 0.62f, cy - 2 + sinf(a) * ry * k * 0.6f, rr(3.5f, 5.5f), lerp565(dark, mid, 0.55f));
    }
    for (int i = 0; i < n; i++) {                                 /* single leaves, lit from the upper left */
        float a = rr(0, 2 * PIF), k = sqrtf(rf01());
        float x = cosf(a) * k, y = sinf(a) * k;
        float lit = 0.5f - 0.38f * x - 0.55f * y + rr(-0.28f, 0.28f);
        uint16_t c = lit < 0.4f ? lerp565(dark, mid, lit * 2) : lerp565(mid, lite, (lit - 0.4f) * 1.5f);
        if (rn() & 1) ellipse_f(cx + x * rx, cy + y * ry, 1.5f, 0.7f, c); else ellipse_f(cx + x * rx, cy + y * ry, 0.8f, 1.3f, c);
    }
}
static void trunk(float cx, float base, float top, float w, uint16_t c)
{
    for (int i = -2; i <= 2; i++) {                               /* buttress roots */
        if (!i) continue;
        tri(cx + i * w * 0.18f - 1.4f, base - 9, cx + i * w * 0.18f + 1.4f, base - 9, cx + i * w * 0.62f, base + 1 - abs(i) * 0.8f, shade565(c, i < 0 ? 0.95f : 0.65f));
    }
    for (float y = top; y < base; y += 0.5f) {
        float k = (y - top) / (base - top), hw = w * (0.32f + 0.22f * k * k), wob = sinf(y * 0.22f) * 0.8f;
        fr(cx - hw + wob, y, hw * 2, 0.5f, c);
        fr(cx - hw + wob, y, hw * 0.45f, 0.5f, shade565(c, 1.3f));
        fr(cx + hw * 0.35f + wob, y, hw * 0.65f, 0.5f, shade565(c, 0.62f));
    }
    for (int i = 0; i < 7; i++) thick_line(cx + rr(-w * 0.3f, w * 0.3f), rr(top, base - 5), cx + rr(-w * 0.3f, w * 0.3f), rr(base - 12, base - 2), 0.5f, shade565(c, 0.5f));
    for (int i = 0; i < 12; i++) ellipse_f(cx - w * 0.3f + rr(-1, 2.5f), rr(top + 4, base), 1.2f, 0.8f, rn() & 1 ? RGB(74, 104, 40) : RGB(52, 80, 34));   /* moss */
}
static void vines(float cx, float y, float rx, int n)
{
    for (int i = 0; i < n; i++) {
        float x = cx + rr(-rx, rx), len = rr(8, 20), px = x, py = y;
        for (float t = 0; t < len; t += 2) {
            float nx = x + sinf(t * 0.3f + i) * 1.1f;
            thick_line(px, py, nx, y + t, 0.6f, RGB(46, 70, 28));
            if (((int)t / 2) & 1) ellipse_f(nx + 0.9f, y + t, 1.1f, 0.6f, RGB(80, 122, 44));
            px = nx; py = y + t;
        }
    }
}
static void rockshape(float cx, float cy, float rx, float ry, uint16_t c)
{
    ellipse_f(cx, cy, rx, ry, shade565(c, 0.55f));
    ellipse_f(cx - rx * 0.08f, cy - ry * 0.12f, rx * 0.9f, ry * 0.86f, c);
    ellipse_f(cx - rx * 0.25f, cy - ry * 0.34f, rx * 0.58f, ry * 0.5f, shade565(c, 1.22f));
    for (int i = 0; i < 5; i++) { float x = cx + rr(-rx, rx) * 0.6f, y = cy + rr(-ry, ry) * 0.5f; thick_line(x, y, x + rr(-4, 4), y + rr(1, 4), 0.5f, shade565(c, 0.45f)); }
    for (int i = 0; i < 16; i++) { float a = rr(PIF, 2 * PIF); ellipse_f(cx + cosf(a) * rx * 0.7f, cy + sinf(a) * ry * rr(0.4f, 0.8f), 1.5f, 0.8f, rn() & 1 ? RGB(70, 106, 42) : RGB(94, 130, 52)); }
}
static void stone_px(float x, float y, float w, float h, uint16_t c)
{
    fr(x, y, w, h, shade565(c, 0.5f));
    fr(x, y, w - 0.5f, h - 0.5f, c);
    fr(x, y, w - 0.5f, 0.5f, shade565(c, 1.3f));
    fr(x, y, 0.5f, h - 0.5f, shade565(c, 1.2f));
    for (int i = 0; i < (int)(w * h / 14); i++) pset_f(x + rr(1, w - 1), y + rr(1, h - 1), shade565(c, rn() & 1 ? 0.75f : 1.15f));
}
static void build_sprites(void)
{
    static const uint16_t PAL[5][3] = {
        { RGB(14, 36, 16), RGB(40, 84, 30), RGB(112, 150, 52) }, { RGB(24, 38, 14), RGB(66, 88, 28), RGB(146, 152, 58) },
        { RGB(10, 36, 28), RGB(28, 80, 54), RGB(90, 146, 86) },  { RGB(18, 34, 12), RGB(48, 74, 24), RGB(124, 134, 46) },
        { RGB(40, 28, 12), RGB(104, 74, 26), RGB(172, 130, 48) },
    };
    s_r = 991;
    for (int v = 0; v < 5; v++) {
        if (!spr_begin(SP_TREE0 + v, 56, 72, 28, 67)) continue;
        float top = 26 + (v & 1) * 3;
        trunk(28, 67, top, 9 + (v == 2) * 3, v == 2 ? RGB(92, 80, 62) : v == 1 ? RGB(84, 62, 40) : RGB(76, 58, 42));
        if (v == 2) { ellipse_f(28, 52, 2, 3.2f, RGB(18, 12, 10)); }                        /* a hollow in the old one */
        thick_line(28, 42, 14, 28, 2.4f, RGB(62, 46, 32)); thick_line(28, 40, 42, 27, 2.2f, RGB(50, 38, 28));
        leaves(28, 22, 24, 17 + (v == 3) * 2, PAL[v][0], PAL[v][1], PAL[v][2], 520);
        vines(28, 33, 19, 5 + (v == 0) * 2);
        spr_end(SP_TREE0 + v);
    }
    if (spr_begin(SP_PALM, 56, 72, 26, 67)) {
        for (float t = 0; t < 1; t += 0.012f) {
            float x = 26 + 8 * t * t, y = 67 - 46 * t;
            fr(x - 2.2f + t * 0.6f, y, 4.4f - t * 1.2f, 1, ((int)(t * 30) & 1) ? RGB(112, 90, 58) : RGB(86, 68, 44));
            fr(x + 0.8f, y, 1.3f, 1, RGB(62, 48, 32));
        }
        for (int i = 0; i < 9; i++) {
            float a = -PIF + i * (PIF / 8) * 1.12f - 0.2f, px = 34, py = 21;
            uint16_t c = i < 5 ? RGB(96, 140, 50) : RGB(52, 98, 40);
            for (float t = 0.06f; t <= 1; t += 0.06f) {
                float x = 34 + cosf(a) * 21 * t, y = 21 + sinf(a) * 13 * t + 13 * t * t;
                thick_line(px, py, x, y, 1.0f, c);
                float l = 6 * sinf(t * 3) + 1;
                thick_line(x, y, x - 1.5f + cosf(a) * 2, y + l, 0.8f, shade565(c, 0.8f));
                thick_line(x, y, x + 1 + cosf(a) * 3, y - l * 0.3f, 0.7f, shade565(c, 1.15f));
                px = x; py = y;
            }
        }
        disc_f(33, 23, 1.8f, RGB(96, 62, 34)); disc_f(36, 24, 1.8f, RGB(78, 50, 28));
        spr_end(SP_PALM);
    }
    if (spr_begin(SP_DEAD, 56, 72, 28, 67)) {
        uint16_t c = RGB(112, 104, 92);
        trunk(28, 67, 34, 8, c);
        static const int8_t BR[9][5] = { { 28, 38, 14, 22, 3 }, { 28, 36, 42, 18, 3 }, { 28, 36, 27, 12, 3 }, { 14, 22, 5, 17, 2 }, { 14, 22, 13, 8, 2 },
                                         { 42, 18, 51, 13, 2 }, { 42, 18, 39, 6, 2 }, { 27, 14, 20, 3, 1 }, { 27, 14, 33, 4, 1 } };
        for (int i = 0; i < 9; i++) { thick_line(BR[i][0], BR[i][1], BR[i][2], BR[i][3], BR[i][4], shade565(c, 0.8f)); thick_line(BR[i][0] - 0.5f, BR[i][1], BR[i][2] - 0.5f, BR[i][3], BR[i][4] * 0.4f, shade565(c, 1.2f)); }
        vines(24, 24, 14, 6);
        spr_end(SP_DEAD);
    }
    if (spr_begin(SP_STUMP, 20, 14, 10, 10)) {
        ellipse_f(10, 9, 7, 4, RGB(48, 36, 26)); fr(5, 5, 10, 4, RGB(78, 58, 40)); ellipse_f(10, 5, 5, 2.4f, RGB(172, 136, 88)); ellipse_f(10, 5, 3, 1.3f, RGB(130, 98, 60));
        spr_end(SP_STUMP);
    }
    for (int v = 0; v < 3; v++) {
        if (!spr_begin(SP_ROCK0 + v, 28, 24, 14, 19)) continue;
        uint16_t c = v == 2 ? RGB(104, 86, 78) : v ? RGB(112, 116, 112) : RGB(100, 104, 108);
        if (v != 1) rockshape(20, 15, 6.5f, 5.5f, c);
        rockshape(12, 13, v == 1 ? 11 : 9.5f, 8, c);
        if (v == 2) for (int i = 0; i < 8; i++) {                /* rusty ore with bright flecks */
            float x = rr(6, 21), y = rr(8, 18);
            ellipse_f(x, y, 2, 1.3f, RGB(190, 104, 56)); pset_f(x - 0.5f, y - 0.5f, RGB(255, 222, 180)); pset_f(x, y - 0.5f, RGB(255, 200, 150));
        }
        spr_end(SP_ROCK0 + v);
    }
    if (spr_begin(SP_FERN, 24, 20, 12, 17)) {
        for (int i = 0; i < 9; i++) {
            float a = -PIF * (0.06f + 0.11f * i), px = 12, py = 17;
            uint16_t c = i & 1 ? RGB(66, 124, 44) : RGB(100, 156, 58);
            for (float t = 0.12f; t <= 1; t += 0.12f) {
                float x = 12 + cosf(a) * 11 * t, y = 17 + sinf(a) * 14 * t + 5 * t * t;
                thick_line(px, py, x, y, 0.8f, c);
                ellipse_f(x, y, 1.9f * (1.1f - t), 1, c); px = x; py = y;
            }
        }
        spr_end(SP_FERN);
    }
    if (spr_begin(SP_BERRY, 24, 20, 12, 17)) {
        leaves(12, 10, 10, 7, RGB(18, 44, 20), RGB(46, 92, 38), RGB(98, 144, 60), 130);
        for (int i = 0; i < 11; i++) { float x = rr(4, 20), y = rr(5, 15); disc_f(x, y, 1.4f, RGB(190, 30, 58)); pset_f(x - 0.5f, y - 0.5f, RGB(255, 170, 190)); }
        spr_end(SP_BERRY);
    }
    if (spr_begin(SP_SHROOM, 20, 18, 10, 15)) {
        static const float MS[4][3] = { { 6, 15, 3 }, { 13, 16, 3.6f }, { 10, 12, 4.4f }, { 16, 12, 2.4f } };
        for (int i = 0; i < 4; i++) {
            float x = MS[i][0], y = MS[i][1], r = MS[i][2];
            fr(x - 0.7f, y - r * 1.6f, 1.6f, r * 1.6f, RGB(200, 226, 214));
            ellipse_f(x, y - r * 1.6f, r, r * 0.66f, RGB(24, 140, 130)); ellipse_f(x - 0.4f, y - r * 1.75f, r * 0.8f, r * 0.42f, RGB(80, 244, 214));
            pset_f(x, y - r * 1.8f, WHITE); pset_f(x + 1, y - r * 1.6f, WHITE);
        }
        spr_end(SP_SHROOM);
    }
    if (spr_begin(SP_CRATE, 20, 20, 10, 16)) {
        fr(2, 3, 16, 14, RGB(58, 42, 28)); fr(3, 3.5f, 14, 5, RGB(142, 108, 68)); fr(3, 9, 14, 7, RGB(110, 82, 52));
        for (int i = 0; i < 3; i++) fr(3, 11 + i * 2.2f, 14, 0.5f, RGB(70, 50, 34));
        thick_line(4, 15, 16, 9.5f, 1.2f, RGB(136, 102, 64)); fr(8.5f, 7, 3, 3.5f, RGB(196, 172, 90));
        for (int i = 0; i < 6; i++) ellipse_f(rr(3, 16), rr(3, 6), 1.6f, 0.8f, RGB(76, 112, 44));
        spr_end(SP_CRATE);
    }
    for (int v = 0; v < 2; v++) {
        if (!spr_begin(SP_PILLAR + v, 24, 46, 12, 41)) continue;
        uint16_t c = RGB(128, 126, 108);
        float top = v ? 22 : 6;
        stone_px(3, 36, 18, 6, shade565(c, 0.85f));
        for (float y = 32; y > top; y -= 5) stone_px(5 + ((int)y & 1) * 0.5f, y, 13.5f, 5, shade565(c, rr(0.88f, 1.05f)));
        if (!v) { stone_px(2, 3, 20, 5, c); vines(12, 6, 9, 7); }
        else { tri(5, 27, 11, 20, 12, 27, c); tri(12, 27, 16, 23, 18, 27, shade565(c, 0.8f)); vines(12, 26, 6, 3); }
        for (int i = 0; i < 20; i++) ellipse_f(rr(4, 19), rr(top + 1, 41), 1.4f, 0.8f, RGB(70, 100, 44));
        spr_end(SP_PILLAR + v);
    }
    if (spr_begin(SP_STATUE, 34, 50, 17, 45)) {                    /* a fallen god: moss-eaten antlered head */
        uint16_t c = RGB(122, 124, 110);
        stone_px(3, 37, 28, 9, shade565(c, 0.8f)); stone_px(6, 32, 22, 6, shade565(c, 0.92f));
        ellipse_f(17, 21, 10, 13, shade565(c, 0.6f)); ellipse_f(16, 20.5f, 9, 12, c); ellipse_f(13.5f, 16, 5, 7, shade565(c, 1.18f));
        ellipse_f(12.5f, 20, 2.4f, 1.8f, RGB(24, 26, 22)); ellipse_f(20.5f, 20, 2.4f, 1.8f, RGB(24, 26, 22));
        tri(16.5f, 20, 14.5f, 26, 18.5f, 26, shade565(c, 0.72f)); fr(12.5f, 28.5f, 8, 1, RGB(40, 42, 36));
        thick_line(10, 10, 4, 3, 2.4f, c); thick_line(5.5f, 5, 1.5f, 6, 1.4f, c); thick_line(23, 10, 28, 5, 2.4f, shade565(c, 0.8f));
        thick_line(21, 9, 18, 18, 0.6f, RGB(50, 52, 44)); thick_line(18, 18, 22, 27, 0.6f, RGB(50, 52, 44));
        for (int i = 0; i < 46; i++) ellipse_f(rr(6, 28), rn() & 1 ? rr(6, 13) : rr(30, 44), 1.7f, 0.9f, rn() & 1 ? RGB(66, 98, 42) : RGB(92, 126, 52));
        vines(17, 11, 10, 5);
        spr_end(SP_STATUE);
    }
    if (spr_begin(SP_JEEP, 48, 36, 24, 29)) {
        uint16_t c = RGB(112, 70, 42);
        ellipse_f(11, 28, 5, 5, RGB(22, 22, 22)); ellipse_f(37, 28, 5, 5, RGB(22, 22, 22)); disc_f(11, 28, 2, RGB(96, 76, 60)); disc_f(37, 28, 2, RGB(96, 76, 60));
        fr(3, 15, 42, 11, shade565(c, 0.7f)); fr(3, 15, 42, 4, c); fr(3, 14, 15, 2, shade565(c, 1.25f));
        fr(18, 6, 1.5f, 10, RGB(60, 52, 44)); fr(40, 6, 1.5f, 10, RGB(60, 52, 44)); fr(18, 5, 23.5f, 1.5f, RGB(80, 66, 52)); fr(20, 8, 9, 7, RGB(66, 84, 80)); thick_line(21, 14, 28, 8, 0.5f, RGB(170, 190, 184));
        ellipse_f(5, 20, 1.6f, 2, RGB(196, 190, 150));
        for (int i = 0; i < 40; i++) ellipse_f(rr(4, 44), rr(15, 25), 1.2f, 0.7f, rn() & 1 ? RGB(150, 84, 40) : RGB(76, 48, 34));
        for (int i = 0; i < 34; i++) ellipse_f(rr(24, 46), rr(4, 20), 1.8f, 1, rn() & 1 ? RGB(56, 92, 38) : RGB(90, 128, 50));
        vines(34, 6, 9, 6);
        spr_end(SP_JEEP);
    }
    if (spr_begin(SP_TENT, 44, 34, 22, 29)) {
        tri(22, 3, 3, 29, 41, 29, RGB(116, 108, 70)); tri(22, 3, 22, 29, 41, 29, RGB(82, 78, 52)); tri(22, 10, 14, 29, 27, 29, RGB(24, 22, 18));
        tri(31, 15, 29, 23, 35, 22, RGB(40, 38, 28)); fr(21.5f, 1, 1, 6, RGB(90, 66, 42)); thick_line(3, 29, 0, 31, 0.6f, RGB(180, 170, 140));
        for (int i = 0; i < 20; i++) { float y = rr(12, 28); ellipse_f(22 - (y - 3) * 0.6f + rr(0, 5), y, 1.5f, 0.8f, RGB(70, 100, 44)); }
        spr_end(SP_TENT);
    }
    if (spr_begin(SP_ALTAR, 40, 36, 20, 28)) {
        uint16_t c = RGB(110, 108, 104);
        stone_px(2, 21, 36, 10, shade565(c, 0.75f)); stone_px(6, 13, 28, 9, c); ellipse_f(20, 13, 13, 4, shade565(c, 1.2f)); ellipse_f(20, 13, 8, 2.4f, RGB(20, 40, 38));
        for (int i = 0; i < 6; i++) { float x = 9 + i * 4.3f; fr(x, 16, 1, 4, RGB(60, 220, 190)); fr(x, 16 + (i % 3), 2.5f, 1, RGB(60, 220, 190)); }
        for (int i = 0; i < 18; i++) ellipse_f(rr(3, 37), rr(22, 30), 1.7f, 0.9f, RGB(66, 96, 42));
        spr_end(SP_ALTAR);
    }
    if (spr_begin(SP_BLOCK, 24, 28, 12, 23)) {
        uint16_t c = RGB(118, 116, 100);
        stone_px(2, 13, 11, 10, shade565(c, 0.9f)); stone_px(13, 14, 9, 9, shade565(c, 0.8f)); stone_px(4, 5, 13, 9, c);
        for (int i = 0; i < 22; i++) ellipse_f(rr(3, 20), rn() & 1 ? rr(4, 7) : rr(12, 23), 1.6f, 0.8f, rn() & 1 ? RGB(66, 98, 42) : RGB(92, 126, 52));
        vines(11, 7, 7, 4);
        spr_end(SP_BLOCK);
    }
}

/* ---------------- world generation ---------------- */
static int add_node(float x, float y, int kind, int var)
{
    int tx = (int)x / TS, ty = (int)y / TS;
    if (W->nn >= MAXN || tx < 0 || ty < 0 || tx >= GW || ty >= GH || W->ni[ty][tx] >= 0) return -1;
    W->nd[W->nn] = (node_t){ x, y, (uint8_t)kind, (uint8_t)var, (uint8_t)ND[kind].hp, 0, 0 };
    W->ni[ty][tx] = (int16_t)W->nn;
    return W->nn++;
}
static void gen_nodes(void)
{
    memset(W->ni, 0xFF, sizeof W->ni);
    W->nn = 0;
    s_r = S.seed | 1;
    /* the places people left behind */
    add_node(1000, 340, N_ALTAR, 0); add_node(1000, 304, N_STATUE, 0);
    static const int16_t PL[8][3] = { { 910, 320, 0 }, { 950, 310, 1 }, { 1050, 310, 0 }, { 1090, 330, 1 }, { 910, 430, 1 }, { 960, 450, 0 }, { 1050, 450, 1 }, { 1090, 430, 0 } };
    for (int i = 0; i < 8; i++) add_node(PL[i][0], PL[i][1], N_PILLAR, PL[i][2]);
    for (int i = 0; i < 9; i++) add_node(rr(895, 1105), i & 1 ? rr(292, 308) : rr(442, 458), N_BLOCK, 0);
    add_node(190, 170, N_TENT, 0); add_node(566, 740, N_JEEP, 0);
    add_node(1070, 390, N_CRATE, 0); add_node(930, 370, N_CRATE, 1); add_node(230, 190, N_CRATE, 2);
    add_node(610, 750, N_CRATE, 3); add_node(1090, 90, N_CRATE, 4); add_node(1090, 850, N_CRATE, 5);
    add_node(1130, 100, N_STATUE, 0); add_node(1130, 830, N_PILLAR, 0); add_node(1050, 830, N_PILLAR, 1);
    for (int ty = 0; ty < GH; ty++) for (int tx = 0; tx < GW; tx++) {
        float x = tx * TS + 10 + rr(-5, 5), y = ty * TS + 10 + rr(-4, 6);
        bool edge = tx < 1 || ty < 1 || tx >= GW - 1 || ty >= GH - 1;
        float rd = river_d(x, y), pd = road_d(x, y), cd = hypotf(x - 300, y - 480), k = rf01();
        if (rd < 9 || W->ni[ty][tx] >= 0) continue;
        if (!edge && (cd < 52 || pd < 15 || ruin_d(x, y) < 4)) { if (ruin_d(x, y) < 0 && k < 0.05f) add_node(x, y, rn() & 1 ? N_FERN : N_SHROOM, 0); continue; }
        float dens = 0.10f + 0.22f * vn(x / 130 + 9, y / 130);
        if (edge) dens = 0.75f;
        bool east = x > river_x(y);
        if (k < dens) {
            int v = (int)(rn() % 100), t = v < 26 ? 0 : v < 44 ? 1 : v < 62 ? 2 : v < 76 ? 3 : v < 82 ? 4 : v < 92 ? SP_PALM : SP_DEAD;
            if (rd < 45 && (rn() & 1)) t = SP_PALM;
            add_node(x, y, N_TREE, t);
        } else if (k < dens + 0.034f) add_node(x, y, N_ROCK, rn() & 1);
        else if (k < dens + 0.034f + (east ? 0.032f : 0.006f)) add_node(x, y, N_IRON, 0);
        else if (k < dens + 0.13f) add_node(x, y, N_FERN, 0);
        else if (k < dens + 0.15f) add_node(x, y, N_BERRY, 0);
        else if (k < dens + 0.165f) add_node(x, y, N_SHROOM, 0);
    }
    add_node(262, 440, N_ROCK, 0); add_node(345, 436, N_ROCK, 1); add_node(350, 520, N_BERRY, 0); add_node(255, 520, N_FERN, 0); add_node(330, 540, N_FERN, 0);
}
static void loading(int pct)
{
    gfx_clear(RGB(6, 12, 10));
    text_center(200, 100, "THE JUNGLE REMEMBERS", 2, RGB(150, 190, 120));
    rect(120, 128, 160, 4, RGB(24, 36, 26)); rect(120, 128, 160 * pct / 100, 4, RGB(120, 190, 90));
    text_center(200, 142, "LEFT THUMB WALKS, RIGHT THUMB ACTS", 1, RGB(90, 116, 88));
    plat_present();
}
static void gen_ground(void)
{
    int nw = WW * 2, nh = WH * 2;
    for (int by = 0; by < nh / 4; by++) {
        if (by % 60 == 0) loading(5 + by * 70 / (nh / 4));
        float y = by * 2 + 1;
        for (int bx = 0; bx < nw / 4; bx++) {
            float x = bx * 2 + 1;
            float a = vn(x / 70, y / 70), b = vn(x / 17 + 40, y / 17), c = vn(x / 6, y / 6 + 70);
            uint16_t col = lerp565(RGB(24, 40, 20), RGB(58, 78, 32), a * 0.6f + b * 0.4f);
            col = lerp565(col, RGB(64, 52, 30), cl((c * 0.6f + b * 0.6f - 0.62f) * 2.4f, 0, 0.75f));       /* leaf litter */
            int gt = 0;
            float pd = road_d(x, y) + (c - 0.5f) * 9, rd = river_d(x, y), ud = ruin_d(x, y) + (b - 0.5f) * 26;
            float cd = hypotf(x - 300, y - 480) + (b - 0.5f) * 30;
            if (cd < 60) { col = lerp565(col, RGB(96, 98, 48), cl((60 - cd) / 26, 0, 0.7f)); gt = 1; }
            if (pd < 13) { col = lerp565(col, RGB(94, 78, 50), cl((13 - pd) / 7, 0, 0.8f)); gt = 1; }
            if (ud < 0) { col = lerp565(col, RGB(80, 80, 66), cl(-ud / 10, 0, 0.85f)); gt = 3; }
            if (rd < 9) col = lerp565(col, RGB(70, 58, 38), cl((9 - rd) / 7, 0, 0.9f));
            if (rd < 0) { col = lerp565(RGB(48, 74, 60), RGB(14, 44, 48), cl(-rd / 14 + (c - 0.5f) * 0.3f, 0, 1)); gt = 2; }
            if (!(by % 10) && !(bx % 10)) {
                uint16_t m = gt == 2 ? RGB(40, 100, 110) : gt == 3 ? RGB(130, 130, 112) : gt == 1 ? RGB(120, 104, 64) : lerp565(RGB(26, 52, 24), RGB(44, 76, 32), a);
                W->mini[by / 10][bx / 10] = m; W->gm[by / 10][bx / 10] = (uint8_t)gt;
            }
            for (int j = 0; j < 4; j++) {
                uint16_t *p = s_gnd + (by * 4 + j) * nw + bx * 4;
                uint32_t h = h2(bx, by * 4 + j);
                for (int i = 0; i < 4; i++, h >>= 5) p[i] = (rd < 0) ? col : shade565(col, 0.82f + (h & 31) * 0.0115f);
            }
        }
    }
    /* everything below is drawn on the ground with the normal primitives */
    uint16_t *scr = g_scr;
    int gw = g_gw, gh = g_gh;
#define GROUND_ON() do { scr = g_scr; g_scr = s_gnd; g_gw = nw; g_gh = nh; } while (0)
#define GROUND_OFF() do { g_scr = scr; g_gw = gw; g_gh = gh; } while (0)
    GROUND_ON();
    s_r = 4242;
    for (int i = 0; i < 2600; i++) {                                       /* old road and temple slabs */
        float x = rr(20, WW - 20), y = rr(20, WH - 20);
        if (i < 900) { x = rr(RX0 - 6, RX1 + 6); y = rr(RY0 - 6, RY1 + 6); }
        else if (i < 2300) { int k = rn() % 6; float t = rf01(); x = ROAD[k][0] + (ROAD[k + 1][0] - ROAD[k][0]) * t + rr(-9, 9); y = ROAD[k][1] + (ROAD[k + 1][1] - ROAD[k][1]) * t + rr(-9, 9); }
        else continue;
        if (river_d(x, y) < 6) continue;
        x = floorf(x / 7) * 7 + ((int)(y / 6) & 1) * 3; y = floorf(y / 6) * 6;
        uint32_t h = h2((int)x, (int)y);
        if ((h & 7) < 2) continue;
        uint16_t c = lerp565(RGB(82, 82, 68), RGB(116, 112, 92), (h >> 4 & 15) / 15.0f);
        fr(x, y, 6.5f, 5.5f, shade565(c, 0.45f)); fr(x + 0.5f, y, 5.5f, 4.5f, c); fr(x + 0.5f, y, 5.5f, 0.5f, shade565(c, 1.25f));
        if (h & 0x300) thick_line(x + 1, y + 1, x + 5, y + 4, 0.5f, shade565(c, 0.6f));
        if (h & 0x400) ellipse_f(x + 2, y + 3.5f, 2, 1, RGB(62, 88, 38));
    }
    float bx = river_x(BRY);
    fr(bx - 42, BRY - 14, 84, 29, RGB(16, 30, 28));
    for (int i = 0; i < 12; i++) for (int j = 0; j < 4; j++) if (h2(i, j) % 11) stone_px(bx - 42 + i * 7, BRY - 13 + j * 6.5f, 7, 6.5f, lerp565(RGB(100, 98, 82), RGB(132, 126, 106), rf01()));
    for (int i = 0; i < 13; i++) { stone_px(bx - 42 + i * 6.5f, BRY - 17, 6, 5, RGB(112, 110, 94)); if (h2(i, 9) % 4) stone_px(bx - 42 + i * 6.5f, BRY + 12, 6, 5, RGB(122, 118, 100)); }
    for (int i = 0; i < 90; i++) ellipse_f(bx + rr(-42, 42), BRY + (rn() & 1 ? rr(-16, -9) : rr(9, 17)), 2, 1, rn() & 1 ? RGB(60, 92, 38) : RGB(86, 120, 48));
    GROUND_OFF(); loading(82); GROUND_ON();
    for (int i = 0; i < 26000; i++) {                                      /* grass, leaves, flowers, roots */
        float x = rr(1, WW - 1), y = rr(1, WH - 1), rd = river_d(x, y);
        if (rd < 1) { if (rd > -5 && !on_bridge(x, y) && fabsf(y - BRY) > 20 && (rn() & 3) == 0) { for (int k = 0; k < 4; k++) thick_line(x + k, y, x + k + rr(-1, 1), y - rr(3, 7), 0.6f, RGB(84, 112, 48)); } continue; }
        bool stone = ruin_d(x, y) < 0 || road_d(x, y) < 10;
        uint32_t k = rn() % 100;
        if (stone && k > 24) continue;
        if (k < 58) {
            uint16_t c = lerp565(RGB(48, 78, 28), RGB(104, 128, 50), rf01());
            for (int j = 0; j < 3; j++) thick_line(x + j * 0.9f, y, x + j * 0.9f + rr(-1.4f, 1.4f), y - rr(1.5f, 4), 0.5f, shade565(c, 0.8f + j * 0.15f));
        } else if (k < 90) {
            static const uint16_t LF[5] = { RGB(120, 84, 36), RGB(94, 60, 30), RGB(140, 110, 48), RGB(84, 92, 36), RGB(70, 46, 28) };
            ellipse_f(x, y, rr(0.8f, 1.6f), rr(0.5f, 0.9f), LF[rn() % 5]);
        } else if (k < 94) {
            uint16_t c = rn() % 3 ? RGB(224, 210, 232) : RGB(236, 160, 70);
            for (int j = 0; j < 4; j++) pset_f(x + rr(-2, 2), y + rr(-2, 2), c);
        } else if (k < 96) {                                               /* surface roots */
            float a = rr(0, 6.28f), px = x, py = y;
            for (int j = 0; j < 9; j++) { a += rr(-0.5f, 0.5f); float qx = px + cosf(a) * 2.4f, qy = py + sinf(a) * 1.5f; thick_line(px, py + 0.5f, qx, qy + 0.5f, 1.3f, RGB(26, 22, 14)); thick_line(px, py, qx, qy, 0.8f, RGB(84, 66, 44)); px = qx; py = qy; }
        } else ellipse_f(x, y, 1.4f, 0.9f, RGB(98, 100, 94));
    }
    for (int i = 0; i < 90; i++) {                                         /* lily pads */
        float y = rr(5, WH - 5), x = river_x(y) + rr(-16, 16);
        if (fabsf(y - BRY) < 26) continue;
        ellipse_f(x, y, 2.6f, 1.7f, RGB(40, 90, 46)); ellipse_f(x - 0.4f, y - 0.3f, 2, 1.2f, RGB(70, 126, 58));
        if (!(i % 5)) disc_f(x, y - 0.8f, 1, RGB(244, 196, 220));
    }
    for (int i = 0; i < W->nn; i++) {                                      /* contact shade under the big trees */
        const node_t *n = &W->nd[i];
        if (n->kind == N_TREE) { ellipse_blend_f(n->x + 4, n->y + 1, 17, 8, lerp565(RGB(20, 34, 18), RGB(34, 46, 24), 0.5f)); }
        else if (n->kind != N_FERN && n->kind != N_SHROOM) ellipse_blend_f(n->x + 2, n->y, ND[n->kind].r + 5, 5, RGB(18, 26, 16));
    }
    GROUND_OFF();
    for (int y = 0; y < 64; y++) for (int x = 0; x < 64; x++) {            /* wrapping mist noise */
        float v = 0;
        for (int o = 0; o < 3; o++) {
            int p = 4 << o; float fx = x * p / 64.0f, fy = y * p / 64.0f;
            int ix = (int)fx, iy = (int)fy; float u = fx - ix, w = fy - iy; u = u * u * (3 - 2 * u); w = w * w * (3 - 2 * w);
#define MH(a, b) ((h2(((a) % p) + o * 100, (b) % p) & 255) / 255.0f)
            v += ((MH(ix, iy) * (1 - u) + MH(ix + 1, iy) * u) * (1 - w) + (MH(ix, iy + 1) * (1 - u) + MH(ix + 1, iy + 1) * u) * w) / (1 << o);
        }
        W->mist[y][x] = (uint8_t)(cl((v / 1.75f - 0.42f) * 3.4f, 0, 1) * 255);
    }
    loading(100);
}

/* ---------------- save ---------------- */
static void game_save(void)
{
    S.nbld = 0;
    for (int y = 0; y < GH; y++) for (int x = 0; x < GW; x++) {
        if (!W->bt[y][x] && !W->fl[y][x]) continue;
        if (S.nbld >= MAXSAVEB) continue;
        int b = W->bt[y][x];
        S.bld[S.nbld].pos = (uint16_t)(y * GW + x);
        S.bld[S.nbld].b = (uint8_t)(b | (W->fl[y][x] ? 0x80 : 0));
        S.bld[S.nbld++].hp = (uint8_t)(b ? cl(W->bh[y][x] * 100 / BD[b].hp, 1, 100) : 0);
    }
    for (int i = 0; i < W->nn; i++) S.away[i] = W->nd[i].away;
    plat_save("jungle", &S, sizeof S);
}
static void update_roofs(void)
{
    /* flood the outside; whatever stays dry behind walls and doors is indoors */
    memset(W->rf, 1, sizeof W->rf);
    static uint16_t q[GW * GH];
    int a = 0, b = 0;
#define WALLT(t) ((t) == B_WALL || (t) == B_SWALL || (t) == B_DOOR)
#define PUSH(X, Y) do { if (W->rf[Y][X] == 1 && !WALLT(W->bt[Y][X])) { W->rf[Y][X] = 0; q[b++] = (uint16_t)((Y) * GW + (X)); } } while (0)
    for (int x = 0; x < GW; x++) { PUSH(x, 0); PUSH(x, GH - 1); }
    for (int y = 0; y < GH; y++) { PUSH(0, y); PUSH(GW - 1, y); }
    while (a < b) {
        int x = q[a] % GW, y = q[a] / GW; a++;
        if (x) PUSH(x - 1, y);
        if (y) PUSH(x, y - 1);
        if (x < GW - 1) PUSH(x + 1, y);
        if (y < GH - 1) PUSH(x, y + 1);
    }
    for (int y = 0; y < GH; y++) for (int x = 0; x < GW; x++) if (WALLT(W->bt[y][x])) W->rf[y][x] = 0;
    for (int y = 1; y < GH - 1; y++) for (int x = 1; x < GW - 1; x++) {
        if (W->rf[y][x] != 1) continue;
        for (int j = -1; j <= 1; j++) for (int i = -1; i <= 1; i++) if (WALLT(W->bt[y + j][x + i])) W->rf[y + j][x + i] = 2;
    }
}
static int count_blds(void) { int n = 0; for (int y = 0; y < GH; y++) for (int x = 0; x < GW; x++) n += W->bt[y][x] || W->fl[y][x]; return n; }

/* ---------------- collision ---------------- */
enum { H_NONE, H_NODE, H_BUILD, H_WATER };
static int blocked(float x, float y, float r, bool mon, int *bt)
{
    if (x < 14 || y < 14 || x > WW - 14 || y > WH - 10) return H_NODE;
    int x0 = (int)(x - r) / TS, x1 = (int)(x + r) / TS, y0 = (int)(y - r * 0.6f) / TS, y1 = (int)(y + r * 0.6f) / TS;
    for (int j = y0; j <= y1; j++) for (int i = x0; i <= x1; i++) {
        if (i < 0 || j < 0 || i >= GW || j >= GH) continue;
        int b = W->bt[j][i];
        if (b && (mon ? BD[b].sm : BD[b].sp)) { if (bt) *bt = j * GW + i; return H_BUILD; }
    }
    int tx = (int)x / TS, ty = (int)y / TS;
    for (int j = ty - 1; j <= ty + 1; j++) for (int i = tx - 1; i <= tx + 1; i++) {
        if (i < 0 || j < 0 || i >= GW || j >= GH || W->ni[j][i] < 0) continue;
        const node_t *n = &W->nd[W->ni[j][i]];
        if (n->away || ND[n->kind].r <= 0) continue;
        float dx = x - n->x, dy = (y - n->y) * 1.5f, rr2 = ND[n->kind].r + r * 0.6f;
        if (dx * dx + dy * dy < rr2 * rr2) return H_NODE;
    }
    if (!mon && is_water(x, y)) return H_WATER;
    return H_NONE;
}
static void break_build(int tx, int ty)
{
    puff(tx * TS + 10, ty * TS + 10, 6, W->bt[ty][tx] == B_SWALL || W->bt[ty][tx] == B_FORGE ? RGB(140, 140, 130) : RGB(150, 110, 66), 14, 50);
    W->bt[ty][tx] = 0;
    snd_play(120, 50, 260, 0.9f, 0.5f);
    update_roofs();
}

/* ---------------- light and mist ---------------- */
static float s_day_k;                         /* 1 noon .. 0 deep night */
#define T_DAY 150.0f
#define T_DUSK 175.0f
#define T_NIGHT 260.0f
static bool is_night(void) { return S.tod >= T_DUSK; }
static void add_light(float x, float y, float r, float pow)      /* screen coordinates */
{
    int x0 = (int)((x - r) / 4), x1 = (int)((x + r) / 4) + 1, y0 = (int)((y - r) / 4), y1 = (int)((y + r) / 4) + 1;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > 101) x1 = 101;
    if (y1 > 61) y1 = 61;
    float ir = 1 / (r * r);
    for (int j = y0; j <= y1; j++) for (int i = x0; i <= x1; i++) {
        float dx = i * 4 - x, dy = (j * 4 - y) * 1.2f, k = 1 - (dx * dx + dy * dy) * ir;
        if (k <= 0) continue;
        int v = W->lg[j][i] + (int)(k * k * pow * 16);
        W->lg[j][i] = (int16_t)(v > 512 ? 512 : v);
    }
}
/* The scene is composed in strips of internal RAM (the PSRAM is the bottleneck), then lit
 * and written to the frame buffer in one go. */
static uint16_t *s_band, *s_fb;
static int s_bh, s_by;                        /* strip height and first row, native */
static uint16_t s_fog;
static void light_half(int half)
{
    uint16_t fog = s_fog;
    static const uint8_t D4[4][4] = { { 0, 64, 16, 80 }, { 96, 32, 112, 48 }, { 24, 88, 8, 72 }, { 120, 56, 104, 40 } };
    const uint32_t M = 0x07E0F81Fu;
    const uint32_t C2 = (uint32_t)fog | ((uint32_t)fog << 16), Ca = C2 & M, Cb = (C2 & ~M) >> 5;
    uint32_t adda[33], addb[33];
    for (int k = 0; k <= 32; k++) { adda[k] = Ca * (uint32_t)(32 - k); addb[k] = Cb * (uint32_t)(32 - k); }
    int hh = s_bh / 2;
    for (int y = s_by + half * hh; y < s_by + half * hh + hh; y++) {
        const int16_t *a = W->lg[y >> 3], *b = W->lg[(y >> 3) + 1];
        int fy = y & 7;
        const uint32_t *p = (const uint32_t *)(const void *)(s_band + (y - s_by) * 800);
        uint32_t *q = (uint32_t *)(void *)(s_fb + y * 800);
        int v0 = a[0] * (8 - fy) + b[0] * fy;
        const uint8_t *dt = D4[y & 3];
        for (int c = 0; c < 100; c++) {
            int v1 = a[c + 1] * (8 - fy) + b[c + 1] * fy, d = (v1 - v0) >> 2, v = v0;
            for (int s = 0; s < 4; s++, v += d, p++, q++) {
                int k = (v + dt[s]) >> 7;
                if (k >= 32) { *q = *p; continue; }
                uint32_t c2 = *p;
                *q = ((((c2 & M) * (uint32_t)k + adda[k]) >> 5) & M) | ((((c2 & ~M) >> 5) * (uint32_t)k + addb[k]) & ~M);
            }
            v0 = v1;
        }
    }
}

/* ---------------- drawing: buildings ---------------- */
static uint16_t WOODC(int i) { return i & 1 ? RGB(132, 94, 56) : RGB(116, 82, 50); }
static bool wallat(int x, int y) { return x >= 0 && y >= 0 && x < GW && y < GH && WALLT(W->bt[y][x]); }
static void thatch(float x, float y, int tx, int ty)
{
    fr(x, y, 20, 20, RGB(112, 92, 48));
    for (int j = 0; j < 5; j++) {
        fr(x, y + j * 4 + 3, 20, 1, RGB(70, 56, 30));
        for (int i = 0; i < 7; i++) { uint32_t h = h2(tx * 7 + i, ty * 5 + j); fr(x + i * 3 + (h & 1), y + j * 4, 1, 3 + ((h >> 2) & 1), h & 8 ? RGB(150, 126, 68) : RGB(92, 76, 40)); }
    }
    if (h2(tx, ty) & 1) { ellipse_f(x + 6, y + 8, 4, 2, RGB(66, 96, 40)); ellipse_f(x + 14, y + 13, 3, 1.6f, RGB(80, 112, 46)); }
}
static void draw_build(int tx, int ty, float ox, float oy)
{
    int b = W->bt[ty][tx];
    float sh = W->bs[ty][tx] > 0 ? sinf(W->bs[ty][tx] * 60) * 1.2f : 0;
    float x = tx * TS - ox + sh, y = ty * TS - oy, cx = x + 10, cy = y + 10, t = s_clock;
    switch (b) {
    case B_WALL: case B_SWALL: {
        bool st = b == B_SWALL, front = !wallat(tx, ty + 1);
        if (front) {
            fr(x, y + 6, 20, 14, st ? RGB(70, 72, 70) : RGB(54, 38, 24));
            for (int j = 0; j < 3; j++) {
                float yy = y + 7 + j * 4.4f;
                if (!st) {
                    uint16_t c = WOODC(j + tx);
                    fr(x, yy, 20, 3.8f, c); fr(x, yy, 20, 1, shade565(c, 1.3f)); fr(x, yy + 3, 20, 0.8f, shade565(c, 0.6f));
                    uint32_t h = h2(tx, ty * 3 + j); fr(x + 2 + (h % 14), yy + 1.5f, 3, 0.5f, shade565(c, 0.55f));
                } else for (int i = 0; i < 3; i++) {
                    float w = 6.2f, xx = x + i * 6.8f - (j & 1) * 1.5f; uint16_t c = shade565(RGB(134, 136, 130), 0.85f + (h2(tx * 3 + i, ty * 3 + j) & 7) * 0.035f);
                    fr(xx < x ? x : xx, yy, w, 3.8f, c); fr(xx < x ? x : xx, yy, w, 0.8f, shade565(c, 1.25f));
                }
            }
            if (!st) { disc_f(x + 1.5f, y + 9, 1.6f, RGB(176, 136, 88)); disc_f(x + 18.5f, y + 9, 1.6f, RGB(176, 136, 88)); }
        }
        float top = front ? 14 : 20;
        fr(x, y - 8, 20, top, st ? RGB(150, 152, 146) : RGB(146, 106, 64)); fr(x, y - 8, 20, 1, st ? RGB(186, 188, 180) : RGB(184, 140, 90));
        for (float j = 3; j < top - 1; j += 4.5f) fr(x, y - 8 + j, 20, 0.7f, st ? RGB(104, 106, 100) : RGB(98, 70, 42));
        break;
    }
    case B_DOOR: {
        bool open = hypotf(S.px - (tx * TS + 10), S.py - (ty * TS + 10)) < 17;
        fr(x, y - 8, 20, 6, RGB(146, 106, 64)); fr(x, y - 8, 2.5f, 28, RGB(112, 78, 46)); fr(x + 17.5f, y - 8, 2.5f, 28, RGB(92, 64, 38)); fr(x + 2.5f, y - 2, 15, 22, RGB(24, 18, 14));
        if (open) fr(x + 2.5f, y - 2, 4, 22, RGB(120, 84, 48));
        else { for (int i = 0; i < 4; i++) fr(x + 2.5f + i * 3.75f, y - 2, 3.4f, 22, WOODC(i)); fr(x + 2.5f, y + 2, 15, 1.5f, RGB(70, 72, 74)); fr(x + 2.5f, y + 13, 15, 1.5f, RGB(70, 72, 74)); disc_f(x + 14.5f, y + 8, 1.1f, RGB(220, 190, 90)); }
        break;
    }
    case B_FIRE:
        for (int i = 0; i < 8; i++) { float a = i * 0.785f; ellipse_f(cx + cosf(a) * 7, cy + 2 + sinf(a) * 4.4f, 2.2f, 1.7f, i & 1 ? RGB(120, 120, 116) : RGB(90, 90, 88)); }
        thick_line(cx - 5, cy + 4, cx + 5, cy, 2, RGB(70, 46, 28)); thick_line(cx + 5, cy + 4, cx - 5, cy, 2, RGB(88, 58, 34));
        for (int i = 0; i < 3; i++) {
            static const uint16_t FC[3] = { RGB(226, 84, 24), RGB(255, 156, 40), RGB(255, 236, 140) };
            float h = (12 - i * 3.4f) * (0.85f + 0.2f * sinf(t * (11 + i * 3) + tx)), w = 4.6f - i * 1.3f, sw = sinf(t * 7 + i) * 1.4f;
            tri(cx - w, cy + 2, cx + w, cy + 2, cx + sw, cy + 2 - h, FC[i]); ellipse_f(cx, cy + 1.5f, w, 2.4f - i * 0.4f, FC[i]);
        }
        break;
    case B_TORCH:
        fr(cx - 1, cy - 6, 2, 14, RGB(104, 72, 42)); fr(cx - 1.8f, cy - 8, 3.6f, 3, RGB(60, 44, 30));
        ellipse_f(cx + sinf(t * 9 + tx) * 0.5f, cy - 11, 2.4f, 3.6f + sinf(t * 13 + ty) * 0.6f, RGB(250, 130, 36)); ellipse_f(cx, cy - 10, 1.2f, 2, RGB(255, 234, 140));
        break;
    case B_SPIKE:
        for (int j = 0; j < 3; j++) for (int i = 0; i < 4; i++) { float xx = x + 3 + i * 4.6f + (j & 1) * 1.5f, yy = y + 7 + j * 5.5f; tri(xx - 1.5f, yy, xx + 1.5f, yy, xx + 0.6f, yy - 6.5f, RGB(168, 130, 84)); tri(xx - 0.2f, yy, xx + 1.5f, yy, xx + 0.6f, yy - 6.5f, RGB(96, 70, 44)); }
        break;
    case B_BENCH:
        fr(x + 2, y + 8, 2.5f, 10, RGB(80, 56, 34)); fr(x + 15.5f, y + 8, 2.5f, 10, RGB(80, 56, 34)); fr(x + 1, y + 2, 18, 7, RGB(166, 124, 76)); fr(x + 1, y + 9, 18, 2, RGB(104, 74, 44));
        thick_line(x + 4, y + 7, x + 10, y + 3, 1, RGB(120, 84, 50)); fr(x + 9, y + 2, 3.4f, 2, RGB(170, 174, 180)); fr(x + 13, y + 4, 4, 3, RGB(200, 180, 130));
        break;
    case B_FORGE:
        fr(x + 1, y - 6, 18, 24, RGB(74, 74, 76)); for (int j = 0; j < 5; j++) for (int i = 0; i < 3; i++) fr(x + 1.5f + i * 6, y - 5.5f + j * 4.7f, 5.4f, 4, shade565(RGB(120, 118, 114), 0.8f + (h2(i + tx, j) & 7) * 0.05f));
        ellipse_f(cx, cy + 3, 5.5f, 5, RGB(28, 18, 16)); ellipse_f(cx, cy + 4.5f, 4.4f, 3, RGB(236, 96, 26)); ellipse_f(cx, cy + 5, 2.6f + sinf(t * 8) * 0.4f, 1.7f, RGB(255, 226, 120)); fr(cx - 2.5f, y - 12, 5, 7, RGB(90, 88, 88));
        break;
    case B_BED:
        fr(x + 3, y + 1, 14, 18, RGB(96, 66, 40)); fr(x + 4, y + 2, 12, 5, RGB(216, 206, 178)); fr(x + 4, y + 7, 12, 10.5f, RGB(74, 104, 60)); fr(x + 4, y + 7, 12, 1.5f, RGB(112, 142, 84)); fr(x + 4, y + 12, 12, 0.7f, RGB(54, 80, 46));
        break;
    default: break;
    }
    if (b && W->bh[ty][tx] < BD[b].hp * 0.99f) {
        float f = W->bh[ty][tx] / BD[b].hp;
        fr(x + 3, y - 11, 14, 1.5f, RGB(30, 20, 14)); fr(x + 3, y - 11, 14 * f, 1.5f, f > 0.4f ? RGB(210, 200, 90) : RGB(230, 80, 50));
    }
    if (W->rf[ty][tx] == 2 && !s_inside) thatch(x, y - 14, tx, ty);
}

/* ---------------- drawing: gear, player, creatures ---------------- */
static void draw_blade(float x, float y, float a, int lvl, float k)
{
    float c = cosf(a), s = sinf(a), L = (9 + lvl * 1.6f) * k;
    uint16_t m = METAL[lvl];
    if (!lvl) return;
    thick_line(x - c * 2 * k, y - s * 2 * k, x + c * 2 * k, y + s * 2 * k, 1.6f * k, RGB(74, 48, 30));
    thick_line(x + c * 2 * k - s * 2.6f * k, y + s * 2 * k + c * 2.6f * k, x + c * 2 * k + s * 2.6f * k, y + s * 2 * k - c * 2.6f * k, 1.4f * k, lvl >= 3 ? RGB(206, 170, 80) : RGB(98, 70, 44));
    thick_line(x + c * 3 * k, y + s * 3 * k, x + c * L, y + s * L, 2.6f * k, shade565(m, 0.6f));
    thick_line(x + c * 3 * k, y + s * 3 * k, x + c * (L + 1.2f * k), y + s * (L + 1.2f * k), 1.4f * k, m);
}
static void draw_shield(float x, float y, int lvl, float k, float sq)
{
    if (!lvl) return;
    uint16_t c = METAL[lvl];
    ellipse_f(x, y, 5 * k * sq, 6 * k, shade565(c, 0.5f)); ellipse_f(x, y, 4.2f * k * sq, 5.2f * k, c);
    if (lvl == 1) { fr(x - 3.6f * k * sq, y - 1.7f * k, 7.2f * k * sq, 0.6f * k, shade565(c, 0.6f)); fr(x - 3.6f * k * sq, y + 1.7f * k, 7.2f * k * sq, 0.6f * k, shade565(c, 0.6f)); }
    ellipse_f(x, y, 1.7f * k * sq, 1.8f * k, lvl == 3 ? RGB(206, 170, 80) : RGB(84, 80, 76));
}
static void draw_player(float x, float y)
{
    float ca = cosf(s_face), sa = sinf(s_face), wk = sinf(s_walk), bob = fabsf(wk) * 0.9f;
    bool up = sa < -0.45f, side = fabsf(ca) > 0.6f;
    float d = ca < 0 ? -1 : 1;
    static const uint16_t BODY[5] = { RGB(238, 216, 156), RGB(190, 122, 66), RGB(214, 158, 92), RGB(182, 186, 190), RGB(206, 214, 224) };
    uint16_t body = BODY[S.armor], skin = RGB(232, 176, 132), pants = RGB(98, 124, 168);
    if (s_hurt > 0.15f) body = RGB(255, 120, 90);
    ellipse_blend_f(x + 1, y + 0.5f, 7, 3, RGB(10, 16, 10));
    ellipse_f(x, y - 8, 5.6f, 7.6f, RGB(20, 18, 14)); fr(x - 4, y - 5, 8, 5.6f, RGB(20, 18, 14));                  /* dark edge, so he stands out from the leaves */
    float sw = s_face, hx = x + ca * 5 + (side ? 0 : 5), hy = y - 9 - bob + sa * 2;
    if (s_swing > 0) { float k = 1 - s_swing / 0.24f; sw = s_face - 1.7f + k * 3.2f; hx = x + cosf(sw) * 6; hy = y - 8 + sinf(sw) * 4; }
    else sw = side ? (d > 0 ? -0.9f : -2.24f) : (up ? -1.1f : 0.9f);
    if (up || (s_swing <= 0 && side && d < 0)) draw_blade(hx, hy, sw, S.sword, 1);
    if (up) draw_shield(x - 5, y - 9 - bob, S.shield, 0.9f, side ? 0.6f : 1);
    fr(x - 3.2f, y - 5 + (wk > 0 ? -wk : 0), 2.8f, 5, pants); fr(x + 0.4f, y - 5 + (wk < 0 ? wk : 0), 2.8f, 5, shade565(pants, 0.8f));
    fr(x - 3.4f, y - 1.5f + (wk > 0 ? -wk : 0), 3.2f, 1.8f, RGB(50, 36, 26)); fr(x + 0.3f, y - 1.5f + (wk < 0 ? wk : 0), 3.2f, 1.8f, RGB(40, 30, 22));
    float by = y - 13 - bob;
    if (!up) { round_rect((int)(x - d * (side ? 5 : 0)) - 3, (int)by, 6, 8, 2, RGB(92, 74, 44)); }
    ellipse_f(x, by + 4.6f, 4.8f, 5, shade565(body, 0.6f)); ellipse_f(x - 0.5f, by + 4.2f, 4.1f, 4.5f, body);
    fr(x - 4, by + 7.4f, 8, 1.2f, RGB(66, 46, 30));
    if (S.armor >= 2) { fr(x - 3.4f, by + 2.6f, 6.6f, 0.6f, shade565(body, 0.55f)); fr(x - 3.4f, by + 5, 6.6f, 0.6f, shade565(body, 0.55f)); disc_f(x - 4.4f, by + 2, 1.9f, shade565(body, 1.15f)); disc_f(x + 4.4f, by + 2, 1.9f, shade565(body, 0.8f)); }
    if (up) { round_rect((int)x - 3, (int)by + 1, 7, 7, 2, RGB(104, 84, 50)); fr(x - 2.5f, by + 3.6f, 6, 0.8f, RGB(66, 50, 30)); }
    disc_f(x + wk * (side ? 2 : 0) - (side ? 0 : 5), by + 6, 1.5f, skin);
    float hy2 = by - 2.2f, hx2 = x + (side ? d * 0.8f : 0);
    disc_f(hx2, hy2, 3.9f, RGB(44, 30, 22));                                             /* hair */
    if (!up) {
        ellipse_f(hx2 + (side ? d * 0.9f : 0), hy2 + 0.8f, side ? 2.9f : 3.2f, 2.9f, skin);
        if (side) fr(hx2 + d * 2 - 0.4f, hy2 + 0.4f, 1, 1.2f, RGB(24, 18, 16)); else { fr(hx2 - 1.9f, hy2 + 0.6f, 1, 1.2f, RGB(24, 18, 16)); fr(hx2 + 1, hy2 + 0.6f, 1, 1.2f, RGB(24, 18, 16)); }
    }
    fr(hx2 - 3.7f, hy2 - 1.7f, 7.4f, 1.5f, RGB(230, 50, 40)); if (side || up) thick_line(hx2 - d * 3.5f, hy2 - 1, hx2 - d * 6.5f, hy2 + 1 + wk, 1, RGB(150, 40, 32));
    if (S.armor == 4) { ellipse_f(hx2, hy2 - 1.8f, 4, 2.6f, RGB(190, 198, 208)); fr(hx2 - 4.2f, hy2 - 0.8f, 8.4f, 1, RGB(130, 138, 150)); }
    if (!up) { draw_shield(x + (side ? d * 3.6f : -5), y - 8 - bob, S.shield, 0.9f, side ? 0.7f : 1); if (!(s_swing <= 0 && side && d < 0)) draw_blade(hx, hy, sw, S.sword, 1); }
    disc_f(hx, hy, 1.5f, skin);
    if (s_swing > 0) {                                                                   /* slash trail */
        uint16_t c = S.sword == 4 ? RGB(150, 255, 224) : RGB(236, 240, 226);
        for (int i = 0; i < 7; i++) { float a = sw - i * 0.17f, q = sw - (i + 1) * 0.17f, r = 16 + S.sword; thick_line(x + cosf(a) * r, y - 8 + sinf(a) * r * 0.75f, x + cosf(q) * r, y - 8 + sinf(q) * r * 0.75f, 2.2f - i * 0.28f, c); }
    }
}
static void draw_mon(const mon_t *m, float x, float y)
{
    float a = m->anim, st = sinf(a), d = cosf(m->ang) < 0 ? -1 : 1, lunge = m->atk > 0 ? sinf(m->atk * 10) * 3 : 0;
    bool fl = m->flash > 0;
    x += cosf(m->ang) * lunge; y += sinf(m->ang) * lunge;
#define FC(c) (fl ? RGB(255, 236, 220) : (c))
    switch (m->kind) {
    case M_SHADE: {                                                  /* a cloak of smoke with claws */
        ellipse_blend_f(x, y, 7, 3, BLACK);
        for (int i = 0; i < 5; i++) { float k = i / 4.0f; tri(x - 6 + i * 2.6f, y - 6, x - 3 + i * 2.6f, y - 6, x - 6 + i * 3 + sinf(a + i) * 2, y + 1 - (i & 1) * 2, FC(lerp565(RGB(16, 14, 24), RGB(36, 30, 50), k))); }
        ellipse_f(x, y - 9, 6, 7, FC(RGB(22, 18, 34))); ellipse_f(x - 1, y - 11, 4, 5, FC(RGB(46, 40, 66))); ellipse_f(x + d, y - 13, 3.4f, 3.4f, FC(RGB(8, 6, 12)));
        for (int s = -1; s <= 1; s += 2) { float hx = x + s * 7, hy = y - 9 + st * s * 2; thick_line(x + s * 4, y - 11, hx, hy, 1.6f, FC(RGB(30, 26, 44))); for (int i = -1; i <= 1; i++) thick_line(hx, hy, hx + s + i, hy + 3, 0.6f, FC(RGB(180, 176, 190))); }
        break;
    }
    case M_GNARL: {                                                  /* a walking dead tree */
        uint16_t c = FC(RGB(92, 74, 50)), dk = FC(RGB(54, 42, 30));
        ellipse_blend_f(x, y, 8, 3.4f, BLACK);
        thick_line(x - 2, y - 9, x - 4 + st * 2, y, 2.6f, dk); thick_line(x + 2, y - 9, x + 4 - st * 2, y, 2.6f, c);
        thick_line(x, y - 7, x + d, y - 20, 6, c); thick_line(x - 1.5f, y - 7, x - 1 + d, y - 19, 1.4f, FC(RGB(128, 106, 74)));
        thick_line(x - 2, y - 16, x - 10, y - 12 + st * 3, 2, dk); thick_line(x - 10, y - 12 + st * 3, x - 13, y - 6 + st * 3, 1.4f, dk);
        thick_line(x + 2, y - 16, x + 10, y - 13 - st * 3, 2, c); thick_line(x + 10, y - 13 - st * 3, x + 13, y - 7 - st * 3, 1.4f, c);
        for (int s = -1; s <= 1; s += 2) { thick_line(x + d, y - 20, x + s * 5, y - 28, 1.5f, dk); thick_line(x + s * 3, y - 24, x + s * 8, y - 25, 1, dk); }
        for (int i = 0; i < 5; i++) ellipse_f(x - 5 + i * 2.6f, y - 20 - (i & 1) * 5, 1.8f, 1.1f, FC(RGB(80, 118, 46)));
        fr(x - 2 + d, y - 13.5f, 4, 1.5f, RGB(20, 14, 10));
        break;
    }
    case M_BRUTE: {                                                  /* moss-backed boulder ape */
        uint16_t c = FC(RGB(104, 104, 98)), dk = FC(RGB(66, 68, 64));
        ellipse_blend_f(x, y + 1, 13, 5, BLACK);
        ellipse_f(x - 5, y - 2 - fmaxf(0, st) * 2, 4, 4, dk); ellipse_f(x + 5, y - 2 - fmaxf(0, -st) * 2, 4, 4, dk);
        ellipse_f(x, y - 13, 12, 10, dk); ellipse_f(x - 1, y - 14, 10.5f, 8.6f, c); ellipse_f(x - 3, y - 17, 6, 4, FC(RGB(134, 134, 126)));
        for (int i = 0; i < 9; i++) ellipse_f(x - 9 + i * 2.2f, y - 20 - sinf(i * 0.4f) * 3, 2, 1.2f, FC(i & 1 ? RGB(74, 112, 44) : RGB(100, 138, 56)));
        for (int s = -1; s <= 1; s += 2) { float hy = y - 3 + st * s * 3 - lunge; thick_line(x + s * 10, y - 15, x + s * 13, hy, 5, s < 0 ? c : dk); ellipse_f(x + s * 13, hy, 4, 3.6f, s < 0 ? FC(RGB(124, 124, 116)) : c); }
        ellipse_f(x + d * 4, y - 13, 5, 4.4f, FC(RGB(84, 86, 80))); fr(x + d * 4 - 3, y - 11, 6, 1.4f, RGB(24, 22, 20)); fr(x + d * 4 - 2, y - 11, 1, 1.8f, RGB(230, 224, 200)); fr(x + d * 4 + 1, y - 11, 1, 1.8f, RGB(230, 224, 200));
        break;
    }
    case M_WISP: {                                                   /* drowned lantern-skull */
        float z = 14 + sinf(a * 0.7f) * 3;
        ellipse_blend_f(x, y, 4, 2, BLACK);
        for (int i = 0; i < 4; i++) ellipse_f(x + sinf(a + i) * 1.6f, y - z + 4 + i * 2.2f, 3 - i * 0.6f, 2, FC(lerp565(RGB(70, 170, 220), RGB(20, 50, 110), i / 3.0f)));
        disc_f(x, y - z, 4.6f, RGB(40, 110, 170)); disc_f(x, y - z, 3.7f, FC(RGB(206, 232, 236))); fr(x - 1.5f, y - z + 2.6f, 3, 2, FC(RGB(180, 210, 216)));
        break;
    }
    case M_KING: {                                                   /* the Hollow King: antlered skull over a mantle of roots */
        ellipse_blend_f(x, y + 1, 18, 7, BLACK);
        for (int i = 0; i < 9; i++) { float sx = x - 12 + i * 3; tri(sx - 2, y - 22, sx + 2, y - 22, sx + (i - 4) * 1.1f + sinf(a * 0.8f + i) * 2, y + 2, FC(i & 1 ? RGB(40, 46, 30) : RGB(58, 50, 34))); }
        ellipse_f(x, y - 24, 13, 9, FC(RGB(48, 54, 34))); for (int i = 0; i < 10; i++) ellipse_f(x - 11 + i * 2.4f, y - 27 + (i & 1) * 3, 2.4f, 1.4f, FC(i & 1 ? RGB(76, 112, 46) : RGB(56, 84, 36)));
        for (int s = -1; s <= 1; s += 2) {
            float hy = y - 13 + st * s * 3; thick_line(x + s * 11, y - 26, x + s * 18, hy, 3, FC(RGB(80, 66, 44))); for (int i = -1; i <= 1; i++) thick_line(x + s * 18, hy, x + s * 20 + i * 2, hy + 6, 1, FC(RGB(200, 196, 170)));
            thick_line(x + s * 3, y - 41, x + s * 11, y - 52, 2, FC(RGB(196, 186, 152))); thick_line(x + s * 11, y - 52, x + s * 9, y - 61, 1.5f, FC(RGB(196, 186, 152))); thick_line(x + s * 8, y - 48, x + s * 17, y - 50, 1.4f, FC(RGB(176, 166, 134))); thick_line(x + s * 11, y - 52, x + s * 17, y - 59, 1.2f, FC(RGB(176, 166, 134)));
        }
        ellipse_f(x, y - 36, 6.4f, 7, FC(RGB(214, 206, 176))); tri(x - 4.6f, y - 33, x + 4.6f, y - 33, x, y - 22, FC(RGB(200, 190, 158))); ellipse_f(x - 2.6f, y - 36, 2.1f, 2.5f, RGB(16, 14, 12)); ellipse_f(x + 2.6f, y - 36, 2.1f, 2.5f, RGB(16, 14, 12));
        fr(x - 1, y - 28, 0.8f, 3, RGB(40, 34, 28)); fr(x + 0.4f, y - 28, 0.8f, 3, RGB(40, 34, 28));
        break;
    }
    case M_DEER: case M_BOAR: {
        bool dr = m->kind == M_DEER;
        uint16_t c = FC(dr ? RGB(156, 104, 60) : RGB(84, 66, 54)), dk = shade565(c, 0.65f);
        float h = dr ? 9 : 6;
        ellipse_blend_f(x, y, 8, 3, BLACK);
        for (int i = 0; i < 4; i++) { float lx = x - 5 + i * 3.2f; thick_line(lx, y - h + 1, lx + sinf(a * 1.4f + i * 1.6f) * 2, y, 1.4f, i & 1 ? c : dk); }
        ellipse_f(x, y - h - 1, 7.5f, dr ? 3.6f : 4.6f, dk); ellipse_f(x - 0.5f, y - h - 1.6f, 7, dr ? 3 : 3.8f, c);
        if (dr) { thick_line(x + d * 6, y - h - 2, x + d * 9, y - h - 8, 2.6f, c); ellipse_f(x + d * 10.5f, y - h - 9, 3, 1.9f, c); for (int i = 0; i < 3; i++) pset_f(x - 3 + i * 2, y - h - 3, RGB(230, 210, 180)); thick_line(x + d * 9, y - h - 10, x + d * 7, y - h - 15, 0.8f, RGB(210, 196, 160)); thick_line(x + d * 9.5f, y - h - 10, x + d * 12, y - h - 15, 0.8f, RGB(210, 196, 160)); ellipse_f(x - d * 7.5f, y - h - 2, 1.4f, 1.6f, WHITE); fr(x + d * 10.5f, y - h - 9.8f, 1, 1, BLACK); }
        else { ellipse_f(x + d * 7, y - h, 3.8f, 3.2f, c); ellipse_f(x + d * 10, y - h + 1, 1.8f, 1.6f, FC(RGB(150, 110, 96))); thick_line(x + d * 8, y - h + 2, x + d * 10, y - h - 1.5f, 0.9f, RGB(240, 234, 210)); for (int i = 0; i < 6; i++) thick_line(x - 5 + i * 2, y - h - 4.6f, x - 6 + i * 2, y - h - 7, 0.8f, dk); fr(x + d * 7.5f, y - h - 1.4f, 1, 1, BLACK); }
        break;
    }
    default: break;
    }
    if (m->hp < MD[m->kind].hp && m->kind != M_KING) { float w = 14, top = m->kind == M_BRUTE ? 30 : 32; fr(x - w / 2, y - top, w, 1.5f, RGB(30, 10, 10)); fr(x - w / 2, y - top, w * m->hp / MD[m->kind].hp, 1.5f, RGB(226, 60, 50)); }
}
static void draw_eyes(const mon_t *m, float x, float y)            /* after the dark, so they shine through it */
{
    float d = cosf(m->ang) < 0 ? -1 : 1;
    switch (m->kind) {
    case M_SHADE: ellipse_f(x + d - 1.4f, y - 13.3f, 0.9f, 0.7f, RGB(255, 70, 50)); ellipse_f(x + d + 1.6f, y - 13.3f, 0.9f, 0.7f, RGB(255, 70, 50)); break;
    case M_GNARL: disc_f(x + d - 1.4f, y - 17, 0.9f, RGB(160, 255, 90)); disc_f(x + d + 1.6f, y - 17, 0.9f, RGB(160, 255, 90)); break;
    case M_BRUTE: disc_f(x + d * 4 - 1.8f, y - 14.5f, 1, RGB(255, 190, 60)); disc_f(x + d * 4 + 1.8f, y - 14.5f, 1, RGB(255, 190, 60)); break;
    case M_WISP: { float z = 14 + sinf(m->anim * 0.7f) * 3; disc_f(x - 1.4f, y - z, 1.1f, RGB(20, 40, 70)); disc_f(x + 1.5f, y - z, 1.1f, RGB(20, 40, 70)); pset_f(x - 1.4f, y - z, RGB(140, 240, 255)); pset_f(x + 1.5f, y - z, RGB(140, 240, 255)); break; }
    case M_KING: disc_f(x - 2.6f, y - 36, 1.3f, RGB(90, 255, 210)); disc_f(x + 2.6f, y - 36, 1.3f, RGB(90, 255, 210)); break;
    default: break;
    }
}

/* ---------------- icons ---------------- */
static void res_icon(int r, float x, float y)       /* 10x10, centre */
{
    switch (r) {
    case R_WOOD: thick_line(x - 4, y + 2, x + 3, y - 2, 3.4f, RGB(130, 90, 52)); disc_f(x + 3.3f, y - 2, 1.8f, RGB(206, 166, 110)); break;
    case R_STONE: ellipse_f(x, y, 4.5f, 3.6f, RGB(96, 98, 100)); ellipse_f(x - 1, y - 1, 3, 2, RGB(156, 158, 160)); break;
    case R_IRON: tri(x - 4.5f, y + 3, x + 4.5f, y + 3, x + 3, y - 2, RGB(190, 198, 208)); tri(x - 4.5f, y + 3, x - 3, y - 2, x + 3, y - 2, RGB(226, 232, 240)); break;
    case R_FIBER: for (int i = -1; i <= 1; i++) thick_line(x, y + 4, x + i * 3.4f, y - 4, 1.1f, i ? RGB(110, 166, 64) : RGB(150, 200, 84)); break;
    case R_HIDE: ellipse_f(x, y, 4, 3, RGB(150, 100, 60)); for (int i = 0; i < 4; i++) disc_f(x + (i & 1 ? 3.4f : -3.4f), y + (i & 2 ? 2.6f : -2.6f), 1.3f, RGB(150, 100, 60)); break;
    case R_BERRY: disc_f(x - 1.6f, y + 1, 2.3f, RGB(200, 36, 62)); disc_f(x + 2, y + 1.6f, 2.1f, RGB(168, 24, 50)); thick_line(x, y - 1, x + 1, y - 4, 0.8f, RGB(90, 140, 60)); break;
    case R_MEAT: ellipse_f(x - 1, y, 3.6f, 3, RGB(186, 80, 62)); thick_line(x + 2, y - 1, x + 4.5f, y - 3.5f, 1.4f, RGB(236, 226, 206)); break;
    default: tri(x - 2.6f, y, x + 2.6f, y, x, y - 5, RGB(150, 255, 230)); tri(x - 2.6f, y, x + 2.6f, y, x, y + 4, RGB(50, 190, 170)); break;
    }
}
static void gear_icon(int cat, int l, float x, float y, float k)
{
    switch (cat) {
    case C_SWORD: draw_blade(x - 5 * k, y + 5 * k, -PIF / 4, l, k); break;
    case C_SHIELD: draw_shield(x, y, l, 1.2f * k, 1); break;
    case C_ARMOR: { static const uint16_t A[5] = { 0, RGB(132, 88, 52), RGB(172, 126, 76), RGB(148, 150, 150), RGB(206, 214, 224) };
        fr(x - 4 * k, y - 5 * k, 8 * k, 11 * k, shade565(A[l], 0.7f)); fr(x - 4 * k, y - 5 * k, 6.5f * k, 10 * k, A[l]); disc_f(x - 5 * k, y - 3.4f * k, 2.4f * k, A[l]); disc_f(x + 5 * k, y - 3.4f * k, 2.4f * k, shade565(A[l], 0.8f)); ellipse_f(x, y - 5 * k, 2.2f * k, 1.6f * k, RGB(30, 26, 22)); fr(x - 4 * k, y + 1 * k, 8 * k, 0.8f * k, shade565(A[l], 0.5f)); break; }
    case C_AXE: thick_line(x - 4 * k, y + 5 * k, x + 3 * k, y - 4 * k, 1.8f * k, RGB(140, 98, 58)); tri(x, y - 5 * k, x + 6 * k, y - 3 * k, x + 4 * k, y + 2 * k, RGB(170, 174, 180)); break;
    case C_PICK: thick_line(x - 4 * k, y + 5 * k, x + 2 * k, y - 3 * k, 1.8f * k, RGB(140, 98, 58)); thick_line(x - 4 * k, y - 4 * k, x + 2 * k, y - 4 * k, 1.8f * k, RGB(180, 184, 190)); thick_line(x + 2 * k, y - 4 * k, x + 6 * k, y + 2 * k, 1.8f * k, RGB(150, 154, 160)); break;
    default: fr(x - 3.5f * k, y - 3 * k, 7 * k, 8 * k, RGB(120, 190, 120)); fr(x - 2.5f * k, y - 6 * k, 5 * k, 3 * k, RGB(200, 180, 130)); fr(x - 0.8f * k, y - 1 * k, 1.6f * k, 5 * k, WHITE); fr(x - 2.5f * k, y + 0.7f * k, 5 * k, 1.6f * k, WHITE); break;
    }
}

/* ---------------- the frame ---------------- */
typedef struct { float y; uint8_t k; int16_t a, b; } dr_t;
static int dcmp(const void *a, const void *b) { float d = ((const dr_t *)a)->y - ((const dr_t *)b)->y; return d < 0 ? -1 : d > 0; }
static int spr_of(const node_t *n)
{
    switch (n->kind) {
    case N_TREE: return SP_TREE0 + n->var; case N_ROCK: return SP_ROCK0 + n->var; case N_IRON: return SP_IRON; case N_FERN: return SP_FERN;
    case N_BERRY: return SP_BERRY; case N_SHROOM: return SP_SHROOM; case N_CRATE: return SP_CRATE; case N_PILLAR: return SP_PILLAR + n->var;
    case N_STATUE: return SP_STATUE; case N_JEEP: return SP_JEEP; case N_TENT: return SP_TENT; case N_ALTAR: return SP_ALTAR; default: return SP_BLOCK;
    }
}
static int s_gox, s_goy;
static void ground_half(int half)
{
    int hh = s_bh / 2;
    for (int y = s_by + half * hh; y < s_by + half * hh + hh; y++) memcpy(s_band + (y - s_by) * 800, s_gnd + (s_goy + y) * (WW * 2) + s_gox, 1600);
}
static uint32_t s_tm[6], s_tm0;               /* frame profile, logged with JPROF */
#define TM(i) do { uint32_t n_ = plat_us(); s_tm[i] += n_ - s_tm0; s_tm0 = n_; } while (0)
static void draw_world(void)
{
    s_tm0 = plat_us();
    static dr_t dl[420];
    int nd = 0;
    float qx = s_shake > 0 ? rr(-1, 1) * s_shake * 6 : 0, qy = s_shake > 0 ? rr(-1, 1) * s_shake * 6 : 0;
    float ox = floorf(cl(s_cx - 200 + qx, 0, WW - 400) * 2) / 2, oy = floorf(cl(s_cy - 126 + qy, 0, WH - 240) * 2) / 2;
    s_gox = (int)(ox * 2); s_goy = (int)(oy * 2);
    int tx0 = (int)ox / TS - 1, ty0 = (int)oy / TS - 1, tx1 = tx0 + 22, ty1 = ty0 + 17;
    if (tx0 < 0) tx0 = 0;
    if (ty0 < 0) ty0 = 0;
    if (tx1 >= GW) tx1 = GW - 1;
    if (ty1 >= GH) ty1 = GH - 1;
    float t = s_clock;
    /* collect and depth-sort */
#define ADD(Y, K, A, B) do { if (nd < 419) dl[nd++] = (dr_t){ (Y), (K), (int16_t)(A), (int16_t)(B) }; } while (0)
    for (int y = ty0; y <= (ty1 + 3 < GH ? ty1 + 3 : GH - 1); y++) for (int x = tx0; x <= tx1; x++) {
        int n = W->ni[y][x];
        if (n >= 0 && (!W->nd[n].away || (W->nd[n].kind == N_TREE && !W->bt[y][x] && !W->fl[y][x]))) ADD(W->nd[n].y, 0, n, 0);
        int b = W->bt[y][x];
        if (b) ADD(b == B_SPIKE || b == B_BED ? y * TS + 1 : y * TS + (b == B_FIRE || b == B_TORCH ? 13 : 19), 1, x, y);
        if (W->rf[y][x] == 1 && !s_inside) ADD(y * TS + 21, 3, x, y);
    }
    for (int i = 0; i < MAXM; i++) if (W->mn[i].on) ADD(W->mn[i].y, 2, i, 0);
    ADD(S.py, 4, 0, 0);
    qsort(dl, (size_t)nd, sizeof dl[0], dcmp);
    /* light: daylight filtered by drifting mist, then lamps */
    float amb = 3.5f + 27.5f * s_day_k, dawn = S.tod < 30 ? 1 - S.tod / 30 : 0, mist = 6 + dawn * 9 + (s_day_k < 0.9f ? 3 : 0);
    if (s_inside) mist *= 0.2f;
    for (int j = 0; j < 62; j++) for (int i = 0; i < 102; i++) {
        float mx = (ox + i * 4) * 0.18f + t * 1.1f, my = (oy + j * 4) * 0.26f + t * 0.25f;
        float v = amb - W->mist[(int)my & 63][(int)mx & 63] / 255.0f * mist;
        float ex = (i - 50) / 50.0f, ey = (j - 30) / 30.0f; v -= (ex * ex + ey * ey) * 3.0f;       /* the canopy closes in at the edges */
        W->lg[j][i] = (int16_t)(cl(v, 1.5f, 32) * 16);
    }
    float need = 1 - s_day_k;
    if (need > 0.05f) {
        add_light(S.px - ox, S.py - oy - 6, S.sword == 4 ? 74 : 46, 13 * need);
        for (int y = ty0 > 3 ? ty0 - 3 : 0; y <= (ty1 + 3 < GH ? ty1 + 3 : GH - 1); y++) for (int x = tx0 > 3 ? tx0 - 3 : 0; x <= (tx1 + 3 < GW ? tx1 + 3 : GW - 1); x++) {
            int b = W->bt[y][x]; float X = x * TS + 10 - ox, Y = y * TS + 6 - oy, f = 1 + 0.05f * sinf(t * 11 + x * 3 + y);
            if (b == B_FIRE) add_light(X, Y, 92 * f, 30 * need); else if (b == B_TORCH) add_light(X, Y, 62 * f, 24 * need); else if (b == B_FORGE) add_light(X, Y + 8, 40 * f, 16 * need);
            int n = W->ni[y][x];
            if (n >= 0 && !W->nd[n].away && W->nd[n].kind == N_SHROOM) add_light(W->nd[n].x - ox, W->nd[n].y - oy - 5, 26, 14 * need);
            if (n >= 0 && W->nd[n].kind == N_ALTAR) add_light(W->nd[n].x - ox, W->nd[n].y - oy - 8, 50, 16 * need);
        }
        for (int i = 0; i < MAXM; i++) if (W->mn[i].on && (W->mn[i].kind == M_WISP || W->mn[i].kind == M_KING)) add_light(W->mn[i].x - ox, W->mn[i].y - oy - 14, W->mn[i].kind == M_KING ? 60 : 34, 16 * need);
    }
    uint16_t fd = lerp565(RGB(104, 128, 104), RGB(170, 156, 118), dawn), fn = RGB(6, 12, 26), fdusk = RGB(110, 66, 50);
    uint16_t fog = s_day_k > 0.5f ? lerp565(fdusk, fd, (s_day_k - 0.5f) * 2) : lerp565(fn, fdusk, s_day_k * 2);
    if (s_day_k > 0.5f && S.tod < 40) fog = lerp565(fn, fd, (s_day_k - 0.5f) * 2);
    else if (S.tod < 40) fog = fn;
    TM(2);
    s_fog = fog;
    s_fb = g_scr;
    for (s_by = 0; s_by < 480; s_by += s_bh) {
        plat_dual(ground_half);
        TM(0);
        g_scr = s_band - s_by * 800; g_clip0 = s_by; g_clip1 = s_by + s_bh;
        float b0 = s_by * 0.5f, b1 = (s_by + s_bh) * 0.5f;
        int r0 = (int)(oy + b0 - 26) / TS, r1 = (int)(oy + b1 + 14) / TS;
        if (r0 < ty0) r0 = ty0;
        if (r1 > ty1) r1 = ty1;
    for (int y = r0; y <= r1; y++) for (int x = tx0; x <= tx1; x++) {
        if (W->gm[y][x] == 2 && !on_bridge(x * TS + 10, y * TS + 10)) {                /* the river moves */
            uint32_t h = h2(x, y);
            for (int i = 0; i < 2; i++) {
                float p = fmodf(t * 0.35f + ((h >> (i * 8)) & 255) / 255.0f, 1), wx = x * TS + ((h >> (i * 5)) & 15), wy = y * TS + p * 22, l = sinf(p * PIF) * 6;
                if (river_d(wx, wy) < -5 && river_d(wx + l, wy) < -5 && fabsf(wy - BRY) > 19) fr(wx - ox, wy - oy, l, 0.5f, RGB(120, 170, 160));
            }
        }
        if (W->fl[y][x]) { float X = x * TS - ox, Y = y * TS - oy; for (int j = 0; j < 4; j++) { fr(X, Y + j * 5, 20, 4.5f, WOODC(j + x)); fr(X, Y + j * 5 + 4.5f, 20, 0.5f, RGB(58, 40, 26)); fr(X + ((x * 7 + j * 9 + y * 5) % 19), Y + j * 5, 0.5f, 4.5f, RGB(58, 40, 26)); } }
    }
    for (int y = r0; y <= r1; y++) for (int x = tx0; x <= tx1; x++) if (W->bt[y][x] == B_FIRE && !W->rf[y][x]) ellipse_blend_f(x * TS + 10 - ox, y * TS + 12 - oy, 20, 12, RGB(150, 84, 34));
    for (int i = 0; i < nd; i++) {
        const dr_t *e = &dl[i];
        float iy = e->y - oy;                                  /* skip what cannot touch this strip */
        if (iy + (e->k == 1 || e->k == 3 ? 26 : 14) < b0 || iy - (e->k == 1 || e->k == 3 ? 48 : 70) > b1) continue;
        if (e->k == 0) {
            const node_t *n = &W->nd[e->a];
            float x = n->x - ox + (n->shake > 0 ? sinf(n->shake * 50) * 1.6f : 0), y = n->y - oy;
            if (n->away) { spr_draw(SP_STUMP, x, y, 0); continue; }
            bool hide = n->kind == N_TREE && n->y > S.py && n->y - S.py < 58 && fabsf(n->x - S.px) < 24;
            int id = n->kind == N_ROCK ? SP_ROCK0 + n->var : spr_of(n);
            spr_draw(id, x, y, hide ? 1 : 0);
        } else if (e->k == 1) draw_build(e->a, e->b, ox, oy);
        else if (e->k == 2) draw_mon(&W->mn[e->a], W->mn[e->a].x - ox, W->mn[e->a].y - oy);
        else if (e->k == 3) thatch(e->a * TS - ox, e->b * TS - oy - 14, e->a, e->b);
        else if (S.hp > 0) draw_player(S.px - ox, S.py - oy);
    }
    for (int i = 0; i < MAXP; i++) { const part_t *p = &W->pt[i]; if (p->t > 0) disc_f(p->x - ox, p->y - p->z - oy, 0.7f + p->r * 0.5f, p->c); }

        g_scr = s_fb; g_clip0 = 0; g_clip1 = 1 << 30;
        TM(1);
        plat_dual(light_half);
        TM(3);
    }
    /* things that glow */
    for (int i = 0; i < MAXM; i++) if (W->mn[i].on && W->mn[i].flash <= 0) draw_eyes(&W->mn[i], W->mn[i].x - ox, W->mn[i].y - oy);
    if (s_day_k < 0.6f) for (int i = 0; i < 26; i++) {                                    /* fireflies */
        float fx = fmodf(i * 97.3f + sinf(t * 0.4f + i) * 30 - ox + 8000, 420) - 10, fy = fmodf(i * 61.7f + cosf(t * 0.5f + i * 2) * 20 - oy + 8000, 260) - 10, b = sinf(t * 2 + i * 1.7f);
        if (b > 0.1f) { disc_blend_f(fx, fy, 1.6f, RGB(150, 210, 70)); disc_f(fx, fy, 0.6f, RGB(230, 255, 150)); }
    } else for (int i = 0; i < 12; i++) {                                                 /* falling leaves */
        float p = fmodf(t * 0.09f + i * 0.137f, 1), fx = fmodf(i * 71.3f + sinf(t + i) * 12 - ox + 8000, 420) - 10, fy = p * 260 - 10;
        ellipse_f(fx, fy, 1.6f * fabsf(cosf(t * 2 + i)) + 0.3f, 0.9f, i & 1 ? RGB(168, 140, 56) : RGB(110, 140, 56));
    }
    if (s_day_k < 0.35f) for (int i = 0; i < 5; i++) {                                    /* you are being watched */
        uint32_t h = h2(i, (int)(t / 6) + i); float b = fmodf(t / 6, 1);
        if (b < 0.15f || b > 0.85f || (h & 3) == 0) continue;
        float ex = (h >> 3 & 1) ? 20 + (h >> 5 & 31) : 380 - (h >> 5 & 31), ey = 60 + (h >> 11 & 127);
        if (fmodf(t * 1.3f + i, 2.6f) < 0.12f) continue;
        fr(ex, ey, 1.5f, 1, RGB(190, 170, 60)); fr(ex + 4, ey, 1.5f, 1, RGB(190, 170, 60));
    }
    for (int i = 0; i < MAXFT; i++) { const ftxt_t *f = &W->ft[i]; if (f->t > 0) text_center((int)(f->x - ox), (int)(f->y - oy - 22 - (1.2f - f->t) * 16), f->s, 1, f->c); }
}

/* ---------------- HUD ---------------- */
#define ACT_X 356
#define ACT_Y 196
#define EAT_X 306
#define EAT_Y 214
#define BLD_X 378
#define BLD_Y 142
#define BAG_X 330
#define BAG_Y 148
static float s_jx, s_jy, s_jdx, s_jdy;
static bool s_jon;
static int food_item(void) { return S.inv[R_MEAT] ? R_MEAT : S.inv[R_BERRY] ? R_BERRY : -1; }
static node_t *near_altar(void) { for (int i = 0; i < 2; i++) if (W->nd[i].kind == N_ALTAR && hypotf(S.px - W->nd[i].x, S.py - W->nd[i].y) < 34) return &W->nd[i]; return NULL; }
static void draw_health(int x, int y)
{
    rect_dark(x - 3, y - 3, 132, 15, 110);
    for (int i = 0; i < 10; i++) {                                                      /* ten bars */
        float f = cl(S.hp - i, 0, 1);
        int bx = x + i * 13 - 1;
        rect(bx, y, 11, 9, RGB(40, 16, 16));
        if (f > 0) { uint16_t c = S.hp <= 3 ? RGB(230, 70, 40) : RGB(196, 44, 48); fr(bx + 0.5f, y + 0.5f, 10 * f, 8, c); fr(bx + 0.5f, y + 0.5f, 10 * f, 2, shade565(c, 1.5f)); }
    }
}
static void draw_hud(void)
{
    char b[48];
    draw_health(8, 7);
    /* sun and moon dial */
    float day = S.tod < T_DUSK ? S.tod / T_DUSK : (S.tod - T_DUSK) / (T_NIGHT - T_DUSK);
    bool ni = is_night();
    rect_dark(146, 4, 84, 15, 110);
    snprintf(b, sizeof b, "%s %d", ni ? "NIGHT" : "DAY", S.day);
    text(150, 8, b, 1, ni ? RGB(170, 190, 255) : RGB(255, 226, 150));
    rect(196, 11, 30, 2, RGB(40, 44, 40)); disc_f(196 + 30 * day, 12, 3, ni ? RGB(210, 220, 255) : RGB(255, 206, 90)); if (ni) disc_f(197.4f + 30 * day, 11, 2.2f, RGB(30, 36, 50));
    /* gear */
    int gx = 14;
    if (S.sword) { gear_icon(C_SWORD, S.sword, gx, 32, 0.8f); gx += 18; }
    if (S.shield) { gear_icon(C_SHIELD, S.shield, gx, 32, 0.75f); gx += 18; }
    if (S.armor) { gear_icon(C_ARMOR, S.armor, gx, 32, 0.8f); gx += 18; }
    if (S.axe) { gear_icon(C_AXE, 1, gx, 32, 0.75f); gx += 17; }
    if (S.pick) { gear_icon(C_PICK, 1, gx, 32, 0.75f); gx += 17; }
    /* map */
    int mx = 334, my = 5;
    rect(mx - 1, my - 1, 62, 50, RGB(16, 22, 16));
    for (int y = 0; y < GH; y++) {
        uint32_t *p = (uint32_t *)(void *)(g_scr + (my + y) * 1600 + mx * 2), *q = p + 400;
        for (int x = 0; x < GW; x++) if (W->seen[y][x]) { uint32_t c = W->bt[y][x] ? RGB(240, 200, 130) : W->mini[y][x]; p[x] = q[x] = c | (c << 16); }
    }
    for (int i = 0; i < MAXM; i++) if (W->mn[i].on && W->mn[i].kind <= M_KING) rect(mx + (int)W->mn[i].x / TS, my + (int)W->mn[i].y / TS, 1, 1, RGB(255, 60, 50));
    rect(mx + (int)S.px / TS - 1, my + (int)S.py / TS - 1, 2, 2, WHITE);
    /* resources */
    int n = 0;
    for (int i = 0; i < R_N; i++) {
        if (!S.inv[i]) continue;
        int x = 334 + (n & 1) * 33, y = 60 + n / 2 * 12; n++;
        rect_dark(x, y - 1, 32, 11, 90);
        res_icon(i, x + 7, y + 4); snprintf(b, sizeof b, "%d", S.inv[i]); text(x + 14, y + 1, b, 1, RGB(236, 232, 210));
    }
    /* controls */
    if (s_jon) { ring((int)s_jx, (int)s_jy, 24, RGB(150, 170, 140)); disc_blend_f(s_jx + s_jdx * 20, s_jy + s_jdy * 20, 11, RGB(220, 235, 200)); }
    else { ring(52, 186, 24, RGB(90, 108, 84)); disc_blend_f(52, 186, 9, RGB(120, 140, 110)); }
    node_t *al = near_altar();
    disc_blend_f(ACT_X, ACT_Y, 27, s_swing > 0 ? RGB(200, 120, 60) : RGB(70, 60, 40)); ring(ACT_X, ACT_Y, 27, RGB(226, 206, 150));
    if (al && !S.king && !s_king_on) text_center(ACT_X, ACT_Y - 3, "RITE", 1, RGB(140, 255, 220));
    else if (S.sword) gear_icon(C_SWORD, S.sword, ACT_X, ACT_Y, 1.7f); else text_center(ACT_X, ACT_Y - 3, "HIT", 1, WHITE);
    disc_blend_f(EAT_X, EAT_Y, 16, RGB(60, 40, 40)); ring(EAT_X, EAT_Y, 16, RGB(200, 150, 130));
    int fo = food_item();
    if (fo >= 0) { res_icon(fo, EAT_X, EAT_Y - 3); snprintf(b, sizeof b, "EAT %d", S.inv[R_MEAT] + S.inv[R_BERRY]); text_center(EAT_X, EAT_Y + 5, b, 1, WHITE); } else text_center(EAT_X, EAT_Y - 3, "EAT", 1, RGB(130, 110, 104));
    disc_blend_f(BLD_X, BLD_Y, 16, RGB(50, 60, 40)); ring(BLD_X, BLD_Y, 16, RGB(170, 200, 130)); text_center(BLD_X, BLD_Y - 3, "BUILD", 1, WHITE);
    disc_blend_f(BAG_X, BAG_Y, 16, RGB(40, 54, 60)); ring(BAG_X, BAG_Y, 16, RGB(140, 190, 200)); text_center(BAG_X, BAG_Y - 3, "CRAFT", 1, WHITE);
    rect_dark(296, 4, 30, 15, 110); fr(307, 8, 2.5f, 7, WHITE); fr(312, 8, 2.5f, 7, WHITE);
    for (int i = 0; i < MAXM; i++) if (W->mn[i].on && W->mn[i].kind == M_KING) {
        text_center(200, 26, "THE HOLLOW KING", 1, RGB(150, 255, 220)); rect(110, 36, 180, 5, RGB(20, 30, 28)); rect(110, 36, (int)(180 * W->mn[i].hp / MD[M_KING].hp), 5, RGB(80, 220, 180));
    }
    if (s_banner_t > 0) { float k = s_banner_t > 2.9f ? (3.2f - s_banner_t) / 0.3f : 1; int w = text_width(s_banner, 1) + 24; rect_dark((int)(200 - w * k / 2), 50, (int)(w * k), 17, 150); if (k >= 1) text_center(200, 55, s_banner, 1, RGB(246, 230, 180)); }
    if (s_hurt > 0) { int a = (int)(s_hurt * 14); for (int i = 0; i < a; i++) rect_outline(i, i, 400 - 2 * i, 240 - 2 * i, RGB(170, 20, 20)); }
}

/* ---------------- rules ---------------- */
static mon_t *spawn(int kind, float x, float y)
{
    for (int i = 0; i < MAXM; i++) if (!W->mn[i].on) {
        W->mn[i] = (mon_t){ .on = true, .kind = (uint8_t)kind, .x = x, .y = y, .hp = MD[kind].hp, .dir = rr(-PIF, PIF), .anim = rr(0, 6) };
        if (kind < M_KING) W->mn[i].hp *= 1 + 0.04f * fminf(S.day, 25);
        return &W->mn[i];
    }
    return NULL;
}
static bool spawn_near(int kind, float r0, float r1)
{
    for (int k = 0; k < 24; k++) {
        float a = rr(0, 2 * PIF), r = rr(r0, r1), x = S.px + cosf(a) * r, y = S.py + sinf(a) * r;
        if (x < 24 || y < 24 || x > WW - 24 || y > WH - 24 || blocked(x, y, 7, false, NULL) || W->rf[(int)y / TS][(int)x / TS]) continue;
        return spawn(kind, x, y) != NULL;
    }
    return false;
}
static float s_dead_t;
static void hurt_player(float dmg, float fx, float fy)
{
    if (S.hp <= 0 || s_hurt > 0.2f) return;
    dmg *= (1 - SHIELD_K[S.shield]) * (1 - ARMOR_K[S.armor]);
    S.hp -= dmg;
    s_hurt = 0.45f; s_shake = 0.3f;
    char b[16]; snprintf(b, sizeof b, "-%.1f", (double)dmg); floatt(S.px, S.py, b, RGB(255, 90, 70));
    puff(S.px, S.py, 8, RGB(170, 20, 20), 6, 40);
    snd_play(S.shield ? 420 : 200, 90, 160, 0.5f, 0.6f);
    float d = hypotf(S.px - fx, S.py - fy) + 0.1f, nx = S.px + (S.px - fx) / d * 6, ny = S.py + (S.py - fy) / d * 6;
    if (!blocked(nx, ny, 4, false, NULL)) { S.px = nx; S.py = ny; }
    if (S.hp <= 0) { S.hp = 0; s_dead_t = 0; snd_play(300, 40, 900, 0.3f, 0.7f); }
}
static void kill_mon(mon_t *m)
{
    m->on = false;
    puff(m->x, m->y, 9, m->kind == M_GNARL ? RGB(110, 84, 54) : m->kind == M_BRUTE ? RGB(120, 120, 112) : m->kind == M_WISP ? RGB(120, 220, 250) : m->kind >= M_DEER ? RGB(150, 30, 30) : RGB(60, 50, 84), 14, 50);
    snd_play(260, 60, 220, 0.6f, 0.5f);
    if (m->kind <= M_KING) S.kills++;
    switch (m->kind) {
    case M_SHADE: if (rn() & 1) gain(R_GLOW, 1, m->x, m->y); break;
    case M_GNARL: gain(R_WOOD, 3, m->x, m->y); break;
    case M_BRUTE: gain(R_IRON, 2, m->x, m->y); gain(R_HIDE, 1, m->x, m->y - 10); break;
    case M_WISP: gain(R_GLOW, 1, m->x, m->y); break;
    case M_DEER: gain(R_MEAT, 2, m->x, m->y); gain(R_HIDE, 2, m->x, m->y - 10); break;
    case M_BOAR: gain(R_MEAT, 3, m->x, m->y); gain(R_HIDE, 3, m->x, m->y - 10); break;
    default: break;
    }
}
static void hit_mon(mon_t *m, float dmg, float fx, float fy)
{
    m->hp -= dmg; m->flash = 0.12f; m->mad = 8;
    float d = hypotf(m->x - fx, m->y - fy) + 0.1f, k = m->kind == M_KING ? 20 : m->kind == M_BRUTE ? 50 : 120;
    m->kx = (m->x - fx) / d * k; m->ky = (m->y - fy) / d * k;
    if (m->hp <= 0) kill_mon(m);
}
static const char *PAGE[5] = {
    "THE ROAD WAS HERE BEFORE THE MAPS.|WE FOLLOWED IT ANYWAY.",
    "THE JEEP DIED ON THE THIRD DAY.|THE VINES HAD IT BY THE FOURTH.",
    "THEY COME WHEN THE LIGHT GOES.|FIRE HURTS THEM. WALLS SLOW THEM.",
    "THE STATUE OVER THE RIVER HAS ANTLERS.|SO DOES THE THING I SAW LAST NIGHT.",
    "TEN GLOWSHARDS ON THE ALTAR WAKE HIM.|END HIM AND THE JUNGLE SLEEPS.",
};
static int s_modal = -1;
static void hit_node(node_t *n)
{
    if (!ND[n->kind].hp) { snd_play(700, 500, 40, 0.4f, 0.3f); n->shake = 0.12f; return; }
    if (n->kind == N_IRON && !S.pick) { floatt(n->x, n->y, "NEEDS A PICK", RGB(255, 170, 120)); snd_play(900, 600, 50, 0.3f, 0.4f); return; }
    n->shake = 0.22f;
    int per = ND[n->kind].per;
    if (n->kind == N_TREE && S.axe) per *= 2;
    if ((n->kind == N_ROCK) && S.pick) per *= 2;
    if (n->kind == N_TREE) { snd_play(180, 110, 70, 0.5f, 0.5f); puff(n->x, n->y, 10, RGB(150, 110, 66), 4, 40); puff(n->x, n->y, 40, RGB(80, 120, 46), 5, 26); }
    else if (n->kind == N_ROCK || n->kind == N_IRON) { snd_play(1200, 700, 60, 0.35f, 0.4f); puff(n->x, n->y, 8, n->kind == N_IRON ? RGB(210, 130, 80) : RGB(170, 170, 166), 6, 50); }
    else { snd_play(500, 800, 60, 0.3f, 0.35f); puff(n->x, n->y, 6, RGB(90, 140, 56), 6, 34); }
    if (ND[n->kind].res >= 0) gain(ND[n->kind].res, per, n->x, n->y);
    if (--n->hp > 0) return;
    if (n->kind == N_CRATE) {
        n->away = 255;
        gain(R_IRON, 4, n->x, n->y); gain(R_FIBER, 5, n->x, n->y - 10); gain(R_BERRY, 3, n->x, n->y - 20);
        for (int i = 0; i < 5; i++) if (!(S.pages & (1 << i))) { S.pages |= (uint8_t)(1 << i); s_modal = i; break; }
        snd_play(400, 1000, 300, 0, 0.5f);
        return;
    }
    n->away = (uint8_t)(n->kind == N_TREE ? 4 : n->kind == N_ROCK ? 3 : n->kind == N_IRON ? 3 : 2);
    if (n->kind == N_TREE) { snd_play(130, 40, 500, 0.8f, 0.6f); puff(n->x, n->y, 26, RGB(70, 110, 42), 22, 60); s_shake = 0.12f; }
}
static void do_swing(void)
{
    /* face the nearest threat, else the nearest thing worth hitting */
    float best = 40; int bm = -1; node_t *bn = NULL;
    for (int i = 0; i < MAXM; i++) if (W->mn[i].on) { float d = hypotf(W->mn[i].x - S.px, W->mn[i].y - S.py) - MD[W->mn[i].kind].r; if (d < best) { best = d; bm = i; } }
    if (bm >= 0) s_face = atan2f(W->mn[bm].y - S.py, W->mn[bm].x - S.px);
    else {
        best = 24;
        int tx = (int)S.px / TS, ty = (int)S.py / TS;
        for (int j = ty - 2; j <= ty + 2; j++) for (int i = tx - 2; i <= tx + 2; i++) {
            if (i < 0 || j < 0 || i >= GW || j >= GH || W->ni[j][i] < 0) continue;
            node_t *n = &W->nd[W->ni[j][i]];
            if (n->away) continue;
            float a = atan2f(n->y - S.py, n->x - S.px) - s_face;
            float d = hypotf(n->x - S.px, n->y - S.py) - ND[n->kind].r + (cosf(a) < 0 ? 6 : 0) + (ND[n->kind].hp ? 0 : 8);
            if (d < best) { best = d; bn = n; }
        }
        if (bn) s_face = atan2f(bn->y - S.py, bn->x - S.px);
    }
    s_swing = 0.24f; s_swingcd = 0.36f; s_swung = false;
    snd_play(700, 300, 90, 0.7f, 0.25f);
}
static void land_swing(void)
{
    bool any = false;
    for (int i = 0; i < MAXM; i++) {
        mon_t *m = &W->mn[i];
        if (!m->on) continue;
        float dx = m->x - S.px, dy = m->y - S.py, d = hypotf(dx, dy);
        if (d > 25 + MD[m->kind].r || (d > 9 && cosf(atan2f(dy, dx) - s_face) < 0.1f)) continue;
        float dmg = SWORD_DMG[S.sword];
        char b[16]; snprintf(b, sizeof b, "%d", (int)dmg); floatt(m->x, m->y - 6, b, WHITE);
        hit_mon(m, dmg, S.px, S.py); any = true;
    }
    if (any) { snd_play(320, 120, 90, 0.6f, 0.5f); return; }
    node_t *bn = NULL; float best = 24;
    int tx = (int)S.px / TS, ty = (int)S.py / TS;
    for (int j = ty - 2; j <= ty + 2; j++) for (int i = tx - 2; i <= tx + 2; i++) {
        if (i < 0 || j < 0 || i >= GW || j >= GH || W->ni[j][i] < 0) continue;
        node_t *n = &W->nd[W->ni[j][i]];
        if (n->away || cosf(atan2f(n->y - S.py, n->x - S.px) - s_face) < 0.5f) continue;
        float d = hypotf(n->x - S.px, n->y - S.py) - ND[n->kind].r + (ND[n->kind].hp ? 0 : 8);
        if (d < best) { best = d; bn = n; }
    }
    if (bn) hit_node(bn);
}
static void step_mon(mon_t *m, float dt)
{
    int k = m->kind;
    m->anim += dt * (k >= M_DEER ? 9 : 6);
    if (m->flash > 0) m->flash -= dt;
    if (m->cd > 0) m->cd -= dt;
    if (m->atk > 0) m->atk -= dt;
    if (m->mad > 0) m->mad -= dt;
    if (m->dirt > 0) m->dirt -= dt;
    float dx = S.px - m->x, dy = S.py - m->y, d = hypotf(dx, dy) + 0.01f, sp = MD[k].spd, a = atan2f(dy, dx);
    if (fabsf(m->kx) + fabsf(m->ky) > 4) {
        float nx = m->x + m->kx * dt, ny = m->y + m->ky * dt;
        if (!blocked(nx, ny, MD[k].r, true, NULL)) { m->x = nx; m->y = ny; }
        m->kx *= 1 - 7 * dt; m->ky *= 1 - 7 * dt;
    }
    bool wild = k >= M_DEER;
    if (wild) {
        if (k == M_DEER && (d < 62 || m->mad > 0)) a += PIF;
        else if (k == M_BOAR && m->mad > 0) { }
        else { if (m->dirt <= 0) { m->dirt = rr(1, 4); m->dir = rr(-PIF, PIF); } a = m->dir; sp *= fmodf(m->anim, 40) < 20 ? 0.3f : 0; if (sp <= 0) m->anim += dt; }
        if (d > 420) { m->on = false; return; }
    }
    /* firelight burns the night's children */
    int tx = (int)m->x / TS, ty = (int)m->y / TS;
    if (!wild) {
        for (int j = ty - 2; j <= ty + 2; j++) for (int i = tx - 2; i <= tx + 2; i++) {
            if (i < 0 || j < 0 || i >= GW || j >= GH || W->bt[j][i] != B_FIRE) continue;
            if (k != M_KING) m->hp -= 0.9f * dt;
            if (k == M_SHADE) sp *= 0.6f;
            if (rn() % 24 == 0) puff(m->x, m->y, 8, RGB(255, 150, 50), 1, 20);
        }
        if (k != M_WISP && W->bt[ty][tx] == B_SPIKE) { m->hp -= 5 * dt; sp *= 0.5f; W->bh[ty][tx] -= 2 * dt; if (W->bh[ty][tx] <= 0) break_build(tx, ty); }
        if (m->hp <= 0) { kill_mon(m); return; }
        if (k != M_WISP && river_d(m->x, m->y) < -3 && !on_bridge(m->x, m->y)) sp *= 0.5f;
    }
    float reach = MD[k].r + 9;
    bool fight = !wild || (k == M_BOAR && m->mad > 0);
    if (fight && d < reach && S.hp > 0) {
        m->ang = a;
        /* no hitting through a wall */
        int bx = (int)(m->x + dx * 0.5f) / TS, by = (int)(m->y + dy * 0.5f) / TS;
        bool wall = k != M_WISP && W->bt[by][bx] && BD[W->bt[by][bx]].sm;
        if (!wall) { if (m->cd <= 0) { m->cd = MD[k].cd; m->atk = 0.3f; hurt_player(MD[k].dmg, m->x, m->y); } return; }
    }
    if (m->dirt > 0 && !wild) a = m->dir;
    if (sp <= 0) return;
    m->ang = a;
    float nx = m->x + cosf(a) * sp * dt, ny = m->y + sinf(a) * sp * dt;
    if (k == M_WISP) { m->x = cl(nx, 10, WW - 10); m->y = cl(ny, 10, WH - 10); return; }              /* drifts over everything */
    int bt = -1, h = blocked(nx, ny, MD[k].r * 0.8f, true, &bt);
    if (h == H_NONE) { m->x = nx; m->y = ny; return; }
    if (h == H_BUILD && !wild) {
        int x = bt % GW, y = bt / GW;
        if (m->cd <= 0) {
            m->cd = MD[k].cd; m->atk = 0.3f;
            W->bh[y][x] -= MD[k].dmg * 4; W->bs[y][x] = 0.2f;
            snd_play(150, 80, 120, 0.7f, 0.4f); puff(x * TS + 10, y * TS + 12, 8, RGB(150, 110, 70), 4, 34);
            if (W->bh[y][x] <= 0) break_build(x, y);
        }
        return;
    }
    if (!blocked(nx, m->y, MD[k].r * 0.8f, true, NULL)) m->x = nx;
    else if (!blocked(m->x, ny, MD[k].r * 0.8f, true, NULL)) m->y = ny;
    if (m->dirt <= 0 || wild) { m->dirt = rr(0.4f, 0.9f); m->dir = a + (rn() & 1 ? 1.5f : -1.5f); }
}
static void new_dawn(void)
{
    S.tod = 0; S.day++;
    if (S.day - 1 > S.best) S.best = (uint16_t)(S.day - 1);
    for (int i = 0; i < W->nn; i++) {
        node_t *n = &W->nd[i];
        if (!n->away || n->away == 255) continue;
        int tx = (int)n->x / TS, ty = (int)n->y / TS;
        if (n->away > 1) n->away--;
        else if (!W->bt[ty][tx] && !W->fl[ty][tx] && !W->rf[ty][tx] && hypotf(n->x - S.px, n->y - S.py) > 24) { n->away = 0; n->hp = (uint8_t)ND[n->kind].hp; }
    }
}
static void step(float dt)
{
    s_clock += dt;
    if (s_banner_t > 0) s_banner_t -= dt;
    if (s_hurt > 0) s_hurt -= dt;
    if (s_shake > 0) s_shake -= dt;
    if (s_swingcd > 0) s_swingcd -= dt;
    if (s_eat_t > 0) s_eat_t -= dt;
    if (s_swing > 0) { s_swing -= dt; if (!s_swung && s_swing < 0.13f) { s_swung = true; land_swing(); } }
    for (int i = 0; i < MAXP; i++) { part_t *p = &W->pt[i]; if (p->t <= 0) continue; p->t -= dt; p->x += p->vx * dt; p->y += p->vy * dt; p->z += p->vz * dt; p->vz -= 130 * dt; if (p->z < 0) { p->z = 0; p->vx = p->vy = 0; } }
    for (int i = 0; i < MAXFT; i++) if (W->ft[i].t > 0) W->ft[i].t -= dt;
    if (S.hp <= 0) { s_dead_t += dt; return; }

    /* the clock */
    bool was = is_night();
    S.tod += dt;
    if (S.tod >= T_NIGHT) {
        if (s_king_on) S.tod = T_NIGHT - 1;                       /* no dawn while the King walks */
        else {
            for (int i = 0; i < MAXM; i++) if (W->mn[i].on && W->mn[i].kind < M_KING) { W->mn[i].on = false; puff(W->mn[i].x, W->mn[i].y, 8, RGB(255, 200, 120), 8, 40); }
            char b[48]; snprintf(b, sizeof b, "DAWN. YOU SURVIVED %d NIGHT%s", S.day, S.day > 1 ? "S" : "");
            new_dawn(); banner(b); game_save();
            snd_play(400, 800, 500, 0, 0.4f); snd_play(600, 1200, 700, 0, 0.3f);
        }
    }
    s_day_k = S.tod < 14 ? 0.25f + 0.75f * S.tod / 14 : S.tod < T_DAY ? 1 : S.tod < T_DUSK ? 1 - (S.tod - T_DAY) / (T_DUSK - T_DAY) * 0.92f : S.tod > T_NIGHT - 8 ? 0.08f + (S.tod - T_NIGHT + 8) / 8 * 0.17f : 0.08f;
    if (!was && is_night()) {
        s_left = 3 + S.day * 2; s_spawn_t = 2;
        if (s_left > 30) s_left = 30;
        char b[48]; snprintf(b, sizeof b, "NIGHT %d. SOMETHING IS MOVING", S.day); banner(b);
        snd_play(110, 70, 1400, 0.1f, 0.6f); snd_play(165, 104, 1400, 0.1f, 0.4f);
        game_save();
    }
    if (is_night() && s_left > 0 && S.tod < T_NIGHT - 12) {
        s_spawn_t -= dt;
        int alive = 0;
        for (int i = 0; i < MAXM; i++) alive += W->mn[i].on && W->mn[i].kind < M_KING;
        if (s_spawn_t <= 0 && alive < 10) {
            s_spawn_t = fmaxf(1.4f, 9.0f - S.day * 0.6f);
            int r = (int)(rn() % 100), k = M_SHADE;
            if (S.day >= 2 && r < 32) k = M_GNARL;
            if (S.day >= 3 && r >= 32 && r < 48) k = M_WISP;
            if (S.day >= 4 && r >= 48 && r < 48 + (S.day > 8 ? 24 : 12)) k = M_BRUTE;
            if (spawn_near(k, 175, 250)) s_left--;
        }
    }
    if (!is_night() && rn() % 260 == 0) {                         /* wildlife */
        int n = 0;
        for (int i = 0; i < MAXM; i++) n += W->mn[i].on && W->mn[i].kind >= M_DEER;
        if (n < 4) spawn_near(rn() % 3 ? M_DEER : M_BOAR, 210, 300);
    }
    s_amb_t -= dt;
    if (s_amb_t <= 0) {                                           /* jungle voices */
        s_amb_t = rr(1.2f, 4.5f);
        if (is_night()) { if (rn() % 5 == 0) snd_play(rr(120, 170), 70, 900, 0.25f, 0.18f); else { snd_play(3800, 3900, 40, 0, 0.05f); snd_play(4100, 4000, 90, 0, 0.05f); } }
        else { float f = rr(1400, 2600); snd_play(f, f * rr(1.1f, 1.6f), 90, 0, 0.09f); if (rn() & 1) snd_play(f * 1.3f, f, 160, 0, 0.07f); }
    }
    /* walking */
    float sp = 64;
    if (s_swing > 0) sp *= 0.55f;
    if (s_jon && (fabsf(s_jdx) + fabsf(s_jdy) > 0.12f)) {
        float nx = S.px + s_jdx * sp * dt, ny = S.py + s_jdy * sp * dt;
        if (s_swing <= 0) s_face = atan2f(s_jdy, s_jdx);
        if (!blocked(nx, ny, 5, false, NULL)) { S.px = nx; S.py = ny; }
        else if (!blocked(nx, S.py, 5, false, NULL)) S.px = nx;
        else if (!blocked(S.px, ny, 5, false, NULL)) S.py = ny;
        else if (blocked(S.px, S.py, 5, false, NULL) && nx > 14 && ny > 14 && nx < WW - 14 && ny < WH - 10) { S.px = nx; S.py = ny; }     /* never stay stuck */
        s_walk += dt * 11;
    } else s_walk = 0;
    s_cx += (S.px - s_cx) * fminf(1, dt * 7); s_cy += (S.py - s_cy) * fminf(1, dt * 7);
    int tx = (int)S.px / TS, ty = (int)S.py / TS;
    s_inside = W->rf[ty][tx] == 1 || (W->bt[ty][tx] == B_DOOR && W->rf[ty][tx] == 2);
    for (int j = ty - 6; j <= ty + 6; j++) for (int i = tx - 9; i <= tx + 9; i++) if (i >= 0 && j >= 0 && i < GW && j < GH) W->seen[j][i] = 1;
    /* rest */
    float heal = 0;
    for (int j = ty - 2; j <= ty + 2; j++) for (int i = tx - 2; i <= tx + 2; i++) if (i >= 0 && j >= 0 && i < GW && j < GH) { if (W->bt[j][i] == B_FIRE) heal = fmaxf(heal, 0.05f); if (W->bt[j][i] == B_BED && s_inside) heal = fmaxf(heal, 0.14f); }
    S.hp = fminf(10, S.hp + heal * dt);
    for (int i = 0; i < MAXM; i++) if (W->mn[i].on) step_mon(&W->mn[i], dt);
    for (int j = 0; j < GH; j++) for (int i = 0; i < GW; i++) if (W->bs[j][i] > 0) W->bs[j][i] -= dt;
    for (int i = 0; i < W->nn; i++) if (W->nd[i].shake > 0) W->nd[i].shake -= dt;
}

/* ---------------- building ---------------- */
static bool tile_free(int tx, int ty, bool floor)
{
    if (tx < 1 || ty < 1 || tx >= GW - 1 || ty >= GH - 1 || W->bt[ty][tx]) return false;
    float x = tx * TS + 10, y = ty * TS + 10;
    if (river_d(x, y) < 6) return false;
    int n = W->ni[ty][tx];
    if (n >= 0 && (!W->nd[n].away || !ND[W->nd[n].kind].hp)) return false;
    return floor ? !W->fl[ty][tx] : true;
}
static bool under_player(int tx, int ty) { return fabsf(S.px - tx * TS - 10) < 15 && fabsf(S.py - ty * TS - 10) < 13; }
static void put(int tx, int ty, int b)
{
    if (b == B_FLOOR) W->fl[ty][tx] = 1;
    else { W->bt[ty][tx] = (uint8_t)b; W->bh[ty][tx] = BD[b].hp; W->bs[ty][tx] = 0.15f; }
    if (b == B_BED) { S.bedx = (int16_t)tx; S.bedy = (int16_t)ty; }
}
static bool hut_ok(int tx, int ty)          /* tx, ty = middle of the back row's interior */
{
    for (int j = 0; j < 4; j++) for (int i = 0; i < 5; i++) if (!tile_free(tx - 2 + i, ty - 1 + j, false)) return false;
    return true;
}
static int s_bsel = B_WALL, s_hx = -1, s_hy, s_blast = -1;
static const char *s_bmsg = "";
static void build_tap(int tx, int ty, bool drag_)
{
    if (tx < 0 || ty < 0 || tx >= GW || ty >= GH) return;
    int b = W->bt[ty][tx];
    if (s_bsel == B_REMOVE) {
        if (drag_ || (!b && !W->fl[ty][tx])) return;
        const uint8_t *c = BD[b ? b : B_FLOOR].c;
        for (int i = 0; i < R_N; i++) S.inv[i] = (uint16_t)(S.inv[i] + c[i] / 2);
        if (b) W->bt[ty][tx] = 0; else W->fl[ty][tx] = 0;
        update_roofs(); snd_play(300, 150, 100, 0.6f, 0.4f); s_bmsg = "TAKEN DOWN";
        return;
    }
    if (count_blds() > MAXSAVEB - 22) { s_bmsg = "TOO MANY BUILDINGS"; return; }
    if (s_bsel == B_HUT) {
        if (drag_) return;
        if (s_hx != tx || s_hy != ty) { s_hx = tx; s_hy = ty; s_bmsg = hut_ok(tx, ty) ? "TAP THE SAME SPOT TO BUILD" : "NEEDS CLEAR GROUND"; return; }
        if (!hut_ok(tx, ty)) { s_bmsg = "NEEDS CLEAR GROUND"; return; }
        if (!afford(BD[B_HUT].c)) { s_bmsg = "NOT ENOUGH WOOD"; snd_play(200, 150, 120, 0, 0.4f); return; }
        pay(BD[B_HUT].c);
        for (int j = 0; j < 4; j++) for (int i = 0; i < 5; i++) {
            bool rim = !i || i == 4 || !j || j == 3;
            put(tx - 2 + i, ty - 1 + j, B_FLOOR);
            if (rim) put(tx - 2 + i, ty - 1 + j, j == 3 && i == 2 ? B_DOOR : B_WALL);
        }
        if (fabsf(S.px - tx * TS - 10) < 58 && fabsf(S.py - ty * TS - 20) < 48) { S.px = tx * TS + 10; S.py = ty * TS + 14; }      /* built around yourself: step inside */
        update_roofs(); s_hx = -1; s_bmsg = "HOME"; snd_play(200, 400, 260, 0.4f, 0.6f);
        return;
    }
    if (b && b == s_bsel && W->bh[ty][tx] < BD[b].hp * 0.99f) {
        int r = b == B_SWALL || b == B_FORGE ? R_STONE : R_WOOD;
        if (!S.inv[r]) { s_bmsg = "NOTHING TO REPAIR WITH"; return; }
        S.inv[r]--; W->bh[ty][tx] = BD[b].hp; W->bs[ty][tx] = 0.15f; s_bmsg = "REPAIRED"; snd_play(500, 700, 80, 0.4f, 0.4f);
        return;
    }
    bool up = b == B_WALL && s_bsel == B_SWALL;                    /* stone goes straight over logs */
    if (!up && !tile_free(tx, ty, s_bsel == B_FLOOR)) { if (!drag_) { s_bmsg = "BLOCKED"; snd_play(200, 150, 90, 0, 0.3f); } return; }
    if (BD[s_bsel].sp && under_player(tx, ty)) { if (!drag_) s_bmsg = "YOU ARE STANDING THERE"; return; }
    if (!afford(BD[s_bsel].c)) { s_bmsg = "NOT ENOUGH MATERIALS"; if (!drag_) snd_play(200, 150, 120, 0, 0.4f); return; }
    pay(BD[s_bsel].c); put(tx, ty, s_bsel); update_roofs(); s_bmsg = BD[s_bsel].info;
    snd_play(220, 140, 90, 0.6f, 0.5f);
}

/* ---------------- screens ---------------- */
static bool s_swallow;                      /* ignore the finger that opened a screen */
static bool utap(int x, int y, int w, int h) { return !s_swallow && tap_in(x, y, w, h); }
static void panel(int x, int y, int w, int h)
{
    round_rect(x, y, w, h, 6, RGB(84, 64, 40)); round_rect(x + 2, y + 2, w - 4, h - 4, 5, RGB(28, 28, 20)); rect(x + 8, y + 2, w - 16, 1, RGB(122, 96, 58));
}
static void btn(int x, int y, int w, int h, const char *s, uint16_t c)
{
    round_rect(x, y + 2, w, h, 5, RGB(10, 12, 8)); round_rect(x, y, w, h, 5, shade565(c, 0.6f)); round_rect(x + 1, y + 1, w - 2, h - 3, 4, c); text_center(x + w / 2, y + h / 2 - 4, s, 1, WHITE);
}
static void cost_row(const uint8_t *c, int x, int y)
{
    char b[24];
    for (int i = 0; i < R_N; i++) {
        if (!c[i]) continue;
        res_icon(i, x + 5, y + 4); snprintf(b, sizeof b, "%d/%d", S.inv[i], c[i]); text(x + 13, y + 1, b, 1, S.inv[i] >= c[i] ? RGB(180, 230, 140) : RGB(255, 120, 90));
        x += 18 + text_width(b, 1);
    }
}
static bool near_b(int b) { int tx = (int)S.px / TS, ty = (int)S.py / TS; for (int j = ty - 3; j <= ty + 3; j++) for (int i = tx - 3; i <= tx + 3; i++) if (i >= 0 && j >= 0 && i < GW && j < GH && W->bt[j][i] == b) return true; return false; }
static uint8_t *gear_of(int cat) { return cat == C_SWORD ? &S.sword : cat == C_SHIELD ? &S.shield : cat == C_ARMOR ? &S.armor : cat == C_AXE ? &S.axe : &S.pick; }
static int s_rsel;
static bool craft_screen(void)              /* true = close */
{
    char b[48];
    rect_dark(0, 0, 400, 240, 120);
    panel(14, 8, 372, 224);
    text(26, 17, "CRAFT", 2, RGB(240, 220, 160));
    int rx = 98;
    for (int i = 0; i < R_N; i++) { res_icon(i, rx + 4, 23); snprintf(b, sizeof b, "%d", S.inv[i]); text(rx + 11, 20, b, 1, RGB(230, 226, 200)); rx += 32; }
    for (int i = 0; i < NRC; i++) {
        int x = 24 + (i % 5) * 71, y = 40 + (i / 5) * 42;
        const recipe_t *r = &RC[i];
        bool own = r->cat != C_SALVE && *gear_of(r->cat) >= r->lvl, st = !r->station || near_b(r->station == 1 ? B_BENCH : B_FORGE);
        uint16_t bg = own ? RGB(38, 62, 36) : afford(r->c) && st ? RGB(82, 70, 40) : RGB(42, 40, 32);
        if (i == s_rsel) round_rect(x - 1, y - 1, 69, 40, 5, RGB(246, 214, 130));
        round_rect(x, y, 67, 38, 5, bg);
        gear_icon(r->cat, r->lvl, x + 33, y + 14, 1.25f);
        char nm[16]; snprintf(nm, sizeof nm, "%.15s", r->name); char *sp = strchr(nm, ' '); if (sp) *sp = 0;     /* the picture says what it is */
        text_center(x + 33, y + 28, nm, 1, own ? RGB(150, 220, 130) : RGB(226, 220, 196));
        if (utap(x, y, 67, 38)) { s_rsel = i; snd_play(500, 600, 40, 0, 0.3f); }
    }
    const recipe_t *r = &RC[s_rsel];
    bool own = r->cat != C_SALVE && *gear_of(r->cat) >= r->lvl, st = !r->station || near_b(r->station == 1 ? B_BENCH : B_FORGE), ok = !own && st && afford(r->c);
    text(26, 172, r->name, 1, RGB(255, 236, 180)); text(26 + text_width(r->name, 1) + 10, 172, r->info, 1, RGB(160, 220, 200));
    cost_row(r->c, 26, 186);
    if (r->station) text(26, 202, r->station == 1 ? "MAKE IT BY A WORKBENCH" : "MAKE IT BY A FORGE", 1, st ? RGB(150, 210, 130) : RGB(255, 140, 100));
    snprintf(b, sizeof b, "BLOCKED: SHIELD %d%%, ARMOR %d%%", (int)(SHIELD_K[S.shield] * 100 + 0.5f), (int)(ARMOR_K[S.armor] * 100 + 0.5f));
    text(26, 216, b, 1, RGB(140, 140, 120));
    btn(236, 196, 74, 28, own ? "OWNED" : "MAKE", ok ? RGB(90, 140, 60) : RGB(66, 64, 56));
    btn(318, 196, 58, 28, "CLOSE", RGB(130, 70, 50));
    if (ok && utap(236, 192, 74, 36)) {
        pay(r->c);
        if (r->cat == C_SALVE) S.hp = fminf(10, S.hp + 4); else *gear_of(r->cat) = r->lvl;
        snd_play(500, 1000, 160, 0.1f, 0.5f); snd_play(750, 1500, 240, 0, 0.4f);
    }
    return utap(314, 192, 66, 36);
}
static bool build_screen(void)
{
    float ox = floorf(cl(s_cx - 200, 0, WW - 400) * 2) / 2, oy = floorf(cl(s_cy - 126, 0, WH - 240) * 2) / 2;
    for (float x = -fmodf(ox, TS); x < 400; x += TS) for (int y = 0; y < 180; y += 4) fr(x, y, 0.5f, 1.5f, RGB(150, 170, 120));
    for (float y = -fmodf(oy, TS); y < 180; y += TS) for (int x = 0; x < 400; x += 4) fr(x, y, 1.5f, 0.5f, RGB(150, 170, 120));
    if (s_bsel == B_HUT && s_hx >= 0) {
        bool ok = hut_ok(s_hx, s_hy);
        for (int j = 0; j < 4; j++) for (int i = 0; i < 5; i++) rect_blend((int)((s_hx - 2 + i) * TS - ox), (int)((s_hy - 1 + j) * TS - oy), 19, 19, j == 3 && i == 2 ? RGB(240, 220, 120) : ok ? RGB(90, 220, 90) : RGB(230, 70, 50));
    }
    rect_dark(0, 180, 400, 60, 190);
    for (int i = 1; i < B_N; i++) {
        int x = 4 + ((i - 1) % 6) * 56, y = 183 + ((i - 1) / 6) * 19;
        round_rect(x, y, 54, 17, 4, i == s_bsel ? RGB(170, 130, 60) : afford(BD[i].c) ? RGB(66, 60, 40) : RGB(40, 36, 30));
        text_center(x + 27, y + 5, i == B_BENCH ? "BENCH" : i == B_FIRE ? "FIRE" : i == B_SWALL ? "S.WALL" : i == B_HUT ? "HUT 5X4" : BD[i].name, 1, afford(BD[i].c) ? WHITE : RGB(150, 130, 110));
        if (utap(x, y - 1, 55, 19)) { s_bsel = i; s_hx = -1; s_bmsg = BD[i].info; snd_play(500, 600, 40, 0, 0.3f); }
    }
    cost_row(BD[s_bsel].c, 6, 225);
    text(150, 226, s_bmsg, 1, RGB(230, 220, 170));
    btn(342, 186, 54, 32, "DONE", RGB(90, 140, 60));
    if (s_swallow) return false;
    int x, y;
    if (press_in(0, 0, 400, 180)) s_blast = -1;
    if (touch_pos(&x, &y) && y < 180) {                             /* drag paints walls and floors */
        int tx = (int)(x + ox) / TS, ty = (int)(y + oy) / TS, id = ty * GW + tx, dx, dy;
        if ((s_bsel == B_WALL || s_bsel == B_SWALL || s_bsel == B_FLOOR) && drag(&dx, &dy) && id != s_blast) { s_blast = id; build_tap(tx, ty, true); }
    }
    if (tap(&x, &y) && y < 180) build_tap((int)(x + ox) / TS, (int)(y + oy) / TS, false);
    return tap_in(338, 182, 62, 40);
}

static int title_screen(bool has)
{
    uint32_t t0 = plat_ms(), arm = 0;
    while (true) {
        input_update();
        float t = (plat_ms() - t0) / 1000.0f;
        for (int y = 0; y < 240; y++) hspan(y, 0, 400, y < 150 ? lerp565(RGB(8, 16, 30), RGB(40, 74, 70), y / 150.0f) : lerp565(RGB(26, 44, 34), RGB(8, 14, 10), (y - 150) / 90.0f));
        disc_blend_f(292, 58, 40, RGB(70, 100, 100)); disc_f(292, 58, 25, RGB(222, 226, 196)); disc_f(284, 52, 5, RGB(200, 204, 176)); disc_f(299, 66, 4, RGB(200, 204, 176));
        for (int i = 0; i < 6; i++) { int w = 110 - i * 17, y = 148 - i * 11; rect(118 - w / 2, y, w, 12, lerp565(RGB(34, 54, 52), RGB(48, 72, 68), i / 6.0f)); }   /* lost temple */
        rect(110, 82, 16, 12, RGB(20, 34, 34)); tri(96, 82, 140, 82, 118, 66, RGB(48, 72, 68));
        for (int l = 0; l < 3; l++) for (int i = 0; i < 9; i++) {                                                   /* trunks fading into the mist */
            float x = fmodf(i * 53.0f + l * 21 - t * (3 + l * 5) + 4000, 470) - 35, w = 4 + l * 3.5f; uint16_t c = lerp565(RGB(38, 66, 62), RGB(6, 12, 10), l / 2.0f);
            fr(x, 0, w, 178 + l * 26, c); tri(x - w * 0.7f, 182 + l * 26, x + w * 1.7f, 182 + l * 26, x + w / 2, 140 + l * 26, c);
            thick_line(x + w, 70 + i * 6, x + w + 22, 40 + i * 6, w * 0.35f, c);
            for (int k = 0; k < 4; k++) ellipse_f(x + w / 2 + (k - 1.5f) * 15, 4 + (k & 1) * 9 + l * 2, 15, 13, c);
            if (l == 2 && !(i % 3)) for (int k = 0; k < 7; k++) disc_f(x + w + 6 + sinf(t + k * 0.5f + i), 20 + k * 7, 1.1f, RGB(16, 32, 16));
        }
        for (int k = 0; k < 4; k++) for (int i = 0; i < 7; i++) ellipse_blend_f(fmodf(i * 74 + t * (5 + k * 3) + k * 30, 520) - 60, 162 + k * 17, 52, 7, RGB(44, 72, 64));
        for (int i = 0; i < 5; i++) if (fmodf(t * 0.7f + i * 0.9f, 4) > 0.25f) { int x = 24 + i * 83, y = 130 + (i * 37) % 40; fr(x, y, 2, 1.4f, RGB(255, 90, 50)); fr(x + 5, y, 2, 1.4f, RGB(255, 90, 50)); }
        for (int i = 0; i < 22; i++) if (sinf(t * 2 + i * 1.7f) > 0.1f) disc_f(fmodf(i * 57 + sinf(t * 0.5f + i) * 20, 400), 90 + (i * 31) % 140 + cosf(t * 0.6f + i) * 8, 0.8f, RGB(220, 250, 130));
        text_center(200, 22, "HOLLOWROOT", 4, RGB(206, 226, 150));
        text_center(200, 56, "GATHER BY DAY. SURVIVE THE NIGHT.", 1, RGB(170, 200, 180));
        int y = 116;
        if (has) { btn(130, y, 140, 30, "CONTINUE", RGB(84, 134, 60)); if (tap_in(130, y, 140, 32)) return 1; y += 36; }
        btn(130, y, 140, 30, arm ? "ERASE OLD GAME? TAP" : "NEW GAME", arm ? RGB(170, 70, 40) : RGB(120, 92, 50));
        if (tap_in(130, y, 140, 32)) { if (!has || arm) return 2; arm = plat_ms(); }
        if (arm && plat_ms() - arm > 3000) arm = 0;
        btn(130, y + 36, 140, 26, "DESKTOP", RGB(70, 74, 70));
        if (tap_in(130, y + 36, 140, 28)) return 0;
        plat_present();
    }
}

static void respawn(void)
{
    for (int i = 0; i < R_N; i++) S.inv[i] = (uint16_t)((S.inv[i] + 1) / 2);
    memset(W->mn, 0, sizeof W->mn);
    s_king_on = 0;
    if (S.tod >= T_DAY) new_dawn();
    bool bed = S.bedx > 0 && W->bt[S.bedy][S.bedx] == B_BED;
    S.px = bed ? S.bedx * TS + 10 : 300; S.py = bed ? S.bedy * TS + 12 : 480;
    s_cx = S.px; s_cy = S.py; S.hp = bed ? 10 : 7; s_hurt = 0;
    banner(bed ? "YOU WAKE IN YOUR BED. HALF YOUR THINGS ARE GONE" : "YOU WAKE IN THE CLEARING. HALF YOUR THINGS ARE GONE");
    game_save();
}

/* controls that work with several fingers at once */
static bool held_in(const touch_state_t *t, float x, float y, float r) { for (int i = 0; i < t->n; i++) if (hypotf(t->x[i] - x, t->y[i] - y) < r) return true; return false; }
static void read_stick(const touch_state_t *t)
{
    int b = -1; float bd = s_jon ? 90 : 1e9f;
    for (int i = 0; i < t->n; i++) {
        if (!s_jon && (t->x[i] > 170 || t->y[i] < 50)) continue;
        if (s_jon && t->x[i] > 260) continue;
        float d = s_jon ? hypotf(t->x[i] - s_jx - s_jdx * 20, t->y[i] - s_jy - s_jdy * 20) : 0;
        if (d < bd) { bd = d; b = i; }
    }
    if (b < 0) { s_jon = false; s_jdx = s_jdy = 0; return; }
    if (!s_jon) { s_jon = true; s_jx = cl(t->x[b], 28, 160); s_jy = cl(t->y[b], 70, 212); }
    float dx = (t->x[b] - s_jx) / 20, dy = (t->y[b] - s_jy) / 20, l = hypotf(dx, dy);
    if (l > 1) { dx /= l; dy /= l; }
    s_jdx = dx; s_jdy = dy;
}

enum { ST_PLAY, ST_CRAFT, ST_BUILD, ST_PAUSE };
static void play(void)
{
    int st = ST_PLAY;
    uint32_t last = plat_ms();
    float acc = 0;
    bool eat0 = true, bld0 = true, bag0 = true, act0 = true;
    s_swallow = true;
    s_jon = false;
    while (true) {
        input_update();
        uint32_t now = plat_ms();
        acc += (now - last) / 1000.0f; last = now;
        if (acc > 0.08f) acc = 0.08f;
        bool clear_sw = s_swallow && !touch_down() && !tap(NULL, NULL);
        touch_state_t ts;
        input_touches(&ts);
        bool live = st == ST_PLAY && s_modal < 0;
        if (live && S.hp > 0) {
            read_stick(&ts);
            bool act = held_in(&ts, ACT_X, ACT_Y, 34), eat = held_in(&ts, EAT_X, EAT_Y, 19), bld = held_in(&ts, BLD_X, BLD_Y, 20), bag = held_in(&ts, BAG_X, BAG_Y, 20);
            node_t *al = near_altar();
            if (act && !act0 && al && !S.king && !s_king_on) {
                if (S.pages != 31) banner("THE CARVINGS MEAN NOTHING YET. FIND 5 PAGES");
                else if (S.inv[R_GLOW] < 10) banner("THE BOWL WANTS 10 GLOWSHARDS");
                else { S.inv[R_GLOW] -= 10; if (S.tod < T_DUSK) S.tod = T_DUSK - 0.5f; s_king_on = 1; spawn(M_KING, al->x, al->y + 60); banner("THE HOLLOW KING RISES"); s_shake = 1; snd_play(60, 40, 1800, 0.4f, 0.9f); }
            } else if (act && s_swingcd <= 0 && !(al && !S.king && !s_king_on)) do_swing();
            if (eat && !eat0) {
                int f = food_item();
                if (f < 0) banner("NO FOOD. PICK BERRIES OR HUNT"); else if (S.hp >= 10) banner("YOU ARE NOT HURT");
                else { S.inv[f]--; S.hp = fminf(10, S.hp + (f == R_MEAT ? 2.5f : 1)); snd_play(300, 500, 90, 0.5f, 0.4f); floatt(S.px, S.py, f == R_MEAT ? "+2.5" : "+1", RGB(130, 255, 130)); }
            }
            if (bld && !bld0) { st = ST_BUILD; s_swallow = true; s_hx = -1; s_bmsg = BD[s_bsel].info; s_jon = false; }
            if (bag && !bag0) { st = ST_CRAFT; s_swallow = true; s_jon = false; }
            act0 = act; eat0 = eat; bld0 = bld; bag0 = bag;
            if (press_in(288, 0, 44, 26)) { st = ST_PAUSE; s_swallow = true; s_jon = false; }
        } else if (live) { s_jon = false; s_jdx = s_jdy = 0; }
        if (live) {
            bool king = s_king_on;
            uint32_t u0 = plat_us();
            while (acc >= 1.0f / 60) { step(1.0f / 60); acc -= 1.0f / 60; }
            s_tm[5] += plat_us() - u0;
            if (king) {
                bool alive = false;
                for (int i = 0; i < MAXM; i++) alive |= W->mn[i].on && W->mn[i].kind == M_KING;
                if (!alive && S.hp > 0) { s_king_on = 0; S.king = 1; s_modal = 9; S.tod = T_NIGHT - 0.1f; snd_play(300, 1200, 1200, 0, 0.6f); }
            }
            if (s_modal >= 0) s_swallow = true;
        } else acc = 0;

        draw_world();
        if (st == ST_PLAY) draw_hud();
        TM(4);
#ifdef JPROF
        static int fc;
        if (++fc == 200) { printf("JPROF ground %u sprites %u lamps %u light %u hud %u step %u us\n", (unsigned)s_tm[0] / 200, (unsigned)s_tm[1] / 200, (unsigned)s_tm[2] / 200, (unsigned)s_tm[3] / 200, (unsigned)s_tm[4] / 200, (unsigned)s_tm[5] / 200); memset(s_tm, 0, sizeof s_tm); fc = 0; }
#endif
        if (S.hp <= 0) {
            rect_dark(0, 0, 400, 240, (int)fminf(200, s_dead_t * 150));
            text_center(200, 88, "THE JUNGLE TAKES YOU", 2, RGB(220, 80, 60));
            if (s_dead_t > 1.5f) { text_center(200, 118, "TAP TO WAKE UP", 1, WHITE); if (tap(NULL, NULL)) { respawn(); s_swallow = true; } }
        } else if (s_modal >= 0) {
            rect_dark(0, 0, 400, 240, 120);
            round_rect(70, 62, 260, 112, 4, RGB(122, 104, 70)); round_rect(73, 65, 254, 106, 4, RGB(206, 188, 142));
            char b[80];
            if (s_modal == 9) {
                text(88, 76, "THE JUNGLE SLEEPS", 2, RGB(50, 70, 40)); text(88, 102, "THE HOLLOW KING IS GONE. BIRDS SING", 1, RGB(70, 54, 34)); text(88, 114, "IN THE TEMPLE FOR THE FIRST TIME.", 1, RGB(70, 54, 34));
                snprintf(b, sizeof b, "DAY %d, %d MONSTERS SLAIN", S.day, S.kills); text(88, 134, b, 1, RGB(120, 60, 34));
            } else {
                int n = 0; for (int i = 0; i < 5; i++) n += (S.pages >> i) & 1;
                snprintf(b, sizeof b, "TORN PAGE %d OF 5", n); text(88, 78, b, 1, RGB(130, 60, 34));
                snprintf(b, sizeof b, "%s", PAGE[s_modal]); char *p = strchr(b, '|'); if (p) *p++ = 0;
                text(88, 98, b, 1, RGB(60, 46, 30)); if (p) text(88, 112, p, 1, RGB(60, 46, 30));
            }
            text(88, 154, "TAP TO CLOSE", 1, RGB(140, 116, 80));
            if (!s_swallow && tap(NULL, NULL)) { s_modal = -1; s_swallow = true; }
        } else if (st == ST_CRAFT) { if (craft_screen()) { st = ST_PLAY; s_swallow = true; } }
        else if (st == ST_BUILD) { if (build_screen()) { st = ST_PLAY; s_swallow = true; game_save(); } }
        else if (st == ST_PAUSE) {
            char b[64];
            rect_dark(0, 0, 400, 240, 130);
            panel(90, 40, 220, 160);
            text_center(200, 52, "PAUSED", 2, RGB(240, 220, 160));
            snprintf(b, sizeof b, "BEST: %d NIGHTS   KILLS: %d", S.best, S.kills); text_center(200, 76, b, 1, RGB(200, 200, 170));
            int n = 0; for (int i = 0; i < 5; i++) n += (S.pages >> i) & 1;
            snprintf(b, sizeof b, "PAGES %d OF 5%s", n, S.king ? "   KING SLAIN" : ""); text_center(200, 90, b, 1, RGB(160, 210, 190));
            btn(120, 108, 160, 32, "RESUME", RGB(84, 134, 60)); btn(120, 150, 160, 32, "SAVE AND QUIT", RGB(130, 70, 50));
            if (utap(120, 106, 160, 36)) { st = ST_PLAY; s_swallow = true; }
            else if (utap(120, 148, 160, 36)) { game_save(); return; }
        }
        plat_present();
        if (clear_sw) s_swallow = false;
        if (st != ST_PLAY) { act0 = eat0 = bld0 = bag0 = true; }
    }
}

void jungle_run(void)
{
    plat_set_hires(true);
    W = calloc(1, sizeof *W);
    if (!W) return;
    for (s_bh = 60; s_bh >= 32 && !s_band; s_bh -= s_band ? 0 : 20) { s_band = heap_caps_malloc((size_t)s_bh * 1600, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT); if (s_band) break; }
    if (!s_band) { s_bh = 60; s_band = malloc((size_t)s_bh * 1600); }
    if (!s_band) { free(W); W = NULL; return; }
    build_sprites();
    while (true) {
        bool has = plat_load("jungle", &S, sizeof S) && S.ver == 1 && S.nbld <= MAXSAVEB;
        int c = title_screen(has);
        if (!c) break;
        if (!s_gnd) s_gnd = malloc((size_t)WW * WH * 4 * 2);
        if (!s_gnd) { gfx_clear(BLACK); text_center(200, 110, "NOT ENOUGH MEMORY - RESTART THE BOARD", 1, WHITE); plat_present(); uint32_t t = plat_ms(); while (plat_ms() - t < 2500) { input_update(); } break; }
        save_t *keep = malloc(sizeof(save_t));
        if (!keep) break;
        *keep = S;
        memset(W, 0, sizeof *W);
        if (c == 1) S = *keep;
        else { S.ver = 1; S.seed = plat_ms() * 2654435761u | 1; S.day = 1; S.hp = 10; S.px = 300; S.py = 480; S.tod = 16; }
        free(keep);
        loading(3);
        gen_nodes(); gen_ground();
        if (c == 1) {
            for (int i = 0; i < W->nn; i++) W->nd[i].away = S.away[i];
            for (int i = 0; i < S.nbld; i++) {
                int x = S.bld[i].pos % GW, y = S.bld[i].pos / GW, b = S.bld[i].b & 0x7F;
                if (y >= GH || b >= B_HUT) continue;
                W->bt[y][x] = (uint8_t)b; W->fl[y][x] = S.bld[i].b >> 7; W->bh[y][x] = BD[b].hp * S.bld[i].hp / 100.0f;
            }
            if (S.hp <= 0) S.hp = 5;
        }
        update_roofs();
        s_r = plat_ms() | 1;
        s_cx = S.px; s_cy = S.py; s_face = PIF / 2; s_swing = s_swingcd = s_hurt = s_shake = s_dead_t = s_banner_t = 0; s_king_on = 0; s_modal = -1; s_amb_t = 1;
        s_left = is_night() ? 3 + S.day * 2 : 0; s_spawn_t = 3;
        banner(c == 1 ? "BACK UNDER THE TREES" : "CHOP WOOD. BUILD A HOUSE BEFORE DARK");
        play();
    }
    for (int i = 0; i < SP_N; i++) { free(SPR[i].px); free(SPR[i].l); free(SPR[i].run); free(SPR[i].row); SPR[i].run = NULL; SPR[i].row = NULL; SPR[i].px = NULL; SPR[i].l = SPR[i].r = NULL; }
    free(s_gnd); s_gnd = NULL;
    free(s_band); s_band = NULL;
    free(W); W = NULL;
}
