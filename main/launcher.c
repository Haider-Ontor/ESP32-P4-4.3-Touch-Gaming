/* Desktop launcher: wallpaper, app icons, settings. */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "gfx.h"

void td_run(void);   /* td.c - returns when the player goes back to the desktop */
void td_selftest(bool full);   /* td.c - serial "X" / "XF" self-test */
void ttt_run(void);  /* ttt.c */
void fighter_run(void); /* fighter.c */
void cricket_run(void); /* cricket.c */
void chess_run(void);   /* chess.c */
void shooter_run(void); /* shooter.c */
void jungle_run(void);  /* jungle.c */

#define ICON 64

/* ---------------- Icons ---------------- */
static void icon_frame(int x, int y, uint16_t top, uint16_t bot)
{
    round_rect(x + 2, y + 3, ICON, ICON, 12, RGB(10, 10, 20));          /* drop shadow */
    for (int j = 0; j < ICON; j++) {
        int dy = j < 12 ? 12 - j : (j >= ICON - 12 ? j - (ICON - 13) : 0);
        int inset = dy ? 12 - (int)sqrtf((float)(144 - dy * dy)) : 0;
        hspan(y + j, x + inset, x + ICON - inset, lerp565(top, bot, (float)j / ICON));
    }
}

static void icon_fight(int x, int y, uint32_t t)
{
    icon_frame(x, y, RGB(200, 70, 30), RGB(70, 10, 30));
    disc(x + 32, y + 24, 16, RGB(255, 190, 60));                 /* sun */
    rect(x + 4, y + 50, 56, 3, RGB(40, 10, 20));                  /* ground */
    float k = 0.5f + 0.5f * sinf(t * 0.006f);
    /* left fighter: white gi, punching */
    int lx = x + 18, ly = y + 50;
    thick_line(lx, ly, lx + 3, ly - 12, 3, WHITE);
    thick_line(lx + 6, ly, lx + 3, ly - 12, 3, WHITE);
    thick_line(lx + 3, ly - 12, lx + 4, ly - 26, 5, WHITE);
    disc(lx + 5, ly - 30, 4, RGB(240, 190, 150));
    rect(lx + 1, ly - 32, 8, 2, RGB(220, 30, 30));
    thick_line(lx + 4, ly - 24, lx + 12 + (int)(6 * k), ly - 24, 3, WHITE);
    disc(lx + 13 + (int)(6 * k), ly - 24, 2, RGB(240, 190, 150));
    /* right fighter: dark gi, high kick */
    int rx = x + 46, ry = y + 50;
    thick_line(rx, ry, rx - 1, ry - 12, 3, RGB(30, 30, 35));
    thick_line(rx - 1, ry - 12, rx - 12, ry - 18 - (int)(4 * k), 3, RGB(30, 30, 35));
    thick_line(rx - 1, ry - 12, rx + 1, ry - 26, 5, RGB(30, 30, 35));
    disc(rx + 1, ry - 30, 4, RGB(210, 160, 120));
    rect(rx - 3, ry - 32, 8, 2, RGB(200, 30, 30));
    text(x + 40, y + 4, "87", 1, WHITE);
}

static void icon_ttt(int x, int y, uint32_t t)
{
    icon_frame(x, y, RGB(40, 60, 150), RGB(15, 25, 70));
    for (int i = 1; i < 3; i++) {
        rect(x + 8 + i * 16, y + 8, 2, 48, RGB(200, 210, 255));
        rect(x + 8, y + 8 + i * 16, 48, 2, RGB(200, 210, 255));
    }
    int cell[3][2] = { { 0, 0 }, { 1, 1 }, { 2, 2 } };
    for (int i = 0; i < 3; i++) {
        int cx = x + 16 + cell[i][0] * 16, cy = y + 16 + cell[i][1] * 16;
        thick_line(cx - 5, cy - 5, cx + 5, cy + 5, 3, RGB(255, 90, 90));
        thick_line(cx + 5, cy - 5, cx - 5, cy + 5, 3, RGB(255, 90, 90));
    }
    disc(x + 48, y + 16, 6, RGB(90, 200, 255)); disc(x + 48, y + 16, 3, RGB(25, 40, 100));
    disc(x + 16, y + 48, 6, RGB(90, 200, 255)); disc(x + 16, y + 48, 3, RGB(25, 40, 100));
    if ((t / 400) & 1) thick_line(x + 10, y + 10, x + 54, y + 54, 2, RGB(255, 230, 80));
}

