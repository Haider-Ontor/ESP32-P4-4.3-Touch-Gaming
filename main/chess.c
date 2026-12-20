/* CHESS - full rules (castling, en passant, promotion, mate/stalemate, 50-move and bare-kings draws)
 * against a built-in alpha-beta engine with six strength levels. The Elo figures are rough targets
 * set by search depth, randomness and occasional blunders, not measured ratings.
 * Drawn at the panel's native 800x480; pieces are drawn in code. */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "esp_random.h"
#include "gfx.h"
#include "chess_pieces.h"

/* ---------------- board: 10x12 mailbox ---------------- */
enum { EMPTY = 0, P = 1, N, B, R, Q, K, OFF = 7 };
#define SQ(f, r) (21 + (r) * 10 + (f))
#define FILE_OF(s) ((s) % 10 - 1)
#define RANK_OF(s) ((s) / 10 - 2)
typedef struct { uint8_t from, to, promo, flag; } move_t;     /* flag: 1 ep, 2 castle, 4 double push */
typedef struct { move_t m; int8_t capt; uint8_t castle, ep, half; } undo_t;

static int8_t bd[120];
static int side;                /* 1 white, -1 black to move */
static uint8_t castle;          /* 1 WK, 2 WQ, 4 BK, 8 BQ */
static uint8_t ep;              /* en-passant target square, 0 none */
static uint8_t half;            /* half-move clock */
static int ksq[2];              /* [0] white king, [1] black king */
static undo_t hist[512];
static int hn;

static const int ND[8] = { -21, -19, -12, -8, 8, 12, 19, 21 };
static const int KD[8] = { -11, -10, -9, -1, 1, 9, 10, 11 };
static const int BDIR[4] = { -11, -9, 9, 11 };
static const int RDIR[4] = { -10, -1, 1, 10 };

static void board_reset(void)
{
    static const int8_t back[8] = { R, N, B, Q, K, B, N, R };
    for (int i = 0; i < 120; i++) bd[i] = OFF;
    for (int r = 0; r < 8; r++) for (int f = 0; f < 8; f++) bd[SQ(f, r)] = EMPTY;
    for (int f = 0; f < 8; f++) {
        bd[SQ(f, 0)] = back[f]; bd[SQ(f, 1)] = P;
        bd[SQ(f, 7)] = -back[f]; bd[SQ(f, 6)] = -P;
    }
    side = 1; castle = 15; ep = 0; half = 0; hn = 0;
    ksq[0] = SQ(4, 0); ksq[1] = SQ(4, 7);
}

static bool attacked(int s, int by)            /* is square s attacked by side 'by' */
{
    int pd = by > 0 ? -10 : 10;                /* pawns attack from behind */
    if (bd[s + pd - 1] == by * P || bd[s + pd + 1] == by * P) return true;
    for (int i = 0; i < 8; i++) if (bd[s + ND[i]] == by * N) return true;
    for (int i = 0; i < 8; i++) if (bd[s + KD[i]] == by * K) return true;
    for (int i = 0; i < 4; i++) {
        for (int t = s + BDIR[i]; bd[t] != OFF; t += BDIR[i]) {
            if (bd[t] == EMPTY) continue;
            if (bd[t] == by * B || bd[t] == by * Q) return true;
            break;
        }
        for (int t = s + RDIR[i]; bd[t] != OFF; t += RDIR[i]) {
            if (bd[t] == EMPTY) continue;
            if (bd[t] == by * R || bd[t] == by * Q) return true;
            break;
        }
    }
    return false;
}
static bool in_check(int sd) { return attacked(ksq[sd > 0 ? 0 : 1], -sd); }

