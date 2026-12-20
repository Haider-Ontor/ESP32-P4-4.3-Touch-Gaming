/*
 * BRAWLERS '87 - an original one-on-one arcade fighter in the style of the late-80s coin-ops.
 * Original characters and stages. Ladder: fourteen opponents, best of three rounds each.
 * Touch: joystick bottom-left (hold back = block, down = crouch, up = jump),
 *        P / K / SP / W buttons bottom-right (down + K = sweep, K or P in the air = jump kick,
 *        W = weapon slash once a knife or katana is bought).
 * Health is 1000 points; coins from wins buy upgrades and weapons in the dojo shop.
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "gfx.h"

#define GROUND 214
#define D2R 0.01745329f
#define STEP_MS 16.6667f
#define SPECIAL_COST 40

enum { ST_IDLE, ST_WALK, ST_CROUCH, ST_JUMP, ST_PUNCH, ST_KICK, ST_SWEEP, ST_JKICK, ST_SPECIAL, ST_SLASH,
       ST_GUARD, ST_HIT, ST_DOWN, ST_GETUP, ST_WIN, ST_LOSE };
#define MAXHP 1000
enum { W_NONE, W_KNIFE, W_KATANA };
static const int WEAPON_DMG[3] = { 0, 120, 200 };
static const char *WEAPON_NAME[3] = { "FISTS", "KNIFE", "KATANA" };

/* the player's progress: coins and upgrades */
typedef struct { uint8_t ver, hp, pw, sp, ki, knife, katana, equip; int32_t coins; } bsave_t;
static bsave_t BS;
static void bs_load(void)
{
    if (!plat_load("brwl2", &BS, sizeof BS) || BS.ver != 1) { memset(&BS, 0, sizeof BS); BS.ver = 1; }
}
static void bs_save(void) { plat_save("brwl2", &BS, sizeof BS); }
static void award(int c) { BS.coins += c; bs_save(); }
enum { H_HIGH, H_LOW, H_AIR };

/* joint angles in degrees, facing right, y down: 0 = forward, 90 = down, -90 = up.
 * torso, front upper arm, front forearm, back upper arm, back forearm,
 * front thigh, front shin, back thigh, back shin */
typedef struct { float a[9]; } pose_t;

static const pose_t P_IDLE    = {{ -82,  50, -70,  75, -55,  68,  98, 112,  92 }};
static const pose_t P_CROUCH  = {{ -65,  45, -75,  70, -60,  10,  95, 140, 100 }};
static const pose_t P_JUMP    = {{ -80,  30, -60,  60, -40,  20, 110,  80, 150 }};
static const pose_t P_PUNCH   = {{ -78,  -5,  -3,  80, -60,  60,  95, 120,  95 }};
static const pose_t P_KICK    = {{-115,  60, -60, 100, -70, -12, -10,  95,  92 }};
static const pose_t P_SWEEP   = {{ -50,  70,   0, 120,  60,   8,   5, 130,  80 }};
static const pose_t P_JKICK   = {{ -95,  40, -60,  70, -40,  25,  20,  90, 160 }};
static const pose_t P_CHARGE  = {{ -88, 150, 120, 160, 130,  60,  95, 120,  95 }};
static const pose_t P_SPECIAL = {{ -80,   0,   0,   5,   2,  55,  95, 125,  95 }};
static const pose_t P_BLOCK   = {{ -95, -10, -95,  10,-100,  68,  98, 112,  92 }};
static const pose_t P_CBLOCK  = {{ -70, -15, -95,   5,-100,  10,  95, 140, 100 }};
static const pose_t P_HIT     = {{-112, 120, 150, 140, 170,  75,  95, 115,  92 }};
static const pose_t P_DOWN    = {{-172, 170, 175, 160, 170,   5,  10,  -5,   5 }};
static const pose_t P_WIN     = {{ -88, -75, -95,  80, -50,  68,  98, 112,  92 }};
static const pose_t P_LOSE    = {{ -60,  95, 100, 100, 105,  75,  95, 105,  92 }};
static const pose_t P_SLASH_A = {{ -95, -120, -150,  80, -60,  60,  95, 120,  95 }};   /* wind-up overhead */
static const pose_t P_SLASH_B = {{ -60,   30,   45, 100, -40,  20,  95, 130,  95 }};   /* cut through */

typedef struct {
    const char *name, *title;
    uint16_t gi, belt, skin, hair, band, glove;
    bool sleeves, gloves;
    float scale, speed, power;
    int aggr, react, block;      /* AI: aggression %, reaction frames, block chance % */
    int stage;
    uint8_t look;                /* 0 classic martial artist, 1 HAIDER (curly hair, glasses, beard), 2 SHOWAIB (quiff, beard, robotic arm) */
    uint16_t pants;              /* 0 = same as gi */
} fdef_t;

static const fdef_t FIGHTERS[] = {
    { "KAI",   "WANDERING KARATEKA", RGB(235, 235, 240), RGB(30, 30, 30),   RGB(240, 190, 150), RGB(40, 30, 20),
      RGB(220, 30, 30), 0, true, false, 1.15f, 1.0f, 1.0f, 0, 0, 0, 0, 0, 0 },
    { "TORA",  "TIGER OF THE DOJO",  RGB(240, 130, 30), RGB(20, 20, 20),    RGB(225, 170, 120), RGB(20, 20, 20),
      RGB(250, 220, 60), 0, true, false, 1.12f, 1.0f, 0.9f, 45, 20, 30, 0, 0, 0 },
    { "BRUNO", "HARBOR BRAWLER",     RGB(40, 70, 160),  RGB(90, 60, 30),    RGB(200, 140, 100), RGB(120, 60, 20),
      RGB(40, 70, 160), RGB(200, 30, 30), false, true, 1.3f, 0.8f, 1.3f, 55, 18, 30, 1, 0, 0 },
    { "LIN",   "NIGHT MARKET FURY",  RGB(140, 60, 170), RGB(250, 210, 60),  RGB(245, 200, 165), RGB(15, 15, 25),
      RGB(250, 210, 60), 0, true, false, 1.05f, 1.3f, 0.9f, 65, 13, 45, 2, 0, 0 },
    { "KHAN",  "MASTER OF THE PEAK", RGB(35, 35, 40),   RGB(200, 30, 30),   RGB(210, 160, 120), RGB(225, 225, 225),
      RGB(200, 30, 30), 0, true, false, 1.2f, 1.1f, 1.2f, 75, 9, 60, 3, 0, 0 },
    { "HAIDER", "CIRCUIT BREAKER",  RGB(34, 36, 44),   RGB(70, 46, 28),    RGB(196, 140, 102), RGB(20, 16, 14),
      0, 0, false, false, 1.12f, 1.12f, 1.05f, 60, 12, 40, 0, 1, RGB(52, 82, 132) },
    { "SHOWAIB", "IRON FIST",       RGB(58, 62, 70),   RGB(30, 30, 34),    RGB(190, 134, 96),  RGB(34, 24, 18),
      0, 0, false, false, 1.14f, 0.96f, 1.15f, 60, 12, 40, 0, 2, RGB(44, 46, 54) },
    { "MASH",    "ENERGY GUNNER",   RGB(74, 86, 54),   RGB(26, 26, 30),    RGB(214, 160, 120), RGB(30, 24, 20),
      RGB(80, 230, 255), 0, false, false, 1.1f, 1.08f, 1.0f, 60, 12, 40, 0, 3, RGB(42, 46, 54) },
};
#define F_HAIDER 5
#define F_SHOWAIB 6
#define F_MASH 7
static int s_pick;                /* the player's fighter: 0 KAI, F_HAIDER or F_SHOWAIB */
#define NUM_OPP 14
#define SHIELD_FRAMES 45      /* the energy shield stays up 0.75 s */
#define SHIELD_RELOAD 600     /* and takes 10 s to recharge */
/* levels 5-14: ten more challengers, each tougher than the last */
static const fdef_t EXTRA[10] = {
    { "JIN",    "STORM OF THE PIER", RGB(230, 230, 235), RGB(40, 90, 200),   RGB(235, 190, 150), RGB(20, 20, 24),
      RGB(40, 90, 200), 0, true, false, 1.12f, 1.12f, 1.0f, 62, 12, 48, 1, 0, 0 },
    { "MEI",    "JADE SERPENT",      RGB(30, 140, 90),  RGB(240, 200, 60),  RGB(245, 205, 170), RGB(15, 15, 20),
      RGB(240, 200, 60), 0, true, false, 1.04f, 1.32f, 0.95f, 66, 11, 50, 2, 0, 0 },
    { "OKAFOR", "IRON BULL",         RGB(120, 30, 30),  RGB(30, 30, 30),    RGB(120, 80, 55),   RGB(20, 16, 14),
      RGB(120, 30, 30), RGB(250, 200, 40), false, true, 1.3f, 0.9f, 1.3f, 66, 11, 45, 0, 0, 0 },
    { "SAYA",   "MOONLIT FIST",      RGB(30, 30, 60),   RGB(200, 200, 230), RGB(240, 200, 165), RGB(200, 200, 215),
      RGB(200, 200, 230), 0, true, false, 1.06f, 1.3f, 1.05f, 70, 10, 55, 3, 0, 0 },
    { "DRAKO",  "RED DRAGON",        RGB(200, 40, 30),  RGB(250, 200, 40),  RGB(225, 170, 125), RGB(60, 20, 10),
      RGB(250, 200, 40), 0, true, false, 1.18f, 1.15f, 1.2f, 74, 9, 55, 1, 0, 0 },
    { "VALKA",  "NORTHERN WOLF",     RGB(90, 100, 120), RGB(40, 40, 50),    RGB(245, 215, 190), RGB(230, 210, 150),
      RGB(170, 200, 230), RGB(70, 80, 100), false, true, 1.12f, 1.25f, 1.15f, 76, 9, 60, 2, 0, 0 },
    { "BRICK",  "HARBOR GIANT",      RGB(60, 90, 60),   RGB(90, 60, 30),    RGB(205, 150, 110), RGB(90, 50, 20),
      RGB(60, 90, 60), RGB(140, 40, 30), false, true, 1.38f, 0.85f, 1.45f, 78, 8, 55, 1, 0, 0 },
    { "SHEN",   "SHADOW MONK",       RGB(25, 25, 30),   RGB(120, 40, 160),  RGB(215, 165, 125), RGB(25, 25, 30),
      RGB(120, 40, 160), 0, true, false, 1.1f, 1.35f, 1.25f, 82, 7, 65, 3, 0, 0 },
    { "TEMPEST", "THUNDER FIST",     RGB(240, 220, 60), RGB(30, 30, 30),    RGB(230, 180, 135), RGB(240, 240, 240),
      RGB(60, 160, 255), 0, true, false, 1.16f, 1.3f, 1.35f, 86, 6, 70, 2, 0, 0 },
    { "MASTER RO", "LAST GUARDIAN",  RGB(240, 240, 245), RGB(200, 160, 40), RGB(220, 170, 130), RGB(235, 235, 235),
      RGB(200, 160, 40), 0, true, false, 1.2f, 1.35f, 1.5f, 90, 5, 75, 3, 0, 0 },
};
static const fdef_t *opp_def(int oi) { return oi <= 4 ? &FIGHTERS[oi] : &EXTRA[oi - 5]; }
static fdef_t s_player;           /* KAI with the shop upgrades applied */
static const uint16_t BELT[7] = { RGB(245, 245, 245), RGB(250, 220, 40), RGB(250, 140, 30), RGB(60, 180, 70),
                                  RGB(50, 110, 230), RGB(130, 80, 40), RGB(25, 25, 25) };
static int bs_rank(void) { int r = (BS.hp + BS.pw + BS.sp + BS.ki) / 2; return r > 6 ? 6 : r; }
static void build_player(void)
{
    s_player = FIGHTERS[s_pick];
    s_player.power = 1.0f + 0.08f * BS.pw;
    s_player.speed = 1.0f + 0.06f * BS.sp;
    s_player.belt = BELT[bs_rank()];
    if (s_pick == F_HAIDER) s_player.belt = RGB(70, 46, 28);        /* jeans and a leather belt */
    if (s_pick == F_SHOWAIB) s_player.belt = RGB(30, 30, 34);       /* cargo trousers, black webbing belt */
    if (s_pick == F_MASH) s_player.belt = RGB(26, 26, 30);          /* tactical vest and belt */
    if (bs_rank() >= 6) s_player.band = RGB(250, 210, 50);   /* golden headband for a black belt */
}
static const char *STAGE_NAME[] = { "DOJO", "HARBOR", "NIGHT MARKET", "MOUNTAIN TEMPLE" };

typedef struct {
    const fdef_t *d;
    float x, y, vx, vy;          /* y = height above ground */
    int face, st, t, stun;
    int hp, maxhp, wins, weapon, chain, zapt, blasts;   /* blasts: MASH bursts fired this match */
    int shield, shield_cd;       /* MASH's energy shield: frames up, frames until it is ready again */
    bool shield_hit;             /* this shield has already launched someone */   /* zapt: frames left of being electrocuted */
    float lag, meter;
    bool hit_done, airkick_used;
    bool hl, hr, hu, hd;          /* held directions */
    int bp, bk, bs, bw;           /* buffered presses (frames left) */
    pose_t pose;
} fighter_t;

