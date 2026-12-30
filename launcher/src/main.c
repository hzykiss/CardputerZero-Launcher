#define _GNU_SOURCE
#include "app.h"
#include "gfx.h"
#include "system.h"
#include "audio.h"

#ifndef ZERO_VERSION
#define ZERO_VERSION "dev"
#endif

#include <errno.h>
#include <fcntl.h>
#include <linux/fb.h>
#include <linux/input.h>
#include <signal.h>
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

static volatile sig_atomic_t g_quit = 0;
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

/* ======================== simulation ======================== */
static int sim_main(const char *screen, const char *out, const char *lang)
{
    g_sim = 1;
    if (!getenv("ZERO_LAUNCHER_CFG")) setenv("ZERO_LAUNCHER_CFG", "/tmp/zero-launcher-sim.conf", 1);
    sys_set_root("/home/hzy/CardputerZero-Launcher/launcher/test-assets");
    if (lang && strcmp(lang, "en") == 0) cfg_lang = 1;
    if (gfx_font_load(font_path()) != 0) {
        fprintf(stderr, "font load failed: %s\n", font_path());
        return 1;
    }
    cfg_load();
    if (lang && strcmp(lang, "en") == 0) cfg_lang = 1;
    app_init();
    if (!app_sim_screen(screen)) {
        fprintf(stderr, "unknown sim screen: %s\n", screen);
        return 1;
    }
    long long now = sys_now_ms();
    app_tick(now);
    app_render(now);
    if (gfx_save_ppm(out) != 0) {
        fprintf(stderr, "failed to write %s\n", out);
        return 1;
    }
    return 0;
}

/* ======================== device ======================== */
static int find_kbd_event(void)
{
    char path[64], name[128];
    const char *want = getenv("ZERO_INPUT_NAME");  /* optional override (testing) */
    if (want && *want) {
        for (int i = 0; i < 32; i++) {
            snprintf(path, sizeof(path), "/dev/input/event%d", i);
            int fd = open(path, O_RDONLY | O_NONBLOCK);
            if (fd < 0) continue;
            memset(name, 0, sizeof(name));
            if (ioctl(fd, EVIOCGNAME(sizeof(name) - 1), name) >= 0 && strstr(name, want)) {
                fprintf(stderr, "input: %s (%s) [override]\n", path, name);
                return fd;
            }
            close(fd);
        }
    }
    for (int i = 0; i < 32; i++) {
        snprintf(path, sizeof(path), "/dev/input/event%d", i);
        int fd = open(path, O_RDONLY | O_NONBLOCK);
        if (fd < 0) continue;
        memset(name, 0, sizeof(name));
        if (ioctl(fd, EVIOCGNAME(sizeof(name) - 1), name) >= 0) {
            if (strstr(name, "tca8418") || strstr(name, "keyboard") || strstr(name, "keys")) {
                fprintf(stderr, "input: %s (%s)\n", path, name);
                return fd;
            }
        }
        close(fd);
    }
    int fd = open("/dev/input/event3", O_RDONLY | O_NONBLOCK);
    if (fd >= 0) fprintf(stderr, "input: fallback /dev/input/event3\n");
    return fd;
}

typedef struct {
    int fd;
    int mmap_ok;
    uint8_t *mem;
    size_t mem_len;
    int line_len, bpp;
} FbDev;

