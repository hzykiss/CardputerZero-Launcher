#define _GNU_SOURCE
#include "term.h"

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>
#include <linux/input.h>

extern char **environ;

static uint32_t ansi_rgb(int idx)
{
    static const uint32_t p[16] = {
        0x000000, 0xcd3131, 0x0dbc79, 0xe5e510,
        0x2472c8, 0xbc3fbc, 0x11a8cd, 0xe5e5e5,
        0x666666, 0xf14c4c, 0x23d18b, 0xf5f543,
        0x3b8eea, 0xd670d6, 0x29b8db, 0xffffff,
    };
    if (idx < 0 || idx > 15) idx = 7;
    return p[idx];
}

static uint32_t xterm_rgb(int idx)
{
    if (idx < 0 || idx > 255) return TERM_DEFAULT_COLOR;
    if (idx < 16) return ansi_rgb(idx);
    if (idx < 232) {
        int i = idx - 16;
        static const int lv[6] = { 0, 95, 135, 175, 215, 255 };
        int r = lv[i / 36], g = lv[(i / 6) % 6], b = lv[i % 6];
        return (uint32_t)(r << 16 | g << 8 | b);
    }
    int g = 8 + (idx - 232) * 10;
    if (g > 255) g = 255;
    return (uint32_t)(g << 16 | g << 8 | g);
}

static TermCell blank_cell(const Terminal *t)
{
    TermCell c;
    c.cp = ' ';
    c.fg = t->fg;
    c.bg = t->bg;
    c.attr = t->attr;
    return c;
}

static void clear_row(Terminal *t, int y)
{
    if (y < 0 || y >= TERM_ROWS) return;
    TermCell b = blank_cell(t);
    for (int x = 0; x < TERM_COLS; x++) t->cells[y][x] = b;
}

static void clear_cells(Terminal *t, int y, int x0, int x1)
{
    if (y < 0 || y >= TERM_ROWS) return;
    if (x0 < 0) x0 = 0;
    if (x1 >= TERM_COLS) x1 = TERM_COLS - 1;
    TermCell b = blank_cell(t);
    for (int x = x0; x <= x1; x++) t->cells[y][x] = b;
}

static void push_history(Terminal *t, const TermCell *row)
{
    if (t->hist_n < TERM_HIST) {
        memcpy(t->hist[t->hist_n], row, sizeof(t->hist[0]));
        t->hist_n++;
    } else {
        memmove(t->hist[0], t->hist[1], sizeof(t->hist[0]) * (TERM_HIST - 1));
        memcpy(t->hist[TERM_HIST - 1], row, sizeof(t->hist[0]));
    }
    if (t->view_off > t->hist_n) t->view_off = t->hist_n;
}

static void scroll_up_lines(Terminal *t, int count)
{
    if (count < 1) count = 1;
    if (count > TERM_ROWS) count = TERM_ROWS;
    for (int i = 0; i < count; i++) {
        push_history(t, t->cells[0]);
        memmove(t->cells[0], t->cells[1], sizeof(t->cells[0]) * (TERM_ROWS - 1));
        clear_row(t, TERM_ROWS - 1);
    }
}

static void scroll_down_lines(Terminal *t, int count)
{
    if (count < 1) count = 1;
    if (count > TERM_ROWS) count = TERM_ROWS;
    for (int i = 0; i < count; i++) {
        memmove(t->cells[1], t->cells[0], sizeof(t->cells[0]) * (TERM_ROWS - 1));
        clear_row(t, 0);
    }
}

static void cancel_wrap(Terminal *t) { t->wrap_next = 0; }

static void clamp_cursor(Terminal *t)
{
    if (t->cx < 0) t->cx = 0;
    if (t->cx >= TERM_COLS) t->cx = TERM_COLS - 1;
    if (t->cy < 0) t->cy = 0;
    if (t->cy >= TERM_ROWS) t->cy = TERM_ROWS - 1;
}

static void linefeed(Terminal *t)
{
    cancel_wrap(t);
    if (t->cy < TERM_ROWS - 1) t->cy++;
    else scroll_up_lines(t, 1);
}

