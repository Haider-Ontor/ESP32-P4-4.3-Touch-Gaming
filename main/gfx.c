#include <math.h>
#include <string.h>
#include <stdlib.h>
#include "gfx.h"

uint16_t lerp565(uint16_t a, uint16_t b, float t)
{
    if (t <= 0) return a;
    if (t >= 1) return b;
    int it = (int)(t * 256);
    int ar = a >> 11, ag = (a >> 5) & 63, ab = a & 31;
    int br = b >> 11, bg = (b >> 5) & 63, bb = b & 31;
    int r = ar + (((br - ar) * it) >> 8);
    int g = ag + (((bg - ag) * it) >> 8);
    int bl = ab + (((bb - ab) * it) >> 8);
    return (uint16_t)((r << 11) | (g << 5) | bl);
}

uint16_t shade565(uint16_t c, float k)
{
    int r = (int)((c >> 11) * k), g = (int)(((c >> 5) & 63) * k), b = (int)((c & 31) * k);
    if (r > 31) r = 31;
    if (g > 63) g = 63;
    if (b > 31) b = 31;
    return (uint16_t)((r << 11) | (g << 5) | b);
}

/* ---- render scale ----
 * Games always use 400x240 logical coordinates. At scale 2 the buffer is the panel's
 * native 800x480 and every primitive rasterises at full resolution (smoother shapes). */
int g_gs = 1, g_gw = SCR_W, g_gh = SCR_H;
int g_clip0 = 0, g_clip1 = 1 << 30;

void gfx_set_scale(int s)
{
    g_gs = s < 2 ? 1 : 2;
    g_gw = SCR_W * g_gs;
    g_gh = SCR_H * g_gs;
}

/* native-pixel spans */
static inline void n_span(int y, int x0, int x1, uint16_t c)
{
    if ((unsigned)y >= (unsigned)g_gh || y < g_clip0 || y >= g_clip1) return;
    if (x0 < 0) x0 = 0;
    if (x1 > g_gw) x1 = g_gw;
    uint16_t *p = g_scr + y * g_gw;
    for (int x = x0; x < x1; x++) p[x] = c;
}

static inline void n_span_blend(int y, int x0, int x1, uint16_t c)
{
    if ((unsigned)y >= (unsigned)g_gh || y < g_clip0 || y >= g_clip1) return;
    if (x0 < 0) x0 = 0;
    if (x1 > g_gw) x1 = g_gw;
    uint16_t *p = g_scr + y * g_gw;
    for (int x = x0; x < x1; x++) p[x] = blend50(p[x], c);
}

void gfx_clear(uint16_t c)
{
    for (int y = 0; y < g_gh; y++) n_span(y, 0, g_gw, c);
}

void pset(int x, int y, uint16_t c)
{
    if (g_gs == 1) { if ((unsigned)x < SCR_W && (unsigned)y < SCR_H) g_scr[y * SCR_W + x] = c; return; }
    n_span(y * 2, x * 2, x * 2 + 2, c);
    n_span(y * 2 + 1, x * 2, x * 2 + 2, c);
}

void hspan(int y, int x0, int x1, uint16_t c)
{
    for (int k = 0; k < g_gs; k++) n_span(y * g_gs + k, x0 * g_gs, x1 * g_gs, c);
}

static void hspan_blend(int y, int x0, int x1, uint16_t c)
{
    for (int k = 0; k < g_gs; k++) n_span_blend(y * g_gs + k, x0 * g_gs, x1 * g_gs, c);
}

void rect(int x, int y, int w, int h, uint16_t c)
{
    for (int j = 0; j < h * g_gs; j++) n_span(y * g_gs + j, x * g_gs, (x + w) * g_gs, c);
}

void rect_blend(int x, int y, int w, int h, uint16_t c)
{
    for (int j = 0; j < h * g_gs; j++) n_span_blend(y * g_gs + j, x * g_gs, (x + w) * g_gs, c);
}

