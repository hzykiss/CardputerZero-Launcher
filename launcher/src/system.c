#include "system.h"

#include <arpa/inet.h>
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#include <stdio.h>
#include <signal.h>
#include <dirent.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/types.h>
#include <sys/utsname.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#ifndef ZERO_VERSION
#define ZERO_VERSION "dev"
#endif

int g_sim = 0;
void (*sys_present_cb)(void) = NULL;
void (*sys_drain_input_cb)(void) = NULL;

static char g_root[512] = "/usr/share/APPLaunch";
static char g_cfg_path[512] = "";
static char g_ip[40] = "0.0.0.0";

/* ---------------- sim state ---------------- */
static int sim_bright = 100;
static int sim_vol = 60;
static int sim_wifi_on = 1;
static char sim_wifi_ssid[64] = "BM_WIFI_2.4G";
static int sim_wifi_connected = 1;
static int sim_bt_powered = 0;
static int sim_bt_disc = 0;
static char sim_bt_alias[64] = "M5StackZero";
static int sim_bt_removed = 0; /* bitmask of sim paired devices removed */
static int sim_ext5v = 0, sim_grove5v = 0;
static int sim_ntp = 1;
static int sim_adb_enabled = 0;
static long sim_time_off = 0;
static int sim_wifi_scan_gen = 0;
static int sim_wifi_removed = 0; /* bitmask of saved sim networks forgotten */
static char sim_user[64] = "hzy";

void sys_set_root(const char *root)
{
    if (root && *root) snprintf(g_root, sizeof(g_root), "%s", root);
}

const char *sys_root(void) { return g_root; }

const char *sys_home(void)
{
    const char *h = getenv("HOME");
    return h ? h : "/root";
}

long long sys_now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long long)ts.tv_sec * 1000LL + ts.tv_nsec / 1000000LL;
}

int sys_read_file(const char *path, char *buf, size_t cap)
{
    if (!buf || cap == 0) return -1;
    FILE *f = fopen(path, "rb");
    if (!f) { buf[0] = 0; return -1; }
    size_t n = fread(buf, 1, cap - 1, f);
    fclose(f);
    buf[n] = 0;
    return (int)n;
}


int sys_write_file(const char *path, const char *data)
{
    char dir[512];
    snprintf(dir, sizeof(dir), "%s", path);
    char *slash = strrchr(dir, '/');
    if (slash && slash != dir) {
        *slash = 0;
        for (char *p = dir + 1; *p; p++) {
            if (*p == '/') { *p = 0; mkdir(dir, 0755); *p = '/'; }
        }
        mkdir(dir, 0755);
    }
    FILE *f = fopen(path, "wb");
    if (!f) return -1;
    size_t n = data ? strlen(data) : 0;
    if (n && fwrite(data, 1, n, f) != n) { fclose(f); return -1; }
    fclose(f);
    return 0;
}

int sys_read_int_file(const char *path, int def)
{
    char b[64];
    if (sys_read_file(path, b, sizeof(b)) < 0) return def;
    char *p = b;
    while (*p && isspace((unsigned char)*p)) p++;
    if (!*p) return def;
    return atoi(p);
}

int sys_write_int_file(const char *path, int val)
{
    FILE *f = fopen(path, "w");
    if (!f) return -1;
    int rc = fprintf(f, "%d\n", val);
    fclose(f);
    return rc > 0 ? 0 : -1;
}

void sys_reap(void)
{
    if (g_sim) return;
    int st;
    for (;;) {
        pid_t p = waitpid(-1, &st, WNOHANG);
        if (p <= 0) break;
    }
}

static long long mono_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long long)ts.tv_sec * 1000LL + ts.tv_nsec / 1000000LL;
}

/* run command, capture stdout (cap bytes), return exit code; -1 on spawn error.
 * A timeout prevents a missing/blocked service (bluetoothd, NetworkManager,
 * PipeWire) from freezing the launcher before the first frame or on a key. */
static int run_cmd_timeout(char *const argv[], char *out, size_t cap, int *exit_code, int timeout_ms)
{
    if (out && cap) out[0] = 0;
    if (exit_code) *exit_code = -1;
    if (g_sim) return -1;
    if (timeout_ms <= 0) timeout_ms = 4000;
    int pfd[2];
    if (pipe(pfd) != 0) return -1;
    pid_t pid = fork();
    if (pid < 0) { close(pfd[0]); close(pfd[1]); return -1; }
    if (pid == 0) {
        setpgid(0, 0);
        close(pfd[0]);
        dup2(pfd[1], STDOUT_FILENO);
        close(pfd[1]);
        int dn = open("/dev/null", O_RDWR);
        if (dn >= 0) { dup2(dn, STDIN_FILENO); dup2(dn, STDERR_FILENO); if (dn > 2) close(dn); }
        setenv("LC_ALL", "C", 1);
        execvp(argv[0], argv);
        _exit(127);
    }
    close(pfd[1]);
    int fl = fcntl(pfd[0], F_GETFL, 0);
    if (fl >= 0) fcntl(pfd[0], F_SETFL, fl | O_NONBLOCK);
    size_t len = 0;
    char tmp[512];
    int eof = 0, st = 0, done = 0, timed_out = 0;
    long long deadline = mono_ms() + timeout_ms;
    while (!done) {
        if (!eof) {
            for (;;) {
                ssize_t n = read(pfd[0], tmp, sizeof(tmp));
                if (n > 0) {
                    if (out && cap > 1) {
                        size_t room = cap - 1 - len;
                        size_t cpy = (size_t)n < room ? (size_t)n : room;
                        memcpy(out + len, tmp, cpy);
                        len += cpy;
                        out[len] = 0;
                    }
                } else if (n == 0) { eof = 1; break; }
                else if (errno == EINTR) continue;
                else if (errno == EAGAIN || errno == EWOULDBLOCK) break;
                else { eof = 1; break; }
            }
        }
        pid_t w = waitpid(pid, &st, WNOHANG);
        if (w == pid) { done = 1; break; }
        if (w < 0 && errno != EINTR) { done = 1; break; }
        if (mono_ms() >= deadline) {
            timed_out = 1;
            kill(-pid, SIGKILL);
            kill(pid, SIGKILL);
            while (waitpid(pid, &st, 0) < 0 && errno == EINTR) {}
            done = 1;
            break;
        }
        usleep(5000);
    }
    /* drain whatever the child wrote just before exiting */
    if (!eof) {
        for (;;) {
            ssize_t n = read(pfd[0], tmp, sizeof(tmp));
            if (n > 0 && out && cap > 1) {
                size_t room = cap - 1 - len;
                size_t cpy = (size_t)n < room ? (size_t)n : room;
                memcpy(out + len, tmp, cpy);
                len += cpy;
                out[len] = 0;
            } else if (n <= 0) break;
        }
    }
    close(pfd[0]);
    int rc = -1;
    if (timed_out) rc = 124;
    else if (WIFEXITED(st)) rc = WEXITSTATUS(st);
    else if (WIFSIGNALED(st)) rc = 128 + WTERMSIG(st);
    if (exit_code) *exit_code = rc;
    return 0;
}

/* Like run_cmd_timeout(), but feeds a small stdin payload to the child
 * (used for chpasswd; the payload is never put on a command line). */
static int run_cmd_input_timeout(char *const argv[], const char *input, char *out, size_t cap,
                                 int *exit_code, int timeout_ms)
{
    if (out && cap) out[0] = 0;
    if (exit_code) *exit_code = -1;
    if (g_sim) return -1;
    if (timeout_ms <= 0) timeout_ms = 4000;
    int ip[2] = { -1, -1 };
    if (input && *input) {
        if (pipe(ip) != 0) return -1;
    }
    int pfd[2];
    if (pipe(pfd) != 0) {
        if (ip[0] >= 0) { close(ip[0]); close(ip[1]); }
        return -1;
    }
    pid_t pid = fork();
    if (pid < 0) {
        close(pfd[0]); close(pfd[1]);
        if (ip[0] >= 0) { close(ip[0]); close(ip[1]); }
        return -1;
    }
    if (pid == 0) {
        setpgid(0, 0);
        close(pfd[0]);
        dup2(pfd[1], STDOUT_FILENO);
        close(pfd[1]);
        if (ip[0] >= 0) {
            close(ip[1]);
            dup2(ip[0], STDIN_FILENO);
            if (ip[0] > 2) close(ip[0]);
        } else {
            int dn = open("/dev/null", O_RDONLY);
            if (dn >= 0) { dup2(dn, STDIN_FILENO); if (dn > 2) close(dn); }
        }
        int dnw = open("/dev/null", O_WRONLY);
        if (dnw >= 0) { dup2(dnw, STDERR_FILENO); if (dnw > 2) close(dnw); }
        setenv("LC_ALL", "C", 1);
        execvp(argv[0], argv);
        _exit(127);
    }
    close(pfd[1]);
    if (ip[0] >= 0) {
        close(ip[0]);
        struct sigaction old, ign;
        memset(&ign, 0, sizeof(ign));
        sigaction(SIGPIPE, NULL, &old);
        ign = old;
        ign.sa_handler = SIG_IGN;
        sigemptyset(&ign.sa_mask);
        sigaction(SIGPIPE, &ign, NULL);
        const char *q = input;
        size_t left = strlen(input);
        while (left > 0) {
            ssize_t w = write(ip[1], q, left);
            if (w > 0) { q += w; left -= (size_t)w; }
            else if (w < 0 && errno == EINTR) continue;
            else break;
        }
        sigaction(SIGPIPE, &old, NULL);
        close(ip[1]);
    }
    int fl = fcntl(pfd[0], F_GETFL, 0);
    if (fl >= 0) fcntl(pfd[0], F_SETFL, fl | O_NONBLOCK);
    size_t len = 0;
    char tmp[512];
    int eof = 0, st = 0, done = 0, timed_out = 0;
    long long deadline = mono_ms() + timeout_ms;
    while (!done) {
        if (!eof) {
            for (;;) {
                ssize_t n = read(pfd[0], tmp, sizeof(tmp));
                if (n > 0) {
                    if (out && cap > 1) {
                        size_t room = cap - 1 - len;
                        size_t cpy = (size_t)n < room ? (size_t)n : room;
                        memcpy(out + len, tmp, cpy);
                        len += cpy;
                        out[len] = 0;
                    }
                } else if (n == 0) { eof = 1; break; }
                else if (errno == EINTR) continue;
                else if (errno == EAGAIN || errno == EWOULDBLOCK) break;
                else { eof = 1; break; }
            }
        }
        pid_t w = waitpid(pid, &st, WNOHANG);
        if (w == pid) { done = 1; break; }
        if (w < 0 && errno != EINTR) { done = 1; break; }
        if (mono_ms() >= deadline) {
            timed_out = 1;
            kill(-pid, SIGKILL);
            kill(pid, SIGKILL);
            while (waitpid(pid, &st, 0) < 0 && errno == EINTR) {}
            done = 1;
            break;
        }
        usleep(5000);
    }
    if (!eof) {
        for (;;) {
            ssize_t n = read(pfd[0], tmp, sizeof(tmp));
            if (n > 0 && out && cap > 1) {
                size_t room = cap - 1 - len;
                size_t cpy = (size_t)n < room ? (size_t)n : room;
                memcpy(out + len, tmp, cpy);
                len += cpy;
                out[len] = 0;
            } else if (n <= 0) break;
        }
    }
    close(pfd[0]);
    int rc = -1;
    if (timed_out) rc = 124;
    else if (WIFEXITED(st)) rc = WEXITSTATUS(st);
    else if (WIFSIGNALED(st)) rc = 128 + WTERMSIG(st);
    if (exit_code) *exit_code = rc;
    return 0;
}

static int run_cmd(char *const argv[], char *out, size_t cap, int *exit_code)
{
    return run_cmd_timeout(argv, out, cap, exit_code, 4000);
}

static int cmd_ok(char *const argv[])
{
    int ec = -1;
    if (run_cmd(argv, NULL, 0, &ec) < 0) return -1;
    return ec == 0 ? 0 : -1;
}

static int cmd_ok_timeout(char *const argv[], int timeout_ms)
{
    int ec = -1;
    if (run_cmd_timeout(argv, NULL, 0, &ec, timeout_ms) < 0) return -1;
    return ec == 0 ? 0 : -1;
}