typedef struct { bool on; float x, y; int dir, t; } proj_t;
typedef struct { bool on; float x, y; int dir, own, dmg, pct, t; } bolt_t;   /* MASH's blaster rounds */
#define NBOLT 6
typedef struct { float x, y, vx, vy; int life; uint16_t c; } spark_t;
typedef struct { float x, y; } v2;
enum { J_HIP, J_NECK, J_HEAD, J_EF, J_HF, J_EB, J_HB, J_KF, J_FF, J_KB, J_FB, J_N };

static fighter_t F[2];
/* SHOWAIB's rocket arm: how far (pixels) the telescoping forearm is out at frame t of his special */
static float arm_ext(const fighter_t *f)
{
    if (f->d->look != 2 || f->st != ST_SPECIAL || f->t < 10) return 0;
    float t = (float)f->t;
    if (t < 14) return (t - 10) / 4 * 180;            /* fires out */
    if (t < 19) return 180;                           /* holds */
    if (t < 27) return 180 * (27 - t) / 8;            /* reels back in */
    return 0;
}
/* HAIDER's zap: an electric arc from his hand, drawn for a few frames */
static struct { int t; float x0, y0, x1, y1; bool hit; } s_zap;
/* HAIDER's soldering iron: drawn from his pocket at the start of his special, held along the forearm */
static bool iron_out(const fighter_t *f) { return f->d->look == 1 && f->st == ST_SPECIAL && f->t >= 2 && f->t < 29; }
static void iron_tip(const fighter_t *f, const v2 *w, float *x, float *y)
{
    float dx = w[J_HF].x - w[J_EF].x, dy = w[J_HF].y - w[J_EF].y, l = sqrtf(dx * dx + dy * dy) + 0.01f;
    float L = 15 * f->d->scale;
    *x = w[J_HF].x + dx / l * L; *y = w[J_HF].y + dy / l * L;
}
static proj_t PR[2];
static bolt_t MB[NBOLT];
/* the muzzle of MASH's blaster: ahead of his front hand along the forearm */
static void blaster_muzzle(const fighter_t *f, const v2 *w, float *x, float *y)
{
    float dx = w[J_HF].x - w[J_EF].x, dy = w[J_HF].y - w[J_EF].y, l = sqrtf(dx * dx + dy * dy) + 0.01f;
    *x = w[J_HF].x + dx / l * 11 * f->d->scale; *y = w[J_HF].y + dy / l * 11 * f->d->scale;
}
static spark_t SP[64];
static struct { float x, y; int life; } s_star;
static int s_hitstop, s_frame;
static uint16_t *s_bg;
static bool s_prev_btn[5];
static struct { int think, cmd, dur, jk; } AI;

/* ---------------- skeleton ---------------- */
static v2 seg(v2 b, float len, float ang)
{
    return (v2){ b.x + len * cosf(ang * D2R), b.y + len * sinf(ang * D2R) };
}

static void skel(const pose_t *p, float s, v2 *j)
{
    j[J_HIP] = (v2){ 0, 0 };
    j[J_NECK] = seg(j[J_HIP], 26 * s, p->a[0]);
    j[J_HEAD] = seg(j[J_NECK], 8 * s, p->a[0]);
    j[J_EF] = seg(j[J_NECK], 13 * s, p->a[1]);
    j[J_HF] = seg(j[J_EF], 13 * s, p->a[2]);
    j[J_EB] = seg(j[J_NECK], 13 * s, p->a[3]);
    j[J_HB] = seg(j[J_EB], 13 * s, p->a[4]);
    j[J_KF] = seg(j[J_HIP], 17 * s, p->a[5]);
    j[J_FF] = seg(j[J_KF], 17 * s, p->a[6]);
    j[J_KB] = seg(j[J_HIP], 17 * s, p->a[7]);
    j[J_FB] = seg(j[J_KB], 17 * s, p->a[8]);
}

/* world coordinates: the lowest joint rests on the ground (or at height y) */
static void world(const fighter_t *f, const pose_t *p, v2 *w, float mult)
{
    float s = f->d->scale * mult;
    skel(p, s, w);
    float low = 0;
    for (int i = 0; i < J_N; i++) if (w[i].y > low) low = w[i].y;
    low += 3 * s;
    for (int i = 0; i < J_N; i++) {
        w[i].x = f->x + f->face * w[i].x;
        w[i].y = GROUND - f->y - low + w[i].y;
    }
}

static float ease_out(float t) { t = t < 0 ? 0 : t > 1 ? 1 : t; return 1 - (1 - t) * (1 - t); }
static float ease_io(float t) { t = t < 0 ? 0 : t > 1 ? 1 : t; return t * t * (3 - 2 * t); }
static pose_t blendp(const pose_t *a, const pose_t *b, float k)
{
    pose_t p;
    for (int i = 0; i < 9; i++) p.a[i] = a->a[i] + (b->a[i] - a->a[i]) * k;
    return p;
}
/* an attack as wind-up -> hold -> recover, so it reads without snapping */
static pose_t attack_curve(int t, const pose_t *from, const pose_t *hit, const pose_t *to, int up, int hold, int rec)
{
    if (t < up) return blendp(from, hit, ease_out((t + 1) / (float)up));
    if (t < up + hold) return *hit;
    return blendp(hit, to, ease_io((t - up - hold) / (float)rec));
}
static pose_t target_pose(const fighter_t *f, bool guard)
{
    pose_t p;
    if (f->st == ST_SLASH) {
        int a0 = f->weapon == W_KATANA ? 7 : 4;
        if (f->t < a0) return P_SLASH_A;
        if (f->t < a0 + 8) {
            float k = (f->t - a0) / 8.0f;
            for (int i = 0; i < 9; i++) p.a[i] = P_SLASH_A.a[i] + (P_SLASH_B.a[i] - P_SLASH_A.a[i]) * k;
            return p;
        }
        return P_SLASH_B;
    }
    switch (f->st) {
    case ST_WALK: {
        p = P_IDLE;
        float ph = f->t * 0.22f * f->d->speed, s = sinf(ph), c = cosf(ph);
        p.a[5] = 80 - 24 * s; p.a[7] = 100 + 24 * s;
        p.a[6] = 95 + 12 * c; p.a[8] = 95 - 12 * c;
        if (guard) { p.a[1] = P_BLOCK.a[1]; p.a[2] = P_BLOCK.a[2]; p.a[3] = P_BLOCK.a[3]; p.a[4] = P_BLOCK.a[4]; }
        return p;
    }
    case ST_CROUCH: return guard ? P_CBLOCK : P_CROUCH;
    case ST_JUMP: return P_JUMP;
    case ST_PUNCH: return attack_curve(f->t, &P_IDLE, &P_PUNCH, &P_IDLE, 3, 5, 4);
    case ST_KICK: return attack_curve(f->t, &P_IDLE, &P_KICK, &P_IDLE, 6, 6, 7);
    case ST_SWEEP: return attack_curve(f->t, &P_CROUCH, &P_SWEEP, &P_CROUCH, 5, 6, 10);
    case ST_JKICK: return blendp(&P_JUMP, &P_JKICK, ease_out(f->t / 3.0f));
    case ST_SPECIAL:
        if (f->t < 11) return blendp(&P_IDLE, &P_CHARGE, ease_io(f->t / 11.0f));
        if (f->t < 21) return blendp(&P_CHARGE, &P_SPECIAL, ease_out((f->t - 10) / 3.0f));
        return blendp(&P_SPECIAL, &P_IDLE, ease_io((f->t - 21) / 8.0f));
    case ST_GUARD: return f->hd ? P_CBLOCK : P_BLOCK;
    case ST_HIT: return blendp(&P_HIT, &P_IDLE, ease_io((f->t - 6) / 10.0f));
    case ST_DOWN: return P_DOWN;
    case ST_GETUP: return f->t < 6 ? blendp(&P_DOWN, &P_CROUCH, ease_out(f->t / 6.0f)) : blendp(&P_CROUCH, &P_IDLE, ease_io((f->t - 6) / 5.0f));
    case ST_WIN: return P_WIN;
    case ST_LOSE: return P_LOSE;
    default:
        if (guard) return P_BLOCK;
        p = P_IDLE;
        float b = sinf(s_frame * 0.08f + f->x), k = 0.5f + 0.5f * sinf(s_frame * 0.16f + f->x);
        p.a[1] += 4 * b; p.a[3] += 4 * b; p.a[5] -= 2 * b; p.a[7] += 2 * b;
        p.a[5] -= 5 * k; p.a[6] += 7 * k; p.a[7] += 5 * k; p.a[8] -= 7 * k;    /* bounce on the knees */
        p.a[0] += 2 * k;
        return p;
    }
}

static bool holding_back(const fighter_t *f) { return f->face > 0 ? f->hl : f->hr; }

static bool threatened(const fighter_t *f, int oi)
{
    const fighter_t *o = &F[oi];
    if (o->st >= ST_PUNCH && o->st <= ST_SLASH && fabsf(o->x - f->x) < 115) return true;
    const proj_t *p = &PR[oi];
    return p->on && (f->x - p->x) * p->dir > 0 && fabsf(p->x - f->x) < 150;
}

static void hurtbox(const fighter_t *f, float *x0, float *y0, float *x1, float *y1)
{
    v2 w[J_N];
    world(f, &f->pose, w, 1);
    float s = f->d->scale, top = 1e9f, bot = -1e9f;
    for (int i = 0; i < J_N; i++) {
        if (w[i].y < top) top = w[i].y;
        if (w[i].y > bot) bot = w[i].y;
    }
    *x0 = f->x - 14 * s; *x1 = f->x + 14 * s;
    *y0 = top - 7 * s; *y1 = bot + 3 * s;
}

/* ---------------- effects ---------------- */
static void sparks(float x, float y, uint16_t c, int n)
{
    for (int k = 0; k < n; k++) {
        for (int i = 0; i < 64; i++) {
            if (SP[i].life > 0) continue;
            float a = (rand() % 628) / 100.0f, v = 1.5f + (rand() % 30) / 10.0f;
            SP[i] = (spark_t){ x, y, cosf(a) * v, sinf(a) * v - 1, 12 + rand() % 10, c };
            break;
        }
    }
    s_star.x = x; s_star.y = y; s_star.life = 8;
}

/* ---------------- state machine ---------------- */
static void start(fighter_t *f, int st) { f->st = st; f->t = 0; f->hit_done = false; }

static void hit(fighter_t *a, fighter_t *d, int dmg, int height, bool knock, float hx, float hy, bool proj, int dir)
{
    if (d->st == ST_DOWN || d->st == ST_GETUP || d->hp <= 0) return;
    if (d->shield > 0) {                                   /* the energy shield soaks everything */
        sparks(hx, hy, d->d->band, 8);
        snd_play(1800, 1200, 60, 0.3f, 0.3f);
        return;
    }
    bool neutral = d->st == ST_IDLE || d->st == ST_WALK || d->st == ST_CROUCH || d->st == ST_GUARD;
    if (neutral && d->y <= 0 && holding_back(d) && !(height == H_LOW && !d->hd) && !(height == H_AIR && d->hd)) {
        start(d, ST_GUARD);
        d->stun = proj ? 14 : 12;
        d->vx = dir * 2.2f;
        if (proj) d->hp -= 20;
        if (a->st == ST_SLASH) d->hp -= dmg / 10;        /* a blade still bites through a block */
        if (d->hp < 1) d->hp = 1;
        d->meter += 3 * (d == &F[0] ? 1 + 0.25f * BS.ki : 1);
        sparks(hx, hy, RGB(140, 200, 255), 6);
        snd_play(1300, 900, 50, 0.3f, 0.35f);
        s_hitstop = 3;
        return;
    }
    int dm = (int)(dmg * a->d->power + 0.5f);
    d->hp -= dm;
    if (d->hp < 0) d->hp = 0;
    a->meter += 8 * (a == &F[0] ? 1 + 0.25f * BS.ki : 1);
    d->meter += 5;
    if (d->y > 0 || knock || d->hp == 0) {
        start(d, ST_DOWN);
        d->vy = d->hp == 0 ? 5.5f : 3.0f;
        d->y += 1;
        d->vx = dir * 2.6f;
    } else {
        start(d, ST_HIT);
        d->stun = 14 + dm / 20;
        d->vx = dir * 3.0f;
    }
    sparks(hx, hy, RGB(255, 230, 120), 12);
    if (a->st == ST_SLASH) { snd_play(2400, 600, 120, 0.6f, 0.7f); sparks(hx, hy, RGB(255, 60, 50), 10); }
    else if (dm >= 90) snd_play(180, 40, 220, 0.7f, 0.8f);
    else snd_play(260, 70, 130, 0.6f, 0.7f);
    s_hitstop = dm >= 90 ? 6 : 4;
}

