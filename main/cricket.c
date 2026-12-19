/* CRICKET - an original limited-overs cricket game for the arcade.
 *
 * Gameplay follows the classic mobile cricket formula (broadcast view from behind the bowler for
 * each delivery, then an overhead field view for running and fielding) with touch controls:
 *   batting:  joystick = where you want to hit it, HIT / LOFT / DEF buttons, timing decides power
 *   bowling:  joystick = where the ball pitches, pick a delivery type, stop the pace meter
 * Everything is drawn in code; the teams come from tools/cricket_roster.csv. */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "esp_random.h"
#include "gfx.h"
#include "cricket_roster.h"

#define PI        3.14159265f
#define GRAV      9.81f
#define PITCH_L   20.12f
#define CREASE    1.22f
#define GROUND_CY 10.0f          /* centre of the ground on the pitch axis */
#define BOUNDARY  62.0f
#define CIRCLE_R  27.4f
#define RUN_LEN   18.1f          /* crease to crease as run */
#define SWING_T   0.20f          /* bat swing: press -> contact */

/* broadcast camera: far behind and above the bowler, long lens */
#define CAM_Y 70.0f
#define CAM_Z 10.0f
#define FOC   1170.0f
#define HOR   (-74.0f)
/* overhead field view */
#define FV_K  2.9f
#define FV_SQ 0.62f
#define FV_CX 200.0f
#define FV_CY 126.0f

static float frand(void) { return (esp_random() & 0xFFFF) / 65535.0f; }
static float frs(void) { return frand() * 2 - 1; }
static float gauss(void) { float s = 0; for (int i = 0; i < 4; i++) s += frand(); return (s - 2) * 1.73f; }
static float clampf(float v, float a, float b) { return v < a ? a : v > b ? b : v; }
static const char *surname(const char *n) { const char *s = strrchr(n, ' '); return s ? s + 1 : n; }
static const char *short_name(const char *n)   /* "Shubman Gill" -> "S GILL"-style initial + rest */
{
    static char b[2][20];
    static int k;
    k ^= 1;
    const char *sp = strchr(n, ' ');
    if (!sp) snprintf(b[k], sizeof b[k], "%.15s", n);
    else snprintf(b[k], sizeof b[k], "%c %.14s", n[0], sp + 1);
    return b[k];
}
static uint16_t kitc(const uint8_t *c) { return RGB(c[0], c[1], c[2]); }

/* ---------------- settings and save ---------------- */
static const int OVERS_OPT[] = { 1, 2, 3, 5, 10, 20, 50 };
#define N_OVERS_OPT 7
enum { DIFF_EASY, DIFF_MED, DIFF_HARD };
enum { PITCH_GREEN, PITCH_DRY, PITCH_FLAT };
static const char *DIFF_NAME[] = { "EASY", "MEDIUM", "HARD" };
static const char *PITCH_NAME[] = { "GREEN", "DRY", "FLAT" };

typedef struct {
    uint8_t ver, team_user, team_cpu, overs_i, diff, pitch, autorun, spot;
    uint8_t has_custom, pad[3];
    float custom[9][2];
    uint16_t played, won;
} crsave_t;
static crsave_t SV;

static void save_settings(void) { plat_save("crkt", &SV, sizeof SV); }
static void load_settings(void)
{
    if (!plat_load("crkt", &SV, sizeof SV) || SV.ver != 1) {
        memset(&SV, 0, sizeof SV);
        SV.ver = 1; SV.team_user = 0; SV.team_cpu = 4; SV.overs_i = 2; SV.diff = DIFF_MED;
        SV.pitch = PITCH_GREEN; SV.autorun = 0; SV.spot = 1;
    }
    if (SV.team_user >= CR_TEAMS) SV.team_user = 0;
    if (SV.team_cpu >= CR_TEAMS) SV.team_cpu = 1;
    if (SV.overs_i >= N_OVERS_OPT) SV.overs_i = 2;
}

/* ---------------- field positions (x is towards the off side for a right-hander) ---------------- */
typedef struct { const char *nm; float xo, y; } fieldpos_t;
enum { FP_SLIP1, FP_SLIP2, FP_GULLY, FP_POINT, FP_COVER, FP_MIDOFF, FP_MIDON, FP_MIDWKT, FP_SQLEG,
       FP_FINELEG, FP_THIRDMAN, FP_LONGOFF, FP_LONGON, FP_DEEPMID, FP_DEEPSQ, FP_DEEPCOVER, FP_DEEPPOINT,
       FP_SHORTLEG, FP_SILLYPT };
static const fieldpos_t FPOS[] = {
    { "SLIP", 3.0f, -13.0f }, { "2ND SLIP", 5.0f, -12.0f }, { "GULLY", 10.0f, -6.0f }, { "POINT", 20.0f, 1.0f },
    { "COVER", 18.0f, 12.0f }, { "MID OFF", 8.0f, 25.0f }, { "MID ON", -8.0f, 25.0f }, { "MIDWICKET", -18.0f, 12.0f },
    { "SQUARE LEG", -20.0f, 0.0f }, { "FINE LEG", -22.0f, -38.0f }, { "THIRD MAN", 22.0f, -38.0f },
    { "LONG OFF", 16.0f, 62.0f }, { "LONG ON", -16.0f, 62.0f }, { "DEEP MID", -46.0f, 32.0f },
    { "DEEP SQ LEG", -54.0f, 2.0f }, { "DEEP COVER", 46.0f, 32.0f }, { "DEEP POINT", 54.0f, 2.0f },
    { "SHORT LEG", -4.0f, 3.0f }, { "SILLY POINT", 4.0f, 3.0f },
};
enum { FS_ATTACK, FS_BALANCED, FS_DEFENSIVE, FS_SPIN, FS_CUSTOM, FS_N };
static const char *FS_NAME[] = { "ATTACK", "BALANCED", "DEFENSIVE", "SPIN", "SAVED" };
static const uint8_t PRESET[4][9] = {
    { FP_SLIP1, FP_SLIP2, FP_GULLY, FP_POINT, FP_COVER, FP_MIDOFF, FP_MIDON, FP_MIDWKT, FP_FINELEG },
    { FP_SLIP1, FP_POINT, FP_COVER, FP_MIDOFF, FP_MIDON, FP_MIDWKT, FP_SQLEG, FP_FINELEG, FP_THIRDMAN },
    { FP_POINT, FP_DEEPCOVER, FP_LONGOFF, FP_LONGON, FP_DEEPMID, FP_DEEPSQ, FP_MIDWKT, FP_FINELEG, FP_THIRDMAN },
    { FP_SLIP1, FP_SHORTLEG, FP_POINT, FP_COVER, FP_MIDOFF, FP_MIDON, FP_MIDWKT, FP_DEEPMID, FP_LONGON },
};
static float field[9][2];          /* current field, off-relative x and y */
static float offsign = -1.0f;      /* screen x sign of the off side (right-hander: off side is screen left) */

static void set_preset(int p)
{
    for (int i = 0; i < 9; i++) {
        if (p == FS_CUSTOM && SV.has_custom) { field[i][0] = SV.custom[i][0]; field[i][1] = SV.custom[i][1]; }
        else { const fieldpos_t *f = &FPOS[PRESET[p == FS_CUSTOM ? FS_BALANCED : p][i]]; field[i][0] = f->xo; field[i][1] = f->y; }
    }
}
static int outside_circle(void)
{
    int n = 0;
    for (int i = 0; i < 9; i++) if (hypotf(field[i][0], field[i][1] - GROUND_CY) > CIRCLE_R) n++;
    return n;
}

/* ---------------- deliveries ---------------- */
enum { DT_IN, DT_OUT, DT_CUTTER, DT_OFF, DT_LEG, DT_DOOSRA, DT_GOOGLY, DT_N };
static const char *DT_NAME[] = { "INSWINGER", "OUTSWINGER", "CUTTER", "OFF SPIN", "LEG SPIN", "DOOSRA", "GOOGLY" };
static bool is_spinner(int bw) { return bw >= BW_SPIN; }
static int deliv_menu(int bw, int *out)
{
    if (!is_spinner(bw)) { out[0] = DT_IN; out[1] = DT_OUT; out[2] = DT_CUTTER; return 3; }
    out[0] = DT_OFF; out[1] = DT_LEG; out[2] = DT_DOOSRA; out[3] = DT_GOOGLY; return 4;
}
static float deliv_natural(int bw, int dt)     /* 1 = stock ball, less for the variations they rarely bowl */
{
    if (!is_spinner(bw)) return bw == BW_NONE ? 0.6f : 1.0f;
    if (bw == BW_OFF) return dt == DT_OFF ? 1.0f : dt == DT_DOOSRA ? 0.85f : 0.65f;
    if (bw == BW_LEG) return dt == DT_LEG ? 1.0f : dt == DT_GOOGLY ? 0.9f : 0.65f;
    return dt == DT_OFF || dt == DT_LEG ? 1.0f : 0.7f;
}

/* ---------------- match state ---------------- */
typedef struct {
    int team;
    int runs, wkts, balls, extras, fours, sixes;
    int br[11], bb[11], bst[11];        /* batting: runs, balls, state 0 yet / 1 in / 2 out */
    char how[11][24];
    int wr[11], wb[11], ww[11];         /* bowling: runs, balls, wickets (by batting-order slot of fielding XI) */
    int striker, nonstriker, next_bat, bowler, last_bowler;
} innings_t;
static innings_t inn[2];
static int ci;                 /* current innings */
static int m_overs, m_diff, m_pitch;
static int m_user;             /* user team (CR index) */
static int m_target;
static bool m_free_hit;
static int xi[2][11];          /* player indices for innings batting teams: xi[team side][slot] */
static int side_team[2];       /* CR team index of side 0 (user) and side 1 (cpu) */
static int user_xi[11];        /* user's chosen XI (player indices) */

static int bat_side(void) { return inn[ci].team == side_team[0] ? 0 : 1; }
static int bowl_side(void) { return 1 - bat_side(); }
static bool user_batting(void) { return bat_side() == 0; }
static const cr_player_t *bat_pl(int slot) { return &CR_TEAM[side_team[bat_side()]].p[xi[bat_side()][slot]]; }
static const cr_player_t *bowl_pl(int slot) { return &CR_TEAM[side_team[bowl_side()]].p[xi[bowl_side()][slot]]; }
static int max_overs_per_bowler(void) { int m = (m_overs + 4) / 5; return m < 1 ? 1 : m; }
static int pp_overs(void) { int p = m_overs * 3 / 10; return p < 1 ? 1 : p; }
static bool powerplay(void) { return inn[ci].balls / 6 < pp_overs(); }

/* ---------------- ball, fielders, runners ---------------- */
typedef struct { float x, y, z, vx, vy, vz; bool bounced; int nb; } ball_t;
static ball_t ball;

typedef struct { float x, y, hx, hy, tx, ty, anim, busy; int st; } fielder_t;
enum { F_IDLE, F_CHASE, F_BACKUP, F_HOLD, F_HOME };
static fielder_t fl[11];       /* 0 keeper, 1 bowler, 2..10 fielders */
static float fspeed;

typedef struct { int type; float tx, ty, meter, kmh, swing, turn, e; bool noball; } deliv_t;
static deliv_t dv;

/* contact plane and pre-simulated arrival */
#define CONTACT_Y 0.75f
static float t_arr;            /* seconds from release until the ball reaches the contact plane */
static float arr_x, arr_z;

static float pitch_e(void) { return m_pitch == PITCH_GREEN ? 0.62f : m_pitch == PITCH_DRY ? 0.5f : 0.55f; }

/* one physics step for a delivery (before it is hit) */
static void deliv_step(ball_t *b, float dt)
{
    if (!b->bounced) b->vx += dv.swing * dt;
    b->vz -= GRAV * dt;
    b->x += b->vx * dt; b->y += b->vy * dt; b->z += b->vz * dt;
    if (!b->bounced && b->z <= 0.036f) {
        b->z = 0.036f;
        b->bounced = true;
        b->vz = -b->vz * dv.e;
        b->vy *= is_spinner(bowl_pl(inn[ci].bowler)->bowl) ? 0.86f : 0.93f;
        b->vx += dv.turn;
    }
}

static float release_x(void) { return bowl_pl(inn[ci].bowler)->bowl == BW_SLA ? 0.25f : -0.25f; }

static void launch_delivery(void)
{
    const cr_player_t *bp = bowl_pl(inn[ci].bowler);
    float ab = bp->bowl_ab / 100.0f;
    float nat = deliv_natural(bp->bowl, dv.type);
    float base = bp->bowl == BW_FAST ? 138 : bp->bowl == BW_FASTMED ? 127 : bp->bowl == BW_NONE ? 104 : 86;
    float q = dv.meter;
    dv.kmh = base * (0.86f + 0.16f * clampf(q / 0.8f, 0, 1.1f)) * (0.93f + 0.08f * ab);
    if (dv.type == DT_CUTTER) dv.kmh *= 0.86f;
    if (dv.type == DT_DOOSRA || dv.type == DT_GOOGLY) dv.kmh *= 0.95f;
    float err = (1.05f - ab * nat) * 0.30f + fabsf(q - 0.8f) * 0.5f;
    float tx = dv.tx + gauss() * err * 0.8f, ty = dv.ty + gauss() * err * 1.6f;
    ty = clampf(ty, 0.3f, 15.0f);
    float leg = -offsign;                                  /* towards the batsman's legs */
    float pf = m_pitch == PITCH_GREEN ? 1.3f : m_pitch == PITCH_FLAT ? 0.7f : 1.0f;
    float sf = m_pitch == PITCH_DRY ? 1.5f : m_pitch == PITCH_GREEN ? 0.8f : 0.9f;
    dv.swing = 0; dv.turn = 0;
    switch (dv.type) {
    case DT_IN: dv.swing = leg * 2.4f * ab * nat * pf; break;
    case DT_OUT: dv.swing = -leg * 2.4f * ab * nat * pf; break;
    case DT_CUTTER: dv.turn = leg * 0.55f * ab * pf; break;
    case DT_OFF: case DT_GOOGLY: dv.turn = 1.7f * ab * nat * sf; break;          /* turns to screen right */
    case DT_LEG: case DT_DOOSRA: dv.turn = -1.7f * ab * nat * sf; break;
    }
    if (bp->bowl == BW_SLA) dv.turn = -dv.turn;              /* left-arm: mirror image of the stock turn */
    dv.e = pitch_e() + (is_spinner(bp->bowl) ? -0.04f : 0);
    float V = dv.kmh / 3.6f;
    float rx = release_x(), ry = 19.6f, rz = 2.25f;
    float T1 = (ry - ty) / (V * 0.97f);
    memset(&ball, 0, sizeof ball);
    ball.x = rx; ball.y = ry; ball.z = rz;
    ball.vy = -(ry - ty) / T1;
    ball.vx = (tx - rx - 0.5f * dv.swing * T1 * T1) / T1;
    ball.vz = (0.5f * GRAV * T1 * T1 - rz) / T1;
    /* pre-simulate the arrival at the batsman */
    ball_t b = ball;
    float t = 0;
    while (b.y > CONTACT_Y && t < 3) { deliv_step(&b, 1.0f / 240); t += 1.0f / 240; }
    t_arr = t; arr_x = b.x; arr_z = b.z;
}