/* run the root helper installed at /usr/local/bin/zero-priv (via sudo -n) */
static int priv_ok(char *const argv[])
{
    char *args[16];
    int k = 0;
    args[k++] = "sudo";
    args[k++] = "-n";
    args[k++] = "/usr/local/bin/zero-priv";
    for (int i = 0; argv[i] && k < 15; i++) args[k++] = argv[i];
    args[k] = NULL;
    return cmd_ok(args);
}

/* Root helper call with an explicit timeout for slow operations such as
 * cardputer-adb installing packages or restarting systemd units. */
static int priv_ok_timeout(char *const argv[], int timeout_ms)
{
    char *args[16];
    int k = 0;
    args[k++] = "sudo";
    args[k++] = "-n";
    args[k++] = "/usr/local/bin/zero-priv";
    for (int i = 0; argv[i] && k < 15; i++) args[k++] = argv[i];
    args[k] = NULL;
    int ec = -1;
    if (run_cmd_timeout(args, NULL, 0, &ec, timeout_ms) < 0) return -1;
    return ec == 0 ? 0 : -1;
}

static int priv_capture(char *const argv[], const char *input, char *out, size_t cap,
                        int *exit_code, int timeout_ms)
{
    char *args[18];
    int k = 0;
    args[k++] = "sudo";
    args[k++] = "-n";
    args[k++] = "/usr/local/bin/zero-priv";
    for (int i = 0; argv[i] && k < 17; i++) args[k++] = argv[i];
    args[k] = NULL;
    return run_cmd_input_timeout(args, input, out, cap, exit_code, timeout_ms);
}

static void helper_message(const char *out, char *msg, size_t msg_n, const char *fallback)
{
    if (!msg || !msg_n) return;
    const char *p = out ? out : "";
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
    size_t n = 0;
    while (p[n] && p[n] != '\n' && p[n] != '\r' && n + 1 < msg_n) n++;
    while (n > 0 && (p[n - 1] == ' ' || p[n - 1] == '\t')) n--;
    if (n > 0) memcpy(msg, p, n);
    msg[n] = 0;
    if (n == 0 && fallback) snprintf(msg, msg_n, "%s", fallback);
}

static void wipe_secret(char *p, size_t n)
{
    volatile char *v = (volatile char *)p;
    while (n--) *v++ = 0;
}

/* ---------------- config ---------------- */
int cfg_lang = 0;
char cfg_ssh_key[256] = "";
static char sim_tz[48] = "Asia/Shanghai";
/* Single source of truth: font file, labels, tested default scale and
 * persistent config id.  Adding a font requires a FONT_PROFILE(...) entry
 * with its recommended default UI scale in percent (5-step, 100..300) and a
 * unique config id; the compiler rejects a missing argument.  Do not use a
 * bare struct initializer. */
#define FONT_PROFILE(file, zh, en, scale, id) { (file), (zh), (en), (scale), (id) }
const FontProfile g_font_profiles[] = {
    FONT_PROFILE("RGLauncherUI-Pixel.ttf",          "像素字体", "Pixel UI",      160, 5),
    FONT_PROFILE("RGLauncherUI-PixelMono.ttf",      "像素等宽", "Pixel Mono",    120, 6),
    FONT_PROFILE("MesloLGS NF Regular.ttf",         "Nerd 图标", "Nerd Icons",   130, 7),
};
#undef FONT_PROFILE
#define FONT_PROFILE_COUNT ((int)(sizeof(g_font_profiles) / sizeof(g_font_profiles[0])))
_Static_assert(CFG_FONT_DEFAULT >= 0 && CFG_FONT_DEFAULT < FONT_PROFILE_COUNT,
               "CFG_FONT_DEFAULT must point at a valid font profile");
const int g_font_profile_count = FONT_PROFILE_COUNT;


/* ---------------- lock-screen password hash (SHA-256) ---------------- */
typedef struct {
    uint32_t h[8];
    unsigned char buf[64];
    size_t blen;
    uint64_t total;
} Sha256Ctx;

static uint32_t sha_rotr(uint32_t x, unsigned n) { return (x >> n) | (x << (32 - n)); }