void rect_dark(int x, int y, int w, int h, int amount)
{
    float k = 1.0f - amount / 255.0f;
    x *= g_gs; y *= g_gs; w *= g_gs; h *= g_gs;
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > g_gw) w = g_gw - x;
    if (y + h > g_gh) h = g_gh - y;
    for (int j = 0; j < h; j++) {
        uint16_t *p = g_scr + (y + j) * g_gw + x;
        for (int i = 0; i < w; i++) p[i] = shade565(p[i], k);
    }
}

void rect_outline(int x, int y, int w, int h, uint16_t c)
{
    hspan(y, x, x + w, c);
    hspan(y + h - 1, x, x + w, c);
    for (int j = 1; j < h - 1; j++) { pset(x, y + j, c); pset(x + w - 1, y + j, c); }
}

void round_rect(int x, int y, int w, int h, int r, uint16_t c)
{
    int s = g_gs;
    x *= s; y *= s; w *= s; h *= s; r *= s;
    for (int j = 0; j < h; j++) {
        int inset = 0;
        int dy = j < r ? r - j : (j >= h - r ? j - (h - r - 1) : 0);
        if (dy) inset = r - (int)sqrtf((float)(r * r - dy * dy));
        n_span(y + j, x + inset, x + w - inset, c);
    }
}

/* float ellipse in native pixels (centre and radii in native units) */
static void n_ellipse(float cx, float cy, float rx, float ry, uint16_t c, bool blend)
{
    if (rx <= 0 || ry <= 0) return;
    int y0 = (int)floorf(cy - ry), y1 = (int)ceilf(cy + ry);
    if (y0 < g_clip0) y0 = g_clip0;
    if (y1 >= g_clip1) y1 = g_clip1 - 1;
    for (int y = y0; y <= y1; y++) {
        float dy = (y + 0.5f - cy) / ry;
        float t = 1.0f - dy * dy;
        if (t <= 0) continue;
        float w = rx * sqrtf(t);
        int a = (int)ceilf(cx - w - 0.5f), b = (int)floorf(cx + w - 0.5f) + 1;
        if (blend) n_span_blend(y, a, b, c); else n_span(y, a, b, c);
    }
}

void disc(int cx, int cy, int r, uint16_t c)
{
    if (g_gs == 1) {
        for (int y = -r; y <= r; y++) {
            int w = (int)sqrtf((float)(r * r - y * y) + 0.5f);
            hspan(cy + y, cx - w, cx + w + 1, c);
        }
        return;
    }
    float s = (float)g_gs;
    n_ellipse((cx + 0.5f) * s, (cy + 0.5f) * s, (r + 0.5f) * s, (r + 0.5f) * s, c, false);
}

void disc_blend(int cx, int cy, int r, uint16_t c)
{
    if (g_gs == 1) {
        for (int y = -r; y <= r; y++) {
            int w = (int)sqrtf((float)(r * r - y * y) + 0.5f);
            hspan_blend(cy + y, cx - w, cx + w + 1, c);
        }
        return;
    }
    float s = (float)g_gs;
    n_ellipse((cx + 0.5f) * s, (cy + 0.5f) * s, (r + 0.5f) * s, (r + 0.5f) * s, c, true);
}

void ellipse(int cx, int cy, int rx, int ry, uint16_t c)
{
    if (ry <= 0) return;
    if (g_gs == 1) {
        for (int y = -ry; y <= ry; y++) {
            float t = 1.0f - (float)(y * y) / (ry * ry);
            int w = (int)(rx * sqrtf(t > 0 ? t : 0) + 0.5f);
            hspan(cy + y, cx - w, cx + w + 1, c);
        }
        return;
    }
    float s = (float)g_gs;
    n_ellipse((cx + 0.5f) * s, (cy + 0.5f) * s, (rx + 0.5f) * s, (ry + 0.5f) * s, c, false);
}

