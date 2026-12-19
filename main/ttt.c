/* Tic-Tac-Toe: vs CPU (easy / unbeatable minimax) or two players on one screen. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "gfx.h"

#define GX 110
#define GY 50
#define CS 62

static int8_t s_b[9];          /* 0 empty, 1 X, 2 O */
static uint32_t s_placed[9];
static const int8_t LINES[8][3] = { {0,1,2}, {3,4,5}, {6,7,8}, {0,3,6}, {1,4,7}, {2,5,8}, {0,4,8}, {2,4,6} };

/* 0 none, 1 X, 2 O, 3 draw */
static int winner(const int8_t *b, int *line)
{
    for (int i = 0; i < 8; i++) {
        int a = LINES[i][0];
        if (b[a] && b[a] == b[LINES[i][1]] && b[a] == b[LINES[i][2]]) {
            if (line) *line = i;
            return b[a];
        }
    }
    for (int i = 0; i < 9; i++) if (!b[i]) return 0;
    return 3;
}

static int minimax(int8_t *b, int player, int me, int depth)
{
    int w = winner(b, NULL);
    if (w == me) return 10 - depth;
    if (w == 3) return 0;
    if (w) return depth - 10;
    int best = player == me ? -100 : 100;
    for (int i = 0; i < 9; i++) {
        if (b[i]) continue;
        b[i] = player;
        int s = minimax(b, 3 - player, me, depth + 1);
        b[i] = 0;
        if (player == me ? s > best : s < best) best = s;
    }
    return best;
}

static int cpu_move(int me, bool hard)
{
    int empty[9], n = 0;
    for (int i = 0; i < 9; i++) if (!s_b[i]) empty[n++] = i;
    if (!n) return -1;
    if (!hard && rand() % 100 < 45) return empty[rand() % n];
    int best = -1000, picks[9], np = 0;
    for (int k = 0; k < n; k++) {
        int i = empty[k];
        s_b[i] = me;
        int s = minimax(s_b, 3 - me, me, 0);
        s_b[i] = 0;
        if (s > best) { best = s; np = 0; }
        if (s == best) picks[np++] = i;
    }
    return picks[rand() % np];
}

static void draw_bg(void)
{
    for (int y = 0; y < SCR_H; y++) hspan(y, 0, SCR_W, lerp565(RGB(20, 24, 60), RGB(8, 40, 60), (float)y / SCR_H));
}

static void draw_x(int cx, int cy, float k, uint16_t c)
{
    float r = 20;
    if (k > 0) {
        float a = k < 0.5f ? k * 2 : 1;
        thick_line(cx - r, cy - r, cx - r + 2 * r * a, cy - r + 2 * r * a, 7, c);
    }
    if (k > 0.5f) {
        float a = (k - 0.5f) * 2;
        thick_line(cx + r, cy - r, cx + r - 2 * r * a, cy - r + 2 * r * a, 7, c);
    }
}

static void draw_o(int cx, int cy, float k, uint16_t c, uint16_t bg)
{
    int r = (int)(21 * (k < 1 ? 0.4f + 0.6f * k : 1));
    disc(cx, cy, r, c);
    disc(cx, cy, r - 7, bg);
}

static void button(int x, int y, int w, int h, const char *s, uint16_t c, bool on)
{
    round_rect(x, y, w, h, 6, on ? c : RGB(45, 50, 80));
    rect_outline(x, y, w, h, on ? WHITE : RGB(90, 100, 140));
    text_center(x + w / 2, y + h / 2 - 4, s, 1, WHITE);
}