static void sha256_block(uint32_t h[8], const unsigned char *p)
{
    static const uint32_t k[64] = {
        0x428a2f98u,0x71374491u,0xb5c0fbcfu,0xe9b5dba5u,0x3956c25bu,0x59f111f1u,0x923f82a4u,0xab1c5ed5u,
        0xd807aa98u,0x12835b01u,0x243185beu,0x550c7dc3u,0x72be5d74u,0x80deb1feu,0x9bdc06a7u,0xc19bf174u,
        0xe49b69c1u,0xefbe4786u,0x0fc19dc6u,0x240ca1ccu,0x2de92c6fu,0x4a7484aau,0x5cb0a9dcu,0x76f988dau,
        0x983e5152u,0xa831c66du,0xb00327c8u,0xbf597fc7u,0xc6e00bf3u,0xd5a79147u,0x06ca6351u,0x14292967u,
        0x27b70a85u,0x2e1b2138u,0x4d2c6dfcu,0x53380d13u,0x650a7354u,0x766a0abbu,0x81c2c92eu,0x92722c85u,
        0xa2bfe8a1u,0xa81a664bu,0xc24b8b70u,0xc76c51a3u,0xd192e819u,0xd6990624u,0xf40e3585u,0x106aa070u,
        0x19a4c116u,0x1e376c08u,0x2748774cu,0x34b0bcb5u,0x391c0cb3u,0x4ed8aa4au,0x5b9cca4fu,0x682e6ff3u,
        0x748f82eeu,0x78a5636fu,0x84c87814u,0x8cc70208u,0x90befffau,0xa4506cebu,0xbef9a3f7u,0xc67178f2u
    };
    uint32_t w[64];
    for (int i = 0; i < 16; i++)
        w[i] = ((uint32_t)p[i * 4] << 24) | ((uint32_t)p[i * 4 + 1] << 16) |
               ((uint32_t)p[i * 4 + 2] << 8) | (uint32_t)p[i * 4 + 3];
    for (int i = 16; i < 64; i++) {
        uint32_t s0 = sha_rotr(w[i - 15], 7) ^ sha_rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
        uint32_t s1 = sha_rotr(w[i - 2], 17) ^ sha_rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    uint32_t a = h[0], b = h[1], c = h[2], d = h[3];
    uint32_t e = h[4], f = h[5], g = h[6], hh = h[7];
    for (int i = 0; i < 64; i++) {
        uint32_t S1 = sha_rotr(e, 6) ^ sha_rotr(e, 11) ^ sha_rotr(e, 25);
        uint32_t ch = (e & f) ^ (~e & g);
        uint32_t t1 = hh + S1 + ch + k[i] + w[i];
        uint32_t S0 = sha_rotr(a, 2) ^ sha_rotr(a, 13) ^ sha_rotr(a, 22);
        uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
        uint32_t t2 = S0 + maj;
        hh = g; g = f; f = e; e = d + t1;
        d = c; c = b; b = a; a = t1 + t2;
    }
    h[0] += a; h[1] += b; h[2] += c; h[3] += d;
    h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
}

static void sha256_init(Sha256Ctx *c)
{
    c->h[0] = 0x6a09e667u; c->h[1] = 0xbb67ae85u; c->h[2] = 0x3c6ef372u; c->h[3] = 0xa54ff53au;
    c->h[4] = 0x510e527fu; c->h[5] = 0x9b05688cu; c->h[6] = 0x1f83d9abu; c->h[7] = 0x5be0cd19u;
    c->blen = 0; c->total = 0;
}

static void sha256_update(Sha256Ctx *c, const unsigned char *p, size_t n)
{
    c->total += n;
    while (n) {
        size_t take = 64 - c->blen;
        if (take > n) take = n;
        memcpy(c->buf + c->blen, p, take);
        c->blen += take; p += take; n -= take;
        if (c->blen == 64) { sha256_block(c->h, c->buf); c->blen = 0; }
    }
}

static void sha256_final(Sha256Ctx *c, unsigned char out[32])
{
    uint64_t bits = c->total * 8;
    unsigned char pad = 0x80;
    sha256_update(c, &pad, 1);
    unsigned char zero = 0;
    while (c->blen != 56) sha256_update(c, &zero, 1);
    unsigned char lenb[8];
    for (int i = 0; i < 8; i++) lenb[i] = (unsigned char)(bits >> (56 - i * 8));
    sha256_update(c, lenb, 8);
    for (int i = 0; i < 8; i++) {
        out[i * 4] = (unsigned char)(c->h[i] >> 24);
        out[i * 4 + 1] = (unsigned char)(c->h[i] >> 16);
        out[i * 4 + 2] = (unsigned char)(c->h[i] >> 8);
        out[i * 4 + 3] = (unsigned char)c->h[i];
    }
}

static void lock_pass_hash_hex(const char *password, char out[65])
{
    static const char *prefix = "zero-launcher-lock-v1:";
    Sha256Ctx c;
    unsigned char d[32];
    sha256_init(&c);
    sha256_update(&c, (const unsigned char *)prefix, strlen(prefix));
    sha256_update(&c, (const unsigned char *)password, strlen(password));
    sha256_final(&c, d);
    static const char hex[] = "0123456789abcdef";
    for (int i = 0; i < 32; i++) {
        out[i * 2] = hex[d[i] >> 4];
        out[i * 2 + 1] = hex[d[i] & 15];
    }
    out[64] = 0;
}

int cfg_lock_pass_enabled(void) { return cfg_lock_pass_hash[0] != 0; }

void cfg_lock_pass_set(const char *password)
{
    if (!password || !*password) { cfg_lock_pass_hash[0] = 0; cfg_lock_pass_len = 0; return; }
    lock_pass_hash_hex(password, cfg_lock_pass_hash);
    size_t n = strlen(password);
    cfg_lock_pass_len = n > 63 ? 63 : (int)n;
}

int cfg_lock_pass_verify(const char *password)
{
    if (!cfg_lock_pass_enabled() || !password) return 0;
    char h[65];
    lock_pass_hash_hex(password, h);
    unsigned diff = 0;
    for (int i = 0; i < 64; i++) diff |= (unsigned)(unsigned char)h[i] ^ (unsigned char)cfg_lock_pass_hash[i];
    return diff == 0;
}

int cfg_font = CFG_FONT_DEFAULT; /* Pixel Mono + 120% default */
int cfg_theme = 0;
int cfg_icon_style = 0;
int cfg_scale = 120;
int cfg_lock_time = 0; /* index 0..6: idle timeout before lock, 0 = never */
int cfg_screen_off_delay = 0; /* index 0..7: screen off after lock, 0 = immediate, 7 = never */
int cfg_lock_key = 1; /* KEY_ESC by default */
char cfg_lock_pass_hash[65] = ""; /* SHA-256 hex; empty = disabled */
int cfg_lock_pass_len = 0; /* number of characters in configured password */
int cfg_external_kb = 0;
int cfg_eth_on = 0;
int cfg_sound = 1;
int cfg_bt_named_only = 1;
int cfg_tab_bar = 1; /* home Tab focuses top bar; off => Up focuses top bar */
char cfg_brand[24] = "ZERO";
char cfg_ssh_host[128] = "192.168.1.1";
char cfg_ssh_port[16] = "22";
char cfg_ssh_user[128] = "pi";
int cfg_snake_hi = 0;
int cfg_tank_hi = 0;
/* Values match QS_* in app.c: settings,bright,vol,bt,wifi,batt,power,clock. */
int cfg_bar_order[CFG_BAR_MAX] = { 1, 8, 2, 3, 4, 5, 6, 7 };
int cfg_bar_on[CFG_BAR_MAX] = { 1, 1, 1, 1, 1, 1, 1, 1 };

static const int g_lock_secs[] = { 0, 10, 30, 60, 120, 180, 300 };
static const int g_screen_off_delays[] = { 0, 10, 30, 60, 120, 180, 300, -1 };

int cfg_lock_seconds(void)
{
    if (cfg_lock_time < 0 || cfg_lock_time > 6) return 0;
    return g_lock_secs[cfg_lock_time];
}

int cfg_screen_off_delay_seconds(void)
{
    if (cfg_screen_off_delay < 0 || cfg_screen_off_delay > 7) return 0;
    return g_screen_off_delays[cfg_screen_off_delay];
}

void cfg_load(void)
{
    static const int bar_def_legacy[CFG_BAR_MAX] = { 1, 2, 3, 4, 5, 6, 7, 8 };
    int raw_order[CFG_BAR_MAX] = { 1, 2, 3, 4, 5, 6, 7, 8 };
    int raw_on[CFG_BAR_MAX] = { 1, 1, 1, 1, 1, 1, 1, 1 };
    int have_order = 0, have_on = 0;
    int have_lock_time = 0, have_screen_off_delay = 0;
    int legacy_lock_time = -1, legacy_screen_off_delay = -1;
    cfg_lock_time = 0;
    cfg_screen_off_delay = 0;
    cfg_lock_key = 1;
    cfg_lock_pass_hash[0] = 0;
    cfg_lock_pass_len = 0;
    for (int i = 0; i < CFG_BAR_MAX; i++) { cfg_bar_order[i] = bar_def_legacy[i]; cfg_bar_on[i] = 1; }
    snprintf(cfg_brand, sizeof(cfg_brand), "ZERO");
    const char *e = getenv("ZERO_LAUNCHER_LANG");
    if (e && (strcmp(e, "en") == 0 || strcmp(e, "EN") == 0)) cfg_lang = 1;
    if (!g_cfg_path[0]) {
        const char *cp = getenv("ZERO_LAUNCHER_CFG");
        if (cp && *cp) snprintf(g_cfg_path, sizeof(g_cfg_path), "%s", cp);
        else snprintf(g_cfg_path, sizeof(g_cfg_path), "%s/.config/zero-launcher/conf", sys_home());
    }
    char buf[1024];
    /* On a fresh install there is no config file yet; keep parsing as an
       empty config so the defaults still flow through the canonicalization
       block below (otherwise cfg_bar_order would remain the legacy array). */
    if (sys_read_file(g_cfg_path, buf, sizeof(buf)) < 0) buf[0] = 0;
    char *save = NULL;
    for (char *line = strtok_r(buf, "\n", &save); line; line = strtok_r(NULL, "\n", &save)) {
        char *eq = strchr(line, '=');
        if (!eq) continue;
        *eq = 0;
        const char *k = line, *v = eq + 1;
        if (strcmp(k, "lang") == 0) cfg_lang = atoi(v) ? 1 : 0;
        else if (strcmp(k, "font") == 0) {
            int fnt = atoi(v), found = 0;
            for (int i = 0; i < g_font_profile_count; i++)
                if (g_font_profiles[i].persist_id == fnt) { cfg_font = i; found = 1; break; }
            if (!found) cfg_font = CFG_FONT_DEFAULT;
        }
        else if (strcmp(k, "theme") == 0) cfg_theme = atoi(v) ? 1 : 0;
        else if (strcmp(k, "icon_style") == 0) { int ic = atoi(v); if (ic >= 0 && ic <= 2) cfg_icon_style = ic; }
        else if (strcmp(k, "scale") == 0) { int sc = atoi(v); if (sc >= 100 && sc <= 300) cfg_scale = sc; }
        else if (strcmp(k, "lock_time") == 0) { int d = atoi(v); if (d >= 0 && d <= 6) { cfg_lock_time = d; have_lock_time = 1; } }
        else if (strcmp(k, "screen_off_delay") == 0) { int d = atoi(v); if (d >= 0 && d <= 7) { cfg_screen_off_delay = d; have_screen_off_delay = 1; } }
        else if (strcmp(k, "lock_key") == 0) { int kc = atoi(v); if (kc > 0 && kc < 256) cfg_lock_key = kc; }
        else if (strcmp(k, "lock_pass_hash") == 0) {
            size_t n = strlen(v);
            int ok = (n == 64);
            for (size_t i = 0; ok && i < n; i++) {
                char c = v[i];
                if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) ok = 0;
            }
            if (ok) snprintf(cfg_lock_pass_hash, sizeof(cfg_lock_pass_hash), "%s", v);
            else cfg_lock_pass_hash[0] = 0;
        }
        else if (strcmp(k, "lock_pass_len") == 0) {
            int n = atoi(v);
            if (n >= 0 && n <= 63) cfg_lock_pass_len = n;
        }
        else if (strcmp(k, "dark_time") == 0) { int d = atoi(v); if (d >= 0 && d <= 6) legacy_lock_time = d; }
        else if (strcmp(k, "lock_delay") == 0) { int d = atoi(v); if (d >= 0 && d <= 7) legacy_screen_off_delay = d; }
        else if (strcmp(k, "external_kb") == 0) cfg_external_kb = atoi(v) ? 1 : 0;
        else if (strcmp(k, "eth") == 0) cfg_eth_on = atoi(v) ? 1 : 0;
        else if (strcmp(k, "sound") == 0) cfg_sound = atoi(v) ? 1 : 0;
        else if (strcmp(k, "bt_named_only") == 0) cfg_bt_named_only = atoi(v) ? 1 : 0;
        else if (strcmp(k, "tab_bar") == 0) cfg_tab_bar = atoi(v) ? 1 : 0;
        else if (strcmp(k, "brand") == 0 && *v) snprintf(cfg_brand, sizeof(cfg_brand), "%.23s", v);
        else if (strcmp(k, "ssh_host") == 0) snprintf(cfg_ssh_host, sizeof(cfg_ssh_host), "%.127s", v);
        else if (strcmp(k, "ssh_port") == 0) snprintf(cfg_ssh_port, sizeof(cfg_ssh_port), "%.15s", v);
        else if (strcmp(k, "ssh_user") == 0) snprintf(cfg_ssh_user, sizeof(cfg_ssh_user), "%.127s", v);
        else if (strcmp(k, "ssh_key") == 0) snprintf(cfg_ssh_key, sizeof(cfg_ssh_key), "%.255s", v);
        else if (strcmp(k, "snake_hi") == 0) { int x = atoi(v); if (x >= 0 && x < 1000000) cfg_snake_hi = x; }
        else if (strcmp(k, "tank_hi") == 0) { int x = atoi(v); if (x >= 0 && x < 1000000) cfg_tank_hi = x; }
        else if (strcmp(k, "bar_order") == 0) {
            int vals[CFG_BAR_MAX], n = 0, ok = 1, seen[CFG_BAR_MAX + 1] = {0};
            const char *p = v;
            while (*p && n < CFG_BAR_MAX) {
                while (*p == ' ' || *p == ',') p++;
                if (!*p) break;
                char *end = NULL;
                long x = strtol(p, &end, 10);
                if (end == p || x < 1 || x > CFG_BAR_MAX || seen[x]) { ok = 0; break; }
                seen[x] = 1; vals[n++] = (int)x; p = end;
            }
            while (*p == ' ' || *p == ',') p++;
            if (ok && *p == 0) {
                for (int x = 1; x <= CFG_BAR_MAX; x++)
                    if (!seen[x] && n < CFG_BAR_MAX) vals[n++] = x;
                if (n == CFG_BAR_MAX) { for (int i = 0; i < CFG_BAR_MAX; i++) raw_order[i] = vals[i]; have_order = 1; }
            }
        } else if (strcmp(k, "bar_on") == 0) {
            int vals[CFG_BAR_MAX], n = 0, ok = 1;
            const char *p = v;
            while (*p && n < CFG_BAR_MAX) {
                while (*p == ' ' || *p == ',') p++;
                if (!*p) break;
                if (*p != '0' && *p != '1') { ok = 0; break; }
                vals[n++] = *p++ - '0';
            }
            while (*p == ' ' || *p == ',') p++;
            if (ok && *p == 0 && n == CFG_BAR_MAX) {
                for (int i = 0; i < CFG_BAR_MAX; i++) raw_on[i] = vals[i];
                have_on = 1;
            }
        }
    }
    /* Migrate older configs: dark_time used to be the idle screen-off timeout and
     * lock_delay the delay after screen off.  The roles are now swapped: auto
     * lock happens first on idle, then screen off follows after lock. */
    if (!have_lock_time && legacy_lock_time >= 0) cfg_lock_time = legacy_lock_time;
    if (!have_screen_off_delay && legacy_screen_off_delay >= 0)
        cfg_screen_off_delay = legacy_screen_off_delay;
    if (!cfg_lock_pass_hash[0]) cfg_lock_pass_len = 0;
    /* Persisted files from older builds stored a legacy positional order
     * (1,2,...,8) where focus/editor order disagreed with the right-hand
     * icon cluster.  Canonicalize to visual left-to-right focus order:
     * Settings (far left), Clock (centre), then movable icons in their
     * previous relative order.  Visibility was positional, so migrate it
     * by component id before rebuilding the arrays. */
    int on_by_id[CFG_BAR_MAX + 1];
    for (int i = 0; i <= CFG_BAR_MAX; i++) on_by_id[i] = 1;
    if (have_on) {
        for (int i = 0; i < CFG_BAR_MAX; i++) {
            int id = raw_order[i];
            if (id >= 1 && id <= CFG_BAR_MAX) on_by_id[id] = raw_on[i] ? 1 : 0;
        }
    }
    (void)have_order;
    cfg_bar_order[0] = 1;
    cfg_bar_order[1] = 8;
    int pos = 2;
    for (int i = 0; i < CFG_BAR_MAX; i++) {
        int id = raw_order[i];
        if (id != 1 && id != 8 && pos < CFG_BAR_MAX) cfg_bar_order[pos++] = id;
    }
    cfg_bar_on[0] = 1;
    cfg_bar_on[1] = 1;
    for (int i = 2; i < CFG_BAR_MAX; i++) {
        int id = cfg_bar_order[i];
        cfg_bar_on[i] = (id >= 1 && id <= CFG_BAR_MAX) ? on_by_id[id] : 1;
    }
    /* Settings (ZERO) and Clock/Calendar are fixed and always visible. */
    for (int i = 0; i < CFG_BAR_MAX; i++)
        if (cfg_bar_order[i] == 1 || cfg_bar_order[i] == 8) cfg_bar_on[i] = 1;
}

void cfg_save(void)
{
    if (!g_cfg_path[0]) cfg_load();
    char dir[512];
    snprintf(dir, sizeof(dir), "%s", g_cfg_path);
    char *slash = strrchr(dir, '/');
    if (slash) {
        *slash = 0;
        for (char *p = dir + 1; *p; p++) {
            if (*p == '/') { *p = 0; mkdir(dir, 0755); *p = '/'; }
        }
        mkdir(dir, 0755);
    }
    FILE *f = fopen(g_cfg_path, "w");
    if (!f) return;
    int font_id = (cfg_font >= 0 && cfg_font < g_font_profile_count)
                ? g_font_profiles[cfg_font].persist_id
                : g_font_profiles[CFG_FONT_DEFAULT].persist_id;
    fprintf(f, "lang=%d\nfont=%d\ntheme=%d\nicon_style=%d\nscale=%d\nlock_time=%d\nscreen_off_delay=%d\nlock_key=%d\nexternal_kb=%d\neth=%d\nsound=%d\nbt_named_only=%d\ntab_bar=%d\nbar_order=",
            cfg_lang, font_id, cfg_theme, cfg_icon_style, cfg_scale, cfg_lock_time, cfg_screen_off_delay, cfg_lock_key, cfg_external_kb, cfg_eth_on, cfg_sound, cfg_bt_named_only, cfg_tab_bar);
    for (int i = 0; i < CFG_BAR_MAX; i++) fprintf(f, "%s%d", i ? "," : "", cfg_bar_order[i]);
    fprintf(f, "\nbar_on=");
    for (int i = 0; i < CFG_BAR_MAX; i++) fprintf(f, "%s%d", i ? "," : "", cfg_bar_on[i] ? 1 : 0);
    fprintf(f, "\nbrand=%s\nssh_host=%s\nssh_port=%s\nssh_user=%s\nssh_key=%s\nsnake_hi=%d\ntank_hi=%d\nlock_pass_hash=%s\nlock_pass_len=%d\n",
            cfg_brand, cfg_ssh_host, cfg_ssh_port, cfg_ssh_user, cfg_ssh_key, cfg_snake_hi, cfg_tank_hi, cfg_lock_pass_hash, cfg_lock_pass_len);
    fclose(f);
}

/* ---------------- brightness ---------------- */
int sys_backlight_max(void)
{
    if (g_sim) return 100;
    int m = sys_read_int_file("/sys/class/backlight/backlight/max_brightness", 100);
    return m > 0 ? m : 100;
}

