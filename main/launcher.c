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
    uint16_t *buf = malloc(SCR_W * SCR_H * sizeof(uint16_t));   /* large: lands in PSRAM */
    s_wall = buf;
    uint16_t *save = g_scr;
    g_scr = buf;
    for (int y = 0; y < SCR_H; y++) {
        for (int x = 0; x < SCR_W; x++) {
            float t = (float)y / SCR_H;
            float glow = expf(-(((x - 300) * (x - 300)) + (y - 60) * (y - 60)) / 9000.0f);
            uint16_t c = lerp565(RGB(30, 20, 70), RGB(10, 40, 70), t);
            c = lerp565(c, RGB(200, 80, 160), glow * 0.6f);
            buf[y * SCR_W + x] = c;
        }
    }
    /* perspective grid floor */
    for (int i = 0; i < 12; i++) {
        float z = 1.0f + i * i * 0.35f;
        int y = 150 + (int)(90 / z * 1.0f);
        if (y < SCR_H) hspan(y, 0, SCR_W, RGB(120, 60, 180));
    }
    for (int i = -12; i <= 12; i++) line(200 + i * 8, 150, 200 + i * 60, 240, RGB(100, 50, 160));
    /* mountains */
    for (int x = 0; x < SCR_W; x++) {
        int h = (int)(26 + 14 * sinf(x * 0.03f) + 9 * sinf(x * 0.071f + 1));
        for (int y = 150 - h; y < 150; y++) buf[y * SCR_W + x] = lerp565(RGB(40, 20, 80), RGB(90, 40, 140), (150.0f - y) / 40.0f);
    }
    g_scr = save;
}

/* ---------------- Screens ---------------- */
typedef struct {
    const char *name;
    void (*draw)(int x, int y, uint32_t t);
    int id;
} app_t;

enum { APP_TD, APP_FIGHT, APP_TTT, APP_SETTINGS, APP_CRICKET };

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
        text(76, 150, "GAMES: TOWER, BRAWLERS '87,", 1, RGB(200, 200, 220));
        text(76, 164, "TIC TAC TOE. BACK/PAUSE = DESKTOP", 1, RGB(200, 200, 220));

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
    build_wallpaper();
    app_t apps[5];
    int n = 0;
    apps[n++] = (app_t){ "TOWER", icon_td, APP_TD };
    apps[n++] = (app_t){ "CRICKET", icon_cricket, APP_CRICKET };
    apps[n++] = (app_t){ "BRAWLERS", icon_fight, APP_FIGHT };
    apps[n++] = (app_t){ "TIC TAC TOE", icon_ttt, APP_TTT };
    apps[n++] = (app_t){ "SETTINGS", icon_settings, APP_SETTINGS };

    snd_play(300, 900, 250, 0, 0.4f);
    while (true) {
        if (g_selftest_req) { int full = g_selftest_req == 2; g_selftest_req = 0; td_selftest(full); }
        input_update();
        uint32_t t = plat_ms();
        blit(s_wall);
        status_bar();
        text_shadow(20, 26, "GAMES", 2, WHITE);

        int gap = 76, x0 = 16;
        for (int i = 0; i < n; i++) {
            int x = x0 + i * gap, y = 52;
            apps[i].draw(x, y, t);
            text_center(x + ICON / 2, y + ICON + 8, apps[i].name, 1, WHITE);
        }
        text_center(SCR_W / 2, SCR_H - 16, "TAP AN ICON TO PLAY", 1, RGB(200, 180, 255));
        plat_present();

        for (int i = 0; i < n; i++) {
            int x = x0 + i * gap, y = 52;
            if (!tap_in(x - 8, y - 8, ICON + 16, ICON + 26)) continue;
            snd_play(600, 1200, 120, 0, 0.5f);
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
            case APP_SETTINGS:
                settings_screen();
                break;
            }
        }
    }
}
