#define _GNU_SOURCE
#include "gfx.h"
#include "system.h"

#ifndef ZERO_VERSION
#define ZERO_VERSION "dev"
#endif

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/fb.h>
#include <linux/input.h>
#include <math.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/select.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define USER_MAX 32
#define PASS_MAX 127
#define FIELD_H  24.0f
#define USER_Y   48.5f
#define PASS_Y   77.5f
#define SW_BTN_Y    122.0f
#define SW_BTN_H    21.5f

static int g_lang = 0;   /* 0 = zh, 1 = en */
static int g_quit = 0;

static const char *L(const char *zh, const char *en)
{
    return g_lang ? en : zh;
}

static void wipe(void *p, size_t n)
{
    volatile unsigned char *v = (volatile unsigned char *)p;
    while (n--) *v++ = 0;
}

/* ======================= simulation / runtime state ======================= */
static char g_user[USER_MAX + 1] = "root";
static char g_pass[PASS_MAX + 1];
static int g_user_len = 4, g_user_cur = 4;
static int g_pass_len = 0, g_pass_cur = 0;
static int g_focus = 1;          /* 0 user, 1 password, 2 Deploy, 3 Switch */
static int g_reveal = 0;
static int g_modal = 0;          /* 0 none, 1 deploy, 2 switch */
static int g_busy = 0;
static const char *g_busy_msg = NULL;
static int g_deployed = 0;
static int g_force_deployed = -1;
static int g_switching = 0;
static char g_cur_user[64] = "hzy";

static int g_status_kind = 0;    /* 0 default hint, 1 success, 2 error */
static char g_status[256];

static void set_status(int kind, const char *fmt, ...)
{
    g_status_kind = kind;
    if (!fmt) { g_status[0] = 0; return; }
    char tmp[384];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(tmp, sizeof(tmp), fmt, ap);
    va_end(ap);
    /* collapse newlines/tabs into spaces so the one-line status stays clean */
    size_t j = 0;
    int last_space = 0;
    for (size_t i = 0; tmp[i] && j + 1 < sizeof(g_status); i++) {
        unsigned char c = (unsigned char)tmp[i];
        if (c == '\n' || c == '\r' || c == '\t') c = ' ';
        if (c == ' ') {
            if (last_space) continue;
            last_space = 1;
        } else {
            last_space = 0;
        }
        g_status[j++] = (char)c;
    }
    g_status[j] = 0;
    while (j > 0 && g_status[j - 1] == ' ') g_status[--j] = 0;
}

static void set_default_status(void)
{
    g_status_kind = 0;
    g_status[0] = 0;
}

static int deployed_now(void)
{
    if (g_force_deployed >= 0) return g_force_deployed;
    const char *paths[] = {
        "/usr/local/bin/zero-launcher",
        "/usr/local/bin/zero-priv",
        "/usr/local/bin/zero-launcher-switch",
        "/usr/local/bin/zero-launcher-run",
    };
    for (size_t i = 0; i < sizeof(paths) / sizeof(paths[0]); i++) {
        if (access(paths[i], X_OK) != 0) return 0;
    }
    return 1;
}

static int valid_username(const char *s)
{
    size_t n = strlen(s);
    if (n < 1 || n > USER_MAX) return 0;
    if (!(s[0] >= 'a' && s[0] <= 'z') && s[0] != '_') return 0;
    for (size_t i = 1; i < n; i++) {
        char c = s[i];
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-'))
            return 0;
    }
    return 1;
}

static void localize_helper_error(const char *raw, char *out, size_t out_n)
{
    if (!raw || !*raw) raw = L("操作失败", "Operation failed");
    if (!g_lang) {
        snprintf(out, out_n, "%s", raw);
        return;
    }
    if (strstr(raw, "认证失败") || strstr(raw, "用户名或密码错误") ||
        strstr(raw, "Authentication failure") || strstr(raw, "incorrect password")) {
        snprintf(out, out_n, "%s", "Authentication failed: incorrect username or password");
    } else if (strstr(raw, "尚未部署") || strstr(raw, "请先执行 Deploy")) {
        snprintf(out, out_n, "%s", "Launcher is not deployed yet. Run Deploy first");
    } else if (strstr(raw, "执行超时") || strstr(raw, "超时")) {
        snprintf(out, out_n, "%s", "Timed out. Please try again");
    } else if (strstr(raw, "需要 root")) {
        snprintf(out, out_n, "%s", "Administrator privileges are required");
    } else if (strstr(raw, "无法安排切换任务")) {
        snprintf(out, out_n, "%s", "Could not schedule the launcher switch");
    } else if (strstr(raw, "部署失败")) {
        const char *p = strstr(raw, "：");
        if (!p) p = strchr(raw, ':');
        if (p && p[1]) snprintf(out, out_n, "Deployment failed: %s", p + 1);
        else snprintf(out, out_n, "Deployment failed; previous configuration was restored");
    } else if (strstr(raw, "切换失败")) {
        const char *p = strstr(raw, "：");
        if (!p) p = strchr(raw, ':');
        if (p && p[1]) snprintf(out, out_n, "Switch failed: %s", p + 1);
        else snprintf(out, out_n, "Launcher switch failed; see the switch log");
    } else {
        snprintf(out, out_n, "%s", raw);
    }
}

/* ======================= text editing ======================= */
static void field_insert(char *buf, int *len, int *cur, int max, char c)
{
    if (!c || *len >= max) return;
    memmove(buf + *cur + 1, buf + *cur, (size_t)(*len - *cur + 1));
    buf[*cur] = c;
    (*cur)++;
    (*len)++;
}

static void field_backspace(char *buf, int *len, int *cur)
{
    if (*cur <= 0) return;
    memmove(buf + *cur - 1, buf + *cur, (size_t)(*len - *cur + 1));
    (*cur)--;
    (*len)--;
}

