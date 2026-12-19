/*
 * Arcade launcher - board layer for the Waveshare ESP32-P4-WIFI6-Touch-LCD-4.3.
 * Games draw at 400x240; this file scales 2x and rotates onto the 480x800 portrait panel.
 */
#include <string.h>
#include <math.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_heap_caps.h"
#include "nvs_flash.h"
#include "nvs.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_mipi_dsi.h"
#include "esp_lcd_touch.h"
#include "esp_codec_dev.h"
#include "bsp/esp-bsp.h"
#include "bsp/display.h"
#include "bsp/touch.h"
#include "platform.h"
#include "app_switch.h"
#include "driver/uart.h"
#include <stdio.h>
#include <stdlib.h>

static const char *TAG = "arcade";

#define PHYS_W 480
#define PHYS_H 800

void app_run(void);   /* launcher.c */

uint16_t *g_scr;
static esp_lcd_panel_handle_t s_panel;
static esp_lcd_touch_handle_t s_tp;
static uint16_t *s_fb[3];
static int s_fb_count, s_fb_index;
static SemaphoreHandle_t s_vsync;
static uint16_t *s_bufs[2];
static uint16_t *s_rot_src;
static SemaphoreHandle_t s_rot_req, s_rot_done;
static int64_t s_t_rot;

/* ---------------- Display ---------------- */
static bool IRAM_ATTR on_refresh_done(esp_lcd_panel_handle_t panel, esp_lcd_dpi_panel_event_data_t *edata, void *ctx)
{
    BaseType_t woken = pdFALSE;
    xSemaphoreGiveFromISR(s_vsync, &woken);
    return woken == pdTRUE;
}

/* Logical pixel (lx, ly) in 400x240 covers physical 2x2 block at
 * px = 479 - (2*ly + {0,1}), py = 2*lx + {0,1}. Pure rotation: if the picture is upside
 * down for you, turn the board around - touch follows the picture. */
static void rotate_task(void *arg)
{
    while (true) {
        xSemaphoreTake(s_rot_req, portMAX_DELAY);
        int64_t t0 = esp_timer_get_time();
        uint16_t *fb = s_fb[s_fb_index];
        s_fb_index = (s_fb_index + 1) % s_fb_count;
        const uint16_t *scr = s_rot_src;
        enum { T = 16 };
        for (int ly0 = 0; ly0 < SCR_H; ly0 += T) {
            for (int lx0 = 0; lx0 < SCR_W; lx0 += T) {
                for (int lx = lx0; lx < lx0 + T; lx++) {
                    /* two physical rows (py = 2lx, 2lx+1), each gets 2*T pixels */
                    uint32_t *d0 = (uint32_t *)(fb + (2 * lx) * PHYS_W + (PHYS_W - 2 * (ly0 + T)));
                    uint32_t *d1 = (uint32_t *)((uint16_t *)d0 + PHYS_W);
                    const uint16_t *src = scr + (ly0 + T - 1) * SCR_W + lx;
                    for (int k = 0; k < T; k++) {
                        uint32_t p = *src;
                        p |= p << 16;
                        d0[k] = p;
                        d1[k] = p;
                        src -= SCR_W;
                    }
                }
            }
        }
        s_t_rot += esp_timer_get_time() - t0;
        xSemaphoreTake(s_vsync, pdMS_TO_TICKS(40));
        esp_lcd_panel_draw_bitmap(s_panel, 0, 0, PHYS_W, PHYS_H, fb);
        xSemaphoreGive(s_rot_done);
    }
}

static volatile bool s_snap_req;
static uint16_t *s_snap;

void plat_present(void)
{
    if (s_snap_req && s_snap) {          /* debug screenshot: copied by the game task itself */
        memcpy(s_snap, g_scr, SCR_W * SCR_H * 2);
        s_snap_req = false;
    }
    static int frames;
    static int64_t t0;
    int64_t now = esp_timer_get_time();
    if (++frames == 600) {
        ESP_LOGI(TAG, "%.1f fps, rotate %lld us/frame", frames * 1e6f / (now - t0), s_t_rot / frames);
        frames = 0;
        t0 = now;
        s_t_rot = 0;
    }
    xSemaphoreTake(s_rot_done, portMAX_DELAY);
    s_rot_src = g_scr;
    g_scr = (g_scr == s_bufs[0]) ? s_bufs[1] : s_bufs[0];
    xSemaphoreGive(s_rot_req);
}

uint32_t plat_ms(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000);
}

/* ---------------- Debug console (USB serial) ----------------
 *   S        -> dump the last shown 400x240 frame as hex (for screenshots)
 *   T x y    -> inject a tap at (x, y) in 400x240 coordinates
 *   H x y ms -> hold a touch for ms milliseconds
 *   X / XF   -> run the tower-defense self-test from the desktop (XF adds the 62-level soak) */
volatile int g_selftest_req;
static volatile int s_inj_x, s_inj_y;
static volatile int64_t s_inj_until;