static int fb_open(FbDev *fb)
{
    memset(fb, 0, sizeof(*fb));
    fb->fd = open("/dev/fb0", O_RDWR);
    if (fb->fd < 0) { perror("open /dev/fb0"); return -1; }
    struct fb_var_screeninfo v;
    struct fb_fix_screeninfo f;
    if (ioctl(fb->fd, FBIOGET_VSCREENINFO, &v) < 0 || ioctl(fb->fd, FBIOGET_FSCREENINFO, &f) < 0) {
        perror("fb ioctl");
        close(fb->fd); fb->fd = -1;
        return -1;
    }
    fb->line_len = (int)f.line_length;
    fb->bpp = v.bits_per_pixel;
    fb->mem_len = f.smem_len;
    fprintf(stderr, "fb: %ux%u bpp=%d stride=%d\n", v.xres, v.yres, v.bits_per_pixel, f.line_length);
    if (v.bits_per_pixel != 16 || v.xres < FB_W || v.yres < FB_H) {
        fprintf(stderr, "fb: unsupported format\n");
        close(fb->fd); fb->fd = -1;
        return -1;
    }
    fb->mem = mmap(NULL, fb->mem_len, PROT_READ | PROT_WRITE, MAP_SHARED, fb->fd, 0);
    if (fb->mem == MAP_FAILED) { perror("mmap fb"); close(fb->fd); fb->fd = -1; return -1; }
    fb->mmap_ok = 1;
    return 0;
}

/* Cold boot: getty@tty1 can start before /dev/fb0 or the keypad appears.
 * Wait for both instead of exiting (a quick exit makes getty hit its respawn
 * start-limit and leaves the boot splash on screen forever). */
static int wait_display_and_input(FbDev *fb)
{
    int logged = 0;
    for (;;) {
        if (g_quit) return -1;
        if (access("/dev/fb0", R_OK | W_OK) == 0) {
            if (fb_open(fb) == 0) break;
            logged = 0;
        } else if (!logged) {
            fprintf(stderr, "waiting for /dev/fb0 ...\n");
            logged = 1;
        }
        usleep(200000);
    }
    logged = 0;
    for (;;) {
        if (g_quit) return -1;
        int kbd = find_kbd_event();
        if (kbd >= 0) return kbd;
        if (!logged) {
            fprintf(stderr, "waiting for keypad input ...\n");
            logged = 1;
        }
        usleep(200000);
    }
}

static void fb_flush(FbDev *fb)
{
    if (!fb->mmap_ok) return;
    /* Dirty-region flush: copy only changed row spans into the shared
     * framebuffer instead of rewriting the full 320x170 frame every tick.
     * This keeps idle/partial updates cheap on the SPI/DSI panel path. */
    static uint16_t prev[FB_W * FB_H];
    static int have_prev = 0;
    static int full = -1;
    if (full < 0) full = getenv("ZERO_FB_FULL") && atoi(getenv("ZERO_FB_FULL")) != 0;
    if (!have_prev || full) {
        for (int y = 0; y < FB_H; y++)
            memcpy(fb->mem + (size_t)y * fb->line_len, g_fb + y * FB_W, FB_W * 2);
        memcpy(prev, g_fb, sizeof(prev));
        have_prev = 1;
        return;
    }
    int dirty_rows = 0;
    for (int y = 0; y < FB_H; y++) {
        const uint16_t *src = g_fb + y * FB_W;
        const uint16_t *old = prev + y * FB_W;
        int x0 = 0;
        while (x0 < FB_W && src[x0] == old[x0]) x0++;
        if (x0 == FB_W) continue;
        int x1 = FB_W - 1;
        while (x1 > x0 && src[x1] == old[x1]) x1--;
        int n = x1 - x0 + 1;
        memcpy(fb->mem + (size_t)y * fb->line_len + (size_t)x0 * 2, src + x0, (size_t)n * 2);
        memcpy(prev + y * FB_W + x0, src + x0, (size_t)n * 2);
        dirty_rows++;
    }
    (void)dirty_rows;
}

static FbDev g_fbdev;
static int g_fb_ready = 0;
static int g_kbd_fd = -1;

static int fb_panel_blank(FbDev *fb, int blank)
{
    if (!fb || fb->fd < 0) return -1;
    int level = blank ? FB_BLANK_POWERDOWN : FB_BLANK_UNBLANK;
    int rc = ioctl(fb->fd, FBIOBLANK, level);
    if (rc < 0)
        fprintf(stderr, "[power] FBIOBLANK %d failed: %s\n", level, strerror(errno));
    else
        fprintf(stderr, "[power] FBIOBLANK %d ok\n", level);
    return rc;
}