static void field_delete(char *buf, int *len, int *cur)
{
    if (*cur >= *len) return;
    memmove(buf + *cur, buf + *cur + 1, (size_t)(*len - *cur));
    (*len)--;
}

static void field_clear(char *buf, int *len, int *cur)
{
    wipe(buf, (size_t)(*len + 1));
    *len = 0;
    *cur = 0;
}

static int valid_user_char(char c)
{
    c = (char)tolower((unsigned char)c);
    return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-';
}

static char char_for_key(int code, int shift, int caps)
{
    int upper = (shift ^ caps) != 0;
    if (code >= 2 && code <= 11) {
        static const char *digits = "1234567890";
        static const char *shifted = "!@#$%^&*()";
        return shift ? shifted[code - 2] : digits[code - 2];
    }
    if (code == 12) return shift ? '_' : '-';
    if (code == 13) return shift ? '+' : '=';
    if (code == 57) return ' ';
    const char *letters = NULL;
    if (code >= 16 && code <= 25) letters = "qwertyuiop";
    else if (code >= 30 && code <= 38) letters = "asdfghjkl";
    else if (code >= 44 && code <= 50) letters = "zxcvbnm";
    if (letters) {
        char c = letters[code - (code <= 25 ? 16 : (code <= 38 ? 30 : 44))];
        return upper ? (char)toupper((unsigned char)c) : c;
    }
    switch (code) {
    case 26: return '!'; case 27: return '@'; case 39: return '#';
    case 40: return '$'; case 41: return '%'; case 43: return '^';
    case 51: return '&'; case 52: return '*'; case 53: return '(';
    case 94: return ')'; case 55: return '~'; case 69: return '`';
    case 70: return '_'; case 71: return '-'; case 72: return '+';
    case 73: return '='; case 74: return '['; case 75: return ']';
    case 76: return '{'; case 77: return '}'; case 79: return ';';
    case 80: return ':'; case 81: return '\''; case 82: return '"';
    case 83: return '<'; case 85: return '>'; case 86: return '\\';
    case 89: return '|'; case 90: return ','; case 91: return '.';
    case 92: return '/'; case 93: return '?'; case 78: return '+';
    default: return 0;
    }
}

/* ======================= actions ======================= */
static void begin_deploy_confirm(void)
{
    if (!g_user[0]) {
        set_status(2, "%s", L("请输入管理员用户名", "Enter an administrator username"));
        g_focus = 0;
        return;
    }
    if (!valid_username(g_user)) {
        set_status(2, "%s", L("管理员用户名格式无效", "Invalid administrator username"));
        g_focus = 0;
        return;
    }
    if (strcmp(g_user, "root") != 0 && (!g_cur_user[0] || strcmp(g_user, g_cur_user) != 0)) {
        if (g_cur_user[0])
            set_status(2, L("用户名须为 root 或当前用户 %s", "Username must be root or current user %s"), g_cur_user);
        else
            set_status(2, "%s", L("用户名须为 root 或当前用户", "Username must be root or the current user"));
        g_focus = 0;
        return;
    }
    if (!g_pass_len) {
        set_status(2, "%s", L("请输入密码", "Enter the password"));
        g_focus = 1;
        return;
    }
    set_default_status();
    g_modal = 1;
}

static void begin_switch_confirm(void)
{
    if (!g_deployed) {
        set_status(2, "%s", L("尚未部署，请先执行部署", "Not deployed yet. Run Deploy first"));
        return;
    }
    if (!g_pass_len) {
        set_status(2, "%s", L("请输入管理员密码", "Enter the administrator password"));
        g_focus = 1;
        return;
    }
    set_default_status();
    g_modal = 2;
}

static void render_and_present(long long now);

static void run_deploy(void)
{
    char msg[320] = "";
    g_modal = 0;
    g_busy = 1;
    g_busy_msg = L("正在完整部署…", "Deploying full launcher...");
    render_and_present(sys_now_ms());
    int rc = sys_store_action("deploy", g_user, g_pass, msg, sizeof(msg));
    g_busy = 0;
    g_busy_msg = NULL;
    if (rc == 0) {
        g_deployed = 1;
        g_force_deployed = g_sim ? 1 : -1;
        set_status(1, "%s", L("部署完成，可以切换到启动器", "Deployment complete; ready to switch"));
        g_focus = 3;
    } else {
        char err[256];
        localize_helper_error(msg, err, sizeof(err));
        set_status(2, "%s", err);
        g_focus = 0;
    }
}

static void run_switch(void)
{
    char msg[320] = "";
    g_modal = 0;
    g_busy = 1;
    g_busy_msg = L("正在切换到启动器…", "Switching to Launcher...");
    render_and_present(sys_now_ms());
    int rc = sys_store_action("switch", g_user, g_pass, msg, sizeof(msg));
    if (rc == 0) {
        g_switching = 1;
        g_busy_msg = L("正在切换到启动器…", "Switching to Launcher...");
        /* stay in busy state until the detached worker hands tty1 over */
        return;
    }
    g_busy = 0;
    g_busy_msg = NULL;
    char err[256];
    localize_helper_error(msg, err, sizeof(err));
    set_status(2, "%s", err);
}