static void debug_task(void *arg)
{
    uart_driver_install(UART_NUM_0, 2048, 0, 0, NULL, 0);
    char line[64];
    int n = 0;
    while (true) {
        uint8_t ch;
        if (uart_read_bytes(UART_NUM_0, &ch, 1, portMAX_DELAY) != 1) continue;
        if (ch != '\n' && ch != '\r') { if (n < 63) line[n++] = (char)ch; continue; }
        line[n] = 0;
        n = 0;
        if (line[0] == 'S') {
            /* ask the game task for a copy of the next presented frame (taking the display
             * semaphore from this low-priority task starves at 60 fps) */
            if (!s_snap) s_snap = heap_caps_malloc(SCR_W * SCR_H * 2, MALLOC_CAP_SPIRAM);
            if (!s_snap) continue;
            s_snap_req = true;
            for (int i = 0; i < 100 && s_snap_req; i++) vTaskDelay(pdMS_TO_TICKS(10));
            if (s_snap_req) { s_snap_req = false; printf("SNAP_TIMEOUT\n"); continue; }
            const uint16_t *f = s_snap;
            static char hex[SCR_W * 4 + 2];
            printf("\nFRAME_BEGIN %d %d\n", SCR_W, SCR_H);
            for (int y = 0; y < SCR_H; y++) {
                for (int x = 0; x < SCR_W; x++) {
                    static const char *H = "0123456789abcdef";
                    uint16_t p = f[y * SCR_W + x];
                    hex[x * 4] = H[p >> 12]; hex[x * 4 + 1] = H[(p >> 8) & 15];
                    hex[x * 4 + 2] = H[(p >> 4) & 15]; hex[x * 4 + 3] = H[p & 15];
                }
                hex[SCR_W * 4] = 0;
                printf("%s\n", hex);
            }
            printf("FRAME_END\n");
        } else if (line[0] == 'X') {
            g_selftest_req = line[1] == 'F' ? 2 : 1;
            printf("OK selftest queued (%s)\n", line[1] == 'F' ? "full" : "quick");
        } else if (line[0] == 'T' || line[0] == 'H') {
            int x = 0, y = 0, ms = 80;
            sscanf(line + 1, "%d %d %d", &x, &y, &ms);
            s_inj_x = x; s_inj_y = y;
            s_inj_until = esp_timer_get_time() + ms * 1000LL;
            printf("OK touch %d %d %d\n", x, y, ms);
        }
    }
}

/* ---------------- Touch ---------------- */
void plat_get_touch(touch_state_t *t)
{
    t->n = 0;
    if (esp_timer_get_time() < s_inj_until) {
        t->n = 1;
        t->x[0] = s_inj_x;
        t->y[0] = s_inj_y;
        return;
    }
    if (!s_tp) return;
    esp_lcd_touch_point_data_t pts[MAX_TOUCH];
    uint8_t n = 0;
    if (esp_lcd_touch_read_data(s_tp) != ESP_OK) return;
    esp_lcd_touch_get_data(s_tp, pts, &n, MAX_TOUCH);
    for (int i = 0; i < n && i < MAX_TOUCH; i++) {
        t->x[t->n] = pts[i].y / 2;
        t->y[t->n] = ((PHYS_W - 1) - pts[i].x) / 2;
        t->n++;
    }
}

/* ---------------- Sound: 8 voice sweep/noise synth ---------------- */
#define SR 22050
#define VOICES 8
typedef struct {
    float phase, freq, dfreq, noise, vol, dvol;
    int left;
} voice_t;
static voice_t s_voice[VOICES];
static portMUX_TYPE s_snd_lock = portMUX_INITIALIZER_UNLOCKED;
static esp_codec_dev_handle_t s_spk;
static int s_volume = 70;

void snd_play(float freq0, float freq1, int ms, float noise, float vol)
{
    int n = SR * ms / 1000;
    if (n <= 0) return;
    portENTER_CRITICAL(&s_snd_lock);
    int best = 0;
    for (int i = 0; i < VOICES; i++) {
        if (s_voice[i].left < s_voice[best].left) best = i;
    }
    voice_t *v = &s_voice[best];
    v->phase = 0;
    v->freq = freq0;
    v->dfreq = (freq1 - freq0) / n;
    v->noise = noise;
    v->vol = vol;
    v->dvol = vol / n;
    v->left = n;
    portEXIT_CRITICAL(&s_snd_lock);
}

void snd_set_volume(int percent)
{
    s_volume = percent < 0 ? 0 : percent > 100 ? 100 : percent;
    if (s_spk) esp_codec_dev_set_out_vol(s_spk, s_volume);
}

int snd_get_volume(void) { return s_volume; }