static void icon_td(int x, int y, uint32_t t)
{
    icon_frame(x, y, RGB(90, 170, 70), RGB(50, 120, 45));
    /* winding path */
    for (int i = 0; i < 64; i++) {
        float py = y + 8 + i * 0.85f;
        float px = x + 32 + 16 * sinf(i * 0.1f);
        disc((int)px, (int)py, 6, RGB(220, 190, 120));
    }
    /* trees */
    disc(x + 12, y + 14, 7, RGB(30, 100, 40));
    disc(x + 10, y + 12, 4, RGB(60, 140, 60));
    disc(x + 52, y + 50, 7, RGB(30, 100, 40));
    disc(x + 50, y + 48, 4, RGB(60, 140, 60));
    /* stone tower with flag */
    int tx = x + 46, ty = y + 34;
    rect(tx - 7, ty - 16, 14, 18, RGB(150, 150, 160));
    for (int i = 0; i < 4; i++) rect(tx - 8 + i * 5, ty - 20, 3, 4, RGB(150, 150, 160));
    rect(tx - 2, ty - 8, 4, 6, RGB(40, 30, 30));
    rect(tx, ty - 30, 1, 10, RGB(90, 60, 30));
    int wave = (t / 120) & 1;
    tri(tx + 1, ty - 30, tx + 9, ty - 27 + wave, tx + 1, ty - 24, RGB(230, 40, 40));
    /* little goblin */
    int gx = x + 22 + (int)(3 * sinf(t * 0.004f)), gy = y + 44;
    disc(gx, gy - 6, 3, RGB(120, 200, 80));
    rect(gx - 2, gy - 3, 5, 5, RGB(140, 80, 40));
    rect(gx - 5, gy - 12, 10, 2, RGB(200, 30, 30));
    rect(gx - 5, gy - 12, 7, 2, RGB(40, 220, 60));
}

static void icon_cricket(int x, int y, uint32_t t)
{
    icon_frame(x, y, RGB(70, 160, 60), RGB(30, 100, 40));
    ellipse(x + 32, y + 36, 26, 20, RGB(90, 180, 70));
    ellipse(x + 32, y + 36, 24, 18, RGB(70, 150, 55));
    rect(x + 29, y + 22, 6, 28, RGB(220, 200, 140));                /* pitch */
    for (int i = -1; i <= 1; i++) rect(x + 31 + i * 2, y + 18, 1, 6, WHITE);   /* stumps */
    /* bat */
    thick_line(x + 14, y + 52, x + 26, y + 30, 5, RGB(230, 200, 130));
    thick_line(x + 26, y + 30, x + 30, y + 23, 2, RGB(40, 40, 40));
    /* ball arcing */
    float k = (t % 1200) / 1200.0f;
    disc(x + 40 + (int)(k * 14), y + 30 - (int)(sinf(k * 3.14159f) * 18), 3, RGB(210, 30, 30));
}

static void icon_chess(int x, int y, uint32_t t)
{
    icon_frame(x, y, RGB(70, 80, 100), RGB(25, 28, 40));
    for (int r = 0; r < 4; r++) for (int f = 0; f < 4; f++)
        rect(x + 8 + f * 12, y + 26 + r * 8, 12, 8, ((r + f) & 1) ? RGB(176, 128, 92) : RGB(238, 216, 180));
    /* a knight that hops */
    float k = sinf(t * 0.004f);
    int kx = x + 22, ky = y + 30 - (int)(fabsf(k) * 6);
    ellipse_f(kx, ky + 2, 8, 2.5f, RGB(20, 20, 24));
    tri(kx - 7, ky, kx + 7, ky, kx + 1, ky - 11, RGB(20, 20, 24));
    tri(kx - 5, ky - 1, kx + 5, ky - 1, kx + 3, ky - 19, RGB(20, 20, 24));
    tri(kx + 4, ky - 18, kx - 9, ky - 11, kx - 7, ky - 8, RGB(20, 20, 24));
    disc_f(kx - 1, ky - 15, 4.5f, RGB(20, 20, 24));
    tri(kx + 1, ky - 16, kx + 5, ky - 22, kx + 5.5f, ky - 15, RGB(20, 20, 24));
    /* white king */
    int qx = x + 46, qy = y + 30;
    ellipse_f(qx, qy + 2, 8, 2.5f, RGB(40, 34, 30));
    ellipse_f(qx, qy + 2, 7, 1.8f, RGB(246, 240, 226));
    tri(qx - 6, qy, qx + 6, qy, qx, qy - 10, RGB(246, 240, 226));
    ellipse_f(qx, qy - 11, 5.5f, 4.2f, RGB(246, 240, 226));
    thick_line(qx, qy - 15, qx, qy - 21, 2, RGB(246, 240, 226));
    thick_line(qx - 3, qy - 18.5f, qx + 3, qy - 18.5f, 2, RGB(246, 240, 226));
}