/* ---------------- projection and helpers ---------------- */
static bool bv(float x, float y, float z, float *sx, float *sy, float *s)
{
    float d = CAM_Y - y;
    if (d < 2) return false;
    float k = FOC / d;
    *sx = 200 + x * k; *sy = HOR + (CAM_Z - z) * k;
    if (s) *s = k;
    return true;
}
static void fv(float x, float y, float z, float *sx, float *sy)
{
    *sx = FV_CX + x * FV_K;
    *sy = FV_CY + (y - GROUND_CY) * FV_K * FV_SQ - z * FV_K * 0.85f;
}
static void fv_inv(float sx, float sy, float *x, float *y)
{
    *x = (sx - FV_CX) / FV_K;
    *y = GROUND_CY + (sy - FV_CY) / (FV_K * FV_SQ);
}

static uint32_t hsh(uint32_t a, uint32_t b)
{
    uint32_t h = a * 374761393u + b * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return h ^ (h >> 16);
}

/* ---------------- prerendered stadium backgrounds ---------------- */
static uint16_t *bg_bv, *bg_fv;
static int bg_pitch = -1;

static uint16_t grass(float x, float y, uint32_t h, bool along)
{
    int stripe = along ? ((int)floorf((x + 300) / 4.5f)) & 1 : ((int)floorf((y + 300) / 5.0f)) & 1;
    uint16_t c = stripe ? RGB(96, 172, 62) : RGB(74, 148, 50);
    if ((h & 15) == 0) c = shade565(c, 0.93f);
    else if ((h & 15) == 1) c = shade565(c, 1.06f);
    return c;
}
static uint16_t pitch_col(float x, float y, uint32_t h)
{
    uint16_t c = m_pitch == PITCH_GREEN ? RGB(196, 196, 128) : m_pitch == PITCH_DRY ? RGB(214, 186, 132) : RGB(222, 206, 160);
    float wear = (fabsf(y - 1.5f) < 2.2f || fabsf(y - 18.6f) < 2.2f) && fabsf(x) < 0.9f ? 0.9f : 1.0f;
    c = shade565(c, wear);
    if ((h & 7) == 0) c = shade565(c, 0.94f);
    if (m_pitch == PITCH_DRY && (hsh((uint32_t)(x * 8 + 50), (uint32_t)(y * 3)) & 31) == 0) c = shade565(c, 0.7f);
    if (m_pitch == PITCH_GREEN && (h & 3) == 0) c = lerp565(c, RGB(110, 160, 70), 0.35f);
    return c;
}
static uint16_t stands(float ang, float r, uint32_t h)
{
    if (r < 64.5f) {                                         /* advertising boards */
        int seg = (int)((ang + PI) * 12) % 4;
        static const uint16_t AD[4] = { RGB(20, 60, 160), RGB(200, 30, 40), RGB(240, 200, 30), RGB(30, 140, 80) };
        return AD[seg];
    }
    int tier = (int)((r - 64.5f) / 3.5f);
    if (((int)((r - 64.5f) * 4)) % 14 == 0) return RGB(60, 60, 70);
    static const uint16_t CROWD[8] = { RGB(220, 60, 60), RGB(60, 100, 220), RGB(240, 220, 80), RGB(250, 250, 250),
                                       RGB(40, 160, 80), RGB(250, 140, 40), RGB(160, 80, 200), RGB(30, 30, 40) };
    uint16_t c = lerp565(CROWD[h & 7], RGB(70, 72, 90), 0.45f);
    if (((h >> 3) & 3) != 0) c = RGB(64, 66, 84);           /* seats and shadow */
    return shade565(c, 0.9f - tier * 0.05f);
}

static void line_w(float x0, float y0, float x1, float y1, uint16_t c, bool broadcast)
{
    float ax, ay, bx, by;
    if (broadcast) { if (!bv(x0, y0, 0, &ax, &ay, NULL) || !bv(x1, y1, 0, &bx, &by, NULL)) return; }
    else { fv(x0, y0, 0, &ax, &ay); fv(x1, y1, 0, &bx, &by); }
    thick_line(ax, ay, bx, by, 0.8f, c);
}
static void creases(bool broadcast)
{
    uint16_t W = RGB(250, 250, 250);
    for (int e = 0; e < 2; e++) {
        float s = e ? -1.0f : 1.0f, y0 = e ? PITCH_L : 0;
        line_w(-1.83f, y0 + s * CREASE, 1.83f, y0 + s * CREASE, W, broadcast);       /* popping crease */
        line_w(-1.32f, y0, 1.32f, y0, W, broadcast);                                 /* bowling crease */
        line_w(-1.32f, y0 - s * 1.0f, -1.32f, y0 + s * CREASE, W, broadcast);        /* return creases */
        line_w(1.32f, y0 - s * 1.0f, 1.32f, y0 + s * CREASE, W, broadcast);
        line_w(-0.95f, y0 + s * CREASE, -0.95f, y0 + s * 2.2f, W, broadcast);       /* wide guides */
        line_w(0.95f, y0 + s * CREASE, 0.95f, y0 + s * 2.2f, W, broadcast);
    }
}

static void build_backgrounds(void)
{
    if (bg_pitch == m_pitch && bg_bv) return;
    size_t n = (size_t)g_gw * g_gh;
    if (!bg_bv) bg_bv = malloc(n * 2);
    if (!bg_fv) bg_fv = malloc(n * 2);
    const int S = g_gs;
    const float inv = 1.0f / S;
    /* broadcast view */
    for (int ny = 0; ny < g_gh; ny++) {
        float ly = (ny + 0.5f) * inv;
        float d = CAM_Z * FOC / (ly - HOR);
        float wy = CAM_Y - d;
        float tol = 0.7f * d * d / (CAM_Z * FOC * S) + 0.04f;
        for (int nx = 0; nx < g_gw; nx++) {
            float lx = (nx + 0.5f) * inv;
            float wx = (lx - 200) * d / FOC;
            float r = hypotf(wx, wy - GROUND_CY);
            uint32_t h = hsh(nx, ny);
            uint16_t c;
            if (r < BOUNDARY) {
                c = grass(wx, wy, h, true);
                if (fabsf(wx) < 1.52f && wy > -1.3f && wy < PITCH_L + 1.3f) c = pitch_col(wx, wy, h);
                else if (fabsf(r - CIRCLE_R) < tol && ((int)((atan2f(wy - GROUND_CY, wx) + PI) * 60) & 1)) c = RGB(235, 240, 235);
                if (r > BOUNDARY - 0.6f) c = RGB(240, 240, 240);
            } else {
                c = stands(atan2f(wy - GROUND_CY, wx), r, hsh(nx / (2 * S), ny / (2 * S)));
            }
            bg_bv[ny * g_gw + nx] = c;
        }
    }
    uint16_t *save = g_scr;
    g_scr = bg_bv;
    creases(true);
    g_scr = save;
    /* overhead field view */
    for (int ny = 0; ny < g_gh; ny++) {
        for (int nx = 0; nx < g_gw; nx++) {
            float x, y;
            fv_inv((nx + 0.5f) * inv, (ny + 0.5f) * inv, &x, &y);
            float r = hypotf(x, y - GROUND_CY);
            uint32_t h = hsh(nx, ny);
            uint16_t c;
            if (r < BOUNDARY) {
                c = grass(x, y, h, true);
                if (fabsf(x) < 1.52f && y > -1.3f && y < PITCH_L + 1.3f) c = pitch_col(x, y, h);
                else if (fabsf(r - CIRCLE_R) < 0.35f && ((int)((atan2f(y - GROUND_CY, x) + PI) * 30) & 1)) c = RGB(235, 240, 235);
                if (r > BOUNDARY - 0.7f) c = RGB(240, 240, 240);
            } else c = stands(atan2f(y - GROUND_CY, x), r, hsh(nx / (2 * S), ny / (2 * S)));
            bg_fv[ny * g_gw + nx] = c;
        }
    }
    g_scr = bg_fv;
    creases(false);
    g_scr = save;
    bg_pitch = m_pitch;
}

/* ---------------- figures ---------------- */
#define SKIN RGB(205, 150, 110)
/* a cricketer seen front-on (or from behind), feet at (sx, sy), s pixels per metre.
 * bat: angle of the bat (0 hanging down, + towards screen right/up), NAN = no bat
 * stride: leg phase, crouch 0..1, arm: bowling-arm angle (NAN = arms by the side) */
typedef struct { float bat, stride, crouch, arm, lean; bool helmet, back, gloves; } pose_t;

static void draw_figure(float sx, float sy, float s, const pose_t *p, uint16_t kit, uint16_t trim)
{
    float u = s;                                     /* metres -> pixels */
    ellipse_blend_f(sx + 0.15f * u, sy + 0.5f, 0.38f * u + 1, 0.10f * u + 0.6f, BLACK);
    float cr = p->crouch;
    float hip = 0.95f - 0.35f * cr, sh = 1.42f - 0.42f * cr, head = 1.62f - 0.45f * cr;
    float sw = sinf(p->stride) * 0.22f;
    uint16_t pants = shade565(kit, 0.75f), pads = RGB(240, 240, 235), shoe = RGB(40, 40, 45);
    float lw = fmaxf(0.13f * u, 1.0f);
    for (int l = -1; l <= 1; l += 2) {
        float fx = l * (0.17f + 0.1f * cr) + (l < 0 ? sw : -sw), fy = 0 + (l < 0 ? fmaxf(0, sw) : fmaxf(0, -sw)) * 0.4f;
        float kx = l * (0.13f + 0.18f * cr) + (l < 0 ? sw : -sw) * 0.5f, ky = 0.5f - 0.15f * cr;
        float hx = l * 0.1f;
        thick_line(sx + hx * u + p->lean * u, sy - hip * u, sx + kx * u, sy - ky * u, lw, pants);
        thick_line(sx + kx * u, sy - ky * u, sx + fx * u, sy - fy * u, lw, p->helmet ? pads : pants);
        disc_f(sx + fx * u, sy - fy * u, fmaxf(0.07f * u, 0.7f), shoe);
    }
    float bx = sx + p->lean * u;
    thick_line(bx, sy - hip * u, bx + p->lean * 0.6f * u, sy - sh * u, fmaxf(0.34f * u, 1.6f), kit);    /* torso */
    thick_line(bx - 0.12f * u, sy - (sh - 0.05f) * u, bx + 0.12f * u, sy - (sh - 0.05f) * u, fmaxf(0.06f * u, 0.6f), trim);
    float hx = bx + p->lean * 0.7f * u, hy = sy - head * u;
    disc_f(hx, hy, fmaxf(0.12f * u, 1.0f), p->back ? shade565(SKIN, 0.8f) : SKIN);
    if (p->helmet) {
        ellipse_f(hx, hy - 0.04f * u, 0.13f * u + 0.3f, 0.09f * u + 0.3f, shade565(kit, 0.6f));
        if (!p->back) thick_line(hx - 0.08f * u, hy + 0.03f * u, hx + 0.08f * u, hy + 0.03f * u, fmaxf(0.03f * u, 0.5f), RGB(170, 170, 170));
    } else {
        ellipse_f(hx, hy - 0.07f * u, 0.12f * u + 0.3f, 0.05f * u + 0.3f, shade565(kit, 0.85f));   /* cap */
    }
    float shx = bx + p->lean * 0.6f * u, shy = sy - (sh - 0.04f) * u;
    float aw = fmaxf(0.09f * u, 0.8f);
    if (!isnan(p->bat)) {
        float b = p->bat;
        float hxp = shx + 0.42f * u * sinf(b * 0.55f), hyp = shy + 0.42f * u * cosf(b * 0.55f);
        thick_line(shx - 0.1f * u, shy, hxp, hyp, aw, kit);
        thick_line(shx + 0.1f * u, shy, hxp, hyp, aw, kit);
        float ex = hxp + 0.86f * u * sinf(b), ey = hyp + 0.86f * u * cosf(b);
        float mx = hxp + 0.26f * u * sinf(b), my = hyp + 0.26f * u * cosf(b);
        thick_line(hxp, hyp, mx, my, fmaxf(0.05f * u, 0.6f), RGB(40, 40, 40));       /* handle */
        thick_line(mx, my, ex, ey, fmaxf(0.11f * u, 1.0f), RGB(226, 196, 132));      /* blade */
        disc_f(hxp, hyp, fmaxf(0.07f * u, 0.7f), p->gloves ? RGB(240, 240, 240) : SKIN);
    } else if (!isnan(p->arm)) {
        float a = p->arm;
        float ax = shx + 0.15f * u + 0.62f * u * sinf(a), ay = shy - 0.62f * u * cosf(a) * -1;
        ay = shy + 0.62f * u * cosf(a);
        thick_line(shx + 0.15f * u, shy, ax, ay, aw, kit);
        disc_f(ax, ay, fmaxf(0.06f * u, 0.6f), SKIN);
        thick_line(shx - 0.15f * u, shy, shx - 0.35f * u, shy - 0.2f * u + 0.3f * u * cosf(a), aw, kit);
    } else {
        float swing = sinf(p->stride) * 0.25f;
        thick_line(shx - 0.16f * u, shy, shx - 0.22f * u + swing * u, shy + 0.5f * u, aw, kit);
        thick_line(shx + 0.16f * u, shy, shx + 0.22f * u - swing * u, shy + 0.5f * u, aw, kit);
        if (p->gloves) {
            disc_f(shx - 0.22f * u + swing * u, shy + 0.5f * u, fmaxf(0.09f * u, 0.8f), RGB(240, 240, 240));
            disc_f(shx + 0.22f * u - swing * u, shy + 0.5f * u, fmaxf(0.09f * u, 0.8f), RGB(240, 240, 240));
        }
    }
}

static void draw_stumps(float x0, float y, bool broken, float t)
{
    for (int i = -1; i <= 1; i++) {
        float ax, ay, bx2, by2, s;
        float x = x0 + i * 0.115f;
        if (!bv(x, y, 0, &ax, &ay, &s)) return;
        float tilt = broken ? (i * 0.25f + 0.1f) * fminf(t * 4, 1) : 0;
        bv(x + tilt * 0.6f, y, 0.71f, &bx2, &by2, NULL);
        thick_line(ax, ay, bx2, by2, fmaxf(0.04f * s, 0.8f), RGB(240, 230, 200));
    }
    float ax = 0, ay = 0, bx2 = 0, by2 = 0;
    float fly = broken ? fminf(t, 1.2f) : 0;
    bv(x0 - 0.12f - fly * 0.8f, y - fly * 2, 0.72f + fly * 1.2f - fly * fly * 1.2f, &ax, &ay, NULL);
    bv(x0 + 0.12f + fly * 0.6f, y - fly * 1.5f, 0.72f + fly * 1.4f - fly * fly * 1.3f, &bx2, &by2, NULL);
    thick_line(ax, ay, bx2, by2, 0.7f, RGB(250, 220, 120));
}