void ttt_run(void)
{
    bool vs_cpu = true, hard = false;
    int score[4] = { 0 };          /* [1] X, [2] O, [3] draws */
    int starter = 1;
    const uint16_t XC = RGB(255, 90, 90), OC = RGB(90, 200, 255), CELL = RGB(30, 36, 80);

new_game:
    memset(s_b, 0, sizeof s_b);
    int turn = starter, over = 0, wline = -1;
    uint32_t last_move = plat_ms(), over_ms = 0;

    while (true) {
        input_update();
        uint32_t t = plat_ms();
        int tx, ty;

        /* moves */
        bool cpu_turn = vs_cpu && turn == 2;
        if (!over && !cpu_turn && tap(&tx, &ty) && tx >= GX && tx < GX + 3 * CS && ty >= GY && ty < GY + 3 * CS) {
            int i = (ty - GY) / CS * 3 + (tx - GX) / CS;
            if (!s_b[i]) {
                s_b[i] = turn; s_placed[i] = t; last_move = t;
                snd_play(turn == 1 ? 700 : 500, turn == 1 ? 900 : 400, 70, 0, 0.4f);
                turn = 3 - turn;
                over = winner(s_b, &wline);
            }
        }
        if (!over && cpu_turn && t - last_move > 450) {
            int i = cpu_move(2, hard);
            if (i >= 0) {
                s_b[i] = 2; s_placed[i] = t; last_move = t;
                snd_play(500, 400, 70, 0, 0.4f);
                turn = 1;
                over = winner(s_b, &wline);
            }
        }
        if (over && !over_ms) {
            over_ms = t;
            score[over]++;
            if (over == 3) snd_play(300, 200, 300, 0, 0.4f);
            else if (vs_cpu && over == 2) snd_play(400, 120, 500, 0.2f, 0.5f);
            else { snd_play(500, 1000, 150, 0, 0.5f); snd_play(750, 1500, 300, 0, 0.4f); }
        }

        /* draw */
        draw_bg();
        text_center(SCR_W / 2, 10, "TIC TAC TOE", 3, WHITE);
        for (int i = 0; i < 9; i++) {
            int cx = GX + (i % 3) * CS, cy = GY + (i / 3) * CS;
            round_rect(cx + 3, cy + 3, CS - 6, CS - 6, 8, CELL);
            float k = (t - s_placed[i]) / 220.0f;
            if (k > 1) k = 1;
            if (s_b[i] == 1) draw_x(cx + CS / 2, cy + CS / 2, k, XC);
            if (s_b[i] == 2) draw_o(cx + CS / 2, cy + CS / 2, k, OC, CELL);
        }
        if (over && over != 3) {
            const int8_t *L = LINES[wline];
            float k = (t - over_ms) / 300.0f;
            if (k > 1) k = 1;
            float x0 = GX + (L[0] % 3) * CS + CS / 2, y0 = GY + (L[0] / 3) * CS + CS / 2;
            float x1 = GX + (L[2] % 3) * CS + CS / 2, y1 = GY + (L[2] / 3) * CS + CS / 2;
            uint16_t c = ((t / 150) & 1) ? WHITE : RGB(255, 230, 80);
            thick_line(x0, y0, x0 + (x1 - x0) * k, y0 + (y1 - y0) * k, 6, c);
        }

        /* left panel: score and status */
        round_rect(6, 50, 96, 112, 8, RGB(25, 30, 66));
        text_center(54, 58, "SCORE", 1, RGB(200, 200, 230));
        char buf[32];
        sprintf(buf, "X  %d", score[1]); text(20, 78, buf, 2, XC);
        sprintf(buf, "O  %d", score[2]); text(20, 102, buf, 2, OC);
        sprintf(buf, "DRAW %d", score[3]); text(20, 128, buf, 1, RGB(200, 200, 220));
        const char *st;
        uint16_t sc = WHITE;
        if (over == 3) st = "DRAW!";
        else if (over) {
            st = vs_cpu ? (over == 1 ? "YOU WIN!" : "CPU WINS") : (over == 1 ? "X WINS!" : "O WINS!");
            sc = over == 1 ? XC : OC;
        } else if (vs_cpu) st = turn == 1 ? "YOUR TURN" : "CPU...";
        else { st = turn == 1 ? "X TO PLAY" : "O TO PLAY"; sc = turn == 1 ? XC : OC; }
        text_center(54, 176, st, 1, sc);
        if (over) text_center(54, 192, "TAP BOARD", 1, RGB(180, 180, 210));
        if (over) text_center(54, 204, "TO REPLAY", 1, RGB(180, 180, 210));

        /* right panel: options */
        button(306, 50, 88, 28, "VS CPU", RGB(70, 120, 220), vs_cpu);
        button(306, 84, 88, 28, "2 PLAYERS", RGB(70, 120, 220), !vs_cpu);
        if (vs_cpu) {
            button(306, 126, 42, 26, "EASY", RGB(60, 170, 90), !hard);
            button(352, 126, 42, 26, "HARD", RGB(200, 70, 70), hard);
        }
        button(306, 166, 88, 28, "NEW GAME", RGB(200, 150, 40), true);
        button(6, 8, 56, 24, "BACK", RGB(200, 60, 60), true);
        plat_present();

        /* options */
        if (tap_in(6, 8, 56, 24)) return;
        if (tap_in(306, 50, 88, 28) && !vs_cpu) { vs_cpu = true; memset(score, 0, sizeof score); goto new_game; }
        if (tap_in(306, 84, 88, 28) && vs_cpu) { vs_cpu = false; memset(score, 0, sizeof score); goto new_game; }
        if (vs_cpu && tap_in(306, 126, 42, 26)) { hard = false; memset(score, 0, sizeof score); goto new_game; }
        if (vs_cpu && tap_in(352, 126, 42, 26)) { hard = true; memset(score, 0, sizeof score); goto new_game; }
        if (tap_in(306, 166, 88, 28)) { starter = 3 - starter; goto new_game; }
        if (over && t - over_ms > 500 && tap_in(GX, GY, 3 * CS, 3 * CS)) { starter = 3 - starter; goto new_game; }
    }
}