static void icon_shooter(int x, int y, uint32_t t)
{
    icon_frame(x, y, RGB(20, 30, 80), RGB(6, 6, 24));
    for (int i = 0; i < 14; i++) {                                  /* falling stars */
        int sx = x + 6 + (i * 37) % 52, sy = y + 4 + (int)((i * 23 + t / 12) % 56);
        pset(sx, sy, i & 1 ? WHITE : RGB(140, 150, 200));
    }
    float bob = sinf(t * 0.003f) * 3;
    int cx = x + 32, cy = y + 40 + (int)bob;
    thick_line(cx - 2, cy - 30, cx - 2, cy - 22, 1.5f, RGB(120, 230, 255));       /* shots */
    thick_line(cx + 2, cy - 26, cx + 2, cy - 18, 1.5f, RGB(120, 230, 255));
    tri(cx - 3, cy + 9, cx + 3, cy + 9, cx, cy + 15 + (t / 40) % 3, RGB(120, 200, 255));
    tri(cx - 2, cy - 3, cx - 16, cy + 8, cx - 2, cy + 9, RGB(200, 210, 225));
    tri(cx + 2, cy - 3, cx + 16, cy + 8, cx + 2, cy + 9, RGB(200, 210, 225));
    tri(cx, cy - 14, cx - 4, cy + 9, cx + 4, cy + 9, RGB(230, 236, 245));
    ellipse(cx, cy - 3, 1, 3, RGB(40, 90, 170));
    /* an enemy at the top */
    tri(x + 46, y + 22, x + 40, y + 12, x + 52, y + 12, RGB(220, 80, 80));
}

static void icon_jungle(int x, int y, uint32_t t)
{
    icon_frame(x, y, RGB(30, 74, 66), RGB(8, 24, 18));
    disc(x + 44, y + 16, 8, RGB(226, 230, 196));                    /* moon */
    for (int i = 0; i < 3; i++) {                                   /* trees in the mist */
        int tx = x + 12 + i * 20, ty = y + 50;
        uint16_t c = i == 1 ? RGB(34, 74, 58) : RGB(14, 40, 26);
        rect(tx - 2, ty - 26, 4, 26, RGB(52, 38, 26));
        disc(tx, ty - 28, 9, c); disc(tx - 5, ty - 23, 6, c); disc(tx + 5, ty - 23, 6, shade565(c, 0.8f));
    }
    rect(x + 21, y + 40, 22, 14, RGB(132, 94, 56));                 /* the hut with its fire lit */
    for (int i = 0; i < 3; i++) rect(x + 21, y + 43 + i * 4, 22, 1, RGB(84, 58, 36));
    tri(x + 17, y + 41, x + 47, y + 41, x + 32, y + 29, RGB(150, 126, 68));
    rect(x + 29, y + 45, 6, 9, (t / 130) & 1 ? RGB(255, 190, 80) : RGB(246, 160, 56));
    if (t % 2600 > 180) { rect(x + 7, y + 40, 2, 2, RGB(255, 70, 50)); rect(x + 11, y + 40, 2, 2, RGB(255, 70, 50)); }
}

static void icon_settings(int x, int y, uint32_t t)
{
    icon_frame(x, y, RGB(110, 115, 130), RGB(60, 62, 75));
    int cx = x + 32, cy = y + 32;
    float a0 = t * 0.0008f;
    for (int i = 0; i < 8; i++) {
        float a = a0 + i * (float)M_PI / 4;
        thick_line(cx, cy, cx + cosf(a) * 22, cy + sinf(a) * 22, 9, RGB(220, 220, 230));
    }
    disc(cx, cy, 16, RGB(220, 220, 230));
    disc(cx, cy, 7, RGB(80, 82, 95));
}

/* ---------------- Wallpaper ---------------- */
static uint16_t *s_wall;