/* ======================================================================================
 *  Ball-by-ball play
 * ==================================================================================== */
enum { PH_AIM, PH_METER, PH_RUNUP, PH_FLIGHT, PH_FOLLOW, PH_FIELD, PH_DEAD };
static int ph;
static float ph_t;               /* time in phase */
static float rel_t;              /* time since release */
static float bowler_y;           /* bowler run-up position (broadcast view) */

/* batting input for the current ball */
static bool shot_on;             /* swing started */
static float shot_t;             /* rel_t when the swing started (can be negative: during the run-up) */
static int shot_type;            /* 0 DEF, 1 HIT, 2 LOFT */
static float shot_jx, shot_jy;   /* joystick when the shot was played */
static bool contacted, missed;
static const char *timing_txt;
static float timing_show;
static float ai_shot_at;         /* CPU batsman: rel_t to start the swing (or -99 leave) */
static int ai_shot_type;
static float ai_jx, ai_jy;

/* outcome of the ball */
static int ball_runs;            /* runs off the bat (or extras) this ball */
static bool ball_wide, ball_noball, ball_out, ball_four, ball_six, ball_legal;
static char banner[32];
static uint16_t banner_col;
static float banner_t;
static float stumps_t = -1;      /* broken stumps animation at the striker's end */
static int out_end = -1;

/* runners: P is the striker at the start of this ball, Q the non-striker */
static bool run_on;              /* currently running */
static float run_p;              /* progress of the current run 0..1 */
static int run_dir;              /* +1 going, -1 turning back */
static int runs_done;            /* completed runs this ball */
static float run_speed;
static bool ball_dead_pending;

/* thrown ball */
static bool thrown;
static float th_x0, th_y0, th_x1, th_y1, th_t, th_T;
static int th_end;
static int holder = -1;          /* fielder holding the ball */
static int chaser = -1, backup = -1;
static bool caught_try;          /* still in the air from the bat (catchable) */
static float catch_drop_t;

/* path prediction for fielders */
#define PATH_N 420
static float path_x[PATH_N], path_y[PATH_N], path_z[PATH_N];
static int path_len;
#define PATH_DT (1.0f / 60)

static void hit_step(ball_t *b, float dt, float *boundary_air)
{
    float v = sqrtf(b->vx * b->vx + b->vy * b->vy + b->vz * b->vz);
    float drag = 0.0045f * v;
    b->vx -= b->vx * drag * dt; b->vy -= b->vy * drag * dt; b->vz -= b->vz * drag * dt;
    b->vz -= GRAV * dt;
    b->x += b->vx * dt; b->y += b->vy * dt; b->z += b->vz * dt;
    if (b->z < 0.036f) {
        b->z = 0.036f;
        if (b->vz < -1.0f) { b->vz = -b->vz * 0.33f; b->vx *= 0.72f; b->vy *= 0.72f; b->bounced = true; b->nb++; }
        else {
            b->vz = 0;
            b->bounced = true;
            float h = sqrtf(b->vx * b->vx + b->vy * b->vy);
            float dec = (m_pitch == PITCH_FLAT ? 5.0f : 6.0f) * dt;
            if (h <= dec) { b->vx = b->vy = 0; }
            else { b->vx *= (h - dec) / h; b->vy *= (h - dec) / h; }
        }
    }
    (void)boundary_air;
}

static bool no_dismiss(void) { return m_free_hit || ball_noball; }
static float ball_r(const ball_t *b) { return hypotf(b->x, b->y - GROUND_CY); }

static void predict_path(void)
{
    ball_t b = ball;
    path_len = 0;
    for (int i = 0; i < PATH_N; i++) {
        path_x[i] = b.x; path_y[i] = b.y; path_z[i] = b.z;
        path_len++;
        if (ball_r(&b) > BOUNDARY) break;
        hit_step(&b, PATH_DT, NULL);
    }
}

static void field_place(void)
{
    const cr_player_t *bp = bowl_pl(inn[ci].bowler);
    bool spin = is_spinner(bp->bowl);
    fl[0].hx = offsign * -0.3f; fl[0].hy = spin ? -1.4f : -12.0f;            /* keeper */
    fl[1].hx = release_x() * 2; fl[1].hy = 17.5f;                             /* bowler after delivery */
    for (int i = 0; i < 9; i++) { fl[2 + i].hx = field[i][0] * offsign; fl[2 + i].hy = field[i][1]; }
    for (int i = 0; i < 11; i++) {
        fl[i].x = fl[i].tx = fl[i].hx; fl[i].y = fl[i].ty = fl[i].hy;
        fl[i].st = F_IDLE; fl[i].busy = 0; fl[i].anim = frand() * 6;
    }
}

/* AI captain: field for the situation */
static void ai_field(void)
{
    const cr_player_t *bp = bowl_pl(inn[ci].bowler);
    int left = m_overs * 6 - inn[ci].balls;
    if (is_spinner(bp->bowl) && !powerplay()) set_preset(FS_SPIN);
    else if (powerplay()) set_preset(FS_ATTACK);
    else if (left <= m_overs * 6 / 4 + 3) set_preset(FS_DEFENSIVE);
    else set_preset(FS_BALANCED);
}

static void sfx_bat(float q) { snd_play(900 + q * 500, 500, 70, 0.5f, 0.8f); snd_play(2200, 1500, 30, 0.2f, 0.4f * q); }
static void sfx_crowd(float k) { snd_play(700, 500, (int)(600 * k + 200), 1.0f, 0.35f * k + 0.15f); snd_play(500, 900, (int)(400 * k + 200), 0.8f, 0.25f * k); }
static void sfx_wicket(void) { snd_play(1500, 300, 120, 0.9f, 0.8f); sfx_crowd(1.0f); }

static void set_banner(const char *s, uint16_t c) { snprintf(banner, sizeof banner, "%s", s); banner_col = c; banner_t = 0; }

/* -------- scoring -------- */
static void add_bat_runs(int r)
{
    innings_t *I = &inn[ci];
    I->runs += r; I->br[I->striker] += r; I->wr[I->bowler] += r;
    if (r == 4) I->fours++;
    if (r == 6) I->sixes++;
}
static void add_extra(int r)
{
    innings_t *I = &inn[ci];
    I->runs += r; I->extras += r; I->wr[I->bowler] += r;
}

static void dismiss(int who_slot, const char *how, bool bowler_credit)
{
    innings_t *I = &inn[ci];
    I->wkts++;
    I->bst[who_slot] = 2;
    snprintf(I->how[who_slot], sizeof I->how[0], "%s", how);
    if (bowler_credit) I->ww[I->bowler]++;
    ball_out = true;
    sfx_wicket();
}

static void next_batsman(int out_slot)
{
    innings_t *I = &inn[ci];
    if (I->wkts >= 10 || I->next_bat > 10) return;
    int nb = I->next_bat++;
    I->bst[nb] = 1;
    if (I->striker == out_slot) I->striker = nb; else I->nonstriker = nb;
}

/* -------- start of a ball -------- */
static void start_ball(void)
{
    ph = PH_AIM; ph_t = 0; rel_t = 0;
    shot_on = contacted = missed = false;
    timing_txt = NULL; timing_show = 0;
    ball_runs = 0; ball_wide = ball_noball = ball_out = ball_four = ball_six = false; ball_legal = true;
    banner[0] = 0;
    stumps_t = -1; out_end = -1;
    run_on = false; run_p = 0; run_dir = 1; runs_done = 0; ball_dead_pending = false;
    thrown = false; holder = chaser = backup = -1; caught_try = false; catch_drop_t = 0;
    const cr_player_t *bp = bowl_pl(inn[ci].bowler);
    bowler_y = is_spinner(bp->bowl) ? 25.0f : 30.0f;
    if (!user_batting()) {
        /* the user is bowling: keep their field and last aim */
        if (dv.ty < 0.3f) { dv.tx = offsign * 0.15f; dv.ty = 6.0f; }
        int menu[4];
        int n = deliv_menu(bp->bowl, menu);
        bool ok = false;
        for (int i = 0; i < n; i++) if (menu[i] == dv.type) ok = true;
        if (!ok) dv.type = menu[0];
        if (is_spinner(bp->bowl) && dv.ty > 8) dv.ty = 4.5f;
    } else {
        ai_field();
    }
    field_place();
    memset(&ball, 0, sizeof ball);
    ball.y = 99;
}

/* AI bowler: choose a delivery */
static void ai_choose_delivery(void)
{
    const cr_player_t *bp = bowl_pl(inn[ci].bowler);
    int menu[4];
    int n = deliv_menu(bp->bowl, menu);
    dv.type = menu[(int)(frand() * n) % n];
    if (frand() < 0.45f) dv.type = menu[0];
    float r = frand();
    if (is_spinner(bp->bowl)) dv.ty = 3.6f + frand() * 2.4f;
    else if (r < 0.1f) dv.ty = 1.0f;                       /* yorker */
    else if (r < 0.2f) dv.ty = 10.5f;                      /* bouncer */
    else dv.ty = 5.0f + frand() * 3.0f;                    /* good length */
    dv.tx = offsign * (0.18f + frs() * 0.25f);
    float qm = m_diff == DIFF_EASY ? 0.55f : m_diff == DIFF_MED ? 0.68f : 0.76f;
    dv.meter = clampf(qm + frs() * 0.12f, 0.3f, 0.92f);
    dv.noball = frand() < 0.015f;
}

/* AI batsman: read the delivery and plan a shot */
static void ai_plan_shot(void)
{
    const cr_player_t *p = bat_pl(inn[ci].striker);
    innings_t *I = &inn[ci];
    float ab = p->bat_ab / 100.0f;
    int balls_left = m_overs * 6 - I->balls;
    float need_rr = ci == 1 ? (m_target - I->runs) * 6.0f / fmaxf(balls_left, 1) : 7.0f + (balls_left < 18 ? 4 : 0);
    float aggr = clampf((need_rr - 5) / 7.0f, 0, 1) * (I->wkts < 8 ? 1 : 0.5f) + (p->bat == BT_POWER ? 0.2f : 0);
    if (m_free_hit) aggr = 1;
    /* where the ball will be (read with some error) */
    float bx = arr_x + gauss() * (1.1f - ab) * 0.3f;
    float len = dv.ty;
    float off = bx * offsign;                              /* >0 outside off */
    ai_shot_type = 1;
    float ang;                                             /* screen angle: 90 deg = straight down the ground */
    if (len > 8.5f) ang = off > 0.3f ? 200 : -10;          /* short: cut or pull */
    else if (len < 1.6f) { ai_shot_type = 0; ang = 90; }   /* yorker: dig it out */
    else if (off > 0.35f) ang = 150;                       /* outside off: cover drive */
    else if (off < -0.2f) ang = 20;                        /* on the pads: flick */
    else ang = 90 + frs() * 30;
    if (offsign > 0) ang = 180 - ang;
    /* look for a gap near that angle */
    float best = ang, bestv = -1;
    for (int k = -3; k <= 3; k++) {
        float a = (ang + k * 12) * PI / 180;
        float dx = cosf(a), dy = sinf(a);
        float mind = 99;
        for (int i = 2; i < 11; i++) {
            float fx = fl[i].hx, fy = fl[i].hy;
            float along = fx * dx + fy * dy;
            if (along < 0) continue;
            float perp = fabsf(fx * dy - fy * dx);
            float score = perp / fmaxf(along, 8) * 30;
            if (score < mind) mind = score;
        }
        mind -= abs(k) * 1.5f;
        if (mind > bestv) { bestv = mind; best = ang + k * 12; }
    }
    ai_jx = cosf(best * PI / 180); ai_jy = sinf(best * PI / 180);
    if (ai_shot_type == 1 && aggr > 0.55f && frand() < aggr * 0.7f) ai_shot_type = 2;
    if (ai_shot_type == 1 && aggr < 0.25f && frand() < 0.4f) ai_shot_type = 0;
    if (off > 1.0f && frand() < 0.6f) { ai_shot_at = -99; return; }   /* leave it */
    float sigma = (m_diff == DIFF_EASY ? 0.13f : m_diff == DIFF_MED ? 0.095f : 0.07f) * (1.35f - ab);
    if (dv.type == DT_DOOSRA || dv.type == DT_GOOGLY) sigma *= 1.3f;
    ai_shot_at = t_arr - SWING_T + gauss() * sigma;
}

