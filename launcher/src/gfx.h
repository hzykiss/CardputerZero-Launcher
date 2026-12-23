#ifndef ZERO_LAUNCHER_GFX_H
#define ZERO_LAUNCHER_GFX_H

#include <stdint.h>
#include <stddef.h>

#define FB_W 320
#define FB_H 170

/* ---- colors (RGB565) ---- */
#define RGB565(r, g, b) ((uint16_t)((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | ((b) >> 3)))
extern uint16_t C_BG, C_BG_BOT, C_BAR, C_BAR_EDGE, C_CARD, C_CARD_EDGE;
extern uint16_t C_HL, C_HL_EDGE, C_SEL, C_ACCENT, C_ACCENT_D, C_TEXT, C_DIM;
extern uint16_t C_DIMMER, C_FAINT, C_YELLOW, C_GREEN, C_RED, C_ORANGE, C_KEY, C_KEY_TXT;

/* ---- framebuffer ---- */
extern uint16_t g_fb[FB_W * FB_H];

void     gfx_theme_set(int light);
void     gfx_set_text_scale(float s);
void     gfx_set_clip(float x, float y, float w, float h);
void     gfx_reset_clip(void);
void     gfx_clear(uint16_t color);
void     gfx_gradient(uint16_t top, uint16_t bottom);
uint16_t gfx_mix(uint16_t dst, uint16_t src, uint8_t a);
uint16_t gfx_dim(uint16_t c, uint8_t a);

/* ---- primitives (float coords, 1px AA) ---- */
void gfx_fill_rect(float x, float y, float w, float h, uint16_t c);
void gfx_blend_rect_rgb(float x, float y, float w, float h, uint16_t c, uint8_t a);
void gfx_rrect(float x, float y, float w, float h, float r, uint16_t c, uint8_t a);
void gfx_rrect_stroke(float x, float y, float w, float h, float r, float lw, uint16_t c, uint8_t a);
void gfx_circle(float cx, float cy, float r, uint16_t c, uint8_t a);
void gfx_circle_stroke(float cx, float cy, float r, float lw, uint16_t c, uint8_t a);
void gfx_arc(float cx, float cy, float r, float a0, float a1, float lw, uint16_t c, uint8_t a);
void gfx_line(float x0, float y0, float x1, float y1, float lw, uint16_t c, uint8_t a);
void gfx_polyline(const float *pts, int n, float lw, uint16_t c, uint8_t a);
void gfx_tri(float x0, float y0, float x1, float y1, float x2, float y2, float lw, uint16_t c, uint8_t a);

/* ---- vector icons ---- */
enum {
    IC_NONE = 0,
    IC_SCREEN, IC_SPEAKER, IC_WIFI, IC_ETHERNET, IC_BLUETOOTH, IC_KEYBOARD,
    IC_PLUG, IC_BATTERY, IC_CLOCK, IC_INFO, IC_SUN, IC_MOON, IC_GLOBE,
    IC_STORAGE, IC_POWER, IC_REBOOT, IC_LOCK, IC_GEAR, IC_HOME, IC_LANG,
    IC_ARROW_RIGHT, IC_ARROW_LEFT, IC_ARROW_UP, IC_ARROW_DOWN, IC_CHECK,
    IC_BOLT, IC_WARN, IC_SHIELD, IC_SPEAKER_MUTE, IC_BRIGHT
};
void gfx_icon(int icon, float cx, float cy, float size, uint16_t color, uint8_t alpha);

/* ---- text ---- */
int  gfx_font_load(const char *ttf_path);
int  gfx_font_set_fallback(const char *ttf_path);
int  gfx_font_set_fallback2(const char *ttf_path);
void gfx_text(int x, int y, const char *utf8, float px, uint16_t color, uint8_t alpha, int align);
void gfx_text_fit(int x, int y, const char *utf8, float px, float max_w, uint16_t color, uint8_t alpha, int align);
int  gfx_text_w(const char *utf8, float px);
int  gfx_text_h(float px);
int  gfx_wrap(const char *utf8, float px, float max_w, char lines[][128], int max_lines);

/* ---- images (PNG) ---- */
typedef struct { int w, h; uint8_t *px; } GfxImage;
GfxImage *gfx_image_load(const char *path, int size);
void      gfx_image_free(GfxImage *im);
void      gfx_image_draw(const GfxImage *im, float x, float y, float w, float h, uint8_t alpha);
void      gfx_image_draw_tinted(const GfxImage *im, float x, float y, float w, float h, uint8_t alpha, uint16_t tint);
void      gfx_image_draw_rotated_tinted(const GfxImage *im, float cx, float cy, float w, float h, float deg, uint8_t alpha, uint16_t tint, int tinted);

/* ---- misc ---- */
int  gfx_save_ppm(const char *path);

#endif