static bool attack_point(const fighter_t *f, v2 *pt, int *dmg, int *height, bool *knock)
{
    int joint, t = f->t;
    *knock = false;
    switch (f->st) {
    case ST_PUNCH: if (t < 3 || t > 7) return false; joint = J_HF; *dmg = 60; *height = H_HIGH; break;
    case ST_KICK: if (t < 6 || t > 11) return false; joint = J_FF; *dmg = 90; *height = H_HIGH; break;
    case ST_SWEEP: if (t < 5 || t > 10) return false; joint = J_FF; *dmg = 80; *height = H_LOW; *knock = true; break;
    case ST_JKICK: if (t < 3) return false; joint = J_FF; *dmg = 100; *height = H_AIR; break;
    case ST_SLASH: {
        int a0 = f->weapon == W_KATANA ? 7 : 4, a1 = f->weapon == W_KATANA ? 13 : 9;
        if (t < a0 || t > a1) return false;
        joint = J_HF; *dmg = WEAPON_DMG[f->weapon]; *height = H_HIGH; *knock = f->weapon == W_KATANA;
        break;
    }
    default: return false;
    }
    pose_t tp = target_pose(f, false);
    v2 w[J_N];
    world(f, &tp, w, 1);
    *pt = w[joint];
    if (f->st == ST_SLASH) pt->x += f->face * (f->weapon == W_KATANA ? 34 : 16) * f->d->scale;   /* the blade's reach */
    return true;
}

static void fighter_step(fighter_t *f, fighter_t *o, int idx)
{
    float sp = f->d->speed;
    f->t++;
    bool neutral = f->st == ST_IDLE || f->st == ST_WALK || f->st == ST_CROUCH;
    /* chain: a punch or kick that landed can be cancelled into the next attack (up to 3 hits) */
    bool cancel = f->hit_done && f->y <= 0 && f->chain < 2 && (f->bp || f->bk) &&
                  ((f->st == ST_PUNCH && f->t >= 7) || (f->st == ST_KICK && f->t >= 12));
    if (cancel) f->chain++;
    else if (neutral) f->chain = 0;
    if ((neutral || cancel) && f->y <= 0) {
        f->face = o->x >= f->x ? 1 : -1;
        bool fwd = f->face > 0 ? f->hr : f->hl, back = f->face > 0 ? f->hl : f->hr;
        if (f->bw && f->d->look == 3 && f->shield_cd == 0) {
            /* MASH: energy shield. Soaks hits and throws anyone close right across the stage. */
            f->bw = 0;
            f->shield = SHIELD_FRAMES; f->shield_cd = SHIELD_RELOAD; f->shield_hit = false;
            snd_play(220, 900, 260, 0.2f, 0.5f);
        } else if (f->bw && f->weapon) {
            f->bw = 0;
            start(f, ST_SLASH);
            snd_play(1800, 500, 90, 0.7f, 0.3f);
        } else if (f->bs && f->meter >= SPECIAL_COST && !PR[idx].on) {
            f->bs = 0; f->meter -= SPECIAL_COST;
            start(f, ST_SPECIAL);
            snd_play(300, 900, 200, 0.2f, 0.4f);
        } else if (f->bk) {
            f->bk = 0;
            start(f, f->hd ? ST_SWEEP : ST_KICK);
            snd_play(700, 250, 80, 0.8f, 0.25f);
        } else if (f->bp) {
            f->bp = 0;
            start(f, ST_PUNCH);
            snd_play(900, 300, 60, 0.8f, 0.25f);
        } else if (f->hu) {
            start(f, ST_JUMP);
            f->vy = 9.2f;
            f->vx = (fwd ? 3.0f : back ? -3.0f : 0) * f->face * (0.8f + 0.2f * sp);
            f->airkick_used = false;
            snd_play(300, 520, 80, 0, 0.2f);
        } else {
            int ns = f->hd ? ST_CROUCH : (fwd || back) ? ST_WALK : ST_IDLE;
            if (ns != f->st) start(f, ns);
            if (ns == ST_WALK) f->x += (fwd ? 1.9f : -1.4f) * sp * f->face;
        }
    }
    switch (f->st) {
    case ST_PUNCH: if (f->t >= 12) start(f, ST_IDLE); break;
    case ST_KICK: if (f->t >= 19) start(f, ST_IDLE); break;
    case ST_SLASH: if (f->t >= (f->weapon == W_KATANA ? 27 : 16)) start(f, ST_IDLE); break;
    case ST_SWEEP: if (f->t >= 21) start(f, ST_CROUCH); break;
    case ST_SPECIAL:
        if (f->t == 12) {
            pose_t tp = target_pose(f, false);
            v2 w[J_N];
            world(f, &tp, w, 1);
            if (f->d->look == 2) {
                /* SHOWAIB: the forearm fires out on its piston and the fist lands at range */
                snd_play(90, 40, 260, 1.0f, 0.7f);                 /* the piston kick */
                snd_play(1600, 300, 180, 0.6f, 0.3f);
            } else if (f->d->look == 1) {
                /* HAIDER, the electrical engineer: an instant arc to anyone in front within reach */
                float dx = (o->x - f->x) * f->face, x0, y0, x1, y1;
                hurtbox(o, &x0, &y0, &x1, &y1);
                bool reach = dx > 0 && dx < 190 && o->st != ST_DOWN && o->st != ST_GETUP;
                s_zap.t = 16; s_zap.hit = reach;
                iron_tip(f, w, &s_zap.x0, &s_zap.y0);                 /* the arc leaves the soldering iron's tip */
                s_zap.x1 = reach ? o->x : s_zap.x0 + f->face * 70; s_zap.y1 = reach ? (y0 + y1) * 0.5f : s_zap.y0 + 6;
                snd_play(140, 90, 450, 1.0f, 0.6f);
                snd_play(2600, 900, 220, 0.9f, 0.3f);
                if (reach) {
                    hit(f, o, 110, H_HIGH, false, s_zap.x1, s_zap.y1, true, f->face);
                    if (o->st == ST_HIT) { o->stun = 34; o->zapt = 34; o->vx *= 0.3f; }   /* locked up by the current */
                    else o->zapt = 10;                                                    /* blocked: a jolt */
                }
            } else if (f->d->look != 3) {
                PR[idx] = (proj_t){ true, w[J_HF].x + f->face * 6, w[J_HF].y, f->face, 0 };
                snd_play(600, 150, 350, 0.5f, 0.6f);
            }
        }
        if (f->d->look == 2 && f->t == 13) {               /* the fist arrives */
            float dx = (o->x - f->x) * f->face, x0, y0, x1, y1;
            hurtbox(o, &x0, &y0, &x1, &y1);
            if (dx > 0 && dx < 205 && o->st != ST_DOWN && o->st != ST_GETUP && o->y < 30) {
                hit(f, o, 130, H_HIGH, true, o->x - f->face * 8, (y0 + y1) * 0.5f, true, f->face);
                o->vx = f->face * 7.0f;                    /* sent flying */
                snd_play(70, 30, 380, 1.0f, 0.9f);
            }
        }
        if (f->d->look == 3 && (f->t == 10 || f->t == 14 || f->t == 18)) {
            /* MASH: a three-round burst; each round hits for 30% of a ki blast, +5% for every burst fired this match */
            pose_t tp = target_pose(f, false);
            v2 w[J_N];
            world(f, &tp, w, 1);
            int pct = 30 + 5 * f->blasts;
            if (pct > 100) pct = 100;
            for (int k = 0; k < NBOLT; k++) if (!MB[k].on) {
                float mx, my;
                blaster_muzzle(f, w, &mx, &my);
                MB[k] = (bolt_t){ true, mx, my, f->face, idx, 120 * pct / 100, pct, 0 };
                break;
            }
            snd_play(1400 + 10 * pct, 300, 110, 0.4f, 0.45f);
            if (f->t == 18) f->blasts++;
        }
        if (f->t >= 29) start(f, ST_IDLE);
        break;
    case ST_JUMP:
    case ST_JKICK:
        if (f->st == ST_JUMP && (f->bk || f->bp) && !f->airkick_used) {
            f->bk = f->bp = 0;
            f->airkick_used = true;
            start(f, ST_JKICK);
            snd_play(700, 250, 80, 0.8f, 0.25f);
        }
        f->x += f->vx; f->y += f->vy; f->vy -= 0.5f;
        if (f->y <= 0 && f->vy < 0) { f->y = 0; f->vy = f->vx = 0; start(f, ST_IDLE); }
        break;
    case ST_GUARD:
    case ST_HIT:
        f->x += f->vx; f->vx *= 0.85f;
        if (--f->stun <= 0) start(f, ST_IDLE);
        break;
    case ST_DOWN:
        f->x += f->vx; f->vx *= 0.9f;
        if (f->y > 0 || f->vy > 0) {
            f->y += f->vy; f->vy -= 0.5f;
            if (f->y <= 0) { f->y = 0; f->vy = 0; snd_play(120, 50, 120, 0.8f, 0.5f); }
        }
        if (f->t >= 55 && f->hp > 0) start(f, ST_GETUP);
        break;
    case ST_GETUP: if (f->t >= 11) start(f, ST_IDLE); break;
    default: break;
    }
    if (f->x < 20) f->x = 20;
    if (f->x > SCR_W - 20) f->x = SCR_W - 20;
    if (f->bp) f->bp--;
    if (f->bk) f->bk--;
    if (f->bs) f->bs--;
    if (f->bw) f->bw--;
    if (f->shield_cd > 0) f->shield_cd--;
    if (f->shield > 0) {
        f->shield--;
        float dx = o->x - f->x;
        if (!f->shield_hit && fabsf(dx) < 66 && o->y < 60 && o->st != ST_DOWN && o->st != ST_GETUP && o->hp > 0) {
            int dir = dx >= 0 ? 1 : -1;
            f->shield_hit = true;
            o->hp -= (int)(70 * f->d->power + 0.5f);
            if (o->hp < 0) o->hp = 0;
            start(o, ST_DOWN);
            o->vy = 7.0f; o->vx = dir * 10.0f;            /* launched across the stage */
            sparks(o->x, GROUND - 50 - o->y, f->d->band, 16);
            snd_play(120, 60, 380, 0.9f, 0.8f);
            s_hitstop = 6;
        }
    }
    f->meter += 0.03f;
    if (f->meter > 100) f->meter = 100;
    if (f->zapt > 0) {
        f->zapt--;
        if ((f->zapt & 7) == 0) snd_play(110, 90, 60, 1.0f, 0.25f);         /* buzzing */
    }
}

/* ---------------- CPU ---------------- */
enum { C_IDLE, C_FWD, C_BACK, C_BLOCK, C_CBLOCK, C_CROUCH, C_JUMPF, C_JUMPB };

static void ai_step(fighter_t *me, const fighter_t *op)
{
    const fdef_t *d = me->d;
    me->hl = me->hr = me->hu = me->hd = false;
    float dist = fabsf(op->x - me->x);
    int toward = op->x >= me->x ? 1 : -1;
    if (--AI.think <= 0) {
        AI.think = d->react / 2 + rand() % (d->react + 1);
        int r = rand() % 100;
        if (threatened(me, 0) && r < d->block) {
            AI.cmd = op->st == ST_SWEEP ? C_CBLOCK : C_BLOCK;
            AI.dur = 16;
            if (PR[0].on && dist > 80 && rand() % 100 < 35) { AI.cmd = C_JUMPF; AI.jk = 1; AI.dur = 4; }
        } else if (me->meter >= SPECIAL_COST && !PR[1].on && dist > 110 && r < d->aggr / 2) {
            me->bs = 6; AI.cmd = C_IDLE; AI.dur = 5;
        } else if (dist > 150) {
            AI.cmd = r < 85 ? C_FWD : C_JUMPF; AI.dur = AI.cmd == C_FWD ? 18 : 4; AI.jk = 1;
        } else if (dist > 62) {
            if (r < d->aggr * 55 / 100) { AI.cmd = C_FWD; AI.dur = 10; }
            else if (r < d->aggr * 55 / 100 + 18) { AI.cmd = C_JUMPF; AI.jk = 1; AI.dur = 4; }
            else if (r < 85) { AI.cmd = C_IDLE; AI.dur = 10; }
            else { AI.cmd = C_BACK; AI.dur = 12; }
        } else {
            int q = rand() % 100;
            if (r > d->aggr + 15) { AI.cmd = (rand() & 1) ? C_BACK : C_BLOCK; AI.dur = 14; }
            else if (q < 38) { me->bp = 6; AI.cmd = C_IDLE; AI.dur = 4; }
            else if (q < 66) { me->bk = 6; AI.cmd = C_IDLE; AI.dur = 4; }
            else if (q < 86) { me->bk = 6; AI.cmd = C_CROUCH; AI.dur = 8; }
            else { AI.cmd = C_JUMPB; AI.dur = 4; }
        }
    }
    if (AI.dur > 0) {
        AI.dur--;
        bool *fwd = toward > 0 ? &me->hr : &me->hl, *back = toward > 0 ? &me->hl : &me->hr;
        switch (AI.cmd) {
        case C_FWD: *fwd = true; break;
        case C_BACK: case C_BLOCK: *back = true; break;
        case C_CBLOCK: *back = true; me->hd = true; break;
        case C_CROUCH: me->hd = true; break;
        case C_JUMPF: me->hu = true; *fwd = true; break;
        case C_JUMPB: me->hu = true; *back = true; break;
        default: break;
        }
    }
    if (AI.jk && me->y > 10 && me->vy < 1.5f && dist < 75) { me->bk = 2; AI.jk = 0; }
    if (me->y <= 0 && me->st != ST_JUMP && AI.cmd != C_JUMPF) AI.jk = AI.jk && AI.dur > 0;
}

