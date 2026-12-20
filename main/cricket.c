/* CRICKET - an original limited-overs cricket game for the arcade.
 *
 * Classic mobile-cricket structure (broadcast view from behind the bowler for each delivery, then a
 * scrolling field view for running and fielding) with touch controls:
 *   batting:  joystick = where you want to hit it, HIT / LOFT / DEF; line, length and timing decide the result
 *   bowling:  joystick = pitch marker, delivery type, OVER/ROUND the wicket, hold BOWL to build pace
 * Players are 3D stick-skeletons with keyframed actions, drawn in code; teams come from tools/cricket_roster.csv. */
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
#define SWING_T   0.22f          /* bat swing: press -> contact */
#define CONTACT_Y 1.25f          /* where bat meets ball */
#define BAT_Y     0.95f          /* batsman's position along the pitch */

/* broadcast camera: far behind and above the bowler, long lens. It zooms about the batsman's crease
 * (screen y BAT_SY) during the run-up; the prerendered ground is magnified to match. */
#define CAM_Y 70.0f
#define CAM_Z 10.0f
#define FOC0  1400.0f
#define BAT_SY 92.0f
static float cam_s = 1.0f;       /* zoom: 1 = wide (aiming), up to ~1.25 in the run-up */
#define FOC   (FOC0 * cam_s)
#define HOR   (BAT_SY - CAM_Z * FOC / CAM_Y)
/* overhead field view */
/* overhead field view: straight down, at the same scale and shape as the field editor */
#define FV_SQ 1.0f
#define FV_CX 200.0f
#define FV_CY 121.0f

static float frand(void) { return (esp_random() & 0xFFFF) / 65535.0f; }
static float frs(void) { return frand() * 2 - 1; }
static float gauss(void) { float s = 0; for (int i = 0; i < 4; i++) s += frand(); return (s - 2) * 1.73f; }
static float clampf(float v, float a, float b) { return v < a ? a : v > b ? b : v; }
static float smooth(float t) { t = clampf(t, 0, 1); return t * t * (3 - 2 * t); }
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
static uint32_t hsh(uint32_t a, uint32_t b)
{
    uint32_t h = a * 374761393u + b * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return h ^ (h >> 16);
}
static uint16_t skin_of(const char *name)
{
    uint32_t h = 5381;
    for (const char *p = name; *p; p++) h = h * 33 + (uint8_t)*p;
    static const uint16_t S[5] = { RGB(232, 190, 160), RGB(205, 150, 110), RGB(180, 125, 85), RGB(140, 95, 65), RGB(105, 70, 50) };
    return S[h % 5];
}

/* ---------------- settings and save ---------------- */
static const int OVERS_OPT[] = { 1, 2, 3, 5, 10, 20, 50 };
#define N_OVERS_OPT 7
enum { DIFF_EASY, DIFF_MED, DIFF_HARD };
enum { PITCH_GREEN, PITCH_DRY, PITCH_FLAT };
static const char *DIFF_NAME[] = { "EASY", "MEDIUM", "HARD" };
static const char *PITCH_NAME[] = { "GREEN", "DRY", "FLAT" };

typedef struct {
    uint8_t ver, team_user, team_cpu, overs_i, diff, pitch, autorun, spot;
    uint8_t has_custom, hint, traj, ground;
    float custom[9][2];
    uint16_t played, won;
} crsave_t;
static crsave_t SV;

static void save_settings(void) { plat_save("crkt", &SV, sizeof SV); }
static void load_settings(void)
{
    if (!plat_load("crkt", &SV, sizeof SV) || SV.ver < 1 || SV.ver > 3) {
        memset(&SV, 0, sizeof SV);
        SV.team_user = 0; SV.team_cpu = 4; SV.overs_i = 2; SV.diff = DIFF_MED;
        SV.pitch = PITCH_GREEN; SV.autorun = 0; SV.spot = 1;
    }
    if (SV.ver < 2) SV.hint = 1;
    if (SV.ver < 3) { SV.traj = 1; SV.ground = SV.team_user; }
    SV.ver = 3;
    if (SV.team_user >= CR_TEAMS) SV.team_user = 0;
    if (SV.team_cpu >= CR_TEAMS) SV.team_cpu = 1;
    if (SV.overs_i >= N_OVERS_OPT) SV.overs_i = 2;
    if (SV.ground >= CR_TEAMS) SV.ground = 0;
}

/* ---------------- grounds: one iconic venue per team, in CR_TEAM order ----------------
 * straight / square: approximate boundary distances in metres from the pitch centre. The game
 * scales them by GROUND_K so a 70 m boundary plays like before; smaller grounds play smaller. */
typedef struct { const char *name, *city; float straight, square; } ground_t;
static const ground_t GROUND[] = {
    { "EDEN GARDENS", "KOLKATA", 72, 66 },          /* India */
    { "EDEN PARK", "AUCKLAND", 56, 72 },            /* New Zealand: famously short straight */
    { "THE WANDERERS", "JOHANNESBURG", 66, 66 },    /* South Africa */
    { "GADDAFI STADIUM", "LAHORE", 72, 68 },        /* Pakistan */
    { "SYDNEY CRICKET GROUND", "SYDNEY", 72, 63 },  /* Australia */
    { "R PREMADASA", "COLOMBO", 70, 68 },           /* Sri Lanka */
    { "LORD'S", "LONDON", 70, 62 },                 /* England */
    { "KABUL INTL", "KABUL", 66, 63 },              /* Afghanistan */
    { "KENSINGTON OVAL", "BRIDGETOWN", 66, 64 },    /* West Indies */
    { "SYLHET INTL", "SYLHET", 70, 66 },            /* Bangladesh */
    { "HARARE SPORTS CLUB", "HARARE", 66, 63 },     /* Zimbabwe */
    { "THE GRANGE", "EDINBURGH", 61, 58 },          /* Scotland */
    { "MALAHIDE", "DUBLIN", 62, 60 },               /* Ireland */
    { "VRA GROUND", "AMSTELVEEN", 59, 56 },         /* Netherlands */
    { "GRAND PRAIRIE", "DALLAS", 70, 66 },          /* USA */
};
#define GROUND_K 0.886f
static float g_bx = 62, g_by = 62;   /* boundary semi-axes in game metres (x square, y straight) */
static int m_ground = -1;
static float fv_k = 2.9f;            /* field-view pixels per metre, fitted to the ground */
/* "equivalent radius": BOUNDARY on the rope whatever the ground's shape */
static float req(float x, float y) { return BOUNDARY * hypotf(x / g_bx, (y - GROUND_CY) / g_by); }
static void set_ground(int g)
{
    m_ground = g;
    g_bx = GROUND[g].square * GROUND_K;
    g_by = GROUND[g].straight * GROUND_K;
    /* one scale for every ground, fitted to the biggest, so a small ground looks small */
    float mx = 0, my = 0;
    for (int i = 0; i < (int)(sizeof GROUND / sizeof GROUND[0]); i++) {
        mx = fmaxf(mx, GROUND[i].square * GROUND_K);
        my = fmaxf(my, GROUND[i].straight * GROUND_K);
    }
    fv_k = 1.72f;                                    /* = ED_K, so the field view and editor match */
    (void)mx; (void)my;
}
/* the 30-yard circle: two semicircles round the middle stumps joined by straight lines */
static float circle_d(float x, float y)
{
    float cy = clampf(y, 0, PITCH_L);
    return hypotf(x, y - cy);
}
/* Field positions are stored for a round 62 m ground; positions in the deep move out or in with the
 * real boundary in that direction, positions inside the circle stay where they are. */
static void field_to_world(float fx, float fy, float *x, float *y)
{
    float rc = hypotf(fx, fy - GROUND_CY);
    float t = clampf((rc - CIRCLE_R) / (BOUNDARY - CIRCLE_R), 0, 1);
    *x = fx * (1 + t * (g_bx / BOUNDARY - 1));
    *y = GROUND_CY + (fy - GROUND_CY) * (1 + t * (g_by / BOUNDARY - 1));
}
static void world_to_field(float x, float y, float *fx, float *fy)
{
    float a = x, b = y;
    for (int i = 0; i < 6; i++) {
        float wx, wy;
        field_to_world(a, b, &wx, &wy);
        a += x - wx; b += y - wy;
    }
    *fx = a; *fy = b;
}

/* ---------------- field positions (x is towards the off side) ---------------- */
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
static float offsign = -1.0f;      /* screen x sign of the off side: -1 for a right-hander, +1 left-hander */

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
    for (int i = 0; i < 9; i++) if (circle_d(field[i][0], field[i][1]) > CIRCLE_R) n++;
    return n;
}

/* ---------------- deliveries ---------------- */
enum { DT_IN, DT_OUT, DT_OFFCUT, DT_LEGCUT, DT_SLOWER, DT_STRAIGHT,
       DT_OFFSPIN, DT_DOOSRA, DT_LEGSPIN, DT_GOOGLY, DT_TOPSPIN, DT_FLIPPER, DT_DRIFTER, DT_ARMBALL, DT_N };
static const char *DT_NAME[] = { "IN SWING", "OUT SWING", "OFF CUTTER", "LEG CUTTER", "SLOWER", "STRAIGHT",
                                 "OFF SPIN", "DOOSRA", "LEG SPIN", "GOOGLY", "TOP SPIN", "FLIPPER", "DRIFTER", "ARM BALL" };
static bool is_spinner(int bw) { return bw >= BW_OFF; }
static const char *deliv_label(int bw, int dt)
{
    if (bw == BW_SLA && dt == DT_OFFSPIN) return "ORTHODOX";
    if (bw == BW_LWRIST && dt == DT_LEGSPIN) return "CHINAMAN";
    return DT_NAME[dt];
}
static int deliv_menu(int bw, int *out)
{
    switch (bw) {
    case BW_OFF: out[0] = DT_OFFSPIN; out[1] = DT_DOOSRA; out[2] = DT_TOPSPIN; out[3] = DT_DRIFTER; out[4] = DT_ARMBALL; return 5;
    case BW_LEG: case BW_LWRIST:
        out[0] = DT_LEGSPIN; out[1] = DT_GOOGLY; out[2] = DT_TOPSPIN; out[3] = DT_FLIPPER; out[4] = DT_DRIFTER; out[5] = DT_ARMBALL; return 6;
    case BW_SLA: out[0] = DT_OFFSPIN; out[1] = DT_TOPSPIN; out[2] = DT_DRIFTER; out[3] = DT_ARMBALL; return 4;
    default: out[0] = DT_IN; out[1] = DT_OUT; out[2] = DT_OFFCUT; out[3] = DT_LEGCUT; out[4] = DT_SLOWER; out[5] = DT_STRAIGHT; return 6;
    }
}
/* direction the stock ball turns on the screen (+1 = towards screen right) */
static float stock_turn(int bw)
{
    switch (bw) {
    case BW_OFF: return 1;       /* right-arm off break: into a right-hander */
    case BW_LEG: return -1;      /* right-arm leg break: away from a right-hander */
    case BW_SLA: return -1;      /* left-arm orthodox: away from a right-hander */
    case BW_LWRIST: return 1;    /* left-arm wrist spin: into a right-hander */
    }
    return 0;
}
static float deliv_skill(int bw, int dt)     /* stock balls are bowled best */
{
    if (!is_spinner(bw)) return bw == BW_NONE ? 0.55f : dt == DT_SLOWER ? 0.9f : 1.0f;
    if (dt == DT_ARMBALL) return 1.0f;
    if (dt == DT_OFFSPIN || dt == DT_LEGSPIN) return 1.0f;
    if (dt == DT_DOOSRA || dt == DT_GOOGLY) return 0.82f;
    return 0.92f;
}

/* ---------------- match state ---------------- */
typedef struct {
    int team;
    int runs, wkts, balls, extras, fours, sixes;
    int br[11], bb[11], bst[11], b4[11], b6[11];   /* batting: runs, balls, state 0 yet / 1 in / 2 out */
    char how[11][24];
    int wr[11], wb[11], ww[11];                     /* bowling: runs, balls, wickets (fielding XI slot) */
    int striker, nonstriker, next_bat, bowler, last_bowler;
    int over_runs;
} innings_t;
static innings_t inn[2];
static int ci;                 /* current innings */
static int m_overs, m_diff, m_pitch;
static int m_user;
static int m_target;
static bool m_free_hit;
static int xi[2][11];          /* player indices: xi[side][slot] */
static int side_team[2];       /* CR team of side 0 (user) and side 1 (cpu) */
static int user_xi[11];

static int bat_side(void) { return inn[ci].team == side_team[0] ? 0 : 1; }
static int bowl_side(void) { return 1 - bat_side(); }
static bool user_batting(void) { return bat_side() == 0; }
static const cr_player_t *bat_pl(int slot) { return &CR_TEAM[side_team[bat_side()]].p[xi[bat_side()][slot]]; }
static const cr_player_t *bowl_pl(int slot) { return &CR_TEAM[side_team[bowl_side()]].p[xi[bowl_side()][slot]]; }
static const cr_player_t *striker_pl(void) { return bat_pl(inn[ci].striker); }
static const cr_player_t *bowler_pl(void) { return bowl_pl(inn[ci].bowler); }
static bool lefty(const cr_player_t *p) { return p->hand & HD_LEFTBAT; }
static bool leftarm(const cr_player_t *p) { return p->hand & HD_LEFTARM; }
static int max_overs_per_bowler(void) { int m = (m_overs + 4) / 5; return m < 1 ? 1 : m; }
static int pp_overs(void) { int p = m_overs * 3 / 10; return p < 1 ? 1 : p; }
static bool powerplay(void) { return inn[ci].balls / 6 < pp_overs(); }

/* ---------------- playing conditions ----------------
 * fielding: at most 2 outside the 30-yard circle in the powerplay, 4 in the middle overs of a 50-over
 * game, 5 otherwise; never more than 2 behind square on the leg side.
 * bowling: no bowler more than a fifth of the overs, nor two overs in a row; bouncers per over are
 * limited (1 in T20, 2 in longer games) - the next one is a no-ball. */
static int field_limit(void)
{
    if (powerplay()) return 2;
    if (m_overs >= 40 && inn[ci].balls / 6 < m_overs * 4 / 5) return 4;
    return 5;
}
static int bouncer_limit(void) { return m_overs <= 20 ? 1 : 2; }
static int over_bouncers;
static bool leg_behind_square(float fx, float fy) { return fx < -1.5f && fy < 1.0f; }
static int count_leg_behind(void)
{
    int n = 0;
    for (int i = 0; i < 9; i++) if (leg_behind_square(field[i][0], field[i][1])) n++;
    return n;
}
/* make the field legal: bring the fielders nearest the circle inside it, and move extra fielders behind
 * square on the leg side in front of square. Returns true if anything moved. */
static bool field_legalize(int limit)
{
    bool moved = false;
    for (int pass = 0; pass < 2; pass++) {
    while (outside_circle() > limit) {
        int best = -1;
        float bd = 1e9;
        for (int i = 0; i < 9; i++) {
            float d = circle_d(field[i][0], field[i][1]);
            if (d > CIRCLE_R && d < bd) { bd = d; best = i; }
        }
        if (best < 0) break;
        float cy = clampf(field[best][1], 0, PITCH_L), k = (CIRCLE_R - 3) / bd;
        field[best][0] *= k;
        field[best][1] = cy + (field[best][1] - cy) * k;
        moved = true;
    }
    while (count_leg_behind() > 2) {
        int best = -1;
        float by = -1e9;
        for (int i = 0; i < 9; i++)
            if (leg_behind_square(field[i][0], field[i][1]) && field[i][1] > by) { by = field[i][1]; best = i; }
        if (best < 0) break;
        field[best][1] = 2.5f;
        moved = true;
    }
    }
    return moved;
}

/* ---------------- the ball ---------------- */
typedef struct { float x, y, z, vx, vy, vz; bool bounced; int nb; } ball_t;
static ball_t ball;

typedef struct {
    int type;
    float tx, ty;              /* aimed pitching spot */
    float px, py;              /* actual pitching spot */
    float pace;                /* 0..1 from the gauge */
    float kmh, stock, swing, turn, drift, dip, e;
    bool noball, around;
} deliv_t;
static deliv_t dv;
static float ball_len(void) { return dv.py; }   /* where it actually pitched, metres from the batsman */
static float t_arr;            /* seconds from release until the ball reaches the bat */
static float arr_x, arr_z;     /* where it is then */

static float pitch_e(void) { return m_pitch == PITCH_GREEN ? 0.68f : m_pitch == PITCH_DRY ? 0.5f : 0.56f; }   /* green bounces most */

static void deliv_step(ball_t *b, float dt)
{
    if (!b->bounced) { b->vx += (dv.swing + dv.drift) * dt; b->vz -= dv.dip * dt; }
    b->vz -= GRAV * dt;
    b->x += b->vx * dt; b->y += b->vy * dt; b->z += b->vz * dt;
    if (!b->bounced && b->z <= 0.036f) {
        b->z = 0.036f;
        b->bounced = true;
        b->vz = -b->vz * dv.e;
        b->vy *= is_spinner(bowler_pl()->bowl) ? 0.86f : 0.93f;
        b->vx += dv.turn;
    }
}

/* each bowler's arm at release, from his type plus a per-name variation:
 * ra = how far the hand is out from his body, rc = hand height (metres) */
static uint32_t name_hash(const char *n) { uint32_t h = 2166136261u; for (; *n; n++) h = (h ^ (uint8_t)*n) * 16777619u; return h; }
static void bowler_arm(const cr_player_t *p, float *ra, float *rc)
{
    uint32_t h = name_hash(p->name);
    float u1 = (h & 255) / 255.0f, u2 = ((h >> 8) & 255) / 255.0f, u3 = ((h >> 16) & 255) / 255.0f;
    switch (p->bowl) {
    case BW_FAST: case BW_FASTMED:
        if (u3 < 0.12f) { *ra = 0.46f + 0.08f * u2; *rc = 1.86f + 0.10f * u1; }    /* slingy, round-arm */
        else { *ra = 0.10f + 0.14f * u2; *rc = 2.16f + 0.12f * u1; }              /* high arm */
        break;
    case BW_NONE: *ra = 0.18f + 0.1f * u2; *rc = 2.0f + 0.1f * u1; break;
    default: *ra = 0.14f + 0.10f * u2; *rc = 1.96f + 0.10f * u1; break;          /* spinners: lower, more loop */
    }
}
/* release point: right-arm over the wicket bowls from left of the stumps (as seen on TV). The hand
 * stays close to the stumps; a wider arm puts the body further out. */
static float bowler_hand_x(void)
{
    const cr_player_t *p = bowler_pl();
    float s = leftarm(p) ? -1.0f : 1.0f, ra, rc;
    bowler_arm(p, &ra, &rc);
    return dv.around ? s * (0.70f + ra * 0.3f) : -s * (0.36f - ra * 0.3f);
}
static float bowler_body_x(void)
{
    const cr_player_t *p = bowler_pl();
    float ra, rc;
    bowler_arm(p, &ra, &rc);
    return bowler_hand_x() - (leftarm(p) ? -ra : ra);
}
#define REL_Y (19.85f - 0.55f)   /* the bound spot minus the hand's reach forward in P_RELEASE */

static bool preview_mode;        /* launch without the bowler's error, for the trajectory guide */
static void launch_delivery(void)
{
    const cr_player_t *bp = bowler_pl();
    float ab = bp->bowl_ab / 100.0f, sk = deliv_skill(bp->bowl, dv.type);
    float lo, hi;                                          /* pace range by bowler type */
    switch (bp->bowl) {
    case BW_FAST: lo = 128; hi = 150; break;
    case BW_FASTMED: lo = 118; hi = 138; break;
    case BW_NONE: lo = 100; hi = 120; break;
    case BW_LEG: case BW_LWRIST: lo = 72; hi = 92; break;     /* wrist spin: slower, loopier */
    default: lo = 80; hi = 98; break;                         /* finger spin: flatter, quicker */
    }
    float pg = clampf(dv.pace / 0.92f, 0, 1);
    dv.kmh = (lo + (hi - lo) * pg) * (0.95f + 0.05f * ab);
    dv.stock = dv.kmh;
    float leg = -offsign;                                  /* towards the batsman's legs */
    float pf = m_pitch == PITCH_GREEN ? 1.3f : m_pitch == PITCH_FLAT ? 0.7f : 1.0f;
    float sf = m_pitch == PITCH_DRY ? 1.8f : m_pitch == PITCH_GREEN ? 0.7f : 0.95f;    /* dusty turns most */
    float st = stock_turn(bp->bowl);
    dv.swing = dv.turn = dv.drift = dv.dip = 0;
    dv.e = pitch_e();
    switch (dv.type) {
    case DT_IN: dv.swing = leg * 2.3f * ab * pf; break;
    case DT_OUT: dv.swing = -leg * 2.3f * ab * pf; break;
    case DT_OFFCUT: dv.turn = leg * 0.6f * ab * pf; dv.kmh *= 0.88f; break;
    case DT_LEGCUT: dv.turn = -leg * 0.6f * ab * pf; dv.kmh *= 0.88f; break;
    case DT_SLOWER: dv.kmh *= 0.78f; dv.dip = 2.0f; dv.swing = leg * 0.4f; break;
    case DT_STRAIGHT: dv.swing = preview_mode ? 0 : frs() * 0.25f; dv.kmh *= 1.02f; break;
    case DT_OFFSPIN: case DT_LEGSPIN: dv.turn = st * 1.7f * ab * sf; dv.drift = -st * 0.4f * ab; break;   /* natural drift */
    case DT_DOOSRA: case DT_GOOGLY: dv.turn = -st * 1.5f * ab * sf; dv.drift = -st * 0.25f * ab; break;  /* same action */
    case DT_TOPSPIN: dv.dip = 3.0f; dv.e += 0.1f; dv.kmh *= 1.03f; break;
    case DT_FLIPPER: dv.e *= 0.55f; dv.kmh *= 1.08f; break;
    case DT_ARMBALL: dv.e *= 0.75f; dv.kmh *= 1.06f; dv.drift = -st * 0.6f; break;
    case DT_DRIFTER: dv.kmh *= 0.9f; dv.drift = -st * 1.1f * ab; dv.turn = st * 1.2f * ab * sf; break;
    }
    if (m_pitch == PITCH_DRY && !preview_mode) dv.e += frs() * 0.07f;   /* a cracked pitch: uneven bounce */
    if (m_pitch == PITCH_GREEN && !is_spinner(bp->bowl)) dv.e += 0.03f * pg;   /* quicks hit the deck harder */
    if (is_spinner(bp->bowl)) {
        dv.e -= 0.04f;
        float k = 1.3f - 0.6f * pg;                        /* fired in quicker: less turn and drift */
        dv.turn *= k; dv.drift *= k;
        dv.dip += 1.6f * (1.2f - pg);                      /* over-spin: a loopier, dipping flight */
        if (bp->bowl == BW_LEG || bp->bowl == BW_LWRIST) { dv.turn *= 1.2f; dv.drift *= 1.25f; dv.dip += 0.8f; dv.e += 0.03f; }   /* more revs: more turn, drift, dip and bounce */
        else { dv.turn *= 0.85f; dv.dip *= 0.8f; }
    }
    /* swing bowlers get more from a fuller, slower ball; the slinger's low arm skids on */
    if (!is_spinner(bp->bowl) && (dv.type == DT_IN || dv.type == DT_OUT)) dv.swing *= 0.85f + 0.3f * clampf(1 - dv.ty / 9, 0, 1);
    /* accuracy: worse for weak bowlers, rarely-bowled variations and flat-out pace */
    float err = (1.05f - ab * sk) * 0.28f + fmaxf(0, dv.pace - 0.75f) * 0.6f;
    if (bp->bowl == BW_LEG || bp->bowl == BW_LWRIST) err *= 1.15f;          /* wrist spin: harder to control */
    else if (bp->bowl == BW_OFF || bp->bowl == BW_SLA) err *= 0.85f;
    if (preview_mode) err = 0;
    dv.px = dv.tx + gauss() * err * 0.7f;
    dv.py = clampf(dv.ty + gauss() * err * 1.5f, 0.3f, 15.0f);
    float V = dv.kmh / 3.6f;
    float ra, rz;
    bowler_arm(bp, &ra, &rz);
    float rx = bowler_hand_x(), ry = REL_Y;
    float T1 = (ry - dv.py) / (V * 0.97f);
    memset(&ball, 0, sizeof ball);
    ball.x = rx; ball.y = ry; ball.z = rz;
    float ax = dv.swing + dv.drift;
    ball.vy = -(ry - dv.py) / T1;
    ball.vx = (dv.px - rx - 0.5f * ax * T1 * T1) / T1;
    ball.vz = (0.5f * (GRAV + dv.dip) * T1 * T1 - rz) / T1;
    ball_t b = ball;
    float t = 0;
    while (b.y > CONTACT_Y && t < 3) { deliv_step(&b, 1.0f / 240); t += 1.0f / 240; }
    t_arr = t; arr_x = b.x; arr_z = b.z;
}