static void audio_task(void *arg)
{
    enum { N = 256 };
    static int16_t buf[N * 2];
    static float mix[N];
    uint32_t rng = 12345;
    while (true) {
        memset(mix, 0, sizeof(mix));
        portENTER_CRITICAL(&s_snd_lock);   /* ~N*VOICES cheap ops: short */
        for (int k = 0; k < VOICES; k++) {
            voice_t *s = &s_voice[k];
            for (int i = 0; i < N && s->left > 0; i++) {
                s->phase += s->freq * (1.0f / SR);
                if (s->phase >= 1) s->phase -= 1;
                rng = rng * 1664525u + 1013904223u;
                float nz = ((int32_t)rng >> 16) * (1.0f / 32768.0f);
                float sq = s->phase < 0.5f ? 1.f : -1.f;
                mix[i] += (sq * (1 - s->noise) + nz * s->noise) * s->vol;
                s->freq += s->dfreq;
                s->vol -= s->dvol;
                s->left--;
            }
        }
        portEXIT_CRITICAL(&s_snd_lock);
        for (int i = 0; i < N; i++) {
            float out = mix[i] * 0.3f;
            if (out > 1) out = 1;
            if (out < -1) out = -1;
            int16_t smp = (int16_t)(out * 24000);
            buf[i * 2] = smp;
            buf[i * 2 + 1] = smp;
        }
        esp_codec_dev_write(s_spk, buf, sizeof(buf));
    }
}

static void audio_init(void)
{
    s_spk = bsp_audio_codec_speaker_init();
    if (!s_spk) {
        ESP_LOGW(TAG, "No speaker codec, running silent");
        return;
    }
    esp_codec_dev_sample_info_t fs = { .sample_rate = SR, .channel = 2, .bits_per_sample = 16 };
    if (esp_codec_dev_open(s_spk, &fs) != ESP_CODEC_DEV_OK) {
        ESP_LOGW(TAG, "Speaker open failed");
        s_spk = NULL;
        return;
    }
    int vol = 70;
    plat_load("volume", &vol, sizeof(vol));
    snd_set_volume(vol);
    xTaskCreatePinnedToCore(audio_task, "audio", 4096, NULL, 6, NULL, 0);
}

/* ---------------- Save data ---------------- */
bool plat_load(const char *key, void *data, size_t len)
{
    nvs_handle_t h;
    if (nvs_open("arcade", NVS_READONLY, &h) != ESP_OK) return false;
    size_t sz = len;
    esp_err_t err = nvs_get_blob(h, key, data, &sz);
    nvs_close(h);
    return err == ESP_OK && sz == len;
}

void plat_save(const char *key, const void *data, size_t len)
{
    nvs_handle_t h;
    if (nvs_open("arcade", NVS_READWRITE, &h) != ESP_OK) return;
    nvs_set_blob(h, key, data, len);
    nvs_commit(h);
    nvs_close(h);
}

/* ---------------- App switching ---------------- */
bool plat_doom_available(void) { return app_switch_available(); }
void plat_launch_doom(void) { app_switch_other(); }

/* ---------------- Main ---------------- */
static void game_task(void *arg)
{
    app_run();
    vTaskDelete(NULL);
}

void app_main(void)
{
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        nvs_flash_erase();
        nvs_flash_init();
    }

    esp_lcd_panel_io_handle_t io = NULL;
    ESP_ERROR_CHECK(bsp_display_new(NULL, &s_panel, &io));
#if CONFIG_BSP_LCD_DPI_BUFFER_NUMS >= 3
    s_fb_count = 3;
    ESP_ERROR_CHECK(esp_lcd_dpi_panel_get_frame_buffer(s_panel, 3, (void **)&s_fb[0], (void **)&s_fb[1], (void **)&s_fb[2]));
#elif CONFIG_BSP_LCD_DPI_BUFFER_NUMS == 2
    s_fb_count = 2;
    ESP_ERROR_CHECK(esp_lcd_dpi_panel_get_frame_buffer(s_panel, 2, (void **)&s_fb[0], (void **)&s_fb[1]));
#else
    s_fb_count = 1;
    ESP_ERROR_CHECK(esp_lcd_dpi_panel_get_frame_buffer(s_panel, 1, (void **)&s_fb[0]));
#endif
    s_fb_index = 1 % s_fb_count;

    s_vsync = xSemaphoreCreateBinary();
    esp_lcd_dpi_panel_event_callbacks_t cbs = { .on_refresh_done = on_refresh_done };
    esp_lcd_dpi_panel_register_event_callbacks(s_panel, &cbs, NULL);

    for (int i = 0; i < 2; i++) {
        s_bufs[i] = heap_caps_aligned_alloc(64, SCR_W * SCR_H * sizeof(uint16_t), MALLOC_CAP_SPIRAM);
        assert(s_bufs[i]);
        memset(s_bufs[i], 0, SCR_W * SCR_H * sizeof(uint16_t));
    }
    g_scr = s_bufs[0];
    s_rot_req = xSemaphoreCreateBinary();
    s_rot_done = xSemaphoreCreateBinary();
    xSemaphoreGive(s_rot_done);
    xTaskCreatePinnedToCore(rotate_task, "rotate", 4096, NULL, 7, NULL, 0);
    bsp_display_backlight_on();

    bsp_display_cfg_t tcfg = { 0 };
    if (bsp_touch_new(&tcfg, &s_tp) != ESP_OK) {
        ESP_LOGE(TAG, "Touch init failed");
        s_tp = NULL;
    }

    audio_init();
    xTaskCreatePinnedToCore(debug_task, "dbg", 4096, NULL, 2, NULL, 0);
    xTaskCreatePinnedToCore(game_task, "game", 24 * 1024, NULL, 5, NULL, 1);
}
