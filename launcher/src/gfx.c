#include "gfx.h"

#include <fcntl.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#include "stb_image.h"
#define STB_TRUETYPE_IMPLEMENTATION
#include "stb_truetype.h"

uint16_t g_fb[FB_W * FB_H];

uint16_t C_BG, C_BG_BOT, C_BAR, C_BAR_EDGE, C_CARD, C_CARD_EDGE;
uint16_t C_HL, C_HL_EDGE, C_SEL, C_ACCENT, C_ACCENT_D, C_TEXT, C_DIM;
uint16_t C_DIMMER, C_FAINT, C_YELLOW, C_GREEN, C_RED, C_ORANGE, C_KEY, C_KEY_TXT;

static void palette_apply(int light)
{
    if (!light) {
        C_BG = RGB565(8, 13, 22); C_BG_BOT = RGB565(5, 9, 16);
        C_BAR = RGB565(15, 23, 39); C_BAR_EDGE = RGB565(30, 45, 70);
        C_CARD = RGB565(16, 25, 41); C_CARD_EDGE = RGB565(31, 47, 74);
        C_HL = RGB565(31, 49, 80); C_HL_EDGE = RGB565(58, 112, 193);
        C_SEL = RGB565(25, 39, 64); C_ACCENT = RGB565(78, 164, 255);
        C_ACCENT_D = RGB565(40, 105, 195); C_TEXT = RGB565(255, 255, 255);
        C_DIM = RGB565(206, 219, 238); C_DIMMER = RGB565(154, 174, 202);
        C_FAINT = RGB565(38, 55, 84); C_YELLOW = RGB565(255, 214, 74);
        C_GREEN = RGB565(108, 232, 160); C_RED = RGB565(255, 112, 112);
        C_ORANGE = RGB565(255, 184, 88); C_KEY = RGB565(53, 73, 106);
        C_KEY_TXT = RGB565(246, 249, 255);
    } else {
        C_BG = RGB565(236, 241, 250); C_BG_BOT = RGB565(220, 229, 244);
        C_BAR = RGB565(248, 251, 255); C_BAR_EDGE = RGB565(178, 196, 224);
        C_CARD = RGB565(250, 252, 255); C_CARD_EDGE = RGB565(184, 203, 230);
        C_HL = RGB565(211, 229, 255); C_HL_EDGE = RGB565(44, 118, 214);
        C_SEL = RGB565(201, 222, 252); C_ACCENT = RGB565(20, 106, 220);
        C_ACCENT_D = RGB565(24, 84, 168); C_TEXT = RGB565(6, 16, 32);
        C_DIM = RGB565(38, 56, 84); C_DIMMER = RGB565(72, 93, 124);
        C_FAINT = RGB565(191, 207, 230); C_YELLOW = RGB565(164, 108, 0);
        C_GREEN = RGB565(12, 116, 64); C_RED = RGB565(184, 34, 42);
        C_ORANGE = RGB565(176, 76, 8); C_KEY = RGB565(211, 224, 243);
        C_KEY_TXT = RGB565(10, 24, 46);
    }
}
static int g_theme_inited = 0;
void gfx_theme_set(int light)
{
    g_theme_inited = 1;
    palette_apply(light);
}

static float g_text_scale = 1.0f;
void gfx_set_text_scale(float s) { if (s < 0.5f) s = 0.5f; if (s > 2.0f) s = 2.0f; g_text_scale = s; }

static int g_clip_on = 0;
static int g_clip_x0 = 0, g_clip_y0 = 0, g_clip_x1 = FB_W, g_clip_y1 = FB_H;
void gfx_set_clip(float x, float y, float w, float h)
{
    int x0 = (int)floorf(x), y0 = (int)floorf(y), x1 = (int)ceilf(x + w), y1 = (int)ceilf(y + h);
    if (x0 < 0) x0 = 0; if (y0 < 0) y0 = 0; if (x1 > FB_W) x1 = FB_W; if (y1 > FB_H) y1 = FB_H;
    g_clip_x0 = x0; g_clip_y0 = y0; g_clip_x1 = x1; g_clip_y1 = y1;
    g_clip_on = 1;
}
void gfx_reset_clip(void) { g_clip_on = 0; g_clip_x0 = 0; g_clip_y0 = 0; g_clip_x1 = FB_W; g_clip_y1 = FB_H; }
static inline int in_clip(int x, int y)
{
    return !g_clip_on || (x >= g_clip_x0 && y >= g_clip_y0 && x < g_clip_x1 && y < g_clip_y1);
}

static inline float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }
static inline int   clampi(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }

static inline void unpack565(uint16_t c, int *r, int *g, int *b)
{
    int r5 = (c >> 11) & 31, g6 = (c >> 5) & 63, b5 = c & 31;
    *r = (r5 << 3) | (r5 >> 2);
    *g = (g6 << 2) | (g6 >> 4);
    *b = (b5 << 3) | (b5 >> 2);
}
static inline void unpack565f(uint16_t c, float *r, float *g, float *b)
{
    int ri, gi, bi; unpack565(c, &ri, &gi, &bi);
    *r = ri; *g = gi; *b = bi;
}