/* ---------------- projections ---------------- */
static bool bv(float x, float y, float z, float *sx, float *sy, float *s)
{
    float d = CAM_Y - y;
    if (d < 2) return false;
    float k = FOC / d;
    *sx = 200 + x * k; *sy = HOR + (CAM_Z - z) * k;
    if (s) *s = k;
    return true;
}
static float fv_zoom = 1.0f;    /* field-view figures are drawn bigger than scale so they read */
static void fv(float x, float y, float z, float *sx, float *sy)
{
    *sx = FV_CX + x * fv_k;
    *sy = FV_CY + (y - GROUND_CY) * fv_k * FV_SQ - z * fv_k * 0.5f;
}
static void fv_inv(float sx, float sy, float *x, float *y)
{
    *x = (sx - FV_CX) / fv_k;
    *y = GROUND_CY + (sy - FV_CY) / (fv_k * FV_SQ);
}
enum { VIEW_BV, VIEW_FV };
static float fv_ox, fv_oy;     /* figure anchor in the field view (figures are scaled about it) */
static bool project(int view, float x, float y, float z, float *sx, float *sy, float *s)
{
    if (view == VIEW_BV) return bv(x, y, z, sx, sy, s);
    float ax, ay;
    fv(fv_ox, fv_oy, 0, &ax, &ay);
    *sx = ax + (x - fv_ox) * fv_k * fv_zoom;
    *sy = ay + (y - fv_oy) * fv_k * FV_SQ * fv_zoom - z * fv_k * 1.0f * fv_zoom;
    if (s) *s = fv_k * fv_zoom;
    return true;
}
static float view_depth(int view, float y) { return view == VIEW_BV ? CAM_Y - y : -y; }

/* ======================================================================================
 *  3D skeleton players
 *  Local frame: a = to the player's right, b = forward (where the chest faces), c = up (metres).
 *  Poses are written for a right-hander / right-arm bowler; left-handers are mirrored.
 * ==================================================================================== */
typedef struct { float a, b, c; } L3;
typedef struct { L3 pel; float lean, twist, side; L3 lf, rf, lh, rh, bat; } pose_t;
#define POSE_N ((int)(sizeof(pose_t) / sizeof(float)))
static void pose_lerp(pose_t *o, const pose_t *a, const pose_t *b, float t)
{
    const float *pa = (const float *)a, *pb = (const float *)b;
    float *po = (float *)o;
    for (int i = 0; i < POSE_N; i++) po[i] = pa[i] + (pb[i] - pa[i]) * t;
}
#define PZ(pa, pb, pc, le, tw, sd, lfa, lfb, lfc, rfa, rfb, rfc, lha, lhb, lhc, rha, rhb, rhc, ba, bb, bc) \
    { { pa, pb, pc }, le, tw, sd, { lfa, lfb, lfc }, { rfa, rfb, rfc }, { lha, lhb, lhc }, { rha, rhb, rhc }, { ba, bb, bc } }

/* batting (right-hander: the bowler is towards -a, the off side is +b) */
static const pose_t P_STANCE   = PZ(0.02f, 0, 0.90f, 0.30f, 0.15f, 0, -0.30f, 0.02f, 0, 0.22f, 0, 0, -0.02f, 0.30f, 0.86f, 0.00f, 0.30f, 0.78f, 0.14f, 0.36f, 0.0f);
static const pose_t P_BACKLIFT = PZ(0.04f, 0, 0.90f, 0.26f, 0.35f, 0, -0.30f, 0.02f, 0, 0.22f, 0, 0, 0.18f, 0.20f, 1.20f, 0.20f, 0.20f, 1.12f, 0.55f, 0.05f, 1.85f);
static const pose_t P_LEAVE    = PZ(-0.10f, 0, 0.88f, 0.25f, 0.2f, 0, -0.45f, 0.05f, 0, 0.22f, 0, 0, 0.15f, 0.05f, 1.55f, 0.18f, 0.05f, 1.48f, 0.25f, -0.15f, 2.3f);
enum { SH_DRIVE, SH_COVER, SH_ON, SH_FLICK, SH_PULL, SH_CUT, SH_LATECUT, SH_GLANCE, SH_SWEEP, SH_DEF_F, SH_DEF_B, SH_N };
static const pose_t P_HIT[SH_N] = {   /* contact */
    PZ(-0.22f, 0.06f, 0.80f, 0.55f, 0.0f, 0, -0.80f, 0.16f, 0, 0.22f, 0, 0.03f, -0.58f, 0.38f, 0.70f, -0.56f, 0.38f, 0.60f, -0.66f, 0.46f, 0.02f),
    PZ(-0.18f, 0.15f, 0.80f, 0.55f, 0.0f, 0, -0.65f, 0.42f, 0, 0.20f, 0, 0.03f, -0.45f, 0.58f, 0.66f, -0.42f, 0.60f, 0.58f, -0.32f, 1.05f, 0.05f),
    PZ(-0.20f, 0.00f, 0.80f, 0.50f, 0.0f, 0, -0.70f, -0.05f, 0, 0.22f, 0, 0.03f, -0.55f, 0.18f, 0.68f, -0.52f, 0.20f, 0.60f, -0.72f, -0.25f, 0.03f),
    PZ(-0.18f, 0.00f, 0.82f, 0.45f, -0.2f, 0, -0.62f, 0.05f, 0, 0.22f, 0, 0.03f, -0.48f, 0.22f, 0.62f, -0.46f, 0.24f, 0.55f, -0.55f, -0.10f, 0.05f),
    PZ(0.12f, 0.00f, 0.92f, 0.15f, -0.3f, 0, -0.12f, 0.08f, 0, 0.38f, -0.18f, 0, -0.20f, 0.38f, 1.15f, -0.18f, 0.40f, 1.08f, -0.95f, 0.50f, 1.10f),
    PZ(0.05f, 0.15f, 0.85f, 0.35f, 0.1f, 0, -0.25f, 0.08f, 0, 0.22f, 0.38f, 0, 0.00f, 0.62f, 1.00f, 0.02f, 0.60f, 0.95f, -0.30f, 1.38f, 0.85f),
    PZ(0.08f, 0.15f, 0.85f, 0.35f, 0.2f, 0, -0.25f, 0.08f, 0, 0.25f, 0.30f, 0, 0.15f, 0.55f, 0.85f, 0.17f, 0.55f, 0.80f, 0.75f, 1.00f, 0.55f),
    PZ(-0.12f, 0.00f, 0.85f, 0.40f, -0.1f, 0, -0.55f, 0.05f, 0, 0.22f, 0, 0.03f, -0.38f, 0.22f, 0.72f, -0.36f, 0.22f, 0.66f, -0.38f, -0.25f, 0.08f),
    PZ(-0.05f, 0.05f, 0.48f, 0.55f, 0.0f, 0, -0.78f, 0.12f, 0, 0.35f, 0.00f, 0, -0.60f, 0.40f, 0.36f, -0.58f, 0.42f, 0.30f, -1.10f, 0.35f, 0.12f),
    PZ(-0.20f, 0.05f, 0.84f, 0.55f, 0.0f, 0, -0.62f, 0.12f, 0, 0.22f, 0, 0.02f, -0.52f, 0.34f, 0.76f, -0.50f, 0.35f, 0.66f, -0.60f, 0.38f, 0.05f),
    PZ(0.10f, 0.02f, 0.92f, 0.30f, 0.0f, 0, -0.10f, 0.05f, 0, 0.32f, 0.05f, 0, -0.15f, 0.38f, 1.12f, -0.13f, 0.38f, 1.02f, -0.22f, 0.42f, 0.28f),
};
static const pose_t P_FOLLOW[SH_N] = {   /* follow-through */
    PZ(-0.25f, 0.08f, 0.82f, 0.35f, -0.6f, 0, -0.80f, 0.16f, 0, 0.22f, 0, 0.10f, -0.42f, 0.15f, 1.55f, -0.38f, 0.18f, 1.45f, -0.15f, -0.10f, 2.2f),
    PZ(-0.20f, 0.15f, 0.82f, 0.35f, -0.4f, 0, -0.65f, 0.42f, 0, 0.20f, 0, 0.10f, -0.10f, 0.60f, 1.50f, -0.05f, 0.55f, 1.42f, 0.35f, 0.55f, 2.0f),
    PZ(-0.22f, 0.00f, 0.82f, 0.35f, -0.8f, 0, -0.70f, -0.05f, 0, 0.22f, 0, 0.10f, -0.30f, -0.25f, 1.40f, -0.26f, -0.20f, 1.32f, 0.25f, -0.60f, 1.85f),
    PZ(-0.18f, 0.00f, 0.84f, 0.35f, -0.9f, 0, -0.62f, 0.05f, 0, 0.22f, 0, 0.08f, -0.20f, -0.30f, 0.95f, -0.18f, -0.28f, 0.90f, 0.30f, -0.80f, 0.70f),
    PZ(0.12f, 0.00f, 0.92f, 0.10f, -1.1f, 0, -0.12f, 0.08f, 0.05f, 0.38f, -0.18f, 0, 0.30f, -0.25f, 1.35f, 0.32f, -0.20f, 1.28f, 0.95f, -0.55f, 1.55f),
    PZ(0.05f, 0.15f, 0.86f, 0.30f, 0.0f, 0, -0.25f, 0.08f, 0, 0.22f, 0.38f, 0, 0.15f, 0.55f, 1.50f, 0.18f, 0.52f, 1.42f, 0.55f, 0.95f, 2.0f),
    PZ(0.08f, 0.15f, 0.86f, 0.30f, 0.3f, 0, -0.25f, 0.08f, 0, 0.25f, 0.30f, 0, 0.25f, 0.50f, 1.00f, 0.27f, 0.50f, 0.95f, 0.95f, 0.75f, 0.75f),
    PZ(-0.12f, 0.00f, 0.86f, 0.35f, -0.5f, 0, -0.55f, 0.05f, 0, 0.22f, 0, 0.05f, -0.15f, -0.15f, 0.90f, -0.13f, -0.13f, 0.86f, 0.35f, -0.60f, 0.50f),
    PZ(-0.05f, 0.05f, 0.50f, 0.45f, -0.8f, 0, -0.78f, 0.12f, 0, 0.35f, 0.00f, 0, -0.10f, -0.15f, 0.75f, -0.08f, -0.13f, 0.70f, 0.55f, -0.75f, 0.85f),
    PZ(-0.20f, 0.05f, 0.84f, 0.55f, 0.0f, 0, -0.62f, 0.12f, 0, 0.22f, 0, 0.02f, -0.52f, 0.34f, 0.76f, -0.50f, 0.35f, 0.66f, -0.60f, 0.38f, 0.05f),
    PZ(0.10f, 0.02f, 0.92f, 0.30f, 0.0f, 0, -0.10f, 0.05f, 0, 0.32f, 0.05f, 0, -0.15f, 0.38f, 1.12f, -0.13f, 0.38f, 1.02f, -0.22f, 0.42f, 0.28f),
};
static const pose_t P_LOFT_FOLLOW = PZ(-0.25f, 0.05f, 0.88f, 0.20f, -0.8f, 0, -0.80f, 0.16f, 0, 0.22f, 0, 0.15f, -0.30f, 0.05f, 1.80f, -0.25f, 0.08f, 1.72f, 0.25f, -0.10f, 2.45f);

/* bowling (right-arm; forward b = towards the batsman). The origin is fixed from the bound onwards. */
static const pose_t P_BOUND   = PZ(0, -0.6f, 1.25f, -0.05f, 0.9f, 0, -0.10f, -0.35f, 0.45f, 0.12f, -0.85f, 0.60f, -0.25f, -0.15f, 2.05f, 0.25f, -0.95f, 1.25f, 0, 0, 0);
static const pose_t P_BACKFOOT = PZ(0, 0.0f, 0.95f, 0.00f, 1.1f, 0, -0.05f, 0.85f, 0.25f, 0.12f, 0.00f, 0.00f, -0.20f, 0.75f, 1.95f, 0.30f, -0.55f, 0.95f, 0, 0, 0);
static const pose_t P_RELEASE = PZ(0, 0.35f, 0.97f, 0.25f, 0.0f, 0, -0.05f, 0.95f, 0.00f, 0.12f, -0.10f, 0.10f, -0.42f, 0.25f, 0.95f, 0.18f, 0.55f, 2.25f, 0, 0, 0);
static const pose_t P_FOLLOWB = PZ(0, 0.95f, 0.85f, 0.95f, -0.7f, 0, -0.05f, 0.95f, 0.00f, 0.10f, 1.35f, 0.25f, -0.45f, 0.55f, 0.75f, -0.35f, 1.25f, 0.65f, 0, 0, 0);

/* fielding, keeping, umpiring */
static const pose_t P_READY   = PZ(0, 0, 0.78f, 0.55f, 0, 0, -0.25f, 0.05f, 0, 0.25f, 0.05f, 0, -0.18f, 0.32f, 0.62f, 0.18f, 0.32f, 0.62f, 0, 0, 0);
static const pose_t P_STAND   = PZ(0, 0, 0.95f, 0.05f, 0, 0, -0.14f, 0, 0, 0.14f, 0, 0, -0.26f, 0.02f, 0.72f, 0.26f, 0.02f, 0.72f, 0, 0, 0);
static const pose_t P_DIVE    = PZ(0, 0.6f, 0.28f, 1.45f, 0, 0, -0.20f, -0.40f, 0.15f, 0.20f, -0.50f, 0.30f, -0.15f, 1.35f, 0.25f, 0.15f, 1.40f, 0.30f, 0, 0, 0);
static const pose_t P_PICKUP  = PZ(0, 0.1f, 0.65f, 1.10f, 0, 0, -0.25f, 0.10f, 0, 0.25f, -0.10f, 0, -0.10f, 0.60f, 0.10f, 0.10f, 0.60f, 0.10f, 0, 0, 0);
static const pose_t P_THROW_A = PZ(0, 0, 0.95f, 0.10f, 1.0f, 0, -0.10f, 0.40f, 0, 0.12f, -0.30f, 0, -0.30f, 0.60f, 1.50f, 0.25f, -0.60f, 1.60f, 0, 0, 0);
static const pose_t P_THROW_B = PZ(0, 0.2f, 0.92f, 0.40f, -0.6f, 0, -0.10f, 0.40f, 0, 0.12f, -0.10f, 0.15f, -0.35f, -0.10f, 1.00f, -0.20f, 0.70f, 1.50f, 0, 0, 0);
static const pose_t P_CATCH   = PZ(0, 0, 0.90f, 0.10f, 0, 0, -0.18f, 0.05f, 0, 0.18f, 0.05f, 0, -0.08f, 0.35f, 1.25f, 0.08f, 0.35f, 1.25f, 0, 0, 0);
static const pose_t P_CHEER   = PZ(0, 0, 0.98f, -0.10f, 0, 0, -0.18f, 0, 0.05f, 0.18f, 0, 0, -0.35f, 0.10f, 2.00f, 0.35f, 0.10f, 2.00f, 0, 0, 0);
static const pose_t P_KEEP    = PZ(0, 0, 0.48f, 0.50f, 0, 0, -0.32f, 0.08f, 0, 0.32f, 0.08f, 0, -0.05f, 0.45f, 0.42f, 0.05f, 0.45f, 0.42f, 0, 0, 0);
static const pose_t P_KEEP_UP = PZ(0, 0, 0.85f, 0.30f, 0, 0, -0.30f, 0.08f, 0, 0.30f, 0.08f, 0, -0.06f, 0.40f, 0.95f, 0.06f, 0.40f, 0.95f, 0, 0, 0);
static const pose_t P_UMP     = PZ(0, 0, 0.93f, 0.12f, 0, 0, -0.14f, 0, 0, 0.14f, 0, 0, -0.12f, 0.20f, 0.85f, 0.12f, 0.20f, 0.85f, 0, 0, 0);
static const pose_t P_UMP_OUT = PZ(0, 0, 0.95f, 0.00f, 0, 0, -0.14f, 0, 0, 0.14f, 0, 0, -0.20f, 0.10f, 0.80f, 0.08f, 0.25f, 2.10f, 0, 0, 0);
static const pose_t P_UMP_SIX = PZ(0, 0, 0.95f, 0.00f, 0, 0, -0.14f, 0, 0, 0.14f, 0, 0, -0.22f, 0.05f, 2.10f, 0.22f, 0.05f, 2.10f, 0, 0, 0);
static const pose_t P_UMP_WIDE = PZ(0, 0, 0.95f, 0.00f, 0, 0, -0.18f, 0, 0, 0.18f, 0, 0, -0.80f, 0.05f, 1.40f, 0.80f, 0.05f, 1.40f, 0, 0, 0);
static const pose_t P_UMP_NB  = PZ(0, 0, 0.95f, 0.00f, 0, 0, -0.14f, 0, 0, 0.14f, 0, 0, -0.20f, 0.10f, 0.80f, 0.80f, 0.05f, 1.40f, 0, 0, 0);

static void pose_run(pose_t *o, float phase, float sp, bool carry_bat)
{
    float s = sinf(phase), c = cosf(phase);
    memset(o, 0, sizeof *o);
    o->pel = (L3){ 0, 0.05f * sp, 0.93f + 0.04f * fabsf(c) * sp };
    o->lean = 0.08f + 0.25f * sp; o->twist = 0.18f * s * sp;
    o->lf = (L3){ -0.11f, 0.42f * s * sp, fmaxf(0, -c) * 0.25f * sp };
    o->rf = (L3){ 0.11f, -0.42f * s * sp, fmaxf(0, c) * 0.25f * sp };
    o->lh = (L3){ -0.24f, -0.30f * s * sp + 0.08f, 0.95f + 0.12f * fmaxf(0, -s) * sp };
    o->rh = (L3){ 0.24f, 0.30f * s * sp + 0.08f, 0.95f + 0.12f * fmaxf(0, s) * sp };
    if (carry_bat) { o->rh = (L3){ 0.22f, 0.38f, 0.92f }; o->bat = (L3){ 0.26f, 1.20f, 0.45f }; }
}

typedef struct { uint16_t shirt, trim, pants, skin, helmet; uint8_t pads, bat, gloves, cap; } look_t;
enum { CAP_NONE, CAP_CAP, CAP_HELMET, CAP_HAT };
typedef struct { float ox, oy, fx, fy; bool mirror; int view; } xf_t;
typedef struct { float x, y, z; } W3;

static W3 to_w(const xf_t *t, L3 l)
{
    float a = t->mirror ? -l.a : l.a;
    float rx = -t->fy, ry = t->fx;
    return (W3){ t->ox + a * rx + l.b * t->fx, t->oy + a * ry + l.b * t->fy, l.c };
}
static L3 l3(float a, float b, float c) { return (L3){ a, b, c }; }
static L3 add(L3 p, L3 q) { return (L3){ p.a + q.a, p.b + q.b, p.c + q.c }; }
static L3 sub(L3 p, L3 q) { return (L3){ p.a - q.a, p.b - q.b, p.c - q.c }; }
static L3 mul(L3 p, float k) { return (L3){ p.a * k, p.b * k, p.c * k }; }
static float len3(L3 p) { return sqrtf(p.a * p.a + p.b * p.b + p.c * p.c); }
static L3 ik2(L3 A, L3 T, float l1, float l2, L3 pole)
{
    L3 d = sub(T, A);
    float dl = len3(d);
    if (dl < 1e-4f) return add(A, l3(0, 0, -l1));
    if (dl > l1 + l2 - 0.002f) dl = l1 + l2 - 0.002f;
    L3 u = mul(d, 1.0f / len3(d));
    float x = (l1 * l1 - l2 * l2 + dl * dl) / (2 * dl);
    float h = sqrtf(fmaxf(l1 * l1 - x * x, 0));
    float pd = pole.a * u.a + pole.b * u.b + pole.c * u.c;
    L3 perp = sub(pole, mul(u, pd));
    float pl = len3(perp);
    if (pl < 1e-4f) perp = l3(0, 1, 0); else perp = mul(perp, 1.0f / pl);
    return add(add(A, mul(u, x)), mul(perp, h));
}

typedef struct { float x0, y0, x1, y1, w, d; uint16_t c; uint8_t disc, taper; } seg_t;
#define SEG_MAX 32
static seg_t SEG[SEG_MAX];
static int nseg;
static uint8_t seg_taper;        /* next limbs narrow towards their far end */
static const xf_t *cur_xf;
static void seg_add(L3 p, L3 q, float w, uint16_t c, int disc)
{
    if (nseg >= SEG_MAX) return;
    W3 a = to_w(cur_xf, p), b = to_w(cur_xf, q);
    float ax, ay, bx2, by2, s;
    if (!project(cur_xf->view, a.x, a.y, a.z, &ax, &ay, &s)) return;
    if (!project(cur_xf->view, b.x, b.y, b.z, &bx2, &by2, NULL)) return;
    seg_t *g = &SEG[nseg++];
    g->x0 = ax; g->y0 = ay; g->x1 = bx2; g->y1 = by2;
    g->w = fmaxf(w * s, 0.7f);
    g->d = view_depth(cur_xf->view, (a.y + b.y) * 0.5f);
    if (cur_xf->view != VIEW_BV) g->d -= (a.x + b.x) * 0.001f;
    g->c = c; g->disc = (uint8_t)disc; g->taper = seg_taper;
}