/* ---------------- player input ---------------- */
#define PAD_X 62
#define PAD_Y 186
#define PAD_R 34
static const int BTN[4][3] = { { 296, 206, 24 }, { 352, 182, 24 }, { 302, 150, 20 }, { 360, 130, 20 } };   /* P, K, SP, W */
static float s_jx, s_jy;
static bool s_jon;

static bool player_input(fighter_t *p)
{
    touch_state_t ts;
    plat_get_touch(&ts);
    bool btn[5] = { 0 };
    p->hl = p->hr = p->hu = p->hd = false;
    s_jon = false; s_jx = s_jy = 0;
    for (int i = 0; i < ts.n; i++) {
        int x = ts.x[i], y = ts.y[i];
        if (x < 150 && y > 110 && !s_jon) {           /* analog stick: anywhere in the corner */
            float dx = (float)(x - PAD_X) / PAD_R, dy = (float)(y - PAD_Y) / PAD_R, l = sqrtf(dx * dx + dy * dy);
            if (l > 1) { dx /= l; dy /= l; }
            s_jx = dx; s_jy = dy; s_jon = true;
            if (dx < -0.35f) p->hl = true;
            if (dx > 0.35f) p->hr = true;
            if (dy < -0.55f) p->hu = true;
            if (dy > 0.55f) p->hd = true;
        }
        for (int b = 0; b < 4; b++) {
            int dx = x - BTN[b][0], dy = y - BTN[b][1], r = BTN[b][2] + 8;
            if (dx * dx + dy * dy < r * r) btn[b] = true;
        }
        if (x >= 176 && x < 224 && y >= 26 && y < 50) btn[4] = true;
    }
    if (btn[0] && !s_prev_btn[0]) p->bp = 10;      /* presses are remembered for 10 frames */
    if (btn[1] && !s_prev_btn[1]) p->bk = 10;
    if (btn[2] && !s_prev_btn[2]) p->bs = 10;
    if (btn[3] && !s_prev_btn[3]) p->bw = 10;
    bool pause = btn[4] && !s_prev_btn[4];
    memcpy(s_prev_btn, btn, sizeof btn);
    return pause;
}

/* ---------------- drawing ---------------- */
static void limb(v2 a, v2 b, float w, uint16_t c)
{
    thick_line(a.x, a.y, b.x, b.y, w, c);
    disc((int)b.x, (int)b.y, (int)(w * 0.5f), c);
}

