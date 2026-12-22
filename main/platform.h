#pragma once
/* Hardware layer: the games draw into a 400x240 landscape buffer that is scaled 2x
 * and rotated onto the 480x800 portrait panel. */
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#define SCR_W 400
#define SCR_H 240

extern uint16_t *g_scr;     /* SCR_W * SCR_H RGB565, row-major */

#define MAX_TOUCH 5
typedef struct {
    int n;
    int x[MAX_TOUCH];
    int y[MAX_TOUCH];
} touch_state_t;

void     plat_get_touch(touch_state_t *t);   /* coordinates in 400x240 space */
void     plat_present(void);
void     plat_set_hires(bool on);           /* native 800x480 rendering (gfx scale 2) */
uint32_t plat_ms(void);
uint32_t plat_us(void);
/* split a full-screen pass over both cores: fn(0) runs here, fn(1) on the other core; returns when both are done */
void     plat_dual(void (*fn)(int half));

/* Sound: a small pool of synth voices.
 * freq0 -> freq1 sweep over ms, noise 0..1 mixes in white noise, vol 0..1 */
void snd_play(float freq0, float freq1, int ms, float noise, float vol);
void snd_set_volume(int percent);   /* master 0..100 */
int  snd_get_volume(void);

/* Persistent storage */
bool plat_load(const char *key, void *data, size_t len);
void plat_save(const char *key, const void *data, size_t len);

/* Serial debug console: self-test request (0 none, 1 quick, 2 full), polled by the launcher */
extern volatile int g_selftest_req;

/* Switching between the apps stored in flash */
bool plat_doom_available(void);
void plat_launch_doom(void);