static void build_wallpaper(void)
{
    /* drawn at the panel's native resolution (the launcher runs in hi-res mode) */
    uint16_t *buf = s_wall ? s_wall : malloc((size_t)g_gw * g_gh * sizeof(uint16_t));   /* large: lands in PSRAM */
    if (!buf) return;
    s_wall = buf;
    uint16_t *save = g_scr;
    g_scr = buf;
    float gs = (float)g_gs;
    for (int y = 0; y < g_gh; y++) {
        for (int x = 0; x < g_gw; x++) {
            float lx = x / gs, ly = y / gs;
            float t = ly / SCR_H;
            float glow = expf(-(((lx - 300) * (lx - 300)) + (ly - 60) * (ly - 60)) / 9000.0f);
            uint16_t c = lerp565(RGB(30, 20, 70), RGB(10, 40, 70), t);
            c = lerp565(c, RGB(200, 80, 160), glow * 0.6f);
            buf[y * g_gw + x] = c;
        }
    }
    /* stars */
    srand(77);
    for (int i = 0; i < 70; i++) disc_f(rand() % SCR_W, rand() % 110, 0.4f + (rand() % 10) / 12.0f, RGB(220, 210, 255));
    disc_blend(300, 60, 26, RGB(255, 140, 200));                      /* sun */
    disc_f(300, 60, 18, RGB(255, 190, 120));
    for (int k = 0; k < 5; k++) rect(280, 62 + k * 4, 40, 1 + k / 2, lerp565(RGB(30, 20, 70), RGB(200, 80, 160), 0.6f));
    /* perspective grid floor */
    for (int i = 0; i < 12; i++) {
        float z = 1.0f + i * i * 0.35f;
        int y = 150 + (int)(90 / z * 1.0f);
        if (y < SCR_H) hspan(y, 0, SCR_W, RGB(120, 60, 180));
    }
    for (int i = -12; i <= 12; i++) thick_line(200 + i * 8, 150, 200 + i * 60, 240, 0.6f, RGB(100, 50, 160));
    /* mountains */
    for (int x = 0; x < g_gw; x++) {
        float lx = x / gs;
        float h = (26 + 14 * sinf(lx * 0.03f) + 9 * sinf(lx * 0.071f + 1)) * gs;
        for (int y = (int)(150 * gs - h); y < (int)(150 * gs); y++)
            buf[y * g_gw + x] = lerp565(RGB(40, 20, 80), RGB(90, 40, 140), (150.0f * gs - y) / (40.0f * gs));
        buf[(int)(150 * gs - h) * g_gw + x] = RGB(170, 90, 220);           /* rim light */
    }
    g_scr = save;
}

/* ---------------- Screens ---------------- */
typedef struct {
    const char *name;
    void (*draw)(int x, int y, uint32_t t);
    int id;
} app_t;

enum { APP_TD, APP_FIGHT, APP_TTT, APP_SETTINGS, APP_CRICKET, APP_CHESS, APP_SHOOTER, APP_JUNGLE };

static void status_bar(void)
{
    rect_dark(0, 0, SCR_W, 16, 130);
    text(6, 5, "ARCADE P4", 1, WHITE);
    char buf[24];
    uint32_t s = plat_ms() / 1000;
    sprintf(buf, "UP %02u:%02u", (unsigned)(s / 60 % 100), (unsigned)(s % 60));
    text(SCR_W - text_width(buf, 1) - 6, 5, buf, 1, RGB(200, 200, 220));
    sprintf(buf, "VOL %d%%", snd_get_volume());
    text(SCR_W - text_width(buf, 1) - 70, 5, buf, 1, RGB(200, 200, 220));
}

static void splash(const char *msg, const char *sub)
{
    blit(s_wall);
    rect_dark(0, 0, SCR_W, SCR_H, 120);
    text_center(SCR_W / 2, 90, msg, 3, WHITE);
    if (sub) text_center(SCR_W / 2, 130, sub, 1, RGB(200, 200, 220));
    plat_present();
}