static void bolt(float x0, float y0, float x1, float y1, float amp, int seed);
static void draw_fighter(const fighter_t *f, float mult)
{
    const fdef_t *d = f->d;
    float s = d->scale * mult;
    v2 w[J_N];
    world(f, &f->pose, w, mult);
    uint16_t gi = d->gi, gib = shade565(gi, 0.7f), skin = d->skin, skinb = shade565(skin, 0.78f);
    uint16_t sleeve = d->sleeves ? gi : skin, sleeveb = d->sleeves ? gib : skinb;
    uint16_t hand = d->gloves ? d->glove : skin, handb = shade565(hand, 0.78f);
    uint16_t leg = d->pants ? d->pants : gi, legb = shade565(leg, 0.7f);
    int fc = f->face;

    if (mult == 1) ellipse_blend((int)f->x, GROUND + 2, (int)(22 * s - f->y * 0.08f), 4, BLACK);
    /* back limbs */
    limb(w[J_HIP], w[J_KB], 8 * s, legb);
    limb(w[J_KB], w[J_FB], 7 * s, legb);
    disc((int)(w[J_FB].x + fc * 2 * s), (int)w[J_FB].y, (int)(3.5f * s), skinb);
    limb(w[J_NECK], w[J_EB], 6 * s, sleeveb);
    limb(w[J_EB], w[J_HB], 5 * s, skinb);
    if (d->look >= 1) limb(w[J_NECK], (v2){ (w[J_NECK].x + w[J_EB].x) / 2, (w[J_NECK].y + w[J_EB].y) / 2 }, 6.6f * s, gib);   /* T-shirt sleeve */
    disc((int)w[J_HB].x, (int)w[J_HB].y, (int)(4.2f * s), handb);
    /* torso + belt */
    thick_line(w[J_HIP].x, w[J_HIP].y, w[J_NECK].x, w[J_NECK].y, 14 * s, gi);
    disc((int)w[J_HIP].x, (int)w[J_HIP].y, (int)(7 * s), gi);
    if (d->sleeves) {   /* open collar */
        v2 c = seg(w[J_NECK], -5 * s, f->pose.a[0]);
        c.x = w[J_NECK].x + (c.x - w[J_NECK].x) * fc;
        tri(w[J_NECK].x - 3 * s, w[J_NECK].y, w[J_NECK].x + 3 * s, w[J_NECK].y, c.x, c.y, skin);
    }
    {
        float ta = f->pose.a[0] * D2R, px = -sinf(ta) * fc, py = cosf(ta);
        v2 b = seg(w[J_HIP], 4 * s, f->pose.a[0]);
        b.x = w[J_HIP].x + (b.x - w[J_HIP].x) * fc;
        thick_line(b.x - px * 7 * s, b.y - py * 7 * s, b.x + px * 7 * s, b.y + py * 7 * s, 3.2f * s, d->belt);
        thick_line(b.x, b.y, b.x - fc * 3 * s, b.y + 7 * s, 2 * s, d->belt);
    }
    /* front leg */
    limb(w[J_HIP], w[J_KF], 8 * s, leg);
    limb(w[J_KF], w[J_FF], 7 * s, leg);
    disc((int)(w[J_FF].x + fc * 2 * s), (int)w[J_FF].y, (int)(3.5f * s), skin);
    /* head */
    v2 h = w[J_HEAD];
    float r = 7 * s;
    if (d->look == 1) {
        /* HAIDER: curly black hair, beard, glasses */
        disc((int)(h.x - fc * 1.5f * s), (int)(h.y - 1.0f * s), (int)r, d->hair);
        static const float CURL[7][2] = { { -0.9f, -0.5f }, { -0.6f, -1.0f }, { -0.1f, -1.2f }, { 0.4f, -1.1f }, { 0.8f, -0.75f }, { -1.1f, 0.1f }, { -0.95f, 0.6f } };
        for (int k = 0; k < 7; k++)
            disc((int)(h.x + fc * CURL[k][0] * r), (int)(h.y + CURL[k][1] * r), (int)(r * 0.42f + 0.5f), k & 1 ? shade565(d->hair, 1.6f) : d->hair);
        disc((int)(h.x + fc * 1.0f * s), (int)(h.y + 0.6f * s), (int)(r * 0.84f), skin);
        disc((int)(h.x + fc * 1.2f * s), (int)(h.y + 3.4f * s), (int)(r * 0.62f), d->hair);           /* beard */
        disc((int)(h.x + fc * 1.6f * s), (int)(h.y + 0.2f * s), (int)(r * 0.5f), skin);
        rect((int)(h.x + fc * 3.6f * s) - 1, (int)(h.y + 3.6f * s), 3, 1, shade565(skin, 0.6f));     /* mouth */
        int gx = (int)(h.x + fc * 3.4f * s), gy = (int)(h.y - 1.2f * s);                       /* glasses */
        rect_outline(gx - 2, gy - 1, 5, 4, RGB(15, 15, 18));
        thick_line(gx - fc * 2, gy, h.x - fc * 2.5f * s, gy - 0.5f * s, 1.0f, RGB(15, 15, 18));
        pset(gx, gy + 1, RGB(255, 255, 255));
    } else if (d->look == 3) {
        /* MASH: short cropped hair, a cyan targeting visor over one eye */
        disc((int)(h.x - fc * 1.2f * s), (int)(h.y - 1.2f * s), (int)r, d->hair);
        disc((int)(h.x + fc * 1.0f * s), (int)(h.y + 0.8f * s), (int)(r * 0.86f), skin);
        thick_line(h.x - fc * 3.0f * s, h.y - r * 0.72f, h.x + fc * 3.4f * s, h.y - r * 0.80f, 2.0f * s, d->hair);   /* flat top */
        thick_line(h.x - fc * 2.2f * s, h.y - 1.6f * s, h.x + fc * 5.0f * s, h.y - 1.0f * s, 1.3f * s, RGB(40, 44, 52));   /* visor band */
        thick_line(h.x + fc * 2.6f * s, h.y - 1.4f * s, h.x + fc * 5.0f * s, h.y - 1.0f * s, 1.5f * s, d->band);         /* lens */
        if ((s_frame & 15) < 3) disc_blend((int)(h.x + fc * 4.2f * s), (int)(h.y - 1.2f * s), (int)(2.4f * s), d->band);
        thick_line(h.x + fc * 1.0f * s, h.y + 4.6f * s, h.x + fc * 3.6f * s, h.y + 4.2f * s, 0.9f * s, shade565(d->hair, 1.3f));  /* stubble */
        rect((int)(h.x + fc * 3.0f * s) - 1, (int)(h.y + 3.2f * s), 3, 1, shade565(skin, 0.6f));
    } else if (d->look == 2) {
        /* SHOWAIB: thick swept-up quiff, trimmed beard and moustache */
        uint16_t hair = d->hair, hl = shade565(d->hair, 1.7f);
        disc((int)(h.x - fc * 1.4f * s), (int)(h.y - 0.6f * s), (int)r, hair);                       /* back of the head */
        disc((int)(h.x + fc * 1.0f * s), (int)(h.y + 0.6f * s), (int)(r * 0.84f), skin);              /* face */
        disc((int)(h.x - fc * 1.0f * s), (int)(h.y - r * 0.75f), (int)(r * 0.62f), hair);              /* the quiff, swept up and back */
        disc((int)(h.x + fc * 1.2f * s), (int)(h.y - r * 0.95f), (int)(r * 0.60f), hair);
        disc((int)(h.x + fc * 3.4f * s), (int)(h.y - r * 0.82f), (int)(r * 0.45f), hair);
        disc((int)(h.x + fc * 0.4f * s), (int)(h.y - r * 1.12f), (int)(r * 0.34f), hl);                /* shine */
        thick_line(h.x - fc * 2.6f * s, h.y - 1.2f * s, h.x - fc * 1.4f * s, h.y + 2.6f * s, 1.6f * s, hair);   /* sideburn */
        /* short beard along the jaw to a goatee, and a moustache */
        uint16_t bd = shade565(hair, 1.15f);
        thick_line(h.x - fc * 1.2f * s, h.y + 2.8f * s, h.x + fc * 2.6f * s, h.y + 5.2f * s, 1.5f * s, bd);
        disc((int)(h.x + fc * 2.9f * s), (int)(h.y + 5.0f * s), (int)(r * 0.26f + 0.5f), bd);
        thick_line(h.x + fc * 2.4f * s, h.y + 2.6f * s, h.x + fc * 4.6f * s, h.y + 2.4f * s, 1.0f * s, bd);
        rect((int)(h.x + fc * 3.4f * s) - 1, (int)(h.y + 3.6f * s), 3, 1, shade565(skin, 0.6f));      /* mouth */
        thick_line(h.x + fc * 2.4f * s, h.y - 2.0f * s, h.x + fc * 4.8f * s, h.y - 2.2f * s, 0.9f * s, hair);   /* brow */
        rect((int)(h.x + fc * 3.6f * s), (int)(h.y - 0.8f * s), (int)(1.4f * s) + 1, (int)(1.2f * s) + 1, BLACK);
    } else {
    disc((int)(h.x - fc * 1.5f * s), (int)(h.y - 1.5f * s), (int)r, d->hair);
    disc((int)(h.x + fc * 1.0f * s), (int)(h.y + 0.6f * s), (int)(r * 0.86f), skin);
    float wave = sinf(s_frame * 0.25f + f->x * 0.1f);
    float bx = h.x - fc * r, by = h.y - r * 0.35f;
    thick_line(bx, by, h.x + fc * r * 0.9f, h.y - r * 0.5f, 2.4f * s, d->band);
    thick_line(bx, by, bx - fc * 10 * s, by + 3 * s + wave * 2 * s, 2 * s, d->band);
    thick_line(bx, by, bx - fc * 8 * s, by + 6 * s - wave * 2 * s, 2 * s, d->band);
    rect((int)(h.x + fc * 3.5f * s), (int)(h.y - 0.5f * s), (int)(1.6f * s) + 1, (int)(1.6f * s) + 1, BLACK);
    }
    /* front arm */
    if (d->look == 2) {
        /* robotic arm: steel upper arm, a telescoping forearm on a piston, a heavy fist */
        uint16_t st = RGB(150, 158, 172), sd = RGB(70, 76, 90), glow = RGB(80, 220, 255);
        limb(w[J_NECK], w[J_EF], 6.2f * s, sd);
        limb(w[J_NECK], w[J_EF], 4.6f * s, st);
        disc((int)w[J_EF].x, (int)w[J_EF].y, (int)(3.2f * s), sd);                                  /* elbow joint */
        float dx = w[J_HF].x - w[J_EF].x, dy = w[J_HF].y - w[J_EF].y, l = sqrtf(dx * dx + dy * dy) + 0.01f;
        dx /= l; dy /= l;
        float ext = arm_ext(f) * mult;
        float tx = w[J_HF].x + dx * ext, ty = w[J_HF].y + dy * ext;
        int segs = ext > 4 ? 4 : 1;
        for (int k = 0; k < segs; k++) {                                                             /* nested sleeves */
            float a0 = (float)k / segs, a1 = (float)(k + 1) / segs, wd = (5.0f - k * 0.7f) * s;
            float x0 = w[J_EF].x + (tx - w[J_EF].x) * a0, y0 = w[J_EF].y + (ty - w[J_EF].y) * a0;
            float x1 = w[J_EF].x + (tx - w[J_EF].x) * a1, y1 = w[J_EF].y + (ty - w[J_EF].y) * a1;
            thick_line(x0, y0, x1, y1, wd + 1.2f * s, sd);
            thick_line(x0, y0, x1, y1, wd, st);
            disc((int)x1, (int)y1, (int)(wd * 0.55f), sd);
        }
        thick_line(w[J_EF].x, w[J_EF].y, tx, ty, 0.9f * s, glow);                                  /* power line */
        if (ext > 4) {                                                                               /* exhaust at the elbow, streaks behind the fist */
            for (int k = 0; k < 3; k++) disc_blend((int)(w[J_EF].x - dx * (4 + k * 4) * s), (int)(w[J_EF].y - dy * (4 + k * 4) * s - k * 2), (int)((3 + k) * s), RGB(200, 200, 210));
            for (int k = 1; k <= 3; k++) line((int)(tx - dx * k * 7), (int)(ty - dy * k * 7 - 3), (int)(tx - dx * (k * 7 + 10)), (int)(ty - dy * (k * 7 + 10) - 3), RGB(255, 220, 160));
        }
        disc((int)tx, (int)ty, (int)(5.6f * s), sd);                                                 /* fist */
        disc((int)tx, (int)ty, (int)(4.8f * s), st);
        thick_line(tx + fc * 1.5f * s, ty - 3 * s, tx + fc * 1.5f * s, ty + 3 * s, 0.8f * s, sd);    /* knuckle plate */
        disc((int)(tx - fc * 1.2f * s), (int)(ty - 1.2f * s), (int)(1.2f * s), glow);
        if ((f->st == ST_SPECIAL && f->t < 10) && (s_frame & 2)) disc_blend((int)tx, (int)ty, (int)(8 * s), glow);   /* charging */
    } else {
        limb(w[J_NECK], w[J_EF], 6 * s, sleeve);
        limb(w[J_EF], w[J_HF], 5 * s, skin);
    }
    if (d->look == 1) limb(w[J_NECK], (v2){ (w[J_NECK].x + w[J_EF].x) / 2, (w[J_NECK].y + w[J_EF].y) / 2 }, 6.6f * s, gi);
    if (f->weapon) {
        /* the blade continues the forearm */
        float dx = w[J_HF].x - w[J_EF].x, dy = w[J_HF].y - w[J_EF].y, l = sqrtf(dx * dx + dy * dy);
        if (l > 0.1f) {
            dx /= l; dy /= l;
            float L = (f->weapon == W_KATANA ? 34 : 16) * s;
            float hx = w[J_HF].x + dx * 3 * s, hy = w[J_HF].y + dy * 3 * s;
            thick_line(w[J_HF].x - dx * 3 * s, w[J_HF].y - dy * 3 * s, hx, hy, 2.6f * s, f->weapon == W_KATANA ? RGB(30, 30, 40) : RGB(90, 60, 30));
            if (f->weapon == W_KATANA) thick_line(hx - dy * 3 * s, hy + dx * 3 * s, hx + dy * 3 * s, hy - dx * 3 * s, 1.6f * s, RGB(200, 170, 60));
            thick_line(hx, hy, hx + dx * L, hy + dy * L, 1.8f * s, RGB(220, 225, 235));
            thick_line(hx, hy, hx + dx * L * 0.95f, hy + dy * L * 0.95f, 0.8f, WHITE);
            if (f->st == ST_SLASH && f->t > 3 && f->t < 16)
                for (int k = 1; k <= 3; k++)
                    disc_blend((int)(hx + dx * L * 0.8f + f->face * k * 4), (int)(hy + dy * L * 0.8f - k * 3), 3, RGB(200, 230, 255));
        }
    }
    if (d->look != 2) disc((int)w[J_HF].x, (int)w[J_HF].y, (int)(4.4f * s), hand);
    if (d->look == 3) {
        /* MASH's energy blaster: a chunky pistol along the forearm with a glowing coil */
        float gx, gy, dx = w[J_HF].x - w[J_EF].x, dy = w[J_HF].y - w[J_EF].y, l = sqrtf(dx * dx + dy * dy) + 0.01f;
        dx /= l; dy /= l;
        blaster_muzzle(f, w, &gx, &gy);
        float bx = w[J_HF].x - dx * 2 * s, by = w[J_HF].y - dy * 2 * s;
        thick_line(bx, by, gx, gy, 4.2f * s, RGB(36, 40, 48));                                         /* body */
        thick_line(bx + dx * 2 * s, by + dy * 2 * s, gx - dx * 3 * s, gy - dy * 3 * s, 2.0f * s, RGB(90, 96, 110));
        thick_line(w[J_HF].x, w[J_HF].y, w[J_HF].x - dy * fc * 4 * s * -1, w[J_HF].y + 4 * s, 2.2f * s, RGB(36, 40, 48));   /* grip */
        uint16_t coil = (s_frame & 4) ? d->band : shade565(d->band, 0.6f);
        for (int k = 0; k < 3; k++) {
            float a = 0.35f + k * 0.15f;
            disc((int)(bx + (gx - bx) * a), (int)(by + (gy - by) * a), (int)(1.6f * s), coil);
        }
        disc((int)gx, (int)gy, (int)(1.8f * s), d->band);
        if (f->st == ST_SPECIAL && f->t < 10 && (s_frame & 2)) disc_blend((int)gx, (int)gy, (int)(6 * s), d->band);   /* charging */
        disc((int)w[J_HF].x, (int)w[J_HF].y, (int)(3.4f * s), hand);                                 /* fingers on the grip */
    }
    if (iron_out(f)) {
        /* out of the pocket (t 2-8), then gripped like a pen with the hot tip forward */
        float k = f->t >= 9 ? 1 : (f->t - 2) / 7.0f;
        k = k * k * (3 - 2 * k);
        float px = w[J_HIP].x + fc * 5 * s, py = w[J_HIP].y + 4 * s;              /* trouser pocket */
        float tx, ty;
        iron_tip(f, w, &tx, &ty);
        float hx = px + (w[J_HF].x - px) * k, hy = py + (w[J_HF].y - py) * k;
        float ex = px + (tx - px) * k + (1 - k) * fc * 2, ey = py + (ty - py) * k - (1 - k) * 12 * s;   /* tip end */
        float dx = ex - hx, dy = ey - hy, l = sqrtf(dx * dx + dy * dy) + 0.01f;
        dx /= l; dy /= l;
        /* cord from the back of the handle, sagging down to the pocket */
        float bx = hx - dx * 5 * s, by = hy - dy * 5 * s;
        for (int q = 0; q < 6; q++) {
            float a = q / 6.0f, b2 = (q + 1) / 6.0f;
            float x0 = bx + (px - bx) * a, y0 = by + (py - by) * a + sinf(a * 3.1416f) * 7 * s;
            float x1 = bx + (px - bx) * b2, y1 = by + (py - by) * b2 + sinf(b2 * 3.1416f) * 7 * s;
            line((int)x0, (int)y0, (int)x1, (int)y1, RGB(30, 30, 34));
        }
        thick_line(bx, by, hx + dx * 4 * s, hy + dy * 4 * s, 3.0f * s, RGB(40, 90, 200));               /* grip */
        thick_line(hx + dx * 1 * s, hy + dy * 1 * s, hx + dx * 3 * s, hy + dy * 3 * s, 3.2f * s, RGB(250, 200, 40));
        thick_line(hx + dx * 4 * s, hy + dy * 4 * s, ex - dx * 2 * s, ey - dy * 2 * s, 1.3f * s, RGB(190, 195, 205));   /* shaft */
        uint16_t hot = (s_frame & 4) ? RGB(255, 140, 40) : RGB(255, 90, 30);
        thick_line(ex - dx * 2 * s, ey - dy * 2 * s, ex, ey, 1.0f * s, hot);                           /* glowing tip */
        if (k >= 1) {
            disc_blend((int)ex, (int)ey, (int)(3 * s), RGB(255, 150, 60));
            if ((s_frame & 7) == 0) for (int q = 0; q < 2; q++) disc_blend((int)(ex + q * 2), (int)(ey - 4 - q * 4 - (s_frame % 8)), 2, RGB(190, 190, 200));   /* solder smoke */
        }
        disc((int)hx, (int)hy, (int)(4.2f * s), hand);                                                  /* fingers over the grip */
    }
    if (d->look == 1 && f->st == ST_SPECIAL && f->t >= 9 && f->t < 13) {          /* charging: sparks crawl from the iron's tip */
        float tx, ty;
        iron_tip(f, w, &tx, &ty);
        for (int k = 0; k < 3; k++) {
            float a = (s_frame * 1.7f + k * 2.1f), rr = (6 + (k * 3 + s_frame) % 5) * s;
            bolt(tx, ty, tx + cosf(a) * rr, ty + sinf(a) * rr, 2, s_frame + k);
        }
    }
    if (f->shield > 0) {                                             /* MASH's energy shield */
        float cx = (w[J_NECK].x + w[J_HIP].x) * 0.5f, cy = (w[J_NECK].y + w[J_HIP].y) * 0.5f + 2 * s;
        float k = f->shield > SHIELD_FRAMES - 6 ? (SHIELD_FRAMES - f->shield) / 6.0f : f->shield < 8 ? f->shield / 8.0f : 1;
        int r = (int)((26 + 2 * sinf(s_frame * 0.5f)) * s * k) + 1;
        disc_blend((int)cx, (int)cy, r, d->band);
        ring((int)cx, (int)cy, r, WHITE);
        ring((int)cx, (int)cy, r - 2, d->band);
        for (int q = 0; q < 6; q++) {                                 /* hex glints */
            float a = q * 1.047f + s_frame * 0.05f;
            disc((int)(cx + cosf(a) * r * 0.7f), (int)(cy + sinf(a) * r * 0.7f), 1, WHITE);
        }
    }
    if (f->zapt > 0) {                                               /* electrocuted: arcs jump between the joints */
        static const uint8_t PAIRS[6][2] = { { J_HEAD, J_HF }, { J_NECK, J_HB }, { J_HIP, J_FF }, { J_HIP, J_FB }, { J_NECK, J_KF }, { J_HEAD, J_HIP } };
        for (int k = 0; k < 3; k++) {
            int q = (s_frame / 2 + k * 2) % 6;
            bolt(w[PAIRS[q][0]].x, w[PAIRS[q][0]].y, w[PAIRS[q][1]].x, w[PAIRS[q][1]].y, 5, s_frame + k * 13);
        }
        if ((s_frame >> 1) & 1) ellipse_blend((int)w[J_NECK].x, (int)((w[J_NECK].y + w[J_HIP].y) / 2), (int)(16 * s), (int)(26 * s), RGB(120, 190, 255));
    }
}

/* a jagged lightning bolt between two points: a wide blue glow, then a white-hot core */
static void bolt(float x0, float y0, float x1, float y1, float amp, int seed)
{
    unsigned r = (unsigned)seed * 2654435761u;
    float px = x0, py = y0, dx = x1 - x0, dy = y1 - y0, l = sqrtf(dx * dx + dy * dy) + 0.01f;
    float nx = -dy / l, ny = dx / l;
    int n = 3 + (int)(l / 14);
    for (int k = 1; k <= n; k++) {
        r = r * 1103515245u + 12345u;
        float t = (float)k / n, o = k == n ? 0 : ((int)((r >> 16) % 200) - 100) / 100.0f * amp;
        float qx = x0 + dx * t + nx * o, qy = y0 + dy * t + ny * o;
        thick_line(px, py, qx, qy, 4.0f, RGB(40, 110, 255));
        thick_line(px, py, qx, qy, 2.0f, RGB(150, 210, 255));
        line((int)px, (int)py, (int)qx, (int)qy, WHITE);
        if (((r >> 8) & 7) == 0) {                                  /* a little fork */
            float fx = qx + nx * amp * 0.8f + dx / l * 8, fy = qy + ny * amp * 0.8f + dy / l * 8;
            line((int)qx, (int)qy, (int)fx, (int)fy, RGB(150, 210, 255));
        }
        px = qx; py = qy;
    }
}