static int gen(move_t *ml, bool caps_only)     /* pseudo-legal moves for 'side' */
{
    int n = 0, sd = side;
    for (int r = 0; r < 8; r++) for (int f = 0; f < 8; f++) {
        int s = SQ(f, r), pc = bd[s] * sd;
        if (pc <= 0 || pc == OFF) continue;
        if (pc == P) {
            int fw = sd * 10, last = sd > 0 ? 7 : 0, start = sd > 0 ? 1 : 6;
            int t = s + fw;
            if (bd[t] == EMPTY) {
                if (RANK_OF(t) == last) { for (int pr = Q; pr >= N; pr--) ml[n++] = (move_t){ s, t, pr, 0 }; }
                else if (!caps_only) {
                    ml[n++] = (move_t){ s, t, 0, 0 };
                    if (RANK_OF(s) == start && bd[t + fw] == EMPTY) ml[n++] = (move_t){ s, t + fw, 0, 4 };
                }
            }
            for (int d = -1; d <= 1; d += 2) {
                int c = s + fw + d;
                if (bd[c] != OFF && bd[c] != EMPTY && bd[c] * sd < 0) {
                    if (RANK_OF(c) == last) { for (int pr = Q; pr >= N; pr--) ml[n++] = (move_t){ s, c, pr, 0 }; }
                    else ml[n++] = (move_t){ s, c, 0, 0 };
                } else if (c == ep && ep) ml[n++] = (move_t){ s, c, 0, 1 };
            }
            continue;
        }
        if (pc == N || pc == K) {
            const int *D = pc == N ? ND : KD;
            for (int i = 0; i < 8; i++) {
                int t = s + D[i];
                if (bd[t] == OFF || bd[t] * sd > 0) continue;
                if (caps_only && bd[t] == EMPTY) continue;
                ml[n++] = (move_t){ s, t, 0, 0 };
            }
            if (pc == K && !caps_only) {
                int kb = sd > 0 ? 1 : 4, qb = sd > 0 ? 2 : 8, r0 = sd > 0 ? 0 : 7;
                if (s == SQ(4, r0) && !attacked(s, -sd)) {
                    if ((castle & kb) && bd[s + 1] == EMPTY && bd[s + 2] == EMPTY && bd[s + 3] == sd * R &&
                        !attacked(s + 1, -sd) && !attacked(s + 2, -sd)) ml[n++] = (move_t){ s, s + 2, 0, 2 };
                    if ((castle & qb) && bd[s - 1] == EMPTY && bd[s - 2] == EMPTY && bd[s - 3] == EMPTY && bd[s - 4] == sd * R &&
                        !attacked(s - 1, -sd) && !attacked(s - 2, -sd)) ml[n++] = (move_t){ s, s - 2, 0, 2 };
                }
            }
            continue;
        }
        const int *D = pc == B ? BDIR : RDIR;
        int nd = pc == Q ? 8 : 4;
        for (int i = 0; i < nd; i++) {
            int d = pc == Q ? KD[i] : D[i];
            for (int t = s + d; bd[t] != OFF; t += d) {
                if (bd[t] * sd > 0) break;
                if (bd[t] == EMPTY) { if (!caps_only) ml[n++] = (move_t){ s, t, 0, 0 }; continue; }
                ml[n++] = (move_t){ s, t, 0, 0 };
                break;
            }
        }
    }
    return n;
}

static const uint8_t CASTLE_MASK_SQ[4] = { SQ(7, 0), SQ(0, 0), SQ(7, 7), SQ(0, 7) };
static void make(move_t m)
{
    undo_t *u = &hist[hn++];
    u->m = m; u->castle = castle; u->ep = ep; u->half = half;
    int pc = bd[m.from];
    int capt = bd[m.to];
    if (m.flag & 1) { capt = bd[m.to - side * 10]; bd[m.to - side * 10] = EMPTY; }
    u->capt = (int8_t)capt;
    bd[m.to] = m.promo ? side * m.promo : pc;
    bd[m.from] = EMPTY;
    if (m.flag & 2) {                                   /* castle: move the rook too */
        if (m.to > m.from) { bd[m.from + 1] = bd[m.from + 3]; bd[m.from + 3] = EMPTY; }
        else { bd[m.from - 1] = bd[m.from - 4]; bd[m.from - 4] = EMPTY; }
    }
    if (pc * side == K) ksq[side > 0 ? 0 : 1] = m.to;
    if (pc * side == K) castle &= side > 0 ? ~3 : ~12;
    for (int i = 0; i < 4; i++) if (m.from == CASTLE_MASK_SQ[i] || m.to == CASTLE_MASK_SQ[i]) castle &= ~(1 << i);
    ep = (m.flag & 4) ? (uint8_t)(m.from + side * 10) : 0;
    half = (pc * side == P || capt) ? 0 : half + 1;
    side = -side;
}
static void unmake(void)
{
    undo_t *u = &hist[--hn];
    move_t m = u->m;
    side = -side;
    int pc = bd[m.to];
    if (m.promo) pc = side * P;
    bd[m.from] = pc;
    if (m.flag & 1) { bd[m.to] = EMPTY; bd[m.to - side * 10] = u->capt; }
    else bd[m.to] = u->capt;
    if (m.flag & 2) {
        if (m.to > m.from) { bd[m.from + 3] = bd[m.from + 1]; bd[m.from + 1] = EMPTY; }
        else { bd[m.from - 4] = bd[m.from - 1]; bd[m.from - 1] = EMPTY; }
    }
    if (pc * side == K) ksq[side > 0 ? 0 : 1] = m.from;
    castle = u->castle; ep = u->ep; half = u->half;
}
static int legal_moves(move_t *out)
{
    move_t ml[256];
    int n = gen(ml, false), k = 0;
    for (int i = 0; i < n; i++) {
        make(ml[i]);
        if (!in_check(-side)) out[k++] = ml[i];
        unmake();
    }
    return k;
}
static bool bare_kings(void)
{
    int minor = 0;
    for (int r = 0; r < 8; r++) for (int f = 0; f < 8; f++) {
        int p = abs(bd[SQ(f, r)]);
        if (p == P || p == R || p == Q) return false;
        if (p == N || p == B) minor++;
    }
    return minor <= 1;
}