static void fb_blackout(FbDev *fb)
{
    /* A zero backlight alone does not guarantee that the panel stops showing
     * its last frame (and some panels keep a faint image).  Clear the shared
     * framebuffer to pure black before disabling panel output, then blank the
     * panel via FBIOBLANK just like the stock screensaver does. */
    gfx_clear(0);
    fb_flush(fb);
}

static void on_present(void)
{
    /* flush quickly while a blocking child process (nmcli/bluetoothctl) runs */
    if (!g_fb_ready) return;
    if (app_screen_off_active()) return;
    app_render(sys_now_ms());
    fb_flush(&g_fbdev);
}

static void drain_input(void)
{
    if (g_kbd_fd < 0) return;
    struct input_event ev[64];
    for (;;) {
        fd_set rfds;
        FD_ZERO(&rfds);
        FD_SET(g_kbd_fd, &rfds);
        struct timeval tv = { 0, 0 };
        int r = select(g_kbd_fd + 1, &rfds, NULL, NULL, &tv);
        if (r <= 0 || !FD_ISSET(g_kbd_fd, &rfds)) break;
        ssize_t n = read(g_kbd_fd, ev, sizeof(ev));
        if (n <= 0) break;
    }
}

/* The stock boot splash daemon (fb_load.service) holds DRM master until it
 * sees the official APPLaunch binary start.  We replaced that binary, so ask
 * our root helper to stop fb_load and unblank fb0 before drawing. */
static void prepare_display(void)
{
    pid_t pid = fork();
    if (pid == 0) {
        int fd = open("/dev/null", O_RDWR);
        if (fd >= 0) {
            dup2(fd, 0); dup2(fd, 1); dup2(fd, 2);
            if (fd > 2) close(fd);
        }
        execl("/usr/bin/sudo", "sudo", "-n", "/usr/local/bin/zero-priv",
              "display-prepare", (char *)NULL);
        _exit(127);
    }
    if (pid > 0) {
        int st;
        while (waitpid(pid, &st, 0) < 0 && errno == EINTR) {}
    }
}

static int key_is_shift(int code) { return code == 42 || code == 54; }
static int key_is_ctrl(int code) { return code == 29 || code == 97; }
static int key_is_alt(int code) { return code == 56 || code == 100; }

static long long boot_mono_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long long)ts.tv_sec * 1000LL + ts.tv_nsec / 1000000LL;
}