void ellipse_blend(int cx, int cy, int rx, int ry, uint16_t c)
{
    if (ry <= 0) return;
    if (g_gs == 1) {
        for (int y = -ry; y <= ry; y++) {
            float t = 1.0f - (float)(y * y) / (ry * ry);
            int w = (int)(rx * sqrtf(t > 0 ? t : 0) + 0.5f);
            hspan_blend(cy + y, cx - w, cx + w + 1, c);
        }
        return;
    }
    float s = (float)g_gs;
    n_ellipse((cx + 0.5f) * s, (cy + 0.5f) * s, (rx + 0.5f) * s, (ry + 0.5f) * s, c, true);
}

/* sub-pixel versions (logical float coordinates) - full detail at scale 2 */
void disc_f(float cx, float cy, float r, uint16_t c)
{
    float s = (float)g_gs;
    n_ellipse(cx * s, cy * s, r * s, r * s, c, false);
}

void disc_blend_f(float cx, float cy, float r, uint16_t c)
{
    float s = (float)g_gs;
    n_ellipse(cx * s, cy * s, r * s, r * s, c, true);
}

void ellipse_f(float cx, float cy, float rx, float ry, uint16_t c)
{
    float s = (float)g_gs;
    n_ellipse(cx * s, cy * s, rx * s, ry * s, c, false);
}

void ellipse_blend_f(float cx, float cy, float rx, float ry, uint16_t c)
{
    float s = (float)g_gs;
    n_ellipse(cx * s, cy * s, rx * s, ry * s, c, true);
}

void pset_f(float x, float y, uint16_t c)       /* one native pixel */
{
    int nx = (int)(x * g_gs), ny = (int)(y * g_gs);
    if ((unsigned)nx < (unsigned)g_gw && (unsigned)ny < (unsigned)g_gh && ny >= g_clip0 && ny < g_clip1) g_scr[ny * g_gw + nx] = c;
}

void ring(int cx, int cy, int r, uint16_t c)
{
    if (g_gs == 2) {
        /* anti-jag ring: native circle of 2 px width */
        float fx = cx * 2 + 1.0f, fy = cy * 2 + 1.0f, ro = r * 2 + 2.0f, ri = r * 2;
        int y0 = (int)floorf(fy - ro), y1 = (int)ceilf(fy + ro);
        for (int y = y0; y <= y1; y++) {
            float dy = y + 0.5f - fy;
            float to = ro * ro - dy * dy;
            if (to <= 0) continue;
            float wo = sqrtf(to);
            float ti = ri * ri - dy * dy;
            if (ti <= 0) { n_span(y, (int)ceilf(fx - wo - 0.5f), (int)floorf(fx + wo - 0.5f) + 1, c); continue; }
            float wi = sqrtf(ti);
            n_span(y, (int)ceilf(fx - wo - 0.5f), (int)ceilf(fx - wi - 0.5f), c);
            n_span(y, (int)floorf(fx + wi - 0.5f) + 1, (int)floorf(fx + wo - 0.5f) + 1, c);
        }
        return;
    }
    int x = r, y = 0, err = 1 - r;
    while (x >= y) {
        pset(cx + x, cy + y, c); pset(cx - x, cy + y, c);
        pset(cx + x, cy - y, c); pset(cx - x, cy - y, c);
        pset(cx + y, cy + x, c); pset(cx - y, cy + x, c);
        pset(cx + y, cy - x, c); pset(cx - y, cy - x, c);
        y++;
        if (err < 0) err += 2 * y + 1;
        else { x--; err += 2 * (y - x) + 1; }
    }
}