static void put_cell(Terminal *t, uint32_t cp)
{
    if (cp == 0) cp = ' ';
    if (t->wrap_next) {
        t->wrap_next = 0;
        t->cx = 0;
        linefeed(t);
    }
    if (t->cx < 0) t->cx = 0;
    if (t->cx >= TERM_COLS) t->cx = TERM_COLS - 1;
    if (t->cy < 0) t->cy = 0;
    if (t->cy >= TERM_ROWS) t->cy = TERM_ROWS - 1;
    TermCell *c = &t->cells[t->cy][t->cx];
    c->cp = cp;
    c->fg = t->fg;
    c->bg = t->bg;
    c->attr = t->attr;
    if (t->attr & TERM_ATTR_BOLD) {
        for (int i = 0; i < 8; i++) {
            if (c->fg == ansi_rgb(i)) { c->fg = ansi_rgb(i + 8); break; }
        }
    }
    if (t->cx == TERM_COLS - 1) {
        t->wrap_next = 1;
    } else {
        t->cx++;
    }
}

static int csi_arg(const Terminal *t, int idx, int def)
{
    if (idx < 0 || idx >= t->csi_n) return def;
    int v = t->csi_params[idx];
    if (v == 0 && def >= 0) return def;
    return v;
}

static void erase_display(Terminal *t, int mode)
{
    if (mode == 2 || mode == 3) {
        clear_cells(t, t->cy, 0, TERM_COLS - 1);
        for (int y = 0; y < TERM_ROWS; y++) if (y != t->cy) clear_row(t, y);
        if (mode == 3) t->hist_n = 0;
        t->view_off = 0;
    } else if (mode == 1) {
        for (int y = 0; y < t->cy; y++) clear_row(t, y);
        clear_cells(t, t->cy, 0, t->cx);
    } else {
        clear_cells(t, t->cy, t->cx, TERM_COLS - 1);
        for (int y = t->cy + 1; y < TERM_ROWS; y++) clear_row(t, y);
    }
    cancel_wrap(t);
}

static void erase_line(Terminal *t, int mode)
{
    if (mode == 2) {
        clear_cells(t, t->cy, 0, TERM_COLS - 1);
    } else if (mode == 1) {
        clear_cells(t, t->cy, 0, t->cx);
    } else {
        clear_cells(t, t->cy, t->cx, TERM_COLS - 1);
    }
    cancel_wrap(t);
}

static void sgr_reset(Terminal *t)
{
    t->fg = TERM_DEFAULT_COLOR;
    t->bg = TERM_DEFAULT_COLOR;
    t->attr = 0;
}

static void handle_sgr(Terminal *t)
{
    if (t->csi_n == 0) { sgr_reset(t); return; }
    for (int i = 0; i < t->csi_n; i++) {
        int p = t->csi_params[i];
        if (p == 0) {
            sgr_reset(t);
        } else if (p == 1) {
            t->attr |= TERM_ATTR_BOLD;
        } else if (p == 2) {
            t->attr |= TERM_ATTR_FAINT;
        } else if (p == 4) {
            t->attr |= TERM_ATTR_UNDERLINE;
        } else if (p == 5) {
            t->attr |= TERM_ATTR_BLINK;
        } else if (p == 7) {
            t->attr |= TERM_ATTR_REVERSE;
        } else if (p == 8) {
            t->attr |= TERM_ATTR_INVISIBLE;
        } else if (p == 22) {
            t->attr &= (uint8_t)~(TERM_ATTR_BOLD | TERM_ATTR_FAINT);
        } else if (p == 24) {
            t->attr &= (uint8_t)~TERM_ATTR_UNDERLINE;
        } else if (p == 25) {
            t->attr &= (uint8_t)~TERM_ATTR_BLINK;
        } else if (p == 27) {
            t->attr &= (uint8_t)~TERM_ATTR_REVERSE;
        } else if (p == 28) {
            t->attr &= (uint8_t)~TERM_ATTR_INVISIBLE;
        } else if (p >= 30 && p <= 37) {
            t->fg = ansi_rgb(p - 30);
        } else if (p == 39) {
            t->fg = TERM_DEFAULT_COLOR;
        } else if (p >= 40 && p <= 47) {
            t->bg = ansi_rgb(p - 40);
        } else if (p == 49) {
            t->bg = TERM_DEFAULT_COLOR;
        } else if (p >= 90 && p <= 97) {
            t->fg = ansi_rgb(p - 90 + 8);
        } else if (p >= 100 && p <= 107) {
            t->bg = ansi_rgb(p - 100 + 8);
        } else if (p == 38 || p == 48) {
            uint32_t col = TERM_DEFAULT_COLOR;
            int ok = 0;
            if (i + 2 < t->csi_n && t->csi_params[i + 1] == 5) {
                col = xterm_rgb(t->csi_params[i + 2]);
                i += 2;
                ok = 1;
            } else if (i + 4 < t->csi_n && t->csi_params[i + 1] == 2) {
                int r = t->csi_params[i + 2] & 255;
                int g = t->csi_params[i + 3] & 255;
                int b = t->csi_params[i + 4] & 255;
                col = (uint32_t)(r << 16 | g << 8 | b);
                i += 4;
                ok = 1;
            }
            if (ok) {
                if (p == 38) t->fg = col;
                else t->bg = col;
            }
        }
    }
}