/* returns 1 when the app should exit */
static int handle_key(int code, int shift, int ctrl, int alt, int caps, long long now)
{
    (void)now;
    (void)alt;
    if (g_busy || g_switching) return 0;
    if (g_modal) {
        if (code == 1) { g_modal = 0; return 0; }
        if (code == 28 || code == 96) {
            int m = g_modal;
            g_modal = 0;
            if (m == 1) run_deploy();
            else if (m == 2) run_switch();
            return 0;
        }
        return 0;
    }

    if (code == 1) return 1; /* Esc exits switcher (returns to APPLaunch if launched there) */
    if (code == 103) { /* Up */
        g_focus = (g_focus == 0) ? 3 : g_focus - 1;
        return 0;
    }
    if (code == 108) { /* Down */
        g_focus = (g_focus == 3) ? 0 : g_focus + 1;
        return 0;
    }
    if (code == 15) { /* Tab: next control, Shift+Tab: previous control */
        if (shift) g_focus = (g_focus == 0) ? 3 : g_focus - 1;
        else g_focus = (g_focus == 3) ? 0 : g_focus + 1;
        return 0;
    }
    if (ctrl && code == 19) { /* Ctrl+R: reveal password */
        g_reveal = !g_reveal;
        return 0;
    }
    int editing = (g_focus == 0 || g_focus == 1);
    char *buf = (g_focus == 0) ? g_user : g_pass;
    int *len = (g_focus == 0) ? &g_user_len : &g_pass_len;
    int *cur = (g_focus == 0) ? &g_user_cur : &g_pass_cur;
    int max = (g_focus == 0) ? USER_MAX : PASS_MAX;

    if (editing) {
        if (ctrl && code == 22) { /* Ctrl+U clear field */
            field_clear(buf, len, cur);
            return 0;
        }
        if (code == 105) { if (*cur > 0) (*cur)--; return 0; }
        if (code == 106) { if (*cur < *len) (*cur)++; return 0; }
        if (code == 102) { *cur = 0; return 0; }
        if (code == 107) { *cur = *len; return 0; }
        if (code == 14) { field_backspace(buf, len, cur); return 0; }
        if (code == 111) { field_delete(buf, len, cur); return 0; }
        if (code == 28 || code == 96) {
            if (g_focus == 0) g_focus = 1;
            else g_focus = 2;
            return 0;
        }
        char c = char_for_key(code, shift, caps);
        if (c) {
            if (g_focus == 0) {
                if (valid_user_char(c)) field_insert(buf, len, cur, max, (char)tolower((unsigned char)c));
            } else if ((unsigned char)c >= 0x20 && (unsigned char)c <= 0x7e) {
                field_insert(buf, len, cur, max, c);
            }
        }
        return 0;
    }

    /* buttons */
    if (code == 105) { g_focus = 2; return 0; }
    if (code == 106) { g_focus = 3; return 0; }
    if (code == 57 || code == 28 || code == 96) {
        if (g_focus == 2) begin_deploy_confirm();
        else if (g_focus == 3) begin_switch_confirm();
    }
    return 0;
}

/* ======================= drawing helpers ======================= */
static void text_cy(int x, float cy, const char *s, float px, uint16_t col, uint8_t alpha, int align)
{
    int y = (int)lroundf(cy - px * 0.5f);
    gfx_text(x, y, s, px, col, alpha, align);
}

static void text_fit_cy(int x, float cy, const char *s, float px, float max_w,
                        uint16_t col, uint8_t alpha, int align)
{
    int y = (int)lroundf(cy - px * 0.5f);
    gfx_text_fit(x, y, s, px, max_w, col, alpha, align);
}

typedef struct {
    int icon;
    const char *key;
    const char *label;
} SHint;

static int hint_key_w(const SHint *h)
{
    if (h->icon) return 13;
    int w = gfx_text_w(h->key, 9.5f) + 7;
    if (w < 14) w = 14;
    return w;
}

static int hint_w(const SHint *h)
{
    int w = hint_key_w(h);
    if (h->label && h->label[0]) w += 2 + gfx_text_w(h->label, 10.0f);
    return w;
}

static void draw_hint_at(int x, int cy, const SHint *h, uint8_t alpha)
{
    int kw = hint_key_w(h);
    int kh = 15;
    gfx_rrect((float)x, (float)cy - kh / 2.0f, (float)kw, (float)kh, 4.0f, C_KEY, alpha);
    if (h->icon) {
        gfx_icon(h->icon, x + kw / 2.0f, cy, 6.2f, C_KEY_TXT, alpha);
    } else {
        text_cy(x + kw / 2, (float)cy, h->key, 9.5f, C_KEY_TXT, alpha, 1);
    }
    if (h->label && h->label[0]) {
        text_cy(x + kw + 2, (float)cy, h->label, 10.0f, C_DIM, alpha, 0);
    }
}

static void draw_bottom_hints(const SHint *left, int nl, const SHint *right, int nr, uint8_t alpha)
{
    gfx_rrect(4, 147, 312, 20, 9, C_BAR, alpha);
    gfx_rrect_stroke(4.5f, 147.5f, 311.0f, 19.0f, 8.5f, 1.0f, C_BAR_EDGE, alpha ? 170 : 0);
    int gap = 5;
    int lw = 0, rw = 0;
    for (;;) {
        lw = 0; rw = 0;
        for (int i = 0; i < nl; i++) lw += hint_w(&left[i]) + (i ? gap : 0);
        for (int i = 0; i < nr; i++) rw += hint_w(&right[i]) + (i ? gap : 0);
        if (lw + rw + (nl && nr ? gap : 0) <= 300 || gap <= 1) break;
        gap--;
    }
    int cy = 157;
    int x = 11;
    for (int i = 0; i < nl; i++) {
        draw_hint_at(x, cy, &left[i], alpha);
        x += hint_w(&left[i]) + gap;
    }
    int xr = 309 - rw;
    for (int i = 0; i < nr; i++) {
        draw_hint_at(xr, cy, &right[i], alpha);
        xr += hint_w(&right[i]) + gap;
    }
}

