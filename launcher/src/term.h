#ifndef ZERO_LAUNCHER_TERM_H
#define ZERO_LAUNCHER_TERM_H

#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>

#define TERM_COLS 38
#define TERM_ROWS 7
#define TERM_HIST 64

#define TERM_DEFAULT_COLOR 0xFFFFFFFFu

enum {
    TERM_ATTR_BOLD = 1 << 0,
    TERM_ATTR_FAINT = 1 << 1,
    TERM_ATTR_UNDERLINE = 1 << 2,
    TERM_ATTR_BLINK = 1 << 3,
    TERM_ATTR_REVERSE = 1 << 4,
    TERM_ATTR_INVISIBLE = 1 << 5,
};

typedef struct {
    uint32_t cp;
    uint32_t fg;   /* 0xRRGGBB or TERM_DEFAULT_COLOR */
    uint32_t bg;
    uint8_t attr;
} TermCell;

typedef struct {
    int fd;
    pid_t pid;
    int running;
    int exited;

    TermCell cells[TERM_ROWS][TERM_COLS];
    TermCell hist[TERM_HIST][TERM_COLS];
    int hist_n;
    int view_off;

    int cx, cy;
    int saved_x, saved_y;
    uint32_t fg, bg;
    uint8_t attr;
    int wrap_next;
    int cursor_visible;

    /* parser state */
    int state;
    int csi_n;
    int csi_params[16];
    int csi_cur;
    int csi_has;
    int csi_private;

    /* incremental UTF-8 decoder */
    int utf_need;
    uint32_t utf_cp;
} Terminal;

void term_init(Terminal *t);
int  term_start(Terminal *t, int python_mode);
int  term_start_argv(Terminal *t, char *const argv[]);
void term_stop(Terminal *t);
int  term_read(Terminal *t);
int  term_poll_exit(Terminal *t);
void term_write(Terminal *t, const char *s, size_t n);
void term_feed(Terminal *t, const char *s, size_t n);
void term_demo(Terminal *t, int python_mode);
void term_scroll_back(Terminal *t, int pages);
void term_scroll_reset(Terminal *t);
int  term_snapshot(const Terminal *t, char *out, size_t cap);
int  term_search(Terminal *t, const char *needle, int dir);

#endif