static void csi_dispatch(Terminal *t, char final)
{
    if (t->csi_private) return;
    switch (final) {
    case 'A': {
        int n = csi_arg(t, 0, 1);
        cancel_wrap(t);
        t->cy -= n;
        clamp_cursor(t);
        break;
    }
    case 'B':
    case 'e': {
        int n = csi_arg(t, 0, 1);
        cancel_wrap(t);
        t->cy += n;
        clamp_cursor(t);
        break;
    }
    case 'C':
    case 'a': {
        int n = csi_arg(t, 0, 1);
        cancel_wrap(t);
        t->cx += n;
        clamp_cursor(t);
        break;
    }
    case 'D': {
        int n = csi_arg(t, 0, 1);
        cancel_wrap(t);
        t->cx -= n;
        clamp_cursor(t);
        break;
    }
    case 'E': {
        int n = csi_arg(t, 0, 1);
        cancel_wrap(t);
        t->cy += n;
        t->cx = 0;
        clamp_cursor(t);
        break;
    }
    case 'F': {
        int n = csi_arg(t, 0, 1);
        cancel_wrap(t);
        t->cy -= n;
        t->cx = 0;
        clamp_cursor(t);
        break;
    }
    case 'G':
    case '`': {
        int n = csi_arg(t, 0, 1);
        cancel_wrap(t);
        t->cx = n - 1;
        clamp_cursor(t);
        break;
    }
    case 'H':
    case 'f': {
        int row = csi_arg(t, 0, 1);
        int col = csi_arg(t, 1, 1);
        cancel_wrap(t);
        t->cy = row - 1;
        t->cx = col - 1;
        clamp_cursor(t);
        break;
    }
    case 'd': {
        int row = csi_arg(t, 0, 1);
        cancel_wrap(t);
        t->cy = row - 1;
        clamp_cursor(t);
        break;
    }
    case 'J':
        erase_display(t, csi_arg(t, 0, 0));
        break;
    case 'K':
        erase_line(t, csi_arg(t, 0, 0));
        break;
    case 'L': {
        int n = csi_arg(t, 0, 1);
        if (n > TERM_ROWS - t->cy) n = TERM_ROWS - t->cy;
        for (int k = 0; k < n; k++) {
            memmove(t->cells[t->cy + 1], t->cells[t->cy],
                    sizeof(t->cells[0]) * (TERM_ROWS - t->cy - 1));
            clear_row(t, t->cy);
        }
        cancel_wrap(t);
        break;
    }
    case 'M': {
        int n = csi_arg(t, 0, 1);
        if (n > TERM_ROWS - t->cy) n = TERM_ROWS - t->cy;
        for (int k = 0; k < n; k++) {
            memmove(t->cells[t->cy], t->cells[t->cy + 1],
                    sizeof(t->cells[0]) * (TERM_ROWS - t->cy - 1));
            clear_row(t, TERM_ROWS - 1);
        }
        cancel_wrap(t);
        break;
    }
    case 'P': {
        int n = csi_arg(t, 0, 1);
        if (n > TERM_COLS - t->cx) n = TERM_COLS - t->cx;
        for (int k = 0; k < n; k++) {
            memmove(&t->cells[t->cy][t->cx], &t->cells[t->cy][t->cx + 1],
                    sizeof(TermCell) * (TERM_COLS - t->cx - 1));
            clear_cells(t, t->cy, TERM_COLS - 1, TERM_COLS - 1);
        }
        cancel_wrap(t);
        break;
    }
    case '@': {
        int n = csi_arg(t, 0, 1);
        if (n > TERM_COLS - t->cx) n = TERM_COLS - t->cx;
        for (int k = 0; k < n; k++) {
            memmove(&t->cells[t->cy][t->cx + 1], &t->cells[t->cy][t->cx],
                    sizeof(TermCell) * (TERM_COLS - t->cx - 1));
            clear_cells(t, t->cy, t->cx, t->cx);
        }
        cancel_wrap(t);
        break;
    }
    case 'X': {
        int n = csi_arg(t, 0, 1);
        clear_cells(t, t->cy, t->cx, t->cx + n - 1);
        cancel_wrap(t);
        break;
    }
    case 'S':
        scroll_up_lines(t, csi_arg(t, 0, 1));
        cancel_wrap(t);
        break;
    case 'T':
        scroll_down_lines(t, csi_arg(t, 0, 1));
        cancel_wrap(t);
        break;
    case 'm':
        handle_sgr(t);
        break;
    case 's':
        t->saved_x = t->cx;
        t->saved_y = t->cy;
        break;
    case 'u':
        t->cx = t->saved_x;
        t->cy = t->saved_y;
        clamp_cursor(t);
        cancel_wrap(t);
        break;
    case 'h':
    case 'l':
        if (final == 'h' && csi_arg(t, 0, 0) == 25) t->cursor_visible = 1;
        else if (final == 'l' && csi_arg(t, 0, 0) == 25) t->cursor_visible = 0;
        break;
    default:
        break;
    }
}