int sys_brightness_get(void)
{
    if (g_sim) return sim_bright;
    int max = sys_backlight_max();
    int raw = sys_read_int_file("/sys/class/backlight/backlight/brightness", max);
    int pct = (int)((long)raw * 100 / max + 50 / (max > 0 ? max : 1));
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;
    return pct;
}

int sys_brightness_set(int pct)
{
    if (pct < 1) pct = 1;
    if (pct > 100) pct = 100;
    if (g_sim) { sim_bright = pct; return 0; }
    int max = sys_backlight_max();
    return sys_write_int_file("/sys/class/backlight/backlight/brightness", (int)((long)pct * max / 100));
}

#ifndef I2C_SLAVE_FORCE
#define I2C_SLAVE_FORCE 0x0706
#endif

/*
 * CardputerZero's backlight is pwm_bl_m5stack driving M5IOE1 PWM channel 3.
 * pwm_bl_m5stack turns the PWM channel off (enable bit cleared) for
 * brightness 0, but this board's M5IOE1 leaves the output high when disabled,
 * so brightness=0 physically produces full backlight instead of turning it
 * off.  Keep PWM enabled at frequency 20 kHz and set duty to 0 instead:
 * for channel 3 register 0x22 = 0x80 (enable, duty high=0), 0x21 = 0x00.
 */
static int m5ioe1_backlight_off(void)
{
    if (access("/sys/bus/i2c/devices/1-004f", F_OK) != 0) return -1;
    int fd = open("/dev/i2c-1", O_RDWR);
    if (fd < 0) return -1;
    int ok = -1;
    if (ioctl(fd, I2C_SLAVE_FORCE, 0x4f) == 0) {
        unsigned char hi[2] = { 0x22, 0x80 };
        unsigned char lo[2] = { 0x21, 0x00 };
        if (write(fd, hi, 2) == 2 && write(fd, lo, 2) == 2) ok = 0;
    }
    close(fd);
    return ok;
}

void sys_backlight_raw(int raw)
{
    if (raw < 0) raw = 0;
    if (g_sim) { sim_bright = raw; return; }
    if (raw == 0 && access("/sys/bus/i2c/devices/1-004f", F_OK) == 0) {
        if (m5ioe1_backlight_off() == 0) return;
        /* No i2c permission/error: at least never leave PWM disabled */
        sys_write_int_file("/sys/class/backlight/backlight/brightness", 1);
        return;
    }
    sys_write_int_file("/sys/class/backlight/backlight/brightness", raw);
}

int sys_saved_brightness_get(void) { return sys_brightness_get(); }

/* ---------------- volume ---------------- */
int sys_volume_get(void)
{
    if (g_sim) return sim_vol;
    char out[256];
    char *args[] = { "wpctl", "get-volume", "@DEFAULT_AUDIO_SINK@", NULL };
    int ec = -1;
    if (run_cmd(args, out, sizeof(out), &ec) < 0 || ec != 0) return sim_vol;
    char *p = strstr(out, "Volume:");
    if (!p) return sim_vol;
    float v = strtof(p + 7, NULL);
    int pct = (int)(v * 100.0f + 0.5f);
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;
    sim_vol = pct;
    return pct;
}

int sys_volume_set(int pct)
{
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;
    sim_vol = pct;
    if (g_sim) return 0;
    char val[32];
    snprintf(val, sizeof(val), "%.2f", pct / 100.0f);
    char *args[] = { "wpctl", "set-volume", "@DEFAULT_AUDIO_SINK@", val, NULL };
    return cmd_ok(args);
}

/* ---------------- rfkill helpers ---------------- */
static int rfkill_find(const char *type)
{
    for (int i = 0; i < 16; i++) {
        char path[128], t[32];
        snprintf(path, sizeof(path), "/sys/class/rfkill/rfkill%d/type", i);
        if (sys_read_file(path, t, sizeof(t)) < 0) continue;
        size_t l = strlen(t);
        while (l > 0 && (t[l - 1] == '\n' || t[l - 1] == '\r')) t[--l] = 0;
        if (strcmp(t, type) == 0) return i;
    }
    return -1;
}

static int rfkill_state(const char *type)
{
    int idx = rfkill_find(type);
    if (idx < 0) return -1;
    char path[128];
    snprintf(path, sizeof(path), "/sys/class/rfkill/rfkill%d/state", idx);
    return sys_read_int_file(path, 0);
}

/* try to toggle rfkill through /dev/rfkill (may need permission) */
static void rfkill_write_all(int type, int blocked)
{
    if (g_sim) return;
    int fd = open("/dev/rfkill", O_WRONLY | O_NONBLOCK);
    if (fd < 0) return;
    struct { uint32_t idx; uint8_t type; uint8_t op; uint8_t soft; uint8_t hard; } __attribute__((packed)) ev;
    ev.idx = 0;
    ev.type = (uint8_t)type;   /* 1=wlan, 2=bluetooth */
    ev.op = 3;                 /* RFKILL_OP_CHANGE_ALL */
    ev.soft = blocked ? 1 : 0;
    ev.hard = 0;
    ssize_t n = write(fd, &ev, sizeof(ev));
    (void)n;
    close(fd);
}

/* ---------------- wifi ---------------- */
int sys_wlan_link_up(void)
{
    if (g_sim) return (sim_wifi_on && sim_wifi_connected) ? 1 : 0;
    char b[32];
    if (sys_read_file("/sys/class/net/wlan0/operstate", b, sizeof(b)) < 0) return 0;
    return strncmp(b, "up", 2) == 0 ? 1 : 0;
}

int sys_wlan_carrier(void)
{
    if (g_sim) return (sim_wifi_on && sim_wifi_connected) ? 1 : 0;
    return sys_read_int_file("/sys/class/net/wlan0/carrier", 0) > 0 ? 1 : 0;
}

int sys_wifi_enabled(void)
{
    if (g_sim) return sim_wifi_on;
    int st = rfkill_state("wlan");
    if (st < 0) return 1;
    return st > 0 ? 1 : 0;
}

int sys_wifi_set_enabled(int on)
{
    if (g_sim) { sim_wifi_on = on ? 1 : 0; if (!on) sim_wifi_connected = 0; return 0; }
    char *args[] = { "nmcli", "radio", "wifi", on ? "on" : "off", NULL };
    if (cmd_ok(args) == 0) return 0;
    char *pargs[] = { "wifi", on ? "on" : "off", NULL };
    return priv_ok(pargs);
}

int sys_wifi_connected(char *ssid, size_t n)
{
    if (ssid && n) ssid[0] = 0;
    if (g_sim) {
        if (!sim_wifi_on || !sim_wifi_connected) return 0;
        if (ssid && n) snprintf(ssid, n, "%s", sim_wifi_ssid);
        return 1;
    }
    /* Fast path: a disconnected wlan0 is never "connected"; an associated
     * link reports its SSID via iwgetid in a few milliseconds (vs ~100 ms
     * for a synchronous nmcli query on every status refresh). */
    char state[32];
    if (sys_read_file("/sys/class/net/wlan0/operstate", state, sizeof(state)) >= 0 &&
        strncmp(state, "up", 2) != 0)
        return 0;
    char iw[256];
    int iec = -1;
    const char *iwbin = access("/usr/sbin/iwgetid", X_OK) == 0 ? "/usr/sbin/iwgetid"
                      : (access("/sbin/iwgetid", X_OK) == 0 ? "/sbin/iwgetid" : "iwgetid");
    char *iargs[] = { (char *)iwbin, "-r", "wlan0", NULL };
    if (run_cmd(iargs, iw, sizeof(iw), &iec) == 0 && iec == 0) {
        char *nl = strchr(iw, '\n');
        if (nl) *nl = 0;
        if (iw[0]) {
            if (ssid && n) snprintf(ssid, n, "%s", iw);
            return 1;
        }
    } else if (iec == 127) {
        /* iwgetid unavailable: fall back to nmcli below. */
    }
    char out[2048];
    char *args[] = { "nmcli", "-t", "-f", "DEVICE,TYPE,STATE,CONNECTION", "device", "status", NULL };
    int ec = -1;
    if (run_cmd(args, out, sizeof(out), &ec) < 0 || ec != 0) return 0;
    char *save = NULL;
    for (char *line = strtok_r(out, "\n", &save); line; line = strtok_r(NULL, "\n", &save)) {
        char *f[4] = { NULL, NULL, NULL, NULL };
        char *p = line;
        for (int i = 0; i < 4; i++) {
            f[i] = p;
            char *c = strchr(p, ':');
            if (c) { *c = 0; p = c + 1; } else { p = p + strlen(p); }
        }
        if ((strcmp(f[0], "wlan0") == 0 || (f[1] && strcmp(f[1], "wifi") == 0)) &&
            f[2] && strcmp(f[2], "connected") == 0) {
            if (ssid && n) snprintf(ssid, n, "%s", f[3] ? f[3] : "");
            return 1;
        }
    }
    return 0;
}

int sys_wifi_scan(WifiNet *nets, int max)
{
    if (!nets || max <= 0) return 0;
    if (g_sim) {
        int n = 0;
        WifiNet *w = &nets[n++];
        snprintf(w->ssid, sizeof(w->ssid), "%s", sim_wifi_ssid); w->signal = 78; w->secure = 1; w->in_use = sim_wifi_connected && sim_wifi_on;
        if (n < max) { snprintf(nets[n].ssid, sizeof(nets[n].ssid), "BM_WIFI_5G"); nets[n].signal = 64; nets[n].secure = 1; nets[n].in_use = 0; n++; }
        if (n < max) { snprintf(nets[n].ssid, sizeof(nets[n].ssid), "ZeroLab-Guest"); nets[n].signal = 41; nets[n].secure = 0; nets[n].in_use = 0; n++; }
        if (n < max && (sim_wifi_scan_gen & 1)) { snprintf(nets[n].ssid, sizeof(nets[n].ssid), "TP-LINK_9F2C"); nets[n].signal = 30; nets[n].secure = 1; nets[n].in_use = 0; n++; }
        if (n < max && (sim_wifi_scan_gen & 1)) { snprintf(nets[n].ssid, sizeof(nets[n].ssid), "ChinaNet-7Kx2"); nets[n].signal = 22; nets[n].secure = 1; nets[n].in_use = 0; n++; }
        return n;
    }
    char out[8192];
    char *args[] = { "nmcli", "-t", "-f", "SSID,SIGNAL,SECURITY,IN-USE", "device", "wifi", "list", NULL };
    int ec = -1;
    if (run_cmd(args, out, sizeof(out), &ec) < 0 || ec != 0) return 0;
    int n = 0;
    char *save = NULL;
    for (char *line = strtok_r(out, "\n", &save); line; line = strtok_r(NULL, "\n", &save)) {
        if (!*line) continue;
        /* split into up to 4 fields, keeping empties (SSID may itself contain ':') */
        char *fields[4] = { line, "", "", "" };
        char *p = line;
        for (int i = 0; i < 3; i++) {
            char *c = strchr(p, ':');
            if (!c) break;
            *c = 0;
            fields[i] = p;
            p = c + 1;
            fields[i + 1] = p;
        }
        /* for SSID containing colons the naive split misaligns; require numeric signal */
        while (strchr(fields[1], ':') || (fields[1][0] && !isdigit((unsigned char)fields[1][0]))) {
            /* re-join field0/field1 and re-split from the right is complex; skip malformed */
            break;
        }
        const char *ssid = fields[0];
        int sig = atoi(fields[1]);
        const char *sec = fields[2];
        const char *use = fields[3];
        if (!*ssid) continue;
        if (strcmp(ssid, "--") == 0) continue;
        int secure = (*sec && strcmp(sec, "--") != 0) ? 1 : 0;
        int in_use = (strchr(use, '*') != NULL);
        int found = -1;
        for (int i = 0; i < n; i++) {
            if (strcmp(nets[i].ssid, ssid) == 0) { found = i; break; }
        }
        if (found >= 0) {
            if (sig > nets[found].signal) nets[found].signal = sig;
            if (in_use) nets[found].in_use = 1;
            if (secure) nets[found].secure = 1;
        } else if (n < max) {
            snprintf(nets[n].ssid, sizeof(nets[n].ssid), "%s", ssid);
            nets[n].signal = sig;
            nets[n].secure = secure;
            nets[n].in_use = in_use;
            n++;
        }
    }
    /* sort: in_use first, then signal desc */
    for (int i = 1; i < n; i++) {
        WifiNet key = nets[i];
        int j = i - 1;
        while (j >= 0 && ((nets[j].in_use < key.in_use) ||
                          (nets[j].in_use == key.in_use && nets[j].signal < key.signal))) {
            nets[j + 1] = nets[j];
            j--;
        }
        nets[j + 1] = key;
    }
    return n;
}