static void draw_field(const char *label, const char *buf, int len, int cur,
                       float y, int focused, int password, int reveal,
                       const char *placeholder)
{
    float x = 16.0f, w = 288.0f;
    uint16_t fill = focused ? RGB565(17, 28, 48) : RGB565(14, 21, 36);
    uint16_t edge = focused ? C_ACCENT : RGB565(50, 65, 92);
    gfx_rrect(x, y, w, FIELD_H, 7.0f, fill, 255);
    if (focused) {
        gfx_rrect_stroke(x - 0.8f, y - 0.8f, w + 1.6f, FIELD_H + 1.6f, 7.8f, 1.6f, C_ACCENT, 55);
        gfx_rrect_stroke(x, y, w, FIELD_H, 7.0f, 1.35f, edge, 245);
    } else {
        gfx_rrect_stroke(x + 0.5f, y + 0.5f, w - 1.0f, FIELD_H - 1.0f, 6.5f, 1.0f, edge, 210);
    }
    float cy = y + FIELD_H * 0.5f;
    text_cy(26, cy, label, 11.0f, focused ? C_TEXT : C_DIM, 255, 0);
    gfx_blend_rect_rgb(75.0f, y + 6.0f, 1.0f, FIELD_H - 12.0f, C_CARD_EDGE, focused ? 160 : 120);

    const float px = 12.0f;
    const int x0 = 84;
    const float maxw = 210.0f;
    int ty = (int)lroundf(cy - px * 0.5f);
    if (len <= 0) {
        float off = (focused ? 4.0f : 0.0f);
        text_cy(x0 + (int)off, cy, placeholder, 11.0f, C_FAINT, 210, 0);
        if (focused) gfx_fill_rect((float)x0, cy - 6.5f, 1.6f, 13.0f, C_ACCENT);
        return;
    }

    char stars[PASS_MAX + 1];
    const char *src = buf;
    if (password && !reveal) {
        memset(stars, '*', (size_t)len);
        stars[len] = 0;
        src = stars;
    }
    int start = 0;
    while (start < cur) {
        char slice[PASS_MAX + 2];
        int n = cur - start;
        memcpy(slice, src + start, (size_t)n);
        slice[n] = 0;
        if (gfx_text_w(slice, px) <= maxw - 2.0f) break;
        start++;
    }
    char slice[PASS_MAX + 2];
    int n = cur - start;
    if (n < 0) n = 0;
    memcpy(slice, src + start, (size_t)n);
    slice[n] = 0;
    float cursor_w = gfx_text_w(slice, px);

    gfx_set_clip(82.0f, y + 3.0f, 214.0f, FIELD_H - 6.0f);
    gfx_text(x0, ty, src + start, px, C_TEXT, 255, 0);
    gfx_reset_clip();
    if (focused) {
        float cx = x0 + cursor_w + 1.0f;
        gfx_fill_rect(cx, cy - 6.5f, 1.7f, 13.0f, C_ACCENT);
    }
}

static void draw_button(float x, float y, float w, float h, const char *label,
                        int icon, int focused, uint16_t color, int enabled)
{
    if (focused) {
        gfx_rrect_stroke(x - 1.6f, y - 1.6f, w + 3.2f, h + 3.2f, 10.4f, 1.0f, color, 85);
        gfx_rrect(x, y, w, h, 9.0f, color, 235);
        gfx_rrect_stroke(x + 0.5f, y + 0.5f, w - 1.0f, h - 1.0f, 8.5f, 1.0f, RGB565(190, 220, 255), 110);
    } else {
        uint16_t fill = RGB565(19, 30, 49);
        uint16_t edge = enabled ? RGB565(49, 67, 96) : RGB565(36, 47, 65);
        gfx_rrect(x, y, w, h, 9.0f, fill, 248);
        gfx_rrect_stroke(x + 0.5f, y + 0.5f, w - 1.0f, h - 1.0f, 8.5f, 1.0f, edge, enabled ? 185 : 140);
    }
    const float px = 11.2f;
    float tw = gfx_text_w(label, px);
    float isz = focused ? 12.0f : 11.2f;
    float total = (icon ? isz + 5.0f : 0.0f) + tw;
    float sx = x + (w - total) * 0.5f;
    uint16_t fg = focused ? RGB565(8, 15, 28) : (enabled ? C_TEXT : C_DIMMER);
    float cy = y + h * 0.5f;
    if (icon) {
        gfx_icon(icon, sx + isz * 0.5f, cy, isz, focused ? RGB565(8, 15, 28) : (enabled ? color : C_DIMMER), focused ? 255 : 235);
        sx += isz + 5.0f;
    }
    int ty = (int)lroundf(cy - px * 0.5f);
    gfx_text((int)lroundf(sx), ty, label, px, fg, 255, 0);
}

static void draw_modal_button(float x, float y, float w, float h, const char *key,
                              const char *label, int primary, uint16_t color)
{
    if (primary) {
        gfx_rrect(x, y, w, h, 8.0f, color, 235);
        gfx_rrect_stroke(x + 0.5f, y + 0.5f, w - 1.0f, h - 1.0f, 7.5f, 1.0f, RGB565(190, 220, 255), 110);
    } else {
        gfx_rrect(x, y, w, h, 8.0f, RGB565(16, 25, 40), 245);
        gfx_rrect_stroke(x + 0.5f, y + 0.5f, w - 1.0f, h - 1.0f, 7.5f, 1.0f, C_CARD_EDGE, 190);
    }
    float kpx = 9.0f;
    float kw = gfx_text_w(key, kpx) + 8.0f;
    if (kw < 17.0f) kw = 17.0f;
    float kpxh = 12.5f;
    float lpx = 10.3f;
    float lw = gfx_text_w(label, lpx);
    float total = kw + 4.0f + lw;
    float sx = x + (w - total) * 0.5f;
    float cy = y + h * 0.5f;
    if (primary) {
        gfx_rrect(sx, cy - kpxh / 2.0f, kw, kpxh, 3.5f, RGB565(8, 15, 28), 70);
        text_cy((int)lroundf(sx + kw / 2.0f), cy, key, kpx, RGB565(8, 15, 28), 255, 1);
        text_cy((int)lroundf(sx + kw + 4.0f), cy, label, lpx, RGB565(8, 15, 28), 255, 0);
    } else {
        gfx_rrect(sx, cy - kpxh / 2.0f, kw, kpxh, 3.5f, C_KEY, 255);
        text_cy((int)lroundf(sx + kw / 2.0f), cy, key, kpx, C_KEY_TXT, 255, 1);
        text_cy((int)lroundf(sx + kw + 4.0f), cy, label, lpx, C_DIM, 255, 0);
    }
}