static void draw_effects(void)
{
    if (s_zap.t > 0) {
        int seed = s_frame / 2;
        float amp = 4 + s_zap.t * 0.5f;
        bolt(s_zap.x0, s_zap.y0, s_zap.x1, s_zap.y1, amp, seed);
        if (s_zap.t > 8) bolt(s_zap.x0, s_zap.y0, s_zap.x1, s_zap.y1, amp * 1.4f, seed + 7);
        disc_blend((int)s_zap.x0, (int)s_zap.y0, 7, RGB(120, 190, 255));
        disc((int)s_zap.x0, (int)s_zap.y0, 3, WHITE);
        if (s_zap.hit) { disc_blend((int)s_zap.x1, (int)s_zap.y1, 10, RGB(120, 190, 255)); disc((int)s_zap.x1, (int)s_zap.y1, 4, WHITE); }
    }
    for (int k = 0; k < NBOLT; k++) {
        const bolt_t *b = &MB[k];
        if (!b->on) continue;
        uint16_t c = F[b->own].d->band;
        float g = 1 + (b->pct - 30) / 70.0f;                        /* the bursts grow as they get stronger */
        thick_line(b->x - b->dir * 16 * g, b->y, b->x, b->y, 3.5f * g, shade565(c, 0.55f));
        thick_line(b->x - b->dir * 12 * g, b->y, b->x, b->y, 2.2f * g, c);
        disc_blend((int)b->x, (int)b->y, (int)(6 * g), c);
        thick_line(b->x - b->dir * 8 * g, b->y, b->x, b->y, 1.0f * g, WHITE);
    }
    for (int i = 0; i < 2; i++) {
        if (!PR[i].on) continue;
        uint16_t c = F[i].d->band;
        int x = (int)PR[i].x, y = (int)PR[i].y;
        float pulse = 1 + 0.15f * sinf(PR[i].t * 0.6f);
        for (int k = 1; k <= 3; k++) disc_blend(x - PR[i].dir * k * 7, y, (int)(9 - k * 2), c);
        disc_blend(x, y, (int)(14 * pulse), c);
        disc(x, y, (int)(9 * pulse), c);
        disc(x, y, 5, WHITE);
    }
    for (int i = 0; i < 64; i++) {
        spark_t *p = &SP[i];
        if (p->life <= 0) continue;
        line((int)p->x, (int)p->y, (int)(p->x - p->vx * 2), (int)(p->y - p->vy * 2), p->c);
    }
    if (s_star.life > 0) {
        float r = 6 + (8 - s_star.life) * 2.0f;
        for (int k = 0; k < 4; k++) {
            float a = k * 0.785f + s_star.life * 0.2f;
            thick_line(s_star.x - cosf(a) * r, s_star.y - sinf(a) * r, s_star.x + cosf(a) * r, s_star.y + sinf(a) * r,
                       k & 1 ? 2 : 3, k & 1 ? RGB(255, 200, 60) : WHITE);
        }
    }
}

static void health_bar(int x, int hp, int maxhp, float lag, bool mirror)
{
    const int y = 8, w = 170, h = 8;
    rect_dark(x - 1, y - 1, w + 2, h + 2, 200);
    int lw = (int)(w * lag / maxhp), hw = w * hp / maxhp;
    uint16_t c = hp * 4 < maxhp ? RGB(240, 70, 50) : RGB(250, 215, 50);
    if (mirror) {
        rect(x + w - lw, y, lw, h, RGB(200, 40, 30));
        rect(x + w - hw, y, hw, h, c);
    } else {
        rect(x, y, lw, h, RGB(200, 40, 30));
        rect(x, y, hw, h, c);
    }
    rect(mirror ? x + w - hw : x, y, hw, 1, RGB(255, 250, 190));
}

static void hud(int timer)
{
    health_bar(10, F[0].hp, F[0].maxhp, F[0].lag, false);
    health_bar(220, F[1].hp, F[1].maxhp, F[1].lag, true);
    char hb[16];
    snprintf(hb, sizeof hb, "%d", F[0].hp);
    text(12, 9, hb, 1, BLACK);
    snprintf(hb, sizeof hb, "%d", F[1].hp);
    text(388 - text_width(hb, 1), 9, hb, 1, BLACK);
    text_shadow(10, 23, F[0].d->name, 1, WHITE);
    int nw = text_width(F[1].d->name, 1);
    text_shadow(390 - nw, 23, F[1].d->name, 1, WHITE);
    for (int i = 0; i < 2; i++) {
        disc(10 + text_width(F[0].d->name, 1) + 10 + i * 10, 26, 3, i < F[0].wins ? RGB(255, 210, 40) : RGB(50, 50, 60));
        disc(390 - nw - 10 - i * 10, 26, 3, i < F[1].wins ? RGB(255, 210, 40) : RGB(50, 50, 60));
    }
    for (int i = 0; i < 2; i++) {
        int x = i ? 300 : 10, mw = (int)(90 * F[i].meter / 100);
        rect(x, 36, 90, 4, RGB(20, 20, 40));
        uint16_t c = F[i].meter >= SPECIAL_COST ? (((s_frame / 8) & 1) ? RGB(120, 220, 255) : RGB(60, 160, 255)) : RGB(60, 90, 160);
        if (i) rect(x + 90 - mw, 36, mw, 4, c); else rect(x, 36, mw, 4, c);
    }
    rect_dark(182, 3, 36, 22, 160);
    char buf[16];
    sprintf(buf, "%02d", timer);
    text_center(200, 7, buf, 2, timer <= 10 ? RGB(255, 80, 60) : WHITE);
}

static void draw_controls(const fighter_t *p)
{
    disc_blend(PAD_X, PAD_Y, PAD_R + 6, BLACK);
    ring(PAD_X, PAD_Y, PAD_R + 6, RGB(220, 220, 235));
    for (int a = 0; a < 4; a++) {
        float ang = a * 1.5708f;
        disc_f(PAD_X + cosf(ang) * (PAD_R - 2), PAD_Y + sinf(ang) * (PAD_R - 2), 1.3f, RGB(200, 200, 215));
    }
    float kx = PAD_X + s_jx * PAD_R * 0.8f, ky = PAD_Y + s_jy * PAD_R * 0.8f;
    disc_f(kx, ky, 15, s_jon ? WHITE : RGB(200, 200, 212));
    disc_f(kx, ky, 11, s_jon ? RGB(255, 220, 80) : RGB(160, 160, 175));
    static const char *lbl[4] = { "P", "K", "SP", "W" };
    static const uint16_t col[4] = { RGB(220, 60, 60), RGB(60, 140, 230), RGB(80, 200, 255), RGB(200, 200, 210) };
    for (int b = 0; b < 4; b++) {
        bool mash = p->d->look == 3;
        if (b == 3 && !p->weapon && !mash) continue;
        bool ready = b == 2 ? p->meter >= SPECIAL_COST : b == 3 && mash ? p->shield_cd == 0 : true;
        bool held = s_prev_btn[b];
        disc_blend(BTN[b][0], BTN[b][1], BTN[b][2], ready ? col[b] : RGB(80, 80, 90));
        if (held) disc_blend(BTN[b][0], BTN[b][1], BTN[b][2] - 4, WHITE);
        ring(BTN[b][0], BTN[b][1], BTN[b][2], ready ? WHITE : RGB(120, 120, 130));
        text_center(BTN[b][0], BTN[b][1] - (b < 2 ? 7 : 3), b == 3 && mash ? "SH" : lbl[b], b < 2 ? 2 : 1, WHITE);
        if (b == 3 && mash) {
            char cd[16];
            if (p->shield_cd > 0) snprintf(cd, sizeof cd, "%d", p->shield_cd / 60 + 1); else strcpy(cd, "GO");
            text_center(BTN[b][0], BTN[b][1] + 6, cd, 1, RGB(255, 220, 120));
        } else if (b == 3) text_center(BTN[b][0], BTN[b][1] + 6, p->weapon == W_KATANA ? "200" : "120", 1, RGB(255, 220, 120));
    }
    rect_blend(186, 30, 28, 16, RGB(30, 30, 50));
    rect(195, 34, 3, 9, WHITE);
    rect(202, 34, 3, 9, WHITE);
}

/* ---------------- stages ---------------- */
static void floor_grad(int y0, uint16_t c0, uint16_t c1)
{
    for (int y = y0; y < SCR_H; y++) hspan(y, 0, SCR_W, lerp565(c0, c1, (float)(y - y0) / (SCR_H - y0)));
}

static void build_stage(int st)
{
    uint16_t *save = g_scr;
    g_scr = s_bg;
    srand(1234 + st);
    switch (st) {
    case 0: /* dojo */
        for (int y = 0; y < 150; y++) hspan(y, 0, SCR_W, lerp565(RGB(225, 205, 165), RGB(200, 175, 130), y / 150.0f));
        for (int x = 0; x < SCR_W; x += 50) {
            for (int k = 1; k < 4; k++) rect(x + k * 12, 20, 1, 130, RGB(150, 120, 80));
            for (int k = 1; k < 6; k++) rect(x, 20 + k * 22, 50, 1, RGB(150, 120, 80));
            rect(x, 0, 6, 150, RGB(90, 55, 30));
        }
        rect(0, 0, SCR_W, 20, RGB(90, 55, 30));
        rect(0, 140, SCR_W, 10, RGB(80, 45, 25));
        for (int i = 0; i < 2; i++) {               /* hanging banners */
            int bx = i ? 280 : 90;
            rect(bx, 24, 30, 80, RGB(170, 30, 30));
            disc(bx + 15, 52, 10, RGB(240, 230, 210));          /* fist emblem */
            disc(bx + 15, 52, 6, RGB(170, 30, 30));
            for (int k = 0; k < 4; k++) rect(bx + 8 + k * 4, 72, 3, 8, RGB(240, 230, 210));
            rect(bx + 8, 80, 15, 10, RGB(240, 230, 210));
        }
        floor_grad(150, RGB(150, 95, 50), RGB(190, 130, 70));
        for (int y = 156; y < SCR_H; y += 6 + (y - 150) / 8) hspan(y, 0, SCR_W, RGB(120, 75, 40));
        for (int i = -10; i <= 10; i++) line(200 + i * 30, 150, 200 + i * 70, 240, RGB(135, 85, 45));
        break;
    case 1: /* harbor at sunset */
        for (int y = 0; y < 118; y++) hspan(y, 0, SCR_W, lerp565(RGB(80, 40, 110), RGB(250, 150, 60), y / 118.0f));
        disc(300, 100, 26, RGB(255, 220, 120));
        for (int y = 118; y < 150; y++) hspan(y, 0, SCR_W, lerp565(RGB(40, 50, 100), RGB(20, 30, 70), (y - 118) / 32.0f));
        for (int y = 120; y < 150; y += 3) hspan(y, 280 - (y - 118), 320 + (y - 118), RGB(240, 160, 80));
        thick_line(40, 120, 70, 30, 4, RGB(30, 20, 40));      /* cranes */
        thick_line(60, 40, 150, 40, 3, RGB(30, 20, 40));
        line(140, 40, 140, 80, RGB(30, 20, 40));
        thick_line(350, 120, 330, 50, 4, RGB(30, 20, 40));
        thick_line(330, 55, 250, 55, 3, RGB(30, 20, 40));
        for (int i = 0; i < 6; i++) {
            int cx = 20 + i * 70 + rand() % 20, h = 16 + rand() % 14;
            uint16_t c = i & 1 ? RGB(150, 80, 40) : RGB(60, 110, 140);
            rect(cx, 150 - h, 34, h, c);
            rect_outline(cx, 150 - h, 34, h, shade565(c, 0.6f));
        }
        floor_grad(150, RGB(110, 105, 110), RGB(150, 140, 135));
        for (int i = -8; i <= 8; i++) line(200 + i * 40, 150, 200 + i * 90, 240, RGB(95, 90, 95));
        hspan(175, 0, SCR_W, RGB(95, 90, 95));
        hspan(205, 0, SCR_W, RGB(95, 90, 95));
        break;
    case 2: /* night market */
        for (int y = 0; y < 150; y++) hspan(y, 0, SCR_W, lerp565(RGB(8, 8, 30), RGB(40, 20, 60), y / 150.0f));
        for (int x = 0; x < SCR_W;) {
            int w = 40 + rand() % 40, h = 60 + rand() % 70;
            rect(x, 150 - h, w, h, RGB(20, 18, 35));
            for (int wy = 150 - h + 6; wy < 140; wy += 10)
                for (int wx = x + 4; wx < x + w - 6; wx += 9)
                    if (rand() % 3 == 0) rect(wx, wy, 5, 5, RGB(230, 200, 110));
            if (rand() % 2) {
                uint16_t nc = rand() % 2 ? RGB(255, 60, 160) : RGB(60, 230, 255);
                rect_outline(x + 6, 150 - h + 10, w - 12, 14, nc);
                rect_outline(x + 7, 150 - h + 11, w - 14, 12, nc);
            }
            x += w + 2;
        }
        for (int x = 0; x < SCR_W; x += 4) {          /* lantern string */
            int y = 60 + (int)(14 * sinf((x % 200) * 3.14159f / 200));
            pset(x, y, RGB(80, 70, 60));
            if (x % 40 == 20) { disc(x, y + 6, 5, RGB(230, 50, 40)); rect(x - 1, y + 11, 2, 3, RGB(255, 200, 60)); }
        }
        floor_grad(150, RGB(35, 32, 45), RGB(55, 50, 65));
        for (int i = 0; i < 6; i++) ellipse_blend(30 + rand() % 340, 170 + rand() % 60, 20 + rand() % 20, 3, rand() % 2 ? RGB(255, 60, 160) : RGB(60, 230, 255));
        break;
    default: /* mountain temple */
        for (int y = 0; y < 150; y++) hspan(y, 0, SCR_W, lerp565(RGB(40, 30, 90), RGB(230, 120, 90), y / 150.0f));
        disc(80, 45, 16, RGB(250, 245, 220));
        for (int x = 0; x < SCR_W; x++) {
            int h1 = (int)(60 + 30 * sinf(x * 0.012f) + 12 * sinf(x * 0.05f));
            for (int y = 150 - h1; y < 150; y++) g_scr[y * SCR_W + x] = RGB(70, 50, 90);
            int h2 = (int)(30 + 12 * sinf(x * 0.02f + 2) + 6 * sinf(x * 0.09f));
            for (int y = 150 - h2; y < 150; y++) g_scr[y * SCR_W + x] = RGB(45, 35, 60);
        }
        rect(150, 60, 10, 90, RGB(190, 30, 30));      /* gate */
        rect(240, 60, 10, 90, RGB(190, 30, 30));
        rect(130, 52, 140, 9, RGB(190, 30, 30));
        rect(126, 48, 148, 5, RGB(40, 20, 20));
        rect(145, 74, 110, 6, RGB(190, 30, 30));
        floor_grad(150, RGB(120, 115, 120), RGB(160, 150, 150));
        for (int y = 150, k = 0; y < SCR_H; y += 8 + k * 2, k++) hspan(y, 0, SCR_W, RGB(100, 95, 105));
        for (int i = -10; i <= 10; i++) line(200 + i * 25, 150, 200 + i * 60, 240, RGB(100, 95, 105));
        break;
    }
    srand(plat_ms());
    g_scr = save;
}