/* draw a player; arm_phi (radians) overrides the bowling arm (windmill), NAN = off */
static void draw_body(const pose_t *p, const xf_t *xf, const look_t *lk, float arm_phi)
{
    cur_xf = xf;
    nseg = 0;
    if (xf->view == VIEW_FV) { fv_ox = xf->ox; fv_oy = xf->oy; }
    L3 U = l3(sinf(p->side), sinf(p->lean), cosf(p->lean));
    L3 P = p->pel;
    L3 N = add(P, mul(U, 0.50f)), H = add(P, mul(U, 0.66f));
    L3 Ra = l3(cosf(p->twist), -sinf(p->twist), 0);
    L3 LS = add(sub(N, mul(Ra, 0.19f)), l3(0, 0, -0.03f)), RS = add(add(N, mul(Ra, 0.19f)), l3(0, 0, -0.03f));
    L3 LH = add(P, l3(-0.10f, 0, -0.02f)), RH = add(P, l3(0.10f, 0, -0.02f));
    L3 lf = p->lf, rf = p->rf;
    lf.c += 0.05f; rf.c += 0.05f;
    L3 lk_ = ik2(LH, lf, 0.47f, 0.47f, l3(0, 1, 0.2f)), rk = ik2(RH, rf, 0.47f, 0.47f, l3(0, 1, 0.2f));
    L3 lh = p->lh, rh = p->rh;
    if (!isnan(arm_phi)) rh = add(RS, mul(l3(0.05f, sinf(arm_phi), -cosf(arm_phi)), 0.62f));
    L3 le = ik2(LS, lh, 0.31f, 0.29f, l3(-0.5f, -0.6f, -0.6f)), re = ik2(RS, rh, 0.31f, 0.29f, l3(0.5f, -0.6f, -0.6f));
    uint16_t legc = lk->pants, shin = lk->pads ? RGB(240, 240, 232) : lk->pants;
    seg_taper = 1;
    seg_add(LH, lk_, 0.16f, legc, 0); seg_add(lk_, lf, lk->pads ? 0.15f : 0.12f, shin, 0);
    seg_add(RH, rk, 0.16f, legc, 0); seg_add(rk, rf, lk->pads ? 0.15f : 0.12f, shin, 0);
    seg_taper = 0;
    if (lk->pads) { seg_add(lk_, lk_, 0.17f, RGB(250, 250, 244), 1); seg_add(rk, rk, 0.17f, RGB(250, 250, 244), 1); }   /* knee rolls */
    seg_add(lf, add(lf, l3(0, 0.13f, -0.03f)), 0.10f, RGB(235, 235, 235), 0);           /* shoes */
    seg_add(rf, add(rf, l3(0, 0.13f, -0.03f)), 0.10f, RGB(235, 235, 235), 0);
    /* torso: width depends on how square-on it is to the camera */
    W3 ra = to_w(xf, add(N, Ra)), n0 = to_w(xf, N);
    float lat = fabsf(ra.x - n0.x);
    seg_taper = 2;                                      /* chest wider than the waist */
    seg_add(add(P, mul(U, 0.02f)), add(P, mul(U, 0.42f)), 0.20f + 0.17f * lat, lk->shirt, 0);
    seg_taper = 0;
    seg_add(LS, RS, 0.13f, lk->trim, 0);                /* shoulders in the team's trim */
    seg_add(LH, RH, 0.15f, legc, 0);
    seg_taper = 1;
    seg_add(LS, le, 0.105f, lk->shirt, 0); seg_add(le, lh, 0.085f, lk->skin, 0);
    seg_add(RS, re, 0.105f, lk->shirt, 0); seg_add(re, rh, 0.085f, lk->skin, 0);
    seg_taper = 0;
    if (lk->gloves) { seg_add(lh, lh, lk->gloves == 2 ? 0.16f : 0.11f, lk->gloves == 2 ? RGB(220, 200, 150) : RGB(245, 245, 245), 1);
                      seg_add(rh, rh, lk->gloves == 2 ? 0.16f : 0.11f, lk->gloves == 2 ? RGB(220, 200, 150) : RGB(245, 245, 245), 1); }
    seg_add(add(N, l3(0, 0, 0.05f)), add(N, l3(0, 0, 0.09f)), 0.09f, lk->skin, 0);       /* neck */
    seg_add(H, H, 0.23f, lk->skin, 1);
    if (lk->cap == CAP_HELMET) {
        seg_add(add(H, l3(0, -0.02f, 0.04f)), add(H, l3(0, -0.02f, 0.04f)), 0.25f, lk->helmet, 1);
        seg_add(add(H, l3(0, 0.08f, 0.07f)), add(H, l3(0, 0.17f, 0.05f)), 0.07f, shade565(lk->helmet, 0.7f), 0);    /* peak */
        seg_add(add(H, l3(0, 0.12f, -0.01f)), add(H, l3(0, 0.12f, -0.11f)), 0.12f, RGB(150, 152, 160), 0);          /* grille */
    }
    else if (lk->cap == CAP_CAP) seg_add(add(H, l3(0, 0.03f, 0.07f)), add(H, l3(0, 0.13f, 0.06f)), 0.12f, lk->helmet, 0);
    else if (lk->cap == CAP_HAT) seg_add(add(H, l3(-0.14f, 0, 0.06f)), add(H, l3(0.14f, 0, 0.06f)), 0.09f, RGB(245, 245, 240), 0);
    if (lk->bat) {
        L3 hm = mul(add(lh, rh), 0.5f);
        L3 d = sub(p->bat, hm);
        float dl = len3(d);
        if (dl > 1e-3f) d = mul(d, 1.0f / dl);
        seg_add(hm, add(hm, mul(d, 0.30f)), 0.05f, RGB(30, 30, 30), 0);
        seg_add(add(hm, mul(d, 0.30f)), add(hm, mul(d, 0.86f)), 0.11f, RGB(228, 198, 135), 0);
    }
    for (int i = 1; i < nseg; i++)
        for (int j = i; j > 0 && SEG[j].d > SEG[j - 1].d; j--) { seg_t t = SEG[j]; SEG[j] = SEG[j - 1]; SEG[j - 1] = t; }
    /* shadow, cast by a sun high behind the camera's right shoulder */
    float sx, sy, s = 0;
    W3 o = to_w(xf, l3(P.a, P.b, 0));
    if (project(xf->view, o.x, o.y, 0, &sx, &sy, &s)) {
        ellipse_blend_f(sx + 0.22f * s, sy - 0.04f * s, 0.46f * s + 0.8f, 0.13f * s + 0.5f, BLACK);
        ellipse_blend_f(sx + 0.10f * s, sy, 0.22f * s + 0.5f, 0.08f * s + 0.4f, BLACK);
    }
    /* close up: dark outline, tapered limbs and a light edge; far away: plain strokes */
    bool rich = s > 4.5f;                 /* field-view figures get a fine (one native pixel) outline */
    float ow = s > 9 ? 0.9f : 0.5f;
    for (int i = 0; i < nseg; i++) {
        seg_t *g = &SEG[i];
        if (g->disc) {
            if (rich) disc_f(g->x0, g->y0, g->w * 0.5f + ow * 0.5f, shade565(g->c, 0.35f));
            disc_f(g->x0, g->y0, g->w * 0.5f, g->c);
            if (rich && g->w > 2.5f) disc_f(g->x0 - g->w * 0.14f, g->y0 - g->w * 0.14f, g->w * 0.2f, shade565(g->c, 1.2f));
            continue;
        }
        if (!rich) { thick_line(g->x0, g->y0, g->x1, g->y1, g->w, g->c); continue; }
        float mx = (g->x0 + g->x1) * 0.5f, my = (g->y0 + g->y1) * 0.5f;
        float w0 = g->w, w1 = g->taper == 1 ? g->w * 0.8f : g->taper == 2 ? g->w * 0.78f : g->w;
        uint16_t oc = shade565(g->c, 0.35f);
        if (g->taper == 2) { float t = w0; w0 = w1; w1 = t; }      /* torso: narrow waist, wide chest */
        thick_line(g->x0, g->y0, mx, my, w0 + ow, oc);
        thick_line(mx, my, g->x1, g->y1, w1 + ow, oc);
        thick_line(g->x0, g->y0, mx, my, w0, g->c);
        thick_line(mx, my, g->x1, g->y1, w1, g->c);
        if (g->w > 2.2f) {                                         /* light edge on the sun side */
            float dx = g->x1 - g->x0, dy = g->y1 - g->y0, l = hypotf(dx, dy) + 1e-3f;
            float nx = -dy / l, ny = dx / l;
            if (nx + ny > 0) { nx = -nx; ny = -ny; }
            float o2 = g->w * 0.26f;
            thick_line(g->x0 + nx * o2, g->y0 + ny * o2, g->x1 + nx * o2, g->y1 + ny * o2, g->w * 0.22f, shade565(g->c, 1.22f));
        }
    }
}

static look_t look_player(int side, const cr_player_t *p, bool batting, bool keeper)
{
    const cr_team_t *t = &CR_TEAM[side_team[side]];
    look_t l;
    l.shirt = kitc(t->kit);
    l.trim = kitc(t->trim);
    l.pants = shade565(l.shirt, 0.72f);
    l.helmet = shade565(l.shirt, 0.45f);
    l.skin = p ? skin_of(p->name) : RGB(200, 150, 110);
    l.pads = batting || keeper;
    l.bat = batting;
    l.gloves = keeper ? 2 : batting ? 1 : 0;
    l.cap = batting || keeper ? CAP_HELMET : CAP_CAP;
    return l;
}
static const look_t LOOK_UMP = { RGB(25, 30, 45), RGB(255, 255, 255), RGB(40, 40, 50), RGB(200, 150, 110), RGB(245, 245, 240), 0, 0, 0, CAP_HAT };

/* ---------------- prerendered stadium backgrounds ---------------- */
static uint16_t *bg_bv, *bg_fv;
static int bg_pitch = -1, bg_ground = -1;

/* smooth value noise, 0..1 */
static float vnoise(float x, float y)
{
    float fx = floorf(x), fy = floorf(y);
    uint32_t ix = (uint32_t)((int)fx + 100000), iy = (uint32_t)((int)fy + 100000);
    float tx = x - fx, ty = y - fy;
    tx = tx * tx * (3 - 2 * tx); ty = ty * ty * (3 - 2 * ty);
    float a = (hsh(ix, iy) & 1023) / 1023.0f, b = (hsh(ix + 1, iy) & 1023) / 1023.0f;
    float c = (hsh(ix, iy + 1) & 1023) / 1023.0f, d = (hsh(ix + 1, iy + 1) & 1023) / 1023.0f;
    return a + (b - a) * tx + (c - a) * ty + (a - b - c + d) * tx * ty;
}
/* outfield: natural grass, mown in stripes along the pitch, worn on the run-ups and behind the keeper */
static uint16_t grass(float x, float y, uint32_t h)
{
    int stripe = ((int)floorf((x + 300) / 4.0f)) & 1;
    float n = vnoise(x * 0.3f, y * 0.3f) * 0.6f + vnoise(x * 1.6f, y * 1.6f) * 0.4f;
    uint16_t c = stripe ? RGB(104, 162, 68) : RGB(84, 141, 56);
    c = shade565(c, 0.9f + 0.18f * n);
    float wy = 0;
    if (y > PITCH_L + 1.2f && y < PITCH_L + 24) wy = 1 - (y - PITCH_L - 1.2f) / 22.8f;
    else if (y < -1.2f && y > -7) wy = 0.6f * (1 - (-1.2f - y) / 5.8f);
    float ax = fabsf(x);
    if (ax < 2.2f && wy > 0) c = lerp565(c, RGB(150, 148, 98), 0.32f * wy * (1 - ax / 2.2f) * (0.6f + 0.4f * n));
    if ((h & 31) == 0) c = shade565(c, 0.9f);
    else if ((h & 31) == 1) c = shade565(c, 1.08f);
    return c;
}
/* cellular crack pattern: small near a crack line (distance between the two nearest cell points) */
static float crack_d(float x, float y)
{
    float gx = floorf(x), gy = floorf(y), d1 = 9, d2 = 9;
    for (int j = -1; j <= 1; j++)
        for (int i = -1; i <= 1; i++) {
            uint32_t hh = hsh((uint32_t)((int)gx + i + 1000), (uint32_t)((int)gy + j + 1000));
            float px = gx + i + (hh & 255) / 255.0f, py = gy + j + ((hh >> 8) & 255) / 255.0f;
            float d = (x - px) * (x - px) + (y - py) * (y - py);
            if (d < d1) { d2 = d1; d1 = d; } else if (d < d2) d2 = d;
        }
    return sqrtf(d2) - sqrtf(d1);
}
/* the pitch, after real ones: GREEN = a mottled live-grass strip, DRY = brown and cracked into
 * plates with dusty patches, FLAT = bare, smooth, light sandy earth. Edges fade into the outfield. */
static uint16_t pitch_col(float x, float y, uint32_t h)
{
    float ax = fabsf(x);
    float n = vnoise(x * 2.2f, y * 0.9f), n2 = vnoise(x * 7.0f + 7, y * 4.0f), n3 = vnoise(x * 18 + 3, y * 14);
    uint16_t c;
    switch (m_pitch) {
    case PITCH_GREEN: {
        c = lerp565(RGB(118, 150, 64), RGB(164, 176, 92), n);              /* live grass, lighter than the outfield */
        c = lerp565(c, RGB(186, 178, 112), clampf(n2 * 1.4f - 0.85f, 0, 0.6f));   /* straw patches */
        int band = ((int)floorf((y + 50) / 2.4f)) & 1;                      /* faint roller bands */
        if (band) c = shade565(c, 1.04f);
        c = shade565(c, 0.92f + 0.14f * n3);
        break;
    }
    case PITCH_DRY: {
        c = lerp565(RGB(150, 112, 72), RGB(190, 152, 104), n);              /* baked brown */
        c = lerp565(c, RGB(206, 176, 132), clampf(n2 * 1.6f - 0.9f, 0, 0.7f));   /* dust */
        float cd = crack_d(x * 3.3f, y * 2.7f);
        if (cd < 0.05f) c = lerp565(c, RGB(70, 48, 30), 0.75f - cd * 8);   /* plates and cracks */
        else if (cd < 0.12f) c = shade565(c, 0.9f);                         /* lifted plate edges */
        else if (crack_d(x * 8.0f + 9, y * 6.0f) < 0.04f) c = shade565(c, 0.8f);
        c = shade565(c, 0.93f + 0.12f * n3);
        break;
    }
    default: {
        c = lerp565(RGB(176, 142, 100), RGB(210, 178, 132), n);             /* bare sandy earth */
        if (ax < 0.8f) c = shade565(c, 1.05f - 0.06f * ax);                 /* rolled middle */
        c = lerp565(c, RGB(150, 118, 82), clampf(n2 * 1.5f - 1.0f, 0, 0.4f));    /* darker scuffs */
        if ((hsh((uint32_t)(int)(x * 40 + 900), (uint32_t)(int)(y * 40 + 900)) & 63) == 0) c = shade565(c, 0.82f);   /* grit */
        c = shade565(c, 0.95f + 0.08f * n3);
        break;
    }
    }
    /* worn ends: the batsman's guard and the bowler's landing area, and the footmarks outside off */
    float ends = fminf(fabsf(y - 1.0f), fabsf(y - (PITCH_L - 1.0f)));
    if (ends < 1.8f && ax < 0.7f) c = lerp565(c, m_pitch == PITCH_GREEN ? RGB(170, 150, 104) : RGB(196, 164, 120), (1 - ends / 1.8f) * 0.55f * (0.5f + n2 * 0.5f));
    for (int e = 0; e < 2; e++) {
        float yy = e ? PITCH_L - 3.4f : 3.4f;
        float fm = hypotf((ax - 0.8f) / 0.36f, (y - yy) / 1.8f);
        if (fm < 1) c = lerp565(c, m_pitch == PITCH_DRY ? RGB(120, 88, 56) : RGB(150, 122, 86), (1 - fm) * 0.55f * (0.4f + 0.6f * n3));
    }
    /* ragged edges into the outfield grass */
    float edge = 1.28f + 0.2f * vnoise(y * 3.0f, x * 2.0f);
    if (ax > edge) c = lerp565(c, grass(x, y, h), clampf((ax - edge) / 0.14f, 0, 1));
    if ((h & 7) == 0) c = shade565(c, 0.95f);
    return c;
}
/* beyond the rope: boards, black sightscreens at both ends, then the stands */
static uint16_t stands(float ang, float r, uint32_t h)
{
    float straight = fabsf(fabsf(ang) - PI / 2);
    if (straight < 0.085f && r < 71) return r < 64.5f ? RGB(14, 16, 20) : RGB(26, 28, 36);
    if (r < 64.5f) {                                         /* LED advertising boards */
        int seg = (int)((ang + PI) * 12) % 4;
        static const uint16_t AD[4] = { RGB(20, 60, 160), RGB(200, 30, 40), RGB(240, 200, 30), RGB(30, 140, 80) };
        uint16_t c = AD[seg];
        if ((h & 3) == 0) c = shade565(c, 1.25f);
        return r > 63.9f ? shade565(c, 0.6f) : c;
    }
    int tier = (int)((r - 64.5f) / 3.5f);
    if (((int)((r - 64.5f) * 4)) % 14 == 0) return RGB(60, 60, 70);    /* walkways */
    static const uint16_t CROWD[8] = { RGB(220, 60, 60), RGB(60, 100, 220), RGB(240, 220, 80), RGB(250, 250, 250),
                                       RGB(40, 160, 80), RGB(250, 140, 40), RGB(160, 80, 200), RGB(30, 30, 40) };
    uint16_t c = lerp565(CROWD[h & 7], RGB(70, 72, 90), 0.4f);
    if (((h >> 3) & 3) == 3) c = RGB(64, 66, 84);           /* empty seats */
    return shade565(c, 0.95f - tier * 0.05f);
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
static uint16_t ground_px(float x, float y, uint32_t h, uint32_t hs, float tol, float dash)
{
    float r = req(x, y);
    if (r >= BOUNDARY) return stands(atan2f(y - GROUND_CY, x), r, hs);
    uint16_t c = grass(x, y, h);
    if (fabsf(x) < 1.65f && y > -1.3f && y < PITCH_L + 1.3f) c = pitch_col(x, y, h);
    else if (fabsf(circle_d(x, y) - CIRCLE_R) < tol && ((int)((atan2f(y - GROUND_CY, x) + PI) * dash) & 1)) c = RGB(235, 240, 235);
    if (r > BOUNDARY - 0.6f) c = RGB(240, 240, 240);                 /* the rope */
    else if (r > BOUNDARY - 3.0f) c = shade565(c, 0.93f);            /* worn edge inside the rope */
    return c;
}

static void build_backgrounds(void)
{
    if (bg_pitch == m_pitch && bg_ground == m_ground && bg_bv) return;
    size_t n = (size_t)g_gw * g_gh;
    if (!bg_bv) bg_bv = malloc(n * 2);
    if (!bg_fv) bg_fv = malloc(n * 2);
    const int S = g_gs;
    const float inv = 1.0f / S;
    float keep_s = cam_s;
    cam_s = 1.0f;                                    /* the ground is drawn wide and magnified later */
    /* broadcast view */
    for (int ny = 0; ny < g_gh; ny++) {
        float ly = (ny + 0.5f) * inv;
        float d = CAM_Z * FOC / (ly - HOR);
        float wy = CAM_Y - d;
        float tol = 0.7f * d * d / (CAM_Z * FOC * S) + 0.04f;
        for (int nx = 0; nx < g_gw; nx++) {
            float wx = ((nx + 0.5f) * inv - 200) * d / FOC;
            bg_bv[ny * g_gw + nx] = ground_px(wx, wy, hsh(nx, ny), hsh(nx / (2 * S), ny / (2 * S)), tol, 60);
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
            bg_fv[ny * g_gw + nx] = ground_px(x, y, hsh(nx, ny), hsh(nx / (2 * S), ny / (2 * S)), 0.35f, 30);
        }
    }
    g_scr = bg_fv;
    creases(false);
    /* floodlight towers round the stadium */
    for (int i = 0; i < 4; i++) {
        float a = PI / 4 + i * PI / 2;
        float x = cosf(a) * g_bx * 1.16f, y = GROUND_CY + sinf(a) * g_by * 1.16f, bx, by, tx, ty;
        fv(x, y, 0, &bx, &by);
        fv(x, y, 15, &tx, &ty);
        thick_line(bx, by, tx, ty, 1.6f, RGB(70, 74, 84));
        rect((int)tx - 6, (int)ty - 4, 12, 5, RGB(90, 94, 104));
        for (int k = 0; k < 4; k++) rect((int)tx - 5 + k * 3, (int)ty - 3, 2, 3, RGB(255, 250, 220));
        disc_blend((int)tx, (int)ty - 2, 9, RGB(255, 250, 210));
    }
    g_scr = save;
    cam_s = keep_s;
    bg_pitch = m_pitch;
    bg_ground = m_ground;
}

/* the broadcast picture, magnified by the camera zoom about the batsman's crease */
static void blit_zoom(const uint16_t *src)
{
    if (cam_s < 1.002f) { blit(src); return; }
    static int16_t col[800];
    const int W = g_gw, H = g_gh, S = g_gs;
    float cx = 200.0f * S, cy = BAT_SY * S, inv = 1.0f / cam_s;
    for (int x = 0; x < W && x < 800; x++) {
        int sx = (int)(cx + (x + 0.5f - cx) * inv);
        col[x] = (int16_t)(sx < 0 ? 0 : sx >= W ? W - 1 : sx);
    }
    for (int y = 0; y < H; y++) {
        int sy = (int)(cy + (y + 0.5f - cy) * inv);
        if (sy < 0) sy = 0;
        if (sy >= H) sy = H - 1;
        const uint16_t *row = src + sy * W;
        uint16_t *dst = g_scr + y * W;
        for (int x = 0; x < W; x++) dst[x] = row[col[x]];
    }
}

/* field editor: a true top-down chart of the ground at its real size */
#define ED_K  1.72f
#define ED_CX 134.0f
#define ED_CY 121.0f
static void ed_xy(float x, float y, float *sx, float *sy) { *sx = ED_CX + x * ED_K; *sy = ED_CY + (y - GROUND_CY) * ED_K; }
static uint16_t *bg_ed;
static int bg_ed_key = -1;
static void build_editor_bg(void)
{
    int key = m_ground * 8 + m_pitch;
    if (bg_ed && bg_ed_key == key) return;
    if (!bg_ed) bg_ed = malloc((size_t)g_gw * g_gh * 2);
    if (!bg_ed) return;
    const int S = g_gs;
    const float inv = 1.0f / S;
    for (int ny = 0; ny < g_gh; ny++) {
        for (int nx = 0; nx < g_gw; nx++) {
            float lx = (nx + 0.5f) * inv, ly = (ny + 0.5f) * inv;
            uint16_t c;
            if (lx >= 268) c = (ny / S) & 1 ? RGB(16, 20, 30) : RGB(18, 22, 33);
            else c = ground_px((lx - ED_CX) / ED_K, GROUND_CY + (ly - ED_CY) / ED_K, hsh(nx, ny), hsh(nx / (2 * S), ny / (2 * S)), 0.5f, 36);
            bg_ed[ny * g_gw + nx] = c;
        }
    }
    uint16_t *save = g_scr;
    g_scr = bg_ed;
    float ax, ay, bx, by;
    for (int e = 0; e < 2; e++) {                    /* creases and stumps */
        float y0 = e ? PITCH_L : 0, s = e ? -1.0f : 1.0f;
        ed_xy(-1.83f, y0 + s * CREASE, &ax, &ay); ed_xy(1.83f, y0 + s * CREASE, &bx, &by);
        thick_line(ax, ay, bx, by, 0.5f, WHITE);
        ed_xy(0, y0, &ax, &ay);
        disc_f(ax, ay, 0.9f, RGB(250, 235, 190));
    }
    rect(268, 0, 1, SCR_H, RGB(60, 70, 90));
    g_scr = save;
    bg_ed_key = key;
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
typedef struct { float x, y, hx, hy, tx, ty, anim, busy, spd, fx, fy, act_t; int st, act; bool tried; } fielder_t;
enum { F_IDLE, F_CHASE, F_BACKUP, F_CUTOFF, F_HOLD, F_HOME };
enum { A_NONE, A_DIVE, A_PICK, A_THROW, A_CATCH, A_CHEER };
static fielder_t fl[11];       /* 0 keeper, 1 bowler, 2..10 fielders */
static float fspeed;

enum { PH_AIM, PH_METER, PH_RUNUP, PH_FLIGHT, PH_FOLLOW, PH_FIELD, PH_DEAD };
#define ACT_T 0.45f              /* bound -> release */
static float runup_T(void)              /* pace: long run; finger spin: a few steps; wrist spin: fewest */
{
    int b = bowler_pl()->bowl;
    return b == BW_LEG || b == BW_LWRIST ? 0.62f : b == BW_OFF || b == BW_SLA ? 0.8f : b == BW_NONE ? 0.95f : 1.3f;
}
static float shot_clock;         /* seconds since the swing started */
static float bat_dx;             /* the batsman's shuffle across the crease (screen x, metres) */
/* footwork: the batsman reads the length and commits forward or back; he can also come down the
 * pitch. bat_fy is how far he is towards the bowler (metres), which moves where bat meets ball. */
enum { FT_NONE, FT_FRONT, FT_BACK, FT_CHARGE };
static int foot;
static const char *foot_txt;
static float bat_fy, foot_tgt;
static int shot_kind;            /* SH_* chosen for the animation */
static int card_kind, card_slot; /* new batsman / new bowler card */
static float card_t;
static bool new_over_card;
static int ph;
static float ph_t;               /* time in phase */
static float rel_t;              /* time since release */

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

/* dust kicked up where the ball pitches */
#define DUST_N 24
typedef struct { float x, y, z, vx, vy, vz, t, life; } dust_t;
static dust_t dust[DUST_N];
static void dust_puff(float x, float y, float amount)
{
    int n = (int)(DUST_N * amount);
    for (int i = 0; i < DUST_N && n > 0; i++) {
        if (dust[i].t < dust[i].life) continue;
        dust_t *d = &dust[i];
        d->x = x + frs() * 0.08f; d->y = y + frs() * 0.08f; d->z = 0.03f;
        d->vx = frs() * 0.7f; d->vy = -0.4f - frand() * 1.2f; d->vz = 0.4f + frand() * 1.1f;
        d->t = 0; d->life = 0.5f + frand() * 0.6f;
        n--;
    }
}
static void dust_update(float dt)
{
    for (int i = 0; i < DUST_N; i++) {
        dust_t *d = &dust[i];
        if (d->t >= d->life) continue;
        d->t += dt;
        d->x += d->vx * dt; d->y += d->vy * dt; d->z += d->vz * dt;
        d->vz -= 1.2f * dt; d->vx *= 1 - 2 * dt; d->vy *= 1 - 2 * dt; d->vz *= 1 - 1.5f * dt;
        if (d->z < 0) d->z = 0;
    }
}
/* the delivery as it actually went, for the ball-tracking replay */
#define TRK_N 200
static float trk[TRK_N][3];
static int trk_n;
static float trk_proj[64][3];
static int trk_pn;
static bool trk_ready;           /* an LBW appeal or close call to replay */
static int trk_pitch, trk_impact, trk_wkts;   /* 0 in line / 1 outside off / 2 outside leg; 0 in line / 1 outside; 0 hitting / 1 umpire's call / 2 missing */
static bool trk_out;
static void trk_push(void)
{
    if (trk_n < TRK_N) { trk[trk_n][0] = ball.x; trk[trk_n][1] = ball.y; trk[trk_n][2] = ball.z; trk_n++; }
}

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
static float ball_r(const ball_t *b) { return req(b->x, b->y); }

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
    bool spin = is_spinner(bowler_pl()->bowl);
    field_legalize(field_limit());
    fl[0].hx = offsign * -0.3f; fl[0].hy = spin ? -1.2f : -12.0f;           /* keeper */
    fl[1].hx = bowler_body_x(); fl[1].hy = 17.5f;                           /* bowler after delivery */
    for (int i = 0; i < 9; i++) {
        float x, y;
        field_to_world(field[i][0] * offsign, field[i][1], &x, &y);
        float r = req(x, y), lim = BOUNDARY * 0.93f;
        if (r > lim) { x *= lim / r; y = GROUND_CY + (y - GROUND_CY) * lim / r; }
        fl[2 + i].hx = x; fl[2 + i].hy = y;
    }
    for (int i = 0; i < 11; i++) {
        fl[i].x = fl[i].tx = fl[i].hx; fl[i].y = fl[i].ty = fl[i].hy;
        fl[i].st = F_IDLE; fl[i].busy = 0; fl[i].anim = frand() * 6; fl[i].spd = 0;
        fl[i].act = A_NONE; fl[i].act_t = 0; fl[i].tried = false;
        fl[i].fx = -fl[i].x; fl[i].fy = 1.0f - fl[i].y;
    }
}

/* AI captain (when the user bats): a bowling plan per over with a field to match, chosen to avoid
 * repeating itself and to favour plans that have cost few runs; it also learns the batsman's
 * scoring areas and moves a fielder there, and reacts at once to a boundary. */
enum { PL_OFF, PL_STUMPS, PL_SHORT, PL_WIDEYORK, PL_SPIN_ATT, PL_SPIN_DEF, PL_N };
static const char *PL_NAME[PL_N] = { "OUTSIDE OFF", "ATTACK THE STUMPS", "SHORT BALL", "WIDE YORKERS", "FLIGHT AND TURN", "TIE HIM DOWN" };
static const uint8_t PL_FIELD[PL_N][9] = {
    { FP_SLIP1, FP_GULLY, FP_POINT, FP_COVER, FP_DEEPCOVER, FP_MIDOFF, FP_MIDON, FP_FINELEG, FP_THIRDMAN },
    { FP_SLIP1, FP_POINT, FP_COVER, FP_MIDOFF, FP_MIDON, FP_MIDWKT, FP_SQLEG, FP_FINELEG, FP_LONGON },
    { FP_SLIP1, FP_POINT, FP_COVER, FP_MIDOFF, FP_MIDWKT, FP_SQLEG, FP_DEEPSQ, FP_FINELEG, FP_THIRDMAN },
    { FP_POINT, FP_DEEPPOINT, FP_DEEPCOVER, FP_THIRDMAN, FP_LONGOFF, FP_COVER, FP_MIDON, FP_DEEPMID, FP_FINELEG },
    { FP_SLIP1, FP_SHORTLEG, FP_SILLYPT, FP_POINT, FP_COVER, FP_MIDOFF, FP_MIDON, FP_MIDWKT, FP_LONGON },
    { FP_POINT, FP_COVER, FP_MIDOFF, FP_MIDON, FP_MIDWKT, FP_SQLEG, FP_LONGON, FP_DEEPMID, FP_LONGOFF },
};
static int cap_plan = -1, cap_over = -1;
static bool cap_refield;
static float plan_runs[PL_N], plan_balls[PL_N];
static float zone_runs[8];            /* the batsman's runs by direction (off-relative, 8 sectors) */
static float hit_ang;                 /* direction of this ball's shot */
static uint32_t cap_show_ms;
static int zone_of(float a) { return ((int)floorf((a + PI) / (2 * PI) * 8)) & 7; }
static void cap_reset(void)
{
    cap_plan = cap_over = -1; cap_refield = false;
    memset(plan_runs, 0, sizeof plan_runs); memset(plan_balls, 0, sizeof plan_balls); memset(zone_runs, 0, sizeof zone_runs);
}
static void ai_field(void)
{
    innings_t *I = &inn[ci];
    const cr_player_t *bp = bowl_pl(I->bowler);
    bool spin = is_spinner(bp->bowl);
    int over = I->balls / 6, left = m_overs * 6 - I->balls;
    bool newover = over != cap_over;
    if (!newover && !cap_refield) return;                    /* keep the field for the over */
    cap_over = over;
    cap_refield = false;
    if (newover || cap_plan < 0 || is_spinner(bp->bowl) != (cap_plan >= PL_SPIN_ATT)) {
        for (int k = 0; k < 8; k++) zone_runs[k] *= 0.75f;
        float w[PL_N] = { 0 };
        bool death = left <= 18 || left <= m_overs * 6 / 5, fresh = I->bb[I->striker] < 8;
        for (int p = 0; p < PL_N; p++) {
            bool sp = p >= PL_SPIN_ATT;
            if (sp != spin && !(spin && p == PL_OFF)) continue;
            float rpb = plan_runs[p] / fmaxf(plan_balls[p], 3);
            w[p] = 1.0f / (0.5f + fmaxf(rpb, 0));
        }
        if (!spin) {
            if (powerplay()) { w[PL_OFF] += 0.6f; w[PL_STUMPS] += 0.3f; }
            if (death) { w[PL_WIDEYORK] += 1.0f; w[PL_STUMPS] += 0.6f; w[PL_OFF] *= 0.6f; }
            else w[PL_WIDEYORK] *= 0.25f;
            if (fresh) { w[PL_OFF] += 0.4f; w[PL_SHORT] += 0.4f; }
        } else {
            if (fresh) w[PL_SPIN_ATT] += 0.6f;
            if (death) w[PL_SPIN_DEF] += 0.6f;
        }
        if (cap_plan >= 0) w[cap_plan] *= 0.45f;           /* try something different */
        float tot = 0;
        for (int p = 0; p < PL_N; p++) tot += w[p];
        float r = frand() * tot;
        int pick = spin ? PL_SPIN_ATT : PL_OFF;
        for (int p = 0; p < PL_N; p++) { if (w[p] > 0 && r < w[p]) { pick = p; break; } r -= w[p]; }
        cap_plan = pick;
        cap_show_ms = plat_ms();
    }
    for (int i = 0; i < 9; i++) {                            /* the plan's field, never placed exactly the same */
        const fieldpos_t *f = &FPOS[PL_FIELD[cap_plan][i]];
        float j = i == 0 ? 0.6f : 2.5f;
        field[i][0] = f->xo + frs() * j; field[i][1] = f->y + frs() * j;
    }
    /* plug the batsman's favourite area with the fielder from his least-used one (slips stay) */
    int hot = 0;
    for (int k = 1; k < 8; k++) if (zone_runs[k] > zone_runs[hot]) hot = k;
    if (zone_runs[hot] >= 5) {
        int worst = -1;
        float wv = 1e9;
        for (int i = 1; i < 9; i++) {
            float a = atan2f(field[i][1], field[i][0]);
            float v = zone_runs[zone_of(a)];
            if (v < wv) { wv = v; worst = i; }
        }
        if (worst > 0) {
            float a = (hot + 0.5f) * (2 * PI / 8) - PI + frs() * 0.15f;
            float rr = zone_runs[hot] >= 10 ? 52.0f : 24.0f;    /* boundaries there: on the rope */
            field[worst][0] = cosf(a) * rr; field[worst][1] = BAT_Y + sinf(a) * rr;
        }
    }
}

static void sfx_bat(float q) { snd_play(900 + q * 500, 500, 70, 0.5f, 0.8f); snd_play(2200, 1500, 30, 0.2f, 0.4f * q); }
static void sfx_crowd(float k) { snd_play(700, 500, (int)(600 * k + 200), 1.0f, 0.35f * k + 0.15f); snd_play(500, 900, (int)(400 * k + 200), 0.8f, 0.25f * k); }
static void sfx_wicket(void) { snd_play(1500, 300, 120, 0.9f, 0.8f); sfx_crowd(1.0f); }

static void set_banner(const char *s, uint16_t c)
{
    int n = 0;                                  /* broadcast captions: no exclamation marks */
    for (; *s && n < (int)sizeof banner - 1; s++) if (*s != '!') banner[n++] = *s;
    while (n > 0 && banner[n - 1] == ' ') n--;
    banner[n] = 0;
    banner_col = c; banner_t = 0;
}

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
    card_kind = 1; card_slot = nb; card_t = 0;
}