static void draw_modal(void)
{
    if (!g_modal) return;
    gfx_blend_rect_rgb(0, 0, FB_W, FB_H, RGB565(2, 5, 11), 162);
    float x = 24.0f, y = 27.0f, w = 272.0f, h = 113.0f;
    gfx_rrect(x, y, w, h, 13.0f, C_CARD, 255);
    uint16_t accent = (g_modal == 2) ? C_GREEN : C_ACCENT;
    gfx_rrect_stroke(x + 0.5f, y + 0.5f, w - 1.0f, h - 1.0f, 12.5f, 1.0f, accent, 135);

    gfx_circle(46.0f, 49.0f, 11.0f, accent, 35);
    gfx_circle_stroke(46.0f, 49.0f, 11.0f, 1.0f, accent, 130);
    gfx_icon(g_modal == 2 ? IC_REBOOT : IC_SHIELD, 46.0f, 49.0f, 12.5f, accent, 255);
    text_fit_cy(63, 49.0f,
                g_modal == 2 ? L("切换到启动器？", "Switch to Launcher?")
                             : L("部署完整启动器？", "Deploy full launcher?"),
                12.7f, 192.0f, C_TEXT, 255, 0);
    gfx_blend_rect_rgb(39.0f, 64.0f, 242.0f, 1.0f, C_CARD_EDGE, 160);

    char l2[200];
    const char *l1, *l3;
    if (g_modal == 1) {
        l1 = L("• 安装完整版启动器、辅助工具和自启", "• Full launcher, helper and autostart");
        if (g_lang) snprintf(l2, sizeof(l2), "• Admin: %s (password is not stored)", g_user);
        else snprintf(l2, sizeof(l2), "• 管理员：%s（密码不保存）", g_user);
        l3 = L("• 部署后点击“切换到启动器”", "• Then choose Switch Launcher");
    } else {
        l1 = L("• 关闭当前界面与官方 APPLaunch 进程", "• Closes APPLaunch and this screen");
        if (g_lang) snprintf(l2, sizeof(l2), "• Full Zero Launcher takes over tty1 (admin: %s)", g_user);
        else snprintf(l2, sizeof(l2), "• 由完整版 Zero 启动器接管 tty1（管理员 %s）", g_user);
        l3 = L("• 当前未保存的应用状态会结束", "• Unsaved app state in APPLaunch will end");
    }
    text_fit_cy(39, 73.0f, l1, 10.2f, 242.0f, C_DIM, 255, 0);
    text_fit_cy(39, 87.0f, l2, 10.2f, 242.0f, C_DIM, 255, 0);
    text_fit_cy(39, 101.0f, l3, 10.2f, 242.0f, C_DIM, 255, 0);

    draw_modal_button(38.0f, 114.0f, 116.0f, 19.0f, "Esc", L("取消", "Cancel"), 0, C_DIM);
    draw_modal_button(162.0f, 114.0f, 116.0f, 19.0f, "Enter",
                      g_modal == 2 ? L("切换", "Switch") : L("确认部署", "Deploy"),
                      1, accent);
}

static void draw_busy(long long now)
{
    if (!g_busy) return;
    gfx_blend_rect_rgb(0, 0, FB_W, FB_H, RGB565(2, 5, 11), 176);
    float x = 42.0f, y = 59.0f, w = 236.0f, h = 52.0f;
    gfx_rrect(x, y, w, h, 14.0f, C_CARD, 255);
    gfx_rrect_stroke(x + 0.5f, y + 0.5f, w - 1.0f, h - 1.0f, 13.5f, 1.0f, C_ACCENT, 135);
    float cy = y + h * 0.5f;
    gfx_circle_stroke(68.0f, cy, 11.0f, 2.4f, C_CARD_EDGE, 235);
    float a0 = -90.0f + (float)fmod((double)(now / 5), 360.0);
    gfx_arc(68.0f, cy, 11.0f, a0, a0 + 235.0f, 2.4f, C_ACCENT, 255);
    const char *msg = g_busy_msg ? g_busy_msg : L("正在处理…", "Working...");
    text_fit_cy(90, cy, msg, 11.2f, 176.0f, C_TEXT, 255, 0);
}