/* ---------------- evaluation ---------------- */
static const int VAL[7] = { 0, 100, 320, 330, 500, 900, 0 };
static const int8_t PST[7][64] = {   /* white's view, a1 = index 0 */
    { 0 },
    { 0, 0, 0, 0, 0, 0, 0, 0,  5, 10, 10, -20, -20, 10, 10, 5,  5, -5, -10, 0, 0, -10, -5, 5,  0, 0, 0, 20, 20, 0, 0, 0,
      5, 5, 10, 25, 25, 10, 5, 5,  10, 10, 20, 30, 30, 20, 10, 10,  50, 50, 50, 50, 50, 50, 50, 50,  0, 0, 0, 0, 0, 0, 0, 0 },
    { -50, -40, -30, -30, -30, -30, -40, -50,  -40, -20, 0, 5, 5, 0, -20, -40,  -30, 5, 10, 15, 15, 10, 5, -30,
      -30, 0, 15, 20, 20, 15, 0, -30,  -30, 5, 15, 20, 20, 15, 5, -30,  -30, 0, 10, 15, 15, 10, 0, -30,
      -40, -20, 0, 0, 0, 0, -20, -40,  -50, -40, -30, -30, -30, -30, -40, -50 },
    { -20, -10, -10, -10, -10, -10, -10, -20,  -10, 5, 0, 0, 0, 0, 5, -10,  -10, 10, 10, 10, 10, 10, 10, -10,
      -10, 0, 10, 10, 10, 10, 0, -10,  -10, 5, 5, 10, 10, 5, 5, -10,  -10, 0, 5, 10, 10, 5, 0, -10,
      -10, 0, 0, 0, 0, 0, 0, -10,  -20, -10, -10, -10, -10, -10, -10, -20 },
    { 0, 0, 0, 5, 5, 0, 0, 0,  -5, 0, 0, 0, 0, 0, 0, -5,  -5, 0, 0, 0, 0, 0, 0, -5,  -5, 0, 0, 0, 0, 0, 0, -5,
      -5, 0, 0, 0, 0, 0, 0, -5,  -5, 0, 0, 0, 0, 0, 0, -5,  5, 10, 10, 10, 10, 10, 10, 5,  0, 0, 0, 0, 0, 0, 0, 0 },
    { -20, -10, -10, -5, -5, -10, -10, -20,  -10, 0, 5, 0, 0, 0, 0, -10,  -10, 5, 5, 5, 5, 5, 0, -10,
      0, 0, 5, 5, 5, 5, 0, -5,  -5, 0, 5, 5, 5, 5, 0, -5,  -10, 0, 5, 5, 5, 5, 0, -10,
      -10, 0, 0, 0, 0, 0, 0, -10,  -20, -10, -10, -5, -5, -10, -10, -20 },
    { 20, 30, 10, 0, 0, 10, 30, 20,  20, 20, 0, 0, 0, 0, 20, 20,  -10, -20, -20, -20, -20, -20, -20, -10,
      -20, -30, -30, -40, -40, -30, -30, -20,  -30, -40, -40, -50, -50, -40, -40, -30,  -30, -40, -40, -50, -50, -40, -40, -30,
      -30, -40, -40, -50, -50, -40, -40, -30,  -30, -40, -40, -50, -50, -40, -40, -30 },
};
static int evaluate(void)                       /* from the side to move */
{
    int sc = 0, mat = 0;
    for (int r = 0; r < 8; r++) for (int f = 0; f < 8; f++) {
        int p = bd[SQ(f, r)];
        if (!p) continue;
        int a = abs(p);
        int idx = p > 0 ? r * 8 + f : (7 - r) * 8 + f;
        int v = VAL[a] + PST[a][idx];
        if (a != K && a != P) mat += VAL[a];
        sc += p > 0 ? v : -v;
    }
    /* endgame: bring the kings to the centre */
    if (mat < 2600) {
        for (int c = 0; c < 2; c++) {
            int s = ksq[c], f = FILE_OF(s), r = RANK_OF(s);
            int centre = 14 - (abs(2 * f - 7) + abs(2 * r - 7));
            sc += (c == 0 ? 1 : -1) * centre * 3;
        }
    }
    return sc * side;
}