void tri(float x0, float y0, float x1, float y1, float x2, float y2, uint16_t c)
{
    if (g_gs != 1) {   /* to native: logical pixel centres stay pixel centres */
        float s = (float)g_gs, o = (s - 1) * 0.5f;
        x0 = x0 * s + o; y0 = y0 * s + o; x1 = x1 * s + o; y1 = y1 * s + o; x2 = x2 * s + o; y2 = y2 * s + o;
    }
    float t;
#define SWP(a, b) (t = a, a = b, b = t)
    if (y1 < y0) { SWP(x0, x1); SWP(y0, y1); }
    if (y2 < y0) { SWP(x0, x2); SWP(y0, y2); }
    if (y2 < y1) { SWP(x1, x2); SWP(y1, y2); }
#undef SWP
    if (y2 - y0 < 0.5f) return;
    int ys = (int)ceilf(y0), ye = (int)ceilf(y2);
    if (ys < 0) ys = 0;
    if (ye > g_gh) ye = g_gh;
    if (ys < g_clip0) ys = g_clip0;
    if (ye > g_clip1) ye = g_clip1;
    for (int y = ys; y < ye; y++) {
        float xa = x0 + (x2 - x0) * (y - y0) / (y2 - y0);
        float xb = (y < y1) ? (y1 - y0 > 0 ? x0 + (x1 - x0) * (y - y0) / (y1 - y0) : x0)
                            : (y2 - y1 > 0 ? x1 + (x2 - x1) * (y - y1) / (y2 - y1) : x1);
        if (xa > xb) { float sw = xa; xa = xb; xb = sw; }
        n_span(y, (int)(xa + 0.5f), (int)(xb + 0.5f) + 1, c);
    }
}