static void render_switcher(long long now)
{
    gfx_theme_set(0);
    gfx_set_text_scale(1.0f);
    gfx_gradient(RGB565(11, 18, 31), RGB565(6, 10, 18));
    /* soft ambient glows */
    gfx_circle(20.0f, 8.0f, 74.0f, RGB565(37, 100, 180), 16);
    gfx_circle(306.0f, 142.0f, 84.0f, RGB565(40, 80, 130), 12);

    /* top bar */
    gfx_rrect(4, 3, 312, 21, 10, C_BAR, 247);
    gfx_rrect_stroke(4.5f, 3.5f, 311.0f, 20.0f, 9.5f, 1.0f, C_BAR_EDGE, 180);
    gfx_circle(16.0f, 13.5f, 8.2f, C_ACCENT, 32);
    gfx_icon(IC_REBOOT, 16.0f, 13.5f, 11.5f, C_ACCENT, 255);
    text_cy(28, 13.5f, L("Zero 启动器切换", "Launcher Switcher"), 11.8f, C_TEXT, 255, 0);

    uint16_t bcol = g_deployed ? C_GREEN : C_DIMMER;
    const char *bl = g_deployed ? L("已部署", "Deployed") : L("未部署", "Not deployed");
    float bw = gfx_text_w(bl, 10.0f) + 22.0f;
    float bx = 311.0f - bw;
    gfx_rrect(bx, 6.5f, bw, 14.0f, 7.0f, bcol, 30);
    gfx_rrect_stroke(bx + 0.5f, 7.0f, bw - 1.0f, 13.0f, 6.5f, 1.0f, bcol, 135);
    gfx_circle(bx + 8.0f, 13.5f, 2.2f, bcol, 255);
    text_cy((int)lroundf(bx + 14.0f), 13.5f, bl, 10.0f, bcol, 245, 0);

    /* main card */
    gfx_rrect(8, 28, 304, 89, 12, C_CARD, 249);
    gfx_rrect_stroke(8.5f, 28.5f, 303.0f, 88.0f, 11.5f, 1.0f, C_CARD_EDGE, 205);
    gfx_rrect(18.0f, 34.5f, 3.0f, 9.0f, 1.5f, C_ACCENT, 255);
    text_cy(26, 39.0f, L("配置管理员并部署", "Configure & deploy"), 11.8f, C_TEXT, 255, 0);
    text_fit_cy(302, 39.0f, ZERO_VERSION, 8.2f, 132.0f, C_DIMMER, 190, 2);

    draw_field(L("管理员", "Admin"), g_user, g_user_len, g_user_cur, USER_Y,
               g_focus == 0, 0, 1, "root");
    draw_field(L("密码", "Password"), g_pass, g_pass_len, g_pass_cur, PASS_Y,
               g_focus == 1, 1, g_reveal, L("输入密码", "Enter password"));

    /* hint / status row inside card */
    if (g_status_kind == 1) {
        gfx_circle(22.5f, 110.5f, 2.0f, C_GREEN, 235);
        text_fit_cy(28, 110.5f, g_status, 9.8f, 274.0f, C_GREEN, 255, 0);
    } else if (g_status_kind == 2) {
        gfx_circle(22.5f, 110.5f, 2.0f, C_RED, 235);
        text_fit_cy(28, 110.5f, g_status, 9.8f, 274.0f, C_RED, 255, 0);
    } else {
        char hint[160];
        if (g_pass_len > 0) {
            if (g_lang) snprintf(hint, sizeof(hint), "Password is used once and never stored  ·  Ctrl+R reveals");
            else snprintf(hint, sizeof(hint), "密码仅用于本次认证，不会保存 · Ctrl+R 显示/隐藏");
        } else if (g_lang) {
            snprintf(hint, sizeof(hint), "Authenticate as root or %s", g_cur_user);
        } else {
            snprintf(hint, sizeof(hint), "使用 root 或当前用户 %s 的密码认证", g_cur_user);
        }
        text_fit_cy(18, 110.5f, hint, 9.6f, 282.0f, C_DIMMER, 255, 0);
    }

    /* action buttons */
    draw_button(8.0f, SW_BTN_Y, 148.0f, SW_BTN_H, L("部署", "Deploy"), IC_BOLT,
                g_focus == 2, C_ACCENT, 1);
    draw_button(164.0f, SW_BTN_Y, 148.0f, SW_BTN_H, L("切换到启动器", "Switch Launcher"), IC_REBOOT,
                g_focus == 3, g_deployed ? C_GREEN : C_DIM, g_deployed);

    /* footer hints */
    if (g_busy) {
        draw_bottom_hints(NULL, 0, NULL, 0, 190);
    } else if (g_modal) {
        SHint lh[] = { { 0, "Esc", L("取消", "Cancel") } };
        SHint rh[] = { { 0, "Enter", L("确认", "Confirm") } };
        draw_bottom_hints(lh, 1, rh, 1, 255);
    } else if (g_focus == 0 || g_focus == 1) {
        SHint lh[5];
        int n = 0;
        lh[n++] = (SHint){ IC_ARROW_UP, "", "" };
        lh[n++] = (SHint){ IC_ARROW_DOWN, "", L("选择", "Select") };
        lh[n++] = (SHint){ IC_ARROW_LEFT, "", "" };
        lh[n++] = (SHint){ IC_ARROW_RIGHT, "", L("移动", "Cursor") };
        lh[n++] = (SHint){ 0, "Tab", L("下一项", "Next") };
        SHint rh[2];
        int rn = 0;
        rh[rn++] = (SHint){ 0, "Esc", L("退出", "Exit") };
        draw_bottom_hints(lh, n, rh, rn, 255);
    } else {
        SHint lh[] = {
            { IC_ARROW_UP, "", "" }, { IC_ARROW_DOWN, "", L("选择", "Select") },
            { 0, "Enter", L("确认", "OK") }
        };
        SHint rh[] = { { 0, "Esc", L("退出", "Exit") } };
        draw_bottom_hints(lh, 3, rh, 1, 255);
    }

    if (g_modal) draw_modal();
    draw_busy(now);
}

/* ======================= framebuffer / device main ======================= */
typedef struct {
    int fd;
    uint8_t *mem;
    size_t mem_len;
    int line_len;
} FbDev;

static FbDev g_fbdev;
static int g_fb_ready = 0;