/* -------- contact -------- */
static void resolve_contact(float jx, float jy, int type)
{
    const cr_player_t *p = bat_pl(inn[ci].striker);
    float ab = p->bat_ab / 100.0f;
    float diff = shot_t + SWING_T - rel_t;                 /* <0 early, >0 late */
    float perfect = 0.030f + ab * 0.030f + (m_diff == DIFF_EASY ? 0.025f : m_diff == DIFF_HARD ? -0.008f : 0);
    if (!user_batting()) perfect = 0.03f + ab * 0.03f;
    float good = perfect * 2.3f, reach = 0.17f;
    float ad = fabsf(diff);
    bool reachable = fabsf(ball.x) < 1.35f && ball.z < 1.95f;
    if (!reachable || ad > reach) { missed = true; timing_txt = ad > reach ? (diff < 0 ? "TOO EARLY" : "TOO LATE") : "MISSED"; timing_show = 1.2f; return; }
    float power, rot;
    if (ad <= perfect) { power = 1.0f; rot = 0; timing_txt = "PERFECT"; }
    else if (ad <= good) { power = 0.8f; rot = 13; timing_txt = diff < 0 ? "EARLY" : "LATE"; }
    else { power = 0.52f; rot = 30; timing_txt = diff < 0 ? "TOO EARLY" : "TOO LATE"; }
    timing_show = 1.4f;
    /* aim: joystick in screen space; nothing held = back past the bowler */
    float ang;
    if (jx * jx + jy * jy < 0.09f) ang = PI / 2 + frs() * 0.15f;
    else ang = atan2f(jy, jx);
    /* early -> round towards the leg side, late -> towards the off side */
    float legdir = -offsign;
    float sgn = diff < 0 ? 1 : -1;
    float rotr = rot * PI / 180 * sgn;
    /* rotating towards +x (screen right) from a downward shot means decreasing the angle */
    ang += legdir > 0 ? -rotr : rotr;
    /* edge? */
    float edge_p = 0;
    if (power < 0.6f) edge_p = 0.3f;
    else if (power < 0.9f) edge_p = 0.08f;
    float off = ball.x * offsign;
    float across = (cosf(ang) * offsign > 0.3f && off < -0.1f) || (cosf(ang) * offsign < -0.3f && off > 0.4f) ? 0.12f : 0;
    edge_p += across;
    if (dv.type == DT_DOOSRA || dv.type == DT_GOOGLY) edge_p += 0.05f;
    if (ball.z > 1.35f && type != 0) edge_p += 0.1f;       /* bouncer */
    if (type == 0) edge_p *= 0.35f;
    edge_p *= 1.25f - ab * 0.5f;
    bool edge = frand() < edge_p;
    float in_v = sqrtf(ball.vx * ball.vx + ball.vy * ball.vy);
    float v, elev;
    if (edge) {
        timing_txt = "EDGED!";
        float ea = -PI / 2 + offsign * (0.15f + frand() * 0.45f);   /* behind, mostly to the off side */
        ang = ea;
        v = in_v * (0.45f + frand() * 0.3f);
        elev = 0.05f + frand() * 0.25f;
    } else {
        float hb = p->bat == BT_POWER ? 1.12f : p->bat == BT_RADICAL ? 1.06f : 1.0f;
        float base = type == 0 ? 7.0f : type == 1 ? 31.0f : 30.5f;
        v = base * power * (0.78f + ab * 0.28f) * (type == 0 ? 1 : hb) + in_v * 0.08f;
        if (dv.ty < 1.6f && type != 0) v *= 0.6f;          /* yorker is hard to get under */
        if (type == 0) elev = -0.12f;
        else if (type == 1) elev = ball.z > 1.2f ? 0.28f : 0.06f + frand() * 0.06f;
        else elev = power >= 1.0f ? 0.6f : power >= 0.8f ? 0.68f : 0.95f;
    }
    float h = v * cosf(elev);
    ball.vx = h * cosf(ang); ball.vy = h * sinf(ang); ball.vz = v * sinf(elev);
    ball.bounced = false; ball.nb = 0;
    contacted = true;
    caught_try = elev > 0.02f;
    sfx_bat(power);
    if (edge) snd_play(1800, 1200, 40, 0.3f, 0.5f);
    inn[ci].bb[inn[ci].striker]++;
}

/* -------- fielding -------- */
static int end_of(float y) { return y < PITCH_L / 2 ? 0 : 1; }
static float stumps_y(int e) { return e ? PITCH_L : 0; }

/* runner positions: P (on strike at the start of the ball) and Q */
static float runner_y(int who)
{
    int k = runs_done;
    int from = (who == 0) ? (k & 1) : !(k & 1);
    float p = run_on ? run_p : 0;
    float y0 = from ? PITCH_L - 1.0f : 1.0f, y1 = from ? 1.0f : PITCH_L - 1.0f;
    return y0 + (y1 - y0) * p;
}
static bool runner_home(int who)
{
    float y = runner_y(who);
    return y <= CREASE + 0.05f || y >= PITCH_L - CREASE - 0.05f;
}

static void pick_chasers(void)
{
    predict_path();
    float best = 1e9, second = 1e9;
    int bi = -1, si = -1, bk = path_len - 1, sk = path_len - 1;
    for (int i = 0; i < 11; i++) {
        if (i == 0 && ball.vy > 0 && ball.y > 3) continue;             /* keeper stays home for shots in front */
        float sp = fspeed * (i == 0 ? 0.8f : 1);
        int k;
        for (k = 0; k < path_len; k++) {
            float t = k * PATH_DT;
            if (path_z[k] > 2.6f) continue;
            float d = hypotf(path_x[k] - fl[i].x, path_y[k] - fl[i].y);
            if (d <= sp * fmaxf(t - 0.25f, 0) + 1.2f) break;
        }
        float t = k < path_len ? k * PATH_DT : 99 + hypotf(path_x[path_len - 1] - fl[i].x, path_y[path_len - 1] - fl[i].y);
        if (t < best) { second = best; si = bi; sk = bk; best = t; bi = i; bk = k < path_len ? k : path_len - 1; }
        else if (t < second) { second = t; si = i; sk = k < path_len ? k : path_len - 1; }
    }
    chaser = bi; backup = si;
    if (bi >= 0) { fl[bi].st = F_CHASE; fl[bi].tx = path_x[bk]; fl[bi].ty = path_y[bk]; }
    if (si >= 0) { fl[si].st = F_BACKUP; fl[si].tx = path_x[sk]; fl[si].ty = path_y[sk]; }
}

static void throw_ball(int from)
{
    /* throw to the end where a runner is in the most danger */
    int end = end_of(fl[from].y);
    float best = 1e9;
    for (int e = 0; e < 2; e++) {
        float d = hypotf(fl[from].x, fl[from].y - stumps_y(e));
        float tball = d / 28.0f + 0.15f;
        for (int w = 0; w < 2; w++) {
            if (!run_on) continue;
            float y = runner_y(w);
            int target = (run_dir > 0) ? ((w == 0) ? !(runs_done & 1) : (runs_done & 1)) : ((w == 0) ? (runs_done & 1) : !(runs_done & 1));
            if (target != e) continue;
            float tr = fabsf(y - (e ? PITCH_L - CREASE : CREASE)) / run_speed;
            if (tr - tball < best) { best = tr - tball; end = e; }
        }
    }
    if (!run_on) end = fl[from].y < PITCH_L / 2 + 6 ? 0 : 1;
    thrown = true;
    th_x0 = fl[from].x; th_y0 = fl[from].y;
    th_x1 = (end ? fl[1].hx * 0.2f : 0.3f * -offsign); th_y1 = end ? PITCH_L + 0.4f : -0.6f;
    th_T = hypotf(th_x1 - th_x0, th_y1 - th_y0) / 28.0f + 0.05f;
    th_t = 0; th_end = end;
    holder = -1;
    fl[from].st = F_HOME;
    snd_play(500, 700, 60, 0.4f, 0.3f);
}

static void finish_ball(void) { ph = PH_DEAD; ph_t = 0; }

static void run_out_check(int end)
{
    for (int w = 0; w < 2; w++) {
        float y = runner_y(w);
        if (end_of(y) != end || runner_home(w)) continue;
        if (!run_on) continue;
        innings_t *I = &inn[ci];
        int slot = (w == 0) ? I->striker : I->nonstriker;
        dismiss(slot, "RUN OUT", false);
        set_banner("RUN OUT!", RGB(255, 80, 60));
        out_end = end;
        run_on = false;
        /* the out batsman is replaced at the end he was running to; the runs completed count */
        if (runs_done & 1) { int t = I->striker; I->striker = I->nonstriker; I->nonstriker = t; runs_done = 0; }
        next_batsman(slot);
        finish_ball();
        return;
    }
}

/* CPU runner decisions */
static bool cpu_should_run(void)
{
    if (holder >= 0 || thrown) return false;
    if (chaser < 0) return true;
    float d = hypotf(ball.x - fl[chaser].x, ball.y - fl[chaser].y);
    float spd = hypotf(ball.vx, ball.vy);
    float t_fielder = d / (fspeed + fmaxf(0, spd * 0.6f)) + 0.45f;
    float farthest = 0;
    for (int e = 0; e < 2; e++) farthest = fmaxf(farthest, hypotf(ball.x, ball.y - stumps_y(e)));
    float t_ball = t_fielder + farthest / 28.0f;
    float t_run = RUN_LEN / run_speed + 0.2f;
    float margin = m_diff == DIFF_HARD ? 0.3f : 0.5f;
    innings_t *I = &inn[ci];
    if (ci == 1 && (m_overs * 6 - I->balls) <= 2) margin -= 0.4f;
    return t_ball > t_run + margin;
}

static void field_update(float dt)
{
    /* ball */
    if (thrown) {
        th_t += dt;
        float k = fminf(th_t / th_T, 1);
        ball.x = th_x0 + (th_x1 - th_x0) * k;
        ball.y = th_y0 + (th_y1 - th_y0) * k;
        ball.z = 1.2f + sinf(k * PI) * th_T * 3.0f;
        if (k >= 1) {
            thrown = false;
            holder = th_end ? 1 : 0;
            fl[holder].x = th_x1; fl[holder].y = th_y1;
            run_out_check(th_end);
            if (ph == PH_FIELD) ball_dead_pending = true;
        }
    } else if (holder < 0) {
        for (int i = 0; i < 4; i++) hit_step(&ball, dt / 4, NULL);
        if (ball_r(&ball) > BOUNDARY) {
            if (!ball.bounced) { ball_six = true; set_banner("SIX!", RGB(255, 210, 40)); sfx_crowd(1.4f); }
            else { ball_four = true; set_banner("FOUR!", RGB(80, 200, 255)); sfx_crowd(1.0f); }
            ball_runs = ball_six ? 6 : 4;
            run_on = false; runs_done = 0;
            finish_ball();
            return;
        }
        if (caught_try && ball.bounced) caught_try = false;
    } else {
        ball.x = fl[holder].x; ball.y = fl[holder].y; ball.z = 1.0f;
    }

    /* fielders */
    for (int i = 0; i < 11; i++) {
        fielder_t *f = &fl[i];
        if (f->busy > 0) { f->busy -= dt; continue; }
        float tx = f->tx, ty = f->ty, sp = fspeed;
        if (f->st == F_CHASE && holder < 0 && !thrown) {
            /* re-aim at the ball's predicted spot if it is slow, otherwise straight at it */
            float bs = hypotf(ball.vx, ball.vy);
            if (bs < 6) { tx = ball.x + ball.vx * 0.3f; ty = ball.y + ball.vy * 0.3f; }
        } else if (f->st == F_BACKUP) sp *= 0.8f;
        else if (f->st == F_HOME || f->st == F_IDLE) {
            tx = f->hx; ty = f->hy; sp *= 0.5f;
            if (i == 0) { tx = 0.3f * -offsign; ty = -0.6f; sp = fspeed; }
            if (i == 1) { tx = 0.4f; ty = PITCH_L + 0.4f; sp = fspeed; }
            if (f->st == F_IDLE && i >= 2) { tx = f->x + (ball.x - f->x) * 0.02f; ty = f->y + (ball.y - f->y) * 0.02f; }
        }
        float dx = tx - f->x, dy = ty - f->y, d = hypotf(dx, dy);
        if (d > 0.05f) {
            float m = fminf(d, sp * dt);
            f->x += dx / d * m; f->y += dy / d * m;
            f->anim += dt * 10;
        }
        /* reaching the ball */
        if (holder < 0 && !thrown && (f->st == F_CHASE || f->st == F_BACKUP || i <= 1)) {
            float bd = hypotf(ball.x - f->x, ball.y - f->y);
            if (bd < 1.2f && ball.z < 2.6f) {
                if (caught_try && !ball.bounced) {
                    float drop = m_diff == DIFF_EASY ? 0.08f : m_diff == DIFF_MED ? 0.12f : 0.18f;
                    if (!user_batting()) drop = m_diff == DIFF_EASY ? 0.25f : m_diff == DIFF_MED ? 0.14f : 0.07f;
                    float sp3 = sqrtf(ball.vx * ball.vx + ball.vy * ball.vy + ball.vz * ball.vz);
                    if (sp3 > 24) drop += 0.15f;
                    if (frand() >= drop && !no_dismiss()) {
                        innings_t *I = &inn[ci];
                        char how[24];
                        snprintf(how, sizeof how, i == 0 ? "CT KEEPER" : "CAUGHT");
                        int slot = I->striker;
                        dismiss(slot, how, true);
                        set_banner(i == 0 ? "CAUGHT BEHIND!" : "CAUGHT!", RGB(255, 80, 60));
                        holder = i;
                        run_on = false;
                        if (runs_done & 1) { int t = I->striker; I->striker = I->nonstriker; I->nonstriker = t; }
                        runs_done = 0;
                        next_batsman(slot);
                        finish_ball();
                        return;
                    }
                    /* dropped */
                    set_banner("DROPPED!", RGB(255, 200, 80));
                    ball.vx *= -0.15f; ball.vy *= -0.15f; ball.vz = 1.5f;
                    caught_try = false;
                    f->busy = 0.6f;
                    snd_play(300, 200, 120, 0.5f, 0.4f);
                    continue;
                }
                holder = i;
                f->st = F_HOLD;
                f->busy = 0.3f + hypotf(ball.vx, ball.vy) * 0.01f;
                ball.vx = ball.vy = ball.vz = 0;
            }
        }
    }
    if (holder >= 0 && fl[holder].busy <= 0 && ph == PH_FIELD) {
        bool at_stumps = (holder == 0 && fabsf(fl[0].y) < 2) || (holder == 1 && fabsf(fl[1].y - PITCH_L) < 2);
        if (at_stumps) {
            run_out_check(holder == 0 ? 0 : 1);
            if (ph == PH_FIELD) ball_dead_pending = true;
        } else throw_ball(holder);
    }

    /* runners */
    if (run_on) {
        run_p += run_dir * run_speed * dt / RUN_LEN;
        if (run_p >= 1) {
            run_on = false; run_p = 0; runs_done++;
            snd_play(600, 800, 40, 0, 0.25f);
        } else if (run_p <= 0) {
            run_on = false; run_p = 0; run_dir = 1;
        }
    }
    bool auto_run = !user_batting() || SV.autorun;
    if (!run_on && !ball_dead_pending && auto_run && runs_done < 4 && cpu_should_run()) { run_on = true; run_dir = 1; run_p = 0.001f; }
    if (run_on && auto_run && run_dir > 0 && run_p < 0.35f && (holder >= 0 || thrown) && !cpu_should_run()) {
        /* sent back */
        float t_left = (1 - run_p) * RUN_LEN / run_speed;
        if (t_left > 1.2f) run_dir = -1;
    }
    if (ball_dead_pending && !run_on) finish_ball();
    if (ball_dead_pending && run_on && runner_home(0) && runner_home(1)) finish_ball();
}

/* -------- the delivery in the broadcast view -------- */
static bool lbw_pitched_ok(void)
{
    /* not out if it pitched outside leg stump */
    float pitch_x = dv.tx;   /* approximate pitch spot */
    return pitch_x * -offsign < 0.2f;
}