void sys_wifi_rescan_async(void)
{
    if (g_sim) { sim_wifi_scan_gen ^= 1; return; }
    pid_t pid = fork();
    if (pid == 0) {
        int dn = open("/dev/null", O_RDWR);
        if (dn >= 0) { dup2(dn, 0); dup2(dn, 1); dup2(dn, 2); if (dn > 2) close(dn); }
        setenv("LC_ALL", "C", 1);
        execlp("nmcli", "nmcli", "device", "wifi", "rescan", (char *)NULL);
        _exit(127);
    }
}

int sys_wifi_connect(const char *ssid, const char *pass)
{
    if (!ssid) return -1;
    if (g_sim) {
        snprintf(sim_wifi_ssid, sizeof(sim_wifi_ssid), "%s", ssid);
        sim_wifi_connected = sim_wifi_on ? 1 : 0;
        return 0;
    }
    char *args[12];
    int k = 0;
    args[k++] = "nmcli";
    args[k++] = "--wait";
    args[k++] = "20";
    args[k++] = "device";
    args[k++] = "wifi";
    args[k++] = "connect";
    args[k++] = (char *)ssid;
    if (pass && *pass) {
        args[k++] = "password";
        args[k++] = (char *)pass;
    }
    args[k++] = "ifname";
    args[k++] = "wlan0";
    args[k] = NULL;
    return cmd_ok_timeout(args, 26000);
}

int sys_wifi_saved(WifiSaved *out, int max)
{
    if (!out || max <= 0) return 0;
    if (g_sim) {
        int n = 0;
        if (!(sim_wifi_removed & 1) && n < max) {
            snprintf(out[n].uuid, sizeof(out[n].uuid), "sim-wifi-1");
            snprintf(out[n].name, sizeof(out[n].name), "BM_WIFI_2.4G");
            out[n].active = sim_wifi_on && sim_wifi_connected; n++;
        }
        if (!(sim_wifi_removed & 2) && n < max) {
            snprintf(out[n].uuid, sizeof(out[n].uuid), "sim-wifi-2");
            snprintf(out[n].name, sizeof(out[n].name), "BM_WIFI_5G");
            out[n].active = 0; n++;
        }
        if (!(sim_wifi_removed & 4) && n < max) {
            snprintf(out[n].uuid, sizeof(out[n].uuid), "sim-wifi-3");
            snprintf(out[n].name, sizeof(out[n].name), "ZeroLab-Guest");
            out[n].active = 0; n++;
        }
        return n;
    }
    char outbuf[8192];
    char *args[] = { "nmcli", "-t", "-f", "UUID,NAME,TYPE", "connection", "show", NULL };
    int ec = -1;
    if (run_cmd(args, outbuf, sizeof(outbuf), &ec) < 0 || ec != 0) return 0;
    int n = 0;
    char *save = NULL;
    for (char *line = strtok_r(outbuf, "\n", &save); line; line = strtok_r(NULL, "\n", &save)) {
        /* Fields are colon separated; nmcli escapes ':' inside values as '\:'. */
        char *f[3] = { NULL, NULL, NULL };
        char *p = line;
        for (int i = 0; i < 3; i++) {
            f[i] = p;
            char *next = NULL;
            for (char *q = p; *q; q++) {
                if (*q == '\\' && q[1]) { q++; continue; }
                if (*q == ':') { *q = 0; next = q + 1; break; }
            }
            if (!next) { p = p + strlen(p); break; }
            p = next;
        }
        if (!f[0] || !f[1] || !f[2]) continue;
        if (strcmp(f[2], "802-11-wireless") != 0) continue;
        if (n >= max) break;
        memset(&out[n], 0, sizeof(out[n]));
        snprintf(out[n].uuid, sizeof(out[n].uuid), "%s", f[0]);
        snprintf(out[n].name, sizeof(out[n].name), "%s", f[1]);
        for (int i = 0; i < n; i++) {
            if (strcmp(out[i].uuid, out[n].uuid) == 0) { n--; break; }
        }
        n++;
    }
    return n;
}

int sys_wifi_activate(const char *uuid, const char *name)
{
    if (g_sim) {
        if (name && *name) {
            snprintf(sim_wifi_ssid, sizeof(sim_wifi_ssid), "%s", name);
            sim_wifi_connected = sim_wifi_on ? 1 : 0;
            return 0;
        }
        return -1;
    }
    if (uuid && *uuid) {
        char *args[] = { "nmcli", "--wait", "20", "connection", "up", "uuid", (char *)uuid, NULL };
        return cmd_ok_timeout(args, 24000);
    }
    if (name && *name) {
        char *args[] = { "nmcli", "--wait", "20", "connection", "up", (char *)name, NULL };
        return cmd_ok_timeout(args, 24000);
    }
    return -1;
}

int sys_wifi_forget(const char *uuid, const char *name)
{
    if (g_sim) {
        if (uuid && strcmp(uuid, "sim-wifi-1") == 0) {
            sim_wifi_removed |= 1;
            sim_wifi_connected = 0;
        } else if (uuid && strcmp(uuid, "sim-wifi-2") == 0) {
            sim_wifi_removed |= 2;
        } else if (uuid && strcmp(uuid, "sim-wifi-3") == 0) {
            sim_wifi_removed |= 4;
        } else if (name && strcmp(name, sim_wifi_ssid) == 0) {
            sim_wifi_removed |= 1;
            sim_wifi_connected = 0;
        }
        return 0;
    }
    if (uuid && *uuid) {
        char *args[] = { "nmcli", "--wait", "8", "connection", "delete", "uuid", (char *)uuid, NULL };
        if (cmd_ok(args) == 0) return 0;
    }
    if (name && *name) {
        char *args[] = { "nmcli", "--wait", "8", "connection", "delete", (char *)name, NULL };
        return cmd_ok(args);
    }
    return -1;
}

/* ---------------- ethernet ---------------- */
int sys_eth_info(char lines[][96], int max)
{
    int n = 0;
    if (max <= 0) return 0;
    if (g_sim) {
        snprintf(lines[n++], 96, "MAC: 02:00:00:00:00:01");
        if (n < max) snprintf(lines[n++], 96, "Link: no cable");
        if (n < max) snprintf(lines[n++], 96, "State: unavailable");
        return n;
    }
    char b[64];
    if (sys_read_file("/sys/class/net/eth0/address", b, sizeof(b)) < 0) {
        snprintf(lines[n++], 96, "No eth0 device");
        return n;
    }
    char *nl = strchr(b, '\n'); if (nl) *nl = 0;
    snprintf(lines[n++], 96, "MAC: %s", b);
    if (n < max) {
        b[0] = 0;
        sys_read_file("/sys/class/net/eth0/operstate", b, sizeof(b));
        nl = strchr(b, '\n'); if (nl) *nl = 0;
        snprintf(lines[n++], 96, "State: %s", b);
    }
    if (n < max) {
        int speed = sys_read_int_file("/sys/class/net/eth0/speed", -1);
        if (speed >= 0) snprintf(lines[n++], 96, "Speed: %d Mb/s", speed);
    }
    return n;
}

int sys_eth_set_enabled(int on)
{
    cfg_eth_on = on ? 1 : 0;
    cfg_save();
    if (g_sim) return 0;
    char *args[] = { "nmcli", "device", "set", "eth0", "managed", on ? "yes" : "no", NULL };
    cmd_ok(args);
    return 0;
}

/* ---------------- bluetooth ---------------- */
static void trim(char *s)
{
    char *p = s;
    while (*p && isspace((unsigned char)*p)) p++;
    if (p != s) memmove(s, p, strlen(p) + 1);
    size_t l = strlen(s);
    while (l > 0 && isspace((unsigned char)s[l - 1])) s[--l] = 0;
}

int sys_bt_info(BtInfo *out)
{
    memset(out, 0, sizeof(*out));
    if (g_sim) {
        out->present = 1;
        out->powered = sim_bt_powered;
        out->discoverable = sim_bt_disc;
        snprintf(out->alias, sizeof(out->alias), "%s", sim_bt_alias);
        snprintf(out->mac, sizeof(out->mac), "F0:40:AF:90:59:0D");
        return 0;
    }
    char outbuf[2048];
    char *args[] = { "bluetoothctl", "show", NULL };
    int ec = -1;
    if (run_cmd(args, outbuf, sizeof(outbuf), &ec) < 0 || ec != 0) return -1;
    char *save = NULL;
    for (char *line = strtok_r(outbuf, "\n", &save); line; line = strtok_r(NULL, "\n", &save)) {
        trim(line);
        if (strncmp(line, "Controller ", 11) == 0) {
            out->present = 1;
            sscanf(line + 11, "%19[^ ]", out->mac);
        } else if (strncmp(line, "Powered:", 8) == 0) {
            out->powered = strstr(line + 8, "yes") != NULL;
        } else if (strncmp(line, "Discoverable:", 13) == 0) {
            out->discoverable = strstr(line + 13, "yes") != NULL;
        } else if (strncmp(line, "Alias:", 6) == 0) {
            snprintf(out->alias, sizeof(out->alias), "%s", line + 6);
            trim(out->alias);
        }
    }
    return 0;
}

void sys_bt_quick(int *present, int *powered)
{
    int pr = 0, pw = 0;
    if (g_sim) {
        pr = 1;
        pw = sim_bt_powered;
    } else {
        pr = access("/sys/class/bluetooth/hci0", F_OK) == 0;
        if (pr) {
            int st = sys_read_int_file("/sys/class/bluetooth/hci0/rfkill0/state", 0);
            int soft = sys_read_int_file("/sys/class/bluetooth/hci0/rfkill0/soft", 0);
            pw = (st > 0 && soft == 0);
        }
    }
    if (present) *present = pr;
    if (powered) *powered = pw;
}

int sys_bt_set_powered(int on)
{
    if (g_sim) { sim_bt_powered = on ? 1 : 0; return 0; }
    /* rfkill type: 1=wlan 2=bluetooth; unblock to allow power on */
    rfkill_write_all(2, on ? 0 : 1);
    if (!on) {
        char *args[] = { "bluetoothctl", "power", "off", NULL };
        if (cmd_ok(args) == 0) return 0;
    }
    for (int i = 0; i < 12; i++) {
        char *args[] = { "bluetoothctl", "power", "on", NULL };
        if (cmd_ok(args) == 0) return 0;
        usleep(250 * 1000);
    }
    char *pargs[] = { "bluetooth", "on", NULL };
    return priv_ok(pargs);
}

int sys_bt_set_alias(const char *alias)
{
    if (!alias) return -1;
    if (g_sim) { snprintf(sim_bt_alias, sizeof(sim_bt_alias), "%s", alias); return 0; }
    char *args[] = { "bluetoothctl", "system-alias", (char *)alias, NULL };
    return cmd_ok(args);
}

int sys_bt_set_discoverable(int on)
{
    if (g_sim) { sim_bt_disc = on ? 1 : 0; return 0; }
    char *args[] = { "bluetoothctl", "discoverable", on ? "on" : "off", NULL };
    return cmd_ok(args);
}

static void add_bt_dev(BtDev *devs, int *n, int max, const char *mac, const char *name, int paired)
{
    for (int i = 0; i < *n; i++) {
        if (strcasecmp(devs[i].mac, mac) == 0) {
            if (name && *name && (!devs[i].name[0] || strcmp(devs[i].name, mac) == 0))
                snprintf(devs[i].name, sizeof(devs[i].name), "%s", name);
            if (paired) devs[i].paired = 1;
            return;
        }
    }
    if (*n >= max) return;
    BtDev *d = &devs[*n];
    memset(d, 0, sizeof(*d));
    snprintf(d->mac, sizeof(d->mac), "%s", mac);
    snprintf(d->name, sizeof(d->name), "%s", (name && *name) ? name : mac);
    d->paired = paired;
    (*n)++;
}