/* ---------------- search ---------------- */
#define INF 30000
#define MATE 29000
static uint32_t nodes, deadline;
static bool stop;
static int mv_score(move_t m)
{
    int v = bd[m.to] ? 10 * VAL[abs(bd[m.to])] - VAL[abs(bd[m.from])] + 10000 : 0;
    if (m.promo) v += 9000;
    return v;
}
static void order(move_t *ml, int n)
{
    int sc[256];
    for (int i = 0; i < n; i++) sc[i] = mv_score(ml[i]);
    for (int i = 1; i < n; i++) {
        move_t m = ml[i]; int s = sc[i], j = i - 1;
        while (j >= 0 && sc[j] < s) { ml[j + 1] = ml[j]; sc[j + 1] = sc[j]; j--; }
        ml[j + 1] = m; sc[j + 1] = s;
    }
}
static int qsearch(int alpha, int beta, int qd)
{
    if ((++nodes & 1023) == 0 && plat_ms() > deadline) stop = true;
    int stand = evaluate();
    if (stand >= beta) return stand;
    if (stand > alpha) alpha = stand;
    if (qd > 6) return stand;
    move_t ml[256];
    int n = gen(ml, true);
    order(ml, n);
    for (int i = 0; i < n && !stop; i++) {
        make(ml[i]);
        if (in_check(-side)) { unmake(); continue; }
        int v = -qsearch(-beta, -alpha, qd + 1);
        unmake();
        if (v >= beta) return v;
        if (v > alpha) alpha = v;
    }
    return alpha;
}
static int search(int depth, int alpha, int beta, int ply)
{
    if (half >= 100) return 0;
    bool chk = in_check(side);
    if (chk) depth++;
    if (depth <= 0) return qsearch(alpha, beta, 0);
    if ((++nodes & 1023) == 0 && plat_ms() > deadline) stop = true;
    move_t ml[256];
    int n = gen(ml, false);
    order(ml, n);
    int legal = 0, best = -INF;
    for (int i = 0; i < n && !stop; i++) {
        make(ml[i]);
        if (in_check(-side)) { unmake(); continue; }
        legal++;
        int v = -search(depth - 1, -beta, -alpha, ply + 1);
        unmake();
        if (v > best) best = v;
        if (v > alpha) alpha = v;
        if (alpha >= beta) break;
    }
    if (!legal) return chk ? -MATE + ply : 0;
    return best;
}

/* levels: depth, root noise (centipawns), chance of a random move, think-time cap */
typedef struct { const char *name, *elo; int depth, noise, blunder, ms; } level_t;
static const level_t LV[6] = {
    { "EASY", "~200", 1, 400, 45, 400 },
    { "MEDIUM", "500-700", 1, 160, 15, 600 },
    { "HARD", "700-1200", 2, 70, 6, 1200 },
    { "HARDCORE", "1200-1500", 3, 25, 2, 2000 },
    { "PRO", "1500-2000", 4, 8, 0, 3000 },
    { "MASTER", "2000+", 7, 0, 0, 4500 },
};
static int rnd(int n) { return n > 0 ? (int)(esp_random() % (uint32_t)n) : 0; }