static void flight_update(float dt)
{
    rel_t += dt;
    bool prev_contact_side = ball.y > CONTACT_Y;
    for (int i = 0; i < 4; i++) {
        if (contacted) hit_step(&ball, dt / 4, NULL);
        else deliv_step(&ball, dt / 4);
    }
    /* the CPU batsman swings */
    if (!user_batting() && !shot_on && ai_shot_at > -50 && rel_t >= ai_shot_at) {
        shot_on = true; shot_t = rel_t; shot_type = ai_shot_type; shot_jx = ai_jx; shot_jy = ai_jy;
    }
    if (!contacted && !missed && prev_contact_side && ball.y <= CONTACT_Y) {
        if (shot_on) resolve_contact(shot_jx, shot_jy, shot_type);
        else missed = true;
        if (contacted) { ph = PH_FOLLOW; ph_t = 0; return; }
    }
    if (!contacted) {
        innings_t *I = &inn[ci];
        /* pads */
        if (ball.y < 0.35f && ball.y > 0.1f && fabsf(ball.x) < 0.28f && ball.z < 0.85f && stumps_t < 0 && !ball_out && ball.vy < 0) {
            /* would it have hit the stumps? */
            ball_t b = ball;
            while (b.y > 0) deliv_step(&b, 1.0f / 240);
            bool hitting = fabsf(b.x) < 0.15f && b.z < 0.75f;
            ball.vy *= -0.15f; ball.vx *= 0.3f; ball.vz = 1.0f;
            snd_play(300, 250, 60, 0.6f, 0.5f);
            if (hitting && lbw_pitched_ok() && !no_dismiss() && frand() < 0.85f) {
                I->bb[I->striker]++;
                dismiss(I->striker, "LBW", true);
                set_banner("OUT! LBW", RGB(255, 80, 60));
                next_batsman(I->striker);
                finish_ball();
            } else {
                I->bb[I->striker]++;
                set_banner(hitting ? "NOT OUT" : "OFF THE PADS", WHITE);
                finish_ball();
            }
            return;
        }
        /* stumps */
        if (ball.y <= 0 && ball.vy < 0 && stumps_t < 0 && fabsf(ball.x) < 0.15f && ball.z < 0.75f) {
            stumps_t = 0;
            ball.vy *= -0.1f; ball.vx *= 0.3f;
            I->bb[I->striker]++;
            if (!no_dismiss()) {
                dismiss(I->striker, "BOWLED", true);
                set_banner("BOWLED!", RGB(255, 80, 60));
                next_batsman(I->striker);
            } else set_banner("FREE HIT - NOT OUT", WHITE);
            finish_ball();
            return;
        }
        /* past the batsman: wide or dot */
        if (ball.y < -1.0f) {
            float xo = ball.x * offsign;
            bool wide = (xo > 1.05f || xo < -0.8f) && !shot_on;
            if (wide) { ball_wide = true; ball_legal = false; add_extra(1); set_banner("WIDE", RGB(255, 230, 120)); }
            else { I->bb[I->striker]++; set_banner(shot_on ? "BEATEN!" : "LEFT ALONE", RGB(220, 220, 220)); }
            ph = PH_DEAD; ph_t = -0.6f;
            return;
        }
    }
}

/* -------- end of a ball: bookkeeping -------- */
static bool innings_over(void)
{
    innings_t *I = &inn[ci];
    if (I->wkts >= 10) return true;
    if (I->balls >= m_overs * 6) return true;
    if (ci == 1 && I->runs >= m_target) return true;
    return false;
}

static bool need_bowler;   /* the user must pick the next bowler */

static void ai_pick_bowler(void)
{
    innings_t *I = &inn[ci];
    int best = -1;
    float bs = -1;
    for (int s = 0; s < 11; s++) {
        const cr_player_t *p = bowl_pl(s);
        if (s == I->last_bowler && m_overs > 1) continue;
        if (I->wb[s] / 6 >= max_overs_per_bowler()) continue;
        float sc = p->bowl_ab + frand() * 12 - (p->bowl == BW_NONE ? 40 : 0);
        if (is_spinner(p->bowl) && powerplay()) sc -= 12;
        if (sc > bs) { bs = sc; best = s; }
    }
    if (best < 0) best = I->last_bowler >= 0 ? (I->last_bowler + 1) % 11 : 10;
    I->bowler = best;
}

static void end_of_ball(void)
{
    innings_t *I = &inn[ci];
    if (!ball_out || run_on) {}
    if (ball_noball) { add_extra(1); ball_legal = false; }
    int r = ball_runs + (ball_four || ball_six ? 0 : runs_done);
    if (!ball_wide) add_bat_runs(r);
    if (ball_legal) { I->balls++; I->wb[I->bowler]++; }
    bool was_free = m_free_hit;
    m_free_hit = ball_noball;
    (void)was_free;
    if ((r & 1) && !ball_four && !ball_six) { int t = I->striker; I->striker = I->nonstriker; I->nonstriker = t; }
    if (ball_legal && I->balls % 6 == 0 && I->balls > 0 && !innings_over()) {
        int t = I->striker; I->striker = I->nonstriker; I->nonstriker = t;
        I->last_bowler = I->bowler;
        if (user_batting()) ai_pick_bowler();
        else need_bowler = true;
    }
}

/* ======================================================================================
 *  Drawing
 * ==================================================================================== */
static uint16_t bat_kit(void) { return kitc(CR_TEAM[side_team[bat_side()]].kit); }
static uint16_t bat_trim(void) { return kitc(CR_TEAM[side_team[bat_side()]].trim); }
static uint16_t bowl_kit(void) { return kitc(CR_TEAM[side_team[bowl_side()]].kit); }
static uint16_t bowl_trim(void) { return kitc(CR_TEAM[side_team[bowl_side()]].trim); }

typedef struct { float y; int kind, idx; } drawable_t;
enum { DK_FIELDER, DK_STRIKER, DK_NONSTRIKER, DK_BOWLER, DK_UMPIRE, DK_STUMPS0, DK_STUMPS1, DK_BALL };

static float batsman_bat_angle(void)
{
    if (!shot_on) {
        if (ph >= PH_FLIGHT || (ph == PH_RUNUP && ph_t > 0.5f)) return 1.4f;   /* back-lift */
        return 0.25f;
    }
    float k = (rel_t - shot_t) / SWING_T;
    float follow = shot_type == 0 ? 0.3f : shot_type == 2 ? -2.6f : -2.1f;
    float start = shot_type == 0 ? 1.0f : 2.4f;
    if (k < 1) return start + (0.0f - start) * fmaxf(k, 0);
    k = fminf((k - 1) * 2.5f, 1);
    return follow * k;
}

static void draw_broadcast(void)
{
    blit(bg_bv);
    innings_t *I = &inn[ci];
    drawable_t L[24];
    int n = 0;
    for (int i = 0; i < 11; i++) {
        if (i == 1) continue;          /* the bowler is drawn separately */
        L[n++] = (drawable_t){ fl[i].y, DK_FIELDER, i };
    }
    L[n++] = (drawable_t){ 0.2f, DK_STRIKER, 0 };
    L[n++] = (drawable_t){ PITCH_L - 0.5f, DK_NONSTRIKER, 0 };
    L[n++] = (drawable_t){ bowler_y, DK_BOWLER, 0 };
    L[n++] = (drawable_t){ PITCH_L + 2.4f, DK_UMPIRE, 0 };
    L[n++] = (drawable_t){ -0.01f, DK_STUMPS0, 0 };
    L[n++] = (drawable_t){ PITCH_L, DK_STUMPS1, 0 };
    if (ph >= PH_RUNUP && ball.y < 40) L[n++] = (drawable_t){ ball.y, DK_BALL, 0 };
    for (int a = 1; a < n; a++)
        for (int b = a; b > 0 && L[b].y < L[b - 1].y; b--) { drawable_t t = L[b]; L[b] = L[b - 1]; L[b - 1] = t; }

    /* bowling aim marker on the pitch */
    if ((ph == PH_AIM || ph == PH_METER) && !user_batting()) {
        float mx, my, s;
        if (bv(dv.tx, dv.ty, 0, &mx, &my, &s)) {
            float r = 0.32f * s;
            ellipse_blend_f(mx, my, r + 1, r * 0.55f + 1, RGB(255, 60, 40));
            ellipse_f(mx, my, r * 0.5f, r * 0.3f, RGB(255, 230, 80));
            thick_line(mx - r * 1.6f, my, mx + r * 1.6f, my, 0.6f, WHITE);
            thick_line(mx, my - r, mx, my + r, 0.6f, WHITE);
        }
    }
    /* pitch spot while batting (setting) */
    if (user_batting() && SV.spot && ph >= PH_RUNUP && ph <= PH_FLIGHT && rel_t < 0.6f && ph_t > 0.2f) {
        float mx, my, s;
        if (bv(dv.tx, dv.ty, 0, &mx, &my, &s)) ellipse_blend_f(mx, my, 0.3f * s, 0.16f * s, RGB(255, 255, 255));
    }

    for (int i = 0; i < n; i++) {
        float sx, sy, s;
        switch (L[i].kind) {
        case DK_FIELDER: {
            fielder_t *f = &fl[L[i].idx];
            if (!bv(f->x, f->y, 0, &sx, &sy, &s) || sx < -20 || sx > 420 || sy < -10) break;
            pose_t p = { NAN, f->anim, L[i].idx == 0 ? 0.8f : 0.35f, NAN, 0, false, false, L[i].idx == 0 };
            if (ph == PH_FIELD) p.crouch = 0.1f;
            draw_figure(sx, sy, s, &p, bowl_kit(), bowl_trim());
            break;
        }
        case DK_STRIKER: {
            if (!bv(0.45f * -offsign, 0.15f, 0, &sx, &sy, &s)) break;
            pose_t p = { batsman_bat_angle(), 0, 0.25f, NAN, offsign * 0.05f, true, false, true };
            if (ball_out && ph == PH_DEAD && stumps_t < 0 && ph_t > 0.6f) { p.bat = 0.1f; p.crouch = 0; }
            draw_figure(sx, sy, s, &p, bat_kit(), bat_trim());
            break;
        }
        case DK_NONSTRIKER: {
            float back = ph >= PH_RUNUP && ph <= PH_FOLLOW ? fminf(rel_t + 0.5f, 1.2f) : 0;
            if (!bv(1.1f * -offsign * -1, PITCH_L - 0.6f - back, 0, &sx, &sy, &s)) break;
            pose_t p = { 0.3f, back * 3, 0.1f, NAN, 0, true, false, true };
            draw_figure(sx, sy, s, &p, bat_kit(), bat_trim());
            break;
        }
        case DK_BOWLER: {
            float bx = release_x() * 2.4f;
            if (!bv(bx, bowler_y, 0, &sx, &sy, &s)) break;
            pose_t p = { NAN, 0, 0, NAN, 0, false, true, false };
            if (ph == PH_RUNUP) {
                p.stride = ph_t * 14;
                float k = ph_t / (is_spinner(bowl_pl(I->bowler)->bowl) ? 0.95f : 1.3f);
                if (k > 0.75f) p.arm = (k - 0.75f) / 0.25f * PI;
            } else if (ph >= PH_FLIGHT) { p.arm = fminf(PI + rel_t * 8, 2 * PI); p.stride = 3; }
            draw_figure(sx, sy, s, &p, bowl_kit(), bowl_trim());
            break;
        }
        case DK_UMPIRE: {
            if (!bv(0.2f * offsign, PITCH_L + 2.4f, 0, &sx, &sy, &s)) break;
            pose_t p = { NAN, 0, 0.1f, NAN, 0, false, true, false };
            bool finger = ball_out && ph == PH_DEAD && ph_t > 0.3f;
            if (finger) p.arm = PI * 0.95f;
            draw_figure(sx, sy, s, &p, RGB(30, 30, 40), RGB(240, 240, 240));
            float hx, hy;
            bv(0.2f * offsign, PITCH_L + 2.4f, 1.72f, &hx, &hy, NULL);
            ellipse_f(hx, hy - 1, 0.2f * s, 0.06f * s + 0.5f, RGB(245, 245, 240));   /* white hat */
            break;
        }
        case DK_STUMPS0: draw_stumps(0, 0, stumps_t >= 0, stumps_t); break;
        case DK_STUMPS1: draw_stumps(0, PITCH_L, false, 0); break;
        case DK_BALL: {
            float gx, gy, bx, by;
            if (!bv(ball.x, ball.y, 0, &gx, &gy, &s)) break;
            bv(ball.x, ball.y, ball.z, &bx, &by, NULL);
            ellipse_blend_f(gx, gy, fmaxf(0.06f * s, 1.0f), fmaxf(0.03f * s, 0.6f), BLACK);
            float r = fmaxf(0.045f * s, 1.25f);
            disc_f(bx, by, r, RGB(250, 250, 250));
            disc_f(bx - r * 0.3f, by - r * 0.3f, r * 0.45f, WHITE);
            break;
        }
        }
    }
}

static void draw_field_view(void)
{
    blit(bg_fv);
    float sx, sy;
    /* stumps */
    for (int e = 0; e < 2; e++) {
        fv(0, stumps_y(e), 0, &sx, &sy);
        bool br = out_end == e;
        rect((int)sx - 1, (int)sy - (br ? 1 : 4), 3, br ? 2 : 4, RGB(240, 230, 200));
    }
    /* fielders */
    for (int i = 0; i < 11; i++) {
        fielder_t *f = &fl[i];
        fv(f->x, f->y, 0, &sx, &sy);
        pose_t p = { NAN, f->anim, 0, NAN, 0, false, false, i == 0 };
        draw_figure(sx, sy, 6.5f, &p, bowl_kit(), bowl_trim());
        if (i == chaser && ph == PH_FIELD) ring((int)sx, (int)sy - 6, 7, RGB(255, 255, 120));
    }
    /* runners */
    for (int w = 0; w < 2; w++) {
        float y = runner_y(w);
        fv(w == 0 ? 0.6f * -offsign : 0.6f * offsign, y, 0, &sx, &sy);
        pose_t p = { 0.6f, run_on ? (run_p * 40) : 0, 0, NAN, 0, true, false, true };
        draw_figure(sx, sy, 6.5f, &p, bat_kit(), bat_trim());
    }
    /* umpire */
    fv(0.8f * offsign, PITCH_L + 2.5f, 0, &sx, &sy);
    pose_t up = { NAN, 0, 0, NAN, 0, false, false, false };
    draw_figure(sx, sy, 6.5f, &up, RGB(30, 30, 40), WHITE);
    /* ball and its shadow */
    float gx, gy, bx, by;
    fv(ball.x, ball.y, 0, &gx, &gy);
    fv(ball.x, ball.y, ball.z, &bx, &by);
    ellipse_blend_f(gx, gy, 2.2f, 1.0f, BLACK);
    disc_f(bx, by, 1.8f, WHITE);
    disc_f(bx, by, 1.0f, RGB(255, 60, 60));
}

/* ---------------- HUD ---------------- */
static void over_str(char *b, int balls) { snprintf(b, 8, "%d.%d", (balls / 6) % 1000, balls % 6); }

static void draw_minimap(int cx, int cy, int r)
{
    disc(cx, cy, r + 2, RGB(20, 50, 20));
    disc(cx, cy, r, RGB(60, 130, 50));
    ring(cx, cy, (int)(r * CIRCLE_R / BOUNDARY), RGB(150, 200, 140));
    float k = r / BOUNDARY;
    rect(cx - 1, cy - (int)(GROUND_CY * k), 2, (int)(PITCH_L * k), RGB(220, 200, 150));
    for (int i = 0; i < 11; i++) {
        int x = cx + (int)(fl[i].hx * k), y = cy + (int)((fl[i].hy - GROUND_CY) * k);
        disc(x, y, 1, i == 0 ? RGB(255, 230, 80) : WHITE);
    }
}