static void utf8_put(Terminal *t, unsigned char b)
{
    if (b < 0x80) {
        t->utf_need = 0;
        put_cell(t, b);
        return;
    }
    if ((b & 0xE0) == 0xC0) {
        t->utf_cp = b & 0x1F;
        t->utf_need = 1;
    } else if ((b & 0xF0) == 0xE0) {
        t->utf_cp = b & 0x0F;
        t->utf_need = 2;
    } else if ((b & 0xF8) == 0xF0) {
        t->utf_cp = b & 0x07;
        t->utf_need = 3;
    } else if ((b & 0xC0) == 0x80 && t->utf_need > 0) {
        t->utf_cp = (t->utf_cp << 6) | (b & 0x3F);
        if (--t->utf_need == 0) put_cell(t, t->utf_cp);
    } else {
        t->utf_need = 0;
        put_cell(t, '?');
    }
}

static void feed_byte(Terminal *t, unsigned char b)
{
    if (t->state == 1) { /* ESC */
        if (b == '[') {
            t->state = 2;
            t->csi_n = 1;
            t->csi_params[0] = 0;
            t->csi_private = 0;
            t->csi_has = 0;
        } else if (b == ']') {
            t->state = 3;
        } else if (b == '(') {
            t->state = 5;
        } else if (b == '7') {
            t->saved_x = t->cx; t->saved_y = t->cy;
            t->state = 0;
        } else if (b == '8') {
            t->cx = t->saved_x; t->cy = t->saved_y; clamp_cursor(t); cancel_wrap(t);
            t->state = 0;
        } else if (b == 'M') {
            if (t->cy > 0) t->cy--;
            else scroll_down_lines(t, 1);
            t->state = 0;
        } else if (b == 'D') {
            linefeed(t);
            t->state = 0;
        } else if (b == 'E') {
            t->cx = 0; linefeed(t); t->state = 0;
        } else if (b == 'c') {
            t->fg = TERM_DEFAULT_COLOR; t->bg = TERM_DEFAULT_COLOR; t->attr = 0;
            t->cx = t->cy = 0; t->hist_n = 0; t->view_off = 0;
            for (int y = 0; y < TERM_ROWS; y++) clear_row(t, y);
            t->state = 0;
        } else {
            t->state = 0;
        }
        return;
    }
    if (t->state == 2) { /* CSI */
        if (b >= '0' && b <= '9') {
            int idx = t->csi_n - 1;
            if (idx < 0) idx = 0;
            int v = t->csi_params[idx] * 10 + (b - '0');
            if (v > 99999) v = 99999;
            t->csi_params[idx] = v;
            t->csi_has = 1;
            return;
        }
        if (b == ';') {
            if (t->csi_n < 16) t->csi_params[t->csi_n++] = 0;
            t->csi_has = 0;
            return;
        }
        if (b == '?' || b == '>' || b == '!') {
            t->csi_private = 1;
            return;
        }
        if (b >= 0x40 && b <= 0x7e) {
            t->state = 0;
            csi_dispatch(t, (char)b);
            return;
        }
        if (b == 0x1b) t->state = 1;
        return;
    }
    if (t->state == 3) { /* OSC */
        if (b == 0x07) t->state = 0;
        else if (b == 0x1b) t->state = 4;
        return;
    }
    if (t->state == 4) { /* OSC terminated by ESC \ */
        if (b == '\\') t->state = 0;
        else if (b != 0x1b) t->state = 3;
        return;
    }
    if (t->state == 5) { /* charset selection */
        t->state = 0;
        return;
    }

    if (b == 0x1b) { t->state = 1; cancel_wrap(t); return; }
    if (b == '\r') { t->cx = 0; cancel_wrap(t); return; }
    if (b == '\n' || b == '\v' || b == '\f') { linefeed(t); return; }
    if (b == '\b') {
        if (t->wrap_next) cancel_wrap(t);
        else if (t->cx > 0) t->cx--;
        return;
    }
    if (b == '\t') {
        cancel_wrap(t);
        int nx = (t->cx + 8) & ~7;
        if (nx >= TERM_COLS) nx = TERM_COLS - 1;
        t->cx = nx;
        return;
    }
    if (b == '\r' || b == 0) return;
    if (b < 0x20) return;
    utf8_put(t, b);
}