static void settings_screen(void)
{
    while (true) {
        input_update();
        blit(s_wall);
        rect_dark(0, 0, SCR_W, SCR_H, 90);
        status_bar();
        text_center(SCR_W / 2, 30, "SETTINGS", 3, WHITE);

        round_rect(60, 70, 280, 60, 8, RGB(40, 40, 70));
        text(76, 82, "VOLUME", 2, WHITE);
        char buf[8];
        sprintf(buf, "%d", snd_get_volume());
        text_center(260, 82, buf, 2, RGB(255, 220, 60));
        round_rect(76, 102, 40, 22, 5, RGB(90, 90, 140));
        text_center(96, 109, "-", 1, WHITE);
        round_rect(284, 102, 40, 22, 5, RGB(90, 90, 140));
        text_center(304, 109, "+", 1, WHITE);
        rect(124, 111, 152, 4, RGB(20, 20, 30));
        rect(124, 111, snd_get_volume() * 152 / 100, 4, RGB(255, 220, 60));

        round_rect(60, 140, 280, 46, 8, RGB(40, 40, 70));
        text(76, 150, "GAMES: TOWER, CRICKET, BRAWLERS, STARFALL,", 1, RGB(200, 200, 220));
        text(76, 164, "HOLLOWROOT, CHESS, TIC TAC TOE", 1, RGB(200, 200, 220));

        round_rect(90, 200, 100, 28, 8, RGB(60, 140, 200));
        text_center(140, 210, "TEST", 2, WHITE);
        round_rect(210, 200, 100, 28, 8, RGB(200, 60, 60));
        text_center(260, 210, "BACK", 2, WHITE);
        plat_present();

        if (tap_in(70, 95, 56, 36)) { snd_set_volume(snd_get_volume() - 10); snd_play(500, 500, 60, 0, 0.5f); }
        if (tap_in(274, 95, 56, 36)) { snd_set_volume(snd_get_volume() + 10); snd_play(800, 800, 60, 0, 0.5f); }
        if (tap_in(84, 192, 112, 44)) {          /* sound test: rising chord */
            snd_play(523, 523, 400, 0, 0.8f);
            snd_play(659, 659, 400, 0, 0.8f);
            snd_play(784, 1568, 600, 0, 0.8f);
        }
        if (tap_in(204, 192, 112, 44)) {
            int v = snd_get_volume();
            plat_save("volume", &v, sizeof(v));
            return;
        }
    }
}

void app_run(void)
{
    plat_set_hires(true);
    build_wallpaper();
    app_t apps[8];
    int n = 0;
    apps[n++] = (app_t){ "TOWER", icon_td, APP_TD };
    apps[n++] = (app_t){ "CRICKET", icon_cricket, APP_CRICKET };
    apps[n++] = (app_t){ "BRAWLERS", icon_fight, APP_FIGHT };
    apps[n++] = (app_t){ "STARFALL", icon_shooter, APP_SHOOTER };
    apps[n++] = (app_t){ "HOLLOWROOT", icon_jungle, APP_JUNGLE };
    apps[n++] = (app_t){ "CHESS", icon_chess, APP_CHESS };
    apps[n++] = (app_t){ "TIC TAC TOE", icon_ttt, APP_TTT };
    apps[n++] = (app_t){ "SETTINGS", icon_settings, APP_SETTINGS };

    snd_play(300, 900, 250, 0, 0.4f);
    while (true) {
        if (g_selftest_req) { int full = g_selftest_req == 2; g_selftest_req = 0; td_selftest(full); }
        input_update();
        uint32_t t = plat_ms();
        blit(s_wall);
        status_bar();

        /* two rows of 4, centred */
        int ax[8], ay[8];
        for (int i = 0; i < n; i++) {
            int row = i / 4, inrow = row ? n - 4 : 4, col = i % 4;
            ax[i] = (SCR_W - (inrow * ICON + (inrow - 1) * 30)) / 2 + col * (ICON + 30);
            ay[i] = row ? 132 : 30;
        }
        for (int i = 0; i < n; i++) {
            apps[i].draw(ax[i], ay[i], t);
            text_shadow(ax[i] + ICON / 2 - text_width(apps[i].name, 1) / 2, ay[i] + ICON + 7, apps[i].name, 1, WHITE);
        }
        plat_present();

        for (int i = 0; i < n; i++) {
            if (!tap_in(ax[i] - 12, ay[i] - 8, ICON + 24, ICON + 24)) continue;
            snd_play(600, 1200, 120, 0, 0.5f);
            bool lowres = apps[i].id == APP_FIGHT || apps[i].id == APP_TTT;
            if (lowres) plat_set_hires(false);
            switch (apps[i].id) {
            case APP_FIGHT:
                fighter_run();
                break;
            case APP_TTT:
                ttt_run();
                break;
            case APP_TD:
                td_run();
                break;
            case APP_CRICKET:
                cricket_run();
                break;
            case APP_CHESS:
                chess_run();
                break;
            case APP_SHOOTER:
                shooter_run();
                break;
            case APP_JUNGLE:
                jungle_run();
                break;
            case APP_SETTINGS:
                settings_screen();
                break;
            }
            plat_set_hires(true);     /* the hi-res games drop back to 400x240 on exit */
        }
    }
}