static void draw_hud(void)
{
    innings_t *I = &inn[ci];
    const cr_team_t *bt = &CR_TEAM[I->team];
    char b[64], o[16];
    /* score panel */
    round_rect(4, 4, 152, 24, 5, RGB(15, 20, 35));
    rect(4, 4, 6, 24, kitc(bt->kit));
    over_str(o, I->balls);
    sprintf(b, "%s %d/%d", bt->code, I->runs, I->wkts);
    text_shadow(14, 9, b, text_width(b, 2) > 92 ? 1 : 2, WHITE);
    sprintf(b, "OV %s/%d", o, m_overs);
    text(110, 8, b, 1, RGB(200, 220, 255));
    float rr = I->balls ? I->runs * 6.0f / I->balls : 0;
    sprintf(b, "RR %.1f", rr);
    text(110, 18, b, 1, RGB(170, 190, 220));
    /* situation */
    if (ci == 1) {
        int need = m_target - I->runs, left = m_overs * 6 - I->balls;
        round_rect(162, 4, 150, 24, 5, RGB(15, 20, 35));
        if (need > 0) sprintf(b, "NEED %d OFF %d", need, left);
        else sprintf(b, "TARGET REACHED");
        text(168, 8, b, 1, RGB(255, 220, 120));
        sprintf(b, "RRR %.1f  WKTS %d", left ? need * 6.0f / left : 0.0f, 10 - I->wkts);
        text(168, 18, b, 1, RGB(200, 210, 230));
    } else {
        round_rect(162, 4, 110, 24, 5, RGB(15, 20, 35));
        text(168, 8, "1ST INNINGS", 1, RGB(255, 220, 120));
        if (powerplay()) text(168, 18, "POWERPLAY", 1, RGB(120, 220, 255));
        else { sprintf(b, "PITCH %s", PITCH_NAME[m_pitch]); text(168, 18, b, 1, RGB(200, 210, 230)); }
    }
    if (m_free_hit) { round_rect(166, 30, 70, 14, 4, RGB(220, 40, 40)); text_center(201, 33, "FREE HIT", 1, WHITE); }
    /* pause */
    round_rect(SCR_W - 26, 4, 22, 22, 5, RGB(15, 20, 35));
    rect(SCR_W - 20, 9, 3, 12, WHITE); rect(SCR_W - 13, 9, 3, 12, WHITE);
    /* batsmen and bowler strip */
    const cr_player_t *s = bat_pl(I->striker), *ns = bat_pl(I->nonstriker), *bw = bowl_pl(I->bowler);
    round_rect(110, SCR_H - 30, 180, 27, 5, RGB(15, 20, 35));
    sprintf(b, "%.10s* %d(%d)", surname(s->name), I->br[I->striker], I->bb[I->striker]);
    text(115, SCR_H - 27, b, 1, WHITE);
    sprintf(b, "%.10s %d(%d)", surname(ns->name), I->br[I->nonstriker], I->bb[I->nonstriker]);
    text(115, SCR_H - 16, b, 1, RGB(190, 190, 200));
    sprintf(b, "%.9s", surname(bw->name));
    text(212, SCR_H - 27, b, 1, RGB(255, 220, 120));
    over_str(o, I->wb[I->bowler]);
    sprintf(b, "%s-%d-%d", o, I->wr[I->bowler], I->ww[I->bowler]);
    text(212, SCR_H - 16, b, 1, RGB(200, 200, 210));
}

/* ======================================================================================
 *  Touch controls (multi-touch: joystick and buttons together)
 * ==================================================================================== */
static touch_state_t T0, T1;
static void mt_update(void) { T1 = T0; input_touches(&T0); }
static bool fin_c(const touch_state_t *t, int cx, int cy, int r)
{
    for (int i = 0; i < t->n; i++) { int dx = t->x[i] - cx, dy = t->y[i] - cy; if (dx * dx + dy * dy <= r * r) return true; }
    return false;
}
static bool fin_r(const touch_state_t *t, int x, int y, int w, int h)
{
    for (int i = 0; i < t->n; i++) if (t->x[i] >= x && t->x[i] < x + w && t->y[i] >= y && t->y[i] < y + h) return true;
    return false;
}
static bool press_c(int cx, int cy, int r) { return fin_c(&T0, cx, cy, r) && !fin_c(&T1, cx, cy, r); }
static bool press_r(int x, int y, int w, int h) { return fin_r(&T0, x, y, w, h) && !fin_r(&T1, x, y, w, h); }

#define JOY_X 58
#define JOY_Y 180
#define JOY_R 36
static float joy_x, joy_y;
static bool joy_on;
static void joy_read(void)
{
    joy_on = false;
    for (int i = 0; i < T0.n; i++) {
        float dx = T0.x[i] - JOY_X, dy = T0.y[i] - JOY_Y;
        if (T0.x[i] > 150 || dx * dx + dy * dy > 80 * 80) continue;
        float l = sqrtf(dx * dx + dy * dy) / JOY_R;
        if (l > 1) { dx /= l; dy /= l; }
        joy_x = dx / JOY_R; joy_y = dy / JOY_R;
        joy_on = true;
        return;
    }
    joy_x = joy_y = 0;
}
static void draw_joystick(const char *label)
{
    disc_blend(JOY_X, JOY_Y, JOY_R + 6, BLACK);
    ring(JOY_X, JOY_Y, JOY_R + 6, RGB(200, 230, 200));
    ring(JOY_X, JOY_Y, JOY_R + 5, RGB(120, 160, 120));
    for (int a = 0; a < 8; a++) {
        float ang = a * PI / 4;
        disc_f(JOY_X + cosf(ang) * (JOY_R - 2), JOY_Y + sinf(ang) * (JOY_R - 2), 1.2f, RGB(220, 240, 220));
    }
    float kx = JOY_X + joy_x * JOY_R, ky = JOY_Y + joy_y * JOY_R;
    disc_f(kx + 1, ky + 2, 15, RGB(20, 30, 20));
    disc_f(kx, ky, 15, joy_on ? RGB(250, 250, 250) : RGB(210, 215, 220));
    disc_f(kx - 3, ky - 4, 7, WHITE);
    text_center(JOY_X, JOY_Y + JOY_R + 9, label, 1, WHITE);
}
static void round_btn(int cx, int cy, int r, const char *s, uint16_t c, bool lit)
{
    disc(cx + 1, cy + 2, r, RGB(10, 15, 10));
    disc(cx, cy, r, lit ? shade565(c, 1.3f) : c);
    ring(cx, cy, r, WHITE);
    disc_blend(cx - r / 3, cy - r / 3, r / 2, WHITE);
    text_center(cx, cy - 4, s, 1, WHITE);
}

/* ---------------- screens used during a match ---------------- */
static void panel(int x, int y, int w, int h)
{
    round_rect(x, y, w, h, 8, RGB(12, 18, 32));
    round_rect(x + 2, y + 2, w - 4, h - 4, 7, RGB(26, 36, 60));
}
static void btn(int x, int y, int w, int h, const char *s, uint16_t c)
{
    round_rect(x, y + 2, w, h, 6, RGB(8, 10, 18));
    round_rect(x, y, w, h, 6, c);
    rect_blend(x + 3, y + 2, w - 6, h / 3, WHITE);
    text_center(x + w / 2, y + h / 2 - 4, s, 1, WHITE);
}

static void field_editor(bool in_match);

static void bowler_select(void)
{
    innings_t *I = &inn[ci];
    int cand[11], n = 0;
    for (int s = 0; s < 11; s++) {
        const cr_player_t *p = bowl_pl(s);
        if (p->bowl == BW_NONE && p->bowl_ab < 40) continue;
        cand[n++] = s;
    }
    for (int a = 1; a < n; a++)
        for (int b = a; b > 0 && bowl_pl(cand[b])->bowl_ab > bowl_pl(cand[b - 1])->bowl_ab; b--) { int t = cand[b]; cand[b] = cand[b - 1]; cand[b - 1] = t; }
    if (n > 7) n = 7;
    while (true) {
        input_update();
        draw_broadcast();
        draw_hud();
        rect_dark(0, 0, SCR_W, SCR_H, 120);
        panel(60, 26, 280, 40 + n * 24);
        text_center(200, 34, "CHOOSE THE BOWLER", 1, RGB(255, 220, 120));
        static const char *BT[] = { "-", "FAST", "FAST-MED", "SPIN", "OFF SPIN", "LEG SPIN", "LEFT-ARM SPIN" };
        for (int i = 0; i < n; i++) {
            const cr_player_t *p = bowl_pl(cand[i]);
            int y = 50 + i * 24;
            bool ok = cand[i] != I->last_bowler && I->wb[cand[i]] / 6 < max_overs_per_bowler();
            round_rect(68, y, 264, 21, 5, ok ? RGB(50, 70, 110) : RGB(40, 40, 50));
            char b[48], o[8];
            sprintf(b, "%.16s", p->name);
            text(74, y + 7, b, 1, ok ? WHITE : RGB(120, 120, 130));
            text(186, y + 7, BT[p->bowl], 1, ok ? RGB(160, 220, 255) : RGB(110, 110, 120));
            over_str(o, I->wb[cand[i]]);
            sprintf(b, "%s-%d-%d %d", o, I->wr[cand[i]], I->ww[cand[i]], p->bowl_ab);
            text(262, y + 7, b, 1, ok ? RGB(255, 230, 150) : RGB(110, 110, 120));
        }
        plat_present();
        for (int i = 0; i < n; i++) {
            bool ok = cand[i] != I->last_bowler && I->wb[cand[i]] / 6 < max_overs_per_bowler();
            if (ok && tap_in(68, 50 + i * 24, 264, 21)) { I->bowler = cand[i]; snd_play(700, 900, 60, 0, 0.4f); return; }
        }
        /* nobody legal in the list (tiny overs games): any other bowler */
        bool any = false;
        for (int i = 0; i < n; i++) if (cand[i] != I->last_bowler && I->wb[cand[i]] / 6 < max_overs_per_bowler()) any = true;
        if (!any) { ai_pick_bowler(); return; }
    }
}

static void scorecard(int which, int y0, int h)
{
    innings_t *I = &inn[which];
    int side = I->team == side_team[0] ? 0 : 1;
    const cr_team_t *t = &CR_TEAM[I->team];
    char b[64], o[8];
    over_str(o, I->balls);
    sprintf(b, "%s  %d/%d  (%s OV)", t->name, I->runs, I->wkts, o);
    text(14, y0, b, 1, RGB(255, 220, 120));
    int rows = (h - 14) / 10;
    int shown = 0;
    for (int s = 0; s < 11 && shown < rows; s++) {
        if (I->bst[s] == 0) continue;
        const cr_player_t *p = &t->p[xi[side][s]];
        sprintf(b, "%-14.14s %3d(%d)", surname(p->name), I->br[s], I->bb[s]);
        text(14, y0 + 12 + shown * 10, b, 1, I->bst[s] == 1 ? WHITE : RGB(190, 190, 200));
        text(150, y0 + 12 + shown * 10, I->bst[s] == 1 ? "NOT OUT" : I->how[s], 1, RGB(150, 160, 180));
        shown++;
    }
    /* bowling figures of the other side */
    const cr_team_t *ft = &CR_TEAM[side_team[1 - side]];
    shown = 0;
    text(232, y0 + 12 + shown * 10 - 12, "BOWLING", 1, RGB(160, 220, 255));
    for (int s = 0; s < 11 && shown < rows; s++) {
        if (!I->wb[s]) continue;
        const cr_player_t *p = &ft->p[xi[1 - side][s]];
        over_str(o, I->wb[s]);
        sprintf(b, "%-10.10s %s-%d-%d", surname(p->name), o, I->wr[s], I->ww[s]);
        text(232, y0 + 12 + shown * 10, b, 1, WHITE);
        shown++;
    }
}

static int pause_menu(void)
{
    /* keep the frozen match visible behind the menu */
    size_t n = (size_t)g_gw * g_gh;
    uint16_t *snap = malloc(n * 2);
    if (snap) { memcpy(snap, g_scr, n * 2); }
    int r = -1;
    while (r < 0) {
        input_update();
        if (snap) blit(snap);
        rect_dark(0, 0, SCR_W, SCR_H, 130);
        panel(120, 60, 160, 120);
        text_center(200, 70, "PAUSED", 2, WHITE);
        btn(140, 96, 120, 30, "RESUME", RGB(40, 140, 70));
        btn(140, 136, 120, 30, "QUIT MATCH", RGB(180, 50, 50));
        plat_present();
        if (tap_in(140, 96, 120, 30)) r = 0;
        if (tap_in(140, 136, 120, 30)) r = 1;
    }
    free(snap);
    return r;
}

/* ---------------- one innings ---------------- */
static void init_innings(int which, int team)
{
    innings_t *I = &inn[which];
    memset(I, 0, sizeof *I);
    I->team = team;
    I->striker = 0; I->nonstriker = 1; I->next_bat = 2;
    I->bst[0] = I->bst[1] = 1;
    I->last_bowler = -1;
    ci = which;
    m_free_hit = false;
    if (user_batting()) ai_pick_bowler(); else need_bowler = true;
}

static const char *runs_text(int r)
{
    static char b[16];
    if (r == 0) return "DOT BALL";
    sprintf(b, r == 1 ? "%d RUN" : "%d RUNS", r);
    return b;
}

static void draw_banner(void)
{
    if (!banner[0]) return;
    int w = text_width(banner, 3) + 30;
    float k = fminf(banner_t * 6, 1);
    int x = 200 - (int)(w * k) / 2;
    rect_dark(x, 88, (int)(w * k), 34, 150);
    rect(x, 88, (int)(w * k), 2, banner_col);
    rect(x, 120, (int)(w * k), 2, banner_col);
    if (k >= 1) text_center(200, 95, banner, 3, banner_col);
}