void term_init(Terminal *t)
{
    memset(t, 0, sizeof(*t));
    t->fd = -1;
    t->pid = -1;
    t->fg = TERM_DEFAULT_COLOR;
    t->bg = TERM_DEFAULT_COLOR;
    t->cursor_visible = 1;
    for (int y = 0; y < TERM_ROWS; y++) clear_row(t, y);
}

void term_feed(Terminal *t, const char *s, size_t n)
{
    if (!s) return;
    t->view_off = 0;
    for (size_t i = 0; i < n; i++) feed_byte(t, (unsigned char)s[i]);
}

static void feed_text(Terminal *t, const char *s) { term_feed(t, s, strlen(s)); }

void term_demo(Terminal *t, int python_mode)
{
    term_init(t);
    if (python_mode) {
        feed_text(t,
            "\x1b[36mPython 3.11.2 (Debian)\x1b[0m\r\n"
            ">>> print('Hello from Python')\r\n"
            "Hello from Python\r\n"
            ">>> \r\n");
    } else {
        feed_text(t,
            "\x1b[32mhzy@M5StackZero\x1b[0m:\x1b[34m~\x1b[0m$ ls /usr/share/APPLaunch/bin\r\n"
            "M5CardputerZero-APPLaunch  M5CardputerZero-AppStore\r\n"
            "M5CardputerZero-Calculator  ZClaw\r\n"
            "hzy@M5StackZero:~$ echo \"Hello from CLI\"\r\n"
            "Hello from CLI\r\n"
            "hzy@M5StackZero:~$ ");
    }
}

void term_scroll_back(Terminal *t, int pages)
{
    if (!t) return;
    if (pages > 0) {
        t->view_off += pages * (TERM_ROWS - 1);
        if (t->view_off > t->hist_n) t->view_off = t->hist_n;
    } else if (pages < 0) {
        t->view_off += pages * (TERM_ROWS - 1);
        if (t->view_off < 0) t->view_off = 0;
    }
}