/* -------- start of a ball -------- */
static void start_ball(void)
{
    ph = PH_AIM; ph_t = 0; rel_t = 0;
    shot_on = contacted = missed = false;
    shot_clock = 0; shot_kind = SH_DEF_F;
    bat_dx = 0; bat_fy = foot_tgt = 0; foot = FT_NONE; foot_txt = NULL;
    timing_txt = NULL; timing_show = 0;
    ball_runs = 0; ball_wide = ball_noball = ball_out = ball_four = ball_six = false; ball_legal = true;
    banner[0] = 0;
    stumps_t = -1; out_end = -1;
    run_on = false; run_p = 0; run_dir = 1; runs_done = 0; ball_dead_pending = false;
    thrown = false; holder = chaser = backup = -1; caught_try = false; catch_drop_t = 0;
    offsign = lefty(striker_pl()) ? 1.0f : -1.0f;
    const cr_player_t *bp = bowler_pl();
    if (!user_batting()) {
        if (dv.ty < 0.3f) { dv.tx = offsign * 0.15f; dv.ty = 6.0f; }
        int menu[6];
        int n = deliv_menu(bp->bowl, menu);
        bool ok = false;
        for (int i = 0; i < n; i++) if (menu[i] == dv.type) ok = true;
        if (!ok) dv.type = menu[0];
        if (is_spinner(bp->bowl) && dv.ty > 8) dv.ty = 4.5f;
    } else {
        ai_field();
    }
    if (inn[ci].balls % 6 == 0 && new_over_card) { card_kind = 2; card_slot = inn[ci].bowler; card_t = 0; new_over_card = false; }
    field_place();
    memset(&ball, 0, sizeof ball);
    ball.y = 99;
}

/* AI bowler: choose a delivery */
static void ai_choose_delivery(void)
{
    const cr_player_t *bp = bowler_pl();
    int menu[6];
    int n = deliv_menu(bp->bowl, menu);
    dv.type = menu[(int)(frand() * n) % n];
    if (frand() < 0.45f) dv.type = menu[0];
    float r = frand();
    float line = 0.12f + frs() * 0.14f;                    /* where it should arrive: off stump, off the batsman's view */
    if (is_spinner(bp->bowl)) {
        if (r < 0.12f) dv.ty = 2.4f + frand() * 0.6f;       /* tossed up */
        else if (r < 0.2f) dv.ty = 6.2f + frand() * 0.8f;   /* quicker, back of a length */
        else dv.ty = 3.6f + frand() * 2.0f;
    } else {
        if (r < 0.1f) { dv.ty = 1.0f; line = frs() * 0.08f; }     /* yorker at the stumps */
        else if (r < 0.22f && over_bouncers < bouncer_limit()) { dv.ty = 10.5f; line = -0.1f; }   /* bouncer at the body */
        else if (r < 0.22f) dv.ty = 7.0f;                         /* used his bouncers: back of a length */
        else if (r < 0.42f) dv.ty = 3.6f + frand() * 1.6f;        /* full, inviting the drive */
        else dv.ty = 5.4f + frand() * 2.4f;                       /* good length */
        if (r > 0.9f) line = 0.45f + frand() * 0.25f;             /* wide, outside off */
    }
    /* bowl to the captain's plan most of the time (the rest keeps the batsman guessing) */
    if (user_batting() && cap_plan >= 0 && frand() < (m_diff == DIFF_EASY ? 0.5f : m_diff == DIFF_MED ? 0.7f : 0.82f)) {
        float q = frand();
        switch (cap_plan) {
        case PL_OFF: line = 0.25f + frand() * 0.22f; dv.ty = is_spinner(bp->bowl) ? 3.8f + q * 1.8f : 5.0f + q * 2.6f; break;
        case PL_STUMPS: line = -0.04f + frand() * 0.14f; dv.ty = q < 0.3f ? 1.0f : 3.4f + q * 2.6f; break;
        case PL_SHORT:
            if (q < 0.45f && over_bouncers < bouncer_limit()) { dv.ty = 10.5f; line = -0.12f; }
            else { dv.ty = 7.4f + frand() * 1.4f; line = -0.05f + frand() * 0.25f; }
            break;
        case PL_WIDEYORK: line = 0.6f + frand() * 0.25f; dv.ty = 1.0f + q * 0.6f; break;
        case PL_SPIN_ATT: line = frand() * 0.22f; dv.ty = 2.6f + q * 1.6f; break;
        case PL_SPIN_DEF: line = -0.05f + frand() * 0.15f; dv.ty = 4.8f + q * 1.4f; break;
        }
    }
    float qm = m_diff == DIFF_EASY ? 0.55f : m_diff == DIFF_MED ? 0.7f : 0.8f;
    dv.pace = clampf(qm + frs() * 0.12f, 0.3f, 0.93f);
    dv.noball = frand() < 0.015f;
    dv.around = is_spinner(bp->bowl) ? (lefty(striker_pl()) != leftarm(bp)) && frand() < 0.6f : frand() < 0.15f;
    /* aim for the line at the bat, allowing for this bowler's arm, angle and movement (both hands) */
    float want = offsign * line;
    ball_t sb = ball;
    dv.tx = want;
    for (int it = 0; it < 2; it++) {
        preview_mode = true;
        launch_delivery();
        preview_mode = false;
        dv.tx = clampf(dv.tx + (want - arr_x) * 0.9f, -1.6f, 1.6f);
    }
    ball = sb;
}

/* the batsman reads the length off the bowler's hand and commits: forward to the full ones, back and
 * across to the short ones. A weaker batsman misreads more, and flight, dip and changes of pace fool
 * him; a misread leaves him on the wrong foot. */
static void commit_foot(void)
{
    if (foot != FT_NONE) return;
    float ab = striker_pl()->bat_ab / 100.0f;
    bool spin = is_spinner(bowler_pl()->bowl);
    float mis = (1.15f - ab) * (spin ? 1.3f : 0.8f);
    if (dv.type == DT_TOPSPIN || dv.type == DT_FLIPPER || dv.type == DT_SLOWER || dv.type == DT_ARMBALL) mis += 0.7f;
    float seen = ball_len() + gauss() * mis;
    if (seen < 6.0f) { foot = FT_FRONT; foot_tgt = seen < 3.5f ? 0.55f : 0.4f; }
    else { foot = FT_BACK; foot_tgt = -0.28f; }
}
static void charge_out(void) { if (foot == FT_NONE || foot == FT_FRONT) { foot = FT_CHARGE; foot_tgt = 1.6f; } }
/* where it pitched, measured from where the batsman's feet now are */
static float eff_len(void) { return ball_len() - bat_fy; }

/* AI batsman: read the delivery and plan a shot */static void ai_plan_shot(void)
{
    const cr_player_t *p = striker_pl();
    innings_t *I = &inn[ci];
    float ab = p->bat_ab / 100.0f;
    int balls_left = m_overs * 6 - I->balls;
    float need_rr = ci == 1 ? (m_target - I->runs) * 6.0f / fmaxf(balls_left, 1) : 7.0f + (balls_left < 18 ? 4 : 0);
    float aggr = clampf((need_rr - 5) / 7.0f, 0, 1) * (I->wkts < 8 ? 1 : 0.5f) + (p->bat == BT_POWER ? 0.2f : 0);
    if (m_free_hit) aggr = 1;
    float bx = arr_x + gauss() * (1.1f - ab) * 0.3f;
    float len = ball_len() + gauss() * (1.1f - ab) * 0.8f;
    float off = bx * offsign;
    ai_shot_type = 1;
    bool spin0 = is_spinner(bowler_pl()->bowl);
    if (spin0 && aggr > 0.45f && len > 3 && len < 7.5f && frand() < 0.18f + aggr * 0.15f) charge_out();   /* down the pitch to the spinner */
    else commit_foot();
    len -= foot_tgt;
    float ang;                                             /* degrees, in "right-hander" terms; 90 = straight */
    bool spin = is_spinner(bowler_pl()->bowl);
    if (len > 10.0f) ang = off > 0.3f ? 185 : -15;         /* bouncer: upper cut or hook */
    else if (len > 7.5f) ang = off > 0.25f ? 175 : 5;      /* short: cut or pull */
    else if (len < 1.6f) { ai_shot_type = 0; ang = 90; }   /* yorker: dig it out */
    else if (off > 0.35f) ang = 140;                       /* outside off: cover drive */
    else if (off < -0.15f) ang = 30;                       /* on the pads: flick */
    else ang = 90 + frs() * 25;
    if (spin && len > 2 && len < 7 && aggr > 0.4f && frand() < 0.25f) ang = 10;    /* sweep */
    if (offsign > 0) ang = 180 - ang;
    float best = ang, bestv = -1;                          /* look for a gap near that angle */
    for (int k = -3; k <= 3; k++) {
        float a = (ang + k * 12) * PI / 180;
        float dx = cosf(a), dy = sinf(a), mind = 99;
        for (int i = 2; i < 11; i++) {
            float along = fl[i].hx * dx + fl[i].hy * dy;
            if (along < 0) continue;
            float sc = fabsf(fl[i].hx * dy - fl[i].hy * dx) / fmaxf(along, 8) * 30;
            if (sc < mind) mind = sc;
        }
        mind -= abs(k) * 1.5f;
        if (mind > bestv) { bestv = mind; best = ang + k * 12; }
    }
    ai_jx = cosf(best * PI / 180); ai_jy = sinf(best * PI / 180);
    if (ai_shot_type == 1 && aggr > 0.55f && frand() < aggr * 0.7f) ai_shot_type = 2;
    if (ai_shot_type == 2 && len > 10) ai_shot_type = 1;
    if (ai_shot_type == 1 && aggr < 0.25f && frand() < 0.4f) ai_shot_type = 0;
    if (off > 1.0f && frand() < 0.6f) { ai_shot_at = -99; return; }   /* leave it */
    float sigma = (m_diff == DIFF_EASY ? 0.13f : m_diff == DIFF_MED ? 0.095f : 0.07f) * (1.35f - ab);
    if (dv.type == DT_DOOSRA || dv.type == DT_GOOGLY) sigma *= 1.3f;
    /* change of pace: the batsman expects the stock ball unless he reads it */
    float t_exp = t_arr - foot_tgt / fmaxf(dv.kmh / 3.6f * 0.92f, 5);     /* he meets it where his feet will be */
    float read = clampf(ab * 0.8f + (m_diff == DIFF_EASY ? 0.2f : m_diff == DIFF_HARD ? -0.1f : 0), 0, 1);
    if (dv.stock > 1 && frand() > read) t_exp = t_arr * dv.kmh / dv.stock;
    ai_shot_at = t_exp - SWING_T + gauss() * sigma;
}

/* -------- shot selection: what a shot in this direction is, given the ball -------- */
static int classify_shot(float ang, int type)
{
    float offc = cosf(ang) * offsign, fwd = sinf(ang);
    float len = eff_len();
    bool shortb = len > 7.5f, spin = is_spinner(bowler_pl()->bowl);
    if (type == 0) return foot == FT_BACK || (foot == FT_NONE && len >= 6.0f) ? SH_DEF_B : SH_DEF_F;
    if (fwd > 0.75f) return SH_DRIVE;
    if (offc > 0) {
        if (fwd < -0.35f) return SH_LATECUT;
        if (fwd < 0.3f || shortb) return SH_CUT;
        return SH_COVER;
    }
    if (fwd < -0.35f) return SH_GLANCE;
    if (fwd > 0.4f) return SH_ON;
    if (spin && !shortb && type == 1 && fwd < 0.15f) return SH_SWEEP;
    return shortb ? SH_PULL : SH_FLICK;
}
/* how well a shot suits the delivery (1 = the textbook shot, 0 = impossible) */
static float suitability(int kind, int type, float len, float off, float zc)
{
    int L = len < 1.6f ? 0 : len < 4.5f ? 1 : len < 7.5f ? 2 : len < 10.0f ? 3 : 4;   /* yorker full good short bouncer */
    if (zc > 1.4f) L = 4;
    bool spin = is_spinner(bowler_pl()->bowl);
    static const float DRIVE[5] = { 0.45f, 1.0f, 0.75f, 0.35f, 0.08f };
    static const float PULL[5] = { 0.12f, 0.35f, 0.6f, 1.0f, 0.95f };
    static const float CUT[5] = { 0.12f, 0.45f, 0.8f, 1.0f, 0.7f };
    static const float FLICK[5] = { 0.5f, 1.0f, 0.9f, 0.6f, 0.35f };
    float s = 1;
    switch (kind) {
    case SH_DRIVE: s = DRIVE[L]; break;
    case SH_COVER: s = DRIVE[L] * (off > -0.1f ? 1.0f : 0.55f); break;
    case SH_ON: s = DRIVE[L] * (off < 0.35f ? 1.0f : 0.55f); break;
    case SH_PULL: s = PULL[L] * (spin && L == 2 ? 1.3f : 1.0f); break;
    case SH_CUT: case SH_LATECUT: s = CUT[L] * clampf((off + 0.15f) / 0.5f, 0.2f, 1.0f); break;
    case SH_FLICK: case SH_GLANCE: s = FLICK[L] * (off < 0.3f ? 1.0f : 0.45f); break;
    case SH_SWEEP: s = spin ? (L <= 2 ? 0.95f : 0.4f) : 0.3f; break;
    default: s = L == 4 ? 0.75f : 1.0f; break;
    }
    if (type == 2) {
        if (L == 0) s *= 0.5f;                                   /* can't get under a yorker */
        if (L == 4 && (kind == SH_DRIVE || kind == SH_COVER || kind == SH_ON)) s = 0.05f;   /* no lofting a bouncer back over the bowler */
    }
    return clampf(s, 0, 1);
}