/* returns false if the user quit */
static bool play_innings(void)
{
    start_ball();
    uint32_t last = plat_ms();
    while (true) {
        input_update();
        mt_update();
        uint32_t now = plat_ms();
        float dt = (now - last) / 1000.0f;
        last = now;
        if (dt > 0.05f) dt = 0.05f;
        if (need_bowler) {
            need_bowler = false;
            if (inn[ci].balls == 0 || !user_batting()) bowler_select();
            start_ball();
            last = plat_ms();
            continue;
        }
        ph_t += dt;
        banner_t += dt;
        if (timing_show > 0) timing_show -= dt;
        if (stumps_t >= 0) stumps_t += dt;
        joy_read();
        bool ub = user_batting();

        switch (ph) {
        case PH_AIM:
            if (!ub) {
                dv.tx = clampf(dv.tx + joy_x * 1.8f * dt, -1.6f, 1.6f);
                dv.ty = clampf(dv.ty + joy_y * 7.0f * dt, 0.5f, 12.0f);
                int menu[4], n = deliv_menu(bowl_pl(inn[ci].bowler)->bowl, menu);
                for (int i = 0; i < n; i++) if (press_r(316, 80 + i * 24, 80, 21)) { dv.type = menu[i]; snd_play(800, 800, 30, 0, 0.3f); }
                if (press_r(4, 32, 48, 18)) { field_editor(true); field_place(); last = plat_ms(); }
                if (press_c(358, 210, 24)) { ph = PH_METER; ph_t = 0; snd_play(500, 700, 40, 0, 0.3f); }
            } else if (ph_t > 0.9f) {
                ai_choose_delivery();
                ph = PH_RUNUP; ph_t = 0;
            }
            break;
        case PH_METER: {
            float m = 0.5f - 0.5f * cosf(ph_t * 2.6f);
            dv.meter = m;
            if (press_c(358, 210, 24)) {
                dv.noball = m > 0.95f;
                ph = PH_RUNUP; ph_t = 0;
                snd_play(900, 600, 50, 0, 0.3f);
            }
            break;
        }
        case PH_RUNUP: {
            float dur = is_spinner(bowl_pl(inn[ci].bowler)->bowl) ? 0.95f : 1.3f;
            float y0 = is_spinner(bowl_pl(inn[ci].bowler)->bowl) ? 25.0f : 30.0f;
            bowler_y = y0 + (19.3f - y0) * fminf(ph_t / dur, 1);
            if (ub && !shot_on) {
                int st = press_c(348, 162, 26) ? 1 : press_c(368, 214, 19) ? 2 : press_c(316, 214, 19) ? 0 : -1;
                if (st >= 0) { shot_on = true; shot_type = st; shot_t = -(dur - ph_t) - 0.3f; shot_jx = joy_x; shot_jy = joy_y; }
            }
            if (ph_t >= dur) {
                launch_delivery();
                ball_noball = dv.noball;
                if (ball_noball) { set_banner("NO BALL!", RGB(255, 120, 60)); snd_play(400, 300, 200, 0.3f, 0.5f); }
                if (!ub) ai_plan_shot();
                if (shot_on) shot_t = -1;       /* pressed during the run-up: way too early */
                ph = PH_FLIGHT; ph_t = 0; rel_t = 0;
                snd_play(300, 200, 40, 0.8f, 0.2f);
            }
            break;
        }
        case PH_FLIGHT:
            if (ub && !shot_on) {
                int st = press_c(348, 162, 26) ? 1 : press_c(368, 214, 19) ? 2 : press_c(316, 214, 19) ? 0 : -1;
                if (st >= 0) { shot_on = true; shot_type = st; shot_t = rel_t; shot_jx = joy_x; shot_jy = joy_y; }
            }
            if (ub && shot_on && joy_on && !contacted) { shot_jx = joy_x; shot_jy = joy_y; }
            flight_update(dt);
            if (ph == PH_FOLLOW) {
                const cr_player_t *p = bat_pl(inn[ci].striker);
                run_speed = 5.4f + p->bat_ab * 0.012f;
                fspeed = (m_diff == DIFF_EASY ? 5.6f : m_diff == DIFF_MED ? 6.2f : 6.8f);
                if (!ub) fspeed = (m_diff == DIFF_EASY ? 6.6f : m_diff == DIFF_MED ? 6.2f : 5.9f);
                pick_chasers();
            }
            break;
        case PH_FOLLOW:
            field_update(dt);
            if (ph == PH_FOLLOW && ph_t > 0.7f) { ph = PH_FIELD; ph_t = 0; }
            break;
        case PH_FIELD:
            if (ub && !SV.autorun) {
                if (press_c(352, 206, 26) && !run_on && !ball_dead_pending && runs_done < 6) { run_on = true; run_dir = 1; run_p = 0.001f; }
                if (press_c(296, 214, 19) && run_on && run_dir > 0 && run_p < 0.6f) run_dir = -1;
            }
            field_update(dt);
            if (ph == PH_FIELD && ph_t > 14) finish_ball();
            break;
        case PH_DEAD:
            if (!banner[0] && ph_t > 0) set_banner(runs_text(ball_runs + runs_done), runs_done ? WHITE : RGB(200, 200, 210));
            if (ph_t > 1.7f) {
                end_of_ball();
                if (innings_over()) return true;
                if (!need_bowler) start_ball();
            }
            break;
        }

        /* ---- draw ---- */
        bool fieldview = ph == PH_FIELD || (ph == PH_DEAD && contacted && !missed);
        if (fieldview) draw_field_view(); else draw_broadcast();
        draw_hud();
        if (!fieldview && ph <= PH_FLIGHT) draw_minimap(372, 52, 20);
        if (ub && ph <= PH_FLIGHT) {
            draw_joystick("SHOT DIRECTION");
            round_btn(348, 162, 26, "HIT", RGB(40, 140, 60), shot_on && shot_type == 1);
            round_btn(368, 214, 19, "LOFT", RGB(200, 120, 30), shot_on && shot_type == 2);
            round_btn(316, 214, 19, "DEF", RGB(60, 90, 170), shot_on && shot_type == 0);
        }
        if (!ub && (ph == PH_AIM || ph == PH_METER)) {
            draw_joystick("PITCH THE BALL");
            int menu[4], n = deliv_menu(bowl_pl(inn[ci].bowler)->bowl, menu);
            for (int i = 0; i < n; i++) {
                bool sel = menu[i] == dv.type;
                round_rect(316, 80 + i * 24, 80, 21, 5, sel ? RGB(220, 150, 30) : RGB(20, 30, 50));
                text_center(356, 87 + i * 24, DT_NAME[menu[i]], 1, WHITE);
            }
            btn(4, 32, 48, 18, "FIELD", RGB(60, 110, 60));
            round_btn(358, 210, 24, ph == PH_METER ? "STOP" : "BOWL", RGB(190, 50, 50), ph == PH_METER);
            /* pace meter */
            int gx = 288, gy = 226, gr = 26;
            for (int a = 0; a <= 40; a++) {
                float k = a / 40.0f, ang = PI + k * PI;
                uint16_t c = k < 0.6f ? RGB(120, 120, 130) : k < 0.86f ? RGB(60, 200, 80) : k < 0.95f ? RGB(240, 200, 40) : RGB(230, 50, 40);
                thick_line(gx + cosf(ang) * (gr - 6), gy + sinf(ang) * (gr - 6), gx + cosf(ang) * gr, gy + sinf(ang) * gr, 2.2f, c);
            }
            float ang = PI + dv.meter * PI;
            thick_line(gx, gy, gx + cosf(ang) * (gr - 2), gy + sinf(ang) * (gr - 2), 1.5f, WHITE);
            text_center(gx, gy - gr - 9, "PACE", 1, WHITE);
        }
        if (fieldview && ub && !SV.autorun && ph == PH_FIELD) {
            round_btn(352, 206, 26, "RUN", RGB(40, 150, 60), run_on && run_dir > 0);
            round_btn(296, 214, 19, "BACK", RGB(170, 60, 50), run_on && run_dir < 0);
        }
        if (fieldview) {
            char b[16];
            sprintf(b, "RUNS %d", runs_done);
            text_shadow(10, 34, b, 2, WHITE);
        }
        if ((ph == PH_RUNUP || ph == PH_FLIGHT) && (!ub || m_diff == DIFF_EASY)) {
            char b[40];
            sprintf(b, "%s  %d KM/H", DT_NAME[dv.type], ph == PH_FLIGHT ? (int)dv.kmh : 0);
            if (ph == PH_FLIGHT) text_center(200, 36, b, 1, RGB(255, 240, 200));
        }
        if (timing_txt && timing_show > 0) {
            uint16_t c = !strcmp(timing_txt, "PERFECT") ? RGB(80, 255, 120) : !strcmp(timing_txt, "EDGED!") ? RGB(255, 90, 60) : RGB(255, 220, 80);
            text_center(200, 50, timing_txt, 2, c);
        }
        draw_banner();
        plat_present();
        if (press_r(SCR_W - 30, 0, 30, 30)) {
            if (pause_menu()) return false;
            last = plat_ms();
        }
    }
}

/* ---------------- field editor ---------------- */
static void field_editor(bool in_match)
{
    int drag_i = -1;
    float save_off = offsign;
    offsign = -1;
    while (true) {
        input_update();
        mt_update();
        blit(bg_fv);
        float sx, sy;
        for (int i = 0; i < 9; i++) {
            fv(field[i][0] * offsign, field[i][1], 0, &sx, &sy);
            pose_t p = { NAN, 0, 0, NAN, 0, false, false, false };
            draw_figure(sx, sy, 7, &p, i == drag_i ? RGB(255, 220, 60) : RGB(40, 90, 200), WHITE);
            /* nearest named position */
            int best = 0;
            float bd = 1e9;
            for (int k = 0; k < (int)(sizeof FPOS / sizeof FPOS[0]); k++) {
                float d = hypotf(FPOS[k].xo - field[i][0], FPOS[k].y - field[i][1]);
                if (d < bd) { bd = d; best = k; }
            }
            if (bd < 9) text_center((int)sx, (int)sy + 2, FPOS[best].nm, 1, RGB(255, 255, 200));
        }
        fv(0.3f, -12, 0, &sx, &sy);
        text_center((int)sx, (int)sy - 12, "KEEPER", 1, RGB(255, 230, 120));
        panel(4, 4, 150, 30);
        text(12, 10, "FIELD EDITOR", 1, RGB(255, 220, 120));
        char b[40];
        sprintf(b, "OUTSIDE CIRCLE: %d", outside_circle());
        text(12, 21, b, 1, outside_circle() > 5 ? RGB(255, 120, 100) : WHITE);
        text(160, 10, "DRAG A FIELDER", 1, WHITE);
        btn(SCR_W - 64, 4, 60, 22, "DONE", RGB(40, 140, 70));
        btn(SCR_W - 64, 30, 60, 20, "SAVE", RGB(60, 100, 180));
        for (int p = 0; p < FS_N; p++) btn(4 + p * 79, SCR_H - 22, 75, 19, FS_NAME[p], RGB(70, 70, 90));
        plat_present();

        if (tap_in(SCR_W - 64, 4, 60, 22)) break;
        if (tap_in(SCR_W - 64, 30, 60, 20)) {
            for (int i = 0; i < 9; i++) { SV.custom[i][0] = field[i][0]; SV.custom[i][1] = field[i][1]; }
            SV.has_custom = 1;
            save_settings();
            snd_play(600, 1200, 120, 0, 0.4f);
        }
        for (int p = 0; p < FS_N; p++) if (tap_in(4 + p * 79, SCR_H - 22, 75, 19)) set_preset(p);
        int tx, ty;
        if (touch_pos(&tx, &ty) && ty < SCR_H - 24 && !(tx > SCR_W - 66 && ty < 52)) {
            if (drag_i < 0) {
                float bd = 14;
                for (int i = 0; i < 9; i++) {
                    fv(field[i][0] * offsign, field[i][1], 0, &sx, &sy);
                    float d = hypotf(sx - tx, sy - 5 - ty);
                    if (d < bd) { bd = d; drag_i = i; }
                }
            }
            if (drag_i >= 0) {
                float x, y;
                fv_inv(tx, ty + 5, &x, &y);
                float r = hypotf(x, y - GROUND_CY);
                if (r > BOUNDARY - 3) { x *= (BOUNDARY - 3) / r; y = GROUND_CY + (y - GROUND_CY) * (BOUNDARY - 3) / r; }
                if (fabsf(x) < 2.5f && y > -3 && y < PITCH_L + 3) x = x < 0 ? -2.5f : 2.5f;
                field[drag_i][0] = x * offsign; field[drag_i][1] = y;
            }
        } else drag_i = -1;
    }
    offsign = save_off;
    (void)in_match;
}

/* ======================================================================================
 *  Match setup, toss, results, menus
 * ==================================================================================== */
static bool user_xi_custom;
static int user_xi_team = -1;

static void default_xi(int team, int *out) { for (int i = 0; i < 11; i++) out[i] = CR_TEAM[team].xi[i]; }

static void team_rating(int team, const int *x, int *bat, int *bowl)
{
    int b[11], w[11];
    for (int i = 0; i < 11; i++) { b[i] = CR_TEAM[team].p[x[i]].bat_ab; w[i] = CR_TEAM[team].p[x[i]].bowl_ab; }
    for (int i = 0; i < 11; i++) for (int j = i + 1; j < 11; j++) { if (b[j] > b[i]) { int t = b[i]; b[i] = b[j]; b[j] = t; } if (w[j] > w[i]) { int t = w[i]; w[i] = w[j]; w[j] = t; } }
    int sb = 0, sw = 0;
    for (int i = 0; i < 7; i++) sb += b[i];
    for (int i = 0; i < 5; i++) sw += w[i];
    *bat = sb / 7; *bowl = sw / 5;
}

static void draw_menu_bg(void)
{
    blit(bg_fv);
    rect_dark(0, 0, SCR_W, SCR_H, 110);
}

static void squad_screen(void)
{
    int team = SV.team_user;
    int sel = -1;
    while (true) {
        input_update();
        draw_menu_bg();
        const cr_team_t *t = &CR_TEAM[team];
        text_shadow(8, 6, "PLAYING XI", 2, WHITE);
        text(140, 10, "TAP XI PLAYER, THEN BENCH", 1, RGB(200, 210, 230));
        btn(SCR_W - 62, 4, 58, 20, "DONE", RGB(40, 140, 70));
        static const char *RN[] = { "BAT", "WK", "AR", "BOWL" };
        bool in_xi[25] = { 0 };
        for (int i = 0; i < 11; i++) in_xi[user_xi[i]] = true;
        for (int i = 0; i < 11; i++) {
            const cr_player_t *p = &t->p[user_xi[i]];
            int y = 28 + i * 19;
            round_rect(4, y, 194, 17, 4, i == sel ? RGB(220, 150, 30) : RGB(30, 45, 80));
            char b[48];
            sprintf(b, "%2d %s", i + 1, short_name(p->name));
            text(8, y + 5, b, 1, WHITE);
            sprintf(b, "%s %d/%d", RN[p->role], p->bat_ab, p->bowl_ab);
            text(130, y + 5, b, 1, RGB(255, 230, 150));
        }
        int row = 0;
        for (int k = 0; k < 25; k++) {
            if (in_xi[k]) continue;
            const cr_player_t *p = &t->p[k];
            int y = 28 + row * 15;
            round_rect(204, y, 192, 14, 3, RGB(40, 40, 55));
            char b[48];
            sprintf(b, "%.19s", p->name);
            if (text_width(b, 1) > 116) sprintf(b, "%s", short_name(p->name));
            text(208, y + 4, b, 1, RGB(210, 210, 220));
            sprintf(b, "%s %d/%d", RN[p->role], p->bat_ab, p->bowl_ab);
            text(328, y + 4, b, 1, RGB(200, 200, 150));
            row++;
        }
        plat_present();
        if (tap_in(SCR_W - 62, 4, 58, 20)) return;
        for (int i = 0; i < 11; i++) if (tap_in(4, 28 + i * 19, 194, 17)) sel = sel == i ? -1 : i;
        row = 0;
        for (int k = 0; k < 25; k++) {
            if (in_xi[k]) continue;
            if (sel >= 0 && tap_in(204, 28 + row * 15, 192, 14)) {
                user_xi[sel] = k; sel = -1; user_xi_custom = true;
                snd_play(700, 900, 50, 0, 0.3f);
            }
            row++;
        }
    }
}