void term_scroll_reset(Terminal *t) { if (t) t->view_off = 0; }

static char **build_env(void)
{
    int en = 0;
    if (environ) while (environ[en]) en++;
    char **env = (char **)calloc((size_t)en + 4, sizeof(char *));
    if (!env) return NULL;
    int j = 0;
    for (int i = 0; i < en; i++) {
        if (strncmp(environ[i], "TERM=", 5) == 0 || strncmp(environ[i], "COLORTERM=", 10) == 0) continue;
        env[j++] = strdup(environ[i]);
    }
    env[j++] = strdup("TERM=xterm-256color");
    env[j++] = strdup("COLORTERM=truecolor");
    env[j] = NULL;
    return env;
}

static void free_env(char **env)
{
    if (!env) return;
    for (int i = 0; env[i]; i++) free(env[i]);
    free(env);
}

static const char *find_exe(const char *name, char *out, size_t cap)
{
    const char *path = getenv("PATH");
    if (!path || !*path) path = "/usr/local/bin:/usr/bin:/bin";
    const char *p = path;
    while (*p) {
        const char *sep = strchr(p, ':');
        size_t len = sep ? (size_t)(sep - p) : strlen(p);
        if (len > 0 && len + 1 + strlen(name) + 1 <= cap) {
            memcpy(out, p, len);
            out[len] = '/';
            strcpy(out + len + 1, name);
            if (access(out, X_OK) == 0) return out;
        }
        if (!sep) break;
        p = sep + 1;
    }
    if (snprintf(out, cap, "/usr/bin/%s", name) < (int)cap && access(out, X_OK) == 0) return out;
    out[0] = 0;
    return out;
}

static int term_start_exec(Terminal *t, char *const argv[])
{
    if (t->fd >= 0 || t->pid > 0) term_stop(t);
    t->exited = 0;
    t->hist_n = 0;
    t->view_off = 0;

    int master = posix_openpt(O_RDWR | O_NOCTTY);
    if (master < 0) {
        term_feed(t, "Error: posix_openpt failed\r\n", 29);
        t->exited = 1;
        return -1;
    }
    if (grantpt(master) != 0 || unlockpt(master) != 0) {
        term_feed(t, "Error: grantpt/unlockpt failed\r\n", 33);
        close(master);
        t->exited = 1;
        return -1;
    }
    char slave_name[128];
    if (ptsname_r(master, slave_name, sizeof(slave_name)) != 0) {
        term_feed(t, "Error: ptsname failed\r\n", 23);
        close(master);
        t->exited = 1;
        return -1;
    }
    int slave = open(slave_name, O_RDWR | O_NOCTTY);
    if (slave < 0) {
        term_feed(t, "Error: open PTY slave failed\r\n", 30);
        close(master);
        t->exited = 1;
        return -1;
    }
    struct winsize ws;
    memset(&ws, 0, sizeof(ws));
    ws.ws_row = TERM_ROWS;
    ws.ws_col = TERM_COLS;
    ioctl(slave, TIOCSWINSZ, &ws);

    char **env = build_env();
    if (!env) {
        term_feed(t, "Error: out of memory\r\n", 22);
        close(slave); close(master);
        t->exited = 1;
        return -1;
    }
    char home[512];
    const char *hp = getenv("HOME");
    snprintf(home, sizeof(home), "%s", (hp && *hp) ? hp : "/");

    pid_t pid = fork();
    if (pid < 0) {
        term_feed(t, "Error: fork failed\r\n", 20);
        free_env(env);
        close(slave); close(master);
        t->exited = 1;
        return -1;
    }
    if (pid == 0) {
        setsid();
        ioctl(slave, TIOCSCTTY, 0);
        dup2(slave, 0);
        dup2(slave, 1);
        dup2(slave, 2);
        if (slave > 2) close(slave);
        if (master > 2) close(master);
        if (home[0]) chdir(home);
        execve(argv[0], argv, env);
        _exit(127);
    }
    free_env(env);
    close(slave);
    fcntl(master, F_SETFL, fcntl(master, F_GETFL, 0) | O_NONBLOCK);
    t->fd = master;
    t->pid = pid;
    t->running = 1;
    t->exited = 0;
    t->cx = 0; t->cy = 0;
    t->hist_n = 0; t->view_off = 0;
    for (int y = 0; y < TERM_ROWS; y++) clear_row(t, y);
    return 0;
}