/* -------- contact -------- */
static void resolve_contact(float jx, float jy, int type)
{
    const cr_player_t *p = striker_pl();
    float ab = p->bat_ab / 100.0f;
    float diff = shot_clock - SWING_T;                     /* >0: swung too soon (early), <0: late */
    diff = -diff;
    float perfect = 0.030f + ab * 0.030f + (m_diff == DIFF_EASY ? 0.025f : m_diff == DIFF_HARD ? -0.008f : 0);
    if (!user_batting()) perfect = 0.03f + ab * 0.03f;
    float good = perfect * 2.3f, reach = 0.17f;
    float ad = fabsf(diff);
    bool reachable = fabsf(ball.x - bat_dx) < 1.35f && ball.z < 1.95f;
    if (!reachable || ad > reach) { missed = true; timing_txt = ad > reach ? (diff < 0 ? "TOO EARLY" : "TOO LATE") : "MISSED"; timing_show = 1.2f; return; }
    float power, rot;
    if (ad <= perfect) { power = 1.0f; rot = 0; timing_txt = "PERFECT"; }
    else if (ad <= good) { power = 0.8f; rot = 13; timing_txt = diff < 0 ? "EARLY" : "LATE"; }
    else { power = 0.52f; rot = 30; timing_txt = diff < 0 ? "TOO EARLY" : "TOO LATE"; }
    timing_show = 1.4f;
    float ang;
    if (jx * jx + jy * jy < 0.09f) ang = PI / 2 + frs() * 0.15f;     /* nothing held: back past the bowler */
    else ang = atan2f(jy, jx);
    shot_kind = classify_shot(ang, type);
    /* early -> round towards the leg side, late -> towards the off side */
    float legdir = -offsign, sgn = diff < 0 ? 1 : -1, rotr = rot * PI / 180 * sgn;
    ang += legdir > 0 ? -rotr : rotr;
    float off = (ball.x - bat_dx) * offsign;
    float suit = suitability(shot_kind, type, eff_len(), off, ball.z);
    /* caught on the wrong foot: cramped by a short one when forward, late on a full one when back */
    float el = eff_len();
    bool wrongfoot = (foot == FT_FRONT && el > 7.8f) || (foot == FT_BACK && el < 4.2f);
    if (wrongfoot) { suit *= 0.6f; }
    foot_txt = wrongfoot ? "WRONG FOOT" : foot == FT_CHARGE ? "DOWN THE PITCH" : foot == FT_BACK ? "BACK FOOT" : "FRONT FOOT";
    if (foot == FT_CHARGE && el < 0.6f) suit *= 0.7f;              /* reached it on the full: fine, but no time to adjust */
    power *= 0.5f + 0.5f * suit;
    float edge_p = power < 0.45f ? 0.3f : power < 0.75f ? 0.1f : 0.02f;
    edge_p += (1 - suit) * 0.3f;
    if (dv.type == DT_DOOSRA || dv.type == DT_GOOGLY) edge_p += 0.05f;
    if (type == 0) edge_p *= 0.35f;
    edge_p *= 1.25f - ab * 0.5f;
    bool top_edge = type == 2 && suit < 0.2f && frand() < 0.7f;
    bool edge = !top_edge && frand() < edge_p;
    float in_v = sqrtf(ball.vx * ball.vx + ball.vy * ball.vy);
    float v, elev;
    if (top_edge) {
        timing_txt = "TOP EDGE!";
        ang = PI / 2 + frs() * 2.2f;
        if (frand() < 0.5f) ang = -PI / 2 + frs() * 0.9f;
        v = 14 + frand() * 8; elev = 1.0f + frand() * 0.3f;
    } else if (edge) {
        timing_txt = "EDGED!";
        ang = -PI / 2 + offsign * (0.15f + frand() * 0.45f);   /* behind, mostly to the off side */
        v = in_v * (0.45f + frand() * 0.3f);
        elev = 0.05f + frand() * 0.25f;
    } else {
        float hb = p->bat == BT_POWER ? 1.12f : p->bat == BT_RADICAL ? 1.06f : 1.0f;
        float base = type == 0 ? 7.0f : type == 1 ? 31.0f : 30.5f;
        v = base * power * (0.78f + ab * 0.28f) * (type == 0 ? 1 : hb) + in_v * 0.08f;
        if (sinf(ang) < -0.3f && type != 0)                 /* behind square: the pace comes from the bowler */
            v = in_v * (0.55f + 0.4f * power) * (type == 2 ? 1.05f : 0.9f);
        if (type == 0) elev = -0.12f;
        else if (type == 1) elev = ball.z > 1.2f ? 0.22f : 0.04f + frand() * 0.05f;
        else elev = power >= 0.95f ? 0.6f : power >= 0.75f ? 0.7f : 0.95f;
    }
    float h = v * cosf(elev);
    ball.vx = h * cosf(ang); ball.vy = h * sinf(ang); ball.vz = v * sinf(elev);
    ball.bounced = false; ball.nb = 0;
    contacted = true;
    caught_try = elev > 0.02f;
    sfx_bat(edge || top_edge ? 0.3f : power);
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

/* at most three fielders go for the ball: the chaser, a backup and a cut-off; the rest hold */
static void pick_chasers(void)
{
    predict_path();
    float tm[11];
    int kk[11];
    for (int i = 0; i < 11; i++) {
        tm[i] = 1e9f; kk[i] = path_len - 1;
        if (i == 0 && ball.vy > 0 && ball.y > 3) continue;             /* keeper stays home for shots in front */
        if (i == 1 && ball.vy < 0) continue;
        float sp = fspeed * (i == 0 ? 0.8f : 1);
        int k;
        for (k = 0; k < path_len; k++) {
            float t = k * PATH_DT;
            if (path_z[k] > 2.6f) continue;
            float d = hypotf(path_x[k] - fl[i].x, path_y[k] - fl[i].y);
            if (d <= sp * fmaxf(t - 0.25f, 0) + 1.3f) break;
        }
        tm[i] = k < path_len ? k * PATH_DT : 99 + hypotf(path_x[path_len - 1] - fl[i].x, path_y[path_len - 1] - fl[i].y);
        kk[i] = k < path_len ? k : path_len - 1;
    }
    int ord[11];
    for (int i = 0; i < 11; i++) ord[i] = i;
    for (int a = 1; a < 11; a++)
        for (int b = a; b > 0 && tm[ord[b]] < tm[ord[b - 1]]; b--) { int t = ord[b]; ord[b] = ord[b - 1]; ord[b - 1] = t; }
    chaser = ord[0]; backup = ord[1];
    fl[chaser].st = F_CHASE; fl[chaser].tx = path_x[kk[chaser]]; fl[chaser].ty = path_y[kk[chaser]];
    fl[backup].st = F_BACKUP; fl[backup].tx = path_x[kk[backup]]; fl[backup].ty = path_y[kk[backup]];
    /* cut-off: whoever is nearest to where the ball will finish, if it is going deep */
    float ex = path_x[path_len - 1], ey = path_y[path_len - 1];
    float er = hypotf(ex, ey - GROUND_CY);
    if (er > 30) {
        float k = (er - 5) / er;
        ex *= k; ey = GROUND_CY + (ey - GROUND_CY) * k;
        int best = -1;
        float bd = 1e9f;
        for (int i = 2; i < 11; i++) {
            if (i == chaser || i == backup) continue;
            float d = hypotf(fl[i].x - ex, fl[i].y - ey);
            if (d < bd) { bd = d; best = i; }
        }
        if (best >= 0 && bd < 40) { fl[best].st = F_CUTOFF; fl[best].tx = ex; fl[best].ty = ey; }
    }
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
    fl[from].act = A_THROW; fl[from].act_t = 0.4f; fl[from].busy = 0.25f;
    fl[from].fx = th_x1 - th_x0; fl[from].fy = th_y1 - th_y0;
    for (int i = 0; i < 11; i++) if (fl[i].st == F_CHASE || fl[i].st == F_BACKUP || fl[i].st == F_CUTOFF) fl[i].st = F_HOME;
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
        if (f->act_t > 0) { f->act_t -= dt; if (f->act_t <= 0 && f->act != A_CHEER) f->act = A_NONE; }
        if (f->busy > 0) { f->busy -= dt; f->spd = 0; continue; }
        float tx = f->tx, ty = f->ty, sp = fspeed;
        if (f->st == F_CHASE && holder < 0 && !thrown) {
            float bs = hypotf(ball.vx, ball.vy);
            if (bs < 6) { tx = ball.x + ball.vx * 0.3f; ty = ball.y + ball.vy * 0.3f; }
        } else if (f->st == F_BACKUP) sp *= 0.85f;
        else if (f->st == F_CUTOFF) sp *= 0.9f;
        else if (f->st == F_HOME || f->st == F_IDLE) {
            tx = f->hx; ty = f->hy; sp *= 0.45f;
            if (i == 0) { tx = 0.3f * -offsign; ty = -0.6f; sp = fspeed; }
            if (i == 1) { tx = 0.4f; ty = PITCH_L + 0.4f; sp = fspeed; }
            if (f->st == F_IDLE && i >= 2) { tx = f->x + (ball.x - f->x) * 0.015f; ty = f->y + (ball.y - f->y) * 0.015f; sp *= 0.5f; }
        }
        float dx = tx - f->x, dy = ty - f->y, d = hypotf(dx, dy);
        f->spd = 0;
        if (d > 0.05f) {
            float m = fminf(d, sp * dt);
            f->x += dx / d * m; f->y += dy / d * m;
            f->spd = m / fmaxf(dt, 1e-3f);
            f->anim += dt * (6 + f->spd * 1.3f);
            if (f->spd > 1.5f) { f->fx = dx; f->fy = dy; }
        }
        if (f->spd <= 1.5f) { f->fx = ball.x - f->x; f->fy = ball.y - f->y; }
        /* fielding the ball: anyone in reach can stop it, diving if they have to */
        if (holder < 0 && !thrown && f->act != A_CHEER) {
            float bd = hypotf(ball.x - f->x, ball.y - f->y);
            bool air = caught_try && !ball.bounced && ball.z > 0.12f;
            bool active = f->st == F_CHASE || f->st == F_BACKUP || f->st == F_CUTOFF || i <= 1;
            float reach = active ? 1.2f : 0.9f;
            bool got = false, dive = false;
            if (bd < reach && ball.z < 2.6f) got = true;
            else if (!f->tried && bd < 2.6f && ball.z < 2.1f && hypotf(ball.vx, ball.vy) > 2.5f) {
                f->tried = true;
                float p = air ? 0.55f : 0.65f;
                p *= user_batting() ? (m_diff == DIFF_EASY ? 0.7f : m_diff == DIFF_MED ? 0.85f : 1.0f)
                                    : (m_diff == DIFF_EASY ? 1.0f : m_diff == DIFF_MED ? 0.9f : 0.8f);
                if (frand() < p) { got = true; dive = true; }
                else { f->act = A_DIVE; f->act_t = 0.7f; f->busy = 0.7f; f->fx = ball.x - f->x; f->fy = ball.y - f->y; snd_play(200, 150, 80, 0.8f, 0.25f); continue; }
            }
            if (got) {
                f->fx = ball.x - f->x; f->fy = ball.y - f->y;
                if (air) {
                    float drop = m_diff == DIFF_EASY ? 0.08f : m_diff == DIFF_MED ? 0.12f : 0.18f;
                    if (!user_batting()) drop = m_diff == DIFF_EASY ? 0.25f : m_diff == DIFF_MED ? 0.14f : 0.07f;
                    float sp3 = sqrtf(ball.vx * ball.vx + ball.vy * ball.vy + ball.vz * ball.vz);
                    if (sp3 > 24) drop += 0.15f;
                    if (dive) drop += 0.15f;
                    if (frand() >= drop && !no_dismiss()) {
                        innings_t *I = &inn[ci];
                        int slot = I->striker;
                        dismiss(slot, i == 0 ? "CT KEEPER" : "CAUGHT", true);
                        set_banner(i == 0 ? "CAUGHT BEHIND!" : "CAUGHT!", RGB(255, 80, 60));
                        holder = i;
                        f->act = dive ? A_DIVE : A_CATCH; f->act_t = 1.0f; f->busy = 0.9f;
                        for (int j = 0; j < 11; j++) if (j != i) { fl[j].act = A_CHEER; fl[j].act_t = 3; }
                        run_on = false;
                        if (runs_done & 1) { int t = I->striker; I->striker = I->nonstriker; I->nonstriker = t; }
                        runs_done = 0;
                        next_batsman(slot);
                        finish_ball();
                        return;
                    }
                    set_banner("DROPPED!", RGB(255, 200, 80));
                    ball.vx *= -0.15f; ball.vy *= -0.15f; ball.vz = 1.5f;
                    caught_try = false;
                    f->busy = 0.6f; f->act = dive ? A_DIVE : A_PICK; f->act_t = 0.6f;
                    snd_play(300, 200, 120, 0.5f, 0.4f);
                    continue;
                }
                holder = i;
                f->st = F_HOLD;
                f->act = dive ? A_DIVE : A_PICK;
                f->busy = (dive ? 0.75f : 0.3f) + hypotf(ball.vx, ball.vy) * 0.01f;
                f->act_t = f->busy;
                if (dive) set_banner("GREAT STOP!", RGB(140, 220, 255));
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
    return dv.px * -offsign < 0.2f;        /* not out if it pitched outside leg stump */
}

static void flight_update(float dt)
{
    rel_t += dt;
    float cy = CONTACT_Y + bat_fy;
    bool prev_contact_side = ball.y > cy, was_bounced = ball.bounced;
    for (int i = 0; i < 4; i++) {
        if (contacted) hit_step(&ball, dt / 4, NULL);
        else deliv_step(&ball, dt / 4);
    }
    if (!contacted) {
        trk_push();
        if (!was_bounced && ball.bounced)
            dust_puff(ball.x, ball.y, m_pitch == PITCH_DRY ? (is_spinner(bowler_pl()->bowl) ? 1.0f : 0.6f) : m_pitch == PITCH_FLAT ? 0.25f : 0.12f);
    }
    /* the CPU batsman swings */
    if (!user_batting() && !shot_on && ai_shot_at > -50 && rel_t >= ai_shot_at) {
        shot_on = true; shot_t = rel_t; shot_type = ai_shot_type; shot_jx = ai_jx; shot_jy = ai_jy;
    }
    if (!contacted && !missed && prev_contact_side && ball.y <= cy) {
        if (shot_on) resolve_contact(shot_jx, shot_jy, shot_type);
        else missed = true;
        if (contacted) { hit_ang = atan2f(ball.vy, ball.vx * offsign); ph = PH_FOLLOW; ph_t = 0; return; }
    }
    if (!contacted) {
        innings_t *I = &inn[ci];
        /* pads */
        if (bat_fy < 0.6f && ball.y < 0.35f && ball.y > 0.1f && fabsf(ball.x - bat_dx) < 0.28f && ball.z < 0.85f && stumps_t < 0 && !ball_out && ball.vy < 0) {
            /* would it have hit the stumps? */
            ball_t b = ball;
            trk_pn = 0;
            for (int k = 0; b.y > 0 && k < 2000; k++) {
                deliv_step(&b, 1.0f / 240);
                if ((k & 3) == 0 && trk_pn < 64) { trk_proj[trk_pn][0] = b.x; trk_proj[trk_pn][1] = b.y; trk_proj[trk_pn][2] = b.z; trk_pn++; }
            }
            if (trk_pn < 64) { trk_proj[trk_pn][0] = b.x; trk_proj[trk_pn][1] = b.y; trk_proj[trk_pn][2] = b.z; trk_pn++; }
            /* the three ball-tracking questions */
            float hx = fabsf(b.x);
            bool hitting = hx < 0.15f && b.z < 0.76f;
            bool clipping = hitting && (hx > 0.085f || b.z > 0.70f);
            trk_pitch = fabsf(dv.px) < 0.15f ? 0 : dv.px * offsign > 0 ? 1 : 2;
            bool impact_in = fabsf(ball.x) < 0.15f || (ball.x * offsign > 0 && !shot_on);
            trk_impact = impact_in ? 0 : 1;
            trk_wkts = !hitting ? 2 : clipping ? 1 : 0;
            trk_ready = hx < 0.4f && !no_dismiss();
            bool pitched_ok = lbw_pitched_ok();
            hitting = hitting && impact_in && (!clipping || frand() < 0.5f);   /* umpire's call */
            trk_out = hitting && pitched_ok && !no_dismiss();
            ball.vy *= -0.15f; ball.vx *= 0.3f; ball.vz = 1.0f;
            snd_play(300, 250, 60, 0.6f, 0.5f);
            if (trk_out) {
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
        /* came down the pitch and missed: the keeper whips the bails off */
        if (ball.y < -0.6f && foot == FT_CHARGE && stumps_t < 0 && !no_dismiss()) {
            bool up = is_spinner(bowler_pl()->bowl);
            if (frand() < (up ? 0.85f : 0.35f)) {
                I->bb[I->striker]++;
                stumps_t = 0;
                dismiss(I->striker, "STUMPED", true);
                set_banner("STUMPED", RGB(255, 80, 60));
                next_batsman(I->striker);
                finish_ball();
                return;
            }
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
    if (user_batting() && cap_plan >= 0) {                 /* the CPU captain keeps notes */
        if (contacted && !missed && r > 0) zone_runs[zone_of(hit_ang)] += r + (ball_four || ball_six ? 2 : 0);
        plan_runs[cap_plan] += r - (ball_out ? 4 : 0);
        if (ball_legal) plan_balls[cap_plan] += 1;
        if (ball_four || ball_six) cap_refield = true;
    }
    if (ball_legal) { I->balls++; I->wb[I->bowler]++; if (I->balls % 6 == 0) over_bouncers = 0; }
    bool was_free = m_free_hit;
    m_free_hit = ball_noball;
    (void)was_free;
    if ((r & 1) && !ball_four && !ball_six) { int t = I->striker; I->striker = I->nonstriker; I->nonstriker = t; }
    if (ball_legal && I->balls % 6 == 0 && I->balls > 0 && !innings_over()) {
        int t = I->striker; I->striker = I->nonstriker; I->nonstriker = t;
        I->last_bowler = I->bowler;
        if (user_batting()) ai_pick_bowler();
        else need_bowler = true;
        new_over_card = true;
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

/* ---- animation state for the players ---- */
static float bowl_tau(void)      /* seconds since the bowler started his run-up, -1 before */
{
    if (ph == PH_AIM || ph == PH_METER) return -1;
    if (ph == PH_RUNUP) return ph_t;
    return runup_T() + ACT_T + rel_t;
}
static void pose_shift(pose_t *p, float db, float dc)
{
    L3 *v[5] = { &p->pel, &p->lf, &p->rf, &p->lh, &p->rh };
    for (int i = 0; i < 5; i++) { v[i]->b += db; v[i]->c += dc; }
    p->lf.c = fmaxf(p->lf.c, 0); p->rf.c = fmaxf(p->rf.c, 0);
}
/* bowling actions, by style (all written for a right-arm bowler; left-armers are mirrored):
 *  PACE    long accelerating run, high leap, side-on coil, high windmill arm, runs on and veers off the pitch
 *  SLING   as pace but chest-on with a low round arm
 *  MEDIUM  part-timer: shorter, flatter run, small leap
 *  FINGER  off-spin / left-arm orthodox: a few angled walking-jog steps, small hop, very side-on, tall
 *          high arm, pivots over the front leg and stops after a couple of steps
 *  WRIST   leg-spin / left-arm wrist: short bouncy approach, chest open (front-on), arm a little round,
 *          a big wrist flick that drags the arm hard across the body, falls away and spins round */
enum { AC_PACE, AC_SLING, AC_MEDIUM, AC_FINGER, AC_WRIST };
static int action_style(const cr_player_t *p)
{
    if (p->bowl == BW_OFF || p->bowl == BW_SLA) return AC_FINGER;
    if (p->bowl == BW_LEG || p->bowl == BW_LWRIST) return AC_WRIST;
    if (p->bowl == BW_NONE) return AC_MEDIUM;
    float ra, rc;
    bowler_arm(p, &ra, &rc);
    return ra > 0.4f ? AC_SLING : AC_PACE;
}
static float bowl_wx;            /* sideways world offset of the bowler this frame: run-up angle and run-off */
static void bowler_pose(pose_t *p, float *oy)
{
    const cr_player_t *bpl = bowler_pl();
    int ac = action_style(bpl);
    float Tr = runup_T(), tau = bowl_tau();
    static const float Y0[5] = { 33.0f, 32.0f, 29.0f, 25.0f, 24.0f };       /* where the run-up starts */
    static const float CAD[5] = { 14.0f, 13.5f, 12.0f, 9.0f, 10.5f };       /* stride rate */
    static const float SPD[5] = { 1.0f, 0.95f, 0.75f, 0.42f, 0.55f };       /* running effort */
    static const float ANG[5] = { 0.45f, 0.55f, 0.35f, 1.30f, 0.80f };      /* run-up angle: metres wide at the start */
    static const float LEAP[5] = { 0.30f, 0.26f, 0.16f, 0.09f, 0.13f };     /* height of the bound */
    static const float TWO[5] = { 0.0f, -0.40f, -0.10f, 0.25f, -0.55f };    /* + more side-on, - more chest-on */
    float y0 = Y0[ac], yb = 19.85f, cad = CAD[ac];
    float out = bowler_body_x() < 0 ? -1.0f : 1.0f;      /* towards his side of the pitch, away from the stumps */
    bowl_wx = 0;
    if (tau < 0) { pose_run(p, 0, 0, false); *oy = y0; bowl_wx = out * ANG[ac]; return; }
    if (tau < Tr) {
        float k = tau / Tr;
        float acc = ac == AC_FINGER || ac == AC_WRIST ? 0.75f : 0.35f;   /* spinners come in at an even pace */
        float prog = acc * k + (1 - acc) * k * k;
        *oy = y0 + (yb + 0.6f - y0) * prog;
        bowl_wx = out * ANG[ac] * (1 - prog);
        pose_run(p, tau * cad, fminf(0.35f + tau * 1.4f, SPD[ac]), false);
        if (ac == AC_WRIST) pose_shift(p, 0, fabsf(sinf(tau * cad)) * 0.06f);           /* bouncy skip */
        if (ac == AC_FINGER || ac == AC_WRIST) {                                         /* ball cupped at the chest */
            p->rh = add(p->pel, l3(0.08f, 0.22f, 0.42f)); p->lh = add(p->pel, l3(-0.05f, 0.24f, 0.44f));
        }
        if (k > 0.8f) p->twist += TWO[ac] * (k - 0.8f) * 2.5f;
        return;
    }
    *oy = yb;
    /* this bowler's own release: the drawn hand is exactly where the ball leaves from */
    pose_t rel = P_RELEASE;
    bowler_arm(bpl, &rel.rh.a, &rel.rh.c);
    if (rel.rh.a > 0.4f) { rel.side = -0.18f; rel.lh.c -= 0.2f; }          /* slinger leans away */
    if (ac == AC_WRIST) { rel.twist = -0.35f; rel.side = -0.08f; rel.lh = l3(-0.30f, 0.35f, 1.25f); }   /* open chest */
    if (ac == AC_FINGER) { rel.lean = 0.12f; rel.lh = l3(-0.30f, 0.40f, 1.05f); }                         /* tall */
    /* the bowling arm turns over like a windmill: an arc about the shoulder in the side-on plane
     * (degrees from straight up, forward positive), ending exactly at this bowler's release point */
    L3 Sr = add(rel.pel, l3(0.19f, 0, 0.50f));
    float th_rel = atan2f(rel.rh.b - Sr.b, rel.rh.c - Sr.c) * 180 / PI + 360;
    float R = hypotf(rel.rh.b - Sr.b, rel.rh.c - Sr.c);
    float k = (tau - Tr) / ACT_T;
    float th, rk, aa;
    if (k < 1) {
        pose_t r;
        pose_run(&r, Tr * cad, SPD[ac], false);
        pose_shift(&r, -0.6f, 0);
        if (k < 0.35f) pose_lerp(p, &r, &P_BOUND, smooth(k / 0.35f));
        else if (k < 0.7f) pose_lerp(p, &P_BOUND, &P_BACKFOOT, smooth((k - 0.35f) / 0.35f));
        else pose_lerp(p, &P_BACKFOOT, &rel, (k - 0.7f) / 0.3f);
        if (k > 0.1f && k < 0.6f) pose_shift(p, 0, sinf((k - 0.1f) / 0.5f * PI) * LEAP[ac]);
        p->twist += TWO[ac] * (k < 0.7f ? 1 : (1 - k) / 0.3f);
        if (ac == AC_FINGER && k > 0.2f && k < 0.8f) p->lh = l3(-0.22f, 0.55f, 2.10f);   /* front arm high, pointing */
        if (ac == AC_WRIST && k > 0.3f) p->side += -0.10f * sinf(clampf((k - 0.3f) / 0.7f, 0, 1) * PI);
        if (k < 0.35f) { float t = smooth(k / 0.35f); th = 160 - 100 * t; rk = 1 - 0.45f * t; aa = 0.22f - 0.17f * t; }     /* gather at the chin */
        else if (k < 0.55f) { float t = smooth((k - 0.35f) / 0.2f); th = 60 + 130 * t; rk = 0.55f + 0.35f * t; aa = 0.05f + (rel.rh.a - 0.05f) * t; }
        else if (k < 0.75f) { float t = (k - 0.55f) / 0.2f; th = 190 + 65 * t; rk = 0.9f + 0.1f * t; aa = rel.rh.a; }   /* down and back */
        else { float t = (k - 0.75f) / 0.25f; th = 255 + (th_rel - 255) * t * t; rk = 1; aa = rel.rh.a; }                /* over the top, accelerating */
        L3 S = add(p->pel, l3(0.19f, 0, 0.50f));
        float tr = th * PI / 180;
        p->rh = l3(aa, S.b + sinf(tr) * R * rk, S.c + cosf(tr) * R * rk);
        return;
    }
    float a = tau - Tr - ACT_T;
    /* release -> follow-through: the arm comes down and across the body (a wrist spinner drags it furthest) */
    float sweep = ac == AC_WRIST ? 175 : ac == AC_FINGER ? 140 : 150;
    if (a < 0.35f) {
        pose_lerp(p, &rel, &P_FOLLOWB, smooth(a / 0.35f));
        if (ac == AC_WRIST) { p->twist -= 0.5f * smooth(a / 0.3f); p->side -= 0.12f * smooth(a / 0.3f); }
        if (ac == AC_FINGER) p->twist -= 0.25f * smooth(a / 0.3f);                       /* pivot over the front leg */
        float t = smooth(a / 0.25f);
        th = th_rel + sweep * t; rk = 1 - 0.15f * t; aa = rel.rh.a + ((ac == AC_WRIST ? -0.40f : -0.25f) - rel.rh.a) * t;
        L3 S = add(p->pel, l3(0.19f, 0, 0.50f));
        float tr = th * PI / 180;
        L3 arc = l3(aa, S.b + sinf(tr) * R * rk, S.c + cosf(tr) * R * rk);
        float w = smooth((a - 0.22f) / 0.13f);
        p->rh = add(mul(arc, 1 - w), mul(p->rh, w));
        return;
    }
    /* then the run-off: pace bowlers run on and veer off the pitch, spinners take a few steps and stop */
    static const float V0[5] = { 5.5f, 5.2f, 3.8f, 1.8f, 2.6f };             /* speed after release, m/s */
    static const float TS[5] = { 1.30f, 1.25f, 1.0f, 0.6f, 0.75f };          /* time to stop */
    static const float VEER[5] = { 1.5f, 1.5f, 1.1f, 0.4f, 0.9f };
    float u = a - 0.35f, T = TS[ac], v0 = V0[ac];
    float uc = fminf(u, T);
    float d = v0 * uc - 0.5f * (v0 / T) * uc * uc;                           /* decelerating to a stop */
    *oy = yb - d;
    bowl_wx = out * VEER[ac] * smooth(u / T);
    pose_t run, fb = P_FOLLOWB;
    fb.twist = ac == AC_WRIST ? -1.0f : ac == AC_FINGER ? -0.85f : fb.twist;
    if (u < T) {
        float sp = (1 - u / T) * fminf(SPD[ac], 0.8f);
        pose_run(&run, u * CAD[ac] * 0.9f, sp, false);
        pose_shift(&run, 0.95f, 0);
        pose_lerp(p, &fb, &run, smooth(u / 0.18f));
    } else {
        pose_t st = P_STAND;
        pose_shift(&st, 0.95f, 0);
        pose_run(&run, T * CAD[ac] * 0.9f, 0, false);
        pose_shift(&run, 0.95f, 0);
        pose_lerp(p, &run, &st, smooth((u - T) / 0.4f));
        if (ac == AC_FINGER || ac == AC_WRIST) { p->lh = add(p->pel, l3(-0.22f, 0.05f, 0.05f)); p->rh = add(p->pel, l3(0.22f, 0.05f, 0.05f)); }   /* hands on hips */
    }
}
static void striker_pose_base(pose_t *p)
{
    float tau = bowl_tau(), Tr = runup_T();
    if (shot_on) {
        float k = shot_clock / SWING_T;
        const pose_t *hit = &P_HIT[shot_kind];
        if (k < 1) { pose_lerp(p, &P_BACKLIFT, hit, smooth(k)); return; }
        bool loft = shot_type == 2 && (shot_kind == SH_DRIVE || shot_kind == SH_COVER || shot_kind == SH_ON);
        pose_lerp(p, hit, loft ? &P_LOFT_FOLLOW : &P_FOLLOW[shot_kind], smooth((k - 1) * SWING_T / 0.3f));
        return;
    }
    if (tau < 0) {                                   /* waiting: taps the bat */
        *p = P_STANCE;
        p->bat.c += 0.07f * fmaxf(0, sinf(plat_ms() * 0.006f));
        return;
    }
    pose_lerp(p, &P_STANCE, &P_BACKLIFT, smooth((tau - (Tr + ACT_T - 0.4f)) / 0.35f));
    /* trigger movement: the back foot goes back and across just before the ball is bowled */
    float trig = smooth((tau - (Tr + ACT_T - 0.55f)) / 0.25f);
    p->rf.b += 0.12f * trig; p->rf.a += 0.05f * trig;
    p->pel.b += 0.05f * trig; p->lf.b += 0.04f * trig;
    if (ph >= PH_FLIGHT && rel_t > t_arr * 0.55f) {
        pose_t q = *p;
        pose_lerp(p, &q, &P_LEAVE, smooth((rel_t - t_arr * 0.55f) / 0.25f));
    }
}
/* footwork on top of the stance or shot: a stride forward, back and across, or skipping down the pitch */
static void striker_pose(pose_t *p)
{
    striker_pose_base(p);
    if (foot == FT_FRONT) {
        float w = clampf(bat_fy, 0, 0.6f);
        p->lf.a -= w * 0.95f; p->pel.a -= w * 0.45f; p->lh.a -= w * 0.4f; p->rh.a -= w * 0.4f; p->bat.a -= w * 0.4f;
        p->pel.c -= w * 0.10f; p->lean += w * 0.25f;
    } else if (foot == FT_BACK) {
        float w = clampf(-bat_fy, 0, 0.35f);
        p->rf.a += w * 0.9f; p->rf.b += w * 0.45f; p->lf.a += w * 0.6f; p->lf.b += w * 0.25f;
        p->pel.a += w * 0.6f; p->pel.b += w * 0.18f; p->lh.a += w * 0.5f; p->rh.a += w * 0.5f; p->bat.a += w * 0.5f;
        p->lean -= w * 0.3f;
    } else if (foot == FT_CHARGE && fabsf(foot_tgt - bat_fy) > 0.06f) {
        float s = sinf(bat_fy * 7);
        p->lf.a -= 0.16f * s; p->rf.a += 0.16f * s;
        p->lf.c = fmaxf(0, s) * 0.14f; p->rf.c = fmaxf(0, -s) * 0.14f;
        p->pel.c += fabsf(s) * 0.04f;
    }
}static void fielder_pose(int i, pose_t *p)
{
    fielder_t *f = &fl[i];
    switch (f->act) {
    case A_DIVE: {                                    /* launch, full stretch, then back to the knees */
        float t = 0.7f - f->act_t;
        if (t < 0.15f) pose_lerp(p, &P_READY, &P_DIVE, smooth(t / 0.15f));
        else if (t < 0.45f) *p = P_DIVE;
        else pose_lerp(p, &P_DIVE, &P_PICKUP, smooth((t - 0.45f) / 0.25f));
        return;
    }
    case A_PICK: *p = P_PICKUP; return;
    case A_THROW: {                                   /* side-on wind-up, release, then follow through */
        static const pose_t P_THROW_C = PZ(0, 0.35f, 0.86f, 0.70f, -0.9f, 0, -0.10f, 0.55f, 0, 0.15f, -0.20f, 0.25f, -0.35f, -0.20f, 0.90f, -0.15f, 0.65f, 0.65f, 0, 0, 0);
        float t = 0.4f - f->act_t;
        if (t < 0.22f) pose_lerp(p, &P_THROW_A, &P_THROW_B, smooth(t / 0.22f));
        else pose_lerp(p, &P_THROW_B, &P_THROW_C, smooth((t - 0.22f) / 0.18f));
        return;
    }
    case A_CATCH: *p = P_CATCH; return;
    case A_CHEER: *p = P_CHEER; pose_shift(p, 0, fabsf(sinf(f->act_t * 8)) * 0.12f); return;
    }
    if (f->spd > 0.6f) { pose_run(p, f->anim, clampf(f->spd / 7, 0.25f, 1), false); return; }
    if (i == 0 && ph <= PH_FLIGHT) {
        float up = ph == PH_FLIGHT ? smooth((12 - ball.y) / 10) : 0;
        if (is_spinner(bowler_pl()->bowl)) up = fmaxf(up, 0.2f);
        pose_lerp(p, &P_KEEP, &P_KEEP_UP, up);
        /* gloves go to the ball as it arrives */
        float dy = ball.y - f->y;
        if (ph == PH_FLIGHT && !contacted && dy > -0.5f && dy < 5) {
            float w = smooth((5 - dy) / 3.5f);
            float ta = clampf(-(ball.x - f->x), -0.7f, 0.7f), tb = clampf(dy, 0.25f, 0.6f), tc = clampf(ball.z, 0.15f, 1.7f);
            p->lh = add(mul(p->lh, 1 - w), mul(l3(ta - 0.06f, tb, tc), w));
            p->rh = add(mul(p->rh, 1 - w), mul(l3(ta + 0.06f, tb, tc), w));
            if (tc > 0.9f) p->pel.c += (tc - 0.9f) * 0.4f * w;
        }
        return;
    }
    *p = ph <= PH_FOLLOW ? P_READY : P_STAND;
}
static void face(xf_t *x, float fx, float fy)
{
    float l = hypotf(fx, fy);
    if (l < 1e-3f) { x->fx = 0; x->fy = 1; return; }
    x->fx = fx / l; x->fy = fy / l;
}
static void draw_fielder(int i, int view)
{
    fielder_t *f = &fl[i];
    pose_t p;
    xf_t x = { f->x, f->y, 0, 1, false, view };
    face(&x, f->fx, f->fy);
    fielder_pose(i, &p);
    if (view == VIEW_BV && ph <= PH_FLIGHT && i >= 2 && f->act == A_NONE) {
        float tau = bowl_tau();
        if (tau >= 0) {                       /* walking in with the bowler */
            float w = smooth(tau / (runup_T() + ACT_T)) * 1.6f;
            float dx = -f->x, dy = BAT_Y - f->y, d = hypotf(dx, dy);
            x.ox += dx / d * w; x.oy += dy / d * w;
            if (ph == PH_RUNUP) pose_run(&p, tau * 7 + i, 0.3f, false);
        }
        face(&x, -x.ox, BAT_Y - x.oy);
    }
    look_t lk = look_player(bowl_side(), NULL, false, i == 0);
    const cr_team_t *t = &CR_TEAM[side_team[bowl_side()]];
    lk.skin = skin_of(t->p[xi[bowl_side()][(i * 7) % 11]].name);
    draw_body(&p, &x, &lk, NAN);
}
static void umpire_pose(pose_t *p)
{
    *p = P_UMP;
    if (ph == PH_DEAD && ph_t > 0.3f) {
        if (ball_out) *p = P_UMP_OUT;
        else if (ball_six) *p = P_UMP_SIX;
        else if (ball_four) { *p = P_UMP_NB; p->rh.b += sinf(ph_t * 12) * 0.45f; }
        else if (ball_wide) *p = P_UMP_WIDE;
    } else if (ball_noball && ph >= PH_FLIGHT) *p = P_UMP_NB;
}

static void draw_broadcast(void)
{
    blit_zoom(bg_bv);
    innings_t *I = &inn[ci];
    drawable_t L[24];
    int n = 0;
    for (int i = 0; i < 11; i++) if (i != 1) L[n++] = (drawable_t){ fl[i].y, DK_FIELDER, i };
    pose_t bp;
    float boy;
    bowler_pose(&bp, &boy);
    L[n++] = (drawable_t){ BAT_Y - 0.05f, DK_STRIKER, 0 };
    L[n++] = (drawable_t){ PITCH_L - 0.5f, DK_NONSTRIKER, 0 };
    L[n++] = (drawable_t){ boy - 0.3f, DK_BOWLER, 0 };
    L[n++] = (drawable_t){ PITCH_L + 2.4f, DK_UMPIRE, 0 };
    L[n++] = (drawable_t){ -0.01f, DK_STUMPS0, 0 };
    L[n++] = (drawable_t){ PITCH_L, DK_STUMPS1, 0 };
    if (ph >= PH_FLIGHT && ball.y < 40) L[n++] = (drawable_t){ ball.y, DK_BALL, 0 };
    for (int a = 1; a < n; a++)
        for (int b = a; b > 0 && L[b].y < L[b - 1].y; b--) { drawable_t t = L[b]; L[b] = L[b - 1]; L[b - 1] = t; }

    float mx, my, sc;
    /* bowling guide: the path the selected delivery will take */
    if (SV.traj && (ph == PH_AIM || ph == PH_METER) && !user_batting()) {
        deliv_t sd = dv;
        ball_t sb = ball;
        float st = t_arr, sx0 = arr_x, sz0 = arr_z;
        preview_mode = true;
        if (ph == PH_AIM) dv.pace = 0.8f;
        launch_delivery();
        preview_mode = false;
        ball_t b = ball;
        float px = 0, py = 0;
        bool have = false;
        for (int i = 0; i < 160 && b.y > -0.6f; i++) {
            deliv_step(&b, 1.0f / 100);
            float qx, qy;
            if (!bv(b.x, b.y, b.z, &qx, &qy, NULL)) continue;
            if (have && (i & 3) < 2) thick_line(px, py, qx, qy, 1.3f, b.bounced ? RGB(255, 230, 120) : RGB(255, 255, 255));
            px = qx; py = qy; have = true;
        }
        dv = sd; ball = sb; t_arr = st; arr_x = sx0; arr_z = sz0;
    }
    /* the user's aiming marker: a blue circle on the pitch */
    if ((ph == PH_AIM || ph == PH_METER) && !user_batting() && bv(dv.tx, dv.ty, 0, &mx, &my, &sc)) {
        float r = 0.3f * sc;
        ellipse_blend_f(mx, my, r + 1.5f, r * 0.42f + 1, RGB(20, 80, 255));
        for (int k = 0; k < 2; k++) {
            float rr = r + k * 0.6f;
            for (int a = 0; a < 36; a++) {
                float a0 = a * PI / 18, a1 = (a + 1) * PI / 18;
                thick_line(mx + cosf(a0) * rr, my + sinf(a0) * rr * 0.42f, mx + cosf(a1) * rr, my + sinf(a1) * rr * 0.42f, 0.9f, RGB(60, 140, 255));
            }
        }
        disc_f(mx, my, 1.2f, WHITE);
    }
    /* batting: where the bowler is aiming, shown as he starts his run-up */
    if (user_batting() && SV.spot && ph == PH_RUNUP && bv(dv.tx, dv.ty, 0, &mx, &my, &sc)) {
        float r = 0.3f * sc, a = fminf(ph_t * 4, 1);
        ellipse_blend_f(mx, my, r * a, r * 0.42f * a, RGB(30, 90, 255));
        for (int i = 0; i < 36; i++) {
            float a0 = i * PI / 18, a1 = (i + 1) * PI / 18;
            thick_line(mx + cosf(a0) * r, my + sinf(a0) * r * 0.42f, mx + cosf(a1) * r, my + sinf(a1) * r * 0.42f, 0.8f, RGB(90, 160, 255));
        }
    }
    /* batting: where it pitched (blue circle) and how it will move (hint) */
    if (user_batting() && ph == PH_FLIGHT && rel_t < t_arr + 0.2f && bv(dv.px, dv.py, 0, &mx, &my, &sc)) {
        if (SV.spot) {
            float r = 0.25f * sc;
            ellipse_blend_f(mx, my, r, r * 0.42f, RGB(30, 90, 255));
            ellipse_f(mx, my, r * 0.5f, r * 0.2f, RGB(120, 180, 255));
        }
        if (SV.hint && !contacted) {
            float mv = dv.turn * 0.35f + (dv.swing + dv.drift) * 0.12f;
            float ex, ey;
            if (fabsf(mv) > 0.03f && bv(dv.px + mv * 1.4f, dv.py - 1.6f, 0, &ex, &ey, NULL)) {
                thick_line(mx, my, ex, ey, 1.4f, RGB(255, 240, 90));
                float ang = atan2f(ey - my, ex - mx);
                tri(ex + cosf(ang) * 4, ey + sinf(ang) * 4, ex + cosf(ang + 2.4f) * 4, ey + sinf(ang + 2.4f) * 4,
                    ex + cosf(ang - 2.4f) * 4, ey + sinf(ang - 2.4f) * 4, RGB(255, 240, 90));
            }
            if (dv.e < pitch_e() * 0.8f) text_center((int)mx, (int)my + 4, "LOW", 1, RGB(255, 240, 90));
        }
    }

    for (int i = 0; i < n; i++) {
        float sx, sy, s;
        switch (L[i].kind) {
        case DK_FIELDER: {
            fielder_t *f = &fl[L[i].idx];
            if (!bv(f->x, f->y, 0, &sx, &sy, &s) || sx < -20 || sx > 420 || sy < -10) break;
            draw_fielder(L[i].idx, VIEW_BV);
            break;
        }
        case DK_STRIKER: {
            const cr_player_t *pl = striker_pl();
            pose_t p;
            striker_pose(&p);
            xf_t x = { 0.3f * -offsign + bat_dx, BAT_Y + (foot == FT_CHARGE ? bat_fy : 0), offsign, 0, lefty(pl), VIEW_BV };
            look_t lk = look_player(bat_side(), pl, true, false);
            draw_body(&p, &x, &lk, NAN);
            break;
        }
        case DK_NONSTRIKER: {
            const cr_player_t *pl = bat_pl(I->nonstriker);
            float tau = bowl_tau();
            float back = (tau >= 0 && ph <= PH_FOLLOW) ? clampf((tau - runup_T() * 0.5f) * 1.1f, 0, 1.5f) : 0;
            bool walking = back > 0 && back < 1.5f;
            pose_t p;
            pose_run(&p, back * 6, walking ? 0.3f : 0, true);
            xf_t x = { bowler_hand_x() > 0 ? -1.15f : 1.15f, PITCH_L - 0.4f - back, 0, -1, lefty(pl), VIEW_BV };
            look_t lk = look_player(bat_side(), pl, true, false);
            draw_body(&p, &x, &lk, NAN);
            break;
        }
        case DK_BOWLER: {
            const cr_player_t *pl = bowler_pl();
            xf_t x = { bowler_body_x() + bowl_wx, boy, 0, -1, leftarm(pl), VIEW_BV };
            look_t lk = look_player(bowl_side(), pl, false, false);
            lk.cap = CAP_NONE;
            draw_body(&bp, &x, &lk, NAN);
            /* shirt number on his back */
            W3 c = to_w(&x, add(bp.pel, l3(0, 0, 0.27f)));
            float nx, ny, ns;
            if (bv(c.x, c.y, c.z, &nx, &ny, &ns) && ns > 24 && bp.pel.b < 1.0f) {
                char num[4];
                snprintf(num, sizeof num, "%d", (int)((name_hash(pl->name) >> 5) % 99) + 1);
                text((int)nx - text_width(num, 1) / 2, (int)ny - 3, num, 1, lk.trim);
            }
            break;
        }
        case DK_UMPIRE: {
            pose_t p;
            umpire_pose(&p);
            xf_t x = { bowler_hand_x() > 0 ? -0.45f : 0.45f, PITCH_L + 2.4f, 0, -1, false, VIEW_BV };
            draw_body(&p, &x, &LOOK_UMP, NAN);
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
            if (!contacted && ph == PH_FLIGHT)                       /* motion trail */
                for (int k = 1; k <= 6 && trk_n - 1 - k * 2 >= 0; k++) {
                    const float *q = trk[trk_n - 1 - k * 2];
                    float qx, qy;
                    if (bv(q[0], q[1], q[2], &qx, &qy, NULL)) disc_blend_f(qx, qy, r * (1 - k * 0.12f), WHITE);
                }
            disc_f(bx, by, r + 0.35f, RGB(120, 120, 120));
            disc_f(bx, by, r, RGB(248, 248, 248));
            if (r > 1.8f) {                                          /* the seam, spinning */
                float a = rel_t * 40;
                thick_line(bx - cosf(a) * r * 0.8f, by - sinf(a) * r * 0.8f, bx + cosf(a) * r * 0.8f, by + sinf(a) * r * 0.8f, 0.5f, RGB(90, 90, 100));
            }
            disc_f(bx - r * 0.3f, by - r * 0.3f, r * 0.4f, WHITE);
            break;
        }
        }
    }
    /* dust */
    uint16_t dc = m_pitch == PITCH_DRY ? RGB(206, 176, 128) : RGB(214, 200, 160);
    for (int i = 0; i < DUST_N; i++) {
        dust_t *d = &dust[i];
        if (d->t >= d->life) continue;
        float sx, sy, s;
        if (!bv(d->x, d->y, d->z, &sx, &sy, &s)) continue;
        float k = d->t / d->life;
        disc_blend_f(sx, sy, (0.05f + 0.22f * k) * s, dc);
    }
}

/* ball tracking: the delivery replayed from behind the bowler, projected on to the stumps */
static void tracking_replay(void)
{
    if (trk_n < 4) return;
    float keep = cam_s;
    cam_s = 1.6f;
    uint32_t t0 = plat_ms();
    static const char *PIT[3] = { "IN LINE", "OUTSIDE OFF", "OUTSIDE LEG" };
    static const char *IMP[2] = { "IN LINE", "OUTSIDE" };
    static const char *WKT[3] = { "HITTING", "UMPIRE'S CALL", "MISSING" };
    uint16_t RED = RGB(220, 40, 40), GRN = RGB(40, 160, 70), AMB = RGB(220, 150, 30);
    while (true) {
        input_update();
        float t = (plat_ms() - t0) / 1000.0f;
        if (t > 7.0f || (t > 0.8f && tap_in(0, 0, SCR_W, SCR_H))) break;
        blit_zoom(bg_bv);
        /* the stumps corridor */
        float y0s, y1s, sk;
        float d0x;
        if (bv(0, PITCH_L, 0, &d0x, &y1s, NULL) && bv(0, 0, 0, &d0x, &y0s, NULL)) {
            for (int row = (int)y0s; row <= (int)y1s; row++) {
                float d = CAM_Z * FOC / (row - HOR);
                sk = FOC / d;
                float w = 0.15f * sk;
                rect_blend((int)(200 - w), row, (int)(2 * w) + 1, 1, RGB(40, 90, 220));
            }
        }
        draw_stumps(0, PITCH_L, false, 0);
        /* the real path, drawn in over 2 s; then the projection */
        float k = clampf(t / 2.0f, 0, 1);
        int nshow = (int)(trk_n * k);
        float px = 0, py = 0;
        for (int i = 0; i < nshow; i++) {
            float sx, sy, s;
            if (!bv(trk[i][0], trk[i][1], trk[i][2], &sx, &sy, &s)) continue;
            if (i) thick_line(px, py, sx, sy, fmaxf(0.072f * s, 1.5f), RGB(230, 50, 50));
            px = sx; py = sy;
        }
        if (bv(dv.px, dv.py, 0, &px, &py, &sk) && k > dv.py / 20) {
            ellipse_f(px, py, 0.1f * sk + 1, 0.04f * sk + 1, trk_pitch == 2 ? GRN : RED);
        }
        if (t > 2.2f) {
            float k2 = clampf((t - 2.2f) / 1.2f, 0, 1);
            int ns = (int)(trk_pn * k2);
            float qx = 0, qy = 0;
            bv(trk[trk_n - 1][0], trk[trk_n - 1][1], trk[trk_n - 1][2], &qx, &qy, NULL);
            disc_f(qx, qy, 3, trk_impact ? GRN : RED);
            for (int i = 0; i < ns; i++) {
                float sx, sy, s;
                if (!bv(trk_proj[i][0], trk_proj[i][1], trk_proj[i][2], &sx, &sy, &s)) continue;
                thick_line(qx, qy, sx, sy, fmaxf(0.072f * s, 1.5f), RGB(90, 150, 255));
                qx = sx; qy = sy;
            }
        }
        draw_stumps(0, 0, false, 0);
        if (t > 3.4f) {
            int y = SCR_H - 50;
            const char *lb[3] = { "PITCHING", "IMPACT", "WICKETS" };
            const char *vl[3] = { PIT[trk_pitch], IMP[trk_impact], WKT[trk_wkts] };
            uint16_t vc[3] = { trk_pitch == 2 ? GRN : RED, trk_impact ? GRN : RED, trk_wkts == 2 ? GRN : trk_wkts == 1 ? AMB : RED };
            for (int i = 0; i < 3; i++) {
                if (t < 3.4f + i * 0.5f) break;
                int x = 20 + i * 124;
                rect_dark(x, y, 116, 34, 200);
                text(x + 6, y + 5, lb[i], 1, RGB(180, 190, 210));
                round_rect(x + 4, y + 16, 108, 14, 4, vc[i]);
                text_center(x + 58, y + 19, vl[i], 1, WHITE);
            }
            if (t > 5.0f) {
                const char *v = trk_out ? "OUT" : "NOT OUT";
                int w = text_width(v, 2) + 24;
                rect_dark(200 - w / 2, 34, w, 22, 200);
                rect(200 - w / 2, 34, 4, 22, trk_out ? RED : GRN);
                text_center(202, 38, v, 2, WHITE);
            }
        }
        rect_dark(4, 4, 112, 15, 190);
        text(10, 8, "BALL TRACKING", 1, RGB(120, 200, 255));
        plat_present();
    }
    cam_s = keep;
}

static void draw_field_view(void)
{
    blit(bg_fv);
    float sx, sy;
    fv_zoom = 3.0f;
    for (int e = 0; e < 2; e++) {
        fv(0, stumps_y(e), 0, &sx, &sy);
        bool br = out_end == e;
        rect((int)sx - 1, (int)sy - (br ? 1 : 4), 3, br ? 2 : 4, RGB(240, 230, 200));
    }
    /* draw back to front */
    int ord[14], n = 0;
    float key[14];
    for (int i = 0; i < 11; i++) { ord[n] = i; key[n++] = fl[i].y; }
    for (int w = 0; w < 2; w++) { ord[n] = 11 + w; key[n++] = runner_y(w); }
    ord[n] = 13; key[n++] = PITCH_L + 2.5f;
    for (int a = 1; a < n; a++)
        for (int b = a; b > 0 && key[b] < key[b - 1]; b--) { float t = key[b]; key[b] = key[b - 1]; key[b - 1] = t; int u = ord[b]; ord[b] = ord[b - 1]; ord[b - 1] = u; }
    innings_t *I = &inn[ci];
    for (int k = 0; k < n; k++) {
        int i = ord[k];
        if (i < 11) {
            draw_fielder(i, VIEW_FV);
            if (i == chaser && ph == PH_FIELD && holder < 0) {
                fv(fl[i].x, fl[i].y, 0, &sx, &sy);
                ellipse_blend_f(sx, sy, 6, 2.5f, RGB(255, 255, 120));
            }
        } else if (i < 13) {
            int w = i - 11;
            const cr_player_t *pl = bat_pl(w == 0 ? I->striker : I->nonstriker);
            int k2 = runs_done;
            int from = (w == 0) ? (k2 & 1) : !(k2 & 1);
            float dir = (from ? -1.0f : 1.0f) * run_dir;
            pose_t p;
            pose_run(&p, run_p * 40, run_on ? 1 : 0, true);
            xf_t x = { w == 0 ? 0.6f * -offsign : 0.6f * offsign, runner_y(w), 0, dir, lefty(pl), VIEW_FV };
            look_t lk = look_player(bat_side(), pl, true, false);
            draw_body(&p, &x, &lk, NAN);
        } else {
            pose_t p;
            umpire_pose(&p);
            xf_t x = { 0.8f * offsign, PITCH_L + 2.5f, 0, -1, false, VIEW_FV };
            draw_body(&p, &x, &LOOK_UMP, NAN);
        }
    }
    /* the ball: a fading trail, a shadow on the grass, and bigger the higher it goes */
    static float tr[8][2];
    static int trn;
    float gx, gy, bx, by;
    fv(ball.x, ball.y, 0, &gx, &gy);
    fv(ball.x, ball.y, ball.z, &bx, &by);
    if (holder >= 0) trn = 0;
    else {
        if (trn == 0 || hypotf(tr[0][0] - bx, tr[0][1] - by) > 1.5f) {
            memmove(tr[1], tr[0], sizeof tr - sizeof tr[0]);
            tr[0][0] = bx; tr[0][1] = by;
            if (trn < 8) trn++;
        }
        for (int i = 1; i < trn; i++) disc_blend_f(tr[i][0], tr[i][1], 1.4f * (1 - i / 9.0f), WHITE);
    }
    float hz = clampf(ball.z / 12, 0, 1);
    ellipse_blend_f(gx + ball.z * 0.15f, gy, 2.0f + hz, 1.0f + hz * 0.5f, BLACK);
    disc_f(bx, by, 2.0f + hz * 1.4f, RGB(60, 60, 60));
    disc_f(bx, by, 1.5f + hz * 1.4f, WHITE);
    disc_f(bx - 0.4f, by - 0.4f, 0.6f + hz * 0.5f, RGB(255, 255, 255));
}

/* ---------------- HUD ---------------- */
static void over_str(char *b, int balls) { snprintf(b, 8, "%d.%d", (balls / 6) % 1000, balls % 6); }

#define MM_X 28
#define MM_Y 66
#define MM_R 24
static void draw_minimap(int cx, int cy, int r)
{
    float k = r / (72 * GROUND_K);                 /* same scale for every ground: size shows */
    ellipse_blend_f(cx, cy, g_bx * k + 1.5f, g_by * k + 1.5f, BLACK);
    ellipse_f(cx, cy, g_bx * k, g_by * k, RGB(64, 140, 58));
    ellipse_f(cx, cy, g_bx * k - 1.2f, g_by * k - 1.2f, RGB(80, 156, 66));
    for (int a = 0; a < 40; a += 2) {              /* the 30-yard circle, dashed, with its straight sides */
        float a0 = a * PI / 20, a1 = (a + 1) * PI / 20;
        float o0 = sinf(a0) > 0 ? PITCH_L : 0, o1 = sinf(a1) > 0 ? PITCH_L : 0;
        thick_line(cx + cosf(a0) * CIRCLE_R * k, cy + (o0 - GROUND_CY + sinf(a0) * CIRCLE_R) * k,
                   cx + cosf(a1) * CIRCLE_R * k, cy + (o1 - GROUND_CY + sinf(a1) * CIRCLE_R) * k, 0.6f, RGB(200, 230, 200));
    }
    rect_blend(cx - 1, cy - (int)(GROUND_CY * k), 2, (int)(PITCH_L * k), RGB(230, 210, 160));
    for (int i = 0; i < 11; i++) {
        float x = cx + fl[i].hx * k, y = cy + (fl[i].hy - GROUND_CY) * k;
        disc_f(x, y, 1.6f, BLACK);
        disc_f(x, y, 1.1f, i == 0 ? RGB(255, 220, 80) : WHITE);
    }
}

static void draw_hud(void)
{
    innings_t *I = &inn[ci];
    const cr_team_t *bt = &CR_TEAM[I->team];
    char b[64], o[16];
    /* score: one slim strip */
    over_str(o, I->balls);
    snprintf(b, sizeof b, "%s %d/%d", bt->code, I->runs, I->wkts);
    int w1 = text_width(b, 1);
    char c2[32];
    snprintf(c2, sizeof c2, "%s/%d  RR %.1f", o, m_overs, I->balls ? I->runs * 6.0f / I->balls : 0.0f);
    int w = w1 + text_width(c2, 1) + 22;
    rect_dark(4, 4, w, 15, 175);
    rect(4, 4, 2, 15, kitc(bt->kit));
    text(10, 8, b, 1, WHITE);
    text(w1 + 18, 8, c2, 1, RGB(160, 175, 200));
    /* situation */
    int x2 = w + 8;
    if (ci == 1) {
        int need = m_target - I->runs, left = m_overs * 6 - I->balls;
        if (need > 0) snprintf(b, sizeof b, "NEED %d OFF %d  RRR %.1f", need, left, left ? need * 6.0f / left : 0.0f);
        else snprintf(b, sizeof b, "TARGET REACHED");
    } else snprintf(b, sizeof b, "%s", powerplay() ? "POWERPLAY" : GROUND[m_ground].name);
    int w2 = text_width(b, 1) + 12;
    rect_dark(x2, 4, w2, 15, 175);
    text(x2 + 6, 8, b, 1, ci == 1 ? RGB(255, 215, 110) : powerplay() ? RGB(120, 210, 255) : RGB(190, 200, 215));
    if (m_free_hit) { round_rect(x2 + w2 + 4, 4, 56, 15, 7, RGB(220, 40, 40)); text_center(x2 + w2 + 32, 8, "FREE HIT", 1, WHITE); }
    /* pause */
    rect_dark(SCR_W - 20, 4, 16, 15, 175);
    rect(SCR_W - 15, 8, 2, 7, WHITE); rect(SCR_W - 10, 8, 2, 7, WHITE);
    /* batsmen and bowler */
    const cr_player_t *st = bat_pl(I->striker), *ns = bat_pl(I->nonstriker), *bw = bowl_pl(I->bowler);
    rect_dark(112, SCR_H - 23, 176, 21, 175);
    snprintf(b, sizeof b, "%.9s* %d(%d)", surname(st->name), I->br[I->striker], I->bb[I->striker]);
    text(117, SCR_H - 20, b, 1, WHITE);
    snprintf(b, sizeof b, "%.9s %d(%d)", surname(ns->name), I->br[I->nonstriker], I->bb[I->nonstriker]);
    text(117, SCR_H - 11, b, 1, RGB(150, 160, 180));
    rect(206, SCR_H - 20, 1, 15, RGB(70, 80, 100));
    snprintf(b, sizeof b, "%.10s", surname(bw->name));
    text(212, SCR_H - 20, b, 1, RGB(255, 215, 110));
    over_str(o, I->wb[I->bowler]);
    snprintf(b, sizeof b, "%s-%d-%d", o, I->wr[I->bowler], I->ww[I->bowler]);
    text(212, SCR_H - 11, b, 1, RGB(150, 160, 180));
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
        if (T0.x[i] > 150 || T0.y[i] < 132 || dx * dx + dy * dy > 80 * 80) continue;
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
    disc_blend(JOY_X, JOY_Y, JOY_R, BLACK);
    ring(JOY_X, JOY_Y, JOY_R, RGB(220, 230, 240));
    for (int a = 0; a < 4; a++) {
        float ang = a * PI / 2;
        disc_f(JOY_X + cosf(ang) * (JOY_R - 5), JOY_Y + sinf(ang) * (JOY_R - 5), 1.0f, RGB(200, 210, 220));
    }
    float kx = JOY_X + joy_x * (JOY_R - 8), ky = JOY_Y + joy_y * (JOY_R - 8);
    disc_f(kx, ky, 11, joy_on ? WHITE : RGB(200, 205, 215));
    disc_f(kx, ky, 8.5f, joy_on ? RGB(235, 240, 250) : RGB(170, 178, 190));
    text_center(JOY_X, JOY_Y + JOY_R + 4, label, 1, RGB(210, 220, 235));
}
static void round_btn(int cx, int cy, int r, const char *s, uint16_t c, bool lit)
{
    int v = r - 3;                                   /* drawn a little smaller than its touch area */
    if (lit) disc(cx, cy, v, c);
    else disc_blend(cx, cy, v, BLACK);
    ring(cx, cy, v, lit ? WHITE : c);
    ring(cx, cy, v - 1, lit ? c : shade565(c, 0.7f));
    text_center(cx, cy - 4, s, 1, WHITE);
}

/* ---------------- screens used during a match ---------------- */
static void panel(int x, int y, int w, int h)
{
    rect_dark(x, y, w, h, 170);
    rect(x, y, w, 1, RGB(70, 80, 100));
}
static void btn(int x, int y, int w, int h, const char *s, uint16_t c)
{
    round_rect(x, y, w, h, h < 24 ? h / 2 : 6, c);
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
        char ttl[64];
        snprintf(ttl, sizeof ttl, "CHOOSE BOWLER - MAX %d OVERS EACH", max_overs_per_bowler());
        text_center(200, 34, ttl, 1, RGB(255, 220, 120));
        static const char *BT[] = { "MEDIUM", "FAST", "FAST-MED", "OFF SPIN", "LEG SPIN", "LA ORTHODOX", "LA WRIST" };
        for (int i = 0; i < n; i++) {
            const cr_player_t *p = bowl_pl(cand[i]);
            int y = 50 + i * 24;
            bool ok = cand[i] != I->last_bowler && I->wb[cand[i]] / 6 < max_overs_per_bowler();
            round_rect(68, y, 264, 21, 5, ok ? RGB(50, 70, 110) : RGB(40, 40, 50));
            char b[48], o[8];
            sprintf(b, "%.16s", p->name);
            text(74, y + 7, b, 1, ok ? WHITE : RGB(120, 120, 130));
            char bt[20];
            snprintf(bt, sizeof bt, "%s%s", leftarm(p) && p->bowl <= BW_FASTMED ? "LA " : "", BT[p->bowl]);
            text(186, y + 7, bt, 1, ok ? RGB(160, 220, 255) : RGB(110, 110, 120));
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

static void draw_menu_bg(void);
static void settings_screen(void);
static void match_rules_text(int x, int y)
{
    char b[64];
    snprintf(b, sizeof b, "FIELD: MAX %d OUTSIDE CIRCLE%s, 2 LEG BEHIND SQ", field_limit(), powerplay() ? " (POWERPLAY)" : "");
    text(x, y, b, 1, RGB(150, 200, 255));
    snprintf(b, sizeof b, "BOWLING: MAX %d OV EACH, %d BOUNCER%s PER OVER", max_overs_per_bowler(), bouncer_limit(), bouncer_limit() > 1 ? "S" : "");
    text(x, y + 11, b, 1, RGB(150, 200, 255));
}

/* the scorecard during a match: this innings, or either innings in the chase */
static void match_scorecard(void)
{
    int sel = ci;
    while (true) {
        input_update();
        draw_menu_bg();
        rect_dark(6, 4, SCR_W - 12, SCR_H - 8, 120);
        text_center(200, 10, ci == 1 ? "SCORECARD" : "SCORECARD - 1ST INNINGS", 1, WHITE);
        if (ci == 1) {
            char b[48];
            int need = m_target - inn[1].runs, left = m_overs * 6 - inn[1].balls;
            if (need > 0) snprintf(b, sizeof b, "NEED %d OFF %d BALLS", need, left);
            else snprintf(b, sizeof b, "TARGET %d REACHED", m_target);
            text(14, 22, b, 1, RGB(255, 215, 110));
            btn(300, 18, 86, 16, sel ? "SHOW 1ST INN" : "SHOW 2ND INN", RGB(60, 70, 110));
        }
        scorecard(sel, 40, 150);
        match_rules_text(14, 196);
        btn(300, 206, 86, 24, "BACK", RGB(40, 140, 70));
        plat_present();
        if (ci == 1 && tap_in(300, 18, 86, 16)) sel ^= 1;
        if (tap_in(300, 206, 86, 24)) return;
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
        panel(120, 30, 160, 186);
        text_center(200, 40, "PAUSED", 2, WHITE);
        btn(140, 64, 120, 30, "RESUME", RGB(40, 140, 70));
        btn(140, 100, 120, 30, "SCORECARD", RGB(60, 90, 160));
        btn(140, 136, 120, 30, "SETTINGS", RGB(80, 80, 110));
        btn(140, 172, 120, 30, "QUIT MATCH", RGB(180, 50, 50));
        plat_present();
        if (tap_in(140, 64, 120, 30)) r = 0;
        if (tap_in(140, 100, 120, 30)) match_scorecard();
        if (tap_in(140, 136, 120, 30)) settings_screen();
        if (tap_in(140, 172, 120, 30)) r = 1;
    }
    free(snap);
    return r;
}

/* ---------------- one innings ---------------- */
static void init_innings(int which, int team)
{
    cap_reset();
    over_bouncers = 0;
    innings_t *I = &inn[which];
    memset(I, 0, sizeof *I);
    I->team = team;
    I->striker = 0; I->nonstriker = 1; I->next_bat = 2;
    I->bst[0] = I->bst[1] = 1;
    I->last_bowler = -1;
    ci = which;
    m_free_hit = false;
    if (user_batting()) ai_pick_bowler(); else need_bowler = true;
    new_over_card = true;
    card_kind = 0;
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
    /* a slim broadcast caption that slides in above the batsmen strip: a coloured tab, then the text */
    if (!banner[0]) return;
    int w = text_width(banner, 1) + 22;
    float k = smooth(fminf(banner_t * 5, 1));
    int x = 112 - (int)((1 - k) * (w + 120)), y = SCR_H - 40;
    rect_dark(x, y, w, 15, 190);
    rect(x, y, 4, 15, banner_col);
    rect(x + 4, y + 14, w - 4, 1, shade565(banner_col, 0.6f));
    text(x + 12, y + 4, banner, 1, WHITE);
}
/* ---- delivery picker: round icon buttons with the ball's path drawn on them ---- */
#define DB_X(i) (326 + ((i) & 1) * 46)
#define DB_Y(i) (46 + ((i) >> 1) * 44)
static void deliv_glyph(int cx, int cy, int dt, int bw, uint16_t c)
{
    float leg = -offsign, st = stock_turn(bw);
    float cu = 0, kink = 0;        /* curve in the air, deviation off the pitch */
    bool loop = false, low = false;
    switch (dt) {
    case DT_IN: cu = leg; kink = leg * 0.5f; break;
    case DT_OUT: cu = -leg; kink = -leg * 0.5f; break;
    case DT_OFFCUT: kink = leg; break;
    case DT_LEGCUT: kink = -leg; break;
    case DT_SLOWER: loop = true; break;
    case DT_OFFSPIN: case DT_LEGSPIN: kink = st * 1.1f; break;
    case DT_DOOSRA: case DT_GOOGLY: kink = -st * 1.1f; break;
    case DT_TOPSPIN: break;
    case DT_FLIPPER: low = true; break;
    case DT_DRIFTER: cu = -st * 0.8f; kink = st; break;
    case DT_ARMBALL: cu = -st * 0.4f; break;
    }
    float px = cx, py = cy + 9, ex, ey;
    if (dt == DT_IN || dt == DT_OUT) {          /* swing: one smooth arc bending towards where it swings */
        float sd = cu > 0 ? 1.0f : -1.0f;
        float x0 = cx - sd * 4, y0 = cy + 10, qx = cx - sd * 5, qy = cy - 3, x2 = cx + sd * 6, y2 = cy - 8;
        float lx = x0, ly = y0;
        for (int a = 1; a <= 12; a++) {
            float t = a / 12.0f, u = 1 - t;
            float x = u * u * x0 + 2 * u * t * qx + t * t * x2, y = u * u * y0 + 2 * u * t * qy + t * t * y2;
            thick_line(lx, ly, x, y, 2.6f, c);
            px = lx; py = ly; lx = x; ly = y;
        }
        ex = lx; ey = ly;
        disc_f(x0, y0 + 1, 2.2f, c);
    } else if (loop) {
        float lx = cx - 8, ly = cy + 6;
        for (int a = 0; a < 8; a++) {
            float t0 = a / 8.0f, t1 = (a + 1) / 8.0f;
            thick_line(lx + t0 * 13, ly - sinf(t0 * PI) * 13, lx + t1 * 13, ly - sinf(t1 * PI) * 13, 2.4f, c);
        }
        ex = lx + 13; ey = ly; px = lx + 11; py = ly - 4;
        disc_f(cx + 7, cy + 9, 2.2f, c);
    } else {
        float mx = cx, my = cy + (low ? 3 : 0);
        for (int a = 0; a < 5; a++) {
            float t0 = a / 5.0f, t1 = (a + 1) / 5.0f;
            float x0 = cx + cu * 5 * sinf(t0 * PI) * 0.9f, x1 = cx + cu * 5 * sinf(t1 * PI) * 0.9f;
            thick_line(x0, cy + 9 - t0 * (9 - (my - cy)), x1, cy + 9 - t1 * (9 - (my - cy)), 2.6f, c);
        }
        ex = mx + kink * 6; ey = my - (low ? 5 : 8);
        thick_line(mx, my, ex, ey, 2.6f, c);
        px = mx; py = my;
        if (dt == DT_TOPSPIN) disc_f(cx + 4, cy + 1, 1.2f, c);
        disc_f(ex + (ex - px) * 0.35f, ey - 3.5f, 2.2f, c);
    }
    float ang = atan2f(ey - py, ex - px);
    tri(ex + cosf(ang) * 3.5f, ey + sinf(ang) * 3.5f, ex + cosf(ang + 2.3f) * 4, ey + sinf(ang + 2.3f) * 4,
        ex + cosf(ang - 2.3f) * 4, ey + sinf(ang - 2.3f) * 4, c);
}
static void deliv_buttons(void)
{
    const cr_player_t *bp = bowler_pl();
    int menu[6], n = deliv_menu(bp->bowl, menu);
    for (int i = 0; i < n; i++) {
        int cx = DB_X(i), cy = DB_Y(i);
        bool sel = menu[i] == dv.type;
        if (sel) disc(cx, cy, 13, RGB(235, 150, 30));
        else disc_blend(cx, cy, 13, BLACK);
        ring(cx, cy, 13, sel ? WHITE : RGB(110, 190, 200));
        deliv_glyph(cx, cy, menu[i], bp->bowl, WHITE);
        const char *nm = deliv_label(bp->bowl, menu[i]);
        const char *sp = strchr(nm, ' ');
        if (sp) {
            char a[12];
            snprintf(a, sizeof a, "%.*s", (int)(sp - nm), nm);
            text_shadow(cx - text_width(a, 1) / 2, cy + 15, a, 1, WHITE);
            text_shadow(cx - text_width(sp + 1, 1) / 2, cy + 23, sp + 1, 1, WHITE);
        } else text_shadow(cx - text_width(nm, 1) / 2, cy + 16, nm, 1, WHITE);
    }
}
static int deliv_hit(void)
{
    int menu[6], n = deliv_menu(bowler_pl()->bowl, menu);
    for (int i = 0; i < n; i++) if (press_c(DB_X(i), DB_Y(i), 19)) return menu[i];
    return -1;
}
static const char *bowl_style(const cr_player_t *p)
{
    bool la = leftarm(p);
    switch (p->bowl) {
    case BW_FAST: return la ? "LEFT-ARM FAST" : "RIGHT-ARM FAST";
    case BW_FASTMED: return la ? "LEFT-ARM FAST-MEDIUM" : "RIGHT-ARM FAST-MEDIUM";
    case BW_OFF: return "RIGHT-ARM OFF SPIN";
    case BW_LEG: return "RIGHT-ARM LEG SPIN";
    case BW_SLA: return "LEFT-ARM ORTHODOX";
    case BW_LWRIST: return "LEFT-ARM WRIST SPIN";
    }
    return la ? "LEFT-ARM MEDIUM" : "RIGHT-ARM MEDIUM";
}
static void ability_bar(int x, int y, const char *lbl, int v, uint16_t c)
{
    text(x, y, lbl, 1, RGB(170, 180, 200));
    rect(x + 30, y + 1, 60, 5, RGB(40, 46, 60));
    rect(x + 30, y + 1, v * 60 / 100, 5, c);
}
static void draw_card(void)
{
    if (!card_kind || card_t > 2.6f) return;
    innings_t *I = &inn[ci];
    float k = fminf(card_t * 5, 1) * (card_t > 2.3f ? (2.6f - card_t) / 0.3f : 1);
    int x = 8 - (int)((1 - k) * 220), y = 58, w = 206, h = 64;
    bool batc = card_kind == 1;
    int side = batc ? bat_side() : bowl_side();
    const cr_team_t *t = &CR_TEAM[side_team[side]];
    const cr_player_t *p = &t->p[xi[side][card_slot]];
    if (x > -w) rect_dark(x < 0 ? 0 : x, y, x < 0 ? w + x : w, h, 180);
    rect(x, y, 3, h, kitc(t->kit));
    rect(x + 3, y, 1, h, kitc(t->trim));
    /* portrait */
    disc(x + 32, y + 30, 16, RGB(40, 52, 80));
    disc(x + 32, y + 27, 8, skin_of(p->name));
    ellipse(x + 32, y + 22, 9, 5, batc ? shade565(kitc(t->kit), 0.45f) : kitc(t->kit));
    ellipse(x + 32, y + 44, 13, 7, kitc(t->kit));
    text(x + 54, y + 7, batc ? "NEW BATSMAN" : "NEW BOWLER", 1, RGB(255, 210, 90));
    char b[48], o[8];
    snprintf(b, sizeof b, "%.18s", p->name);
    text_shadow(x + 54, y + 17, b, 1, WHITE);
    if (batc) {
        snprintf(b, sizeof b, "%s-HAND BAT  %s", lefty(p) ? "LEFT" : "RIGHT",
                 p->bat == BT_POWER ? "POWER" : p->bat == BT_RADICAL ? "FLAIR" : "CLASSIC");
        text(x + 54, y + 28, b, 1, RGB(160, 220, 255));
        ability_bar(x + 54, y + 40, "BAT", p->bat_ab, RGB(80, 220, 120));
        snprintf(b, sizeof b, "NO.%d  %d(%d)", card_slot + 1, I->br[card_slot], I->bb[card_slot]);
        text(x + 54, y + 51, b, 1, RGB(200, 200, 210));
    } else {
        text(x + 54, y + 28, bowl_style(p), 1, RGB(160, 220, 255));
        ability_bar(x + 54, y + 40, "BOWL", p->bowl_ab, RGB(255, 170, 60));
        over_str(o, I->wb[card_slot]);
        snprintf(b, sizeof b, "%s-%d-%d  ECON %.1f", o, I->wr[card_slot], I->ww[card_slot],
                 I->wb[card_slot] ? I->wr[card_slot] * 6.0f / I->wb[card_slot] : 0.0f);
        text(x + 54, y + 51, b, 1, RGB(200, 200, 210));
    }
}
static void pace_gauge(int cx, int cy, int r)
{
    for (int a = 0; a <= 48; a++) {
        float k = a / 48.0f, ang = PI + k * PI;
        uint16_t c = k < 0.6f ? RGB(110, 115, 125) : k < 0.86f ? RGB(70, 210, 110) : k < 0.95f ? RGB(250, 200, 50) : RGB(240, 60, 50);
        thick_line(cx + cosf(ang) * r, cy + sinf(ang) * r, cx + cosf(ang) * (r + 3), cy + sinf(ang) * (r + 3), 1.6f, c);
    }
    float ang = PI + dv.pace * PI;
    thick_line(cx + cosf(ang) * (r - 2), cy + sinf(ang) * (r - 2), cx + cosf(ang) * (r + 6), cy + sinf(ang) * (r + 6), 1.6f, WHITE);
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
        card_t += dt;
        if (shot_on) shot_clock += dt;
        if (ph >= PH_FOLLOW) rel_t += dt;
        if (timing_show > 0) timing_show -= dt;
        if (stumps_t >= 0) stumps_t += dt;
        joy_read();
        bool ub = user_batting();
        if (ub && ph <= PH_FLIGHT && !contacted && (ph != PH_FLIGHT || rel_t < t_arr * 0.6f)) {
            if (fin_r(&T0, 6, 104, 40, 24)) bat_dx -= 1.6f * dt;
            if (fin_r(&T0, 52, 104, 40, 24)) bat_dx += 1.6f * dt;
            bat_dx = clampf(bat_dx, -0.75f, 0.75f);
        }
        /* footwork: he commits when he plays (or as the ball comes down), then his feet move */
        if (ph == PH_FLIGHT && !contacted) {
            if (ub && shot_on) commit_foot();
            if (rel_t > t_arr * 0.42f) commit_foot();
        }
        if ((ph == PH_RUNUP || ph == PH_FLIGHT) && !contacted) bat_fy += (foot_tgt - bat_fy) * fminf(1, dt * (foot == FT_CHARGE ? 4.0f : 10.0f));
        if (ub && (ph == PH_RUNUP || (ph == PH_FLIGHT && rel_t < t_arr * 0.4f)) && !contacted && foot != FT_CHARGE && press_r(96, 104, 58, 22)) {
            charge_out(); snd_play(500, 500, 30, 0.2f, 0.25f);
        }

        switch (ph) {
        case PH_AIM:
            if (!ub) {
                dv.tx = clampf(dv.tx + joy_x * 1.8f * dt, -1.6f, 1.6f);
                dv.ty = clampf(dv.ty + joy_y * 7.0f * dt, 0.5f, 12.0f);
                int t = deliv_hit();
                if (t >= 0) { dv.type = t; snd_play(800, 800, 30, 0, 0.3f); }
                if (press_c(MM_X, MM_Y, MM_R + 4)) { field_editor(true); field_place(); last = plat_ms(); }
                if (press_r(4, 104, 48, 18)) { dv.around = !dv.around; field_place(); snd_play(700, 700, 30, 0, 0.3f); }
                if (press_c(358, 210, 24)) { ph = PH_METER; ph_t = 0; snd_play(500, 700, 40, 0, 0.3f); }
            } else {
                /* the bowler waits at the top of his mark: tap to bowl, or he goes after 2.5 s */
                bool card_up = card_kind && card_t < 2.3f;
                bool tapped = false;
                for (int i = 0; i < T0.n; i++)
                    if (!fin_c(&T1, T0.x[i], T0.y[i], 2) && T0.x[i] > 110 && T0.x[i] < 290 && T0.y[i] > 40 && T0.y[i] < 200) tapped = true;
                if (tapped && card_up) { card_t = 2.3f; tapped = false; }
                if ((tapped && ph_t > 0.3f) || (!card_up && ph_t > 3.0f)) {
                    if (card_up) card_t = 2.3f;
                    ai_choose_delivery();
                    field_place();
                    ph = PH_RUNUP; ph_t = 0;
                }
                if (card_up) ph_t = fminf(ph_t, 0.5f);
            }
            break;
        case PH_METER: {
            float m = 0.5f - 0.5f * cosf(ph_t * 2.6f);
            dv.pace = m;
            if (press_c(358, 210, 24)) {
                dv.noball = m > 0.95f;
                ph = PH_RUNUP; ph_t = 0;
                snd_play(900, 600, 50, 0, 0.3f);
            }
            break;
        }
        case PH_RUNUP: {
            float dur = runup_T() + ACT_T;
            if (ub && !shot_on) {
                int st = press_c(348, 162, 26) ? 1 : press_c(368, 214, 19) ? 2 : press_c(316, 214, 19) ? 0 : -1;
                if (st >= 0) { shot_on = true; shot_type = st; shot_clock = 0; shot_jx = joy_x; shot_jy = joy_y; }
            }
            if (ph_t >= dur) {
                launch_delivery();
                trk_n = 0; trk_ready = false;
                trk_push();
                ball_noball = dv.noball;
                if (ball_noball) { set_banner("NO BALL!", RGB(255, 120, 60)); snd_play(400, 300, 200, 0.3f, 0.5f); }
                else if (!is_spinner(bowler_pl()->bowl) && dv.py >= 9.0f && ++over_bouncers > bouncer_limit()) {
                    ball_noball = true;
                    set_banner("NO BALL - BOUNCER LIMIT", RGB(255, 120, 60));
                    snd_play(400, 300, 200, 0.3f, 0.5f);
                }
                if (!ub) ai_plan_shot();
                ph = PH_FLIGHT; ph_t = 0; rel_t = 0;
                snd_play(300, 200, 40, 0.8f, 0.2f);
            }
            break;
        }
        case PH_FLIGHT:
            if (ub && !shot_on) {
                int st = press_c(348, 162, 26) ? 1 : press_c(368, 214, 19) ? 2 : press_c(316, 214, 19) ? 0 : -1;
                if (st >= 0) { shot_on = true; shot_type = st; shot_clock = 0; shot_jx = joy_x; shot_jy = joy_y; }
            }
            if (ub && shot_on && joy_on && !contacted) { shot_jx = joy_x; shot_jy = joy_y; }
            if (shot_on && !contacted)
                shot_kind = classify_shot(shot_jx * shot_jx + shot_jy * shot_jy < 0.09f ? PI / 2 : atan2f(shot_jy, shot_jx), shot_type);
            flight_update(dt);
            if (ph == PH_FOLLOW) {
                const cr_player_t *p = striker_pl();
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
                /* RUN starts a run (or changes your mind back to running); CANCEL turns the batsmen round */
                if (press_c(352, 206, 26)) {
                    if (!run_on && !ball_dead_pending && runs_done < 6) { run_on = true; run_dir = 1; run_p = 0.001f; }
                    else if (run_on && run_dir < 0) run_dir = 1;
                }
                if (press_c(290, 208, 24) && run_on && run_dir > 0 && run_p < 0.9f) run_dir = -1;
            }
            field_update(dt);
            if (ph == PH_FIELD && ph_t > 14) finish_ball();
            break;
        case PH_DEAD:
            if (trk_ready && ph_t > 0.9f) { trk_ready = false; tracking_replay(); last = plat_ms(); }
            if (!banner[0] && ph_t > 0) set_banner(runs_text(ball_runs + runs_done), runs_done ? WHITE : RGB(200, 200, 210));
            if (ph_t > 1.7f) {
                end_of_ball();
                if (innings_over()) return true;
                if (!need_bowler) start_ball();
            }
            break;
        }

        /* ---- camera: wide to aim, easing in on the batsman through the run-up ---- */
        float cam_t = 1.0f;
        if (ph == PH_RUNUP) cam_t = 1.0f + 0.24f * smooth(ph_t / (runup_T() + ACT_T));
        else if (ph == PH_FLIGHT || ph == PH_FOLLOW || (ph == PH_DEAD && !contacted)) cam_t = 1.24f;
        cam_s += (cam_t - cam_s) * fminf(1, dt * (cam_t > cam_s ? 8 : 3));
        dust_update(dt);

        /* ---- draw ---- */
        bool fieldview = ph == PH_FIELD || (ph == PH_DEAD && contacted && !missed);
        if (fieldview) draw_field_view(); else draw_broadcast();
        draw_hud();
        if (!fieldview && ph <= PH_FLIGHT) {
            draw_minimap(MM_X, MM_Y, MM_R);
            if (!ub && (ph == PH_AIM || ph == PH_METER)) text_center(MM_X, MM_Y + MM_R + 3, "FIELD", 1, RGB(170, 210, 170));
        }
        if (ub && ph <= PH_FLIGHT && !contacted) {
            bool l = fin_r(&T0, 6, 104, 40, 24), r = fin_r(&T0, 52, 104, 40, 24);
            round_rect(8, 106, 36, 18, 9, l ? RGB(60, 130, 230) : RGB(30, 36, 48));
            round_rect(54, 106, 36, 18, 9, r ? RGB(60, 130, 230) : RGB(30, 36, 48));
            tri(20, 115, 30, 110, 30, 120, WHITE);
            tri(78, 115, 68, 110, 68, 120, WHITE);
            text_center(49, 127, "MOVE", 1, RGB(170, 180, 200));
            if (foot != FT_CHARGE && (ph != PH_FLIGHT || rel_t < t_arr * 0.4f)) {
                rect_dark(98, 106, 54, 18, 175);
                rect(98, 106, 54, 1, RGB(120, 200, 255));
                text_center(125, 112, "ADVANCE", 1, WHITE);
            }
        }
        if (ub && ph <= PH_FLIGHT) {
            draw_joystick("SHOT");
            round_btn(348, 162, 26, "HIT", RGB(40, 140, 60), shot_on && shot_type == 1);
            round_btn(368, 214, 19, "LOFT", RGB(200, 120, 30), shot_on && shot_type == 2);
            round_btn(316, 214, 19, "DEF", RGB(60, 90, 170), shot_on && shot_type == 0);
        }
        if (!ub && (ph == PH_AIM || ph == PH_METER)) {
            draw_joystick("PITCH");
            deliv_buttons();
            round_rect(6, 106, 44, 15, 7, RGB(50, 70, 130));
            text_center(28, 110, dv.around ? "ROUND" : "OVER", 1, WHITE);
            text_center(28, 124, "WICKET", 1, RGB(170, 180, 200));
            if (!is_spinner(bowler_pl()->bowl)) {
                char bb[16];
                snprintf(bb, sizeof bb, "BOUNCER %d/%d", over_bouncers, bouncer_limit());
                text(4, 134, bb, 1, over_bouncers >= bouncer_limit() ? RGB(255, 120, 90) : RGB(170, 180, 200));
            }
            pace_gauge(358, 210, 27);
            round_btn(358, 210, 24, ph == PH_METER ? "STOP" : "BOWL", RGB(190, 50, 50), ph == PH_METER);
        }
        if (ub && ph <= PH_RUNUP && cap_plan >= 0 && plat_ms() - cap_show_ms < 3500) {
            char pb[40];
            snprintf(pb, sizeof pb, "CPU PLAN: %s", PL_NAME[cap_plan]);
            int w = text_width(pb, 1) + 12;
            rect_dark(200 - w / 2, 44, w, 13, 170);
            text_center(200, 47, pb, 1, RGB(255, 200, 120));
        }
        if (ub && ph == PH_AIM && !(card_kind && card_t < 2.3f)) {
            float k = fminf(ph_t / 3.0f, 1);
            rect_dark(162, 26, 76, 15, 175);
            text_center(200, 29, "TAP TO BOWL", 1, WHITE);
            rect(162, 40, 76, 1, RGB(40, 50, 70));
            rect(162, 40, (int)(76 * k), 1, RGB(255, 210, 90));
        }
        if (fieldview && ub && !SV.autorun && ph == PH_FIELD) {
            round_btn(352, 206, 26, "RUN", RGB(40, 150, 60), run_on && run_dir > 0);
            round_btn(290, 208, 24, "CANCEL", RGB(170, 60, 50), run_on && run_dir < 0);
        }
        if (fieldview) {
            char b[16];
            sprintf(b, "RUNS %d", runs_done);
            rect_dark(4, 22, text_width(b, 1) + 12, 15, 175);
            text(10, 26, b, 1, WHITE);
        }
        if ((ph == PH_RUNUP || ph == PH_FLIGHT) && (!ub || m_diff == DIFF_EASY)) {
            char b[40];
            sprintf(b, "%s  %d KM/H", deliv_label(bowler_pl()->bowl, dv.type), ph == PH_FLIGHT ? (int)dv.kmh : 0);
            if (ph == PH_FLIGHT) { int w = text_width(b, 1) + 12; rect_dark(200 - w / 2, 24, w, 13, 160); text_center(200, 27, b, 1, RGB(255, 240, 200)); }
        }
        if (timing_txt && timing_show > 0) {          /* small timing read-out under the score, like a TV stat */
            uint16_t c = !strcmp(timing_txt, "PERFECT") ? RGB(80, 255, 120) : strstr(timing_txt, "EDGE") ? RGB(255, 90, 60) : RGB(255, 220, 80);
            char tb[48];
            int n = 0;
            for (const char *q = timing_txt; *q && n < 20; q++) if (*q != '!') tb[n++] = *q;
            tb[n] = 0;
            int w1 = text_width("TIMING", 1), w2 = text_width(tb, 1), w3 = foot_txt ? text_width(foot_txt, 1) + 14 : 0;
            int w = w1 + w2 + w3 + 26, x = 200 - w / 2;
            rect_dark(x, 24, w, 13, 185);
            text(x + 6, 27, "TIMING", 1, RGB(150, 160, 180));
            disc(x + w1 + 13, 30, 2, c);
            text(x + w1 + 19, 27, tb, 1, c);
            if (foot_txt) text(x + w1 + w2 + 33, 27, foot_txt, 1, !strcmp(foot_txt, "WRONG FOOT") ? RGB(255, 120, 90) : RGB(170, 200, 230));
        }
        draw_banner();
        draw_card();
        plat_present();
        if (press_r(SCR_W - 30, 0, 30, 30)) {
            if (pause_menu()) return false;
            last = plat_ms();
        }
        if (ph == PH_AIM && press_r(0, 0, 150, 22)) { match_scorecard(); last = plat_ms(); }   /* tap the score */
    }
}

/* ---------------- field editor: a top-down fielding chart of the ground at its real size ---------------- */
static void ed_world(float fx, float fy, float *x, float *y)   /* stored (off-relative) -> world, inside the rope */
{
    field_to_world(fx * offsign, fy, x, y);
    float r = req(*x, *y), lim = BOUNDARY * 0.93f;
    if (r > lim) { *x *= lim / r; *y = GROUND_CY + (*y - GROUND_CY) * lim / r; }
}
static void field_editor(bool in_match)
{
    int drag_i = -1;
    float save_off = offsign;
    if (!in_match) offsign = -1;
    build_editor_bg();
    const int NP = (int)(sizeof FPOS / sizeof FPOS[0]);
    int limit = in_match ? field_limit() : 5;
    uint16_t kit = in_match ? kitc(CR_TEAM[side_team[bowl_side()]].kit) : RGB(40, 90, 200);
    if (in_match && (kit == WHITE || ((kit >> 11) > 26 && ((kit >> 5) & 63) > 54))) kit = RGB(40, 90, 200);
    while (true) {
        input_update();
        mt_update();
        if (bg_ed) blit(bg_ed); else gfx_clear(RGB(20, 24, 34));
        float sx, sy, x, y;
        for (int k = 0; k < NP; k++) {                       /* every named position, faintly */
            ed_world(FPOS[k].xo, FPOS[k].y, &x, &y);
            ed_xy(x, y, &sx, &sy);
            disc_blend_f(sx, sy, 2.4f, WHITE);
        }
        ed_xy(-offsign * 0.3f, BAT_Y, &sx, &sy);               /* batsman, keeper, bowler */
        disc_f(sx, sy, 2.6f, BLACK); disc_f(sx, sy, 2.0f, RGB(250, 250, 250));
        ed_xy(-offsign * 0.3f, -9.0f, &sx, &sy);
        disc_f(sx, sy, 4.6f, BLACK); disc_f(sx, sy, 3.8f, RGB(255, 210, 60));
        text_center((int)sx, (int)sy + 6, "KEEPER", 1, RGB(255, 230, 140));
        ed_xy(0, PITCH_L + 3, &sx, &sy);
        disc_f(sx, sy, 4.6f, BLACK); disc_f(sx, sy, 3.8f, shade565(kit, 0.8f));
        text_center((int)sx, (int)sy + 6, "BOWLER", 1, RGB(210, 220, 235));
        for (int i = 0; i < 9; i++) {
            ed_world(field[i][0], field[i][1], &x, &y);
            ed_xy(x, y, &sx, &sy);
            bool on = i == drag_i;
            if (on) disc_blend_f(sx, sy, 9, RGB(255, 230, 90));
            disc_f(sx, sy, 5.4f, BLACK);
            disc_f(sx, sy, 4.6f, on ? RGB(255, 220, 60) : kit);
            disc_f(sx - 1.4f, sy - 1.4f, 1.5f, shade565(on ? RGB(255, 220, 60) : kit, 1.35f));
            int best = 0;                                    /* the nearest named position */
            float bd = 1e9;
            for (int k = 0; k < NP; k++) {
                float d = hypotf(FPOS[k].xo - field[i][0], FPOS[k].y - field[i][1]);
                if (d < bd) { bd = d; best = k; }
            }
            if (bd < 10) text_center((int)sx, (int)sy + 7, FPOS[best].nm, 1, on ? RGB(255, 240, 150) : WHITE);
        }
        /* side panel */
        text(276, 8, "FIELD EDITOR", 1, RGB(255, 210, 110));
        char b[40];
        snprintf(b, sizeof b, "%.20s", GROUND[m_ground].name);
        text(276, 22, b, 1, WHITE);
        snprintf(b, sizeof b, "%d X %d M", (int)GROUND[m_ground].straight, (int)GROUND[m_ground].square);
        text(276, 32, b, 1, RGB(150, 165, 190));
        int oc = outside_circle();
        snprintf(b, sizeof b, "OUTSIDE CIRCLE %d/%d", oc, limit);
        text(276, 45, b, 1, oc > limit ? RGB(255, 110, 90) : RGB(150, 230, 150));
        int lb = count_leg_behind();
        snprintf(b, sizeof b, "LEG BEHIND SQ %d/2", lb);
        text(276, 70, b, 1, lb > 2 ? RGB(255, 110, 90) : RGB(150, 230, 150));
        btn(274, 52, 118, 16, offsign < 0 ? "RIGHT-HAND BAT" : "LEFT-HAND BAT", RGB(60, 70, 110));
        for (int p = 0; p < FS_N; p++) btn(274, 82 + p * 21, 118, 18, FS_NAME[p], p == FS_CUSTOM && !SV.has_custom ? RGB(50, 50, 60) : RGB(70, 72, 96));
        btn(274, 190, 56, 20, "SAVE", RGB(60, 100, 180));
        btn(336, 190, 56, 20, "DONE", RGB(40, 140, 70));
        text_center(333, 220, "DRAG A FIELDER", 1, RGB(140, 150, 170));
        plat_present();

        if (tap_in(336, 190, 56, 20)) {
            if (field_legalize(limit) && in_match) set_banner("FIELD ADJUSTED TO THE RULES", RGB(255, 220, 120));
            break;
        }
        if (tap_in(274, 190, 56, 20)) {
            for (int i = 0; i < 9; i++) { SV.custom[i][0] = field[i][0]; SV.custom[i][1] = field[i][1]; }
            SV.has_custom = 1;
            save_settings();
            snd_play(600, 1200, 120, 0, 0.4f);
        }
        if (tap_in(274, 52, 118, 16)) { offsign = -offsign; snd_play(700, 700, 30, 0, 0.3f); }
        for (int p = 0; p < FS_N; p++) if (tap_in(274, 82 + p * 21, 118, 18)) { set_preset(p); snd_play(800, 800, 30, 0, 0.3f); }
        int tx, ty;
        if (touch_pos(&tx, &ty) && tx < 266) {
            if (drag_i < 0) {
                float bd = 14;
                for (int i = 0; i < 9; i++) {
                    ed_world(field[i][0], field[i][1], &x, &y);
                    ed_xy(x, y, &sx, &sy);
                    float d = hypotf(sx - tx, sy - ty);
                    if (d < bd) { bd = d; drag_i = i; }
                }
            }
            if (drag_i >= 0) {
                x = (tx - ED_CX) / ED_K;
                y = GROUND_CY + (ty - ED_CY) / ED_K;
                float r = req(x, y), lim = BOUNDARY * 0.93f;
                if (r > lim) { x *= lim / r; y = GROUND_CY + (y - GROUND_CY) * lim / r; }
                if (fabsf(x) < 2.5f && y > -3 && y < PITCH_L + 3) x = x < 0 ? -2.5f : 2.5f;
                float fx, fy;
                world_to_field(x, y, &fx, &fy);
                field[drag_i][0] = fx * offsign; field[drag_i][1] = fy;
            }
        } else drag_i = -1;
    }
    offsign = save_off;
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
        arrow_sel(10, 116, 250, "GROUND", GROUND[SV.ground].name, 0);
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
        if ((d = arrow_hit(10, 26, 180))) { SV.team_user = (SV.team_user + CR_TEAMS + d) % CR_TEAMS; if (SV.team_user == SV.team_cpu) SV.team_user = (SV.team_user + CR_TEAMS + d) % CR_TEAMS; SV.ground = SV.team_user; }
        if ((d = arrow_hit(210, 26, 180))) { SV.team_cpu = (SV.team_cpu + CR_TEAMS + d) % CR_TEAMS; if (SV.team_cpu == SV.team_user) SV.team_cpu = (SV.team_cpu + CR_TEAMS + d) % CR_TEAMS; }
        if ((d = arrow_hit(10, 76, 120))) SV.overs_i = (SV.overs_i + N_OVERS_OPT + d) % N_OVERS_OPT;
        if ((d = arrow_hit(140, 76, 120))) SV.diff = (SV.diff + 3 + d) % 3;
        if ((d = arrow_hit(270, 76, 120))) SV.pitch = (SV.pitch + 3 + d) % 3;
        if ((d = arrow_hit(10, 116, 250))) SV.ground = (SV.ground + CR_TEAMS + d) % CR_TEAMS;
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
        {
            char g[48];
            snprintf(g, sizeof g, "%s, %s", GROUND[m_ground].name, GROUND[m_ground].city);
            text_center(200, 30, g, 1, RGB(170, 200, 230));
        }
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

static void toggle_row(int y, const char *name, const char *desc, bool on, const char *a, const char *b)
{
    text(24, y + 3, name, 1, WHITE);
    text(24, y + 13, desc, 1, RGB(150, 160, 180));
    round_rect(286, y, 90, 22, 11, on ? RGB(40, 120, 230) : RGB(50, 56, 70));
    disc(on ? 365 : 297, y + 11, 8, WHITE);
    text_center(on ? 322 : 340, y + 7, on ? a : b, 1, WHITE);
}
static void settings_screen(void)
{
    while (true) {
        input_update();
        draw_menu_bg();
        rect_dark(10, 8, 380, 224, 120);
        text_center(200, 16, "CRICKET SETTINGS", 2, WHITE);
        toggle_row(44, "RUNNING", "TAP RUN YOURSELF, OR LET THE BATSMEN DECIDE", SV.autorun, "AUTO", "TAP");
        toggle_row(78, "PITCH MARKER", "BLUE CIRCLE WHERE THE BOWLER AIMS AND PITCHES", SV.spot, "ON", "OFF");
        toggle_row(112, "MOVEMENT HINT", "ARROW SHOWING SWING OR TURN OFF THE PITCH", SV.hint, "ON", "OFF");
        toggle_row(146, "BOWLING GUIDE", "DRAW THE BALL'S PATH WHILE YOU AIM", SV.traj, "ON", "OFF");
        round_rect(150, 196, 100, 26, 13, RGB(40, 120, 230));
        text_center(200, 205, "DONE", 1, WHITE);
        plat_present();
        if (tap_in(280, 40, 100, 30)) SV.autorun ^= 1;
        if (tap_in(280, 74, 100, 30)) SV.spot ^= 1;
        if (tap_in(280, 108, 100, 30)) SV.hint ^= 1;
        if (tap_in(280, 142, 100, 30)) SV.traj ^= 1;
        if (tap_in(150, 192, 100, 34)) { save_settings(); return; }
    }
}

static void help_screen(void)
{
    static const char *L[] = {
        "BATTING  (TAP TO START THE BOWLER, OR HE RUNS IN AFTER 2.5S)",
        "  JOYSTICK AIMS, HIT = GROUND, LOFT = AIR, DEF = BLOCK",
        "  PLAY THE LENGTH: DRIVE FULL, PULL/CUT SHORT, DIG OUT YORKERS",
        "  NO LOFTING BOUNCERS STRAIGHT, NO SPIN OVER THE KEEPER",
        "  PERFECT TIMING RACES TO THE ROPE, EARLY = LEG, LATE = OFF",
        "BOWLING",
        "  JOYSTICK: BLUE CIRCLE = WHERE IT PITCHES",
        "  PACE: SWING, CUTTERS, SLOWER, STRAIGHT. SPIN: STOCK BALL,",
        "  DOOSRA / GOOGLY, TOP SPIN, FLIPPER, DRIFTER, ARM BALL",
        "  OVER / ROUND THE WICKET CHANGES THE ANGLE",
        "  BOWL, THEN STOP THE NEEDLE: FASTER IS WILDER, RED = NO BALL",
        "SETTINGS: PITCH SPOT AND MOVEMENT HINT (BATTING AIDS)",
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
    set_ground(SV.ground);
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
        btn(130, 76, 140, 28, "PLAY MATCH", RGB(40, 150, 70));
        btn(130, 108, 140, 24, "FIELD EDITOR", RGB(60, 100, 170));
        btn(130, 136, 140, 24, "SETTINGS", RGB(60, 100, 170));
        btn(130, 164, 140, 24, "HOW TO PLAY", RGB(60, 100, 170));
        btn(130, 198, 140, 26, "EXIT", RGB(160, 50, 50));
        plat_present();
        if (tap_in(130, 136, 140, 24)) settings_screen();
        if (tap_in(130, 76, 140, 28)) {
            if (m_pitch != SV.pitch) { m_pitch = SV.pitch; }
            if (setup_screen()) { m_pitch = SV.pitch; set_ground(SV.ground); build_backgrounds(); play_match(); m_pitch = SV.pitch; build_backgrounds(); }
        }
        if (tap_in(130, 108, 140, 24)) field_editor(false);
        if (tap_in(130, 164, 140, 24)) help_screen();
        if (tap_in(130, 198, 140, 26)) break;
    }
    plat_set_hires(false);
}