static move_t engine_move(int lvl)
{
    const level_t *L = &LV[lvl];
    move_t ml[256];
    int n = legal_moves(ml);
    if (n == 1) return ml[0];
    if (rnd(100) < L->blunder) return ml[rnd(n)];
    order(ml, n);
    deadline = plat_ms() + L->ms;
    stop = false; nodes = 0;
    int score[256];
    move_t best = ml[0];
    for (int d = 1; d <= L->depth; d++) {
        int alpha = -INF, bi = -1, bv = -INF;
        for (int i = 0; i < n; i++) {
            make(ml[i]);
            /* with noise, every root move needs its exact score; without, a normal window */
            int v = L->noise ? -search(d - 1, -INF, INF, 1) : -search(d - 1, -INF, -alpha, 1);
            unmake();
            if (stop) break;
            score[i] = v + (L->noise ? rnd(2 * L->noise + 1) - L->noise : 0);
            if (score[i] > bv) { bv = score[i]; bi = i; }
            if (v > alpha) alpha = v;
        }
        if (stop && d > 1) break;
        if (bi >= 0) {
            best = ml[bi];
            move_t t = ml[bi]; memmove(&ml[1], &ml[0], bi * sizeof(move_t)); ml[0] = t;   /* best first next time */
        }
        if (bv > MATE - 100) break;
    }
    return best;
}

/* ---------------- drawing ---------------- */
#define BX 8
#define BY 8
#define SQS 28
static int flip;                                /* 1 = black at the bottom */
static void sq_xy(int s, float *x, float *y)
{
    int f = FILE_OF(s), r = RANK_OF(s);
    if (flip) { f = 7 - f; r = 7 - r; }
    *x = BX + f * SQS; *y = BY + (7 - r) * SQS;
}
static int xy_sq(int x, int y)
{
    if (x < BX || y < BY || x >= BX + 8 * SQS || y >= BY + 8 * SQS) return -1;
    int f = (x - BX) / SQS, r = 7 - (y - BY) / SQS;
    if (flip) { f = 7 - f; r = 7 - r; }
    return SQ(f, r);
}

/* pieces: anti-aliased sprites made by tools/gen_chess_pieces.py */
static void sprite_at(const uint16_t *col, const uint8_t *alpha, int n, int nx, int ny)
{
    for (int j = 0; j < n; j++) {
        int y = ny + j;
        if ((unsigned)y >= (unsigned)g_gh) continue;
        uint16_t *row = g_scr + y * g_gw;
        const uint16_t *cr = col + j * n;
        const uint8_t *ar = alpha + j * n;
        for (int i = 0; i < n; i++) {
            int a = ar[i], x = nx + i;
            if (!a || (unsigned)x >= (unsigned)g_gw) continue;
            if (a > 250) { row[x] = cr[i]; continue; }
            uint16_t d = row[x], c = cr[i];
            int r = ((d >> 11) * (256 - a) + (c >> 11) * a) >> 8;
            int g = (((d >> 5) & 63) * (256 - a) + ((c >> 5) & 63) * a) >> 8;
            int bl = ((d & 31) * (256 - a) + (c & 31) * a) >> 8;
            row[x] = (uint16_t)((r << 11) | (g << 5) | bl);
        }
    }
}
/* x, y: top-left in logical pixels; big = one board square, else half size */
static void draw_piece(int pc, float x, float y, bool big)
{
    int c = pc > 0 ? 0 : 1, p = abs(pc) - 1;
    if (p < 0 || p > 5) return;
    if (big) sprite_at(CP_BIG_C[c][p], CP_BIG_A[c][p], CP_BIG, (int)(x * g_gs), (int)(y * g_gs));
    else sprite_at(CP_SMALL_C[c][p], CP_SMALL_A[c][p], CP_SMALL, (int)(x * g_gs), (int)(y * g_gs));
}

/* ---------------- game state for the UI ---------------- */
typedef struct { uint8_t ver, level, color; } csave_t;
static csave_t CS;
static int user_side, sel = -1, last_from, last_to, result;     /* result: 0 playing, 1 white wins, -1 black wins, 2 draw */
static const char *result_why;
static move_t lm[256];
static int nlm;
static char captured_w[16], captured_b[16];
static int ncw, ncb;