int term_start_argv(Terminal *t, char *const argv[])
{
    if (!argv || !argv[0] || !argv[0][0]) {
        term_feed(t, "Error: invalid command\r\n", 25);
        t->exited = 1;
        return -1;
    }
    return term_start_exec(t, argv);
}

int term_start(Terminal *t, int python_mode)
{
    if (t->fd >= 0 || t->pid > 0) term_stop(t);
    char pybuf[512];
    char *argv[4];
    if (python_mode) {
        const char *py = find_exe("python3", pybuf, sizeof(pybuf));
        if (!py || !*py) {
            term_feed(t, "Error: python3 not found\r\n", 26);
            t->exited = 1;
            return -1;
        }
        argv[0] = pybuf;
        argv[1] = "-u";
        argv[2] = "-i";
        argv[3] = NULL;
    } else {
        const char *sh = find_exe("zsh", pybuf, sizeof(pybuf));
        if (!sh || !*sh)
            snprintf(pybuf, sizeof(pybuf), "%s", "/bin/bash");
        argv[0] = pybuf;
        argv[1] = "-i";
        argv[2] = NULL;
        argv[3] = NULL;
    }
    return term_start_exec(t, argv);
}

void term_stop(Terminal *t)
{
    if (!t) return;
    if (t->fd >= 0) { close(t->fd); t->fd = -1; }
    if (t->pid > 0) {
        pid_t pid = t->pid;
        int st;
        kill(-pid, SIGHUP);
        kill(pid, SIGHUP);
        int done = 0;
        for (int i = 0; i < 20; i++) {
            pid_t r = waitpid(pid, &st, WNOHANG);
            if (r == pid || (r < 0 && errno == ECHILD)) { done = 1; break; }
            usleep(5000);
        }
        if (!done) {
            kill(-pid, SIGKILL);
            kill(pid, SIGKILL);
            waitpid(pid, &st, 0);
        }
        t->pid = -1;
    }
    t->running = 0;
}

int term_read(Terminal *t)
{
    if (!t || t->fd < 0) return 0;
    int changed = 0;
    char buf[2048];
    for (int rounds = 0; rounds < 16; rounds++) {
        ssize_t n = read(t->fd, buf, sizeof(buf));
        if (n > 0) {
            term_feed(t, buf, (size_t)n);
            changed = 1;
            if (n < (ssize_t)sizeof(buf)) continue;
        } else if (n < 0 && errno == EINTR) {
            continue;
        } else {
            break;
        }
    }
    return changed;
}

int term_poll_exit(Terminal *t)
{
    if (!t || t->pid <= 0) return 0;
    int st;
    pid_t r = waitpid(t->pid, &st, WNOHANG);
    if (r == t->pid || (r < 0 && errno == ECHILD)) {
        /* Drain any output still buffered in the PTY before closing it,
           otherwise the final prompt/message of the child is lost. */
        if (t->fd >= 0) {
            char buf[2048];
            for (int rounds = 0; rounds < 16; rounds++) {
                ssize_t n = read(t->fd, buf, sizeof(buf));
                if (n > 0) {
                    term_feed(t, buf, (size_t)n);
                    if (n < (ssize_t)sizeof(buf)) continue;
                } else if (n < 0 && errno == EINTR) {
                    continue;
                } else {
                    break;
                }
            }
            close(t->fd);
            t->fd = -1;
        }
        t->pid = -1;
        t->running = 0;
        if (!t->exited) {
            t->exited = 1;
            return 1;
        }
    }
    return 0;
}