static void parse_bt_lines(char *out, BtDev *devs, int *n, int max, int paired)
{
    char *save = NULL;
    for (char *line = strtok_r(out, "\n", &save); line; line = strtok_r(NULL, "\n", &save)) {
        /* strip ANSI escapes */
        char clean[256];
        size_t cl = 0;
        for (char *p = line; *p && cl + 1 < sizeof(clean); p++) {
            if (*p == '\x1b') {
                if (p[1] == '[') { p += 2; while (*p && !((*p >= '@' && *p <= '~'))) p++; }
                continue;
            }
            clean[cl++] = *p;
        }
        clean[cl] = 0;
        char *p = strstr(clean, "Device ");
        if (!p) continue;
        p += 7;
        char mac[20] = { 0 };
        int i = 0;
        while (*p && *p != ' ' && i < 19) mac[i++] = *p++;
        mac[i] = 0;
        if (strlen(mac) != 17) continue;
        while (*p == ' ') p++;
        if (strncmp(p, "RSSI:", 5) == 0 || strncmp(p, "TxPower:", 8) == 0 ||
            strncmp(p, "ManufacturerData", 16) == 0 || strncmp(p, "RSSI", 4) == 0)
            continue;
        add_bt_dev(devs, n, max, mac, p, paired);
    }
}

int sys_bt_scan(BtDev *devs, int max, int paired_only)
{
    if (!devs || max <= 0) return 0;
    int n = 0;
    if (g_sim) {
        if (!(sim_bt_removed & 1)) add_bt_dev(devs, &n, max, "AA:BB:CC:11:22:33", "M5Stack Keyboard", 1);
        if (!(sim_bt_removed & 2)) add_bt_dev(devs, &n, max, "11:22:33:44:55:66", "Pixel Buds Pro", 1);
        if (!(sim_bt_removed & 4)) add_bt_dev(devs, &n, max, "66:55:44:33:22:11", "Xbox Controller", 1);
        if (!paired_only) {
            add_bt_dev(devs, &n, max, "DE:AD:BE:EF:00:01", "BLE-HID-Device", 0);
            add_bt_dev(devs, &n, max, "F0:1A:2B:3C:4D:5E", "Cardputer-Adv", 0);
        }
        return n;
    }
    char out[8192];
    if (paired_only) {
        char *args[] = { "bluetoothctl", "devices", "Paired", NULL };
        int ec = -1;
        if (run_cmd(args, out, sizeof(out), &ec) == 0 && ec == 0)
            parse_bt_lines(out, devs, &n, max, 1);
        return n;
    }
    /* mark paired devices first */
    char paired_out[4096];
    int ec = -1;
    {
        char *args[] = { "bluetoothctl", "devices", "Paired", NULL };
        if (run_cmd(args, paired_out, sizeof(paired_out), &ec) == 0 && ec == 0)
            parse_bt_lines(paired_out, devs, &n, max, 1);
    }
    {
        char *args[] = { "bluetoothctl", "--timeout", "6", "scan", "on", NULL };
        if (run_cmd_timeout(args, out, sizeof(out), &ec, 9000) == 0 && ec == 0)
            parse_bt_lines(out, devs, &n, max, 0);
    }
    return n;
}

int sys_bt_connect(const char *mac)
{
    if (!mac) return -1;
    if (g_sim) return 0;
    char *args[] = { "bluetoothctl", "connect", (char *)mac, NULL };
    return cmd_ok(args);
}

int sys_bt_disconnect(const char *mac)
{
    if (!mac) return -1;
    if (g_sim) return 0;
    char *args[] = { "bluetoothctl", "disconnect", (char *)mac, NULL };
    return cmd_ok(args);
}

int sys_bt_remove(const char *mac)
{
    if (!mac) return -1;
    if (g_sim) {
        if (!strcasecmp(mac, "AA:BB:CC:11:22:33")) sim_bt_removed |= 1;
        else if (!strcasecmp(mac, "11:22:33:44:55:66")) sim_bt_removed |= 2;
        else if (!strcasecmp(mac, "66:55:44:33:22:11")) sim_bt_removed |= 4;
        return 0;
    }
    char *args[] = { "bluetoothctl", "remove", (char *)mac, NULL };
    return cmd_ok(args);
}

/* ---------------- gpio leds ---------------- */
int sys_led_get(const char *name)
{
    int *simv = NULL;
    if (strcmp(name, "ext_5v_out") == 0) simv = &sim_ext5v;
    else if (strcmp(name, "grove_5v_out") == 0) simv = &sim_grove5v;
    if (g_sim) return simv ? *simv : 0;
    char path[128];
    snprintf(path, sizeof(path), "/sys/class/leds/%s/brightness", name);
    return sys_read_int_file(path, 0) > 0 ? 1 : 0;
}

void sys_led_set(const char *name, int on)
{
    if (strcmp(name, "ext_5v_out") == 0) sim_ext5v = on ? 1 : 0;
    else if (strcmp(name, "grove_5v_out") == 0) sim_grove5v = on ? 1 : 0;
    if (g_sim) return;
    char path[128];
    snprintf(path, sizeof(path), "/sys/class/leds/%s/brightness", name);
    sys_write_int_file(path, on ? 1 : 0);
}

/* ---------------- battery ---------------- */
BatteryInfo sys_battery(void)
{
    BatteryInfo b;
    memset(&b, 0, sizeof(b));
    if (g_sim) {
        b.present = 1; b.pct = 8; b.charging = 1; b.voltage_mv = 3669; b.current_ma = 607; b.temp_c10 = 320;
        b.remain_mah = 140; b.full_mah = 1685; b.design_mah = 2000; b.health_pct = 84; b.power_mw = (b.voltage_mv * b.current_ma) / 1000;
        return b;
    }
    char dir[256] = "/sys/class/power_supply/bq27220-0";
    /* fallback: scan power_supply for type Battery */
    char path[320];
    snprintf(path, sizeof(path), "%s/capacity", dir);
    if (sys_read_file(path, (char[8]){0}, 1) < 0) {
        for (int i = 0; i < 16; i++) {
            char type[32];
            snprintf(path, sizeof(path), "/sys/class/power_supply/bq27220-%d/type", i);
            if (sys_read_file(path, type, sizeof(type)) < 0) continue;
            if (strncmp(type, "Battery", 7) == 0) { snprintf(dir, sizeof(dir), "/sys/class/power_supply/bq27220-%d", i); break; }
        }
    }
    snprintf(path, sizeof(path), "%s/capacity", dir);
    int cap = sys_read_int_file(path, -1);
    if (cap < 0) return b;
    b.present = 1;
    b.pct = cap;
    snprintf(path, sizeof(path), "%s/voltage_now", dir);
    int v = sys_read_int_file(path, 0);
    b.voltage_mv = (v > 100000 ? v / 1000 : v);
    snprintf(path, sizeof(path), "%s/current_now", dir);
    int c = sys_read_int_file(path, 0);
    b.current_ma = (c > 10000 ? c / 1000 : c);
    snprintf(path, sizeof(path), "%s/temp", dir);
    b.temp_c10 = sys_read_int_file(path, 0);
    snprintf(path, sizeof(path), "%s/charge_now", dir);
    int cn = sys_read_int_file(path, 0);
    b.remain_mah = cn > 100000 ? cn / 1000 : (cn > 0 ? cn : 0);
    snprintf(path, sizeof(path), "%s/charge_full", dir);
    int cf = sys_read_int_file(path, 0);
    b.full_mah = cf > 100000 ? cf / 1000 : (cf > 0 ? cf : 0);
    snprintf(path, sizeof(path), "%s/charge_full_design", dir);
    int df = sys_read_int_file(path, 0);
    b.design_mah = df > 100000 ? df / 1000 : (df > 0 ? df : 0);
    if (b.full_mah > 0 && b.design_mah > 0) {
        b.health_pct = (b.full_mah * 100 + b.design_mah / 2) / b.design_mah;
        if (b.health_pct > 150) b.health_pct = 150;
    }
    b.power_mw = (b.voltage_mv * b.current_ma) / 1000;
    char st[32] = "";
    snprintf(path, sizeof(path), "%s/status", dir);
    sys_read_file(path, st, sizeof(st));
    if (strncmp(st, "Charging", 8) == 0) b.charging = 1;
    else if (strncmp(st, "Full", 4) == 0) b.full = 1;
    return b;
}

/* ---------------- time ---------------- */
void sys_localtime(struct tm *tm)
{
    time_t t = time(NULL) + (g_sim ? sim_time_off : 0);
    localtime_r(&t, tm);
}

int sys_ntp_get(void)
{
    if (g_sim) return sim_ntp;
    char out[64];
    char *args[] = { "timedatectl", "show", "-p", "NTP", "--value", NULL };
    int ec = -1;
    if (run_cmd(args, out, sizeof(out), &ec) < 0 || ec != 0) return 0;
    return strstr(out, "yes") != NULL;
}

int sys_ntp_set(int on)
{
    if (g_sim) { sim_ntp = on ? 1 : 0; return 0; }
    char *args[] = { "timedatectl", "set-ntp", on ? "true" : "false", NULL };
    if (cmd_ok(args) == 0) return 0;
    char *pargs[] = { "ntp", on ? "on" : "off", NULL };
    return priv_ok(pargs);
}

int sys_set_time(int year, int mon, int day, int hour, int min)
{
    if (g_sim) {
        struct tm tm;
        memset(&tm, 0, sizeof(tm));
        tm.tm_year = year - 1900; tm.tm_mon = mon - 1; tm.tm_mday = day;
        tm.tm_hour = hour; tm.tm_min = min; tm.tm_sec = 0; tm.tm_isdst = -1;
        time_t target = mktime(&tm);
        sim_time_off = (long)(target - time(NULL));
        return 0;
    }
    char val[64];
    snprintf(val, sizeof(val), "%04d-%02d-%02d %02d:%02d:00", year, mon, day, hour, min);
    char *args[] = { "timedatectl", "set-time", val, NULL };
    if (cmd_ok(args) == 0) return 0;
    char *pargs[] = { "settime", val, NULL };
    return priv_ok(pargs);
}

int sys_timezone(char *out, size_t n)
{
    if (n) out[0] = 0;
    if (g_sim) { if (n) snprintf(out, n, "%s", sim_tz); return 0; }
    char *args[] = { "timedatectl", "show", "-p", "Timezone", "--value", NULL };
    int ec = -1;
    if (run_cmd(args, out, n, &ec) == 0 && ec == 0 && n) {
        char *nl = strchr(out, '\n');
        if (nl) *nl = 0;
        if (out[0]) return 0;
    }
    if (sys_read_file("/etc/timezone", out, n) >= 0) {
        char *nl = strchr(out, '\n');
        if (nl) *nl = 0;
    }
    return 0;
}

void sys_time_status(int *ntp, int *synced, char *tz, size_t tzn)
{
    if (ntp) *ntp = 0;
    if (synced) *synced = 0;
    if (tz && tzn) tz[0] = 0;
    if (g_sim) {
        if (ntp) *ntp = sim_ntp;
        if (synced) *synced = 1;
        if (tz && tzn) snprintf(tz, tzn, "%s", sim_tz);
        return;
    }
    char out[512];
    char *args[] = { "timedatectl", "show", "-p", "NTP", "-p", "NTPSynchronized", "-p", "Timezone", NULL };
    int ec = -1;
    if (run_cmd(args, out, sizeof(out), &ec) == 0 && ec == 0) {
        char *save = NULL;
        for (char *line = strtok_r(out, "\n", &save); line; line = strtok_r(NULL, "\n", &save)) {
            if (strncmp(line, "NTP=", 4) == 0) {
                if (ntp) *ntp = strstr(line + 4, "yes") != NULL;
            } else if (strncmp(line, "NTPSynchronized=", 16) == 0) {
                if (synced) *synced = strstr(line + 16, "yes") != NULL;
            } else if (strncmp(line, "Timezone=", 9) == 0) {
                if (tz && tzn) {
                    snprintf(tz, tzn, "%s", line + 9);
                    char *nl = strchr(tz, '\n');
                    if (nl) *nl = 0;
                }
            }
        }
    }
    if (tz && tzn && !tz[0] && sys_read_file("/etc/timezone", tz, tzn) >= 0) {
        char *nl = strchr(tz, '\n');
        if (nl) *nl = 0;
    }
}

int sys_clock_synced(void)
{
    if (g_sim) return 1;
    char out[32];
    char *args[] = { "timedatectl", "show", "-p", "NTPSynchronized", "--value", NULL };
    int ec = -1;
    if (run_cmd(args, out, sizeof(out), &ec) < 0 || ec != 0) return 0;
    return strstr(out, "yes") != NULL;
}