static void refresh(void)
{
    nlm = legal_moves(lm);
    result = 0;
    if (!nlm) { result = in_check(side) ? -side : 2; result_why = in_check(side) ? "CHECKMATE" : "STALEMATE"; }
    else if (half >= 100) { result = 2; result_why = "50-MOVE RULE"; }
    else if (bare_kings()) { result = 2; result_why = "NOT ENOUGH MATERIAL"; }
    else if (hn >= 440) { result = 2; result_why = "MOVE LIMIT"; }     /* history buffer: 220 moves each */
}
static int anim_from, anim_to;
static uint32_t anim_t0;
#define ANIM_MS 150
static void do_move(move_t m)
{
    anim_from = m.from; anim_to = m.to; anim_t0 = plat_ms();
    int capt = (m.flag & 1) ? -side * P : bd[m.to];
    if (capt) { if (capt > 0) captured_w[ncw++] = (char)capt; else captured_b[ncb++] = (char)-capt; }
    make(m);
    last_from = m.from; last_to = m.to;
    snd_play(capt ? 300 : 500, capt ? 180 : 420, capt ? 90 : 45, 0.6f, 0.45f);
    refresh();
    if (!result && in_check(side)) snd_play(900, 1200, 120, 0, 0.4f);
    if (result) snd_play(result == 2 ? 500 : 700, result == 2 ? 400 : 1400, 400, 0, 0.5f);
}

#define SQ_LIGHT RGB(235, 236, 208)
#define SQ_DARK  RGB(119, 149, 86)
static void draw_board(void)
{
    gfx_clear(RGB(48, 46, 43));
    for (int r = 0; r < 8; r++) for (int f = 0; f < 8; f++) {
        int s = SQ(f, r);
        float x, y;
        sq_xy(s, &x, &y);
        bool light = (f + r) & 1;
        uint16_t c = light ? SQ_LIGHT : SQ_DARK;
        if (s == last_from || s == last_to || s == sel) c = light ? RGB(246, 246, 130) : RGB(186, 202, 68);
        rect((int)x, (int)y, SQS, SQS, c);
        if (abs(bd[s]) == K && bd[s] * side > 0 && in_check(side)) {   /* red glow under a king in check */
            for (int k = 0; k < 6; k++) disc_f(x + 14, y + 14, 14 - k * 2, lerp565(c, RGB(230, 30, 20), 0.25f + k * 0.13f));
        }
    }
    /* coordinates, in the opposite square colour like a real board */
    for (int i = 0; i < 8; i++) {
        char t[2] = { 0, 0 };
        t[0] = (char)('a' + (flip ? 7 - i : i)) - 32;
        text(BX + i * SQS + SQS - 6, BY + 8 * SQS - 8, t, 1, (i & 1) ? SQ_LIGHT : SQ_DARK);
        t[0] = (char)('1' + (flip ? i : 7 - i));
        text(BX + 1, BY + i * SQS + 1, t, 1, (i & 1) ? SQ_LIGHT : SQ_DARK);
    }
    float ak = (plat_ms() - anim_t0) / (float)ANIM_MS;
    bool anim = ak < 1 && anim_to && bd[anim_to];
    for (int r = 0; r < 8; r++) for (int f = 0; f < 8; f++) {
        int s = SQ(f, r);
        if (!bd[s] || (anim && s == anim_to)) continue;
        float x, y;
        sq_xy(s, &x, &y);
        draw_piece(bd[s], x, y, true);
    }
    /* legal targets of the selected piece: soft dots, rings round captures */
    if (sel >= 0)
        for (int i = 0; i < nlm; i++) if (lm[i].from == sel) {
            float x, y;
            sq_xy(lm[i].to, &x, &y);
            bool light = (FILE_OF(lm[i].to) + RANK_OF(lm[i].to)) & 1;
            uint16_t dc = lerp565(light ? SQ_LIGHT : SQ_DARK, BLACK, 0.16f);
            if (bd[lm[i].to]) {
                for (int k = 0; k < 4; k++) ring((int)x + 14, (int)y + 14, 13 - k, dc);
            } else disc_f(x + 14, y + 14, 4.6f, dc);
        }
    if (anim) {                                   /* the moving piece slides over the others */
        float x0, y0, x1, y1;
        sq_xy(anim_from, &x0, &y0);
        sq_xy(anim_to, &x1, &y1);
        float e = 1 - (1 - ak) * (1 - ak);
        draw_piece(bd[anim_to], x0 + (x1 - x0) * e, y0 + (y1 - y0) * e, true);
    }
}
static void draw_panel(int lvl, bool thinking)
{
    int x = 244;
    text(x, 10, "CHESS", 2, WHITE);
    char b[48];
    snprintf(b, sizeof b, "VS CPU  %s", LV[lvl].name);
    text(x, 30, b, 1, RGB(255, 210, 100));
    snprintf(b, sizeof b, "ABOUT %s ELO", LV[lvl].elo);
    text(x, 40, b, 1, RGB(150, 160, 180));
    rect(x, 52, 148, 1, RGB(60, 66, 80));
    const char *st;
    if (result) st = result == 2 ? "DRAW" : result == user_side ? "YOU WIN!" : "CPU WINS";
    else if (thinking) st = "CPU THINKING...";
    else st = side == user_side ? (in_check(side) ? "CHECK! YOUR MOVE" : "YOUR MOVE") : "CPU TO MOVE";
    text(x, 60, st, 1, result ? RGB(255, 220, 90) : WHITE);
    if (result) text(x, 72, result_why, 1, RGB(170, 180, 200));
    /* captured pieces */
    for (int i = 0; i < ncb; i++) draw_piece(-captured_b[i], x + (i % 10) * 10, 82 + (i / 10) * 15, false);
    for (int i = 0; i < ncw; i++) draw_piece(captured_w[i], x + (i % 10) * 10, 116 + (i / 10) * 15, false);
    static const char *BT[4] = { "NEW", "UNDO", "FLIP", "BACK" };
    for (int i = 0; i < 4; i++) {
        int bx = x + (i & 1) * 76, by = 170 + (i >> 1) * 32;
        round_rect(bx, by, 70, 26, 13, i == 3 ? RGB(170, 60, 60) : RGB(50, 64, 92));
        text_center(bx + 35, by + 9, BT[i], 1, WHITE);
    }
}