static int device_main(void)
{
    long long t_boot = boot_mono_ms();
    g_sim = 0;
    signal(SIGINT, on_sig);
    signal(SIGTERM, on_sig);
    signal(SIGPIPE, SIG_IGN);
    if (!getenv("ZERO_LAUNCHER_STDERR")) {
        FILE *lf = freopen("/tmp/zero-launcher.log", "a", stderr);
        (void)lf;
        setvbuf(stderr, NULL, _IONBF, 0);
    }
    FbDev fb;
    int kbd = wait_display_and_input(&fb);
    if (kbd < 0) return 0;
    fprintf(stderr, "[boot] display+input ready after %lld ms\n", boot_mono_ms() - t_boot);
    g_fbdev = fb;
    g_fb_ready = 1;
    g_kbd_fd = kbd;
    sys_drain_input_cb = drain_input;
    prepare_display();
    if (gfx_font_load(font_path()) != 0) {
        fprintf(stderr, "font load failed: %s\n", font_path());
        return 1;
    }
    app_init();
    fprintf(stderr, "[boot] app_init done after %lld ms\n", boot_mono_ms() - t_boot);
    audio_init(sys_root());
    audio_set_enabled(cfg_sound);
    audio_play(SND_STARTUP);
    sys_present_cb = on_present;

    int shift = 0, ctrl = 0, alt = 0, caps = 0;
    long long last_render = 0;
    int need_render = 1;
    int first_frame = 1;
    int last_power_save = -1;
    int last_audio_suspend = -1;
    int last_screen_off = 0;
    while (!g_quit) {
        long long now = sys_now_ms();
        if (app_tick(now)) need_render = 1;
        int screen_off = app_screen_off_active();
        int power_save = app_power_save_active();
        if (screen_off && !last_screen_off) {
            /* Entering screen-off: paint black, flush it, then tell the panel
             * to sleep.  Backlight was already lowered by app.c. */
            fb_blackout(&fb);
            fb_panel_blank(&fb, 1);
            /* pwm_bl_m5stack handles FB blanking by disabling PWM, which on
             * M5IOE1 means full brightness.  Re-assert true duty-0 off. */
            sys_backlight_raw(0);
            need_render = 0;
        } else if (!screen_off && last_screen_off) {
            /* Wake first, then redraw the lock screen over the black frame. */
            fb_panel_blank(&fb, 0);
            need_render = 1;
        }
        last_screen_off = screen_off;
        /* While the screen is dark there is nothing to compose; while locked
         * on the lit lock screen only dirty updates (minute/shake/typing) are
         * drawn.  This removes the old 5 s forced redraws and lets the CPU
         * drop to its lowest state between key presses. */
        if (!screen_off && (need_render || (!power_save && now - last_render >= 5000))) {
            app_render(now);
            fb_flush(&fb);
            if (first_frame) {
                fprintf(stderr, "[boot] first frame after %lld ms\n", boot_mono_ms() - t_boot);
                first_frame = 0;
            }
            last_render = now;
            need_render = 0;
        } else if (screen_off) {
            need_render = 0;
        }
        if (screen_off != last_audio_suspend) {
            last_audio_suspend = screen_off;
            audio_set_suspended(screen_off);
        }
        if (power_save != last_power_save) {
            last_power_save = power_save;
            sys_power_save(power_save);
        }
        int timeout = app_poll_ms(now);
        fd_set rfds;
        FD_ZERO(&rfds);
        FD_SET(kbd, &rfds);
        struct timeval tv;
        tv.tv_sec = timeout / 1000;
        tv.tv_usec = (timeout % 1000) * 1000;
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
                    if (key_is_shift(code)) { shift = (val != 0); continue; }
                    if (key_is_ctrl(code)) { ctrl = (val != 0); continue; }
                    if (key_is_alt(code)) { alt = (val != 0); continue; }
                    if (code == 58) { if (val == 1) caps = !caps; continue; }
                    if (val == 0) {
                        if (app_key(code, 0, shift, ctrl, alt, caps)) need_render = 1;
                        continue;
                    }
                    if (val != 1) continue;
                    long long t2 = sys_now_ms();
                    if (app_key(code, 1, shift, ctrl, alt, caps)) need_render = 1;
                    (void)t2;
                }
            }
        }
        sys_reap();
    }
    return 0;
}

int main(int argc, char **argv)
{
    if (argc >= 2 && (strcmp(argv[1], "--version") == 0 || strcmp(argv[1], "-v") == 0)) {
        printf("%s\n", ZERO_VERSION);
        return 0;
    }
    if (argc >= 3 && strcmp(argv[1], "--sim") == 0) {
        const char *screen = argc >= 4 ? argv[3] : "home";
        /* usage: launcher --sim <out.ppm> <screen> [zh|en] */
        const char *out = argv[2];
        const char *lang = argc >= 5 ? argv[4] : "zh";
        return sim_main(screen, out, lang);
    }
    if (argc >= 4 && strcmp(argv[1], "--screen") == 0) {
        /* launcher --screen <screen> <out.ppm> [zh|en] */
        return sim_main(argv[2], argv[3], argc >= 5 ? argv[4] : "zh");
    }
    return device_main();
}