void line(int x0, int y0, int x1, int y1, uint16_t c)
{
    if (g_gs != 1) { thick_line((float)x0, (float)y0, (float)x1, (float)y1, 1.0f, c); return; }
    int dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
    int dy = -abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
    int err = dx + dy;
    for (int guard = 0; guard < 2000; guard++) {
        pset(x0, y0, c);
        if (x0 == x1 && y0 == y1) break;
        int e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

void thick_line(float x0, float y0, float x1, float y1, float w, uint16_t c)
{
    float dx = x1 - x0, dy = y1 - y0;
    float len = sqrtf(dx * dx + dy * dy);
    if (len < 0.01f) { disc_f(x0 + 0.5f, y0 + 0.5f, w / 2, c); return; }
    float nx = -dy / len * w / 2, ny = dx / len * w / 2;
    tri(x0 + nx, y0 + ny, x1 + nx, y1 + ny, x1 - nx, y1 - ny, c);
    tri(x0 + nx, y0 + ny, x1 - nx, y1 - ny, x0 - nx, y0 - ny, c);
}

void blit(const uint16_t *src)
{
    memcpy(g_scr, src, (size_t)g_gw * g_gh * sizeof(uint16_t));
}

/* ---- 5x7 font ---- */
static const uint8_t FONT[96][7] = {
    [' ' - 32] = {0},
    ['!' - 32] = {0x04,0x04,0x04,0x04,0x04,0x00,0x04},
    ['$' - 32] = {0x04,0x0F,0x14,0x0E,0x05,0x1E,0x04},
    ['%' - 32] = {0x18,0x19,0x02,0x04,0x08,0x13,0x03},
    ['\'' - 32] = {0x04,0x04,0x08,0x00,0x00,0x00,0x00},
    ['(' - 32] = {0x02,0x04,0x08,0x08,0x08,0x04,0x02},
    [')' - 32] = {0x08,0x04,0x02,0x02,0x02,0x04,0x08},
    ['+' - 32] = {0x00,0x04,0x04,0x1F,0x04,0x04,0x00},
    [',' - 32] = {0x00,0x00,0x00,0x00,0x0C,0x04,0x08},
    ['-' - 32] = {0x00,0x00,0x00,0x1F,0x00,0x00,0x00},
    ['.' - 32] = {0x00,0x00,0x00,0x00,0x00,0x0C,0x0C},
    ['/' - 32] = {0x01,0x01,0x02,0x04,0x08,0x10,0x10},
    ['0' - 32] = {0x0E,0x11,0x13,0x15,0x19,0x11,0x0E},
    ['1' - 32] = {0x04,0x0C,0x04,0x04,0x04,0x04,0x0E},
    ['2' - 32] = {0x0E,0x11,0x01,0x02,0x04,0x08,0x1F},
    ['3' - 32] = {0x1F,0x02,0x04,0x02,0x01,0x11,0x0E},
    ['4' - 32] = {0x02,0x06,0x0A,0x12,0x1F,0x02,0x02},
    ['5' - 32] = {0x1F,0x10,0x1E,0x01,0x01,0x11,0x0E},
    ['6' - 32] = {0x06,0x08,0x10,0x1E,0x11,0x11,0x0E},
    ['7' - 32] = {0x1F,0x01,0x02,0x04,0x08,0x08,0x08},
    ['8' - 32] = {0x0E,0x11,0x11,0x0E,0x11,0x11,0x0E},
    ['9' - 32] = {0x0E,0x11,0x11,0x0F,0x01,0x02,0x0C},
    [':' - 32] = {0x00,0x0C,0x0C,0x00,0x0C,0x0C,0x00},
    ['<' - 32] = {0x02,0x04,0x08,0x10,0x08,0x04,0x02},
    ['=' - 32] = {0x00,0x00,0x1F,0x00,0x1F,0x00,0x00},
    ['>' - 32] = {0x08,0x04,0x02,0x01,0x02,0x04,0x08},
    ['?' - 32] = {0x0E,0x11,0x01,0x02,0x04,0x00,0x04},
    ['A' - 32] = {0x0E,0x11,0x11,0x1F,0x11,0x11,0x11},
    ['B' - 32] = {0x1E,0x11,0x11,0x1E,0x11,0x11,0x1E},
    ['C' - 32] = {0x0E,0x11,0x10,0x10,0x10,0x11,0x0E},
    ['D' - 32] = {0x1E,0x11,0x11,0x11,0x11,0x11,0x1E},
    ['E' - 32] = {0x1F,0x10,0x10,0x1E,0x10,0x10,0x1F},
    ['F' - 32] = {0x1F,0x10,0x10,0x1E,0x10,0x10,0x10},
    ['G' - 32] = {0x0E,0x11,0x10,0x17,0x11,0x11,0x0F},
    ['H' - 32] = {0x11,0x11,0x11,0x1F,0x11,0x11,0x11},
    ['I' - 32] = {0x0E,0x04,0x04,0x04,0x04,0x04,0x0E},
    ['J' - 32] = {0x07,0x02,0x02,0x02,0x02,0x12,0x0C},
    ['K' - 32] = {0x11,0x12,0x14,0x18,0x14,0x12,0x11},
    ['L' - 32] = {0x10,0x10,0x10,0x10,0x10,0x10,0x1F},
    ['M' - 32] = {0x11,0x1B,0x15,0x15,0x11,0x11,0x11},
    ['N' - 32] = {0x11,0x19,0x15,0x13,0x11,0x11,0x11},
    ['O' - 32] = {0x0E,0x11,0x11,0x11,0x11,0x11,0x0E},
    ['P' - 32] = {0x1E,0x11,0x11,0x1E,0x10,0x10,0x10},
    ['Q' - 32] = {0x0E,0x11,0x11,0x11,0x15,0x12,0x0D},
    ['R' - 32] = {0x1E,0x11,0x11,0x1E,0x14,0x12,0x11},
    ['S' - 32] = {0x0F,0x10,0x10,0x0E,0x01,0x01,0x1E},
    ['T' - 32] = {0x1F,0x04,0x04,0x04,0x04,0x04,0x04},
    ['U' - 32] = {0x11,0x11,0x11,0x11,0x11,0x11,0x0E},
    ['V' - 32] = {0x11,0x11,0x11,0x11,0x11,0x0A,0x04},
    ['W' - 32] = {0x11,0x11,0x11,0x15,0x15,0x15,0x0A},
    ['X' - 32] = {0x11,0x11,0x0A,0x04,0x0A,0x11,0x11},
    ['Y' - 32] = {0x11,0x11,0x0A,0x04,0x04,0x04,0x04},
    ['Z' - 32] = {0x1F,0x01,0x02,0x04,0x08,0x10,0x1F},
};

int text_width(const char *s, int sc) { int n = (int)strlen(s); return n ? n * 6 * sc - sc : 0; }

void text(int x, int y, const char *s, int sc, uint16_t c)
{
    for (; *s; s++, x += 6 * sc) {
        int ch = (unsigned char)*s;
        if (ch >= 'a' && ch <= 'z') ch -= 32;
        if (ch < 32 || ch > 127) continue;
        const uint8_t *g = FONT[ch - 32];
        for (int r = 0; r < 7; r++) {
            uint8_t bits = g[r];
            if (!bits) continue;
            for (int b = 0; b < 5; b++) {
                if (bits & (0x10 >> b)) {
                    if (sc == 1) pset(x + b, y + r, c);
                    else rect(x + b * sc, y + r * sc, sc, sc, c);
                }
            }
        }
    }
}

void text_shadow(int x, int y, const char *s, int sc, uint16_t c)
{
    text(x + 1, y + 1, s, sc, BLACK);
    text(x, y, s, sc, c);
}

void text_center(int cx, int y, const char *s, int sc, uint16_t c)
{
    text_shadow(cx - text_width(s, sc) / 2, y, s, sc, c);
}

/* ---- Input ---- */
static touch_state_t s_t, s_prev;
static int s_down_x, s_down_y, s_last_x, s_last_y;
static uint32_t s_down_ms;
static bool s_tap, s_press;
static int s_tap_x, s_tap_y;
static int s_dx, s_dy;
static bool s_moved;

void input_update(void)
{
    s_prev = s_t;
    plat_get_touch(&s_t);
    s_tap = s_press = false;
    s_dx = s_dy = 0;
    if (s_t.n > 0 && s_prev.n == 0) {
        s_down_x = s_last_x = s_t.x[0];
        s_down_y = s_last_y = s_t.y[0];
        s_down_ms = plat_ms();
        s_press = true;
        s_moved = false;
    } else if (s_t.n > 0) {
        s_dx = s_t.x[0] - s_last_x;
        s_dy = s_t.y[0] - s_last_y;
        s_last_x = s_t.x[0];
        s_last_y = s_t.y[0];
        if (abs(s_last_x - s_down_x) > 8 || abs(s_last_y - s_down_y) > 8) s_moved = true;
    } else if (s_prev.n > 0) {
        if (!s_moved && plat_ms() - s_down_ms < 800) {
            s_tap = true;
            s_tap_x = s_down_x;
            s_tap_y = s_down_y;
        }
    }
}

bool touch_down(void) { return s_t.n > 0; }

void input_touches(touch_state_t *now) { *now = s_t; }

bool touch_pos(int *x, int *y)
{
    if (!s_t.n) return false;
    *x = s_t.x[0];
    *y = s_t.y[0];
    return true;
}

bool tap(int *x, int *y)
{
    if (!s_tap) return false;
    if (x) *x = s_tap_x;
    if (y) *y = s_tap_y;
    return true;
}

bool tap_in(int x, int y, int w, int h)
{
    return s_tap && s_tap_x >= x && s_tap_x < x + w && s_tap_y >= y && s_tap_y < y + h;
}

bool press_in(int x, int y, int w, int h)
{
    return s_press && s_down_x >= x && s_down_x < x + w && s_down_y >= y && s_down_y < y + h;
}

bool drag(int *dx, int *dy)
{
    if (!s_t.n || !s_moved) return false;
    *dx = s_dx;
    *dy = s_dy;
    return true;
}