static int fb_open(FbDev *fb)
{
    memset(fb, 0, sizeof(*fb));
    fb->fd = open("/dev/fb0", O_RDWR);
    if (fb->fd < 0) return -1;
    struct fb_var_screeninfo v;
    struct fb_fix_screeninfo f;
    if (ioctl(fb->fd, FBIOGET_VSCREENINFO, &v) < 0 || ioctl(fb->fd, FBIOGET_FSCREENINFO, &f) < 0) {
        close(fb->fd); fb->fd = -1; return -1;
    }
    fb->line_len = (int)f.line_length;
    fb->mem_len = f.smem_len;
    if (v.bits_per_pixel != 16 || v.xres < FB_W || v.yres < FB_H) {
        close(fb->fd); fb->fd = -1; return -1;
    }
    fb->mem = mmap(NULL, fb->mem_len, PROT_READ | PROT_WRITE, MAP_SHARED, fb->fd, 0);
    if (fb->mem == MAP_FAILED) { close(fb->fd); fb->fd = -1; return -1; }
    return 0;
}

static void fb_flush(FbDev *fb)
{
    static uint16_t prev[FB_W * FB_H];
    static int have_prev = 0;
    for (int y = 0; y < FB_H; y++) {
        const uint16_t *src = g_fb + y * FB_W;
        if (!have_prev) {
            memcpy(fb->mem + (size_t)y * fb->line_len, src, FB_W * 2);
            continue;
        }
        const uint16_t *old = prev + y * FB_W;
        int x0 = 0;
        while (x0 < FB_W && src[x0] == old[x0]) x0++;
        if (x0 == FB_W) continue;
        int x1 = FB_W - 1;
        while (x1 > x0 && src[x1] == old[x1]) x1--;
        int n = x1 - x0 + 1;
        memcpy(fb->mem + (size_t)y * fb->line_len + (size_t)x0 * 2, src + x0, (size_t)n * 2);
    }
    memcpy(prev, g_fb, sizeof(prev));
    have_prev = 1;
}

static void render_and_present(long long now)
{
    render_switcher(now);
    if (g_fb_ready) fb_flush(&g_fbdev);
}

static int find_kbd_event(void)
{
    char path[64], name[128];
    for (int i = 0; i < 32; i++) {
        snprintf(path, sizeof(path), "/dev/input/event%d", i);
        int fd = open(path, O_RDONLY | O_NONBLOCK);
        if (fd < 0) continue;
        memset(name, 0, sizeof(name));
        if (ioctl(fd, EVIOCGNAME(sizeof(name) - 1), name) >= 0) {
            if (strstr(name, "tca8418") || strstr(name, "keyboard") || strstr(name, "keys"))
                return fd;
        }
        close(fd);
    }
    return open("/dev/input/event3", O_RDONLY | O_NONBLOCK);
}

static long long mono_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long long)ts.tv_sec * 1000LL + ts.tv_nsec / 1000000LL;
}

static void on_sig(int s) { (void)s; g_quit = 1; }

static const char *font_path(void)
{
    static char p[600];
    snprintf(p, sizeof(p), "%s/share/font/AlibabaPuHuiTi-3-55-Regular.ttf", sys_root());
    if (access(p, R_OK) == 0) return p;
    const char *env = getenv("ZERO_FONT");
    if (env && *env) return env;
    snprintf(p, sizeof(p), "%s/share/font/DejaVuSans.ttf", sys_root());
    return p;
}

static int device_main(void)
{
    signal(SIGINT, on_sig);
    signal(SIGTERM, on_sig);
    signal(SIGPIPE, SIG_IGN);
    if (!getenv("ZERO_LAUNCHER_STDERR")) {
        FILE *lf = freopen("/tmp/zero-launcher-switcher.log", "a", stderr);
        (void)lf;
        setvbuf(stderr, NULL, _IONBF, 0);
    }
    long long t0 = mono_ms();
    for (;;) {
        if (g_quit) return 0;
        if (access("/dev/fb0", R_OK | W_OK) == 0 && fb_open(&g_fbdev) == 0) break;
        usleep(200000);
    }
    g_fb_ready = 1;
    int kbd = -1;
    for (;;) {
        if (g_quit) return 0;
        kbd = find_kbd_event();
        if (kbd >= 0) break;
        usleep(200000);
    }
    if (gfx_font_load(font_path()) != 0) {
        fprintf(stderr, "[switcher] font load failed: %s\n", font_path());
        return 1;
    }
    gfx_theme_set(0);
    gfx_set_text_scale(1.0f);
    char host[64] = "";
    sys_account_info(g_cur_user, sizeof(g_cur_user), host, sizeof(host));
    if (!g_cur_user[0]) snprintf(g_cur_user, sizeof(g_cur_user), "hzy");
    g_deployed = deployed_now();
    snprintf(g_status, sizeof(g_status), "%s", "");
    fprintf(stderr, "[switcher] ready after %lld ms (deployed=%d user=%s)\n",
            mono_ms() - t0, g_deployed, g_cur_user);

    int shift = 0, ctrl = 0, alt = 0, caps = 0;
    int held_code = 0;
    long long held_next = 0;
    long long last_render = -1000;
    long long next_check = 0;
    int need_render = 1;
    while (!g_quit) {
        long long now = mono_ms();
        if (now >= next_check && !g_busy && !g_switching && !g_sim) {
            int d = deployed_now();
            if (d != g_deployed) { g_deployed = d; need_render = 1; }
            next_check = now + 1000;
        }
        if (held_code && now >= held_next) {
            if (handle_key(held_code, shift, ctrl, alt, caps, now)) break;
            held_next = now + 70;
            need_render = 1;
        }
        if (g_sim) {
            next_check = now + 500;
        }
        if (need_render || (g_busy && now - last_render >= 60) ||
            (now - last_render >= 1000)) {
            render_switcher(now);
            fb_flush(&g_fbdev);
            last_render = now;
            need_render = 0;
        }
        int timeout = held_code ? 20 : (g_busy ? 60 : 200);
        fd_set rfds;
        FD_ZERO(&rfds);
        FD_SET(kbd, &rfds);
        struct timeval tv = { timeout / 1000, (timeout % 1000) * 1000 };
        int r = select(kbd + 1, &rfds, NULL, NULL, &tv);
        if (r > 0 && FD_ISSET(kbd, &rfds)) {
            struct input_event ev[16];
            ssize_t n;
            while ((n = read(kbd, ev, sizeof(ev))) > 0) {
                int cnt = (int)(n / (ssize_t)sizeof(ev[0]));
                for (int i = 0; i < cnt; i++) {
                    if (ev[i].type != EV_KEY) continue;
                    int code = ev[i].code;
                    int val = ev[i].value;
                    if (code == 42 || code == 54) { shift = (val != 0); continue; }
                    if (code == 29 || code == 97) { ctrl = (val != 0); continue; }
                    if (code == 56 || code == 100) { alt = (val != 0); continue; }
                    if (code == 58) { if (val == 1) caps = !caps; continue; }
                    if (val == 0) {
                        if (code == held_code) held_code = 0;
                        continue;
                    }
                    if (val != 1) continue;
                    long long t2 = mono_ms();
                    int repeatable = (code == 14 || code == 111 || code == 105 || code == 106 || code == 102 || code == 107);
                    if (repeatable) {
                        held_code = code;
                        held_next = t2 + 400;
                    }
                    if (handle_key(code, shift, ctrl, alt, caps, t2)) {
                        g_quit = 1;
                        break;
                    }
                    need_render = 1;
                }
                if (g_quit) break;
            }
        }
    }
    wipe(g_pass, sizeof(g_pass));
    if (g_fbdev.fd >= 0) close(g_fbdev.fd);
    if (kbd >= 0) close(kbd);
    return 0;
}