static int promo_choice(int sd)
{
    static const int PR_[4] = { Q, R, B, N };
    while (true) {
        input_update();
        rect_dark(40, 80, 160, 70, 200);
        text_center(120, 86, "PROMOTE TO", 1, WHITE);
        for (int i = 0; i < 4; i++) {
            rect(48 + i * 37, 100, 32, 34, (i & 1) ? SQ_DARK : SQ_LIGHT);
            draw_piece(sd * PR_[i], 50 + i * 37, 103, true);
        }
        plat_present();
        for (int i = 0; i < 4; i++) if (tap_in(48 + i * 37, 100, 32, 34)) return PR_[i];
    }
}

static int setup_menu(void)    /* returns -1 back, else 0 */
{
    while (true) {
        input_update();
        gfx_clear(RGB(22, 26, 34));
        for (int r = 0; r < 8; r++) for (int f = 0; f < 8; f++)
            rect(f * 50, r * 30, 50, 30, ((f + r) & 1) ? RGB(30, 34, 44) : RGB(26, 30, 40));
        draw_piece(K, 14, 6, true);
        draw_piece(-Q, 358, 6, true);
        text_center(200, 12, "CHESS", 3, WHITE);
        text_center(200, 40, "CHOOSE YOUR OPPONENT", 1, RGB(170, 180, 200));
        for (int i = 0; i < 6; i++) {
            int x = 40 + (i % 3) * 110, y = 56 + (i / 3) * 52;
            bool on = CS.level == i;
            round_rect(x, y, 100, 44, 10, on ? RGB(60, 130, 230) : RGB(44, 50, 66));
            text_center(x + 50, y + 10, LV[i].name, 1, WHITE);
            char b[24];
            snprintf(b, sizeof b, "%s ELO", LV[i].elo);
            text_center(x + 50, y + 26, b, 1, on ? WHITE : RGB(160, 170, 190));
            if (tap_in(x, y, 100, 44)) { CS.level = (uint8_t)i; snd_play(700, 700, 40, 0, 0.3f); }
        }
        static const char *COL[3] = { "WHITE", "BLACK", "RANDOM" };
        text_center(200, 166, "PLAY AS", 1, RGB(170, 180, 200));
        for (int i = 0; i < 3; i++) {
            int x = 70 + i * 90;
            round_rect(x, 178, 80, 22, 11, CS.color == i ? RGB(60, 130, 230) : RGB(44, 50, 66));
            text_center(x + 40, 185, COL[i], 1, WHITE);
            if (tap_in(x, 176, 80, 26)) CS.color = (uint8_t)i;
        }
        round_rect(10, 208, 80, 26, 13, RGB(170, 60, 60));
        text_center(50, 217, "BACK", 1, WHITE);
        round_rect(290, 208, 100, 26, 13, RGB(40, 150, 80));
        text_center(340, 217, "PLAY", 1, WHITE);
        plat_present();
        if (tap_in(0, 204, 100, 36)) return -1;
        if (tap_in(284, 204, 116, 36)) { plat_save("chess", &CS, sizeof CS); return 0; }
    }
}