/* ---------------- match ---------------- */
enum { PH_INTRO, PH_FIGHT, PH_KO, PH_DONE };

static void reset_fighter(fighter_t *f, const fdef_t *d, float x, int face)
{
    int wins = f->wins, blasts = f->blasts;
    float meter = f->meter;
    memset(f, 0, sizeof *f);
    f->d = d; f->x = x; f->face = face;
    f->maxhp = MAXHP + (d == &s_player ? 100 * BS.hp : 0);
    f->hp = f->maxhp; f->lag = (float)f->maxhp;
    f->weapon = d == &s_player && d->look != 1 && d->look != 3 ? BS.equip : W_NONE;   /* HAIDER bare-handed, MASH has his blaster */
    f->wins = wins; f->meter = meter; f->blasts = blasts;
    f->pose = P_IDLE;
}

static int pause_menu(void)
{
    uint16_t *snap = malloc(SCR_W * SCR_H * 2);
    if (snap) memcpy(snap, g_scr, SCR_W * SCR_H * 2);
    while (true) {
        input_update();
        if (snap) blit(snap);
        rect_dark(0, 0, SCR_W, SCR_H, 140);
        text_center(SCR_W / 2, 50, "PAUSED", 4, WHITE);
        round_rect(130, 110, 140, 32, 8, RGB(60, 140, 70));
        text_center(200, 121, "RESUME", 2, WHITE);
        round_rect(130, 156, 140, 32, 8, RGB(190, 60, 60));
        text_center(200, 167, "QUIT", 2, WHITE);
        plat_present();
        if (tap_in(130, 110, 140, 32)) { free(snap); return 0; }
        if (tap_in(130, 156, 140, 32)) { free(snap); return -1; }
    }
}

static void step(int *phase, int *pt, int *timer, int *tick, int *ko_kind)
{
    s_frame++;
    for (int i = 0; i < 64; i++) if (SP[i].life > 0) { SP[i].x += SP[i].vx; SP[i].y += SP[i].vy; SP[i].vy += 0.15f; SP[i].life--; }
    if (s_star.life > 0) s_star.life--;
    if (s_zap.t > 0) s_zap.t--;
    for (int i = 0; i < 2; i++) {
        F[i].lag -= 5.0f;
        if (F[i].lag < F[i].hp) F[i].lag = F[i].hp;
    }
    if (s_hitstop > 0) { s_hitstop--; return; }
    (*pt)++;
    if (*phase == PH_INTRO) {
        if (*pt == 1) snd_play(660, 660, 150, 0, 0.5f);
        if (*pt == 60) snd_play(880, 1320, 250, 0, 0.6f);
        if (*pt >= 95) { *phase = PH_FIGHT; *pt = 0; }
    }
    if (*phase != PH_FIGHT) {     /* no control outside the fight */
        for (int i = 0; i < 2; i++) { F[i].hl = F[i].hr = F[i].hu = F[i].hd = false; F[i].bp = F[i].bk = F[i].bs = F[i].bw = 0; }
        if (*phase == PH_KO && *pt < 50 && (*pt & 1)) return;    /* slow motion */
    } else {
        ai_step(&F[1], &F[0]);
        if (++(*tick) % 60 == 0 && *timer > 0) (*timer)--;
    }
    fighter_step(&F[0], &F[1], 0);
    fighter_step(&F[1], &F[0], 1);
    /* poses follow their targets at a fixed 60 Hz: attacks are keyframed, so follow them closely */
    for (int i = 0; i < 2; i++) {
        bool guard = (F[i].st <= ST_CROUCH) && holding_back(&F[i]) && threatened(&F[i], 1 - i);
        pose_t tp = target_pose(&F[i], guard);
        float k = (F[i].st >= ST_PUNCH && F[i].st <= ST_SLASH) ? 0.7f : F[i].st == ST_HIT ? 0.55f : 0.3f;
        for (int j = 0; j < 9; j++) F[i].pose.a[j] += (tp.a[j] - F[i].pose.a[j]) * k;
    }

    /* keep the bodies apart */
    float mind = 14 * (F[0].d->scale + F[1].d->scale), dx = F[1].x - F[0].x;
    if (fabsf(dx) < mind && fabsf(F[0].y - F[1].y) < 45 && F[0].st != ST_DOWN && F[1].st != ST_DOWN) {
        float push = (mind - fabsf(dx)) / 2;
        int sgn = dx > 0 ? 1 : dx < 0 ? -1 : F[0].face;
        F[0].x -= sgn * push;
        F[1].x += sgn * push;
        for (int i = 0; i < 2; i++) {
            if (F[i].x < 20) { F[1 - i].x += 20 - F[i].x; F[i].x = 20; }
            if (F[i].x > SCR_W - 20) { F[1 - i].x -= F[i].x - (SCR_W - 20); F[i].x = SCR_W - 20; }
        }
    }

    /* attacks */
    for (int i = 0; i < 2; i++) {
        fighter_t *a = &F[i], *d = &F[1 - i];
        v2 pt2;
        int dmg, h;
        bool kn;
        if (a->hit_done || !attack_point(a, &pt2, &dmg, &h, &kn)) continue;
        float x0, y0, x1, y1;
        hurtbox(d, &x0, &y0, &x1, &y1);
        if (pt2.x >= x0 - 3 && pt2.x <= x1 + 3 && pt2.y >= y0 && pt2.y <= y1 + 2) {
            a->hit_done = true;
            hit(a, d, dmg, h, kn, pt2.x, pt2.y, false, a->face);
        }
    }
    for (int k = 0; k < NBOLT; k++) {
        bolt_t *b = &MB[k];
        if (!b->on) continue;
        b->x += 7.5f * b->dir;
        b->t++;
        fighter_t *tg = &F[1 - b->own];
        float x0, y0, x1, y1;
        hurtbox(tg, &x0, &y0, &x1, &y1);
        if (b->x >= x0 - 5 && b->x <= x1 + 5 && b->y >= y0 && b->y <= y1) {
            b->on = false;
            hit(&F[b->own], tg, b->dmg, H_HIGH, false, b->x, b->y, true, b->dir);
            sparks(b->x, b->y, F[b->own].d->band, 6 + b->pct / 10);
        }
        if (b->x < -20 || b->x > SCR_W + 20) b->on = false;
    }
    for (int i = 0; i < 2; i++) {
        proj_t *p = &PR[i];
        if (!p->on) continue;
        p->x += 4.5f * p->dir;
        p->t++;
        float x0, y0, x1, y1;
        hurtbox(&F[1 - i], &x0, &y0, &x1, &y1);
        if (p->x >= x0 - 6 && p->x <= x1 + 6 && p->y >= y0 && p->y <= y1) {
            p->on = false;
            hit(&F[i], &F[1 - i], 120, H_HIGH, false, p->x, p->y, true, p->dir);
        }
        if (p->x < -20 || p->x > SCR_W + 20) p->on = false;
    }
    if (PR[0].on && PR[1].on && fabsf(PR[0].x - PR[1].x) < 14) {
        sparks((PR[0].x + PR[1].x) / 2, PR[0].y, RGB(200, 230, 255), 14);
        PR[0].on = PR[1].on = false;
        snd_play(500, 100, 200, 0.7f, 0.6f);
    }
    for (int i = 0; i < 2; i++) if (F[i].meter > 100) F[i].meter = 100;

    if (*phase == PH_FIGHT && (F[0].hp <= 0 || F[1].hp <= 0 || *timer == 0)) {
        *phase = PH_KO;
        *pt = 0;
        *ko_kind = *timer == 0 && F[0].hp > 0 && F[1].hp > 0 ? 1 : (F[0].hp <= 0 && F[1].hp <= 0 ? 2 : 0);
        if (*ko_kind == 1) snd_play(500, 300, 500, 0, 0.6f);
        else snd_play(400, 40, 900, 0.5f, 0.9f);
        PR[0].on = PR[1].on = false;
        for (int k = 0; k < NBOLT; k++) MB[k].on = false;
    }
    if (*phase == PH_KO) {
        if (*pt == 90) {
            int w = F[0].hp > F[1].hp ? 0 : F[1].hp > F[0].hp ? 1 : -1;
            for (int i = 0; i < 2; i++) {
                if (F[i].st == ST_DOWN) continue;
                if (i == w) start(&F[i], ST_WIN);
                else { start(&F[i], ST_LOSE); }
            }
            if (w == 0) snd_play(520, 1040, 300, 0, 0.5f);
        }
        if (*pt >= 200) *phase = PH_DONE;
    }
}

static void draw_scene(int phase, int pt, int timer, int round, int ko_kind)
{
    blit(s_bg);
    /* draw the fighter that is behind (lower y / down) first */
    int order = (F[0].st == ST_DOWN) ? 0 : 1;
    draw_fighter(&F[order], 1);
    draw_fighter(&F[1 - order], 1);
    draw_effects();
    hud(timer);
    draw_controls(&F[0]);

    char buf[24];
    if (phase == PH_INTRO) {
        if (pt < 60) {
            if (F[0].wins == 1 && F[1].wins == 1) strcpy(buf, "FINAL ROUND");
            else sprintf(buf, "ROUND %d", round);
            text_center(SCR_W / 2 + 2, 92, buf, 4, BLACK);
            text_center(SCR_W / 2, 90, buf, 4, RGB(255, 230, 80));
        } else {
            text_center(SCR_W / 2 + 3, 86, "FIGHT!", 6, BLACK);
            text_center(SCR_W / 2, 83, "FIGHT!", 6, RGB(255, 80, 50));
        }
    } else if (phase == PH_KO) {
        const char *m = ko_kind == 1 ? "TIME" : ko_kind == 2 ? "DOUBLE K.O." : "K.O.";
        if (pt < 90) {
            int sc = ko_kind == 2 ? 4 : 6;
            text_center(SCR_W / 2 + 3, 83, m, sc, BLACK);
            text_center(SCR_W / 2, 80, m, sc, ((pt / 6) & 1) ? WHITE : RGB(255, 60, 40));
        } else {
            const char *r = F[0].hp > F[1].hp ? "YOU WIN" : F[1].hp > F[0].hp ? "YOU LOSE" : "DRAW";
            text_center(SCR_W / 2 + 2, 92, r, 4, BLACK);
            text_center(SCR_W / 2, 90, r, 4, F[0].hp > F[1].hp ? RGB(255, 230, 80) : RGB(200, 200, 220));
        }
    }
}

/* returns 1 = player won, 0 = lost, -1 = quit */
static int fight_match(int oi)
{
    const fdef_t *opp = opp_def(oi);
    build_stage(opp->stage);
    memset(F, 0, sizeof F);
    F[0].meter = F[1].meter = 30;
    for (int round = 1; round <= 5; round++) {
        reset_fighter(&F[0], &s_player, 110, 1);
        reset_fighter(&F[1], opp, 290, -1);
        memset(PR, 0, sizeof PR);
        memset(SP, 0, sizeof SP);
        memset(&AI, 0, sizeof AI);
        s_hitstop = 0;
        int phase = PH_INTRO, pt = 0, timer = 99, tick = 0, ko_kind = 0;
        uint32_t last = plat_ms();
        float acc = 0;
        while (phase != PH_DONE) {
            uint32_t now = plat_ms();
            acc += now - last;
            last = now;
            if (acc > 100) acc = 100;
            if (player_input(&F[0])) {
                if (pause_menu() < 0) return -1;
                last = plat_ms();
                acc = 0;
            }
            while (acc >= STEP_MS && phase != PH_DONE) {
                acc -= STEP_MS;
                step(&phase, &pt, &timer, &tick, &ko_kind);
            }
            draw_scene(phase, pt, timer, round, ko_kind);
            plat_present();
        }
        if (F[0].hp > F[1].hp) { F[0].wins++; award(40); }
        else if (F[1].hp > F[0].hp) F[1].wins++;
        if (F[0].wins >= 2) return 1;
        if (F[1].wins >= 2) return 0;
    }
    return F[0].wins > F[1].wins;
}