static inline void putpx(int x, int y, uint16_t c)
{
    if ((unsigned)x < FB_W && (unsigned)y < FB_H && in_clip(x, y)) g_fb[y * FB_W + x] = c;
}
static inline void blendpx(int x, int y, uint16_t c, float cov)
{
    if (cov <= 0.0f || (unsigned)x >= FB_W || (unsigned)y >= FB_H || !in_clip(x, y)) return;
    if (cov >= 1.0f) { g_fb[y * FB_W + x] = c; return; }
    int dr, dg, db, sr, sg, sb;
    unpack565(g_fb[y * FB_W + x], &dr, &dg, &db);
    unpack565(c, &sr, &sg, &sb);
    int a = (int)(cov * 255.0f + 0.5f);
    int r = (sr * a + dr * (255 - a) + 127) / 255;
    int g = (sg * a + dg * (255 - a) + 127) / 255;
    int b = (sb * a + db * (255 - a) + 127) / 255;
    g_fb[y * FB_W + x] = (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}

uint16_t gfx_mix(uint16_t dst, uint16_t src, uint8_t a)
{
    if (a == 0) return dst;
    if (a >= 255) return src;
    int dr, dg, db, sr, sg, sb;
    unpack565(dst, &dr, &dg, &db);
    unpack565(src, &sr, &sg, &sb);
    int r = (sr * a + dr * (255 - a) + 127) / 255;
    int g = (sg * a + dg * (255 - a) + 127) / 255;
    int b = (sb * a + db * (255 - a) + 127) / 255;
    return (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}
uint16_t gfx_dim(uint16_t c, uint8_t a) { return gfx_mix(0, c, a); }

void gfx_clear(uint16_t color)
{
    if (!g_theme_inited) { g_theme_inited = 1; palette_apply(0); }
    for (int i = 0; i < FB_W * FB_H; i++) g_fb[i] = color;
}

void gfx_gradient(uint16_t top, uint16_t bottom)
{
    int tr, tg, tb, br, bg, bb;
    unpack565(top, &tr, &tg, &tb);
    unpack565(bottom, &br, &bg, &bb);
    for (int y = 0; y < FB_H; y++) {
        int r = tr + (br - tr) * y / (FB_H - 1);
        int g = tg + (bg - tg) * y / (FB_H - 1);
        int b = tb + (bb - tb) * y / (FB_H - 1);
        uint16_t c = (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
        int xa = g_clip_on ? g_clip_x0 : 0, xb = g_clip_on ? g_clip_x1 : FB_W;
        if (g_clip_on && (y < g_clip_y0 || y >= g_clip_y1)) continue;
        uint16_t *row = &g_fb[y * FB_W];
        for (int x = xa; x < xb; x++) row[x] = c;
    }
}

void gfx_fill_rect(float x, float y, float w, float h, uint16_t c)
{
    if (w <= 0 || h <= 0) return;
    int x0 = clampi((int)lroundf(x), 0, FB_W), y0 = clampi((int)lroundf(y), 0, FB_H);
    int x1 = clampi((int)lroundf(x + w), 0, FB_W), y1 = clampi((int)lroundf(y + h), 0, FB_H);
    if (g_clip_on) { if (x0 < g_clip_x0) x0 = g_clip_x0; if (y0 < g_clip_y0) y0 = g_clip_y0; if (x1 > g_clip_x1) x1 = g_clip_x1; if (y1 > g_clip_y1) y1 = g_clip_y1; }
    for (int yy = y0; yy < y1; yy++) {
        uint16_t *row = &g_fb[yy * FB_W];
        for (int xx = x0; xx < x1; xx++) row[xx] = c;
    }
}

void gfx_blend_rect_rgb(float x, float y, float w, float h, uint16_t c, uint8_t a)
{
    if (w <= 0 || h <= 0 || a == 0) return;
    int x0 = (int)floorf(x), y0 = (int)floorf(y), x1 = (int)ceilf(x + w), y1 = (int)ceilf(y + h);
    if (x0 < 0) x0 = 0; if (y0 < 0) y0 = 0; if (x1 > FB_W) x1 = FB_W; if (y1 > FB_H) y1 = FB_H;
    float af = a / 255.0f;
    for (int yy = y0; yy < y1; yy++)
        for (int xx = x0; xx < x1; xx++) blendpx(xx, yy, c, af);
}

/* ---------- SDF shapes ---------- */
static float sd_rrect(float px, float py, float cx, float cy, float hw, float hh, float r)
{
    if (r > hw) r = hw;
    if (r > hh) r = hh;
    float qx = fabsf(px - cx) - (hw - r);
    float qy = fabsf(py - cy) - (hh - r);
    float ax = qx > 0 ? qx : 0, ay = qy > 0 ? qy : 0;
    float mx = qx > qy ? qx : qy;
    return sqrtf(ax * ax + ay * ay) + (mx < 0 ? mx : 0) - r;
}

void gfx_rrect(float x, float y, float w, float h, float r, uint16_t c, uint8_t a)
{
    if (w <= 0 || h <= 0 || a == 0) return;
    float cx = x + w * 0.5f, cy = y + h * 0.5f, hw = w * 0.5f, hh = h * 0.5f;
    int x0 = clampi((int)floorf(x - 1), 0, FB_W), x1 = clampi((int)ceilf(x + w + 1), 0, FB_W);
    int y0 = clampi((int)floorf(y - 1), 0, FB_H), y1 = clampi((int)ceilf(y + h + 1), 0, FB_H);
    float af = a / 255.0f;
    for (int py = y0; py < y1; py++)
        for (int px = x0; px < x1; px++) {
            float d = sd_rrect(px + 0.5f, py + 0.5f, cx, cy, hw, hh, r);
            blendpx(px, py, c, clampf(0.5f - d, 0.0f, 1.0f) * af);
        }
}

void gfx_rrect_stroke(float x, float y, float w, float h, float r, float lw, uint16_t c, uint8_t a)
{
    if (w <= 0 || h <= 0 || lw <= 0 || a == 0) return;
    float cx = x + w * 0.5f, cy = y + h * 0.5f, hw = w * 0.5f, hh = h * 0.5f;
    int x0 = clampi((int)floorf(x - lw - 1), 0, FB_W), x1 = clampi((int)ceilf(x + w + lw + 1), 0, FB_W);
    int y0 = clampi((int)floorf(y - lw - 1), 0, FB_H), y1 = clampi((int)ceilf(y + h + lw + 1), 0, FB_H);
    float af = a / 255.0f, hl = lw * 0.5f;
    for (int py = y0; py < y1; py++)
        for (int px = x0; px < x1; px++) {
            float d = fabsf(sd_rrect(px + 0.5f, py + 0.5f, cx, cy, hw, hh, r));
            blendpx(px, py, c, clampf(0.5f + hl - d, 0.0f, 1.0f) * af);
        }
}

void gfx_circle(float cx, float cy, float r, uint16_t c, uint8_t a)
{
    if (r <= 0 || a == 0) return;
    int x0 = clampi((int)floorf(cx - r - 1), 0, FB_W), x1 = clampi((int)ceilf(cx + r + 1), 0, FB_W);
    int y0 = clampi((int)floorf(cy - r - 1), 0, FB_H), y1 = clampi((int)ceilf(cy + r + 1), 0, FB_H);
    float af = a / 255.0f;
    for (int py = y0; py < y1; py++)
        for (int px = x0; px < x1; px++) {
            float dx = px + 0.5f - cx, dy = py + 0.5f - cy;
            float d = sqrtf(dx * dx + dy * dy) - r;
            blendpx(px, py, c, clampf(0.5f - d, 0.0f, 1.0f) * af);
        }
}

void gfx_circle_stroke(float cx, float cy, float r, float lw, uint16_t c, uint8_t a)
{
    if (r <= 0 || lw <= 0 || a == 0) return;
    float ro = r + lw;
    int x0 = clampi((int)floorf(cx - ro - 1), 0, FB_W), x1 = clampi((int)ceilf(cx + ro + 1), 0, FB_W);
    int y0 = clampi((int)floorf(cy - ro - 1), 0, FB_H), y1 = clampi((int)ceilf(cy + ro + 1), 0, FB_H);
    float af = a / 255.0f, hl = lw * 0.5f;
    for (int py = y0; py < y1; py++)
        for (int px = x0; px < x1; px++) {
            float dx = px + 0.5f - cx, dy = py + 0.5f - cy;
            float d = fabsf(sqrtf(dx * dx + dy * dy) - r);
            blendpx(px, py, c, clampf(0.5f + hl - d, 0.0f, 1.0f) * af);
        }
}

static void gfx_ellipse_stroke(float cx, float cy, float rx, float ry, float lw, uint16_t c, uint8_t a)
{
    if (lw <= 0) return;
    int x0 = clampi((int)floorf(cx - rx - lw - 1), 0, FB_W), x1 = clampi((int)ceilf(cx + rx + lw + 1), 0, FB_W);
    int y0 = clampi((int)floorf(cy - ry - lw - 1), 0, FB_H), y1 = clampi((int)ceilf(cy + ry + lw + 1), 0, FB_H);
    float af = a / 255.0f, hl = lw * 0.5f;
    for (int py = y0; py < y1; py++)
        for (int px = x0; px < x1; px++) {
            float dx = (px + 0.5f - cx) / rx, dy = (py + 0.5f - cy) / ry;
            float k = sqrtf(dx * dx + dy * dy);
            float d = fabsf(k - 1.0f) * fminf(rx, ry);
            blendpx(px, py, c, clampf(0.5f + hl - d, 0.0f, 1.0f) * af);
        }
}

void gfx_line(float x0, float y0, float x1, float y1, float lw, uint16_t c, uint8_t a)
{
    if (lw <= 0 || a == 0) return;
    float dx = x1 - x0, dy = y1 - y0;
    float len2 = dx * dx + dy * dy;
    float minx = fminf(x0, x1) - lw - 1, maxx = fmaxf(x0, x1) + lw + 1;
    float miny = fminf(y0, y1) - lw - 1, maxy = fmaxf(y0, y1) + lw + 1;
    int ix0 = clampi((int)floorf(minx), 0, FB_W), ix1 = clampi((int)ceilf(maxx), 0, FB_W);
    int iy0 = clampi((int)floorf(miny), 0, FB_H), iy1 = clampi((int)ceilf(maxy), 0, FB_H);
    float af = a / 255.0f, hl = lw * 0.5f;
    for (int py = iy0; py < iy1; py++)
        for (int px = ix0; px < ix1; px++) {
            float qx = px + 0.5f - x0, qy = py + 0.5f - y0;
            float t = len2 > 0.0001f ? clampf((qx * dx + qy * dy) / len2, 0.0f, 1.0f) : 0.0f;
            float ex = qx - t * dx, ey = qy - t * dy;
            float d = sqrtf(ex * ex + ey * ey);
            blendpx(px, py, c, clampf(0.5f + hl - d, 0.0f, 1.0f) * af);
        }
}

void gfx_polyline(const float *pts, int n, float lw, uint16_t c, uint8_t a)
{
    for (int i = 0; i + 1 < n; i++)
        gfx_line(pts[i * 2], pts[i * 2 + 1], pts[i * 2 + 2], pts[i * 2 + 3], lw, c, a);
}

void gfx_arc(float cx, float cy, float r, float a0, float a1, float lw, uint16_t c, uint8_t a)
{
    if (lw <= 0 || a == 0) return;
    float ro = r + lw;
    int x0 = clampi((int)floorf(cx - ro - 1), 0, FB_W), x1 = clampi((int)ceilf(cx + ro + 1), 0, FB_W);
    int y0 = clampi((int)floorf(cy - ro - 1), 0, FB_H), y1 = clampi((int)ceilf(cy + ro + 1), 0, FB_H);
    float af = a / 255.0f, hl = lw * 0.5f;
    float r0 = a0 * (float)M_PI / 180.0f, r1 = a1 * (float)M_PI / 180.0f;
    float e0x = cx + r * cosf(r0), e0y = cy + r * sinf(r0);
    float e1x = cx + r * cosf(r1), e1y = cy + r * sinf(r1);
    for (int py = y0; py < y1; py++)
        for (int px = x0; px < x1; px++) {
            float dx = px + 0.5f - cx, dy = py + 0.5f - cy;
            float ang = atan2f(dy, dx);
            float t0 = r0, t1 = r1;
            while (t1 < t0) t1 += 2.0f * (float)M_PI;
            float ta = ang;
            while (ta < t0) ta += 2.0f * (float)M_PI;
            float d;
            if (ta >= t0 && ta <= t1) d = fabsf(sqrtf(dx * dx + dy * dy) - r);
            else {
                float d0 = sqrtf((px + 0.5f - e0x) * (px + 0.5f - e0x) + (py + 0.5f - e0y) * (py + 0.5f - e0y));
                float d1 = sqrtf((px + 0.5f - e1x) * (px + 0.5f - e1x) + (py + 0.5f - e1y) * (py + 0.5f - e1y));
                d = d0 < d1 ? d0 : d1;
            }
            blendpx(px, py, c, clampf(0.5f + hl - d, 0.0f, 1.0f) * af);
        }
}

void gfx_tri(float x0, float y0, float x1, float y1, float x2, float y2, float lw, uint16_t c, uint8_t a)
{
    (void)lw;
    if (a == 0) return;
    float minx = fminf(x0, fminf(x1, x2)) - 1, maxx = fmaxf(x0, fmaxf(x1, x2)) + 1;
    float miny = fminf(y0, fminf(y1, y2)) - 1, maxy = fmaxf(y0, fmaxf(y1, y2)) + 1;
    int ix0 = clampi((int)floorf(minx), 0, FB_W), ix1 = clampi((int)ceilf(maxx), 0, FB_W);
    int iy0 = clampi((int)floorf(miny), 0, FB_H), iy1 = clampi((int)ceilf(maxy), 0, FB_H);
    float af = a / 255.0f;
    for (int py = iy0; py < iy1; py++)
        for (int px = ix0; px < ix1; px++) {
            float qx = px + 0.5f, qy = py + 0.5f;
            float d0 = ((x1 - x0) * (qy - y0) - (y1 - y0) * (qx - x0));
            float d1 = ((x2 - x1) * (qy - y1) - (y2 - y1) * (qx - x1));
            float d2 = ((x0 - x2) * (qy - y2) - (y0 - y2) * (qx - x2));
            float l0 = hypotf(x1 - x0, y1 - y0), l1 = hypotf(x2 - x1, y2 - y1), l2 = hypotf(x0 - x2, y0 - y2);
            if (l0 < 1e-6f) l0 = 1; if (l1 < 1e-6f) l1 = 1; if (l2 < 1e-6f) l2 = 1;
            d0 /= l0; d1 /= l1; d2 /= l2;
            int inside = (d0 >= 0 && d1 >= 0 && d2 >= 0);
            float dmin = -fminf(d0, fminf(d1, d2));
            if (!inside) dmin = fminf(fabsf(d0), fminf(fabsf(d1), fabsf(d2)));
            blendpx(px, py, c, clampf(0.5f - dmin, 0.0f, 1.0f) * af);
        }
}

/* ---------- vector icons ---------- */
void gfx_icon(int icon, float cx, float cy, float S, uint16_t color, uint8_t alpha)
{
    float lw = fmaxf(1.25f, S * 0.085f);
    float A = alpha / 255.0f;
    switch (icon) {
    case IC_SCREEN:
        gfx_rrect_stroke(cx - 0.8f * S, cy - 0.62f * S, 1.6f * S, 1.04f * S, 0.16f * S, lw, color, alpha);
        gfx_line(cx - 0.32f * S, cy + 0.7f * S, cx + 0.32f * S, cy + 0.7f * S, lw, color, alpha);
        gfx_line(cx - 0.25f * S, cy + 0.42f * S, cx - 0.25f * S, cy + 0.7f * S, lw, color, alpha);
        gfx_line(cx + 0.25f * S, cy + 0.42f * S, cx + 0.25f * S, cy + 0.7f * S, lw, color, alpha);
        break;
    case IC_SPEAKER: {
        gfx_rrect(cx - 0.86f * S, cy - 0.2f * S, 0.36f * S, 0.4f * S, 0.08f * S, color, alpha);
        gfx_tri(cx - 0.56f * S, cy - 0.2f * S, cx - 0.18f * S, cy - 0.55f * S, cx - 0.18f * S, cy + 0.55f * S, lw, color, alpha);
        gfx_tri(cx - 0.56f * S, cy + 0.2f * S, cx - 0.18f * S, cy + 0.55f * S, cx - 0.18f * S, cy - 0.55f * S, lw, color, alpha);
        gfx_arc(cx - 0.1f * S, cy, 0.38f * S, -48, 48, lw, color, alpha);
        gfx_arc(cx - 0.1f * S, cy, 0.68f * S, -48, 48, lw, color, alpha);
        break;
    }
    case IC_SPEAKER_MUTE:
        gfx_rrect(cx - 0.86f * S, cy - 0.2f * S, 0.36f * S, 0.4f * S, 0.08f * S, color, alpha);
        gfx_tri(cx - 0.56f * S, cy - 0.2f * S, cx - 0.18f * S, cy - 0.55f * S, cx - 0.18f * S, cy + 0.55f * S, lw, color, alpha);
        gfx_tri(cx - 0.56f * S, cy + 0.2f * S, cx - 0.18f * S, cy + 0.55f * S, cx - 0.18f * S, cy - 0.55f * S, lw, color, alpha);
        gfx_line(cx + 0.22f * S, cy - 0.22f * S, cx + 0.68f * S, cy + 0.22f * S, lw, color, alpha);
        gfx_line(cx + 0.22f * S, cy + 0.22f * S, cx + 0.68f * S, cy - 0.22f * S, lw, color, alpha);
        break;
    case IC_WIFI:
        gfx_arc(cx, cy + 0.52f * S, 0.32f * S, -138, -42, lw, color, alpha);
        gfx_arc(cx, cy + 0.52f * S, 0.62f * S, -138, -42, lw, color, alpha);
        gfx_arc(cx, cy + 0.52f * S, 0.92f * S, -138, -42, lw, color, alpha);
        gfx_circle(cx, cy + 0.46f * S, 0.13f * S, color, alpha);
        break;
    case IC_ETHERNET:
        gfx_rrect_stroke(cx - 0.82f * S, cy - 0.5f * S, 1.64f * S, 0.96f * S, 0.14f * S, lw, color, alpha);
        for (int i = -1; i <= 1; i++)
            gfx_line(cx + i * 0.3f * S, cy + 0.05f * S, cx + i * 0.3f * S, cy + 0.46f * S, lw, color, alpha);
        gfx_line(cx - 0.62f * S, cy - 0.16f * S, cx + 0.62f * S, cy - 0.16f * S, lw, color, alpha);
        break;
    case IC_BLUETOOTH: {
        gfx_line(cx, cy - 0.88f * S, cx, cy + 0.88f * S, lw, color, alpha);
        const float p1[] = { cx, cy - 0.88f * S, cx + 0.5f * S, cy - 0.44f * S, cx - 0.46f * S, cy + 0.34f * S };
        const float p2[] = { cx, cy + 0.88f * S, cx + 0.5f * S, cy + 0.44f * S, cx - 0.46f * S, cy - 0.34f * S };
        gfx_polyline(p1, 3, lw, color, alpha);
        gfx_polyline(p2, 3, lw, color, alpha);
        break;
    }
    case IC_KEYBOARD:
        gfx_rrect_stroke(cx - 0.9f * S, cy - 0.58f * S, 1.8f * S, 1.16f * S, 0.18f * S, lw, color, alpha);
        for (int ry = 0; ry < 2; ry++)
            for (int i = 0; i < 4; i++)
                gfx_circle(cx + (-0.54f + i * 0.36f) * S, cy + (-0.24f + ry * 0.26f) * S, fmaxf(1.0f, 0.075f * S), color, alpha);
        gfx_line(cx - 0.42f * S, cy + 0.32f * S, cx + 0.42f * S, cy + 0.32f * S, lw, color, alpha);
        break;
    case IC_PLUG:
        gfx_rrect_stroke(cx - 0.46f * S, cy - 0.08f * S, 0.92f * S, 0.56f * S, 0.12f * S, lw, color, alpha);
        gfx_line(cx - 0.24f * S, cy - 0.36f * S, cx - 0.24f * S, cy - 0.78f * S, lw, color, alpha);
        gfx_line(cx + 0.24f * S, cy - 0.36f * S, cx + 0.24f * S, cy - 0.78f * S, lw, color, alpha);
        gfx_line(cx, cy + 0.48f * S, cx, cy + 0.86f * S, lw, color, alpha);
        break;
    case IC_BATTERY:
        gfx_rrect_stroke(cx - 0.86f * S, cy - 0.42f * S, 1.5f * S, 0.84f * S, 0.14f * S, lw, color, alpha);
        gfx_rrect(cx + 0.7f * S, cy - 0.18f * S, 0.18f * S, 0.36f * S, 0.05f * S, color, alpha);
        break;
    case IC_CLOCK:
        gfx_circle_stroke(cx, cy, 0.78f * S, lw, color, alpha);
        gfx_line(cx, cy, cx, cy - 0.48f * S, lw, color, alpha);
        gfx_line(cx, cy, cx + 0.36f * S, cy + 0.14f * S, lw, color, alpha);
        break;
    case IC_INFO:
        gfx_circle_stroke(cx, cy, 0.8f * S, lw, color, alpha);
        gfx_circle(cx, cy - 0.38f * S, fmaxf(1.0f, 0.095f * S), color, alpha);
        gfx_line(cx, cy - 0.1f * S, cx, cy + 0.42f * S, lw, color, alpha);
        break;
    case IC_SUN:
        gfx_circle(cx, cy, 0.32f * S, color, alpha);
        for (int i = 0; i < 8; i++) {
            float a = i * (float)M_PI / 4.0f;
            gfx_line(cx + cosf(a) * 0.52f * S, cy + sinf(a) * 0.52f * S,
                     cx + cosf(a) * 0.84f * S, cy + sinf(a) * 0.84f * S, lw, color, alpha);
        }
        break;
    case IC_MOON: {
        int x0 = clampi((int)floorf(cx - 0.9f * S), 0, FB_W), x1 = clampi((int)ceilf(cx + 0.9f * S), 0, FB_W);
        int y0 = clampi((int)floorf(cy - 0.9f * S), 0, FB_H), y1 = clampi((int)ceilf(cy + 0.9f * S), 0, FB_H);
        for (int py = y0; py < y1; py++)
            for (int px = x0; px < x1; px++) {
                float qx = px + 0.5f, qy = py + 0.5f;
                float d1 = hypotf(qx - (cx - 0.08f * S), qy - cy) - 0.72f * S;
                float d2 = hypotf(qx - (cx + 0.34f * S), qy - (cy - 0.18f * S)) - 0.6f * S;
                float d = d1 > -d2 ? d1 : -d2;
                blendpx(px, py, color, clampf(0.5f - d, 0.0f, 1.0f) * A);
            }
        break;
    }
    case IC_GLOBE:
    case IC_LANG:
        gfx_circle_stroke(cx, cy, 0.8f * S, lw, color, alpha);
        gfx_ellipse_stroke(cx, cy, 0.36f * S, 0.8f * S, lw * 0.9f, color, alpha);
        gfx_line(cx - 0.8f * S, cy, cx + 0.8f * S, cy, lw * 0.9f, color, alpha);
        break;
    case IC_STORAGE:
        gfx_rrect_stroke(cx - 0.88f * S, cy - 0.52f * S, 1.76f * S, 1.04f * S, 0.16f * S, lw, color, alpha);
        gfx_circle_stroke(cx - 0.32f * S, cy, 0.28f * S, lw, color, alpha);
        gfx_line(cx + 0.12f * S, cy - 0.18f * S, cx + 0.55f * S, cy - 0.18f * S, lw, color, alpha);
        gfx_line(cx + 0.12f * S, cy + 0.18f * S, cx + 0.55f * S, cy + 0.18f * S, lw, color, alpha);
        break;
    case IC_POWER:
        gfx_arc(cx, cy + 0.04f * S, 0.58f * S, -58, 238, lw, color, alpha);
        gfx_line(cx, cy - 0.76f * S, cx, cy + 0.08f * S, lw, color, alpha);
        break;
    case IC_REBOOT:
        gfx_arc(cx, cy, 0.66f * S, 30, 300, lw, color, alpha);
        {
            float a = 30.0f * (float)M_PI / 180.0f;
            float ex = cx + cosf(a) * 0.66f * S, ey = cy + sinf(a) * 0.66f * S;
            gfx_tri(ex + 0.28f * S, ey - 0.05f * S, ex - 0.12f * S, ey - 0.34f * S, ex - 0.05f * S, ey + 0.22f * S, lw, color, alpha);
        }
        break;
    case IC_LOCK:
        gfx_rrect(cx - 0.56f * S, cy - 0.02f * S, 1.12f * S, 0.86f * S, 0.14f * S, color, alpha);
        gfx_arc(cx, cy - 0.04f * S, 0.36f * S, 180, 360, lw * 1.15f, color, alpha);
        break;
    case IC_HOME: {
        const float roof[] = { cx - 0.58f * S, cy - 0.02f * S, cx, cy - 0.58f * S, cx + 0.58f * S, cy - 0.02f * S };
        gfx_polyline(roof, 3, lw * 1.35f, color, alpha);
        gfx_line(cx - 0.42f * S, cy - 0.04f * S, cx - 0.42f * S, cy + 0.54f * S, lw * 1.15f, color, alpha);
        gfx_line(cx + 0.42f * S, cy - 0.04f * S, cx + 0.42f * S, cy + 0.54f * S, lw * 1.15f, color, alpha);
        gfx_line(cx - 0.42f * S, cy + 0.54f * S, cx + 0.42f * S, cy + 0.54f * S, lw * 1.15f, color, alpha);
        gfx_rrect(cx - 0.12f * S, cy + 0.20f * S, 0.24f * S, 0.34f * S, 0.03f * S, color, alpha);
        break;
    }
    case IC_GEAR:
        gfx_circle_stroke(cx, cy, 0.47f * S, lw * 1.9f, color, alpha);
        gfx_circle_stroke(cx, cy, 0.15f * S, lw * 1.1f, color, alpha);
        for (int i = 0; i < 8; i++) {
            float a = i * (float)M_PI / 4.0f + 0.39f;
            float ux = cosf(a), uy = sinf(a);
            float x0 = cx + ux * 0.46f * S, y0 = cy + uy * 0.46f * S;
            float x1 = cx + ux * 0.80f * S, y1 = cy + uy * 0.80f * S;
            gfx_line(x0, y0, x1, y1, lw * 3.2f, color, alpha);
            gfx_circle(x1, y1, lw * 1.4f, color, alpha);
        }
        break;
    case IC_ARROW_RIGHT: {
        const float p[] = { cx - 0.32f * S, cy - 0.58f * S, cx + 0.3f * S, cy, cx - 0.32f * S, cy + 0.58f * S };
        gfx_polyline(p, 3, lw * 1.15f, color, alpha);
        break;
    }
    case IC_ARROW_LEFT: {
        const float p[] = { cx + 0.32f * S, cy - 0.58f * S, cx - 0.3f * S, cy, cx + 0.32f * S, cy + 0.58f * S };
        gfx_polyline(p, 3, lw * 1.15f, color, alpha);
        break;
    }
    case IC_ARROW_UP: {
        const float p[] = { cx - 0.58f * S, cy + 0.32f * S, cx, cy - 0.3f * S, cx + 0.58f * S, cy + 0.32f * S };
        gfx_polyline(p, 3, lw * 1.15f, color, alpha);
        break;
    }
    case IC_ARROW_DOWN: {
        const float p[] = { cx - 0.58f * S, cy - 0.32f * S, cx, cy + 0.3f * S, cx + 0.58f * S, cy - 0.32f * S };
        gfx_polyline(p, 3, lw * 1.15f, color, alpha);
        break;
    }
    case IC_CHECK: {
        const float p[] = { cx - 0.55f * S, cy + 0.02f * S, cx - 0.14f * S, cy + 0.44f * S, cx + 0.62f * S, cy - 0.42f * S };
        gfx_polyline(p, 3, lw * 1.25f, color, alpha);
        break;
    }
    case IC_BOLT: {
        const float p[] = { cx + 0.14f * S, cy - 0.72f * S, cx - 0.26f * S, cy + 0.06f * S, cx + 0.08f * S, cy + 0.06f * S, cx - 0.14f * S, cy + 0.72f * S };
        gfx_polyline(p, 4, lw * 1.3f, color, alpha);
        break;
    }
    case IC_WARN:
        gfx_tri(cx, cy - 0.7f * S, cx - 0.8f * S, cy + 0.62f * S, cx + 0.8f * S, cy + 0.62f * S, lw, color, alpha);
        gfx_line(cx, cy - 0.2f * S, cx, cy + 0.24f * S, lw, color, alpha);
        gfx_circle(cx, cy + 0.44f * S, fmaxf(1.0f, 0.075f * S), color, alpha);
        break;
    case IC_SHIELD: {
        const float p[] = { cx, cy - 0.78f * S, cx + 0.68f * S, cy - 0.5f * S, cx + 0.62f * S, cy + 0.18f * S, cx, cy + 0.82f * S, cx - 0.62f * S, cy + 0.18f * S, cx - 0.68f * S, cy - 0.5f * S, cx, cy - 0.78f * S };
        gfx_polyline(p, 6, lw, color, alpha);
        break;
    }
    case IC_BRIGHT:
        gfx_circle(cx, cy, 0.42f * S, color, alpha);
        for (int i = 0; i < 8; i++) {
            float a = i * (float)M_PI / 4.0f + 0.39f;
            gfx_line(cx + cosf(a) * 0.6f * S, cy + sinf(a) * 0.6f * S,
                     cx + cosf(a) * 0.84f * S, cy + sinf(a) * 0.84f * S, lw, color, alpha);
        }
        break;
    default:
        gfx_circle_stroke(cx, cy, 0.7f * S, lw, color, alpha);
        break;
    }
}

/* ---------- text ---------- */
static stbtt_fontinfo g_font;
static stbtt_fontinfo g_font_fb;
static stbtt_fontinfo g_font_fb2;
static int g_font_ok = 0;
static int g_font_fb_ok = 0;
static int g_font_fb2_ok = 0;
static unsigned char *g_ttf = NULL;
static unsigned char *g_ttf_fb = NULL;
static unsigned char *g_ttf_fb2 = NULL;
static size_t g_ttf_len = 0, g_ttf_fb_len = 0, g_ttf_fb2_len = 0;
static char g_fb2_path[1024] = "";
static int g_ascent = 0, g_descent = 0, g_linegap = 0;
static void glyph_cache_clear(void);

/* Font files are mapped read-only instead of copied into the heap: the
 * glyph tables are demand-paged and the pages stay reclaimable. */
static void font_unmap(unsigned char **buf, size_t *len)
{
    if (*buf && *len) munmap(*buf, *len);
    *buf = NULL;
    *len = 0;
}

static int font_load_buf(const char *path, stbtt_fontinfo *fi, unsigned char **outbuf,
                         size_t *outlen, int *asc, int *desc, int *gap)
{
    if (!path || !*path) return -1;
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return -1;
    struct stat st;
    if (fstat(fd, &st) != 0 || st.st_size <= 0) { close(fd); return -1; }
    size_t sz = (size_t)st.st_size;
    unsigned char *buf = (unsigned char *)mmap(NULL, sz, PROT_READ, MAP_PRIVATE, fd, 0);
    close(fd);
    if (buf == MAP_FAILED) return -1;
    int off = stbtt_GetFontOffsetForIndex(buf, 0);
    if (off < 0 || !stbtt_InitFont(fi, buf, off)) { munmap(buf, sz); return -1; }
    stbtt_GetFontVMetrics(fi, asc, desc, gap);
    font_unmap(outbuf, outlen);
    *outbuf = buf;
    *outlen = sz;
    return 0;
}

static int fallback2_ensure(void);

int gfx_font_load(const char *path)
{
    stbtt_fontinfo tmp;
    unsigned char *buf = g_ttf;
    size_t len = g_ttf_len;
    int asc = g_ascent, desc = g_descent, gap = g_linegap;
    if (font_load_buf(path, &tmp, &buf, &len, &asc, &desc, &gap) != 0) return -1;
    g_font = tmp;
    g_ttf = buf;
    g_ttf_len = len;
    g_ascent = asc;
    g_descent = desc;
    g_linegap = gap;
    g_font_ok = 1;
    glyph_cache_clear();
    return 0;
}

int gfx_font_set_fallback(const char *path)
{
    stbtt_fontinfo tmp;
    unsigned char *buf = g_ttf_fb;
    size_t len = g_ttf_fb_len;
    int asc = 0, desc = 0, gap = 0;
    if (font_load_buf(path, &tmp, &buf, &len, &asc, &desc, &gap) != 0) {
        g_font_fb_ok = 0;
        return -1;
    }
    g_font_fb = tmp;
    g_ttf_fb = buf;
    g_ttf_fb_len = len;
    g_font_fb_ok = 1;
    glyph_cache_clear();
    return 0;
}

/* Secondary fallback (Nerd symbols) is only loaded when a glyph actually
 * needs it, so terminals with plenty of CJK/ASCII text never touch it. */
static int fallback2_ensure(void)
{
    if (g_font_fb2_ok) return 1;
    if (!g_fb2_path[0]) return 0;
    stbtt_fontinfo tmp;
    unsigned char *buf = g_ttf_fb2;
    size_t len = g_ttf_fb2_len;
    int asc = 0, desc = 0, gap = 0;
    if (font_load_buf(g_fb2_path, &tmp, &buf, &len, &asc, &desc, &gap) != 0) {
        g_font_fb2_ok = 0;
        return 0;
    }
    g_font_fb2 = tmp;
    g_ttf_fb2 = buf;
    g_ttf_fb2_len = len;
    g_font_fb2_ok = 1;
    return 1;
}

int gfx_font_set_fallback2(const char *path)
{
    int changed = 0;
    if (path && *path) {
        if (strcmp(g_fb2_path, path) != 0) changed = 1;
        snprintf(g_fb2_path, sizeof(g_fb2_path), "%s", path);
    } else {
        if (g_fb2_path[0]) changed = 1;
        g_fb2_path[0] = 0;
    }
    if (changed) {
        font_unmap(&g_ttf_fb2, &g_ttf_fb2_len);
        g_font_fb2_ok = 0;
        glyph_cache_clear();
    }
    /* Loaded lazily on first missing glyph (or immediately only if empty). */
    if (!g_fb2_path[0]) return -1;
    return 0;
}

typedef struct {
    uint32_t key;
    int w, h, xoff, yoff;
    float adv;
    unsigned char *bm;
} Glyph;
#define GCACHE 1024
static Glyph g_gcache[GCACHE];

static void glyph_cache_clear(void)
{
    for (int i = 0; i < GCACHE; i++) {
        if (g_gcache[i].bm) stbtt_FreeBitmap(g_gcache[i].bm, NULL);
    }
    memset(g_gcache, 0, sizeof(g_gcache));
}

static const char *utf8_next(const char *s, uint32_t *out)
{
    const unsigned char *p = (const unsigned char *)s;
    uint32_t c = *p++;
    if (c == 0) { *out = 0; return (const char *)p - 1; }
    if (c < 0x80) { *out = c; return (const char *)p; }
    if ((c & 0xE0) == 0xC0 && (p[0] & 0xC0) == 0x80) {
        c = ((c & 0x1F) << 6) | (p[0] & 0x3F); p += 1;
    } else if ((c & 0xF0) == 0xE0 && (p[0] & 0xC0) == 0x80 && (p[1] & 0xC0) == 0x80) {
        c = ((c & 0x0F) << 12) | ((p[0] & 0x3F) << 6) | (p[1] & 0x3F); p += 2;
    } else if ((c & 0xF8) == 0xF0 && (p[0] & 0xC0) == 0x80 && (p[1] & 0xC0) == 0x80 && (p[2] & 0xC0) == 0x80) {
        c = ((c & 0x07) << 18) | ((p[0] & 0x3F) << 12) | ((p[1] & 0x3F) << 6) | (p[2] & 0x3F); p += 3;
    } else {
        c = '?';
    }
    *out = c;
    return (const char *)p;
}

static Glyph *glyph_get(uint32_t cp, float px)
{
    if (!g_font_ok) return NULL;
    int sq = (int)lroundf(px * 4.0f);
    if (sq < 1) sq = 1;
    if (sq > 511) sq = 511;
    uint32_t key = (cp << 9) | (uint32_t)sq;
    uint32_t h = (key * 2654435761u) & (GCACHE - 1);
    Glyph *g = NULL;
    for (int i = 0; i < GCACHE; i++) {
        Glyph *p = &g_gcache[(h + i) & (GCACHE - 1)];
        if (p->key == key) return p;
        if (p->key == 0) { g = p; break; }
    }
    if (!g) {
        /* Cache full: recycle the hash slot (glyph bitmaps are only used
         * during the current draw call, so eviction is always safe). */
        g = &g_gcache[h];
        if (g->bm) stbtt_FreeBitmap(g->bm, NULL);
        memset(g, 0, sizeof(*g));
    }
    stbtt_fontinfo *fi = &g_font;
    if (stbtt_FindGlyphIndex(&g_font, (int)cp) == 0) {
        int found = 0;
        if (g_font_fb_ok && stbtt_FindGlyphIndex(&g_font_fb, (int)cp) != 0) {
            fi = &g_font_fb;
            found = 1;
        }
        if (!found && fallback2_ensure() && stbtt_FindGlyphIndex(&g_font_fb2, (int)cp) != 0)
            fi = &g_font_fb2;
    }
    float scale = stbtt_ScaleForPixelHeight(fi, (float)sq / 4.0f);
    int adv = 0, lsb = 0;
    stbtt_GetCodepointHMetrics(fi, (int)cp, &adv, &lsb);
    g->key = key;
    g->adv = adv * scale;
    g->w = g->h = g->xoff = g->yoff = 0;
    g->bm = NULL;
    if (cp >= 32) {
        int w = 0, hh = 0, xo = 0, yo = 0;
        unsigned char *bm = stbtt_GetCodepointBitmap(fi, 0, scale, (int)cp, &w, &hh, &xo, &yo);
        g->w = w; g->h = hh; g->xoff = xo; g->yoff = yo; g->bm = bm;
    }
    return g;
}

int gfx_text_w(const char *utf8, float px)
{
    if (!g_font_ok || !utf8) return 0;
    px *= g_text_scale;
    float w = 0;
    uint32_t cp;
    while (*utf8) {
        utf8 = utf8_next(utf8, &cp);
        if (!cp) break;
        Glyph *g = glyph_get(cp, px);
        if (g) w += g->adv;
    }
    return (int)lroundf(w);
}

int gfx_text_h(float px)
{
    px *= g_text_scale;
    if (!g_font_ok) return (int)px;
    float scale = stbtt_ScaleForPixelHeight(&g_font, px);
    return (int)lroundf((g_ascent - g_descent) * scale);
}

void gfx_text(int x, int y, const char *utf8, float px, uint16_t color, uint8_t alpha, int align)
{
    if (!g_font_ok || !utf8 || alpha == 0) return;
    float spx = px * g_text_scale;
    int w = gfx_text_w(utf8, px);
    px = spx;
    float pen = x;
    if (align == 1) pen -= w * 0.5f;
    else if (align == 2) pen -= (float)w;
    float scale = stbtt_ScaleForPixelHeight(&g_font, px);
    int base = y + (int)lroundf(g_ascent * scale);
    float af = alpha / 255.0f;
    uint32_t cp;
    while (*utf8) {
        utf8 = utf8_next(utf8, &cp);
        if (!cp) break;
        Glyph *g = glyph_get(cp, px);
        if (!g) continue;
        if (g->bm && g->w > 0 && g->h > 0) {
            int gx = (int)lroundf(pen) + g->xoff;
            int gy = base + g->yoff;
            for (int j = 0; j < g->h; j++) {
                int py = gy + j;
                if ((unsigned)py >= FB_H) continue;
                const unsigned char *row = g->bm + j * g->w;
                for (int i = 0; i < g->w; i++) {
                    int pxp = gx + i;
                    if ((unsigned)pxp >= FB_W) continue;
                    unsigned char cov = row[i];
                    if (!cov) continue;
                    float ca = cov / 255.0f;
                    /* Stronger antialias coverage + a tiny horizontal support
                     * so small UI glyphs stay crisp and readable at 320x170. */
                    float a = fminf(1.0f, ca * 1.18f);
                    blendpx(pxp, py, color, a * af);
                    if (px <= 22.0f && ca > 0.08f)
                        blendpx(pxp + 1, py, color, fminf(0.28f, ca * 0.24f) * af);
                }
            }
        }
        pen += g->adv;
    }
}

void gfx_text_fit(int x, int y, const char *utf8, float px, float max_w, uint16_t color, uint8_t alpha, int align)
{
    if (!utf8) return;
    float spx = px * g_text_scale;
    if (gfx_text_w(utf8, px) <= max_w) {
        gfx_text(x, y, utf8, px, color, alpha, align);
        return;
    }
    char buf[512];
    size_t len = 0;
    float w = 0;
    const char *p = utf8;
    uint32_t cp;
    Glyph *eg = glyph_get(0x2026, spx);
    float ell_w = eg ? eg->adv : spx;
    while (*p) {
        const char *start = p;
        p = utf8_next(p, &cp);
        Glyph *g = glyph_get(cp, spx);
        float adv = g ? g->adv : 0;
        if (w + adv + ell_w > max_w) break;
        size_t gl = (size_t)(p - start);
        if (len + gl + 4 >= sizeof(buf)) break;
        memcpy(buf + len, start, gl);
        len += gl;
        buf[len] = 0;
        w += adv;
    }
    memcpy(buf + len, "\xE2\x80\xA6", 4);
    gfx_text(x, y, buf, px, color, alpha, align);
}

int gfx_wrap(const char *utf8, float px, float max_w, char lines[][128], int max_lines)
{
    if (!utf8 || max_lines <= 0) return 0;
    /* wrap uses its own glyph metrics with unscaled px; scaled below via spx */
    float spx = px * g_text_scale;
    char cur[128];
    size_t cl = 0;
    float cw = 0;
    int n = 0;
    const char *p = utf8;
    while (*p && n < max_lines) {
        const char *start = p;
        uint32_t cp;
        p = utf8_next(p, &cp);
        if (cp == '\n') {
            cur[cl] = 0;
            snprintf(lines[n], 128, "%s", cur);
            n++; cl = 0; cw = 0; continue;
        }
        Glyph *g = glyph_get(cp, spx);
        float adv = g ? g->adv : 0;
        size_t gl = (size_t)(p - start);
        if (cw + adv > max_w && cl > 0) {
            cur[cl] = 0;
            snprintf(lines[n], 128, "%s", cur);
            n++; cl = 0; cw = 0;
            if (n >= max_lines) break;
        }
        if (cl + gl + 1 >= sizeof(cur)) continue;
        memcpy(cur + cl, start, gl);
        cl += gl; cw += adv;
    }
    if (cl > 0 && n < max_lines) {
        cur[cl] = 0;
        snprintf(lines[n], 128, "%s", cur);
        n++;
    }
    if (*p && n == max_lines && n > 0) {
        /* mark truncation */
        size_t l = strlen(lines[n - 1]);
        if (l + 4 < 128) memcpy(lines[n - 1] + l, "\xE2\x80\xA6", 4);
    }
    return n;
}

/* ---------- images ---------- */
GfxImage *gfx_image_load(const char *path, int size)
{
    if (!path || size <= 0) return NULL;
    int w = 0, h = 0, n = 0;
    unsigned char *src = stbi_load(path, &w, &h, &n, 4);
    if (!src || w <= 0 || h <= 0) { if (src) stbi_image_free(src); return NULL; }
    GfxImage *im = (GfxImage *)calloc(1, sizeof(GfxImage));
    im->w = size; im->h = size;
    im->px = (unsigned char *)calloc((size_t)size * size * 4, 1);
    if (!im->px) { stbi_image_free(src); free(im); return NULL; }
    /* fit preserving aspect */
    float sc = fminf((float)size / w, (float)size / h);
    int fw = (int)lroundf(w * sc), fh = (int)lroundf(h * sc);
    if (fw < 1) fw = 1;
    if (fh < 1) fh = 1;
    int ox = (size - fw) / 2, oy = (size - fh) / 2;
    for (int dy = 0; dy < fh; dy++) {
        int sy0 = (int)((long)dy * h / fh), sy1 = (int)((long)(dy + 1) * h / fh);
        if (sy1 <= sy0) sy1 = sy0 + 1;
        if (sy1 > h) sy1 = h;
        for (int dx = 0; dx < fw; dx++) {
            int sx0 = (int)((long)dx * w / fw), sx1 = (int)((long)(dx + 1) * w / fw);
            if (sx1 <= sx0) sx1 = sx0 + 1;
            if (sx1 > w) sx1 = w;
            float sum_a = 0, sum_r = 0, sum_g = 0, sum_b = 0;
            int cnt = 0;
            for (int sy = sy0; sy < sy1; sy++) {
                const unsigned char *row = src + ((size_t)sy * w + sx0) * 4;
                for (int sx = sx0; sx < sx1; sx++, row += 4) {
                    float a = row[3] / 255.0f;
                    sum_a += a; sum_r += row[0] * a; sum_g += row[1] * a; sum_b += row[2] * a;
                    cnt++;
                }
            }
            unsigned char *out = im->px + ((size_t)(oy + dy) * size + (ox + dx)) * 4;
            if (cnt > 0 && sum_a > 0.001f) {
                out[0] = (unsigned char)clampf(sum_r / sum_a, 0, 255);
                out[1] = (unsigned char)clampf(sum_g / sum_a, 0, 255);
                out[2] = (unsigned char)clampf(sum_b / sum_a, 0, 255);
                out[3] = (unsigned char)clampf(sum_a / cnt * 255.0f, 0, 255);
            }
        }
    }
    stbi_image_free(src);
    return im;
}

void gfx_image_free(GfxImage *im)
{
    if (!im) return;
    free(im->px);
    free(im);
}

static void image_draw_impl(const GfxImage *im, float x, float y, float w, float h, uint8_t alpha, uint16_t tint, int tinted)
{
    if (!im || !im->px || alpha == 0 || w <= 0 || h <= 0) return;
    int x0 = (int)floorf(x), y0 = (int)floorf(y), x1 = (int)ceilf(x + w), y1 = (int)ceilf(y + h);
    if (x0 < 0) x0 = 0; if (y0 < 0) y0 = 0; if (x1 > FB_W) x1 = FB_W; if (y1 > FB_H) y1 = FB_H;
    if (g_clip_on) { if (x0 < g_clip_x0) x0 = g_clip_x0; if (y0 < g_clip_y0) y0 = g_clip_y0; if (x1 > g_clip_x1) x1 = g_clip_x1; if (y1 > g_clip_y1) y1 = g_clip_y1; }
    float af = alpha / 255.0f;
    float sx = (float)im->w / w, sy = (float)im->h / h;
    int tr = 0, tg = 0, tb = 0;
    if (tinted) unpack565(tint, &tr, &tg, &tb);
    for (int py = y0; py < y1; py++) {
        float fy = ((py + 0.5f) - y) * sy - 0.5f;
        int iy = (int)floorf(fy);
        float ty = fy - iy;
        int ya = clampi(iy, 0, im->h - 1), yb = clampi(iy + 1, 0, im->h - 1);
        for (int px = x0; px < x1; px++) {
            float fx = ((px + 0.5f) - x) * sx - 0.5f;
            int ix = (int)floorf(fx);
            float tx = fx - ix;
            int xa = clampi(ix, 0, im->w - 1), xb = clampi(ix + 1, 0, im->w - 1);
            const unsigned char *p00 = im->px + ((size_t)ya * im->w + xa) * 4;
            const unsigned char *p10 = im->px + ((size_t)ya * im->w + xb) * 4;
            const unsigned char *p01 = im->px + ((size_t)yb * im->w + xa) * 4;
            const unsigned char *p11 = im->px + ((size_t)yb * im->w + xb) * 4;
            float w00 = (1 - tx) * (1 - ty), w10 = tx * (1 - ty), w01 = (1 - tx) * ty, w11 = tx * ty;
            float a = (p00[3] * w00 + p10[3] * w10 + p01[3] * w01 + p11[3] * w11) / 255.0f;
            if (a <= 0.004f) continue;
            float r = p00[0] * w00 + p10[0] * w10 + p01[0] * w01 + p11[0] * w11;
            float g = p00[1] * w00 + p10[1] * w10 + p01[1] * w01 + p11[1] * w11;
            float b = p00[2] * w00 + p10[2] * w10 + p01[2] * w01 + p11[2] * w11;
            if (tinted) {
                float lum = (0.30f * r + 0.59f * g + 0.11f * b) / 255.0f;
                float k = 0.25f + 0.75f * lum;
                r = tr * k; g = tg * k; b = tb * k;
            }
            int dr, dg, db;
            unpack565(g_fb[py * FB_W + px], &dr, &dg, &db);
            float ca = a * af;
            int rr = (int)(r * ca + dr * (1 - ca));
            int gg = (int)(g * ca + dg * (1 - ca));
            int bb = (int)(b * ca + db * (1 - ca));
            g_fb[py * FB_W + px] = (uint16_t)(((rr & 0xF8) << 8) | ((gg & 0xFC) << 3) | (bb >> 3));
        }
    }
}

void gfx_image_draw(const GfxImage *im, float x, float y, float w, float h, uint8_t alpha)
{
    image_draw_impl(im, x, y, w, h, alpha, 0, 0);
}

void gfx_image_draw_tinted(const GfxImage *im, float x, float y, float w, float h, uint8_t alpha, uint16_t tint)
{
    image_draw_impl(im, x, y, w, h, alpha, tint, 1);
}

/* Rotated bilinear image draw used by the iOS-style wiggle edit mode. */
void gfx_image_draw_rotated_tinted(const GfxImage *im, float cx, float cy, float w, float h,
                                   float deg, uint8_t alpha, uint16_t tint, int tinted)
{
    if (!im || !im->px || alpha == 0 || w <= 0 || h <= 0) return;
    float rad = deg * (float)M_PI / 180.0f;
    float co = cosf(rad), si = sinf(rad);
    float hw = w * 0.5f, hh = h * 0.5f;
    float ex = fabsf(co) * hw + fabsf(si) * hh + 1.0f;
    float ey = fabsf(si) * hw + fabsf(co) * hh + 1.0f;
    int x0 = (int)floorf(cx - ex), y0 = (int)floorf(cy - ey);
    int x1 = (int)ceilf(cx + ex), y1 = (int)ceilf(cy + ey);
    if (x0 < 0) x0 = 0; if (y0 < 0) y0 = 0;
    if (x1 > FB_W) x1 = FB_W; if (y1 > FB_H) y1 = FB_H;
    if (g_clip_on) {
        if (x0 < g_clip_x0) x0 = g_clip_x0; if (y0 < g_clip_y0) y0 = g_clip_y0;
        if (x1 > g_clip_x1) x1 = g_clip_x1; if (y1 > g_clip_y1) y1 = g_clip_y1;
    }
    float af = alpha / 255.0f;
    int tr = 0, tg = 0, tb = 0;
    if (tinted) unpack565(tint, &tr, &tg, &tb);
    for (int py = y0; py < y1; py++) {
        for (int px = x0; px < x1; px++) {
            float dx = (px + 0.5f) - cx, dy = (py + 0.5f) - cy;
            float u = co * dx + si * dy;
            float v = -si * dx + co * dy;
            if (u < -hw || u >= hw || v < -hh || v >= hh) continue;
            float fx = (u + hw) / w * (float)im->w - 0.5f;
            float fy = (v + hh) / h * (float)im->h - 0.5f;
            int ix = (int)floorf(fx), iy = (int)floorf(fy);
            float tx = fx - ix, ty = fy - iy;
            int xa = clampi(ix, 0, im->w - 1), xb = clampi(ix + 1, 0, im->w - 1);
            int ya = clampi(iy, 0, im->h - 1), yb = clampi(iy + 1, 0, im->h - 1);
            const unsigned char *p00 = im->px + ((size_t)ya * im->w + xa) * 4;
            const unsigned char *p10 = im->px + ((size_t)ya * im->w + xb) * 4;
            const unsigned char *p01 = im->px + ((size_t)yb * im->w + xa) * 4;
            const unsigned char *p11 = im->px + ((size_t)yb * im->w + xb) * 4;
            float w00 = (1 - tx) * (1 - ty), w10 = tx * (1 - ty), w01 = (1 - tx) * ty, w11 = tx * ty;
            float a = (p00[3] * w00 + p10[3] * w10 + p01[3] * w01 + p11[3] * w11) / 255.0f;
            if (a <= 0.004f) continue;
            float r = p00[0] * w00 + p10[0] * w10 + p01[0] * w01 + p11[0] * w11;
            float g = p00[1] * w00 + p10[1] * w10 + p01[1] * w01 + p11[1] * w11;
            float b = p00[2] * w00 + p10[2] * w10 + p01[2] * w01 + p11[2] * w11;
            if (tinted) {
                float lum = (0.30f * r + 0.59f * g + 0.11f * b) / 255.0f;
                float k = 0.25f + 0.75f * lum;
                r = tr * k; g = tg * k; b = tb * k;
            }
            uint16_t col = (uint16_t)((((int)r & 0xF8) << 8) | (((int)g & 0xFC) << 3) | ((int)b >> 3));
            blendpx(px, py, col, fminf(1.0f, a * af));
        }
    }
}

int gfx_save_ppm(const char *path)
{
    FILE *f = fopen(path, "wb");
    if (!f) return -1;
    fprintf(f, "P6\n%d %d\n255\n", FB_W, FB_H);
    for (int i = 0; i < FB_W * FB_H; i++) {
        int r, g, b;
        unpack565(g_fb[i], &r, &g, &b);
        unsigned char rgb[3] = { (unsigned char)r, (unsigned char)g, (unsigned char)b };
        fwrite(rgb, 1, 3, f);
    }
    fclose(f);
    return 0;
}