static void new_game(void)
{
    board_reset();
    user_side = CS.color == 0 ? 1 : CS.color == 1 ? -1 : (rnd(2) ? 1 : -1);
    flip = user_side < 0;
    sel = -1; last_from = last_to = 0; ncw = ncb = 0;
    refresh();
}

void chess_run(void)
{
    if (!plat_load("chess", &CS, sizeof CS) || CS.ver != 1) { memset(&CS, 0, sizeof CS); CS.ver = 1; CS.level = 1; }
    if (CS.level > 5) CS.level = 1;
    plat_set_hires(true);
    while (setup_menu() == 0) {
        new_game();
        bool quit = false;
        uint32_t cpu_at = 0;
        while (!quit) {
            input_update();
            bool cpu_turn = !result && side != user_side;
            if (cpu_turn && !cpu_at) cpu_at = plat_ms() + 350;
            draw_board();
            draw_panel(CS.level, cpu_turn);
            plat_present();
            if (cpu_turn && plat_ms() >= cpu_at) {
                move_t m = engine_move(CS.level);
                do_move(m);
                cpu_at = 0;
                continue;
            }
            int x, y;
            if (!tap(&x, &y)) continue;
            if (x >= 244 && y >= 166) {
                int i = (x - 244) / 76 + ((y - 166) / 32) * 2;
                if (i > 3) i = 3;
                if (i == 0) { new_game(); cpu_at = 0; }
                else if (i == 1) {                          /* undo back to the user's last move */
                    if (hn > 0) { unmake(); while (hn > 0 && side != user_side) unmake(); }
                    ncw = ncb = 0;                          /* rebuild the captured lists */
                    int cnt[7] = { 0, 8, 2, 2, 2, 1, 1 };
                    for (int c = -1; c <= 1; c += 2) {
                        int have[7] = { 0 };
                        for (int r = 0; r < 8; r++) for (int f = 0; f < 8; f++) { int p = bd[SQ(f, r)]; if (p * c > 0) have[abs(p)]++; }
                        for (int p = P; p <= Q; p++) for (int q = have[p]; q < cnt[p]; q++) {
                            if (c > 0) captured_w[ncw++] = (char)p; else captured_b[ncb++] = (char)p;
                        }
                    }
                    sel = -1; last_from = last_to = 0; cpu_at = 0;
                    refresh();
                }
                else if (i == 2) flip ^= 1;
                else quit = true;
                continue;
            }
            if (result || side != user_side) continue;
            int s = xy_sq(x, y);
            if (s < 0) { sel = -1; continue; }
            if (sel >= 0) {
                move_t pick[4]; int np = 0;
                for (int i = 0; i < nlm; i++) if (lm[i].from == sel && lm[i].to == s) pick[np++] = lm[i];
                if (np) {
                    move_t m = pick[0];
                    if (np > 1) { int pr = promo_choice(side); for (int i = 0; i < np; i++) if (pick[i].promo == pr) m = pick[i]; }
                    sel = -1;
                    do_move(m);
                    continue;
                }
            }
            sel = (bd[s] * side > 0) ? s : -1;
        }
    }
    plat_set_hires(false);
}