int sys_rtc_present(void)
{
    if (g_sim) return 1;
    return access("/dev/rtc0", F_OK) == 0;
}

/* ---------------- info / power / launch ---------------- */
static void human_gb(unsigned long long bytes, char *out, size_t n)
{
    double g = bytes / (1024.0 * 1024.0 * 1024.0);
    if (g >= 1.0) snprintf(out, n, "%.1f GB", g);
    else snprintf(out, n, "%.0f MB", bytes / (1024.0 * 1024.0));
}

void sys_storage_info(char *used, size_t un, char *total, size_t tn, char *avail, size_t an, char *fs, size_t fn)
{
    if (g_sim) {
        snprintf(used, un, "2.1 GB");
        snprintf(total, tn, "5.8 GB");
        snprintf(avail, an, "3.5 GB");
        snprintf(fs, fn, "ext4");
        return;
    }
    struct statvfs vfs;
    if (statvfs("/", &vfs) != 0) {
        snprintf(used, un, "?"); snprintf(total, tn, "?"); snprintf(avail, an, "?"); snprintf(fs, fn, "?");
        return;
    }
    unsigned long long total_b = (unsigned long long)vfs.f_blocks * vfs.f_frsize;
    unsigned long long avail_b = (unsigned long long)vfs.f_bavail * vfs.f_frsize;
    unsigned long long used_b = total_b > avail_b ? total_b - avail_b : 0;
    human_gb(used_b, used, un);
    human_gb(total_b, total, tn);
    human_gb(avail_b, avail, an);
    snprintf(fs, fn, "ext4");
}

const char *sys_ip_address(void)
{
    if (g_sim) return "192.168.88.180";
    struct ifaddrs *ifa = NULL;
    if (getifaddrs(&ifa) == 0) {
        char fallback[40] = "";
        for (struct ifaddrs *i = ifa; i; i = i->ifa_next) {
            if (!i->ifa_addr || i->ifa_addr->sa_family != AF_INET) continue;
            if (strcmp(i->ifa_name, "lo") == 0) continue;
            char buf[INET_ADDRSTRLEN] = "";
            struct sockaddr_in *sin = (struct sockaddr_in *)i->ifa_addr;
            if (!inet_ntop(AF_INET, &sin->sin_addr, buf, sizeof(buf))) continue;
            if (strcmp(i->ifa_name, "wlan0") == 0) { snprintf(g_ip, sizeof(g_ip), "%s", buf); break; }
            if (!fallback[0] && strncmp(i->ifa_name, "usb", 3) != 0) snprintf(fallback, sizeof(fallback), "%s", buf);
        }
        if (strcmp(g_ip, "0.0.0.0") == 0 && fallback[0]) snprintf(g_ip, sizeof(g_ip), "%s", fallback);
        freeifaddrs(ifa);
    }
    return g_ip;
}

static int netiface_cmp(const void *pa, const void *pb)
{
    const NetIface *a = (const NetIface *)pa, *b = (const NetIface *)pb;
    return strcmp(a->name, b->name);
}

int sys_net_ifaces(NetIface *out, int max)
{
    if (!out || max <= 0) return 0;
    if (g_sim) {
        static const NetIface sim[] = {
            { "wlan0", "192.168.88.180", "255.255.255.0", 1 },
            { "eth0",  "-",              "-",             0 },
            { "usb0",  "10.15.19.82",     "255.255.255.0", 1 },
            { "lo",    "127.0.0.1",       "255.0.0.0",     1 },
        };
        int n = (int)(sizeof(sim) / sizeof(sim[0]));
        if (n > max) n = max;
        for (int i = 0; i < n; i++) out[i] = sim[i];
        return n;
    }
    int n = 0;
    struct ifaddrs *ifa = NULL;
    if (getifaddrs(&ifa) != 0) return 0;
    for (struct ifaddrs *i = ifa; i; i = i->ifa_next) {
        if (!i->ifa_addr || i->ifa_addr->sa_family != AF_INET) continue;
        int exists = 0;
        for (int j = 0; j < n; j++) if (strcmp(out[j].name, i->ifa_name) == 0) { exists = 1; break; }
        if (exists || n >= max) continue;
        NetIface *e = &out[n];
        memset(e, 0, sizeof(*e));
        snprintf(e->name, sizeof(e->name), "%s", i->ifa_name);
        struct sockaddr_in *sin = (struct sockaddr_in *)i->ifa_addr;
        if (!inet_ntop(AF_INET, &sin->sin_addr, e->addr, sizeof(e->addr)))
            snprintf(e->addr, sizeof(e->addr), "-");
        if (i->ifa_netmask) {
            struct sockaddr_in *nm = (struct sockaddr_in *)i->ifa_netmask;
            if (!inet_ntop(AF_INET, &nm->sin_addr, e->netmask, sizeof(e->netmask)))
                snprintf(e->netmask, sizeof(e->netmask), "-");
        } else snprintf(e->netmask, sizeof(e->netmask), "-");
        e->up = (i->ifa_flags & IFF_UP) ? 1 : 0;
        n++;
    }
    freeifaddrs(ifa);
    if (n > 1) qsort(out, (size_t)n, sizeof(out[0]), netiface_cmp);
    return n;
}

void sys_about_info(AboutInfo *out)
{
    memset(out, 0, sizeof(*out));
    if (g_sim) {
        snprintf(out->sysname, sizeof(out->sysname), "Linux");
        snprintf(out->release, sizeof(out->release), "6.1.0-zero-sim");
        snprintf(out->hostname, sizeof(out->hostname), "M5StackZero");
        snprintf(out->ip, sizeof(out->ip), "192.168.88.180");
        out->uptime_s = 1234;
        return;
    }
    struct utsname u;
    if (uname(&u) == 0) {
        snprintf(out->sysname, sizeof(out->sysname), "%s", u.sysname);
        snprintf(out->release, sizeof(out->release), "%s", u.release);
        snprintf(out->hostname, sizeof(out->hostname), "%s", u.nodename);
    }
    snprintf(out->ip, sizeof(out->ip), "%s", sys_ip_address());
    char b[64];
    if (sys_read_file("/proc/uptime", b, sizeof(b)) >= 0) out->uptime_s = (int)strtod(b, NULL);
}

void sys_account_info(char *user, size_t un, char *host, size_t hn)
{
    if (user && un) user[0] = 0;
    if (host && hn) host[0] = 0;
    if (g_sim) {
        if (user && un) snprintf(user, un, "%s", sim_user);
        if (host && hn) snprintf(host, hn, "M5StackZero");
        return;
    }
    if (user && un) {
        const char *name = getenv("USER");
        if (!name || !*name) name = "hzy";
        long uid = (long)getuid();
        FILE *f = fopen("/etc/passwd", "r");
        if (f) {
            char line[512];
            while (fgets(line, sizeof(line), f)) {
                char *c1 = strchr(line, ':');
                char *c2 = c1 ? strchr(c1 + 1, ':') : NULL;
                if (!c2) continue;
                *c1 = 0;
                char *end = NULL;
                long id = strtol(c1 + 1, &end, 10);
                if (end != c1 + 1 && id == uid) { name = line; break; }
            }
            /* name may point into buffer; copy before closing is fine */
            char tmp[64];
            snprintf(tmp, sizeof(tmp), "%s", name);
            fclose(f);
            snprintf(user, un, "%s", tmp);
        } else {
            snprintf(user, un, "%s", name);
        }
    }
    if (host && hn) {
        if (gethostname(host, hn) != 0) snprintf(host, hn, "M5StackZero");
        host[hn - 1] = 0;
    }
}

int sys_adb_status(AdbInfo *out)
{
    memset(out, 0, sizeof(*out));
    if (g_sim) {
        out->valid = 1;
        out->enabled = sim_adb_enabled;
        out->active = sim_adb_enabled;
        out->peripheral = !sim_adb_enabled;
        out->auths = 0;
        return 0;
    }
    char buf[2048];
    char *args[] = { "adb-status", NULL };
    char *full[16];
    int k = 0;
    full[k++] = "sudo"; full[k++] = "-n"; full[k++] = "/usr/local/bin/zero-priv";
    for (int i = 0; args[i] && k < 15; i++) full[k++] = args[i];
    full[k] = NULL;
    int ec = -1;
    if (run_cmd(full, buf, sizeof(buf), &ec) < 0 || ec != 0) return -1;
    out->valid = 1;
    char *save = NULL;
    for (char *line = strtok_r(buf, "\n", &save); line; line = strtok_r(NULL, "\n", &save)) {
        trim(line);
        if (strncmp(line, "peripheral=", 11) == 0) out->peripheral = strncmp(line + 11, "yes", 3) == 0;
        else if (strncmp(line, "adbd=", 5) == 0) out->active = strcmp(line + 5, "active") == 0;
        else if (strncmp(line, "enabled=", 8) == 0) out->enabled = strcmp(line + 8, "enabled") == 0;
        else if (strncmp(line, "authorizations=", 15) == 0) out->auths = atoi(line + 15);
    }
    return 0;
}

int sys_adb_set(int on)
{
    if (g_sim) { sim_adb_enabled = on ? 1 : 0; return 0; }
    char *args[] = { "adb-set", on ? "1" : "0", NULL };
    /* cardputer-adb may run apt-get and restart adbd/hotplug units; this can
     * take 20+ seconds, so the default 4s command timeout killed it midway
     * and made the Settings toggle look unresponsive. */
    return priv_ok_timeout(args, 180000);
}

int sys_reboot(void)
{
    if (g_sim) return 0;
    char *args[] = { "systemctl", "reboot", NULL };
    if (cmd_ok(args) == 0) return 0;
    char *pargs[] = { "reboot", NULL };
    return priv_ok(pargs);
}

int sys_poweroff(void)
{
    if (g_sim) return 0;
    char *args[] = { "systemctl", "poweroff", NULL };
    if (cmd_ok(args) == 0) return 0;
    char *pargs[] = { "poweroff", NULL };
    return priv_ok(pargs);
}

int sys_launch(const char *cmd)
{
    if (!cmd || !*cmd) return -1;
    if (g_sim) return 0;
    fflush(NULL);
    pid_t pid = fork();
    if (pid < 0) return -1;
    if (pid == 0) {
        setenv("LC_ALL", "C.UTF-8", 1);
        execl("/bin/sh", "sh", "-c", cmd, (char *)NULL);
        _exit(127);
    }
    int st = 0;
    while (waitpid(pid, &st, 0) < 0) {
        if (errno != EINTR) return -1;
    }
    if (WIFEXITED(st)) return WEXITSTATUS(st);
    if (WIFSIGNALED(st)) return 128 + WTERMSIG(st);
    return -1;
}

/* ---------------- battery details / timezone ---------------- */
int sys_timezone_set(const char *tz)
{
    if (!tz || !*tz) return -1;
    if (g_sim) { snprintf(sim_tz, sizeof(sim_tz), "%.47s", tz); return 0; }
    char *args[] = { "timedatectl", "set-timezone", (char *)tz, NULL };
    if (cmd_ok(args) == 0) return 0;
    char *pargs[] = { "timezone", (char *)tz, NULL };
    return priv_ok(pargs);
}

/* ---------------- storage / USB ---------------- */
int sys_storage_list(char lines[][96], int max)
{
    if (!lines || max <= 0) return 0;
    int n = 0;
    if (g_sim) {
        snprintf(lines[n++], 96, "root  ext4  1.1/5.8 GB  可用 4.7 GB  挂载 /");
        snprintf(lines[n++], 96, "p6    ext4  0.04/0.06 GB  挂载 /var");
        snprintf(lines[n++], 96, "USB   exFAT 2.3/29.7 GB  挂载 /media/usb0");
        return n;
    }
    char out[2048];
    int ec = -1;
    char *args[] = { "df", "-hT", NULL };
    if (run_cmd_timeout(args, out, sizeof(out), &ec, 2000) == 0 && ec == 0) {
        char *save = NULL;
        int first = 1;
        for (char *l = strtok_r(out, "\n", &save); l && n < max; l = strtok_r(NULL, "\n", &save)) {
            if (first) { first = 0; continue; }
            if (strstr(l, "tmpfs") || strstr(l, "devtmpfs") || strstr(l, "squashfs")) continue;
            char fs[32], type[24], size[24], used[24], avail[24], mnt[96];
            if (sscanf(l, "%31s %23s %23s %23s %23s %95s", fs, type, size, used, avail, mnt) == 6)
                snprintf(lines[n++], 96, "%.10s [%s] %s/%s 余%s %s", strrchr(fs, '/') ? strrchr(fs, '/') + 1 : fs,
                         type, used, size, avail, mnt);
        }
    }
    if (n == 0) snprintf(lines[n++], 96, "root  storage info unavailable");
    return n;
}