/* ---------------- menus ---------------- */
static void portrait(const fdef_t *d, int x, int st, float mult)
{
    fighter_t f = { 0 };
    f.d = d; f.x = x; f.face = x < SCR_W / 2 ? 1 : -1; f.st = st;
    f.weapon = d == &s_player && d->look != 1 && d->look != 3 ? BS.equip : W_NONE;
    f.pose = target_pose(&f, false);
    draw_fighter(&f, mult);
}

static uint16_t *s_title;

static void title_bg(void)
{
    if (!s_title && (s_title = malloc(SCR_W * SCR_H * 2)) != NULL) {     /* drawn once, then blitted */
        uint16_t *save = g_scr;
        g_scr = s_title;
        for (int y = 0; y < SCR_H; y++) hspan(y, 0, SCR_W, lerp565(RGB(60, 10, 20), RGB(10, 5, 30), (float)y / SCR_H));
        for (int i = 0; i < 16; i++) {
            float a = i * 0.3927f;
            thick_line(200, 120, 200 + cosf(a) * 300, 120 + sinf(a) * 300, 10, RGB(80, 20, 30));
        }
        g_scr = save;
    }
    if (s_title) blit(s_title);
    else gfx_clear(RGB(30, 8, 20));
}

static void shop_screen(void)
{
    static const char *NM[] = { "HEALTH", "POWER", "SPEED", "KI FOCUS", "KNIFE", "KATANA" };
    static const char *DS[] = { "+100 MAX HEALTH", "+8% DAMAGE", "+6% MOVE SPEED", "+25% KI METER GAIN",
                                "120 DAMAGE SLASH", "200 DAMAGE SLASH, KNOCKS DOWN" };
    while (true) {
        input_update();
        title_bg();
        s_frame++;
        build_player();
        portrait(&s_player, 62, ST_IDLE, 1.3f);
        text_center(SCR_W / 2, 8, "DOJO SHOP", 2, RGB(255, 200, 40));
        char b[48];
        snprintf(b, sizeof b, "COINS %d", (int)BS.coins);
        text_center(62, 30, b, 1, RGB(255, 220, 120));
        static const char *BELTN[7] = { "WHITE", "YELLOW", "ORANGE", "GREEN", "BLUE", "BROWN", "BLACK" };
        snprintf(b, sizeof b, "%s BELT", BELTN[bs_rank()]);
        text_center(62, 42, b, 1, WHITE);
        int lv[6] = { BS.hp, BS.pw, BS.sp, BS.ki, BS.knife, BS.katana };
        int mx[6] = { 5, 5, 3, 3, 1, 1 };
        int cost[6] = { 200 * (BS.hp + 1), 250 * (BS.pw + 1), 300 * (BS.sp + 1), 250 * (BS.ki + 1), 600, 1500 };
        for (int i = 0; i < 6; i++) {
            int y = 32 + i * 28;
            rect_dark(126, y, 266, 25, 150);
            text(132, y + 4, NM[i], 1, WHITE);
            text(132, y + 14, DS[i], 1, RGB(170, 170, 190));
            for (int k = 0; k < mx[i] && i < 4; k++) rect(214 + k * 8, y + 4, 6, 6, k < lv[i] ? RGB(255, 200, 40) : RGB(60, 60, 75));
            bool maxed = lv[i] >= mx[i], locked = i == 5 && !BS.knife;
            uint16_t c = maxed ? RGB(60, 120, 70) : locked ? RGB(70, 70, 80) : BS.coins >= cost[i] ? RGB(200, 140, 30) : RGB(90, 60, 50);
            round_rect(326, y + 3, 62, 19, 6, c);
            if (maxed) snprintf(b, sizeof b, i >= 4 ? "OWNED" : "MAX");
            else if (locked) snprintf(b, sizeof b, "KNIFE 1ST");
            else snprintf(b, sizeof b, "%d", cost[i]);
            text_center(357, y + 9, b, 1, WHITE);
            if (!maxed && !locked && BS.coins >= cost[i] && tap_in(326, y + 1, 62, 23)) {
                BS.coins -= cost[i];
                switch (i) {
                case 0: BS.hp++; break;
                case 1: BS.pw++; break;
                case 2: BS.sp++; break;
                case 3: BS.ki++; break;
                case 4: BS.knife = 1; BS.equip = W_KNIFE; break;
                case 5: BS.katana = 1; BS.equip = W_KATANA; break;
                }
                bs_save();
                snd_play(900, 1800, 160, 0, 0.5f);
            }
        }
        /* equipped weapon */
        rect_dark(126, 202, 266, 30, 150);
        text(132, 213, "WEAPON", 1, WHITE);
        for (int k = 0; k < 3; k++) {
            bool own = k == 0 || (k == 1 && BS.knife) || (k == 2 && BS.katana);
            round_rect(190 + k * 66, 207, 60, 20, 6, BS.equip == k ? RGB(60, 130, 230) : own ? RGB(60, 64, 80) : RGB(35, 35, 45));
            text_center(220 + k * 66, 213, WEAPON_NAME[k], 1, own ? WHITE : RGB(100, 100, 110));
            if (own && tap_in(190 + k * 66, 205, 60, 24)) { BS.equip = k; bs_save(); }
        }
        round_rect(6, 210, 80, 24, 6, RGB(200, 60, 60));
        text_center(46, 218, "BACK", 1, WHITE);
        plat_present();
        if (tap_in(0, 204, 92, 36)) return;
    }
}

static int title_screen(int best)
{
    while (true) {
        input_update();
        title_bg();
        s_frame++;
        portrait(&s_player, 70, ST_IDLE, 1.25f);
        portrait(&FIGHTERS[4], 330, ST_IDLE, 1.25f);
        text_center(SCR_W / 2 + 3, 33, "BRAWLERS", 5, BLACK);
        text_center(SCR_W / 2, 30, "BRAWLERS", 5, RGB(255, 200, 40));
        text_center(SCR_W / 2 + 2, 82, "'87", 4, BLACK);
        text_center(SCR_W / 2, 80, "'87", 4, RGB(255, 70, 40));
        if ((plat_ms() / 500) & 1) text_center(SCR_W / 2, 136, "TAP TO FIGHT", 2, WHITE);
        char buf[32];
        if (best > 0) {
            sprintf(buf, best > NUM_OPP ? "CHAMPION!" : "BEST: STAGE %d", best);
            text_center(SCR_W / 2, 160, buf, 1, RGB(255, 220, 120));
        }
        text_center(SCR_W / 2, 186, "STICK: MOVE  HOLD BACK: BLOCK", 1, RGB(200, 190, 210));
        text_center(SCR_W / 2, 198, "P PUNCH  K KICK  DOWN+K SWEEP  W WEAPON", 1, RGB(200, 190, 210));
        text_center(SCR_W / 2, 210, s_pick == F_HAIDER ? "SP: LIGHTNING ZAP (USES BLUE METER)" : s_pick == F_SHOWAIB ? "SP: ROCKET ARM PUNCH (USES BLUE METER)" : s_pick == F_MASH ? "SP: BLASTER BURST +5% EACH  SH: SHIELD" : "SP: KI BLAST (USES BLUE METER)", 1, RGB(200, 190, 210));
        round_rect(6, 6, 56, 24, 6, RGB(200, 60, 60));
        text_center(34, 14, "BACK", 1, WHITE);
        round_rect(6, 36, 112, 22, 6, RGB(60, 70, 120));
        snprintf(buf, sizeof buf, "< %s >", s_player.name);
        text_center(62, 43, buf, 1, WHITE);
        text_center(62, 62, s_player.title, 1, RGB(200, 190, 210));
        round_rect(318, 6, 76, 24, 6, RGB(200, 150, 30));
        text_center(356, 14, "DOJO SHOP", 1, WHITE);
        snprintf(buf, sizeof buf, "COINS %d", (int)BS.coins);
        text_center(356, 34, buf, 1, RGB(255, 220, 120));
        plat_present();
        if (tap_in(0, 0, 70, 36)) return -1;
        if (tap_in(312, 0, 88, 36)) { shop_screen(); continue; }
        if (tap_in(0, 34, 124, 30)) {                  /* choose KAI or HAIDER */
            s_pick = s_pick == 0 ? F_HAIDER : s_pick == F_HAIDER ? F_SHOWAIB : s_pick == F_SHOWAIB ? F_MASH : 0;
            plat_save("brwl_pick", &s_pick, sizeof s_pick);
            build_player();
            snd_play(700, 900, 60, 0, 0.4f);
            continue;
        }
        int x, y;
        if (tap(&x, &y)) { snd_play(400, 1200, 200, 0, 0.5f); return 0; }
    }
}

static void versus_screen(int oi)
{
    uint32_t t0 = plat_ms();
    snd_play(200, 600, 300, 0.2f, 0.5f);
    while (plat_ms() - t0 < 2600) {
        input_update();
        s_frame++;
        uint32_t e = plat_ms() - t0;
        title_bg();
        float slide = e < 400 ? (400 - e) / 400.0f : 0;
        portrait(&s_player, (int)(90 - slide * 150), ST_IDLE, 1.4f);
        portrait(opp_def(oi), (int)(310 + slide * 150), ST_IDLE, 1.4f);
        char buf[32];
        sprintf(buf, "STAGE %d / %d", oi, NUM_OPP);
        text_center(SCR_W / 2, 12, buf, 2, RGB(255, 220, 120));
        text_center(SCR_W / 2, 30, STAGE_NAME[opp_def(oi)->stage], 1, RGB(200, 190, 210));
        if (e > 400) {
            text_center(SCR_W / 2 + 3, 93, "VS", 6, BLACK);
            text_center(SCR_W / 2, 90, "VS", 6, RGB(255, 70, 40));
        }
        text_center(90, 200, s_player.name, 2, WHITE);
        text_center(90, 220, s_player.title, 1, RGB(200, 190, 210));
        text_center(310, 200, opp_def(oi)->name, 2, WHITE);
        text_center(310, 220, opp_def(oi)->title, 1, RGB(200, 190, 210));
        plat_present();
        if (e > 800 && tap(NULL, NULL)) break;
    }
}

static bool continue_screen(void)
{
    uint32_t t0 = plat_ms();
    while (true) {
        input_update();
        s_frame++;
        int left = 9 - (int)((plat_ms() - t0) / 1000);
        if (left < 0) return false;
        title_bg();
        fighter_t f = { 0 };
        f.d = &s_player; f.x = 200; f.face = 1; f.st = ST_DOWN;
        f.pose = P_DOWN;
        draw_fighter(&f, 1.2f);
        text_center(SCR_W / 2, 30, "CONTINUE?", 4, WHITE);
        char buf[16];
        sprintf(buf, "%d", left);
        text_center(SCR_W / 2, 80, buf, 5, RGB(255, 200, 40));
        round_rect(90, 190, 100, 34, 8, RGB(60, 140, 70));
        text_center(140, 202, "YES", 2, WHITE);
        round_rect(210, 190, 100, 34, 8, RGB(190, 60, 60));
        text_center(260, 202, "NO", 2, WHITE);
        plat_present();
        if (tap_in(90, 190, 100, 34)) return true;
        if (tap_in(210, 190, 100, 34)) return false;
    }
}

static void champion_screen(void)
{
    uint32_t t0 = plat_ms();
    snd_play(523, 523, 200, 0, 0.5f);
    snd_play(659, 1318, 600, 0, 0.4f);
    while (true) {
        input_update();
        s_frame++;
        title_bg();
        portrait(&s_player, 200, ST_WIN, 1.6f);
        text_center(SCR_W / 2 + 3, 23, "CHAMPION!", 5, BLACK);
        text_center(SCR_W / 2, 20, "CHAMPION!", 5, RGB(255, 210, 40));
        char msg[48];
        snprintf(msg, sizeof msg, "%s HAS CONQUERED EVERY STAGE", s_player.name);
        text_center(SCR_W / 2, 210, msg, 1, WHITE);
        plat_present();
        if (plat_ms() - t0 > 1500 && tap(NULL, NULL)) return;
    }
}

void fighter_run(void)
{
    if (!s_bg) s_bg = malloc(SCR_W * SCR_H * 2);
    if (!s_bg) return;
    int best = 0;
    plat_load("brawl_best", &best, sizeof best);
    bs_load();
    if (!plat_load("brwl_pick", &s_pick, sizeof s_pick) || (s_pick != 0 && s_pick != F_HAIDER && s_pick != F_SHOWAIB && s_pick != F_MASH)) s_pick = 0;
    build_player();
    while (true) {
        if (title_screen(best) < 0) return;
        int oi = 1;
        while (oi <= NUM_OPP) {
            versus_screen(oi);
            int r = fight_match(oi);
            if (r < 0) break;
            if (r == 1) {
                award(150 + oi * 75);
                oi++;
                if (oi > best) { best = oi; plat_save("brawl_best", &best, sizeof best); }
                continue;
            }
            if (!continue_screen()) break;
        }
        if (oi > NUM_OPP) { award(600); champion_screen(); }
    }
}