static void set_field(char *buf, int *len, int *cur, int max, const char *s)
{
    wipe(buf, (size_t)(max + 1));
    snprintf(buf, (size_t)(max + 1), "%s", s ? s : "");
    *len = (int)strlen(buf);
    if (*len > max) *len = max;
    buf[*len] = 0;
    *cur = *len;
}

static int sim_main(const char *scene, const char *out, const char *lang)
{
    g_sim = 1;
    sys_set_root("/home/hzy/CardputerZero-Launcher/launcher/test-assets");
    if (lang && strcmp(lang, "en") == 0) g_lang = 1;
    if (gfx_font_load(font_path()) != 0) {
        fprintf(stderr, "font load failed: %s\n", font_path());
        return 1;
    }
    char host[64] = "";
    sys_account_info(g_cur_user, sizeof(g_cur_user), host, sizeof(host));
    if (!g_cur_user[0]) snprintf(g_cur_user, sizeof(g_cur_user), "hzy");
    g_focus = 1;
    g_force_deployed = 0;
    if (!scene || !strcmp(scene, "main")) {
        /* default landing screen */
    } else if (!strcmp(scene, "edit")) {
        set_field(g_pass, &g_pass_len, &g_pass_cur, PASS_MAX, "demo-pass");
        g_reveal = 0;
    } else if (!strcmp(scene, "reveal")) {
        set_field(g_pass, &g_pass_len, &g_pass_cur, PASS_MAX, "demo-pass");
        g_reveal = 1;
    } else if (!strcmp(scene, "deploy")) {
        set_field(g_pass, &g_pass_len, &g_pass_cur, PASS_MAX, "demo-pass");
        g_focus = 2;
    } else if (!strcmp(scene, "confirm")) {
        set_field(g_pass, &g_pass_len, &g_pass_cur, PASS_MAX, "demo-pass");
        g_focus = 2;
        g_modal = 1;
    } else if (!strcmp(scene, "deployed")) {
        set_field(g_pass, &g_pass_len, &g_pass_cur, PASS_MAX, "demo-pass");
        g_force_deployed = 1;
        g_deployed = 1;
        g_focus = 3;
        set_status(1, "%s", L("部署完成，可以切换到启动器", "Deployment complete; ready to switch"));
    } else if (!strcmp(scene, "switch-confirm")) {
        set_field(g_pass, &g_pass_len, &g_pass_cur, PASS_MAX, "demo-pass");
        g_force_deployed = 1;
        g_deployed = 1;
        g_focus = 3;
        g_modal = 2;
    } else if (!strcmp(scene, "switching")) {
        set_field(g_pass, &g_pass_len, &g_pass_cur, PASS_MAX, "demo-pass");
        g_force_deployed = 1;
        g_deployed = 1;
        g_focus = 3;
        g_busy = 1;
        g_busy_msg = L("正在切换到启动器…", "Switching to Launcher...");
    } else if (!strcmp(scene, "error")) {
        set_field(g_pass, &g_pass_len, &g_pass_cur, PASS_MAX, "bad");
        set_status(2, "%s", L("认证失败：用户名或密码错误", "Authentication failed: incorrect username or password"));
    } else {
        fprintf(stderr, "unknown sim screen: %s\n", scene);
        return 1;
    }
    long long now = 1234567;
    render_switcher(now);
    if (gfx_save_ppm(out) != 0) {
        fprintf(stderr, "failed to write %s\n", out);
        return 1;
    }
    return 0;
}

int main(int argc, char **argv)
{
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--version") || !strcmp(argv[i], "-v")) {
            printf("%s\n", ZERO_VERSION);
            return 0;
        }
    }
    if (argc >= 4 && !strcmp(argv[1], "--screen")) {
        const char *lang = argc >= 5 ? argv[4] : "zh";
        return sim_main(argv[2], argv[3], lang);
    }
    return device_main();
}