int sys_usb_list(char lines[][96], int max)
{
    if (!lines || max <= 0) return 0;
    int n = 0;
    if (g_sim) {
        snprintf(lines[n++], 96, "sda1  exFAT  29.7 GB  USB  U盘");
        return n;
    }
    DIR *d = opendir("/sys/block");
    if (!d) return 0;
    struct dirent *de;
    while ((de = readdir(d)) && n < max) {
        if (strncmp(de->d_name, "sd", 2) != 0) continue;
        char path[256], buf[64] = "";
        snprintf(path, sizeof(path), "/sys/block/%s/size", de->d_name);
        int sectors = sys_read_int_file(path, 0);
        double gb = (double)sectors * 512.0 / (1024.0 * 1024.0 * 1024.0);
        snprintf(path, sizeof(path), "/sys/block/%s/vendor", de->d_name);
        sys_read_file(path, buf, sizeof(buf));
        for (char *p = buf; *p; p++) if (*p == '\n' || *p == '\r') *p = 0;
        snprintf(lines[n++], 96, "%s %.1f GB %s", de->d_name, gb, buf);
    }
    closedir(d);
    /* add mounted partitions from /proc/mounts */
    char mb[4096];
    if (sys_read_file("/proc/mounts", mb, sizeof(mb)) > 0) {
        char *save = NULL;
        for (char *l = strtok_r(mb, "\n", &save); l && n < max; l = strtok_r(NULL, "\n", &save)) {
            if (strncmp(l, "/dev/sd", 7) != 0) continue;
            char dev[64], mnt[128];
            if (sscanf(l, "%63s %127s", dev, mnt) == 2)
                snprintf(lines[n++], 96, "%s -> %s", dev, mnt);
        }
    }
    return n;
}

int sys_storage_cleanup(int mode)
{
    if (g_sim) return 0;
    if (mode == 0 || mode == 2) {
        char *args[] = { "clean-logs", NULL };
        if (priv_ok(args) != 0) {
            char *jargs[] = { "journalctl", "--vacuum-size=2M", NULL };
            run_cmd_timeout(jargs, NULL, 0, NULL, 3000);
        }
    }
    if (mode == 1 || mode == 2) {
        char *args[] = { "sh", "-c", "rm -rf \"$HOME/.cache/zero-launcher\" \"$HOME/.cache/thumbnails\" /tmp/zero-launcher.log.1", NULL };
        run_cmd_timeout(args, NULL, 0, NULL, 3000);
    }
    return 0;
}

int sys_usb_unmount_all(void)
{
    if (g_sim) return 0;
    char *args[] = { "umount-usb", NULL };
    if (priv_ok(args) == 0) return 0;
    char mb[4096];
    if (sys_read_file("/proc/mounts", mb, sizeof(mb)) > 0) {
        char *save = NULL;
        for (char *l = strtok_r(mb, "\n", &save); l; l = strtok_r(NULL, "\n", &save)) {
            if (strncmp(l, "/dev/sd", 7) != 0) continue;
            char dev[64], mnt[128];
            if (sscanf(l, "%63s %127s", dev, mnt) == 2) {
                char *uargs[] = { "umount", mnt, NULL };
                cmd_ok_timeout(uargs, 3000);
            }
        }
    }
    return 0;
}

/* ---------------- diagnostics / app management ---------------- */
int sys_boot_time(char *out, size_t n)
{
    if (!out || !n) return -1;
    out[0] = 0;
    if (g_sim) { snprintf(out, n, "kernel 1.20s, userspace 4.50s, total 5.70s"); return 0; }
    char buf[512];
    int ec = -1;
    char *args[] = { "systemd-analyze", NULL };
    if (run_cmd_timeout(args, buf, sizeof(buf), &ec, 1200) == 0 && ec == 0) {
        char *nl = strchr(buf, '\n'); if (nl) *nl = 0;
        snprintf(out, n, "%.*s", (int)n - 1, buf);
        return 0;
    }
    double up = 0;
    if (sys_read_file("/proc/uptime", buf, sizeof(buf)) > 0) up = atof(buf);
    snprintf(out, n, "uptime %.1f s", up);
    return 0;
}

int sys_diag_export(char *path, size_t pn, const char *extra)
{
    char defpath[512];
    if (!path || !pn || !path[0]) {
        snprintf(defpath, sizeof(defpath), "%s/zero-diag-%ld.txt", sys_home(), (long)time(NULL));
        if (path && pn) snprintf(path, pn, "%s", defpath);
    }
    char body[8192];
    int off = 0;
    time_t t = time(NULL);
    struct tm tm;
    localtime_r(&t, &tm);
    off += snprintf(body + off, sizeof(body) - (size_t)off, "Cardputer Zero Launcher diagnostics\n");
    off += snprintf(body + off, sizeof(body) - (size_t)off, "launcher=%s\n", ZERO_VERSION);
    off += snprintf(body + off, sizeof(body) - (size_t)off, "time=%04d-%02d-%02d %02d:%02d:%02d\n",
                    tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec);
    char boot[256];
    sys_boot_time(boot, sizeof(boot));
    off += snprintf(body + off, sizeof(body) - (size_t)off, "boot=%s\n", boot);
    char tz[64] = "";
    sys_timezone(tz, sizeof(tz));
    off += snprintf(body + off, sizeof(body) - (size_t)off, "timezone=%s ntp=%d tz_synced=%d\n", tz, sys_ntp_get(), sys_clock_synced());
    BatteryInfo b = sys_battery();
    off += snprintf(body + off, sizeof(body) - (size_t)off, "battery=%d%% %dmV %dmA %d.%dC health=%d%%\n",
                    b.pct, b.voltage_mv, b.current_ma, b.temp_c10 / 10, abs(b.temp_c10 % 10), b.health_pct);
    AboutInfo ai;
    sys_about_info(&ai);
    off += snprintf(body + off, sizeof(body) - (size_t)off, "host=%s ip=%s kernel=%s\n", ai.hostname, sys_ip_address(), ai.release);
    if (extra && *extra) off += snprintf(body + off, sizeof(body) - (size_t)off, "extra=%s\n", extra);
    off += snprintf(body + off, sizeof(body) - (size_t)off, "config=%s scale=%d font=%d theme=%d\n",
                    g_cfg_path, cfg_scale, cfg_font, cfg_theme);
    off += snprintf(body + off, sizeof(body) - (size_t)off, "-- recent log --\n");
    char logbuf[2048] = "";
    if (!g_sim) sys_read_file("/tmp/zero-launcher.log", logbuf, sizeof(logbuf));
    int ln = (int)strlen(logbuf);
    if (ln > 1200) memmove(logbuf, logbuf + ln - 1200, 1201);
    snprintf(body + off, sizeof(body) - (size_t)off, "%s\n", logbuf);
    return sys_write_file(path, body);
}

int sys_app_uninstall(const char *desktop_file)
{
    if (!desktop_file || !*desktop_file) return -1;
    if (g_sim) return 0;
    /* only allow paths inside standard application directories */
    if (!strstr(desktop_file, "/applications/")) return -1;
    if (unlink(desktop_file) == 0) return 0;
    char *args[] = { "app-remove", (char *)desktop_file, NULL };
    return priv_ok(args);
}

int sys_power_save(int enable)
{
    if (g_sim) return 0;
    char *args[] = { "power-save", enable ? "on" : "off", NULL };
    return priv_ok(args);
}

int sys_ssh_known_hosts_clear(void)
{
    if (g_sim) return 0;
    char p[512];
    snprintf(p, sizeof(p), "%s/.ssh/known_hosts", sys_home());
    unlink(p);
    snprintf(p, sizeof(p), "%s/.ssh/known_hosts.old", sys_home());
    unlink(p);
    return 0;
}

int sys_user_rename(const char *new_name, char *msg, size_t msg_n)
{
    if (msg && msg_n) msg[0] = 0;
    if (!new_name || !*new_name) {
        if (msg && msg_n) snprintf(msg, msg_n, "New username is empty");
        return -1;
    }
    if (g_sim) {
        snprintf(sim_user, sizeof(sim_user), "%s", new_name);
        return 0;
    }
    char out[512] = "";
    int ec = -1;
    char *args[] = { "user-rename", (char *)new_name, NULL };
    if (priv_capture(args, NULL, out, sizeof(out), &ec, 8000) < 0) {
        if (msg && msg_n) snprintf(msg, msg_n, "Cannot start privileged helper");
        return -1;
    }
    if (ec == 0) return 0;
    helper_message(out, msg, msg_n, "Failed to start username change (see journal)");
    return ec > 0 ? ec : -1;
}

int sys_user_set_password(const char *password, char *msg, size_t msg_n)
{
    if (msg && msg_n) msg[0] = 0;
    if (!password || !*password) {
        if (msg && msg_n) snprintf(msg, msg_n, "Password cannot be empty");
        return -1;
    }
    size_t plen = strlen(password);
    if (plen > 127 || strchr(password, ':') || strchr(password, '\n') || strchr(password, '\r')) {
        if (msg && msg_n) snprintf(msg, msg_n, "Invalid password");
        return -1;
    }
    if (g_sim) return 0;
    char input[160];
    snprintf(input, sizeof(input), "%s\n", password);
    char out[512] = "";
    int ec = -1;
    char *args[] = { "user-passwd", NULL };
    int r = priv_capture(args, input, out, sizeof(out), &ec, 15000);
    wipe_secret(input, sizeof(input));
    if (r < 0) {
        if (msg && msg_n) snprintf(msg, msg_n, "Cannot start privileged helper");
        return -1;
    }
    if (ec == 0) return 0;
    helper_message(out, msg, msg_n, "Password change failed");
    return ec > 0 ? ec : -1;
}

int sys_store_action(const char *action, const char *admin_user, const char *password,
                     char *msg, size_t msg_n)
{
    if (msg && msg_n) msg[0] = 0;
    if (!action || (strcmp(action, "deploy") != 0 && strcmp(action, "switch") != 0)) {
        if (msg && msg_n) snprintf(msg, msg_n, "Invalid launcher switcher action");
        return -1;
    }
    if (!admin_user || !*admin_user || strlen(admin_user) > 32) {
        if (msg && msg_n) snprintf(msg, msg_n, "Invalid administrator username");
        return -1;
    }
    if (!password || !*password) {
        if (msg && msg_n) snprintf(msg, msg_n, "Password cannot be empty");
        return -1;
    }
    size_t plen = strlen(password);
    if (plen > 127 || strchr(password, '\n') || strchr(password, '\r')) {
        if (msg && msg_n) snprintf(msg, msg_n, "Invalid password");
        return -1;
    }
    if (g_sim) return 0;
    char input[160];
    snprintf(input, sizeof(input), "%s\n", password);
    char out[1024] = "";
    int ec = -1;
    char *args[] = {
        "/usr/bin/python3",
        "/usr/share/APPLaunch/share/zero-launcher-switcher/zero-deploy.py",
        "--user", (char *)admin_user, "--action", (char *)action, NULL
    };
    int r = run_cmd_input_timeout(args, input, out, sizeof(out), &ec, 60000);
    wipe_secret(input, sizeof(input));
    if (r < 0) {
        if (msg && msg_n) snprintf(msg, msg_n, "Cannot start deployment helper");
        return -1;
    }
    if (ec == 0) return 0;
    if (ec == 124) {
        if (msg && msg_n) snprintf(msg, msg_n, "Operation timed out");
        return 124;
    }
    const char *mark = strstr(out, "ZERO_DEPLOY_ERR:");
    if (mark) {
        mark += strlen("ZERO_DEPLOY_ERR:");
        while (*mark == ' ' || *mark == '\t') mark++;
        size_t n = 0;
        while (mark[n] && mark[n] != '\n' && mark[n] != '\r' && n + 1 < msg_n) n++;
        if (msg && msg_n) { memcpy(msg, mark, n); msg[n] = 0; }
        if (n > 0) return ec > 0 ? ec : -1;
    }
    helper_message(out, msg, msg_n, "Operation failed");
    return ec > 0 ? ec : -1;
}