void term_write(Terminal *t, const char *s, size_t n)
{
    if (!t || t->fd < 0 || !s || n == 0) return;
    size_t off = 0;
    int tries = 0;
    while (off < n && tries < 20) {
        ssize_t w = write(t->fd, s + off, n - off);
        if (w > 0) { off += (size_t)w; }
        else if (w < 0 && errno == EINTR) { continue; }
        else if (w < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) { usleep(1000); tries++; }
        else break;
    }
    t->view_off = 0;
}

static int term_cp_utf8(uint32_t cp, char *out)
{
    if (cp < 0x80) { out[0] = (char)cp; return 1; }
    if (cp < 0x800) { out[0] = (char)(0xC0 | (cp >> 6)); out[1] = (char)(0x80 | (cp & 63)); return 2; }
    if (cp < 0x10000) { out[0] = (char)(0xE0 | (cp >> 12)); out[1] = (char)(0x80 | ((cp >> 6) & 63)); out[2] = (char)(0x80 | (cp & 63)); return 3; }
    out[0] = (char)(0xF0 | (cp >> 18)); out[1] = (char)(0x80 | ((cp >> 12) & 63));
    out[2] = (char)(0x80 | ((cp >> 6) & 63)); out[3] = (char)(0x80 | (cp & 63)); return 4;
}

static void term_row_text(const TermCell *row, char *out, size_t cap)
{
    int col = TERM_COLS;
    while (col > 0 && (row[col - 1].cp == ' ' || row[col - 1].cp == 0)) col--;
    size_t o = 0;
    for (int i = 0; i < col && o + 5 < cap; i++) {
        uint32_t cp = row[i].cp ? row[i].cp : ' ';
        if (row[i].attr & TERM_ATTR_INVISIBLE) cp = ' ';
        o += (size_t)term_cp_utf8(cp, out + o);
    }
    out[o] = 0;
}

int term_snapshot(const Terminal *t, char *out, size_t cap)
{
    if (!t || !out || cap == 0) return 0;
    size_t o = 0;
    out[0] = 0;
    char line[TERM_COLS * 4 + 8];
    for (int i = 0; i < t->hist_n; i++) {
        term_row_text(t->hist[i], line, sizeof(line));
        int n = snprintf(out + o, cap - o, "%s\n", line);
        if (n < 0 || (size_t)n >= cap - o) break;
        o += (size_t)n;
    }
    for (int r = 0; r < TERM_ROWS; r++) {
        term_row_text(t->cells[r], line, sizeof(line));
        int n = snprintf(out + o, cap - o, "%s\n", line);
        if (n < 0 || (size_t)n >= cap - o) break;
        o += (size_t)n;
    }
    return (int)o;
}

static int contains_ci(const char *hay, const char *needle)
{
    if (!needle || !*needle) return 1;
    size_t nl = strlen(needle);
    for (const char *p = hay; *p; p++) {
        size_t i = 0;
        while (i < nl && p[i] && tolower((unsigned char)p[i]) == tolower((unsigned char)needle[i])) i++;
        if (i == nl) return 1;
    }
    return 0;
}

int term_search(Terminal *t, const char *needle, int dir)
{
    if (!t || !needle || !*needle) return 0;
    int total = t->hist_n + TERM_ROWS;
    int start_line;
    if (t->hist_n <= 0) start_line = 0;
    else start_line = t->hist_n - t->view_off + (dir < 0 ? TERM_ROWS : 0);
    if (start_line < 0) start_line = 0;
    if (start_line >= total) start_line = total - 1;
    char line[TERM_COLS * 4 + 8];
    for (int step = 1; step <= total; step++) {
        int idx;
        if (dir < 0) { idx = start_line - step; if (idx < 0) idx += total + 1; }
        else { idx = start_line + step; if (idx >= total) idx -= total; }
        if (idx < 0 || idx >= total) continue;
        if (idx < t->hist_n) term_row_text(t->hist[idx], line, sizeof(line));
        else term_row_text(t->cells[idx - t->hist_n], line, sizeof(line));
        if (contains_ci(line, needle)) {
            int newer = t->hist_n - idx;
            if (newer < 0) newer = 0;
            if (newer > t->hist_n) newer = t->hist_n;
            t->view_off = newer;
            return 1;
        }
    }
    return 0;
}
