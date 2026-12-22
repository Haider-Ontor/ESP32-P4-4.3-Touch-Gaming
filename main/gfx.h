#pragma once
#include <stdint.h>
#include <stdbool.h>
#include "platform.h"

#define RGB(r, g, b) (uint16_t)((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | ((b) >> 3))
#define BLACK RGB(0, 0, 0)
#define WHITE RGB(255, 255, 255)

uint16_t lerp565(uint16_t a, uint16_t b, float t);
uint16_t shade565(uint16_t c, float k);    /* k<1 darker, k>1 brighter */
static inline uint16_t blend50(uint16_t a, uint16_t b)
{
    return (uint16_t)(((a & 0xF7DE) >> 1) + ((b & 0xF7DE) >> 1));
}

/* Render scale: 1 = 400x240 buffer, 2 = native 800x480 buffer. Coordinates stay logical. */
extern int g_gs, g_gw, g_gh;          /* scale, buffer width, buffer height */
extern int g_clip0, g_clip1;          /* rows outside [clip0, clip1) are skipped: lets a game draw in strips */
void gfx_set_scale(int s);
void disc_f(float cx, float cy, float r, uint16_t c);           /* sub-pixel shapes */
void disc_blend_f(float cx, float cy, float r, uint16_t c);
void ellipse_f(float cx, float cy, float rx, float ry, uint16_t c);
void ellipse_blend_f(float cx, float cy, float rx, float ry, uint16_t c);
void pset_f(float x, float y, uint16_t c);                      /* one native pixel */

void gfx_clear(uint16_t c);
void pset(int x, int y, uint16_t c);
void hspan(int y, int x0, int x1, uint16_t c);
void rect(int x, int y, int w, int h, uint16_t c);
void rect_blend(int x, int y, int w, int h, uint16_t c);   /* 50% */
void rect_dark(int x, int y, int w, int h, int amount);    /* darken 0..255 */
void rect_outline(int x, int y, int w, int h, uint16_t c);
void round_rect(int x, int y, int w, int h, int r, uint16_t c);
void disc(int cx, int cy, int r, uint16_t c);
void disc_blend(int cx, int cy, int r, uint16_t c);
void ellipse(int cx, int cy, int rx, int ry, uint16_t c);
void ellipse_blend(int cx, int cy, int rx, int ry, uint16_t c);
void ring(int cx, int cy, int r, uint16_t c);
void tri(float x0, float y0, float x1, float y1, float x2, float y2, uint16_t c);
void line(int x0, int y0, int x1, int y1, uint16_t c);
void thick_line(float x0, float y0, float x1, float y1, float w, uint16_t c);
void blit(const uint16_t *src);                  /* full-screen copy (g_gw x g_gh) */

int  text_width(const char *s, int sc);
void text(int x, int y, const char *s, int sc, uint16_t c);
void text_shadow(int x, int y, const char *s, int sc, uint16_t c);
void text_center(int cx, int y, const char *s, int sc, uint16_t c);

/* Input */
void input_update(void);
bool touch_down(void);                 /* any finger down */
bool touch_pos(int *x, int *y);        /* first finger */
bool tap(int *x, int *y);              /* finger just released after a short press */
bool tap_in(int x, int y, int w, int h);
bool press_in(int x, int y, int w, int h);   /* new press started inside */
bool drag(int *dx, int *dy);           /* movement since last frame while held */
void input_touches(touch_state_t *now); /* all fingers, as of the last input_update */