static void arrow_sel(int x, int y, int w, const char *label, const char *val, uint16_t swatch)
{
    text(x, y, label, 1, RGB(200, 210, 230));
    btn(x, y + 10, 22, 22, "<", RGB(60, 70, 100));
    round_rect(x + 26, y + 10, w - 52, 22, 5, RGB(20, 28, 48));
    if (swatch) rect(x + 30, y + 15, 8, 12, swatch);
    text_center(x + w / 2 + (swatch ? 4 : 0), y + 17, val, 1, WHITE);
    btn(x + w - 22, y + 10, 22, 22, ">", RGB(60, 70, 100));
}
static int arrow_hit(int x, int y, int w)
{
    if (tap_in(x - 4, y + 6, 30, 30)) return -1;
    if (tap_in(x + w - 26, y + 6, 30, 30)) return 1;
    return 0;
}

static int setup_screen(void)   /* 1 play, 0 back */
{
    while (true) {
        input_update();
        if (user_xi_team != SV.team_user) { default_xi(SV.team_user, user_xi); user_xi_team = SV.team_user; user_xi_custom = false; }
        draw_menu_bg();
        text_center(200, 6, "MATCH SETUP", 2, WHITE);
        const cr_team_t *a = &CR_TEAM[SV.team_user], *b = &CR_TEAM[SV.team_cpu];
        arrow_sel(10, 26, 180, "YOUR TEAM", a->name, kitc(a->kit));
        arrow_sel(210, 26, 180, "OPPONENT", b->name, kitc(b->kit));
        int ab, aw, bb2, bw2, dx[11];
        team_rating(SV.team_user, user_xi, &ab, &aw);
        default_xi(SV.team_cpu, dx);
        team_rating(SV.team_cpu, dx, &bb2, &bw2);
        char s[40];
        sprintf(s, "BAT %d  BOWL %d", ab, aw); text_center(100, 62, s, 1, RGB(255, 230, 150));
        sprintf(s, "BAT %d  BOWL %d", bb2, bw2); text_center(300, 62, s, 1, RGB(255, 230, 150));
        sprintf(s, "%d", OVERS_OPT[SV.overs_i]);
        arrow_sel(10, 76, 120, "OVERS", s, 0);
        arrow_sel(140, 76, 120, "DIFFICULTY", DIFF_NAME[SV.diff], 0);
        arrow_sel(270, 76, 120, "PITCH", PITCH_NAME[SV.pitch], 0);
        text(10, 116, "RUNNING", 1, RGB(200, 210, 230));
        btn(10, 126, 120, 22, SV.autorun ? "AUTO" : "TAP TO RUN", RGB(70, 90, 140));
        text(140, 116, "PITCH SPOT (BATTING)", 1, RGB(200, 210, 230));
        btn(140, 126, 120, 22, SV.spot ? "SHOW" : "HIDE", RGB(70, 90, 140));
        text(270, 116, "SQUAD", 1, RGB(200, 210, 230));
        btn(270, 126, 120, 22, user_xi_custom ? "EDIT XI *" : "EDIT XI", RGB(70, 90, 140));
        static const char *PD[] = { "GREEN: SWING AND BOUNCE FOR PACE", "DRY: BIG TURN FOR SPINNERS", "FLAT: GOOD FOR BATTING, FAST OUTFIELD" };
        text_center(200, 158, PD[SV.pitch], 1, RGB(180, 230, 180));
        sprintf(s, "PLAYED %d  WON %d", SV.played, SV.won);
        text_center(200, 172, s, 1, RGB(170, 180, 200));
        btn(10, 196, 110, 32, "BACK", RGB(150, 50, 50));
        btn(260, 192, 130, 38, "PLAY", RGB(40, 150, 70));
        plat_present();

        int d;
        if ((d = arrow_hit(10, 26, 180))) { SV.team_user = (SV.team_user + CR_TEAMS + d) % CR_TEAMS; if (SV.team_user == SV.team_cpu) SV.team_user = (SV.team_user + CR_TEAMS + d) % CR_TEAMS; }
        if ((d = arrow_hit(210, 26, 180))) { SV.team_cpu = (SV.team_cpu + CR_TEAMS + d) % CR_TEAMS; if (SV.team_cpu == SV.team_user) SV.team_cpu = (SV.team_cpu + CR_TEAMS + d) % CR_TEAMS; }
        if ((d = arrow_hit(10, 76, 120))) SV.overs_i = (SV.overs_i + N_OVERS_OPT + d) % N_OVERS_OPT;
        if ((d = arrow_hit(140, 76, 120))) SV.diff = (SV.diff + 3 + d) % 3;
        if ((d = arrow_hit(270, 76, 120))) SV.pitch = (SV.pitch + 3 + d) % 3;
        if (tap_in(10, 126, 120, 22)) SV.autorun ^= 1;
        if (tap_in(140, 126, 120, 22)) SV.spot ^= 1;
        if (tap_in(270, 126, 120, 22)) squad_screen();
        if (tap_in(10, 196, 110, 32)) { save_settings(); return 0; }
        if (tap_in(260, 192, 130, 38)) { save_settings(); return 1; }
    }
}

static int toss_screen(void)   /* returns the side that bats first */
{
    int call = -1;
    bool heads = frand() < 0.5f;
    uint32_t t0 = 0;
    int choice = -1;
    bool user_won = false;
    while (true) {
        input_update();
        uint32_t t = plat_ms();
        draw_menu_bg();
        text_center(200, 10, "THE TOSS", 2, WHITE);
        float spin = call >= 0 ? fminf((t - t0) / 1400.0f, 1) : 0;
        float cy = 90 - sinf(spin * PI) * 50;
        float w = call >= 0 && spin < 1 ? fabsf(cosf(spin * 40)) * 26 + 2 : 26;
        bool show_heads = spin < 1 ? cosf(spin * 40) > 0 : heads;
        ellipse_f(200, cy, w, 26, RGB(200, 160, 40));
        ellipse_f(200, cy, w * 0.82f, 21, RGB(240, 200, 70));
        if (w > 18) text_center(200, (int)cy - 4, show_heads ? "H" : "T", 2, RGB(120, 80, 10));
        if (call < 0) {
            text_center(200, 132, "CALL IT", 1, WHITE);
            btn(110, 150, 80, 32, "HEADS", RGB(60, 90, 160));
            btn(210, 150, 80, 32, "TAILS", RGB(60, 90, 160));
        } else if (spin >= 1) {
            user_won = (call == 1) == heads;
            if (user_won) {
                text_center(200, 132, "YOU WON THE TOSS", 1, RGB(120, 255, 140));
                btn(110, 150, 80, 32, "BAT", RGB(40, 140, 70));
                btn(210, 150, 80, 32, "BOWL", RGB(180, 70, 40));
            } else {
                if (choice < 0) choice = frand() < 0.5f ? 1 : 0;   /* 1 = CPU bats */
                char b[64];
                sprintf(b, "%s WON THE TOSS AND WILL %s", CR_TEAM[SV.team_cpu].code, choice ? "BAT" : "BOWL");
                text_center(200, 132, b, 1, RGB(255, 200, 120));
                btn(150, 156, 100, 30, "CONTINUE", RGB(40, 140, 70));
            }
        }
        plat_present();
        if (call < 0) {
            if (tap_in(110, 150, 80, 32)) { call = 1; t0 = t; snd_play(1200, 1800, 200, 0, 0.3f); }
            if (tap_in(210, 150, 80, 32)) { call = 0; t0 = t; snd_play(1200, 1800, 200, 0, 0.3f); }
        } else if (spin >= 1) {
            if (user_won) {
                if (tap_in(110, 150, 80, 32)) return 0;
                if (tap_in(210, 150, 80, 32)) return 1;
            } else if (tap_in(150, 156, 100, 30)) return choice ? 1 : 0;
        }
    }
}

static void break_screen(bool final)   /* innings break / match summary */
{
    int sel = 0;
    while (true) {
        input_update();
        draw_menu_bg();
        char b[80];
        if (!final) {
            sprintf(b, "%s NEED %d TO WIN", CR_TEAM[inn[1].team].code, m_target);
            text_center(200, 6, "INNINGS BREAK", 2, WHITE);
            text_center(200, 24, b, 1, RGB(255, 220, 120));
            scorecard(0, 40, 150);
        } else {
            innings_t *A = &inn[0], *B = &inn[1];
            if (B->runs >= m_target) sprintf(b, "%s WON BY %d WICKET%s", CR_TEAM[B->team].name, 10 - B->wkts, 10 - B->wkts == 1 ? "" : "S");
            else if (B->runs == m_target - 1) sprintf(b, "MATCH TIED");
            else sprintf(b, "%s WON BY %d RUN%s", CR_TEAM[A->team].name, m_target - 1 - B->runs, m_target - 1 - B->runs == 1 ? "" : "S");
            text_center(200, 6, b, 1, RGB(255, 220, 120));
            btn(10, 18, 70, 16, sel ? "1ST INN" : "2ND INN", RGB(60, 70, 110));
            scorecard(sel ? 1 : 0, 40, 150);
        }
        btn(250, 204, 140, 30, final ? "MAIN MENU" : "CONTINUE", RGB(40, 140, 70));
        plat_present();
        if (final && tap_in(10, 18, 70, 16)) sel ^= 1;
        if (tap_in(250, 204, 140, 30)) return;
    }
}

static void play_match(void)
{
    m_overs = OVERS_OPT[SV.overs_i];
    m_diff = SV.diff;
    m_pitch = SV.pitch;
    m_user = SV.team_user;
    side_team[0] = SV.team_user;
    side_team[1] = SV.team_cpu;
    memcpy(xi[0], user_xi, sizeof user_xi);
    default_xi(SV.team_cpu, xi[1]);
    build_backgrounds();
    int first = toss_screen();
    dv.ty = 0;
    init_innings(0, side_team[first]);
    if (!play_innings()) return;
    m_target = inn[0].runs + 1;
    break_screen(false);
    init_innings(1, side_team[1 - first]);
    if (!play_innings()) return;
    SV.played++;
    bool user_won = (inn[1].runs >= m_target) == (inn[1].team == side_team[0]) && inn[1].runs != m_target - 1;
    if (user_won) SV.won++;
    save_settings();
    if (user_won) { snd_play(523, 523, 300, 0, 0.6f); snd_play(659, 659, 300, 0, 0.6f); snd_play(784, 1568, 500, 0, 0.6f); sfx_crowd(1.5f); }
    break_screen(true);
}

static void help_screen(void)
{
    static const char *L[] = {
        "BATTING",
        "  JOYSTICK: AIM WHERE YOU WANT THE BALL TO GO",
        "  HIT = ALONG THE GROUND, LOFT = IN THE AIR, DEF = BLOCK",
        "  PRESS AS THE BALL ARRIVES: EARLY PULLS IT LEG SIDE,",
        "  LATE SENDS IT OFF SIDE. EDGES CAN BE CAUGHT.",
        "  TAP RUN FOR EACH RUN, BACK TO TURN AROUND.",
        "BOWLING",
        "  JOYSTICK: WHERE THE BALL PITCHES (FULL OR SHORT)",
        "  PICK SWING / CUTTER OR SPIN: OFF, LEG, DOOSRA, GOOGLY",
        "  BOWL, THEN STOP THE PACE NEEDLE IN THE GREEN.",
        "  RED = NO BALL AND A FREE HIT.",
        "  FIELD: SET YOUR FIELD BETWEEN BALLS.",
    };
    while (true) {
        input_update();
        draw_menu_bg();
        text_center(200, 6, "HOW TO PLAY", 2, WHITE);
        for (int i = 0; i < (int)(sizeof L / sizeof L[0]); i++)
            text(12, 30 + i * 14, L[i], 1, L[i][0] != ' ' ? RGB(255, 220, 120) : WHITE);
        btn(300, 206, 90, 28, "BACK", RGB(150, 50, 50));
        plat_present();
        if (tap_in(300, 206, 90, 28) || tap_in(0, 0, 400, 30)) return;
    }
}

void cricket_run(void)
{
    load_settings();
    plat_set_hires(true);
    m_pitch = SV.pitch;
    build_backgrounds();
    set_preset(SV.has_custom ? FS_CUSTOM : FS_BALANCED);
    uint32_t t0 = plat_ms();
    while (true) {
        input_update();
        uint32_t t = plat_ms() - t0;
        draw_menu_bg();
        /* title */
        text_center(201, 23, "TOUCH CRICKET", 4, RGB(20, 30, 20));
        text_center(200, 21, "TOUCH CRICKET", 4, RGB(255, 225, 90));
        text_center(200, 58, "15 TEAMS  -  375 PLAYERS  -  SWING, SPIN AND SIXES", 1, RGB(220, 240, 220));
        float bx = 70 + 20 * sinf(t * 0.003f);
        disc_f(bx, 40, 4, RGB(200, 30, 30));
        thick_line(bx - 3, 38, bx + 3, 42, 0.6f, WHITE);
        btn(130, 80, 140, 30, "PLAY MATCH", RGB(40, 150, 70));
        btn(130, 116, 140, 26, "FIELD EDITOR", RGB(60, 100, 170));
        btn(130, 148, 140, 26, "HOW TO PLAY", RGB(60, 100, 170));
        btn(130, 186, 140, 28, "EXIT", RGB(160, 50, 50));
        plat_present();
        if (tap_in(130, 80, 140, 30)) {
            if (m_pitch != SV.pitch) { m_pitch = SV.pitch; }
            if (setup_screen()) { m_pitch = SV.pitch; build_backgrounds(); play_match(); m_pitch = SV.pitch; build_backgrounds(); }
        }
        if (tap_in(130, 116, 140, 26)) field_editor(false);
        if (tap_in(130, 148, 140, 26)) help_screen();
        if (tap_in(130, 186, 140, 28)) break;
    }
    plat_set_hires(false);
}
