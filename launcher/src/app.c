#include "app.h"
#include "gfx.h"
#include "system.h"
#include "lunar.h"
#include "audio.h"
#include "term.h"

#include <ctype.h>
#include <dirent.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#ifndef ZERO_VERSION
#define ZERO_VERSION "dev"
#endif

/* ======================== data ======================== */
#define MAX_APPS 40

typedef struct {
    char name[64];
    char name_zh[64];
    char exec[320];
    char icon_path[512];
    char file[64];
    char path[512];
    int order;
    int is_settings;
    int term_mode; /* 0 external, 1 CLI, 2 Python, 3 SSH, 4 IP Panel, 5 Snake, 6 Tank */
    GfxImage *big;
    GfxImage *small;
} AppEntry;

static AppEntry g_apps[MAX_APPS];
static int g_app_n = 0;
static int g_car_ids[MAX_APPS];
static int g_car_n = 0;
static int g_draw_ids[MAX_APPS];
static int g_draw_n = 0;

typedef struct {
    int icon;
    const char *zh;
    const char *en;
} CatDef;

static const CatDef g_cats[] = {
    { IC_SCREEN,    "屏幕",       "Screen"      },
    { IC_SPEAKER,   "声音",       "Sound"        },
    { IC_WIFI,      "Wi-Fi",      "Wi-Fi"       },
    { IC_ETHERNET,  "以太网",     "Ethernet"    },
    { IC_BLUETOOTH, "蓝牙",       "Bluetooth"   },
    { IC_KEYBOARD,  "键盘",       "Keyboard"    },
    { IC_PLUG,      "扩展接口",   "Ext Port"    },
    { IC_BATTERY,   "电池",       "Battery"     },
    { IC_SHIELD,    "开发者",     "Developer"   },
    { IC_INFO,      "用户",       "User"        },
    { IC_CLOCK,     "日期与时间", "Date/Time" },
    { IC_GEAR,      "系统",       "System"      },
    { IC_HOME,      "启动器设置", "Launcher"    },
};
#define CAT_COUNT ((int)(sizeof(g_cats) / sizeof(g_cats[0])))
enum { CAT_SCREEN = 0, CAT_SOUND, CAT_WIFI, CAT_ETH, CAT_BT, CAT_KB, CAT_EXT, CAT_BAT, CAT_DEV, CAT_USER, CAT_TIME, CAT_SYS, CAT_LAUNCHER };
enum { AK_EXT = 0, AK_CLI = 1, AK_PY = 2, AK_SSH = 3, AK_IP = 4, AK_SNAKE = 5, AK_TANK = 6 };

enum {
    IT_BRIGHT = 1, IT_LOCKTIME, IT_SCREENOFF, IT_LOCKPASS, IT_FONT, IT_THEME, IT_ICONSTYLE, IT_UISCALE, IT_VOLUME, IT_KEYSOUND,
    IT_WIFI_EN, IT_WIFI_NETS, IT_WIFI_HIDDEN,
    IT_ETH_EN, IT_ETH_INFO,
    IT_BT_POWER, IT_BT_ALIAS, IT_BT_DISC, IT_BT_NAMED, IT_BT_PAIRED, IT_BT_SCAN,
    IT_KB_EXT, IT_EXT5V, IT_GROVE5V, IT_BAT_INFO,
    IT_TIME_INFO, IT_NTP, IT_TIME_MANUAL, IT_TIME_TZ,
    IT_ADB, IT_ADB_GUIDE, IT_USER_INFO, IT_USER_RENAME, IT_USER_PASS,
    IT_DEVICE, IT_LANG, IT_STORAGE, IT_STORAGE_MGR, IT_DIAG, IT_ABOUT, IT_REBOOT, IT_SHUTDOWN,
    IT_BRAND, IT_TAB_TOPBAR, IT_LOCKKEY, IT_SWITCH_OFFICIAL
};

enum { T_SLIDER, T_TOGGLE, T_CHOICE, T_TEXT, T_ACTION };

typedef struct {
    int id;
    int type;
    const char *zh;
    const char *en;
} ItemDef;

static const ItemDef items_screen[] = {
    { IT_BRIGHT,   T_SLIDER, "亮度",     "Brightness"     },
    { IT_LOCKTIME, T_CHOICE, "自动锁屏", "Auto Lock"       },
    { IT_SCREENOFF,T_CHOICE, "自动熄屏", "Screen Off"      },
    { IT_LOCKPASS, T_TEXT,   "锁屏密码", "Lock Password"   },
    { IT_FONT,     T_CHOICE, "字体",     "Font"            },
    { IT_THEME,    T_CHOICE, "主题",     "Theme"           },
    { IT_ICONSTYLE,T_CHOICE, "图标风格", "Icon Style"      },
    { IT_UISCALE,  T_SLIDER, "界面缩放", "UI Scale"        },
};
static const ItemDef items_sound[] = {
    { IT_VOLUME,    T_SLIDER, "音量",     "Volume"    },
    { IT_KEYSOUND,  T_TOGGLE, "按键音效", "Key Sounds" },
};
static const ItemDef items_wifi[] = {
    { IT_WIFI_EN,     T_TOGGLE, "Wi-Fi",         "Wi-Fi"              },
    { IT_WIFI_NETS,   T_ACTION, "连接网络",      "Networks"           },
    { IT_WIFI_HIDDEN, T_ACTION, "隐藏网络",      "Hidden Network"      },
};
static const ItemDef items_eth[] = {
    { IT_ETH_EN,   T_TOGGLE, "启用有线网络", "Enable Ethernet" },
    { IT_ETH_INFO, T_ACTION, "网络信息",     "Info"            },
};
static const ItemDef items_bt[] = {
    { IT_BT_POWER,  T_TOGGLE, "启用蓝牙",     "Bluetooth Power"   },
    { IT_BT_ALIAS,  T_TEXT,   "设备别名",     "Alias"             },
    { IT_BT_DISC,   T_TOGGLE, "可被发现",     "Discoverable"      },
    { IT_BT_NAMED,  T_TOGGLE, "仅已命名设备", "Named Only"        },
    { IT_BT_PAIRED, T_ACTION, "已配对设备",   "Paired Devices"    },
    { IT_BT_SCAN,   T_ACTION, "扫描设备",     "Scan"              },
};
static const ItemDef items_kb[] = {
    { IT_KB_EXT, T_TOGGLE, "外接键盘", "External KB"       },
};
static const ItemDef items_ext[] = {
    { IT_EXT5V,   T_TOGGLE, "Ext 5V 供电",   "Ext 5V Power"   },
    { IT_GROVE5V, T_TOGGLE, "Grove 5V 供电", "Grove 5V Power" },
};
static const ItemDef items_bat[] = {
    { IT_BAT_INFO, T_ACTION, "电池信息", "Battery Info" },
};
static const ItemDef items_dev[] = {
    { IT_ADB,       T_TOGGLE, "ADB 调试",  "ADB"        },
    { IT_ADB_GUIDE, T_ACTION, "ADB 使用指南", "ADB Guide" },
};
static const ItemDef items_user[] = {
    { IT_USER_INFO,   T_ACTION, "账号信息",   "Account Info"    },
    { IT_USER_RENAME, T_TEXT,   "修改用户名", "Change Username" },
    { IT_USER_PASS,   T_TEXT,   "修改密码",   "Change Password" },
};
static const ItemDef items_time[] = {
    { IT_TIME_INFO,   T_ACTION, "日期与时间",   "Date & Time Info" },
    { IT_NTP,         T_TOGGLE, "网络时间",     "Network Time"     },
    { IT_TIME_MANUAL, T_ACTION, "手动设置时间", "Set Manually"     },
    { IT_TIME_TZ,     T_CHOICE, "时区",         "Time Zone"        },
};
static const ItemDef items_sys[] = {
    { IT_DEVICE,   T_ACTION, "设备信息",     "Device Info"     },
    { IT_LANG,     T_CHOICE, "语言",         "Language"        },
    { IT_STORAGE,  T_ACTION, "存储空间",     "Storage"         },
    { IT_STORAGE_MGR, T_ACTION, "存储与 USB 管理", "Storage & USB" },
    { IT_DIAG,     T_ACTION, "导出诊断信息", "Export Diagnostics" },
    { IT_ABOUT,    T_ACTION, "关于与许可",   "About & Licenses" },
    { IT_REBOOT,   T_ACTION, "重启",         "Reboot"          },
    { IT_SHUTDOWN, T_ACTION, "关机",         "Shutdown"        },
};
static const ItemDef items_launcher[] = {
    { IT_BRAND, T_TEXT, "左上角名称", "Top-left Name" },
    { IT_TAB_TOPBAR, T_TOGGLE, "Tab 进入顶栏", "Tab Opens Top Bar" },
    { IT_LOCKKEY, T_TEXT, "长按锁屏键", "Hold-to-lock Key" },
    { IT_SWITCH_OFFICIAL, T_ACTION, "切换到官方桌面", "Official Desktop" },
};

typedef struct { const ItemDef *items; int n; } CatItems;
static const CatItems g_cat_items[CAT_COUNT] = {
    { items_screen, (int)(sizeof(items_screen) / sizeof(items_screen[0])) },
    { items_sound,  (int)(sizeof(items_sound)  / sizeof(items_sound[0]))  },
    { items_wifi,   (int)(sizeof(items_wifi)   / sizeof(items_wifi[0]))   },
    { items_eth,    (int)(sizeof(items_eth)    / sizeof(items_eth[0]))    },
    { items_bt,     (int)(sizeof(items_bt)     / sizeof(items_bt[0]))     },
    { items_kb,     (int)(sizeof(items_kb)     / sizeof(items_kb[0]))     },
    { items_ext,    (int)(sizeof(items_ext)    / sizeof(items_ext[0]))    },
    { items_bat,    (int)(sizeof(items_bat)    / sizeof(items_bat[0]))    },
    { items_dev,    (int)(sizeof(items_dev)    / sizeof(items_dev[0]))    },
    { items_user,   (int)(sizeof(items_user)   / sizeof(items_user[0]))   },
    { items_time,   (int)(sizeof(items_time)   / sizeof(items_time[0]))   },
    { items_sys,    (int)(sizeof(items_sys)    / sizeof(items_sys[0]))    },
    { items_launcher, (int)(sizeof(items_launcher) / sizeof(items_launcher[0])) },
};

enum {
    PAGE_HOME = 0, PAGE_CATS, PAGE_ITEMS, PAGE_CHOICE, PAGE_TEXT,
    PAGE_INFO, PAGE_WIFI, PAGE_BT, PAGE_TIMESET, PAGE_CONFIRM, PAGE_TERM,
    PAGE_SSH, PAGE_IPINFO, PAGE_STORAGE, PAGE_SNAKE, PAGE_TANK
};
enum { INFO_BATTERY = 1, INFO_ETH, INFO_TIME, INFO_STORAGE, INFO_ABOUT, INFO_DEVICE, INFO_USER, INFO_ADB, INFO_APP, INFO_DIAG };
enum { TXT_BT_ALIAS = 1, TXT_WIFI_PASS, TXT_HIDDEN_SSID, TXT_HIDDEN_PASS, TXT_BRAND, TXT_USER_NAME, TXT_USER_PASS, TXT_USER_PASS2, TXT_LOCK_KEY, TXT_LOCK_PASS, TXT_LOCK_PASS2 };
enum { CA_REBOOT = 1, CA_SHUTDOWN, CA_TIME, CA_WIFI_FORGET, CA_BT_REMOVE, CA_APP_UNINSTALL, CA_STORAGE_LOGS, CA_STORAGE_CACHE, CA_USB_UNMOUNT, CA_USER_RENAME };

typedef struct {
    int kind;
    int sel;
    int top;
    int cat;
    int item_idx;
    int info_kind;
    int confirm_action;
} Page;

static Page g_st[8];
static int g_sp = 1;

/* globals for shared UI state */
static int g_locked = 0;
static int g_lock_awake = 0;
static long long g_lock_t0 = 0;      /* when lock screen appeared */
static long long g_last_activity = 0;
static int g_screen_off = 0;        /* backlight off after locking */
static long long g_screen_off_t0 = 0;
/* Home long-press lock key tracking. */
static int g_lock_hold_active = 0;
static int g_lock_hold_code = 0;
static int g_lock_hold_bypass = 0;
static long long g_lock_hold_t0 = 0;
#define LOCK_HOLD_MS 800
/* Lock-screen password entry (cleared whenever the screen turns off/unlocks). */
static char g_lock_pass_input[64];
static int g_lock_pass_len = 0;
static int g_lock_pass_wrong = 0;
static long long g_lock_pass_wrong_t0 = 0;
#define LOCK_PASS_MAX 63
/* Default (no-password) OK-press progress on the lock screen. */
static int g_lock_ok_count = 0;
static long long g_lock_shake_t0 = 0;
#define LOCK_SHAKE_MS 420
static const char *g_busy = NULL;
static char g_toast[128];
static long long g_toast_until = 0;
static long long g_toast_t0 = 0;
static float g_toast_anim = 0.0f;

/* animations / repeating keys / app manager / OSD */
static long long g_last_ts = 0;
static float g_drawer_anim = 0.0f;
static float g_quick_anim = 0.0f;
static int g_quick_closing = 0;
static int g_quick_closed_kind = 0;
static long long g_quick_close_t0 = 0;
static int g_app_menu_open = 0;
static int g_app_menu_app = -1;
static int g_app_menu_sel = 0;
static int g_held_key = 0, g_held_key_mods = 0;
static int g_held_count = 0;
static long long g_held_t0 = 0, g_held_next = 0;
static int g_osd_kind = 0, g_osd_val = 0;
static long long g_osd_t0 = 0, g_osd_until = 0;
static int g_help_open = 0;
static long long g_boot_heavy_at = 0;

/* generic long-press countdown (home Space -> move mode, terminal Esc -> exit) */
#define LP_HOLD_MS 3000
#define LP_APP_MS 1000          /* home/drawer Space long-press -> Move Position */
static int g_lp_state = 0;      /* 1 pending, 2 fired (wait for release) */
static int g_lp_code = 0;
static int g_lp_app = -1;
static int g_lp_surface = 0;    /* 1 home carousel, 2 drawer */
static long long g_lp_t0 = 0;
static long long g_lp_ui_next = 0;

/* iOS-style move/edit mode: selected app stays under the rail cursor */
static int g_move_mode = 0;
static int g_move_app = -1;
static int g_move_orig_n = 0;
static int g_move_orig_target = 0;
static int g_move_orig_ids[MAX_APPS];

/* carousel */
static int g_home_target = 0;   /* unwrapped */
static int g_home_sel = 0;      /* normalized */
static float g_car_pos = 0.0f;
static float g_car_start = 0.0f;
static long long g_car_t0 = 0;
static int g_car_anim = 0;
static float g_car_vel = 0.0f;
static long long g_car_last = 0;
/* Long-press Left/Right in the carousel: one move every ~0.5 s. */
static int g_car_hold_dir = 0;
static int g_car_hold_code = 0;
static long long g_car_hold_next = 0;
#define CAR_HOLD_MS 500
#define CAR_MS 220

/* home drawer + top bar quick settings */
enum { QS_SETTINGS = 1, QS_BRIGHT, QS_VOL, QS_BT, QS_WIFI, QS_BATT, QS_POWER, QS_CLOCK, QS_COUNT };
#define QS_TOTAL (QS_COUNT - 1) /* match CFG_BAR_MAX */
static int g_drawer_open = 0;
static int g_drawer_sel = 0;
static long long g_drawer_t0 = 0;
static int g_bar_focus = 0;
static int g_quick_kind = 0;
static int g_quick_row = 0;
static int g_bar_edit_open = 0;
static int g_bar_edit_sel = 0;

/* SSH input page */
static char g_ssh_edit[4][128];
static int g_ssh_cursor[4];
static int g_ssh_field = 0;
static int g_ssh_help = 0;
static char g_ssh_status[128];
static int g_ssh_status_err = 0;
#define SSH_PROFILES 4
static char g_ssh_prof[SSH_PROFILES][4][128];
static int g_ssh_prof_n = 0;
static int g_ssh_prof_cur = 0;

/* IP panel */
static NetIface g_ip_if[16];
static int g_ip_n = 0;
static long long g_ip_next = 0;
static int g_ip_help = 0;

/* Snake game */
enum { SNAKE_READY = 0, SNAKE_PLAY, SNAKE_OVER };
typedef struct {
    int sx[40 * 18], sy[40 * 18];
    int len, dir, queued;
    int foodx, foody, score, state;
    unsigned rng;
    long long next;
} SnakeGame;
static SnakeGame g_snake;

/* Tank game */
enum { TDIR_UP = 0, TDIR_RIGHT = 1, TDIR_DOWN = 2, TDIR_LEFT = 3 };
typedef struct { int x, y, dir, cooldown, alive; } TankEnemy;
typedef struct { int x, y, dir, player, alive; } TankBullet;
typedef struct {
    int px, py, pdir, pcd, palive;
    TankEnemy en[5];
    TankBullet bl[24];
    int score, tick, over, won, help;
    unsigned rng;
    long long next;
} TankGame;
static TankGame g_tank;

/* text input */
static const char *brand_name(void);
static int text_input_limit(void);
static int g_text_kind = 0;
static char g_text_buf[128];
static int g_text_len = 0;
static int g_text_cursor = 0;
static int g_text_reveal = 0;
static char g_clip[128];
static char g_text_title[80];
static char g_text_label[80];
static char g_text_hint[128];
static int g_text_blink = 1;
static long long g_text_blink_t = 0;

/* wifi page */
static WifiNet g_wifi[32];
static int g_wifi_n = 0, g_wifi_sel = 0, g_wifi_top = 0;
static int g_wifi_pending = 0;
static long long g_wifi_t = 0;
static char g_pending_ssid[64];
static WifiSaved g_wsaved[16];
static int g_wsaved_n = 0, g_wsaved_sel = 0, g_wsaved_top = 0;
static int g_wifi_tab = 0; /* 0 = scan, 1 = saved */
static char g_confirm_id[96];
static char g_confirm_name[64];
static char g_confirm_path[512];
static char g_pending_new_user[40];
static char g_pending_new_pass[128];
static char g_pending_lock_pass[128];
static void open_info(int kind, long long now);
static void open_confirm(int action);

/* bt page */
static BtDev g_bt[24];
static int g_bt_n = 0, g_bt_sel = 0, g_bt_top = 0, g_bt_mode = 0;
static int g_bt_connected_idx = -1;

/* time set */
static int g_ts_field = 0;
static int g_ts_vals[5];
static char g_storage_lines[16][96];
static int g_storage_n = 0;
static int g_storage_sel = 0;
static char g_diag_path[256];
static char g_tz_cur[48];
static char g_term_search[64];
static int g_term_search_n = 0, g_term_search_on = 0, g_term_search_last_dir = 1;
static AdbInfo g_adb;

/* embedded terminal (CLI / Python) */
static Terminal g_term;
static int g_term_mode = 0;
static int g_term_exited = 0;
static long long g_term_esc_t0 = 0;
static long long g_term_blink_t = 0;
static int g_term_cursor_on = 1;

/* info lines */
static char g_info[24][128];
static int g_info_n = 0;

/* status cache */
typedef struct {
    int present;   /* generic */
    int wifi_en;
    int wlan_up;
    int wlan_carrier;
    int wifi_conn;
    char ssid[64];
    BtInfo bt;
    BatteryInfo bat;
    int vol;
    int ntp;
    int synced;
    int rtc;
    char tz[64];
    int ext5v, grove5v;
    int bright;
} Status;
static Status g_s;
typedef struct {
    char model[64];
    char soc[64];
    int mem_total_mb;
    int mem_avail_mb;
    char os[64];
    char kernel[64];
    char launcher[40];
} DeviceInfo;
static DeviceInfo g_dev;
static long long g_heavy_ts = -1000000;
static long long g_light_ts = -1000000;
static long long g_last_clk_check = 0;
static char g_last_clk_str[16] = "";
static int g_last_nonzero_vol = 60;

static const char *L(const char *zh, const char *en) { return cfg_lang ? en : zh; }
static inline int clampi(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }

static const char *lock_opt_short(int i)
{
    static const char *zh[] = { "从不", "10 秒", "30 秒", "1 分钟", "2 分钟", "3 分钟", "5 分钟" };
    static const char *en[] = { "Never", "10 s", "30 s", "1 min", "2 min", "3 min", "5 min" };
    if (i < 0 || i > 6) i = 0;
    return cfg_lang ? en[i] : zh[i];
}
static const char *lock_opt_long(int i)
{
    static const char *zh[] = { "从不", "10 秒", "30 秒", "1 分钟", "2 分钟", "3 分钟", "5 分钟" };
    static const char *en[] = { "Never", "10 seconds", "30 seconds", "1 minute", "2 minutes", "3 minutes", "5 minutes" };
    if (i < 0 || i > 6) i = 0;
    return cfg_lang ? en[i] : zh[i];
}
static const char *screen_off_opt_short(int i)
{
    static const char *zh[] = { "立即", "10 秒", "30 秒", "1 分钟", "2 分钟", "3 分钟", "5 分钟", "从不" };
    static const char *en[] = { "Immediate", "10 s", "30 s", "1 min", "2 min", "3 min", "5 min", "Never" };
    if (i < 0 || i > 7) i = 0;
    return cfg_lang ? en[i] : zh[i];
}
static const char *screen_off_opt_long(int i)
{
    static const char *zh[] = { "锁屏后立即熄屏", "锁屏 10 秒后", "锁屏 30 秒后", "锁屏 1 分钟后", "锁屏 2 分钟后", "锁屏 3 分钟后", "锁屏 5 分钟后", "从不熄屏" };
    static const char *en[] = { "Immediately after locking", "10 seconds after locking", "30 seconds after locking", "1 minute after locking", "2 minutes after locking", "3 minutes after locking", "5 minutes after locking", "Never turn screen off" };
    if (i < 0 || i > 7) i = 0;
    return cfg_lang ? en[i] : zh[i];
}
static char char_for_key(int code, int shift, int caps);
static int is_modifier_code(int code)
{
    return code == 29 || code == 97 || code == 42 || code == 54 ||
           code == 56 || code == 100 || code == 58;
}
static const char *lock_key_name(int code, char *buf, size_t n)
{
    switch (code) {
    case 1: return "Esc";
    case 14: return "Backspace";
    case 15: return "Tab";
    case 28: case 96: return "Enter";
    case 57: return "Space";
    case 102: return "Home";
    case 107: return "End";
    case 103: return "Up";
    case 108: return "Down";
    case 105: return "Left";
    case 106: return "Right";
    case 111: return "Delete";
    }
    char c = char_for_key(code, 0, 1);
    if (c > 32 && c < 127) { snprintf(buf, n, "%c", c); return buf; }
    snprintf(buf, n, "Key %d", code);
    return buf;
}
static const char *lang_opt(int i, int shortform)
{
    if (i == 0) return shortform ? L("简体中文", "Chinese") : "简体中文";
    return shortform ? L("English", "English") : "English";
}
static const char *font_opt(int i, int shortform)
{
    if (i < 0 || i >= g_font_profile_count) i = 0;
    (void)shortform;
    return cfg_lang ? g_font_profiles[i].en : g_font_profiles[i].zh;
}

static int font_recommended_scale(int idx)
{
    if (idx < 0 || idx >= g_font_profile_count) idx = CFG_FONT_DEFAULT;
    int sc = clampi(g_font_profiles[idx].default_scale, 100, 300);
    return (sc / 5) * 5;
}

static int font_try_load(int idx)
{
    static const char *dirs[] = {
        "share/font/",
        "/usr/share/fonts/noto-cjk/",
        "/usr/share/fonts/opentype/noto/",
        "/usr/share/fonts/truetype/dejavu/",
        "/usr/share/fonts/truetype/jetbrains-mono/",
        "/usr/share/fonts/TTF/",
        "/usr/share/fonts/truetype/droid/",
    };
    if (idx < 0 || idx >= g_font_profile_count) return -1;
    const char *file = g_font_profiles[idx].file;
    char path[700];
    for (size_t i = 0; i < sizeof(dirs) / sizeof(dirs[0]); i++) {
        if (dirs[i][0] == '/') snprintf(path, sizeof(path), "%s%s", dirs[i], file);
        else snprintf(path, sizeof(path), "%s/%s%s", sys_root(), dirs[i], file);
        if (access(path, R_OK) == 0 && gfx_font_load(path) == 0) return 0;
    }
    return -1;
}

static void apply_font_profile(int idx)
{
    if (idx < 0 || idx >= g_font_profile_count) idx = CFG_FONT_DEFAULT;
    /* Both pixel fonts cover Latin/symbols; Chinese glyphs come from the
     * bundled Alibaba PuHuiTi fallback (same glyphs in every font profile). */
    char fb[700];
    snprintf(fb, sizeof(fb), "%s/share/font/AlibabaPuHuiTi-3-55-Regular.ttf", sys_root());
    if (access(fb, R_OK) != 0)
        snprintf(fb, sizeof(fb), "/usr/share/fonts/truetype/droid/DroidSansFallbackFull.ttf");
    if (access(fb, R_OK) != 0)
        snprintf(fb, sizeof(fb), "%s/share/font/DejaVuSans.ttf", sys_root());
    if (access(fb, R_OK) == 0) gfx_font_set_fallback(fb);
    else gfx_font_set_fallback(NULL);
    /* Secondary fallback: Nerd Font symbols for zsh/powerlevel10k prompts in
     * the embedded terminal, whatever primary UI font is selected. */
    char fb2[700] = "";
    snprintf(fb2, sizeof(fb2), "%s/share/font/MesloLGS NF Regular.ttf", sys_root());
    if (access(fb2, R_OK) != 0)
        snprintf(fb2, sizeof(fb2), "/usr/share/fonts/MesloLGS NF Regular.ttf");
    if (access(fb2, R_OK) != 0)
        snprintf(fb2, sizeof(fb2), "/usr/share/fonts/TTF/MesloLGS NF Regular.ttf");
    if (access(fb2, R_OK) == 0) gfx_font_set_fallback2(fb2);
    else gfx_font_set_fallback2(NULL);
    if (font_try_load(idx) != 0 && idx != CFG_FONT_DEFAULT) {
        if (font_try_load(0) != 0) {
            char fb[700];
            snprintf(fb, sizeof(fb), "%s/share/font/AlibabaPuHuiTi-3-55-Regular.ttf", sys_root());
            gfx_font_load(fb);
        }
    }
}

/* ======================== helpers ======================== */
static void toast_set(long long now, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(g_toast, sizeof(g_toast), fmt, ap);
    va_end(ap);
    g_toast_until = now + 2400;
}

static float g_ui_scale = 1.0f;

static void draw_text_cy(int x, float cy, const char *s, float px, uint16_t col, uint8_t alpha, int align)
{
    int y = (int)lroundf(cy - px * g_ui_scale * 0.5f);
    gfx_text(x, y, s, px, col, alpha, align);
}

static void draw_text_fit_cy(int x, float cy, const char *s, float px, float max_w, uint16_t col, uint8_t alpha, int align)
{
    int y = (int)lroundf(cy - px * g_ui_scale * 0.5f);
    gfx_text_fit(x, y, s, px, max_w, col, alpha, align);
}

static int g_ui_rows = 5;
static float g_ui_row_h = 21.6f;
static float g_ui_sel_h = 20.2f;
static int g_ui_info_rows = 6;
static float g_ui_info_pitch = 16.2f;
#define UI_ROWS       (g_ui_rows)
#define UI_ROW_H      (g_ui_row_h)
#define UI_LIST_Y     30.0f
#define UI_SEL_H      (g_ui_sel_h)
#define UI_CARD_X     4.0f
#define UI_CARD_Y     27.0f
#define UI_CARD_W     312.0f
#define UI_CARD_H     115.0f
#define UI_FS         13.0f  /* unified interface font size (effective px = cfg_scale / 10) */
#define UI_INFO_ROWS  (g_ui_info_rows)

static void apply_ui_scale(void)
{
    int sc = clampi(cfg_scale, 100, 300);
    cfg_scale = sc;
    float f = (float)sc / 130.0f;
    g_ui_scale = f;
    gfx_set_text_scale(f);
    float rh = 21.6f * f;
    int rows = (int)floorf((112.0f + 0.01f) / rh);
    if (rows < 4) rows = 4;
    if (rows > 7) rows = 7;
    g_ui_rows = rows;
    g_ui_row_h = rh;
    g_ui_sel_h = rh - 1.4f;
    float ip = 16.2f * f;
    int irows = (int)floorf((107.0f + 0.01f) / ip);
    if (irows < 4) irows = 4;
    if (irows > 8) irows = 8;
    g_ui_info_rows = irows;
    g_ui_info_pitch = ip;
}

typedef struct {
    int icon;       /* 0 = text keycap */
    const char *key;
    const char *label;
} Hint;

static int hint_kw(const Hint *h)
{
    if (h->icon) return 13;
    int w = gfx_text_w(h->key, UI_FS) + 5;
    return w < 13 ? 13 : w;
}
static int hint_w(const Hint *h)
{
    int w = hint_kw(h);
    if (h->label && h->label[0]) w += 2 + gfx_text_w(h->label, UI_FS);
    return w;
}
static void draw_hint(int x, int cy, const Hint *h)
{
    int kw = hint_kw(h);
    int kh = 16;
    gfx_rrect((float)x, (float)cy - kh / 2.0f, (float)kw, (float)kh, 4.0f, C_KEY, 255);
    if (h->icon) {
        gfx_icon(h->icon, x + kw / 2.0f, cy, 6.4f, C_KEY_TXT, 255);
    } else {
        draw_text_cy(x + kw / 2, cy, h->key, UI_FS, C_KEY_TXT, 255, 1);
    }
    if (h->label && h->label[0]) {
        draw_text_cy(x + kw + 2, cy, h->label, UI_FS, C_DIM, 255, 0);
    }
}
static void draw_bottom(const Hint *left, int nl, const Hint *right, int nr)
{
    gfx_rrect(4, 145, 312, 21, 10, C_BAR, 255);
    gfx_rrect_stroke(4.5f, 145.5f, 311.0f, 20.0f, 9.5f, 1.0f, C_BAR_EDGE, 170);
    int gap = 4;
    int lw = 0, rw = 0;
    for (;;) {
        lw = 0; rw = 0;
        for (int i = 0; i < nl; i++) lw += hint_w(&left[i]) + (i ? gap : 0);
        for (int i = 0; i < nr; i++) rw += hint_w(&right[i]) + (i ? gap : 0);
        if (lw + rw + (nl && nr ? gap : 0) <= 300 || gap <= 1) break;
        gap--;
    }
    int cy = 156;
    int x = 11;
    for (int i = 0; i < nl; i++) {
        draw_hint(x, cy, &left[i]);
        x += hint_w(&left[i]) + gap;
    }
    int xr = 309 - rw;
    for (int i = 0; i < nr; i++) {
        draw_hint(xr, cy, &right[i]);
        xr += hint_w(&right[i]) + gap;
    }
}

/* ======================== app list ======================== */
static int ends_with(const char *s, const char *suf)
{
    size_t l = strlen(s), k = strlen(suf);
    return l >= k && strcmp(s + l - k, suf) == 0;
}

static const struct { const char *key; const char *zh; } g_name_map[] = {
    { "settings",          "设置" },
    { "ssh",               "SSH" },
    { "ip_panel",          "IP 面板" },
    { "snake",             "贪吃蛇" },
    { "tank",              "坦克大战" },
    { "store",             "应用商店" },
    { "calculator",        "计算器" },
    { "zclaw",             "ZClaw" },
    { "files",             "文件" },
    { "camera_app",        "相机" },
    { "recorder",          "录音机" },
    { "music",             "音乐" },
    { "piano",             "钢琴" },
    { "compass",           "指南针" },
    { "ir-remote",         "红外遥控" },
    { "ir-chat",           "红外聊天" },
    { "keyboard-guide",    "键盘指南" },
    { "factory_test",      "工厂测试" },
    { "cap-lora-1262-gps", "LoRa GPS" },
    { "cap-lora-1262",     "LoRa 1262" },
    { "cap-cc1101-nfc",    "NFC 工具" },
    { "cap-cc1101-subg-chat", "SubG 聊天" },
};

static const char *lookup_zh_name(const char *base)
{
    for (size_t i = 0; i < sizeof(g_name_map) / sizeof(g_name_map[0]); i++)
        if (strcmp(base, g_name_map[i].key) == 0) return g_name_map[i].zh;
    return NULL;
}

static const char *g_order_names[] = {
    "zclaw.desktop", "files.desktop", "camera_app.desktop", "recorder.desktop",
    "music.desktop", "piano.desktop", "compass.desktop", "ir-remote.desktop",
    "ir-chat.desktop", "keyboard-guide.desktop", "factory_test.desktop",
    "cap-lora-1262-gps.desktop", "cap-lora-1262.desktop", "cap-cc1101-nfc.desktop",
    "cap-cc1101-subg-chat.desktop",
};

static void resolve_icon(AppEntry *a)
{
    if (!a->icon_path[0]) {
        snprintf(a->icon_path, sizeof(a->icon_path), "%s/share/images/setting_100.png", sys_root());
        return;
    }
    char cand[640];
    const char *ic = a->icon_path;
    if (ic[0] == '/') snprintf(cand, sizeof(cand), "%s", ic);
    else if (strncmp(ic, "share/", 6) == 0) snprintf(cand, sizeof(cand), "%s/%s", sys_root(), ic);
    else snprintf(cand, sizeof(cand), "%s/share/images/%s", sys_root(), ic);
    if (access(cand, R_OK) == 0) { snprintf(a->icon_path, sizeof(a->icon_path), "%s", cand); return; }
    if (!strchr(ic, '.')) {
        char cand2[640];
        size_t l = strlen(cand);
        if (l + 4 < sizeof(cand2)) {
            snprintf(cand2, sizeof(cand2), "%s.png", cand);
            if (access(cand2, R_OK) == 0) { snprintf(a->icon_path, sizeof(a->icon_path), "%s", cand2); return; }
        }
    }
    snprintf(a->icon_path, sizeof(a->icon_path), "%s/share/images/setting_100.png", sys_root());
}

static void app_images_load(AppEntry *a)
{
    /* Small icons cover drawings and the app drawer; the 64px variant is
     * only loaded on demand when an app is drawn large in the carousel. */
    if (!a->small) a->small = gfx_image_load(a->icon_path, 40);
}

static const GfxImage *app_big_ensure(const AppEntry *a)
{
    if (!a || !a->icon_path[0]) return NULL;
    AppEntry *m = (AppEntry *)(void *)a;
    if (!m->big) m->big = gfx_image_load(m->icon_path, 64);
    return m->big;
}

static void add_app(const char *name, const char *base, const char *exec, const char *icon, int is_settings, int term_mode)
{
    if (g_app_n >= MAX_APPS) return;
    AppEntry *a = &g_apps[g_app_n];
    memset(a, 0, sizeof(*a));
    snprintf(a->name, sizeof(a->name), "%s", name);
    snprintf(a->file, sizeof(a->file), "%s", base);
    if (!is_settings) {
        const char *zh = lookup_zh_name(base);
        if (zh && strcmp(zh, name) != 0) snprintf(a->name_zh, sizeof(a->name_zh), "%s", zh);
    } else {
        snprintf(a->name_zh, sizeof(a->name_zh), "%s", "设置");
    }
    if (strcmp(base, "store") == 0) snprintf(a->name_zh, sizeof(a->name_zh), "%s", "应用商店");
    if (strcmp(base, "calculator") == 0) snprintf(a->name_zh, sizeof(a->name_zh), "%s", "计算器");
    snprintf(a->exec, sizeof(a->exec), "%s", exec);
    snprintf(a->icon_path, sizeof(a->icon_path), "%s", icon);
    a->is_settings = is_settings;
    a->term_mode = term_mode;
    resolve_icon(a);
    app_images_load(a);
    g_app_n++;
}

static int parse_desktop(const char *path, const char *fname, AppEntry *out)
{
    char buf[4096];
    if (sys_read_file(path, buf, sizeof(buf)) < 0) return -1;
    memset(out, 0, sizeof(*out));
    snprintf(out->file, sizeof(out->file), "%s", fname);
    snprintf(out->path, sizeof(out->path), "%s", path);
    int nodisplay = 0;
    char *save = NULL;
    for (char *line = strtok_r(buf, "\n", &save); line; line = strtok_r(NULL, "\n", &save)) {
        while (*line && isspace((unsigned char)*line)) line++;
        if (!*line || *line == '#') continue;
        char *eq = strchr(line, '=');
        if (!eq) continue;
        *eq = 0;
        char *val = eq + 1;
        size_t vl = strlen(val);
        while (vl > 0 && (val[vl - 1] == '\r' || val[vl - 1] == '\n' || val[vl - 1] == ' ')) val[--vl] = 0;
        if (strcmp(line, "Name") == 0) snprintf(out->name, sizeof(out->name), "%s", val);
        else if (strcmp(line, "Exec") == 0) snprintf(out->exec, sizeof(out->exec), "%s", val);
        else if (strcmp(line, "Icon") == 0) snprintf(out->icon_path, sizeof(out->icon_path), "%s", val);
        else if (strcmp(line, "NoDisplay") == 0 && strcasecmp(val, "true") == 0) nodisplay = 1;
    }
    if (nodisplay || !out->name[0] || !out->exec[0]) return -1;
    return 0;
}

static int collect_dir(const char *dir, AppEntry *out, int max, int *n)
{
    DIR *d = opendir(dir);
    if (!d) return 0;
    struct dirent *de;
    while ((de = readdir(d)) != NULL) {
        if (de->d_name[0] == '.') continue;
        if (!ends_with(de->d_name, ".desktop")) continue;
        if (strcmp(de->d_name, "zero-launcher.desktop") == 0) continue;
        if (strcmp(de->d_name, "zero-launcher-switcher.desktop") == 0) continue;
        int dup = 0;
        for (int i = 0; i < *n; i++) if (strcmp(out[i].file, de->d_name) == 0) { dup = 1; break; }
        if (dup || *n >= max) continue;
        char path[768];
        snprintf(path, sizeof(path), "%s/%s", dir, de->d_name);
        AppEntry tmp;
        if (parse_desktop(path, de->d_name, &tmp) == 0) {
            const char *base = tmp.file;
            char key[64];
            snprintf(key, sizeof(key), "%s", base);
            char *dot = strrchr(key, '.');
            if (dot) *dot = 0;
            const char *zh = lookup_zh_name(key);
            if (zh) snprintf(tmp.name_zh, sizeof(tmp.name_zh), "%s", zh);
            resolve_icon(&tmp);
            out[(*n)++] = tmp;
        }
    }
    closedir(d);
    return 1;
}

static int cmp_apps(const void *pa, const void *pb)
{
    const AppEntry *a = (const AppEntry *)pa, *b = (const AppEntry *)pb;
    return a->order - b->order;
}

static void apps_load(void)
{
    for (int i = 0; i < g_app_n; i++) {
        if (g_apps[i].big) gfx_image_free(g_apps[i].big);
        if (g_apps[i].small) gfx_image_free(g_apps[i].small);
    }
    g_app_n = 0;
    char exec[320], icon[512];
    snprintf(icon, sizeof(icon), "%s/share/images/setting_100.png", sys_root());
    add_app("Settings", "settings", "", icon, 1, 0);
    snprintf(exec, sizeof(exec), "%s/bin/M5CardputerZero-AppStore", sys_root());
    snprintf(icon, sizeof(icon), "%s/share/images/store_100.png", sys_root());
    add_app("Store", "store", exec, icon, 0, 0);
    snprintf(icon, sizeof(icon), "%s/share/images/cli_100.png", sys_root());
    add_app("CLI", "cli", "", icon, 0, AK_CLI);
    snprintf(icon, sizeof(icon), "%s/share/images/python_100.png", sys_root());
    add_app("Python", "python", "", icon, 0, AK_PY);
    snprintf(icon, sizeof(icon), "%s/share/images/ssh_100.png", sys_root());
    add_app("SSH", "ssh", "", icon, 0, AK_SSH);
    snprintf(icon, sizeof(icon), "%s/share/images/ip_panel_100.png", sys_root());
    add_app("IP Panel", "ip_panel", "", icon, 0, AK_IP);
    snprintf(exec, sizeof(exec), "%s/bin/M5CardputerZero-Calculator", sys_root());
    snprintf(icon, sizeof(icon), "%s/share/images/math_100.png", sys_root());
    add_app("Calculator", "calculator", exec, icon, 0, 0);
    snprintf(icon, sizeof(icon), "%s/share/images/game_100.png", sys_root());
    add_app("Snake", "snake", "", icon, 0, AK_SNAKE);
    snprintf(icon, sizeof(icon), "%s/share/images/tank_100.png", sys_root());
    add_app("Tank", "tank", "", icon, 0, AK_TANK);

    AppEntry ext[MAX_APPS];
    int en = 0;
    char dir[512];
    snprintf(dir, sizeof(dir), "%s/.local/share/applications", sys_home());
    collect_dir(dir, ext, MAX_APPS - 9, &en);
    snprintf(dir, sizeof(dir), "%s/applications", sys_root());
    collect_dir(dir, ext, MAX_APPS - 9, &en);
    for (int i = 0; i < en; i++) {
        ext[i].order = 100 + i;
        for (size_t k = 0; k < sizeof(g_order_names) / sizeof(g_order_names[0]); k++) {
            if (strcmp(ext[i].file, g_order_names[k]) == 0) { ext[i].order = (int)k; break; }
        }
    }
    qsort(ext, (size_t)en, sizeof(AppEntry), cmp_apps);
    for (int i = 0; i < en && g_app_n < MAX_APPS; i++) {
        AppEntry *a = &ext[i];
        app_images_load(a);
        g_apps[g_app_n++] = *a;
    }
}

static const char *app_display_name(const AppEntry *a)
{
    if (!cfg_lang && a->name_zh[0]) return a->name_zh;
    return a->name;
}

/* ======================== app drawer / carousel management ======================== */
static void apps_state_save(void);
static void rebuild_drawer(void);
static void apps_cfg_path(char *out, size_t n)
{
    snprintf(out, n, "%s/.config/zero-launcher/apps.conf", sys_home());
}

static int car_index_of(int app_idx)
{
    for (int i = 0; i < g_car_n; i++) if (g_car_ids[i] == app_idx) return i;
    return -1;
}

/* Recently launched apps are promoted to the front of the drawer, but the
 * drawer still exposes every installed application. */
static int g_recent_ids[8];
static int g_recent_n = 0;
static int drawer_count(void)
{
    return g_draw_n;
}

static int drawer_app_at(int pos)
{
    if (pos < 0) return -1;
    return pos < g_draw_n ? g_draw_ids[pos] : -1;
}

static void recent_record(int app_idx)
{
    if (app_idx < 0 || app_idx >= g_app_n) return;
    int tmp[8], n = 0;
    tmp[n++] = app_idx;
    for (int i = 0; i < g_recent_n && n < 8; i++)
        if (g_recent_ids[i] != app_idx) tmp[n++] = g_recent_ids[i];
    g_recent_n = n;
    for (int i = 0; i < n; i++) g_recent_ids[i] = tmp[i];
    apps_state_save();
    rebuild_drawer();
}

/* The drawer always exposes every installed application; recent apps are
 * listed first.  Only the home carousel is user-curated (add/remove/reorder). */
static void rebuild_drawer(void)
{
    g_draw_n = 0;
    for (int i = 0; i < g_recent_n && g_draw_n < MAX_APPS; i++) {
        int a = g_recent_ids[i];
        if (a < 0 || a >= g_app_n) continue;
        int dup = 0;
        for (int j = 0; j < g_draw_n; j++) if (g_draw_ids[j] == a) { dup = 1; break; }
        if (!dup) g_draw_ids[g_draw_n++] = a;
    }
    for (int i = 0; i < g_app_n && g_draw_n < MAX_APPS; i++) {
        int dup = 0;
        for (int j = 0; j < g_draw_n; j++) if (g_draw_ids[j] == i) { dup = 1; break; }
        if (!dup) g_draw_ids[g_draw_n++] = i;
    }
    int n = drawer_count();
    if (g_drawer_sel >= n) g_drawer_sel = n > 0 ? n - 1 : 0;
    if (g_drawer_sel < 0) g_drawer_sel = 0;
}

/* Persist by .desktop key rather than array index so installing/removing
 * Store packages never silently remaps the curated carousel. */
static const char *app_storage_key(const AppEntry *a)
{
    return a->file[0] ? a->file : a->name;
}

static int app_by_key(const char *key)
{
    if (!key || !key[0]) return -1;
    for (int i = 0; i < g_app_n; i++) if (strcmp(app_storage_key(&g_apps[i]), key) == 0) return i;
    return -1;
}

static void apps_append_key(char *data, size_t cap, size_t *len, int first, const char *key)
{
    if (*len >= cap) return;
    *len += (size_t)snprintf(data + *len, cap - *len, "%s%s", first ? "" : ",", key);
}

static void apps_state_save(void)
{
    char path[512], data[8192];
    apps_cfg_path(path, sizeof(path));
    size_t len = 0;
    data[0] = 0;
    len += (size_t)snprintf(data + len, sizeof(data) - len, "car_ids=");
    for (int i = 0; i < g_car_n && len < sizeof(data); i++)
        apps_append_key(data, sizeof(data), &len, i == 0, app_storage_key(&g_apps[g_car_ids[i]]));
    len += (size_t)snprintf(data + len, sizeof(data) - len, "\nknown_ids=");
    for (int i = 0; i < g_app_n && len < sizeof(data); i++)
        apps_append_key(data, sizeof(data), &len, i == 0, app_storage_key(&g_apps[i]));
    len += (size_t)snprintf(data + len, sizeof(data) - len, "\nrecent_ids=");
    for (int i = 0; i < g_recent_n && len < sizeof(data); i++)
        if (g_recent_ids[i] >= 0 && g_recent_ids[i] < g_app_n)
            apps_append_key(data, sizeof(data), &len, i == 0, app_storage_key(&g_apps[g_recent_ids[i]]));
    len += (size_t)snprintf(data + len, sizeof(data) - len, "\n");
    sys_write_file(path, data);
}

static void parse_key_list(const char *v, int *out, int max, int *n)
{
    *n = 0;
    while (v && *v && *n < max) {
        while (*v == ' ' || *v == '\t' || *v == ',' || *v == '\r') v++;
        if (!*v) break;
        const char *st = v;
        while (*v && *v != ',' && *v != ' ' && *v != '\t' && *v != '\r') v++;
        char key[64];
        size_t len = (size_t)(v - st);
        if (len >= sizeof(key)) len = sizeof(key) - 1;
        memcpy(key, st, len);
        key[len] = 0;
        int ai = app_by_key(key);
        if (ai >= 0) {
            int dup = 0;
            for (int i = 0; i < *n; i++) if (out[i] == ai) dup = 1;
            if (!dup) out[(*n)++] = ai;
        }
    }
}

static void parse_idx_list(const char *v, int *out, int max, int *n)
{
    *n = 0;
    while (*v && *n < max) {
        while (*v == ' ' || *v == ',') v++;
        if (!*v) break;
        char *end = NULL;
        long x = strtol(v, &end, 10);
        if (end == v) break;
        if (x >= 0 && x < g_app_n) {
            int dup = 0;
            for (int i = 0; i < *n; i++) if (out[i] == (int)x) dup = 1;
            if (!dup) out[(*n)++] = (int)x;
        }
        v = end;
    }
}

static void apps_state_load(void)
{
    /* Default before any config: drawer and carousel both contain all apps. */
    g_recent_n = 0;
    g_car_n = 0;
    for (int i = 0; i < g_app_n; i++) g_car_ids[g_car_n++] = i;

    char path[512], buf[8192];
    apps_cfg_path(path, sizeof(path));
    int have_car = 0, have_known = 0, legacy_car = 0;
    int known[MAX_APPS], kn = 0;
    if (sys_read_file(path, buf, sizeof(buf)) >= 0) {
        char *save = NULL;
        for (char *line = strtok_r(buf, "\n", &save); line; line = strtok_r(NULL, "\n", &save)) {
            while (*line == ' ' || *line == '\t' || *line == '\r') line++;
            char *eq = strchr(line, '=');
            if (!eq) continue;
            *eq = 0;
            char *v = eq + 1;
            if (strcmp(line, "car_ids") == 0) {
                int tmp[MAX_APPS], tn = 0;
                parse_key_list(v, tmp, MAX_APPS, &tn);
                g_car_n = tn;
                for (int i = 0; i < tn; i++) g_car_ids[i] = tmp[i];
                have_car = 1;
                legacy_car = 0;
            } else if (strcmp(line, "car") == 0) {
                int tmp[MAX_APPS], tn = 0;
                parse_idx_list(v, tmp, MAX_APPS, &tn);
                g_car_n = tn;
                for (int i = 0; i < tn; i++) g_car_ids[i] = tmp[i];
                have_car = 1;
                legacy_car = 1;
            } else if (strcmp(line, "known_ids") == 0) {
                parse_key_list(v, known, MAX_APPS, &kn);
                have_known = 1;
            } else if (strcmp(line, "recent_ids") == 0) {
                parse_key_list(v, g_recent_ids, 8, &g_recent_n);
            }
            /* Older fav=/hide= keys are intentionally ignored: hidden apps
             * were never supposed to disappear from the drawer. */
        }
    }

    if (have_car) {
        /* New installs (not present in the last saved known set) are appended
         * to the carousel once. Explicitly removed apps stay removed. */
        for (int i = 0; i < g_app_n && g_car_n < MAX_APPS; i++) {
            if (car_index_of(i) >= 0) continue;
            int is_new = 1;
            if (have_known && !legacy_car) {
                int seen = 0;
                for (int k = 0; k < kn; k++) if (known[k] == i) { seen = 1; break; }
                is_new = !seen;
            }
            if (is_new) g_car_ids[g_car_n++] = i;
        }
    }
    if (g_car_n <= 0) {
        g_car_n = 0;
    }
    rebuild_drawer();
}

static long long g_apps_fs_sig = 0;
static long long apps_fs_sig(void)
{
    char dir[512];
    unsigned long long sig = 1469598103934665603ULL;
    for (int i = 0; i < 3; i++) {
        struct stat st;
        int ok = 0;
        if (i == 0) { snprintf(dir, sizeof(dir), "%s/applications", sys_root()); ok = stat(dir, &st) == 0; }
        else if (i == 1) { snprintf(dir, sizeof(dir), "%s/.local/share/applications", sys_home()); ok = stat(dir, &st) == 0; }
        else { snprintf(dir, sizeof(dir), "%s/.local/share/cardputerzero-appstore/installed.json", sys_home()); ok = stat(dir, &st) == 0; }
        if (!ok) continue;
        sig ^= (unsigned long long)st.st_mtime;
        sig *= 1099511628211ULL;
        sig ^= (unsigned long long)st.st_size;
        sig *= 1099511628211ULL;
    }
    return (long long)sig;
}

/* Store / USB installs drop a new .desktop file into one of the app dirs.
 * Reload the registry while keeping the user's curated carousel. */
static int apps_refresh_if_changed(void)
{
    long long sig = apps_fs_sig();
    if (g_apps_fs_sig == 0) { g_apps_fs_sig = sig; return 0; }
    if (sig == g_apps_fs_sig) return 0;
    g_apps_fs_sig = sig;
    apps_load();
    apps_state_load();
    if (g_car_n <= 0) {
        g_home_sel = 0; g_home_target = 0; g_car_pos = 0; g_car_start = 0; g_car_anim = 0; g_car_vel = 0;
    } else {
        if (g_home_target < 0 || g_home_target >= g_car_n) g_home_target = g_car_n - 1;
        g_home_sel = g_home_target;
        if (g_car_pos < 0 || g_car_pos >= (float)g_car_n) g_car_pos = (float)g_home_sel;
    }
    if (g_drawer_sel >= g_draw_n) g_drawer_sel = g_draw_n > 0 ? g_draw_n - 1 : 0;
    if (g_app_menu_app >= g_app_n) g_app_menu_app = -1;
    return 1;
}

static void carousel_remove(int app_idx)
{
    int at = car_index_of(app_idx);
    if (at < 0) return;
    for (int i = at; i + 1 < g_car_n; i++) g_car_ids[i] = g_car_ids[i + 1];
    g_car_n--;
    if (g_car_n <= 0) {
        g_car_n = 0;
        g_home_target = 0;
        g_home_sel = 0;
        g_car_pos = 0;
        g_car_start = 0;
        g_car_anim = 0;
        g_car_vel = 0;
        return;
    }
    if (g_home_target > at) g_home_target--;
    if (g_home_target >= g_car_n) g_home_target = g_car_n - 1;
    if (g_home_target < 0) g_home_target = 0;
    g_home_sel = g_home_target;
    if (g_car_pos > (float)at) g_car_pos -= 1.0f;
    if (g_car_pos < 0) g_car_pos = 0;
    if (g_car_pos >= (float)g_car_n) g_car_pos = (float)(g_car_n - 1);
    if (g_car_start >= (float)g_car_n) g_car_start = (float)(g_car_n - 1);
}

static void carousel_ensure(int app_idx)
{
    if (app_idx < 0 || app_idx >= g_app_n) return;
    if (car_index_of(app_idx) < 0 && g_car_n < MAX_APPS) {
        int was_empty = (g_car_n == 0);
        g_car_ids[g_car_n++] = app_idx;
        if (was_empty) { g_home_target = 0; g_home_sel = 0; g_car_pos = 0; g_car_start = 0; g_car_anim = 0; g_car_vel = 0; }
    }
}

/* Swap with neighbor. Returns 1 if moved. */
static int carousel_move(int app_idx, int dir)
{
    int at = car_index_of(app_idx);
    if (at < 0) return 0;
    int to = at + dir;
    if (to < 0 || to >= g_car_n) return 0;
    int t = g_car_ids[at];
    g_car_ids[at] = g_car_ids[to];
    g_car_ids[to] = t;
    int target = g_home_target;
    if (target == at) g_home_target = to;
    else if (target == to) g_home_target = at;
    if (g_home_target < 0) g_home_target = 0;
    if (g_home_target >= g_car_n) g_home_target = g_car_n - 1;
    if (g_home_target != target) {
        g_home_sel = g_home_target;
        g_car_pos = (float)g_home_target;
        g_car_start = (float)g_home_target;
        g_car_anim = 0;
        g_car_vel = 0;
    }
    return 1;
}

/* Move Position mode wraps across the ends: first <- -> last, last -> -> first. */
static int move_mode_shift(int app_idx, int dir)
{
    int at = car_index_of(app_idx);
    if (at < 0 || g_car_n <= 0) return 0;
    int n = g_car_n;
    if ((dir < 0 && at == 0) || (dir > 0 && at == n - 1)) {
        if (n <= 1) return 0;
        int app = g_car_ids[at];
        if (dir < 0) {
            for (int i = 0; i < n - 1; i++) g_car_ids[i] = g_car_ids[i + 1];
            g_car_ids[n - 1] = app;
            at = n - 1;
        } else {
            for (int i = n - 1; i > 0; i--) g_car_ids[i] = g_car_ids[i - 1];
            g_car_ids[0] = app;
            at = 0;
        }
        g_home_target = at;
        g_home_sel = at;
        g_car_pos = (float)at;
        g_car_start = (float)at;
        g_car_anim = 0;
        g_car_vel = 0;
        return 1;
    }
    if (!carousel_move(app_idx, dir)) return 0;
    at = car_index_of(app_idx);
    if (at >= 0) { g_home_target = at; g_home_sel = at; }
    return 1;
}

static void home_overlay_reset(void);
static void home_activate(int idx, long long now);

static void cancel_move_mode(void)
{
    if (!g_move_mode) { g_move_app = -1; return; }
    g_car_n = g_move_orig_n;
    for (int i = 0; i < g_car_n; i++) g_car_ids[i] = g_move_orig_ids[i];
    g_home_target = g_move_orig_target;
    if (g_car_n <= 0) {
        g_home_target = 0; g_home_sel = 0; g_car_pos = 0; g_car_start = 0;
    } else {
        if (g_home_target < 0) g_home_target = 0;
        if (g_home_target >= g_car_n) g_home_target = g_car_n - 1;
        g_home_sel = g_home_target;
        g_car_pos = (float)g_home_target;
        g_car_start = (float)g_home_target;
    }
    g_car_anim = 0; g_car_vel = 0;
    g_move_mode = 0; g_move_app = -1;
}

static void finish_move_mode(long long now)
{
    (void)now;
    if (!g_move_mode) return;
    g_move_mode = 0; g_move_app = -1;
    apps_state_save();
    rebuild_drawer();
}

static int start_move_mode(int app_idx, long long now)
{
    (void)now;
    int at = car_index_of(app_idx);
    if (at < 0) return 0;
    home_overlay_reset();
    g_move_orig_n = g_car_n;
    for (int i = 0; i < g_car_n; i++) g_move_orig_ids[i] = g_car_ids[i];
    g_move_orig_target = g_home_target;
    g_move_mode = 1;
    g_move_app = app_idx;
    g_home_target = at;
    g_home_sel = at;
    g_car_pos = (float)at;
    g_car_start = (float)at;
    g_car_anim = 0;
    g_car_vel = 0;
    return 1;
}

static int app_menu_count(void) { return 5; }

static int app_menu_enabled(int i)
{
    if (i == 2) return g_app_menu_app >= 0 && car_index_of(g_app_menu_app) >= 0;
    if (i == 4) {
        if (g_app_menu_app < 0 || g_app_menu_app >= g_app_n) return 0;
        AppEntry *a = &g_apps[g_app_menu_app];
        return !a->is_settings && a->term_mode == 0 && a->path[0] != 0;
    }
    return 1;
}

static const char *app_menu_label(int i)
{
    int ai = g_app_menu_app;
    int in_car = (ai >= 0 && ai < g_app_n && car_index_of(ai) >= 0);
    switch (i) {
    case 0: return L("打开", "Open");
    case 1: return in_car ? L("移出滑动窗口", "Remove from Carousel")
                          : L("加入滑动窗口", "Add to Carousel");
    case 2: return L("移动位置", "Move Position");
    case 3: return L("应用详情", "App Details");
    case 4: return L("卸载应用", "Uninstall App");
    default: return "";
    }
}

static void app_menu_perform(int i, long long now)
{
    int ai = g_app_menu_app;
    if (ai < 0 || ai >= g_app_n) { g_app_menu_open = 0; return; }
    switch (i) {
    case 0:
        g_app_menu_open = 0;
        home_activate(ai, now);
        break;
    case 1: {
        int at = car_index_of(ai);
        if (at >= 0) {
            carousel_remove(ai);
            toast_set(now, "%s", L("已移出滑动窗口", "Removed from carousel"));
        } else {
            carousel_ensure(ai);
            toast_set(now, "%s", L("已加入滑动窗口", "Added to carousel"));
        }
        apps_state_save();
        rebuild_drawer();
        break;
    }
    case 2:
        if (car_index_of(ai) < 0) {
            audio_play(SND_BLOCKED);
            toast_set(now, "%s", L("请先加入滑动窗口", "Add to carousel first"));
            break;
        }
        start_move_mode(ai, now);
        audio_play(SND_SELECT);
        break;
    case 3:
        g_app_menu_open = 0;
        open_info(INFO_APP, now);
        break;
    case 4: {
        AppEntry *a = &g_apps[ai];
        if (a->is_settings || a->term_mode || !a->path[0]) {
            audio_play(SND_BLOCKED);
            toast_set(now, "%s", L("内置应用不能卸载", "Built-in app cannot be uninstalled"));
            break;
        }
        snprintf(g_confirm_path, sizeof(g_confirm_path), "%s", a->path);
        snprintf(g_confirm_name, sizeof(g_confirm_name), "%s", cfg_lang ? a->name : (a->name_zh[0] ? a->name_zh : a->name));
        g_app_menu_open = 0;
        open_confirm(CA_APP_UNINSTALL);
        break;
    }
    }
}

/* ======================== status ======================== */
static void trim_eol(char *s)
{
    size_t n = strlen(s);
    while (n > 0 && (s[n - 1] == '\n' || s[n - 1] == '\r' || s[n - 1] == ' ' || s[n - 1] == '\t' ||
                     (unsigned char)s[n - 1] < 0x20)) s[--n] = 0;
}

static void device_info_refresh(void)
{
    if (g_sim) {
        snprintf(g_dev.model, sizeof(g_dev.model), "M5Stack Cardputer Zero");
        snprintf(g_dev.soc, sizeof(g_dev.soc), "Broadcom BCM2837");
        g_dev.mem_total_mb = 353;
        g_dev.mem_avail_mb = 167;
        snprintf(g_dev.os, sizeof(g_dev.os), "Debian 13 (trixie)");
        snprintf(g_dev.kernel, sizeof(g_dev.kernel), "6.18.39+rpt-rpi-v8");
        snprintf(g_dev.launcher, sizeof(g_dev.launcher), "Zero Launcher %s", ZERO_VERSION);
        return;
    }
    AboutInfo ai;
    sys_about_info(&ai);
    snprintf(g_dev.model, sizeof(g_dev.model), "M5Stack Cardputer Zero");
    snprintf(g_dev.soc, sizeof(g_dev.soc), "Broadcom BCM2837");
    snprintf(g_dev.kernel, sizeof(g_dev.kernel), "%s", ai.release[0] ? ai.release : "-");
    snprintf(g_dev.launcher, sizeof(g_dev.launcher), "Zero Launcher %s", ZERO_VERSION);
    g_dev.mem_total_mb = 0;
    g_dev.mem_avail_mb = 0;
    char buf[4096];
    if (sys_read_file("/proc/meminfo", buf, sizeof(buf)) >= 0) {
        char *p = strstr(buf, "MemTotal:");
        int kb = 0;
        if (p && sscanf(p, "MemTotal: %d kB", &kb) == 1) g_dev.mem_total_mb = kb / 1024;
        p = strstr(buf, "MemAvailable:");
        if (p && sscanf(p, "MemAvailable: %d kB", &kb) == 1) g_dev.mem_avail_mb = kb / 1024;
    }
    snprintf(g_dev.os, sizeof(g_dev.os), "Debian 13 (trixie)");
    if (sys_read_file("/etc/os-release", buf, sizeof(buf)) >= 0) {
        char name[64] = "", ver[32] = "", code[32] = "";
        char *save = NULL;
        for (char *line = strtok_r(buf, "\n", &save); line; line = strtok_r(NULL, "\n", &save)) {
            char *eq = strchr(line, '=');
            if (!eq) continue;
            *eq = 0;
            char *val = eq + 1;
            size_t vl = strlen(val);
            if (vl >= 2 && val[0] == '"' && val[vl - 1] == '"') { val[vl - 1] = 0; val++; }
            if (!strcmp(line, "NAME")) snprintf(name, sizeof(name), "%s", val);
            else if (!strcmp(line, "VERSION_ID")) snprintf(ver, sizeof(ver), "%s", val);
            else if (!strcmp(line, "VERSION_CODENAME")) snprintf(code, sizeof(code), "%s", val);
        }
        if (name[0]) {
            if (strstr(name, "Debian")) {
                if (code[0]) snprintf(g_dev.os, sizeof(g_dev.os), "Debian %s (%s)", ver[0] ? ver : "13", code);
                else snprintf(g_dev.os, sizeof(g_dev.os), "Debian %s", ver[0] ? ver : "13");
            } else if (ver[0]) snprintf(g_dev.os, sizeof(g_dev.os), "%s %s", name, ver);
            else snprintf(g_dev.os, sizeof(g_dev.os), "%s", name);
        }
    }
    if (sys_read_file("/proc/device-tree/compatible", buf, sizeof(buf)) >= 0) {
        if (strstr(buf, "bcm2837")) snprintf(g_dev.soc, sizeof(g_dev.soc), "Broadcom BCM2837");
    }
}

static void status_refresh_light(void)
{
    g_s.bat = sys_battery();
    g_s.wifi_en = sys_wifi_enabled();
    g_s.wlan_up = sys_wlan_link_up();
    g_s.wlan_carrier = sys_wlan_carrier();
    g_s.ext5v = sys_led_get("ext_5v_out");
    g_s.grove5v = sys_led_get("grove_5v_out");
    if (!g_locked) {
        int b = sys_brightness_get();
        if (b > 0) g_s.bright = b;
    }
    if (g_s.bright <= 0) g_s.bright = 100;
}

static void status_refresh_heavy(long long now, int force)
{
    if (!force && now - g_heavy_ts < 2500) return;
    g_heavy_ts = now;
    g_s.wifi_conn = sys_wifi_connected(g_s.ssid, sizeof(g_s.ssid));
    if (force) {
        g_s.vol = sys_volume_get();
        if (g_s.vol > 0) g_last_nonzero_vol = g_s.vol;
    }
    int bt_present = g_s.bt.present, bt_powered = g_s.bt.powered;
    sys_bt_quick(&bt_present, &bt_powered);
    int bt_changed = (bt_present != g_s.bt.present);
    g_s.bt.present = bt_present;
    g_s.bt.powered = bt_powered;
    if (force || (bt_present && (bt_changed || !g_s.bt.alias[0])))
        sys_bt_info(&g_s.bt);
    sys_time_status(&g_s.ntp, &g_s.synced, g_s.tz, sizeof(g_s.tz));
    g_s.rtc = sys_rtc_present();
    device_info_refresh();
    status_refresh_light();
}

static int bar_item_visible(int kind)
{
    for (int i = 0; i < QS_TOTAL; i++)
        if (cfg_bar_order[i] == kind) return cfg_bar_on[i] ? 1 : 0;
    return 0;
}

static void draw_qs_highlight(float cx, float cy, float r)
{
    if (!g_bar_focus) return;
    gfx_rrect(cx - r, cy - r * 0.85f, r * 2.0f, r * 1.7f, r * 0.55f, C_HL, 255);
    gfx_rrect_stroke(cx - r, cy - r * 0.85f, r * 2.0f, r * 1.7f, r * 0.55f, 1.0f, C_ACCENT, 220);
}

typedef struct {
    int kind;
    float S;
    float cx;
    float left, right;      /* full slot visual bounds incl battery text */
    float hl_left, hl_right;/* focused icon bounds */
    float text_right, tw;
} BarSlot;

static float bar_base_size(int kind)
{
    switch (kind) {
    case QS_BRIGHT: return 7.0f;
    case QS_VOL: return 6.8f;
    case QS_BT: return 7.0f;
    case QS_WIFI: return 7.4f;
    case QS_POWER: return 5.4f;
    case QS_BATT: return 7.2f;
    default: return 7.0f;
    }
}

static void bar_icon_bounds(int kind, float S, float *le, float *re)
{
    float lw = fmaxf(1.25f, S * 0.085f);
    switch (kind) {
    case QS_BRIGHT:
        *le = *re = 0.84f * S + lw * 0.5f + 0.30f;
        break;
    case QS_VOL:
        *le = 0.86f * S + 0.35f;
        *re = 0.70f * S + lw * 0.5f + 0.25f;
        break;
    case QS_BT:
        *le = *re = 0.50f * S + lw * 0.5f + 0.25f;
        break;
    case QS_WIFI:
        *le = *re = 0.669f * 0.92f * S + lw * 0.5f + 0.35f;
        break;
    case QS_POWER:
        *le = *re = 0.58f * S + lw * 0.5f + 0.25f;
        break;
    case QS_BATT:
        *le = 0.86f * S + lw * 0.5f + 0.25f;
        *re = 0.88f * S + 0.15f;
        break;
    default:
        *le = *re = 0.70f * S + lw * 0.5f + 0.25f;
        break;
    }
}

static void draw_bar_highlight(float x0, float x1, float cy)
{
    if (x1 - x0 < 10.0f) {
        float mid = (x0 + x1) * 0.5f;
        x0 = mid - 5.0f;
        x1 = mid + 5.0f;
    }
    float x = x0 - 0.6f, w = (x1 - x0) + 1.2f;
    float y = cy - 8.2f, h = 16.4f, r = 5.2f;
    gfx_rrect(x, y, w, h, r, C_HL, 255);
    gfx_rrect_stroke(x + 0.5f, y + 0.5f, w - 1.0f, h - 1.0f, r - 0.5f, 1.0f, C_ACCENT, 220);
}

static float bar_cluster_width(const BarSlot *slots, int n, float scale, float gap, float batt_tw)
{
    float total = 0.0f;
    for (int i = 0; i < n; i++) {
        float S = bar_base_size(slots[i].kind) * scale;
        float le, re;
        bar_icon_bounds(slots[i].kind, S, &le, &re);
        float w = le + re;
        if (slots[i].kind == QS_BATT) w += 2.5f + batt_tw;
        total += w;
        if (i > 0) total += gap;
    }
    return total;
}

static void draw_status_icons(long long now)
{
    (void)now;
    BatteryInfo *b = &g_s.bat;
    int pct = b->present ? b->pct : 100;
    uint16_t bcol = b->charging ? C_GREEN : (pct <= 15 ? C_RED : (pct <= 30 ? C_ORANGE : C_TEXT));
    char bp[16];
    snprintf(bp, sizeof(bp), "%d%%", pct);
    float batt_tw = (float)gfx_text_w(bp, UI_FS);

    BarSlot slots[QS_TOTAL];
    int n = 0;
    for (int oi = QS_TOTAL - 1; oi >= 0; oi--) {
        int id = cfg_bar_order[oi];
        if (!cfg_bar_on[oi] || id == QS_SETTINGS || id == QS_CLOCK) continue;
        slots[n].kind = id;
        n++;
    }
    if (n == 0) return;

    /* Keep the right cluster clear of the clock at every UI scale. */
    float min_left = 150.0f;
    if (bar_item_visible(QS_CLOCK)) {
        struct tm tm;
        sys_localtime(&tm);
        char clk[16];
        snprintf(clk, sizeof(clk), "%02d:%02d", tm.tm_hour, tm.tm_min);
        float cw = (float)gfx_text_w(clk, UI_FS);
        min_left = 165.0f + cw * 0.5f + 4.0f;
    }
    float max_width = 312.5f - min_left;
    if (max_width < 36.0f) max_width = 36.0f;

    float gap = 2.2f;
    while (gap > 1.6f && bar_cluster_width(slots, n, 1.0f, gap, batt_tw) > max_width)
        gap -= 0.1f;
    float scale = 1.0f;
    while (scale > 0.62f && bar_cluster_width(slots, n, scale, gap, batt_tw) > max_width)
        scale -= 0.02f;

    float cursor = 312.5f;
    for (int i = 0; i < n; i++) {
        BarSlot *sl = &slots[i];
        float S = bar_base_size(sl->kind) * scale;
        float le, re;
        bar_icon_bounds(sl->kind, S, &le, &re);
        sl->S = S;
        if (sl->kind == QS_BATT) {
            sl->tw = batt_tw;
            sl->text_right = cursor;
            float icon_right = cursor - batt_tw - 2.5f;
            sl->cx = icon_right - re;
            sl->left = sl->cx - le;
            sl->right = cursor;
            sl->hl_left = sl->cx - le;
            sl->hl_right = icon_right;
            cursor = sl->left - gap;
        } else {
            sl->tw = 0.0f;
            sl->text_right = 0.0f;
            sl->cx = cursor - re;
            sl->left = sl->cx - le;
            sl->right = cursor;
            sl->hl_left = sl->left;
            sl->hl_right = sl->right;
            cursor = sl->left - gap;
        }
    }

    /* Highlight is painted behind every glyph so it never covers neighbours. */
    for (int i = 0; i < n; i++) {
        const BarSlot *sl = &slots[i];
        if (g_bar_focus != sl->kind) continue;
        if (sl->kind == QS_BATT)
            draw_bar_highlight(sl->left - 0.4f, sl->right + 0.4f, 13.5f);
        else
            draw_bar_highlight(sl->hl_left, sl->hl_right, 13.5f);
    }

    for (int i = 0; i < n; i++) {
        const BarSlot *sl = &slots[i];
        float cx = sl->cx, S = sl->S;
        switch (sl->kind) {
        case QS_BRIGHT:
            gfx_icon(IC_BRIGHT, cx, 13.5f, S, C_TEXT, 255);
            break;
        case QS_VOL:
            if (g_s.vol > 0) gfx_icon(IC_SPEAKER, cx, 13.5f, S, C_TEXT, 255);
            else gfx_icon(IC_SPEAKER_MUTE, cx, 13.5f, S, C_DIMMER, 255);
            break;
        case QS_BT: {
            uint16_t btcol = (g_s.bt.present && g_s.bt.powered) ? C_TEXT : C_DIMMER;
            gfx_icon(IC_BLUETOOTH, cx, 13.5f, S, btcol, 255);
            break;
        }
        case QS_WIFI: {
            int connected = g_s.wifi_en && g_s.wlan_up && g_s.wlan_carrier;
            uint16_t wcol = connected ? C_TEXT : (g_s.wifi_en ? C_ORANGE : C_DIMMER);
            gfx_icon(IC_WIFI, cx, 14.1f, S, wcol, 255);
            if (!connected) {
                /* slash = off (grey) or enabled but not linked (orange) */
                gfx_line(cx - 0.44f * S, 14.1f - 0.50f * S,
                         cx + 0.44f * S, 14.1f + 0.50f * S, 1.45f, wcol, 255);
            } else {
                /* live green link dot */
                gfx_circle(cx + 0.46f * S, 14.1f + 0.44f * S, 1.45f, C_GREEN, 255);
            }
            break;
        }
        case QS_POWER:
            gfx_icon(IC_POWER, cx, 13.5f, S, C_TEXT, 255);
            break;
        case QS_BATT: {
            draw_text_cy((int)lroundf(sl->text_right), 13.5f, bp, UI_FS, bcol, 255, 2);
            gfx_icon(IC_BATTERY, cx, 13.5f, S, bcol, 255);
            float fillpct = pct / 100.0f;
            if (fillpct > 0.0f)
                gfx_rrect(cx - 0.72f * S, 13.5f - 0.3f * S, 1.28f * S * fillpct, 0.6f * S, 0.5f, bcol, 255);
            break;
        }
        }
    }
}

static void draw_topbar(const char *title, long long now)
{
    gfx_rrect(4, 3, 312, 21, 10, C_BAR, 255);
    gfx_rrect_stroke(4.5f, 3.5f, 311.0f, 20.0f, 9.5f, 1.0f, C_BAR_EDGE, 170);
    int tx = 13;
    const float tcy = 13.5f;
    int clock_vis = bar_item_visible(QS_CLOCK);
    float clock_half = 0.0f;
    if (clock_vis) {
        struct tm tm;
        sys_localtime(&tm);
        char clk[16];
        snprintf(clk, sizeof(clk), "%02d:%02d", tm.tm_hour, tm.tm_min);
        clock_half = (float)gfx_text_w(clk, UI_FS) * 0.5f;
    }
    if (bar_item_visible(QS_SETTINGS)) {
        const char *brand = brand_name();
        float brand_w = (float)gfx_text_w(brand, UI_FS);
        if (g_bar_focus == QS_SETTINGS) {
            gfx_rrect(5.5f, 4.5f, brand_w + 15.0f, 18.0f, 7.0f, C_HL, 255);
            gfx_rrect_stroke(5.5f, 4.5f, brand_w + 15.0f, 18.0f, 7.0f, 1.0f, C_ACCENT, 235);
        }
        draw_text_cy(tx, tcy, brand, UI_FS, C_YELLOW, 255, 0);
        tx += gfx_text_w(brand, UI_FS);
        if (title && *title) {
            draw_text_cy(tx, tcy, "/", UI_FS, C_DIMMER, 255, 0);
            tx += gfx_text_w("/", UI_FS) + 2;
            int maxw = (clock_vis ? (int)(165.0f - clock_half - 4.0f) : 147) - tx;
            if (maxw < 24) maxw = 24;
            draw_text_fit_cy(tx, tcy, title, UI_FS, (float)maxw, C_DIM, 255, 0);
        }
    } else if (title && *title) {
        draw_text_fit_cy(tx, tcy, title, UI_FS, 136.0f, C_DIM, 255, 0);
    }
    if (bar_item_visible(QS_CLOCK)) {
        if (g_bar_focus == QS_CLOCK) draw_qs_highlight(165.0f, 13.5f, 26.0f);
        struct tm tm;
        sys_localtime(&tm);
        char clk[16];
        snprintf(clk, sizeof(clk), "%02d:%02d", tm.tm_hour, tm.tm_min);
        draw_text_cy(165, tcy, clk, UI_FS, C_TEXT, 255, 1);
    }
    draw_status_icons(now);
}

static void draw_bg(void)
{
    gfx_gradient(C_BG, C_BG_BOT);
}

/* ======================== home ======================== */
/* Critically-underdamped spring gives the icon rail a subtle elastic overshoot. */
static void car_eval(long long now)
{
    if (!g_car_anim) return;
    if (g_car_last == 0) g_car_last = now;
    float dt = (float)(now - g_car_last) / 1000.0f;
    g_car_last = now;
    if (dt < 0) dt = 0;
    if (dt > 0.05f) dt = 0.05f;
    float target = (float)g_home_target;
    int guard = 0;
    while (dt > 0.0001f && guard++ < 8) {
        float step = dt > 0.008f ? 0.008f : dt;
        dt -= step;
        float acc = 150.0f * (target - g_car_pos) - 11.8f * g_car_vel;
        g_car_vel += acc * step;
        g_car_pos += g_car_vel * step;
    }
    if (fabsf(target - g_car_pos) < 0.002f && fabsf(g_car_vel) < 0.02f) {
        g_car_pos = target;
        g_car_vel = 0;
        g_car_anim = 0;
    }
}

static void car_move(int dir, long long now)
{
    if (g_car_n <= 1) return;
    car_eval(now);
    g_home_target += dir;
    g_car_vel += (float)dir * 4.8f;
    g_car_t0 = now;
    g_car_last = now;
    g_car_anim = 1;
    int n = g_car_n;
    g_home_sel = ((g_home_target % n) + n) % n;
}

static void car_advance(float *pos, int dir)
{
    (void)pos; (void)dir;
}

/* ======================== quick settings / drawer drawing ======================== */
static void draw_kv_cy(float x, float cy, const char *label, const char *value, float lpx, float vpx, float maxw);
static void home_overlay_reset(void)
{
    if (g_move_mode) cancel_move_mode();
    g_move_mode = 0;
    g_move_app = -1;
    g_lp_state = 0;
    g_lp_code = 0;
    g_lp_app = -1;
    g_lp_surface = 0;
    g_lp_t0 = 0;
    g_lp_ui_next = 0;
    g_drawer_open = 0;
    g_drawer_sel = 0;
    g_bar_focus = 0;
    g_quick_kind = 0;
    g_quick_row = 0;
    g_quick_closing = 0;
    g_quick_anim = 0.0f;
    g_drawer_anim = 0.0f;
    g_app_menu_open = 0;
    g_app_menu_app = -1;
    g_bar_edit_open = 0;
    g_bar_edit_sel = 0;
    g_held_key = 0;
    g_held_count = 0;
    g_car_hold_dir = 0;
    g_car_hold_code = 0;
    g_car_hold_next = 0;
    g_lock_hold_active = 0;
    g_lock_hold_code = 0;
    g_lock_hold_t0 = 0;
    g_help_open = 0;
    g_osd_kind = 0;
    g_osd_until = 0;
}

static int qs_index(int kind)
{
    for (int i = 0; i < QS_TOTAL; i++) if (cfg_bar_order[i] == kind) return i;
    return 0;
}

static int qs_cycle(int kind, int dir)
{
    int idx = qs_index(kind);
    for (int step = 0; step < QS_TOTAL; step++) {
        idx = (idx + dir + QS_TOTAL) % QS_TOTAL;
        if (cfg_bar_on[idx]) return cfg_bar_order[idx];
    }
    return kind;
}

static const char *qs_name(int kind)
{
    switch (kind) {
    case QS_SETTINGS: return L("设置", "Settings");
    case QS_BRIGHT: return L("亮度", "Brightness");
    case QS_VOL: return L("音量", "Volume");
    case QS_BT: return L("蓝牙", "Bluetooth");
    case QS_WIFI: return "Wi-Fi";
    case QS_BATT: return L("电池", "Battery");
    case QS_POWER: return L("电源", "Power");
    case QS_CLOCK: return L("时钟与日历", "Clock & Calendar");
    }
    return "";
}

static void qs_value_label(int kind, char *out, size_t n)
{
    out[0] = 0;
    switch (kind) {
    case QS_SETTINGS:
        snprintf(out, n, "%s", L("设置", "Settings"));
        break;
    case QS_BRIGHT:
        snprintf(out, n, L("亮度 %d%%", "Bri %d%%"), g_s.bright);
        break;
    case QS_VOL:
        snprintf(out, n, L("音量 %d%%", "Vol %d%%"), g_s.vol);
        break;
    case QS_BT:
        if (!g_s.bt.present) snprintf(out, n, "%s", L("无蓝牙", "No BT"));
        else if (g_s.bt.powered) {
            if (g_s.bt.alias[0]) snprintf(out, n, "%.40s", g_s.bt.alias);
            else snprintf(out, n, "%s", L("蓝牙 开", "BT On"));
        } else snprintf(out, n, "%s", L("蓝牙 关", "BT Off"));
        break;
    case QS_WIFI:
        if (!g_s.wifi_en) snprintf(out, n, "Wi-Fi %s", L("关", "Off"));
        else if (g_s.wlan_up && g_s.wlan_carrier) {
            if (g_s.wifi_conn && g_s.ssid[0]) snprintf(out, n, "%.46s", g_s.ssid);
            else snprintf(out, n, "%s", L("Wi-Fi 已连接", "Wi-Fi connected"));
        } else snprintf(out, n, "%s", L("Wi-Fi 未连接", "Wi-Fi disconnected"));
        break;
    case QS_BATT:
        snprintf(out, n, L("电池 %d%%", "Bat %d%%"), g_s.bat.present ? g_s.bat.pct : 0);
        break;
    case QS_POWER:
        snprintf(out, n, "%s", L("电源", "Power"));
        break;
    case QS_CLOCK:
        snprintf(out, n, "%s", L("时钟", "Clock"));
        break;
    }
}

static void draw_qs_toggle(float x, float cy, int on)
{
    float w = 24.0f, h = 13.0f;
    float y = cy - h * 0.5f;
    gfx_rrect(x, y, w, h, h * 0.5f, on ? C_ACCENT : RGB565(38, 54, 80), 255);
    float kr = h * 0.5f - 1.8f;
    float kx = on ? (x + w - h * 0.5f) : (x + h * 0.5f);
    gfx_circle(kx, cy, kr, C_TEXT, 255);
}

static void draw_quick_row_bg(float x, float w, float ry, float rh, int sel)
{
    if (!sel) return;
    gfx_rrect(x + 8.0f, ry, w - 16.0f, rh - 1.2f, 6.8f, C_HL, 255);
    gfx_rrect_stroke(x + 8.0f, ry, w - 16.0f, rh - 1.2f, 6.8f, 1.0f, C_HL_EDGE, 210);
    gfx_rrect(x + 12.0f, ry + (rh - 1.2f) * 0.5f - 6.0f, 2.4f, 12.0f, 1.2f, C_ACCENT, 255);
}

static void draw_qs_slider(int kind)
{
    gfx_rrect(38, 45, 244, 80, 11, C_CARD, 255);
    gfx_rrect_stroke(38.5f, 45.5f, 243.0f, 79.0f, 10.5f, 1.2f, C_HL_EDGE, 230);
    int isvol = (kind == QS_VOL);
    int v = isvol ? g_s.vol : g_s.bright;
    if (v < 0) v = 0;
    if (v > 100) v = 100;
    uint16_t accent = isvol ? C_ACCENT : C_YELLOW;
    uint16_t ic = isvol ? (v <= 0 ? IC_SPEAKER_MUTE : IC_SPEAKER) : IC_BRIGHT;
    gfx_icon(ic, 60.0f, 63.0f, 9.4f, accent, 255);
    draw_text_cy(76, 63.0f, qs_name(kind), UI_FS, C_TEXT, 255, 0);
    char val[16];
    snprintf(val, sizeof(val), "%d%%", v);
    draw_text_cy(266, 63.0f, val, UI_FS, accent, 255, 2);
    float sx0 = 58.0f, sx1 = 264.0f, sy = 85.0f;
    gfx_rrect(sx0, sy - 2.5f, sx1 - sx0, 5.0f, 2.5f, C_FAINT, 255);
    float fill = (sx1 - sx0) * (float)v / 100.0f;
    if (fill > 0.6f) gfx_rrect(sx0, sy - 2.5f, fill, 5.0f, 2.5f, accent, 255);
    float kx = sx0 + fill;
    gfx_circle(kx, sy, 5.6f, C_TEXT, 255);
    gfx_circle(kx, sy, 2.8f, accent, 255);
    gfx_icon(IC_ARROW_LEFT, 138.0f, 106.0f, 4.6f, C_DIMMER, 255);
    draw_text_cy(160, 106.0f, L("调整", "Adjust"), UI_FS, C_DIMMER, 255, 1);
    gfx_icon(IC_ARROW_RIGHT, 182.0f, 106.0f, 4.6f, C_DIMMER, 255);
}

static void draw_qs_wifi(void)
{
    gfx_rrect(36, 28, 248, 109, 11, C_CARD, 255);
    gfx_rrect_stroke(36.5f, 28.5f, 247.0f, 108.0f, 10.5f, 1.2f, C_HL_EDGE, 230);
    gfx_icon(IC_WIFI, 52.0f, 40.0f, 8.4f, g_s.wifi_en ? C_ACCENT : C_DIMMER, 255);
    draw_text_cy(65, 40.0f, "Wi-Fi", UI_FS, C_TEXT, 255, 0);
    char st[96];
    if (!g_s.wifi_en) snprintf(st, sizeof(st), "%s", L("已关闭", "Off"));
    else if (g_s.wifi_conn && g_s.ssid[0]) snprintf(st, sizeof(st), "%s · %.40s", L("已连接", "Connected"), g_s.ssid);
    else if (g_s.wlan_up) snprintf(st, sizeof(st), "%s", L("链路已启用，未关联", "Link up, not associated"));
    else snprintf(st, sizeof(st), "%s", L("未连接", "Not connected"));
    draw_text_fit_cy(52, 54.0f, st, UI_FS, 220.0f, g_s.wifi_conn ? C_GREEN : C_DIM, 255, 0);
    float ry = 66.0f, rh = 28.5f;
    for (int i = 0; i < 2; i++) {
        float y = ry + i * rh;
        int sel = (g_quick_row == i);
        draw_quick_row_bg(36, 248, y, rh, sel);
        float cy = y + (rh - 1.2f) * 0.5f;
        if (i == 0) {
            draw_text_cy(52, cy, L("Wi-Fi 开关", "Wi-Fi Power"), UI_FS, sel ? C_TEXT : C_DIM, 255, 0);
            draw_qs_toggle(246, cy, g_s.wifi_en);
        } else {
            draw_text_cy(52, cy, L("连接网络", "Networks"), UI_FS, sel ? C_TEXT : C_DIM, 255, 0);
            gfx_icon(IC_ARROW_RIGHT, 261.0f, cy, 4.8f, sel ? C_ACCENT : C_DIM, 255);
        }
    }
}

static void draw_qs_bt(void)
{
    gfx_rrect(36, 27, 248, 112, 11, C_CARD, 255);
    gfx_rrect_stroke(36.5f, 27.5f, 247.0f, 111.0f, 10.5f, 1.2f, C_HL_EDGE, 230);
    gfx_icon(IC_BLUETOOTH, 52.0f, 38.0f, 8.2f, (g_s.bt.present && g_s.bt.powered) ? C_ACCENT : C_DIMMER, 255);
    draw_text_cy(65, 38.0f, L("蓝牙", "Bluetooth"), UI_FS, C_TEXT, 255, 0);
    char st[96];
    if (!g_s.bt.present) snprintf(st, sizeof(st), "%s", L("未检测到蓝牙适配器", "No Bluetooth adapter"));
    else if (g_s.bt.powered) {
        if (g_s.bt.alias[0]) snprintf(st, sizeof(st), "%s · %.38s", L("已开启", "On"), g_s.bt.alias);
        else snprintf(st, sizeof(st), "%s", L("已开启", "On"));
    } else snprintf(st, sizeof(st), "%s", L("已关闭", "Off"));
    draw_text_fit_cy(52, 51.0f, st, UI_FS, 220.0f, g_s.bt.powered ? C_GREEN : C_DIM, 255, 0);
    float ry = 58.0f, rh = 25.0f;
    static const char *zh_rows[3] = { "电源开关", "已配对设备", "扫描设备" };
    static const char *en_rows[3] = { "Power", "Paired Devices", "Scan Devices" };
    for (int i = 0; i < 3; i++) {
        float y = ry + i * rh;
        int sel = (g_quick_row == i);
        draw_quick_row_bg(36, 248, y, rh, sel);
        float cy = y + (rh - 1.2f) * 0.5f;
        draw_text_cy(52, cy, cfg_lang ? en_rows[i] : zh_rows[i], UI_FS, sel ? C_TEXT : C_DIM, 255, 0);
        if (i == 0) draw_qs_toggle(246, cy, g_s.bt.present && g_s.bt.powered);
        else gfx_icon(IC_ARROW_RIGHT, 261.0f, cy, 4.6f, sel ? C_ACCENT : C_DIM, 255);
    }
}

static void draw_qs_battery(void)
{
    gfx_rrect(36, 29, 248, 107, 11, C_CARD, 255);
    gfx_rrect_stroke(36.5f, 29.5f, 247.0f, 106.0f, 10.5f, 1.2f, C_HL_EDGE, 230);
    gfx_icon(IC_BATTERY, 52.0f, 40.0f, 8.8f, g_s.bat.charging ? C_GREEN : C_YELLOW, 255);
    draw_text_cy(65, 40.0f, L("电池", "Battery"), UI_FS, C_TEXT, 255, 0);
    if (!g_s.bat.present) {
        draw_text_cy(160, 86.0f, L("未检测到电池", "No battery detected"), UI_FS, C_DIM, 255, 1);
        return;
    }
    BatteryInfo *b = &g_s.bat;
    char pct[16];
    snprintf(pct, sizeof(pct), "%d%%", b->pct);
    draw_text_cy(270, 40.0f, pct, UI_FS, b->charging ? C_GREEN : C_YELLOW, 255, 2);
    float bx = 50.0f, bw = 220.0f, by = 51.0f;
    gfx_rrect(bx, by, bw, 6.5f, 3.2f, C_FAINT, 255);
    float fill = bw * clampi(b->pct, 0, 100) / 100.0f;
    if (fill > 1.0f) gfx_rrect(bx, by, fill, 6.5f, 3.2f, b->charging ? C_GREEN : C_YELLOW, 255);
    char status[64];
    if (b->charging) snprintf(status, sizeof(status), "%s", L("充电中", "Charging"));
    else if (b->full) snprintf(status, sizeof(status), "%s", L("已充满", "Full"));
    else snprintf(status, sizeof(status), "%s", L("放电中", "Discharging"));
    char volt[32], cur[32], temp[32];
    snprintf(volt, sizeof(volt), "%d.%02d V", b->voltage_mv / 1000, (b->voltage_mv % 1000) / 10);
    snprintf(cur, sizeof(cur), "%d mA", b->current_ma);
    int tc = b->temp_c10 / 10, tf = abs(b->temp_c10 % 10);
    snprintf(temp, sizeof(temp), "%d.%d°C", tc, tf);
    const char *zh[4] = { "状态", "电压", "电流", "温度" };
    const char *en[4] = { "Status", "Voltage", "Current", "Temperature" };
    const char *vals[4] = { status, volt, cur, temp };
    for (int i = 0; i < 4; i++) {
        draw_kv_cy(50.0f, 67.5f + i * 16.0f, cfg_lang ? en[i] : zh[i], vals[i], UI_FS, UI_FS, 220.0f);
    }
}

static void draw_qs_power(long long now)
{
    (void)now;
    gfx_rrect(36, 33, 248, 101, 11, C_CARD, 255);
    gfx_rrect_stroke(36.5f, 33.5f, 247.0f, 100.0f, 10.5f, 1.2f, C_HL_EDGE, 230);
    gfx_icon(IC_POWER, 52.0f, 45.0f, 7.6f, C_ACCENT, 255);
    draw_text_cy(65, 45.0f, L("电源", "Power"), UI_FS, C_TEXT, 255, 0);
    static const char *zh_rows[3] = { "锁定屏幕", "重新启动", "关机" };
    static const char *en_rows[3] = { "Lock Screen", "Reboot", "Shutdown" };
    static const int icons[3] = { IC_LOCK, IC_REBOOT, IC_POWER };
    for (int i = 0; i < 3; i++) {
        float ry = 56.0f + i * 25.0f;
        int sel = (g_quick_row == i);
        draw_quick_row_bg(36, 248, ry, 24.0f, sel);
        float cy = ry + 11.4f;
        gfx_icon(icons[i], 52.0f, cy, 5.4f, sel ? C_ACCENT : C_DIM, 255);
        draw_text_cy(64, cy, cfg_lang ? en_rows[i] : zh_rows[i], UI_FS, sel ? C_TEXT : C_DIM, 255, 0);
        if (i == 2) gfx_icon(IC_ARROW_RIGHT, 263.0f, cy, 4.6f, sel ? C_RED : C_DIMMER, 255);
        else gfx_icon(IC_ARROW_RIGHT, 263.0f, cy, 4.6f, sel ? C_ACCENT : C_DIMMER, 255);
    }
}

static void draw_qs_clock(long long now)
{
    (void)now;
    gfx_rrect(30, 25, 260, 116, 11, C_CARD, 255);
    gfx_rrect_stroke(30.5f, 25.5f, 259.0f, 115.0f, 10.5f, 1.2f, C_HL_EDGE, 230);
    struct tm tm;
    sys_localtime(&tm);
    gfx_icon(IC_CLOCK, 48.0f, 38.0f, 7.6f, C_ACCENT, 255);
    draw_text_cy(61, 38.0f, L("时钟与日历", "Clock & Calendar"), UI_FS, C_TEXT, 255, 0);
    char big[16], date[80], lunar[128], term[96];
    snprintf(big, sizeof(big), "%02d:%02d", tm.tm_hour, tm.tm_min);
    static const char *zwk[] = { "日", "一", "二", "三", "四", "五", "六" };
    static const char *ewk[] = { "Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat" };
    if (cfg_lang)
        snprintf(date, sizeof(date), "%04d-%02d-%02d %s", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, ewk[tm.tm_wday % 7]);
    else
        snprintf(date, sizeof(date), "%04d-%02d-%02d 周%s", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, zwk[tm.tm_wday % 7]);
    draw_text_cy(160, 60.0f, big, 22.5f, C_TEXT, 255, 1);
    draw_text_cy(160, 82.0f, date, UI_FS, C_DIM, 255, 1);
    LunarDate ld; int has_lunar = 0;
    if (lunar_from_solar(tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, &ld) == 0) {
        has_lunar = 1;
        if (cfg_lang)
            snprintf(lunar, sizeof(lunar), "Lunar %s%s · %s", ld.leap ? "leap " : "", ld.month_name, ld.day_name);
        else
            snprintf(lunar, sizeof(lunar), "农历%s%s · %s%s年", ld.leap ? "闰" : "", ld.month_name, ld.ganzhi, ld.zodiac);
    } else {
        snprintf(lunar, sizeof(lunar), "%s", L("农历日期不可用", "Lunar date unavailable"));
    }
    draw_text_fit_cy(160, 99.0f, lunar, UI_FS, 236.0f, C_YELLOW, 255, 1);
    const char *st = solar_term_on(tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday);
    if (st) {
        if (cfg_lang) snprintf(term, sizeof(term), "Solar term: %s", st);
        else snprintf(term, sizeof(term), "节气：%s", st);
        draw_text_fit_cy(160, 115.0f, term, UI_FS, 236.0f, C_ACCENT, 255, 1);
    } else {
        if (has_lunar) draw_text_fit_cy(160, 115.0f, L("二十四节气 · 农历已同步", "24 Terms · Lunar Synced"), UI_FS, 236.0f, C_DIM, 255, 1);
    }
    draw_text_fit_cy(160, 131.0f, g_s.tz[0] ? g_s.tz : "Asia/Shanghai", UI_FS, 236.0f, C_DIMMER, 255, 1);
}

static void bar_edit_move(int dir)
{
    int i = g_bar_edit_sel;
    int j = i + dir;
    if (i < 0 || i >= QS_TOTAL || j < 0 || j >= QS_TOTAL) { audio_play(SND_BLOCKED); return; }
    int a = cfg_bar_order[i], b = cfg_bar_order[j];
    if (a == QS_SETTINGS || a == QS_CLOCK || b == QS_SETTINGS || b == QS_CLOCK) {
        audio_play(SND_BLOCKED);
        return;
    }
    cfg_bar_order[i] = b;
    cfg_bar_order[j] = a;
    int t = cfg_bar_on[i]; cfg_bar_on[i] = cfg_bar_on[j]; cfg_bar_on[j] = t;
    g_bar_edit_sel = j;
    cfg_save();
}

static void draw_bar_edit(void)
{
    gfx_blend_rect_rgb(0, 0, FB_W, FB_H, RGB565(2, 5, 11), 192);
    const float x = 18.0f, y = 1.0f, w = 284.0f, h = 167.0f;
    gfx_rrect(x, y, w, h, 12.0f, C_CARD, 255);
    gfx_rrect_stroke(x + 0.5f, y + 0.5f, w - 1.0f, h - 1.0f, 11.5f, 1.2f, C_ACCENT, 200);
    draw_text_fit_cy(x + 14.0f, 10.5f, L("顶栏图标与顺序", "Top Bar Icons & Order"), UI_FS, w - 28.0f, C_TEXT, 255, 0);
    gfx_line(x + 12.0f, 19.0f, x + w - 12.0f, 19.0f, 1.0f, C_CARD_EDGE, 180);
    const float rh = 16.0f;
    for (int i = 0; i < QS_TOTAL; i++) {
        int id = cfg_bar_order[i];
        int on = cfg_bar_on[i] ? 1 : 0;
        int sel = (i == g_bar_edit_sel);
        float ry = 20.0f + i * rh;
        float cy = ry + rh * 0.5f;
        if (sel) {
            gfx_rrect(x + 7.0f, ry, w - 14.0f, rh - 0.6f, 4.5f, C_HL, 255);
            gfx_rrect(x + 9.0f, cy - 5.0f, 2.4f, 10.0f, 1.2f, C_ACCENT, 255);
        }
        float bx = x + 15.0f, by = cy - 5.0f;
        uint16_t box = on ? C_ACCENT : C_DIMMER;
        gfx_rrect_stroke(bx, by, 10.0f, 10.0f, 2.6f, 1.2f, box, 255);
        if (on) gfx_rrect(bx + 2.5f, by + 2.5f, 5.0f, 5.0f, 1.3f, box, 255);
        const char *nm = qs_name(id);
        uint16_t lcol = on ? (sel ? C_TEXT : C_DIM) : C_DIMMER;
        draw_text_fit_cy((int)(x + 31.0f), cy, nm, UI_FS, 136.0f, lcol, 255, 0);
        int lw = gfx_text_w(nm, UI_FS);
        if ((id == QS_SETTINGS || id == QS_CLOCK) && x + 31.0f + lw + 5.0f < x + w - 48.0f)
            draw_text_cy((int)(x + 31.0f + lw + 5.0f), cy, L("固定", "Fixed"), UI_FS, C_DIMMER, 255, 0);
        draw_text_cy((int)(x + w - 12.0f), cy, on ? L("显示", "Shown") : L("隐藏", "Hidden"), UI_FS,
                     on ? C_ACCENT : C_DIMMER, 255, 2);
    }
    draw_text_fit_cy(x + w * 0.5f, 157.0f,
                     L("↑↓选择 · 空格显隐 · ←→移动 · Esc", "↑↓ Pick · Space · ←→ Move · Esc"),
                     UI_FS, w - 20.0f, C_DIM, 255, 1);
}

static void draw_app_icon(const GfxImage *im, float x, float y, float w, float h, uint8_t alpha)
{
    if (!im) return;
    if (cfg_icon_style == 1) gfx_image_draw_tinted(im, x, y, w, h, alpha, C_TEXT);
    else if (cfg_icon_style == 2) gfx_image_draw_tinted(im, x, y, w, h, alpha, C_ACCENT);
    else gfx_image_draw(im, x, y, w, h, alpha);
}

/* Drawer grid cell width (the highlighted tile is 55.2 px wide at 320 px).
 * Leave a tiny visual margin; text widths are measured with the current font
 * and UI scale so names that only just fit (for example "LoRa 1262" at the
 * default 120% Pixel Mono) stay still instead of needlessly scrolling. */
#define DRAWER_CELL_W   55.2f
#define DRAWER_LABEL_MAXW (DRAWER_CELL_W - 1.0f)
static int drawer_label_fits(const char *s)
{
    return (float)gfx_text_w(s, UI_FS) <= DRAWER_LABEL_MAXW + 0.5f;
}

static void draw_drawer_label(float cx, float cy, const char *s, uint16_t col, long long now, int selected)
{
    float tw = (float)gfx_text_w(s, UI_FS);
    if (!selected || drawer_label_fits(s)) {
        draw_text_fit_cy((int)cx, cy, s, UI_FS, DRAWER_LABEL_MAXW, col, 255, 1);
        return;
    }
    float left = cx - DRAWER_LABEL_MAXW * 0.5f;
    long long base = g_drawer_t0 ? g_drawer_t0 : now;
    float e = (float)(now - base) / 1000.0f;
    if (e < 0.0f) e = 0.0f;
    const float delay = 0.7f, speed = 28.0f, gap = 20.0f;
    float cycle = tw + gap;
    float off = 0.0f;
    if (e > delay) off = fmodf((e - delay) * speed, cycle);
    gfx_set_clip(left, cy - 9.0f, DRAWER_LABEL_MAXW, 18.0f);
    draw_text_cy((int)lroundf(left - off), cy, s, UI_FS, col, 255, 0);
    gfx_reset_clip();
}

static int drawer_marquee_active(void)
{
    int n = drawer_count();
    if (n <= 0) return 0;
    int sel = clampi(g_drawer_sel, 0, n - 1);
    int app = drawer_app_at(sel);
    if (app < 0) return 0;
    const AppEntry *a = &g_apps[app];
    return !drawer_label_fits(app_display_name(a));
}

static void draw_drawer_overlay(long long now)
{
    (void)now;
    float e = g_drawer_anim;
    if (e <= 0.01f) return;
    if (e > 1.0f) e = 1.0f;
    float oy = (1.0f - e) * 88.0f;
    uint8_t dim_a = (uint8_t)(155.0f * e);
    gfx_blend_rect_rgb(0, 26, FB_W, 118, RGB565(3, 6, 12), dim_a);
    gfx_rrect(4, 28 + oy, 312, 114, 9, C_CARD, 255);
    gfx_rrect_stroke(4.5f, 28.5f + oy, 311.0f, 113.0f, 8.5f, 1.2f, C_HL_EDGE, 230);
    int n = drawer_count();
    int per = 10;
    int pages = n > 0 ? (n + per - 1) / per : 0;
    int sel = n > 0 ? clampi(g_drawer_sel, 0, n - 1) : 0;
    int page = n > 0 ? sel / per : 0;
    if (page >= pages && pages > 0) page = pages - 1;
    char hdr[64];
    snprintf(hdr, sizeof(hdr), "%s", L("全部应用", "All Apps"));
    draw_text_fit_cy(16, 39.0f + oy, hdr, UI_FS, 232.0f, C_DIM, 255, 0);
    if (n > 0) {
        char pgbuf[24];
        snprintf(pgbuf, sizeof(pgbuf), "%d / %d", page + 1, pages);
        draw_text_cy(304, 39.0f + oy, pgbuf, UI_FS, C_DIMMER, 255, 2);
    }
    gfx_line(14, 46.0f + oy, 306, 46.0f + oy, 1.0f, C_CARD_EDGE, 170);
    if (n <= 0) {
        draw_text_fit_cy(160, 85.0f + oy, L("没有应用", "No apps"),
                         UI_FS, 260.0f, C_DIM, 255, 1);
        return;
    }
    int start = page * per;
    for (int i = 0; i < per; i++) {
        int idx = start + i;
        if (idx >= n) break;
        int row = i / 5, col = i % 5;
        float cx = 8.0f + col * 59.2f + 29.6f;
        float ry = 48.0f + row * 45.3f + oy;
        int is_sel = (idx == sel);
        float s = 55.2f;
        if (is_sel) {
            gfx_rrect(cx - s * 0.5f, ry, s, 43.0f, 7.0f, C_HL, 255);
            gfx_rrect_stroke(cx - s * 0.5f, ry, s, 43.0f, 7.0f, 1.2f, C_ACCENT, 220);
        }
        int app = drawer_app_at(idx);
        if (app < 0) continue;
        const AppEntry *a = &g_apps[app];
        const GfxImage *im = a->small ? a->small : a->big;
        float isz = 27.0f;
        if (im) draw_app_icon(im, cx - isz * 0.5f, ry + 3.0f, isz, isz, 255);
        else gfx_rrect(cx - 13.5f, ry + 3.0f, 27.0f, 27.0f, 5.0f, C_HL, 255);
        draw_drawer_label(cx, ry + 36.2f, app_display_name(a), is_sel ? C_TEXT : C_DIM, now, is_sel);
    }
}

static void draw_app_menu(long long now)
{
    (void)now;
    if (!g_app_menu_open || g_app_menu_app < 0 || g_app_menu_app >= g_app_n) return;
    gfx_blend_rect_rgb(0, 0, FB_W, FB_H, RGB565(3, 6, 12), 170);
    int n = app_menu_count();
    float x = 56, w = 208, h = 32.0f + (float)n * 18.0f, y = 22.0f;
    gfx_rrect(x, y, w, h, 11, C_CARD, 255);
    gfx_rrect_stroke(x + 0.5f, y + 0.5f, w - 1.0f, h - 1.0f, 10.5f, 1.2f, C_ACCENT, 230);
    draw_text_fit_cy(160, y + 15.0f, app_display_name(&g_apps[g_app_menu_app]), UI_FS, w - 24, C_TEXT, 255, 1);
    gfx_line(x + 10, y + 26.0f, x + w - 10, y + 26.0f, 1.0f, C_CARD_EDGE, 200);
    for (int i = 0; i < n; i++) {
        float ry = y + 29.0f + i * 18.0f;
        int sel = (i == g_app_menu_sel);
        if (sel) {
            gfx_rrect(x + 7, ry, w - 14, 16.4f, 5.0f, C_HL, 255);
            gfx_rrect_stroke(x + 7.5f, ry + 0.5f, w - 15, 15.4f, 4.5f, 1.0f, C_ACCENT, 220);
        }
        uint16_t col = !app_menu_enabled(i) ? C_DIMMER : (sel ? C_TEXT : C_DIM);
        draw_text_fit_cy(72, ry + 8.2f, app_menu_label(i), UI_FS, w - 34, col, 255, 0);
    }
    Hint lh[] = { { IC_ARROW_UP, "", "" }, { IC_ARROW_DOWN, "", L("选择", "Select") } };
    Hint rh[] = { { 0, "OK", L("确认", "Confirm") }, { 0, "Esc", L("返回", "Back") } };
    draw_bottom(lh, 2, rh, 2);
}

static void render_home(long long now)
{
    int n = g_car_n;
    draw_bg();
    const char *bar_title = NULL;
    char qbuf[128];
    if (g_move_mode) bar_title = L("移动位置", "Move");
    else if (g_drawer_open) bar_title = L("应用", "Apps");
    else if (g_bar_focus) {
        qs_value_label(g_bar_focus, qbuf, sizeof(qbuf));
        bar_title = qbuf;
    }
    draw_topbar(bar_title, now);
    if (g_bar_focus && !g_drawer_open)
        gfx_rrect_stroke(4.5f, 3.5f, 311.0f, 20.0f, 9.5f, 1.3f, C_ACCENT, 200);
    if (g_drawer_open || g_drawer_anim > 0.01f) {
        draw_drawer_overlay(now);
        if (g_app_menu_open) { draw_app_menu(now); return; }
        Hint dl[] = { { IC_ARROW_UP, "", "" }, { IC_ARROW_DOWN, "", L("选择", "Select") },
                      { 0, L("空格", "Space"), L("管理", "Edit") } };
        Hint dr[] = { { 0, "OK", L("打开", "Open") }, { 0, "Esc", L("关闭", "Close") } };
        draw_bottom(dl, 3, dr, 2);
        return;
    }
    if (g_quick_kind) {
        int qk = g_quick_kind;
        if (qk == QS_WIFI || qk == QS_BT || qk == QS_BATT || qk == QS_POWER || qk == QS_CLOCK) g_quick_row = clampi(g_quick_row, 0, 5);
        float a = g_quick_anim < 0.0f ? 0.0f : (g_quick_anim > 1.0f ? 1.0f : g_quick_anim);
        uint8_t dim = (uint8_t)(145.0f * a);
        gfx_blend_rect_rgb(0, 26, FB_W, 118, RGB565(3, 6, 12), dim);
        gfx_set_clip(0, 26, FB_W, 118.0f * a);
        if (qk == QS_BRIGHT || qk == QS_VOL) draw_qs_slider(qk);
        else if (qk == QS_WIFI) draw_qs_wifi();
        else if (qk == QS_BT) draw_qs_bt();
        else if (qk == QS_BATT) draw_qs_battery();
        else if (qk == QS_POWER) draw_qs_power(now);
        else if (qk == QS_CLOCK) draw_qs_clock(now);
        gfx_reset_clip();
        if (qk == QS_BRIGHT || qk == QS_VOL) {
            Hint ql[] = { { IC_ARROW_LEFT, "", "" }, { IC_ARROW_RIGHT, "", L("调整", "Adjust") } };
            Hint qr[] = { { 0, "OK", L("完成", "Done") }, { 0, "Esc", L("返回", "Back") } };
            draw_bottom(ql, 2, qr, 2);
        } else if (qk == QS_BATT) {
            Hint ql[] = { { IC_ARROW_UP, "", "" }, { IC_ARROW_DOWN, "", L("选择", "Select") } };
            Hint qr[] = { { 0, "OK", L("详情", "Info") }, { 0, "Esc", L("返回", "Back") } };
            draw_bottom(ql, 2, qr, 2);
        } else if (qk == QS_CLOCK) {
            Hint ql[] = { { 0, "", "" } };
            Hint qr[] = { { 0, "OK", L("时间设置", "Time Info") }, { 0, "Esc", L("返回", "Back") } };
            draw_bottom(ql, 0, qr, 2);
        } else {
            Hint ql[] = { { IC_ARROW_UP, "", "" }, { IC_ARROW_DOWN, "", L("选择", "Select") } };
            Hint qr[] = { { 0, "OK", L("确认", "Confirm") }, { 0, "Esc", L("返回", "Back") } };
            draw_bottom(ql, 2, qr, 2);
        }
        return;
    }
    car_eval(now);
    g_home_sel = n > 0 ? ((g_home_target % n) + n) % n : 0;
    /* order: draw farthest first */
    int order[MAX_APPS];
    float dist[MAX_APPS];
    int on = 0;
    for (int i = 0; i < n; i++) {
        /* Position is offset from the selected index: next app (i+1) sits
         * to the right, so increasing g_car_pos slides icons left. */
        float d = (float)i - g_car_pos;
        d -= roundf(d / (float)n) * (float)n;
        if (fabsf(d) < 2.5f) {
            order[on] = i;
            dist[on] = d;
            on++;
        }
    }
    for (int i = 0; i < on; i++)
        for (int j = i + 1; j < on; j++)
            if (fabsf(dist[j]) > fabsf(dist[i])) {
                int ti = order[i]; order[i] = order[j]; order[j] = ti;
                float td = dist[i]; dist[i] = dist[j]; dist[j] = td;
            }
    const float base_cy = 72.0f;
    const float spacing = 56.0f;
    const int bar_mode = (g_bar_focus != 0);
    for (int k = 0; k < on; k++) {
        int i = order[k];
        float d = dist[k];
        float ad = fabsf(d);
        /* RGSP-style rail: selected item lifts and enlarges while the
         * neighbours shrink and stay fully readable; at least 5 slots fit.
         * While focus is in the top bar no carousel app is selected/raised. */
        float sel_prox = 1.0f - fminf(1.0f, ad * 1.05f);
        if (sel_prox < 0.0f) sel_prox = 0.0f;
        float lift = bar_mode ? 0.0f : 13.0f * sel_prox;
        float scale = bar_mode ? 1.0f
                    : ((ad < 0.02f) ? 1.12f : (1.0f - fminf(ad, 1.7f) * 0.085f));
        float size = 54.0f * scale;
        float half = size * 0.5f;
        float cx = 160.0f + d * spacing;
        float cy = base_cy - lift;
        float rad = size * 0.27f;
        uint8_t alpha = (uint8_t)(255.0f * (1.0f - 0.11f * fminf(ad, 2.0f)));
        int selected = (!bar_mode && ad < 0.45f);
        if (selected) {
            /* soft drop shadow below the lifted tile */
            gfx_rrect(cx - half + 5.0f, cy + half - 1.0f, size - 10.0f, 11.0f, 5.5f, RGB565(2, 5, 11), 120);
        }
        if (!bar_mode && ad < 0.72f) {
            float gl = 1.0f - ad / 0.72f;
            for (int g = 0; g < 3; g++) {
                float ex = 1.4f + g * 1.8f;
                gfx_rrect_stroke(cx - half - ex, cy - half - ex, size + ex * 2, size + ex * 2,
                                 rad + ex, 1.4f, C_ACCENT, (uint8_t)((58 - g * 14) * gl));
            }
        }
        uint16_t fill = selected ? C_HL : C_CARD;
        uint16_t edge = selected ? C_HL_EDGE : C_CARD_EDGE;
        float lw = selected ? 2.1f : 1.5f;
        gfx_rrect(cx - half, cy - half, size, size, rad, fill, alpha);
        gfx_rrect_stroke(cx - half, cy - half, size, size, rad, lw, edge, alpha);
        if (selected) {
            gfx_rrect_stroke(cx - half + 2.0f, cy - half + 2.0f, size - 4.0f, size - 4.0f,
                             rad - 2.0f, 1.0f, C_ACCENT, 120);
        }
        float isz = size * 0.80f;
        const AppEntry *a = &g_apps[g_car_ids[i]];
        const GfxImage *im = (isz >= 38.0f) ? app_big_ensure(a) : a->small;
        if (!im) im = a->small;
        if (im) {
            if (g_move_mode) {
                float ang = 5.5f * sinf((float)now * 0.011f + (float)i * 1.7f);
                if (cfg_icon_style == 1)
                    gfx_image_draw_rotated_tinted(im, cx, cy, isz, isz, ang, alpha, C_TEXT, 1);
                else if (cfg_icon_style == 2)
                    gfx_image_draw_rotated_tinted(im, cx, cy, isz, isz, ang, alpha, C_ACCENT, 1);
                else
                    gfx_image_draw_rotated_tinted(im, cx, cy, isz, isz, ang, alpha, 0, 0);
            } else {
                draw_app_icon(im, cx - isz * 0.5f, cy - isz * 0.5f, isz, isz, alpha);
            }
        } else gfx_rrect(cx - isz * 0.5f + 3, cy - isz * 0.5f + 3, isz - 6, isz - 6, 6, C_HL, alpha);
    }
    /* label */
    if (n > 0 && !bar_mode) {
        const AppEntry *selapp = &g_apps[g_car_ids[g_home_sel]];
        const char *nm = app_display_name(selapp);
        draw_text_fit_cy(160, 115.0f, nm, UI_FS, 300.0f, C_TEXT, 255, 1);
    } else if (n == 0 && !bar_mode) {
        draw_text_cy(160, 64.0f, L("滑动窗口为空", "Carousel is empty"), UI_FS, C_DIM, 255, 1);
        draw_text_fit_cy(160, 86.0f, L("按 Down 开抽屉，空格添加应用", "Down: drawer · Space: add apps"), UI_FS, 292.0f, C_DIMMER, 255, 1);
    }
    /* dots */
    if (n > 1) {
        float sp = n > 22 ? 3.6f : (n > 14 ? 4.6f : 6.0f);
        float start = 160.0f - (n - 1) * sp * 0.5f;
        for (int i = 0; i < n; i++) {
            float x = start + i * sp;
            if (!bar_mode && i == g_home_sel) {
                gfx_rrect(x - 5.5f, 131.8f, 11.0f, 4.4f, 2.2f, C_YELLOW, 255);
            } else {
                gfx_circle(x, 134.0f, 1.6f, RGB565(58, 74, 100), 255);
            }
        }
    }
    if (g_move_mode) {
        Hint lh[] = { { IC_ARROW_LEFT, "", "" }, { IC_ARROW_RIGHT, "", L("移动", "Move") } };
        Hint rh[] = { { 0, "OK", L("放下", "Drop") }, { 0, "Del", L("删除", "Delete") }, { 0, "Esc", L("取消", "Cancel") } };
        draw_bottom(lh, 2, rh, 3);
        return;
    }
    if (g_bar_edit_open) { draw_bar_edit(); return; }
    if (g_app_menu_open) { draw_app_menu(now); return; }
    if (g_bar_focus) {
        Hint lh[] = { { IC_ARROW_LEFT, "", "" }, { IC_ARROW_RIGHT, "", L("选择", "Select") } };
        Hint rh[] = { { 0, "OK", L("快捷设置", "Quick") }, { 0, "Tab", L("首页", "Home") } };
        draw_bottom(lh, 2, rh, 2);
    } else {
        Hint lh[] = { { IC_ARROW_LEFT, "", "" }, { IC_ARROW_RIGHT, "", L("选择", "Select") },
                      { IC_ARROW_DOWN, "", L("抽屉", "Drawer") } };
        Hint rh[] = { { 0, L("空格", "Space"), L("管理", "Edit") }, { 0, "OK", L("打开", "Open") } };
        draw_bottom(lh, 3, rh, 2);
    }
}

/* ======================== value getters ======================== */
static int item_is_toggle(int id)
{
    switch (id) {
    case IT_WIFI_EN: case IT_ETH_EN: case IT_BT_POWER: case IT_BT_DISC:
    case IT_BT_NAMED: case IT_ADB:
    case IT_KB_EXT: case IT_EXT5V: case IT_GROVE5V: case IT_NTP: case IT_KEYSOUND:
    case IT_TAB_TOPBAR:
        return 1;
    default: return 0;
    }
}

static int item_toggle_get(int id)
{
    switch (id) {
    case IT_WIFI_EN: return g_s.wifi_en;
    case IT_ETH_EN: return cfg_eth_on;
    case IT_BT_POWER: return (g_s.bt.present && g_s.bt.powered);
    case IT_BT_DISC: return g_s.bt.discoverable;
    case IT_BT_NAMED: return cfg_bt_named_only;
    case IT_ADB: return g_adb.enabled;
    case IT_KB_EXT: return cfg_external_kb;
    case IT_EXT5V: return g_s.ext5v;
    case IT_GROVE5V: return g_s.grove5v;
    case IT_NTP: return g_s.ntp;
    case IT_KEYSOUND: return cfg_sound;
    case IT_TAB_TOPBAR: return cfg_tab_bar;
    }
    return 0;
}

static void item_toggle_set(int id, int on, long long now)
{
    switch (id) {
    case IT_WIFI_EN: {
        int rc = sys_wifi_set_enabled(on);
        if (rc != 0) toast_set(now, "%s", L("操作失败", "Operation failed"));
        if (!on) g_s.ssid[0] = 0;
        status_refresh_light();
        if (on) sys_wifi_rescan_async();
        break;
    }
    case IT_ETH_EN:
        sys_eth_set_enabled(on);
        break;
    case IT_BT_POWER: {
        sys_bt_set_powered(on);
        BtInfo bi;
        if (sys_bt_info(&bi) == 0) g_s.bt = bi;
        else { g_s.bt.powered = on; }
        if (on && !g_s.bt.powered)
            toast_set(now, "%s", L("无法开启蓝牙（可能被射频开关阻止）", "Cannot power on Bluetooth (rfkill blocked?)"));
        break;
    }
    case IT_KEYSOUND:
        cfg_sound = on ? 1 : 0;
        cfg_save();
        audio_set_enabled(cfg_sound);
        if (cfg_sound) audio_play(SND_SELECT);
        break;
    case IT_TAB_TOPBAR:
        cfg_tab_bar = on ? 1 : 0;
        cfg_save();
        break;
    case IT_BT_DISC: {
        sys_bt_set_discoverable(on);
        g_s.bt.discoverable = on;
        break;
    }
    case IT_BT_NAMED:
        cfg_bt_named_only = on ? 1 : 0;
        cfg_save();
        break;
    case IT_ADB: {
        g_busy = on ? L("正在开启 ADB…", "Enabling ADB…")
                    : L("正在关闭 ADB…", "Disabling ADB…");
        if (sys_present_cb) sys_present_cb();
        int rc = sys_adb_set(on);
        g_busy = NULL;
        if (rc == 0) {
            sys_adb_status(&g_adb);
            if (!g_adb.valid) { g_adb.valid = 1; g_adb.enabled = on; }
            toast_set(now, "%s", on ? L("ADB 已开启（可能需要重启）", "ADB enabled (reboot may be needed)")
                                    : L("ADB 已关闭", "ADB disabled"));
        } else {
            sys_adb_status(&g_adb);
            toast_set(now, "%s", L("ADB 设置失败（检查网络或 adbd）", "ADB change failed (network/adbd?)"));
        }
        break;
    }
    case IT_KB_EXT:
        cfg_external_kb = on ? 1 : 0;
        cfg_save();
        break;
    case IT_EXT5V:
        sys_led_set("ext_5v_out", on);
        g_s.ext5v = sys_led_get("ext_5v_out");
        break;
    case IT_GROVE5V:
        sys_led_set("grove_5v_out", on);
        g_s.grove5v = sys_led_get("grove_5v_out");
        break;
    case IT_NTP: {
        int rc = sys_ntp_set(on);
        if (rc != 0) toast_set(now, "%s", L("操作失败（需要权限）", "Failed (permission?)"));
        else g_s.ntp = on;
        break;
    }
    }
}

static const char *g_tz_list[] = { "Asia/Shanghai", "UTC", "Asia/Tokyo", "Asia/Singapore", "Europe/London", "Europe/Berlin", "America/New_York", "Australia/Sydney" };
#define TZ_COUNT ((int)(sizeof(g_tz_list) / sizeof(g_tz_list[0])))
static int item_choice_cur(int id)
{
    switch (id) {
    case IT_LOCKTIME: return cfg_lock_time;
    case IT_SCREENOFF: return cfg_screen_off_delay;
    case IT_FONT: return cfg_font;
    case IT_LANG: return cfg_lang;
    case IT_THEME: return cfg_theme;
    case IT_ICONSTYLE: return cfg_icon_style;
    case IT_TIME_TZ: {
        sys_timezone(g_s.tz, sizeof(g_s.tz));
        for (int i = 0; i < TZ_COUNT; i++) if (strcmp(g_tz_list[i], g_s.tz) == 0) return i;
        return 0;
    }
    }
    return 0;
}
static int item_choice_count(int id)
{
    if (id == IT_LANG) return 2;
    if (id == IT_FONT) return g_font_profile_count;
    if (id == IT_THEME) return 2;
    if (id == IT_ICONSTYLE) return 3;
    if (id == IT_TIME_TZ) return TZ_COUNT;
    if (id == IT_SCREENOFF) return 8;
    return 7;
}
static const char *item_choice_label(int id, int idx, int shortform)
{
    if (id == IT_LANG) return lang_opt(idx, shortform);
    if (id == IT_FONT) return font_opt(idx, shortform);
    if (id == IT_THEME) {
        static const char *zh[] = { "深色", "浅色" }, *en[] = { "Dark", "Light" };
        if (idx < 0 || idx > 1) idx = 0;
        return cfg_lang ? en[idx] : zh[idx];
    }
    if (id == IT_TIME_TZ) return (idx >= 0 && idx < TZ_COUNT) ? g_tz_list[idx] : "UTC";
    if (id == IT_SCREENOFF) return shortform ? screen_off_opt_short(idx) : screen_off_opt_long(idx);
    if (id == IT_ICONSTYLE) {
        static const char *zh[] = { "原版彩色", "单色线稿", "主题强调色" };
        static const char *en[] = { "Original Color", "Mono", "Accent" };
        if (idx < 0 || idx > 2) idx = 0;
        return cfg_lang ? en[idx] : zh[idx];
    }
    return shortform ? lock_opt_short(idx) : lock_opt_long(idx);
}
static void item_choice_set(int id, int idx, long long now)
{
    if (id == IT_TIME_TZ) {
        if (idx < 0 || idx >= TZ_COUNT) idx = 0;
        int rc = sys_timezone_set(g_tz_list[idx]);
        if (rc == 0) { snprintf(g_s.tz, sizeof(g_s.tz), "%s", g_tz_list[idx]); toast_set(now, L("时区已设为 %s", "Time zone: %s"), g_tz_list[idx]); }
        else toast_set(now, "%s", L("设置时区失败", "Failed to set time zone"));
        return;
    }
    if (id == IT_LOCKTIME) {
        cfg_lock_time = clampi(idx, 0, 6);
        cfg_save();
        g_last_activity = now;
    } else if (id == IT_SCREENOFF) {
        cfg_screen_off_delay = clampi(idx, 0, 7);
        cfg_save();
        g_last_activity = now;
        if (g_locked && !g_screen_off) g_lock_t0 = now;
    } else if (id == IT_FONT) {
        int old_font = cfg_font;
        cfg_font = clampi(idx, 0, g_font_profile_count - 1);
        /* Switching to another font applies its recommended scale once;
         * re-selecting the same font keeps the user's current scale. */
        if (cfg_font != old_font) cfg_scale = font_recommended_scale(cfg_font);
        cfg_save();
        apply_font_profile(cfg_font);
        apply_ui_scale();
    } else if (id == IT_LANG) {
        cfg_lang = clampi(idx, 0, 1);
        cfg_save();
    } else if (id == IT_THEME) {
        cfg_theme = clampi(idx, 0, 1);
        cfg_save();
        gfx_theme_set(cfg_theme);
    } else if (id == IT_ICONSTYLE) {
        cfg_icon_style = clampi(idx, 0, 2);
        cfg_save();
    }
}

/* ======================== info pages ======================== */
static void info_add(const char *fmt, ...)
{
    if (g_info_n >= 24) return;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(g_info[g_info_n], sizeof(g_info[0]), fmt, ap);
    va_end(ap);
    g_info_n++;
}

static void build_info(int kind)
{
    g_info_n = 0;
    if (kind == INFO_BATTERY) {
        BatteryInfo b = g_s.bat;
        if (!b.present) { info_add("%s", L("未检测到电池", "No battery detected")); return; }
        const char *st = b.charging ? L("充电中", "Charging") : (b.full ? L("已充满", "Full") : L("放电中", "Discharging"));
        if (cfg_lang) {
            info_add("Charge: %d%% (%s)", b.pct, st);
            info_add("Remaining: %d mAh", b.remain_mah);
            info_add("Full: %d mAh", b.full_mah);
            info_add("Voltage: %.3f V", b.voltage_mv / 1000.0);
            info_add("Current: %d mA", b.current_ma);
            info_add("Temperature: %.1f C", b.temp_c10 / 10.0);
            info_add("Status: %s", st);
            info_add("Design capacity: %d mAh", b.design_mah);
            info_add("Health: %d%%", b.health_pct);
            info_add("Power: %d mW", b.power_mw);
            info_add("Gauge: BQ27220");
            info_add("Battery: 3.7 V Li-ion (Zero)");
        } else {
            info_add("电量: %d%%（%s）", b.pct, st);
            info_add("剩余容量: %d mAh", b.remain_mah);
            info_add("满电容量: %d mAh", b.full_mah);
            info_add("电压: %.3f V", b.voltage_mv / 1000.0);
            info_add("电流: %d mA", b.current_ma);
            info_add("温度: %.1f °C", b.temp_c10 / 10.0);
            info_add("状态: %s", st);
            info_add("设计容量: %d mAh", b.design_mah);
            info_add("电池健康: %d%%", b.health_pct);
            info_add("实时功率: %d mW", b.power_mw);
            info_add("电量计: BQ27220");
            info_add("电池: 3.7V 锂离子电池");
        }
    } else if (kind == INFO_ETH) {
        info_add("%s: %s", L("当前设置", "Setting"), cfg_eth_on ? L("已启用", "Enabled") : L("已禁用", "Disabled"));
        char lines[8][96];
        int n = sys_eth_info(lines, 8);
        for (int i = 0; i < n; i++) info_add("%s", lines[i]);
        if (!cfg_lang) info_add("提示: 无线网络请在 Wi-Fi 菜单设置");
    } else if (kind == INFO_TIME) {
        struct tm tm;
        sys_localtime(&tm);
        static const char *wd_zh[] = { "日", "一", "二", "三", "四", "五", "六" };
        static const char *wd_en[] = { "Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat" };
        if (cfg_lang) {
            info_add("Local time: %04d-%02d-%02d %02d:%02d:%02d",
                     tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec);
            info_add("Date: %s, %s %d, %d", wd_en[tm.tm_wday], tm.tm_mon == 0 ? "Jan" : (tm.tm_mon == 1 ? "Feb" : (tm.tm_mon == 2 ? "Mar" : (tm.tm_mon == 3 ? "Apr" : (tm.tm_mon == 4 ? "May" : (tm.tm_mon == 5 ? "Jun" : (tm.tm_mon == 6 ? "Jul" : (tm.tm_mon == 7 ? "Aug" : (tm.tm_mon == 8 ? "Sep" : (tm.tm_mon == 9 ? "Oct" : (tm.tm_mon == 10 ? "Nov" : "Dec")))))))))), tm.tm_mday, tm.tm_year + 1900);
            info_add("Time zone: %s", g_s.tz[0] ? g_s.tz : "UTC");
            info_add("Network time: %s", g_s.ntp ? "On" : "Off");
            info_add("Clock synced: %s", g_s.synced ? "Yes" : "No");
            info_add("RTC: %s", g_s.rtc ? "Present (/dev/rtc0)" : "Not found");
            info_add("Note: RTC has no backup battery.");
        } else {
            info_add("本地时间: %04d-%02d-%02d %02d:%02d:%02d",
                     tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec);
            info_add("日期: %04d年%d月%d日 星期%s",
                     tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, wd_zh[tm.tm_wday]);
            info_add("时区: %s", g_s.tz[0] ? g_s.tz : "UTC");
            info_add("网络时间: %s", g_s.ntp ? "开" : "关");
            info_add("时间同步: %s", g_s.synced ? "是" : "否");
            info_add("RTC 时钟: %s", g_s.rtc ? "已检测到 (/dev/rtc0)" : "未检测到");
            info_add("提示: RTC 无备用电池，断网后时间可能不准。");
        }
    } else if (kind == INFO_STORAGE) {
        char used[32], total[32], avail[32], fs[32];
        sys_storage_info(used, sizeof(used), total, sizeof(total), avail, sizeof(avail), fs, sizeof(fs));
        double u = atof(used), t = atof(total);
        int pct = t > 0 ? (int)(u * 100.0 / t + 0.5) : 0;
        if (cfg_lang) {
            info_add("Filesystem: %s", fs);
            info_add("Used: %s", used);
            info_add("Total: %s", total);
            info_add("Available: %s", avail);
            info_add("Usage: %d%%", pct);
            info_add("Mount point: /");
            info_add("Note: rootfs expands on first boot.");
        } else {
            info_add("文件系统: %s", fs);
            info_add("已用: %s", used);
            info_add("总计: %s", total);
            info_add("可用: %s", avail);
            info_add("使用率: %d%%", pct);
            info_add("挂载点: /");
            info_add("提示: 首次开机时根分区自动扩展。");
        }
    } else if (kind == INFO_USER) {
        char user[64], host[128];
        sys_account_info(user, sizeof(user), host, sizeof(host));
        if (cfg_lang) {
            info_add("Username: %s", user);
            info_add("Hostname: %s", host);
            info_add("Launcher account UID: %d", (int)getuid());
            info_add("Change Username / Change Password are in this menu.");
            info_add("Rename migrates home, group, sudoers and autologin, then reboots.");
        } else {
            info_add("用户名: %s", user);
            info_add("主机名: %s", host);
            info_add("启动器账号 UID: %d", (int)getuid());
            info_add("修改用户名 / 修改密码 在本菜单中操作。");
            info_add("改名会迁移主目录、用户组、sudoers、自动登录后重启。");
        }
    } else if (kind == INFO_ADB) {
        AdbInfo a = g_adb;
        if (!a.valid) {
            info_add("%s", L("无法读取 ADB 状态（缺少权限或 helper）", "ADB status unavailable (permission/helper?)"));
        } else {
            if (cfg_lang) {
                info_add("ADB: %s", a.enabled ? "Enabled" : "Disabled");
                info_add("adbd: %s", a.active ? "Running" : "Stopped");
                info_add("USB mode: %s", a.peripheral ? "Peripheral (device)" : "Host");
                info_add("Authorized hosts: %d", a.auths);
                info_add("1. Slide left switch: OTG -> USB");
                info_add("2. Turn off USB hub & peripherals");
                info_add("3. Connect cable to top-right USB-C port");
                info_add("4. On PC: run adb devices");
                info_add("Note: enabling ADB reboots the device.");
            } else {
                info_add("ADB: %s", a.enabled ? "已开启" : "已关闭");
                info_add("adbd 服务: %s", a.active ? "运行中" : "已停止");
                info_add("USB 模式: %s", a.peripheral ? "设备 (peripheral)" : "主机 (host)");
                info_add("已授权主机: %d", a.auths);
                info_add("1. 左侧拨动开关：OTG → USB");
                info_add("2. 关闭 USB Hub 与外设供电");
                info_add("3. 连接右上角 USB-C 接口");
                info_add("4. 电脑执行 adb devices");
                info_add("提示: 开启 ADB 后设备会重启。");
            }
        }
    } else if (kind == INFO_APP) {
        if (g_app_menu_app >= 0 && g_app_menu_app < g_app_n) {
            AppEntry *a = &g_apps[g_app_menu_app];
            info_add("%s: %s", L("名称", "Name"), cfg_lang ? a->name : (a->name_zh[0] ? a->name_zh : a->name));
            info_add("%s: %s", L("标识", "Desktop"), a->file);
            info_add("%s: %s", L("启动命令", "Exec"), a->exec);
            info_add("%s: %s", L("类型", "Type"),
                     a->term_mode ? L("内置终端应用", "Built-in terminal app")
                                  : (a->is_settings ? L("系统设置", "Settings") : L("外部应用", "External app")));
            int in_car = car_index_of(g_app_menu_app) >= 0;
            info_add("%s: %s", L("滑动窗口", "Carousel"), in_car ? L("是", "Yes") : L("否", "No"));
            info_add("%s: %s", L("可卸载", "Removable"),
                     (a->is_settings || a->term_mode) ? L("否（内置）", "No (built-in)") : L("是", "Yes"));
        } else {
            info_add("%s", L("未选择应用", "No app selected"));
        }
    } else if (kind == INFO_DIAG) {
        info_add("%s", L("诊断信息已导出", "Diagnostics exported"));
        if (g_diag_path[0]) info_add("%s", g_diag_path);
        char boot[256];
        sys_boot_time(boot, sizeof(boot));
        char *nl = strchr(boot, '\n');
        if (nl) *nl = 0;
        if (boot[0]) info_add("%s", boot);
        info_add("%s: %s", L("时区", "Time zone"), g_s.tz[0] ? g_s.tz : "UTC");
        info_add("%s: %d%% (%d mAh)", L("电池", "Battery"), g_s.bat.pct, g_s.bat.remain_mah);
        info_add("%s: %d%%", L("电池健康", "Battery health"), g_s.bat.health_pct);
        info_add("%s", L("文件含启动时间/电量/配置/最近日志", "Includes boot, battery, config, recent log"));
        info_add("%s", L("可用 U 盘/SSH/scp 从设备取回", "Copy off with USB storage or scp"));
    } else if (kind == INFO_DEVICE) {
        /* rendered by render_device_info() */
    } else if (kind == INFO_ABOUT) {
        AboutInfo ai;
        sys_about_info(&ai);
        int up_m = ai.uptime_s / 60;
        if (cfg_lang) {
            info_add("Cardputer Zero Launcher");
            info_add("Version: %s (native C, direct framebuffer)", ZERO_VERSION);
            info_add("Device: %s", ai.hostname[0] ? ai.hostname : "M5StackZero");
            info_add("Kernel: %s %s", ai.sysname, ai.release);
            info_add("IP address: %s", ai.ip);
            info_add("Uptime: %d min %d s", up_m, ai.uptime_s % 60);
            info_add("UI: Chinese / English (switch in Settings)");
            info_add("License: MIT");
            info_add("Icons & font: Cardputer Zero official assets");
            info_add("PNG: stb_image (MIT/Public Domain)");
            info_add("Text: stb_truetype (MIT/Public Domain)");
        } else {
            info_add("Cardputer Zero 启动器");
            info_add("版本: %s（原生 C，直写帧缓冲）", ZERO_VERSION);
            info_add("设备: %s", ai.hostname[0] ? ai.hostname : "M5StackZero");
            info_add("内核: %s %s", ai.sysname, ai.release);
            info_add("IP 地址: %s", ai.ip);
            info_add("运行时间: %d 分 %d 秒", up_m, ai.uptime_s % 60);
            info_add("界面: 简体中文 / English（设置中切换）");
            info_add("许可: MIT");
            info_add("图标与字体: Cardputer Zero 官方资源");
            info_add("图像解码: stb_image (MIT/Public Domain)");
            info_add("文字渲染: stb_truetype (MIT/Public Domain)");
        }
    }
}

static const char *info_title(int kind)
{
    switch (kind) {
    case INFO_BATTERY: return L("电池信息", "Battery");
    case INFO_ETH: return L("以太网信息", "Ethernet");
    case INFO_TIME: return L("日期时间", "Date/Time");
    case INFO_STORAGE: return L("存储空间", "Storage");
    case INFO_ABOUT: return L("关于许可", "About");
    case INFO_DEVICE: return L("设备信息", "Device");
    case INFO_USER: return L("用户信息", "User");
    case INFO_ADB: return L("ADB 指南", "ADB Guide");
    case INFO_APP: return L("应用详情", "App Details");
    case INFO_DIAG: return L("诊断导出", "Diagnostics");
    }
    return L("信息", "Info");
}

/* ======================== page stack ======================== */
static Page *top(void) { return &g_st[g_sp - 1]; }
static void push_page(const Page *p)
{
    if (g_sp < 8) g_st[g_sp++] = *p;
}
static void pop_page(void)
{
    if (g_sp > 1) g_sp--;
}

static void open_cats(long long now)
{
    home_overlay_reset();
    status_refresh_heavy(now, 0);
    Page p;
    memset(&p, 0, sizeof(p));
    p.kind = PAGE_CATS;
    p.sel = 0; p.top = 0;
    push_page(&p);
}

static void open_items(int cat, long long now)
{
    if (cat == CAT_WIFI) status_refresh_heavy(now, 0);
    if (cat == CAT_BT) { BtInfo bi; if (sys_bt_info(&bi) == 0) g_s.bt = bi; }
    if (cat == CAT_DEV) sys_adb_status(&g_adb);
    if (cat == CAT_TIME) { g_s.ntp = sys_ntp_get(); sys_timezone(g_s.tz, sizeof(g_s.tz)); }
    status_refresh_light();
    Page p;
    memset(&p, 0, sizeof(p));
    p.kind = PAGE_ITEMS;
    p.cat = cat;
    p.sel = 0; p.top = 0;
    push_page(&p);
}

static void open_choice(int cat, int item_idx, long long now)
{
    (void)now;
    const ItemDef *it = &g_cat_items[cat].items[item_idx];
    Page p;
    memset(&p, 0, sizeof(p));
    p.kind = PAGE_CHOICE;
    p.cat = cat;
    p.item_idx = item_idx;
    p.sel = item_choice_cur(it->id);
    p.top = 0;
    push_page(&p);
}

static const char *brand_name(void) { return cfg_brand[0] ? cfg_brand : "ZERO"; }
#define BRAND_MAX_LEN 12
static int text_is_password_kind(int kind)
{
    return kind == TXT_WIFI_PASS || kind == TXT_HIDDEN_PASS ||
           kind == TXT_USER_PASS || kind == TXT_USER_PASS2 ||
           kind == TXT_LOCK_PASS || kind == TXT_LOCK_PASS2;
}
static int text_input_limit(void)
{
    if (g_text_kind == TXT_BRAND) return BRAND_MAX_LEN;
    if (g_text_kind == TXT_USER_NAME) return 32;
    return 63;
}
static int valid_username(const char *s)
{
    size_t n = s ? strlen(s) : 0;
    if (n < 1 || n > 32 || !(s[0] >= 'a' && s[0] <= 'z')) return 0;
    for (size_t i = 1; i < n; i++) {
        char c = s[i];
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-'))
            return 0;
    }
    return 1;
}
static void secure_zero(char *p, size_t n)
{
    volatile char *v = (volatile char *)p;
    while (n--) *v++ = 0;
}

static void open_text(int kind, const char *title, const char *label, const char *prefill, const char *hint, long long now)
{
    if (kind != TXT_USER_PASS2) secure_zero(g_pending_new_pass, sizeof(g_pending_new_pass));
    if (kind != TXT_LOCK_PASS2) secure_zero(g_pending_lock_pass, sizeof(g_pending_lock_pass));
    g_text_kind = kind;
    snprintf(g_text_title, sizeof(g_text_title), "%s", title);
    snprintf(g_text_label, sizeof(g_text_label), "%s", label);
    snprintf(g_text_hint, sizeof(g_text_hint), "%s", hint);
    int tlim = text_input_limit();
    snprintf(g_text_buf, sizeof(g_text_buf), "%.*s", tlim, prefill ? prefill : "");
    g_text_len = (int)strlen(g_text_buf);
    g_text_cursor = g_text_len;
    g_text_reveal = 0;
    g_text_blink = 1;
    g_text_blink_t = now;
    Page p;
    memset(&p, 0, sizeof(p));
    p.kind = PAGE_TEXT;
    push_page(&p);
}

static void storage_reload(void)
{
    g_storage_n = 0;
    char tmp[8][96];
    int n = sys_storage_list(tmp, 8);
    for (int i = 0; i < n && g_storage_n < 16; i++) snprintf(g_storage_lines[g_storage_n++], 96, "%s", tmp[i]);
    n = sys_usb_list(tmp, 8);
    for (int i = 0; i < n && g_storage_n < 16; i++) snprintf(g_storage_lines[g_storage_n++], 96, "%s", tmp[i]);
    if (g_storage_n == 0) snprintf(g_storage_lines[g_storage_n++], 96, "%s", L("未检测到存储设备", "No storage found"));
    if (g_storage_sel >= g_storage_n) g_storage_sel = g_storage_n - 1;
    if (g_storage_sel < 0) g_storage_sel = 0;
}

static void open_storage_page(long long now)
{
    (void)now;
    home_overlay_reset();
    storage_reload();
    g_storage_sel = 0;
    Page p;
    memset(&p, 0, sizeof(p));
    p.kind = PAGE_STORAGE;
    p.sel = 0; p.top = 0;
    push_page(&p);
}

static void open_diag(long long now)
{
    home_overlay_reset();
    char boot[256];
    sys_boot_time(boot, sizeof(boot));
    char *nl = strchr(boot, '\n');
    if (nl) *nl = 0;
    char extra[512];
    snprintf(extra, sizeof(extra), "boot: %s\n", boot);
    g_diag_path[0] = 0;
    int rc = sys_diag_export(g_diag_path, sizeof(g_diag_path), extra);
    if (rc != 0) g_diag_path[0] = 0;
    build_info(INFO_DIAG);
    Page p;
    memset(&p, 0, sizeof(p));
    p.kind = PAGE_INFO;
    p.info_kind = INFO_DIAG;
    p.sel = 0; p.top = 0;
    push_page(&p);
    (void)now;
}

static void open_info(int kind, long long now)
{
    int keep_app = g_app_menu_app;
    home_overlay_reset();
    if (kind == INFO_APP) g_app_menu_app = keep_app;
    if (kind == INFO_TIME) status_refresh_heavy(now, 1);
    else if (kind == INFO_BATTERY) status_refresh_light();
    else if (kind == INFO_ADB) sys_adb_status(&g_adb);
    build_info(kind);
    Page p;
    memset(&p, 0, sizeof(p));
    p.kind = PAGE_INFO;
    p.info_kind = kind;
    p.sel = 0; p.top = 0;
    push_page(&p);
}

static void open_term(int mode, long long now)
{
    home_overlay_reset();
    g_term_mode = mode;
    g_term_esc_t0 = 0;
    g_term_blink_t = now;
    g_term_cursor_on = 1;
    if (g_sim) {
        term_demo(&g_term, mode == 2);
        g_term_exited = 0;
    } else {
        term_init(&g_term);
        int rc = term_start(&g_term, mode == 2);
        g_term_exited = rc != 0;
    }
    Page p;
    memset(&p, 0, sizeof(p));
    p.kind = PAGE_TERM;
    p.top = mode;
    push_page(&p);
}


/* ======================== extra built-in apps ======================== */
static void ssh_set_status(int err, const char *zh, const char *en)
{
    g_ssh_status_err = err;
    snprintf(g_ssh_status, sizeof(g_ssh_status), "%s", cfg_lang ? en : zh);
}

static void ssh_profiles_path(char *out, size_t n)
{
    const char *home = getenv("HOME");
    if (!home || !*home) home = "/root";
    snprintf(out, n, "%s/.config/cardputer-zero/ssh_profiles.conf", home);
}

static void ssh_profiles_sync_to_cfg(void)
{
    if (g_ssh_prof_cur < 0 || g_ssh_prof_cur >= SSH_PROFILES) return;
    snprintf(cfg_ssh_host, sizeof(cfg_ssh_host), "%.127s", g_ssh_prof[g_ssh_prof_cur][0]);
    snprintf(cfg_ssh_port, sizeof(cfg_ssh_port), "%.15s", g_ssh_prof[g_ssh_prof_cur][1]);
    snprintf(cfg_ssh_user, sizeof(cfg_ssh_user), "%.127s", g_ssh_prof[g_ssh_prof_cur][2]);
    snprintf(cfg_ssh_key, sizeof(cfg_ssh_key), "%.255s", g_ssh_prof[g_ssh_prof_cur][3]);
}

static void ssh_profiles_save_file(void)
{
    char path[512];
    ssh_profiles_path(path, sizeof(path));
    FILE *f = fopen(path, "w");
    if (!f) return;
    for (int i = 0; i < g_ssh_prof_n; i++)
        fprintf(f, "%s|%s|%s|%s\n", g_ssh_prof[i][0], g_ssh_prof[i][1], g_ssh_prof[i][2], g_ssh_prof[i][3]);
    fclose(f);
}

static void ssh_profiles_load(void)
{
    memset(g_ssh_prof, 0, sizeof(g_ssh_prof));
    g_ssh_prof_n = 0; g_ssh_prof_cur = 0;
    char path[512];
    ssh_profiles_path(path, sizeof(path));
    FILE *f = fopen(path, "r");
    if (f) {
        char line[640];
        while (g_ssh_prof_n < SSH_PROFILES && fgets(line, sizeof(line), f)) {
            char *nl = strpbrk(line, "\r\n");
            if (nl) *nl = 0;
            if (!line[0]) continue;
            char *parts[4] = { line, NULL, NULL, NULL };
            for (int i = 1; i < 4; i++) {
                char *bar = strchr(parts[i - 1], '|');
                if (!bar) break;
                *bar = 0; parts[i] = bar + 1;
            }
            for (int i = 0; i < 4; i++)
                if (parts[i]) snprintf(g_ssh_prof[g_ssh_prof_n][i], 128, "%s", parts[i]);
            g_ssh_prof_n++;
        }
        fclose(f);
    }
    if (g_ssh_prof_n == 0) {
        snprintf(g_ssh_prof[0][0], 128, "%s", cfg_ssh_host[0] ? cfg_ssh_host : "192.168.1.1");
        snprintf(g_ssh_prof[0][1], 128, "%s", cfg_ssh_port[0] ? cfg_ssh_port : "22");
        snprintf(g_ssh_prof[0][2], 128, "%s", cfg_ssh_user[0] ? cfg_ssh_user : "pi");
        snprintf(g_ssh_prof[0][3], 128, "%s", cfg_ssh_key);
        g_ssh_prof_n = 1;
    }
}

static int ssh_validate(void)
{
    const char *host = g_ssh_edit[0], *port = g_ssh_edit[1], *user = g_ssh_edit[2];
    if (!host[0]) { ssh_set_status(1, "主机不能为空", "Host is required"); return 0; }
    if (host[0] == '-' || strpbrk(host, " \t")) { ssh_set_status(1, "主机无效", "Invalid host"); return 0; }
    if (user[0] == '-' || strpbrk(user, " \t")) { ssh_set_status(1, "用户名无效", "Invalid user"); return 0; }
    const char *key = g_ssh_edit[3];
    if (key[0] == '-' || strpbrk(key, " \t")) { ssh_set_status(1, "密钥路径无效", "Invalid key path"); return 0; }
    if (port[0]) {
        long v = 0;
        for (const char *q = port; *q; q++) {
            if (!isdigit((unsigned char)*q)) { ssh_set_status(1, "端口需为 1-65535", "Port must be 1-65535"); return 0; }
            v = v * 10 + (*q - '0');
            if (v > 65535) { ssh_set_status(1, "端口需为 1-65535", "Port must be 1-65535"); return 0; }
        }
        if (v < 1) { ssh_set_status(1, "端口需为 1-65535", "Port must be 1-65535"); return 0; }
    }
    return 1;
}

static void ssh_persist_profile(void)
{
    if (g_ssh_prof_cur < 0 || g_ssh_prof_cur >= SSH_PROFILES) g_ssh_prof_cur = 0;
    for (int i = 0; i < 4; i++)
        snprintf(g_ssh_prof[g_ssh_prof_cur][i], 128, "%s", g_ssh_edit[i]);
    if (g_ssh_prof_cur >= g_ssh_prof_n) g_ssh_prof_n = g_ssh_prof_cur + 1;
    ssh_profiles_sync_to_cfg();
    cfg_save();
    ssh_profiles_save_file();
}

static void ssh_profile_switch(int dir)
{
    if (g_ssh_prof_n <= 0) return;
    g_ssh_prof_cur = (g_ssh_prof_cur + dir + g_ssh_prof_n) % g_ssh_prof_n;
    for (int i = 0; i < 4; i++) {
        snprintf(g_ssh_edit[i], sizeof(g_ssh_edit[i]), "%s", g_ssh_prof[g_ssh_prof_cur][i]);
        g_ssh_cursor[i] = (int)strlen(g_ssh_edit[i]);
    }
    ssh_profiles_sync_to_cfg();
    cfg_save();
}

static void open_ssh_terminal(long long now)
{
    g_term_mode = AK_SSH;
    g_term_esc_t0 = 0;
    g_term_blink_t = now;
    g_term_cursor_on = 1;
    if (g_sim) {
        term_init(&g_term);
        const char *demo = "ssh " "user@192.168.1.1\r\n"
                           "Welcome to the simulated SSH session.\r\n"
                           "user@host:~$ ";
        term_feed(&g_term, demo, strlen(demo));
        g_term_exited = 0;
    } else {
        term_init(&g_term);
        char opt1[64] = "StrictHostKeyChecking=no";
        char opt2[64] = "ConnectTimeout=20";
        char opt_o[4] = "-o";
        char portopt[4] = "-p";
        char target[300];
        if (g_ssh_edit[2][0])
            snprintf(target, sizeof(target), "%s@%s", g_ssh_edit[2], g_ssh_edit[0]);
        else
            snprintf(target, sizeof(target), "%s", g_ssh_edit[0]);
        char iopt[4] = "-i";
        char *argv[16];
        int ac = 0;
        argv[ac++] = "/usr/bin/ssh";
        argv[ac++] = opt_o;
        argv[ac++] = opt1;
        argv[ac++] = opt_o;
        argv[ac++] = opt2;
        if (g_ssh_edit[1][0] && strcmp(g_ssh_edit[1], "22") != 0) {
            argv[ac++] = portopt;
            argv[ac++] = g_ssh_edit[1];
        }
        if (g_ssh_edit[3][0]) {
            argv[ac++] = iopt;
            argv[ac++] = g_ssh_edit[3];
        }
        argv[ac++] = target;
        argv[ac] = NULL;
        int rc = term_start_argv(&g_term, argv);
        g_term_exited = rc != 0;
    }
    Page p;
    memset(&p, 0, sizeof(p));
    p.kind = PAGE_TERM;
    p.top = AK_SSH;
    push_page(&p);
}

static void ssh_cursor_clamp(int f)
{
    int n = (int)strlen(g_ssh_edit[f]);
    if (g_ssh_cursor[f] < 0) g_ssh_cursor[f] = 0;
    if (g_ssh_cursor[f] > n) g_ssh_cursor[f] = n;
}

static void ssh_cursor_left(int f)
{
    int *c = &g_ssh_cursor[f];
    if (*c > 0) {
        (*c)--;
        while (*c > 0 && ((unsigned char)g_ssh_edit[f][*c] & 0xC0) == 0x80) (*c)--;
    }
}

static void ssh_cursor_right(int f)
{
    int n = (int)strlen(g_ssh_edit[f]);
    int *c = &g_ssh_cursor[f];
    if (*c < n) {
        (*c)++;
        while (*c < n && ((unsigned char)g_ssh_edit[f][*c] & 0xC0) == 0x80) (*c)++;
    }
}

static void open_ssh_page(long long now)
{
    (void)now;
    home_overlay_reset();
    ssh_profiles_load();
    snprintf(g_ssh_edit[0], sizeof(g_ssh_edit[0]), "%s", cfg_ssh_host);
    snprintf(g_ssh_edit[1], sizeof(g_ssh_edit[1]), "%s", cfg_ssh_port);
    snprintf(g_ssh_edit[2], sizeof(g_ssh_edit[2]), "%s", cfg_ssh_user);
    snprintf(g_ssh_edit[3], sizeof(g_ssh_edit[3]), "%s", cfg_ssh_key);
    for (int i = 0; i < 4; i++) g_ssh_cursor[i] = (int)strlen(g_ssh_edit[i]);
    g_ssh_field = 0;
    g_ssh_help = 0;
    g_ssh_status[0] = 0;
    g_ssh_status_err = 0;
    Page p;
    memset(&p, 0, sizeof(p));
    p.kind = PAGE_SSH;
    p.sel = 0; p.top = 0;
    push_page(&p);
}

static void ip_refresh(Page *p)
{
    char keep[32] = "";
    if (g_ip_n > 0 && p && p->sel >= 0 && p->sel < g_ip_n)
        snprintf(keep, sizeof(keep), "%s", g_ip_if[p->sel].name);
    g_ip_n = sys_net_ifaces(g_ip_if, 16);
    if (g_ip_n <= 0) { g_ip_n = 0; if (p) { p->sel = 0; p->top = 0; } return; }
    int found = 0;
    if (keep[0]) {
        for (int i = 0; i < g_ip_n; i++) if (strcmp(g_ip_if[i].name, keep) == 0) { p->sel = i; found = 1; break; }
    }
    if (!found && p && p->sel >= g_ip_n) p->sel = g_ip_n - 1;
    if (p) {
        if (p->sel < 0) p->sel = 0;
        const int rows = 4;
        if (p->sel < p->top) p->top = p->sel;
        if (p->sel >= p->top + rows) p->top = p->sel - rows + 1;
        if (p->top > g_ip_n - rows) p->top = g_ip_n > rows ? g_ip_n - rows : 0;
        if (p->top < 0) p->top = 0;
    }
}

static void open_ipinfo(long long now)
{
    home_overlay_reset();
    g_ip_n = 0;
    g_ip_help = 0;
    Page p;
    memset(&p, 0, sizeof(p));
    p.kind = PAGE_IPINFO;
    p.sel = 0; p.top = 0;
    ip_refresh(&p);
    g_ip_next = now + 1000;
    push_page(&p);
}

static unsigned game_rand(unsigned *st)
{
    unsigned x = *st;
    x = (x * 1103515245u + 12345u) & 0x7fffffffu;
    *st = x;
    return x;
}

static void snake_place_food(void)
{
    for (int tries = 0; tries < 2000; tries++) {
        int x = (int)(game_rand(&g_snake.rng) % 40);
        int y = (int)(game_rand(&g_snake.rng) % 18);
        int hit = 0;
        for (int i = 0; i < g_snake.len; i++) if (g_snake.sx[i] == x && g_snake.sy[i] == y) { hit = 1; break; }
        if (!hit) { g_snake.foodx = x; g_snake.foody = y; return; }
    }
    for (int y = 0; y < 18; y++) for (int x = 0; x < 40; x++) {
        int hit = 0;
        for (int i = 0; i < g_snake.len; i++) if (g_snake.sx[i] == x && g_snake.sy[i] == y) { hit = 1; break; }
        if (!hit) { g_snake.foodx = x; g_snake.foody = y; return; }
    }
    g_snake.foodx = 0; g_snake.foody = 0;
}

static void snake_reset_state(int state)
{
    g_snake.len = 3;
    g_snake.sx[0] = 20; g_snake.sy[0] = 9;
    g_snake.sx[1] = 19; g_snake.sy[1] = 9;
    g_snake.sx[2] = 18; g_snake.sy[2] = 9;
    g_snake.dir = TDIR_RIGHT;
    g_snake.queued = TDIR_RIGHT;
    g_snake.score = 0;
    g_snake.state = state;
    snake_place_food();
}

static void open_snake(long long now)
{
    home_overlay_reset();
    memset(&g_snake, 0, sizeof(g_snake));
    g_snake.rng = 0x534E414Bu;
    snake_reset_state(SNAKE_READY);
    g_snake.next = now + 200;
    Page p;
    memset(&p, 0, sizeof(p));
    p.kind = PAGE_SNAKE;
    push_page(&p);
}

static void snake_record_score(void)
{
    if (g_snake.score > cfg_snake_hi) { cfg_snake_hi = g_snake.score; cfg_save(); }
}

static void snake_tick(long long now)
{
    g_snake.next = now + 200;
    if (g_snake.state != SNAKE_PLAY) return;
    int dir = g_snake.queued;
    if ((dir + 2) % 4 == g_snake.dir) dir = g_snake.dir;
    g_snake.dir = dir;
    static const int dx[4] = { 0, 1, 0, -1 };
    static const int dy[4] = { -1, 0, 1, 0 };
    int nx = g_snake.sx[0] + dx[dir];
    int ny = g_snake.sy[0] + dy[dir];
    if (nx < 0 || nx >= 40 || ny < 0 || ny >= 18) { g_snake.state = SNAKE_OVER; snake_record_score(); return; }
    int grow = (nx == g_snake.foodx && ny == g_snake.foody);
    int check = grow ? g_snake.len : g_snake.len - 1;
    for (int i = 0; i < check; i++) if (g_snake.sx[i] == nx && g_snake.sy[i] == ny) { g_snake.state = SNAKE_OVER; snake_record_score(); return; }
    if (grow && g_snake.len < 40 * 18) {
        for (int i = g_snake.len; i > 0; i--) {
            g_snake.sx[i] = g_snake.sx[i - 1];
            g_snake.sy[i] = g_snake.sy[i - 1];
        }
        g_snake.len++;
        g_snake.score += 10;
    } else if (g_snake.len > 0) {
        for (int i = g_snake.len - 1; i > 0; i--) {
            g_snake.sx[i] = g_snake.sx[i - 1];
            g_snake.sy[i] = g_snake.sy[i - 1];
        }
    }
    g_snake.sx[0] = nx; g_snake.sy[0] = ny;
    if (grow) {
        snake_place_food();
        if (g_snake.len >= 40 * 18) { g_snake.state = SNAKE_OVER; snake_record_score(); }
    }
}

static int tank_inside(int x, int y) { return x >= 0 && x < 18 && y >= 0 && y < 8; }

static int tank_enemy_at(int x, int y)
{
    for (int i = 0; i < 5; i++)
        if (g_tank.en[i].alive && g_tank.en[i].x == x && g_tank.en[i].y == y) return 1;
    return 0;
}

static int tank_spawn_bullet(int player, int x, int y, int dir)
{
    static const int dx[4] = { 0, 1, 0, -1 };
    static const int dy[4] = { -1, 0, 1, 0 };
    int nx = x + dx[dir], ny = y + dy[dir];
    if (!tank_inside(nx, ny)) return 0;
    for (int i = 0; i < 24; i++) {
        if (!g_tank.bl[i].alive) {
            g_tank.bl[i].x = nx; g_tank.bl[i].y = ny;
            g_tank.bl[i].dir = dir; g_tank.bl[i].player = player;
            g_tank.bl[i].alive = 1;
            return 1;
        }
    }
    return 0;
}

static void tank_reset_state(long long now)
{
    unsigned rng = g_tank.rng;
    int help = g_tank.help;
    memset(&g_tank, 0, sizeof(g_tank));
    g_tank.rng = rng;
    g_tank.help = help;
    g_tank.px = 9; g_tank.py = 7; g_tank.pdir = TDIR_UP; g_tank.palive = 1;
    for (int i = 0; i < 5; i++) {
        g_tank.en[i].x = 2 + 3 * i; g_tank.en[i].y = 0;
        g_tank.en[i].dir = TDIR_DOWN; g_tank.en[i].cooldown = i * 4;
        g_tank.en[i].alive = 1;
    }
    g_tank.next = now + 80;
}

static void open_tank(long long now)
{
    home_overlay_reset();
    memset(&g_tank, 0, sizeof(g_tank));
    g_tank.rng = 0xC0FFEEu;
    g_tank.help = 0;
    tank_reset_state(now);
    Page p;
    memset(&p, 0, sizeof(p));
    p.kind = PAGE_TANK;
    push_page(&p);
}

static void tank_move_player(int dir)
{
    static const int dx[4] = { 0, 1, 0, -1 };
    static const int dy[4] = { -1, 0, 1, 0 };
    if (g_tank.over || !g_tank.palive) return;
    g_tank.pdir = dir;
    int nx = g_tank.px + dx[dir], ny = g_tank.py + dy[dir];
    if (!tank_inside(nx, ny) || tank_enemy_at(nx, ny)) return;
    g_tank.px = nx; g_tank.py = ny;
}

static void tank_player_fire(void)
{
    if (g_tank.over || !g_tank.palive || g_tank.pcd > 0) return;
    if (tank_spawn_bullet(1, g_tank.px, g_tank.py, g_tank.pdir)) g_tank.pcd = 4;
}

static int tank_enemies_left(void)
{
    int n = 0;
    for (int i = 0; i < 5; i++) if (g_tank.en[i].alive) n++;
    return n;
}

static void tank_record_score(void)
{
    if (g_tank.score > cfg_tank_hi) { cfg_tank_hi = g_tank.score; cfg_save(); }
}

static void tank_tick(long long now)
{
    g_tank.next = now + 80;
    if (g_tank.over || g_tank.help) return;
    static const int dx[4] = { 0, 1, 0, -1 };
    static const int dy[4] = { -1, 0, 1, 0 };
    g_tank.tick++;
    if (g_tank.pcd > 0) g_tank.pcd--;
    for (int i = 0; i < 5; i++) if (g_tank.en[i].alive && g_tank.en[i].cooldown > 0) g_tank.en[i].cooldown--;
    for (int i = 0; i < 5; i++) {
        TankEnemy *e = &g_tank.en[i];
        if (!e->alive) continue;
        if ((g_tank.tick + i) % 6 == 0) {
            unsigned r = game_rand(&g_tank.rng) % 5;
            if (r == 0) e->dir = TDIR_LEFT;
            else if (r == 1) e->dir = TDIR_RIGHT;
            else if (r == 2) e->dir = TDIR_DOWN;
            else if (r == 3) e->dir = TDIR_UP;
        }
        int nx = e->x + dx[e->dir], ny = e->y + dy[e->dir];
        if (tank_inside(nx, ny) && !tank_enemy_at(nx, ny) && !(nx == g_tank.px && ny == g_tank.py)) {
            e->x = nx; e->y = ny;
        }
        if ((game_rand(&g_tank.rng) % 10) < 2 && e->cooldown == 0) {
            if (tank_spawn_bullet(0, e->x, e->y, e->dir))
                e->cooldown = 8 + (int)(game_rand(&g_tank.rng) % 8);
        }
    }
    for (int i = 0; i < 24; i++) {
        TankBullet *b = &g_tank.bl[i];
        if (!b->alive) continue;
        b->x += dx[b->dir]; b->y += dy[b->dir];
        if (!tank_inside(b->x, b->y)) { b->alive = 0; continue; }
        if (b->player) {
            for (int k = 0; k < 5; k++) {
                if (g_tank.en[k].alive && g_tank.en[k].x == b->x && g_tank.en[k].y == b->y) {
                    g_tank.en[k].alive = 0;
                    b->alive = 0;
                    g_tank.score += 100;
                    break;
                }
            }
        } else if (g_tank.palive && g_tank.px == b->x && g_tank.py == b->y) {
            g_tank.palive = 0;
            b->alive = 0;
            g_tank.over = 1; g_tank.won = 0; tank_record_score();
        }
    }
    if (!g_tank.over && g_tank.palive && tank_enemies_left() == 0) {
        g_tank.over = 1; g_tank.won = 1; tank_record_score();
    }
}

static void wifi_reload(void)
{
    g_wifi_n = sys_wifi_scan(g_wifi, 32);
    if (g_wifi_sel >= g_wifi_n) g_wifi_sel = g_wifi_n > 0 ? g_wifi_n - 1 : 0;
    if (g_wifi_sel < 0) g_wifi_sel = 0;
    if (g_wifi_top > g_wifi_sel) g_wifi_top = g_wifi_sel;
    if (g_wifi_sel >= g_wifi_top + UI_ROWS) g_wifi_top = g_wifi_sel - UI_ROWS + 1;
    if (g_wifi_top < 0) g_wifi_top = 0;
}

static void wifi_saved_reload(void)
{
    g_wsaved_n = sys_wifi_saved(g_wsaved, 16);
    if (g_wsaved_sel >= g_wsaved_n) g_wsaved_sel = g_wsaved_n > 0 ? g_wsaved_n - 1 : 0;
    if (g_wsaved_sel < 0) g_wsaved_sel = 0;
    if (g_wsaved_sel < g_wsaved_top) g_wsaved_top = g_wsaved_sel;
    if (g_wsaved_sel >= g_wsaved_top + UI_ROWS) g_wsaved_top = g_wsaved_sel - UI_ROWS + 1;
    if (g_wsaved_top > g_wsaved_n - UI_ROWS) g_wsaved_top = g_wsaved_n - UI_ROWS;
    if (g_wsaved_top < 0) g_wsaved_top = 0;
}

static void open_wifi(long long now)
{
    home_overlay_reset();
    status_refresh_light();
    g_wifi_sel = 0; g_wifi_top = 0;
    g_wsaved_sel = 0; g_wsaved_top = 0; g_wifi_tab = 0;
    wifi_reload();
    wifi_saved_reload();
    if (g_s.wifi_en) {
        sys_wifi_rescan_async();
        g_wifi_pending = 1;
        g_wifi_t = now + 1400;
    } else {
        g_wifi_pending = 0;
    }
    Page p;
    memset(&p, 0, sizeof(p));
    p.kind = PAGE_WIFI;
    push_page(&p);
}

static void bt_normalize_mac(const char *s, char *out, size_t cap)
{
    size_t n = 0;
    if (!cap) return;
    out[0] = 0;
    if (!s) return;
    for (const char *p = s; *p; p++) {
        unsigned char c = (unsigned char)*p;
        if (c == ':' || c == '-' || c == '_' || isspace(c)) continue;
        if (!isxdigit(c)) { out[0] = 0; return; }
        if (n + 1 < cap) out[n++] = (char)toupper(c);
    }
    out[n] = 0;
}

static int bt_hide_named_only(const BtDev *d)
{
    if (!d->name[0]) return 1;
    char nm[96], mac[40];
    bt_normalize_mac(d->name, nm, sizeof(nm));
    if (!nm[0]) return 0; /* ordinary non-hex name: keep it */
    bt_normalize_mac(d->mac, mac, sizeof(mac));
    if (mac[0] && strcmp(nm, mac) == 0) return 1;
    if (strlen(nm) == 12) return 1;
    return 0;
}

static void bt_filter_named_only(void)
{
    if (!cfg_bt_named_only) return;
    int w = 0;
    for (int i = 0; i < g_bt_n; i++) {
        if (!bt_hide_named_only(&g_bt[i])) g_bt[w++] = g_bt[i];
    }
    g_bt_n = w;
}

static void open_bt_list(int scan, long long now)
{
    home_overlay_reset();
    if (scan) {
        g_busy = L("正在扫描蓝牙设备…", "Scanning Bluetooth…");
        if (sys_present_cb) sys_present_cb();
        g_bt_n = sys_bt_scan(g_bt, 24, 0);
        g_busy = NULL;
    } else {
        g_bt_n = sys_bt_scan(g_bt, 24, 1);
    }
    bt_filter_named_only();
    g_bt_mode = scan ? 1 : 0;
    g_bt_sel = 0; g_bt_top = 0; g_bt_connected_idx = -1;
    Page p;
    memset(&p, 0, sizeof(p));
    p.kind = PAGE_BT;
    push_page(&p);
    (void)now;
}

static int days_in_month(int year, int mon)
{
    static const int dim[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    if (mon < 1) mon = 1;
    if (mon > 12) mon = 12;
    if (mon == 2) {
        int leap = (year % 4 == 0 && year % 100 != 0) || (year % 400 == 0);
        return leap ? 29 : 28;
    }
    return dim[mon - 1];
}

static void open_time_set(long long now)
{
    struct tm tm;
    sys_localtime(&tm);
    g_ts_vals[0] = tm.tm_year + 1900;
    g_ts_vals[1] = tm.tm_mon + 1;
    g_ts_vals[2] = tm.tm_mday;
    g_ts_vals[3] = tm.tm_hour;
    g_ts_vals[4] = tm.tm_min;
    g_ts_field = 0;
    Page p;
    memset(&p, 0, sizeof(p));
    p.kind = PAGE_TIMESET;
    p.top = 0;
    push_page(&p);
    (void)now;
}

static void open_confirm(int action)
{
    Page p;
    memset(&p, 0, sizeof(p));
    p.kind = PAGE_CONFIRM;
    p.confirm_action = action;
    p.sel = 0;
    push_page(&p);
}

/* returns 1 if dirty */
static int confirm_execute(int action, long long now)
{
    if (action == CA_TIME) {
        g_busy = L("正在设置时间…", "Setting time…");
        if (sys_present_cb) sys_present_cb();
        sys_ntp_set(0);
        g_s.ntp = 0;
        int rc = sys_set_time(g_ts_vals[0], g_ts_vals[1], g_ts_vals[2], g_ts_vals[3], g_ts_vals[4]);
        g_busy = NULL;
        if (rc == 0) {
            status_refresh_heavy(now, 1);
            if (g_sp > 1 && g_st[g_sp - 1].kind == PAGE_TIMESET) pop_page();
            toast_set(now, "%s", L("时间已设置", "Time updated"));
        } else {
            toast_set(now, "%s", L("设置失败（需要权限）", "Failed to set time (permission?)"));
        }
        return 1;
    }
    if (action == CA_APP_UNINSTALL) {
        g_busy = L("正在卸载…", "Uninstalling…");
        if (sys_present_cb) sys_present_cb();
        int rc = sys_app_uninstall(g_confirm_path);
        g_busy = NULL;
        if (rc == 0) {
            apps_load();
            apps_state_load();
            if (g_car_n <= 0) {
                g_home_sel = 0; g_home_target = 0; g_car_pos = 0; g_car_start = 0; g_car_anim = 0; g_car_vel = 0;
            } else {
                if (g_home_target < 0 || g_home_target >= g_car_n) g_home_target = g_car_n - 1;
                g_home_sel = g_home_target;
                if (g_car_pos < 0 || g_car_pos >= (float)g_car_n) g_car_pos = (float)g_home_sel;
            }
            if (g_drawer_sel >= g_draw_n) g_drawer_sel = g_draw_n > 0 ? g_draw_n - 1 : 0;
            if (g_app_menu_app >= g_app_n) g_app_menu_app = -1;
            toast_set(now, L("已卸载 %s", "Uninstalled %s"), g_confirm_name);
        } else {
            toast_set(now, "%s", L("卸载失败", "Uninstall failed"));
        }
        return 1;
    }
    if (action == CA_STORAGE_LOGS || action == CA_STORAGE_CACHE) {
        g_busy = L("正在清理…", "Cleaning…");
        if (sys_present_cb) sys_present_cb();
        int rc = sys_storage_cleanup(action == CA_STORAGE_LOGS ? 0 : 1);
        g_busy = NULL;
        toast_set(now, rc == 0 ? L("已清理", "Cleaned") : L("清理部分失败", "Cleanup partly failed"));
        return 1;
    }
    if (action == CA_USB_UNMOUNT) {
        g_busy = L("正在卸载 U 盘…", "Unmounting USB…");
        if (sys_present_cb) sys_present_cb();
        int rc = sys_usb_unmount_all();
        g_busy = NULL;
        toast_set(now, rc == 0 ? L("USB 已安全卸载", "USB safely unmounted") : L("卸载失败（空闲时重试）", "Unmount failed"));
        return 1;
    }
    if (action == CA_WIFI_FORGET) {
        g_busy = L("正在忘记网络…", "Forgetting network…");
        if (sys_present_cb) sys_present_cb();
        int rc = sys_wifi_forget(g_confirm_id, g_confirm_name);
        g_busy = NULL;
        wifi_saved_reload();
        wifi_reload();
        status_refresh_heavy(now, 1);
        if (rc == 0) toast_set(now, L("已忘记 %s", "Forgot %s"), g_confirm_name);
        else toast_set(now, L("忘记失败", "Failed to forget"));
        return 1;
    }
    if (action == CA_BT_REMOVE) {
        g_busy = L("正在移除设备…", "Removing device…");
        if (sys_present_cb) sys_present_cb();
        int rc = sys_bt_remove(g_confirm_id);
        g_busy = NULL;
        if (rc == 0) {
            char prev_conn[20] = "";
            if (g_bt_connected_idx >= 0 && g_bt_connected_idx < g_bt_n &&
                strcmp(g_bt[g_bt_connected_idx].mac, g_confirm_id) != 0)
                snprintf(prev_conn, sizeof(prev_conn), "%s", g_bt[g_bt_connected_idx].mac);
            g_bt_n = sys_bt_scan(g_bt, 24, g_bt_mode ? 0 : 1);
            bt_filter_named_only();
            if (g_bt_sel >= g_bt_n) g_bt_sel = g_bt_n > 0 ? g_bt_n - 1 : 0;
            if (g_bt_sel < 0) g_bt_sel = 0;
            if (g_bt_sel < g_bt_top) g_bt_top = g_bt_sel;
            if (g_bt_sel >= g_bt_top + UI_ROWS) g_bt_top = g_bt_sel - UI_ROWS + 1;
            if (g_bt_top > g_bt_n - UI_ROWS) g_bt_top = g_bt_n - UI_ROWS;
            if (g_bt_top < 0) g_bt_top = 0;
            g_bt_connected_idx = -1;
            if (prev_conn[0]) {
                for (int i = 0; i < g_bt_n; i++)
                    if (strcmp(g_bt[i].mac, prev_conn) == 0) { g_bt_connected_idx = i; break; }
            }
            toast_set(now, L("已移除 %s", "Removed %s"), g_confirm_name);
        } else {
            toast_set(now, L("移除失败", "Failed to remove"));
        }
        BtInfo bi;
        if (sys_bt_info(&bi) == 0) g_s.bt = bi;
        return 1;
    }
    if (action == CA_USER_RENAME) {
        char msg[192] = "";
        g_busy = L("正在准备修改用户名…", "Preparing username change…");
        if (sys_present_cb) sys_present_cb();
        int rc = sys_user_rename(g_pending_new_user, msg, sizeof(msg));
        g_busy = NULL;
        if (rc == 0) {
            toast_set(now, "%s", L("正在应用更改，设备即将重启…", "Applying changes, device will reboot…"));
        } else {
            toast_set(now, "%s", msg[0] ? msg : L("修改用户名失败", "Failed to rename user"));
            if (g_sp > 1 && top()->kind == PAGE_CONFIRM) pop_page();
        }
        return 1;
    }
    if (action == CA_REBOOT) {
        g_busy = L("正在重启…", "Rebooting…");
        if (sys_present_cb) sys_present_cb();
        int rc = sys_reboot();
        g_busy = NULL;
        if (rc != 0) toast_set(now, "%s", L("重启失败", "Reboot failed"));
        else if (g_sim) toast_set(now, "%s", L("已模拟重启", "Reboot simulated"));
    } else {
        g_busy = L("正在关机…", "Shutting down…");
        if (sys_present_cb) sys_present_cb();
        int rc = sys_poweroff();
        g_busy = NULL;
        if (rc != 0) toast_set(now, "%s", L("关机失败", "Shutdown failed"));
        else if (g_sim) toast_set(now, "%s", L("已模拟关机", "Shutdown simulated"));
    }
    return 1;
}

/* ======================== wifi connect flow ======================== */
static void do_wifi_connect(const char *ssid, const char *pass, long long now)
{
    g_busy = L("正在连接…", "Connecting…");
    if (sys_present_cb) sys_present_cb();
    int rc = sys_wifi_connect(ssid, pass);
    g_busy = NULL;
    if (rc == 0) {
        status_refresh_heavy(now, 1);
        toast_set(now, L("已连接到 %s", "Connected to %s"), ssid);
        wifi_reload();
    } else {
        status_refresh_heavy(now, 1);
        toast_set(now, "%s", L("连接失败", "Connection failed"));
    }
}

static void do_bt_connect(int idx, long long now)
{
    if (idx < 0 || idx >= g_bt_n) return;
    g_busy = L("正在连接…", "Connecting…");
    if (sys_present_cb) sys_present_cb();
    int rc = sys_bt_connect(g_bt[idx].mac);
    g_busy = NULL;
    if (rc == 0) {
        g_bt_connected_idx = idx;
        toast_set(now, L("已连接 %s", "Connected to %s"), g_bt[idx].name);
    } else {
        toast_set(now, "%s", L("连接失败", "Failed to connect"));
    }
    BtInfo bi;
    if (sys_bt_info(&bi) == 0) g_s.bt = bi;
}

static void do_bt_disconnect(int idx, long long now)
{
    if (idx < 0 || idx >= g_bt_n) return;
    g_busy = L("正在断开…", "Disconnecting…");
    if (sys_present_cb) sys_present_cb();
    int rc = sys_bt_disconnect(g_bt[idx].mac);
    g_busy = NULL;
    if (rc == 0) {
        if (g_bt_connected_idx == idx) g_bt_connected_idx = -1;
        toast_set(now, L("已断开 %s", "Disconnected %s"), g_bt[idx].name);
    } else {
        toast_set(now, "%s", L("断开失败", "Failed to disconnect"));
    }
}

static void do_wifi_activate(const WifiSaved *ws, long long now)
{
    if (!ws) return;
    g_busy = L("正在连接…", "Connecting…");
    if (sys_present_cb) sys_present_cb();
    int rc = sys_wifi_activate(ws->uuid, ws->name);
    g_busy = NULL;
    status_refresh_heavy(now, 1);
    wifi_saved_reload();
    wifi_reload();
    if (rc == 0) toast_set(now, L("已连接到 %s", "Connected to %s"), ws->name);
    else toast_set(now, L("连接失败", "Connection failed"));
}

/* ======================== actions ======================== */
static void do_item_action(int id, const ItemDef *it, long long now)
{
    (void)it;
    switch (id) {
    case IT_WIFI_NETS: open_wifi(now); break;
    case IT_WIFI_HIDDEN:
        open_text(TXT_HIDDEN_SSID, L("隐藏网络", "Hidden"),
                  L("网络名称 (SSID)", "Network name (SSID)"), "",
                  L("输入隐藏网络的名称", "Enter the hidden network name"), now);
        break;
    case IT_ETH_INFO: open_info(INFO_ETH, now); break;
    case IT_BT_PAIRED: open_bt_list(0, now); break;
    case IT_BT_SCAN: open_bt_list(1, now); break;
    case IT_DEVICE: open_info(INFO_DEVICE, now); break;
    case IT_BAT_INFO: open_info(INFO_BATTERY, now); break;
    case IT_TIME_INFO: open_info(INFO_TIME, now); break;
    case IT_TIME_MANUAL:
        g_s.ntp = sys_ntp_get();
        if (g_s.ntp) {
            toast_set(now, "%s", L("请先关闭网络时间", "Turn off Network Time first"));
            break;
        }
        open_time_set(now);
        break;
    case IT_ADB_GUIDE: open_info(INFO_ADB, now); break;
    case IT_USER_INFO: open_info(INFO_USER, now); break;
    case IT_STORAGE: open_info(INFO_STORAGE, now); break;
    case IT_STORAGE_MGR: open_storage_page(now); break;
    case IT_DIAG: open_diag(now); break;
    case IT_ABOUT: open_info(INFO_ABOUT, now); break;
    case IT_REBOOT: open_confirm(CA_REBOOT); break;
    case IT_SHUTDOWN: open_confirm(CA_SHUTDOWN); break;
    case IT_SWITCH_OFFICIAL: {
        home_overlay_reset();
        g_busy = L("正在切换…", "Switching…");
        if (sys_present_cb) sys_present_cb();
        (void)sys_launch("/usr/share/APPLaunch/bin/M5CardputerZero-APPLaunch");
        g_busy = NULL;
        if (sys_drain_input_cb) sys_drain_input_cb();
        status_refresh_heavy(now, 1);
        break;
    }
    }
}

static int item_has_right_arrow(const ItemDef *it)
{
    /* Only page-like entries open on Right; value choices stay Left/Right adjusted. */
    return it->type == T_TEXT || it->type == T_ACTION;
}

static void item_enter(Page *p, long long now)
{
    const ItemDef *it = &g_cat_items[p->cat].items[p->sel];
    switch (it->type) {
    case T_SLIDER: break;
    case T_TOGGLE: item_toggle_set(it->id, !item_toggle_get(it->id), now); break;
    case T_CHOICE: open_choice(p->cat, p->sel, now); break;
    case T_TEXT:
        if (it->id == IT_BT_ALIAS) {
            open_text(TXT_BT_ALIAS, L("蓝牙别名", "Alias"), L("蓝牙名称", "Bluetooth name"),
                      g_s.bt.alias, L("其他设备搜索时显示的名称", "Name shown to other devices"), now);
        } else if (it->id == IT_BRAND) {
            open_text(TXT_BRAND, L("左上角名称", "Top-left Name"), L("顶栏名称", "Top-bar name"),
                      cfg_brand, L("显示在顶栏左上角的文字", "Text shown at the top-left"), now);
        } else if (it->id == IT_USER_RENAME) {
            char user[64], host[128];
            sys_account_info(user, sizeof(user), host, sizeof(host));
            open_text(TXT_USER_NAME, L("修改用户名", "Change Username"),
                      L("新用户名", "New username"), user,
                      L("小写字母开头，可含 a-z 0-9 _ -，最长 32 位；确认后自动重启",
                        "Start with a-z; a-z 0-9 _ -; max 32; reboots after confirm"), now);
        } else if (it->id == IT_USER_PASS) {
            open_text(TXT_USER_PASS, L("修改密码", "Change Password"),
                      L("新密码", "New password"), "",
                      L("输入新密码（至少 1 位，支持字母数字符号）",
                        "Enter new password (at least 1 char)"), now);
        } else if (it->id == IT_LOCKKEY) {
            char kb[24];
            open_text(TXT_LOCK_KEY, L("长按锁屏键", "Hold-to-lock Key"),
                      L("当前按键", "Current key"),
                      lock_key_name(cfg_lock_key, kb, sizeof(kb)),
                      L("按任意键绑定（Esc 也可）", "Press any key to bind (Esc allowed)"), now);
        } else if (it->id == IT_LOCKPASS) {
            int on = cfg_lock_pass_enabled();
            open_text(TXT_LOCK_PASS,
                      on ? L("修改锁屏密码", "Change Lock Password") : L("设置锁屏密码", "Set Lock Password"),
                      L("锁屏密码", "Lock password"), "",
                      on ? L("输入新密码并确认；留空保存可关闭", "Enter and confirm new password; empty disables")
                         : L("输入密码并确认（1-63 位）", "Enter and confirm a password (1-63 chars)"), now);
        }
        break;
    case T_ACTION: do_item_action(it->id, it, now); break;
    }
}

static void osd_show(long long now, int kind, int value);

static void item_adjust(Page *p, int dir, int press, long long now)
{
    const ItemDef *it = &g_cat_items[p->cat].items[p->sel];
    switch (it->type) {
    case T_SLIDER:
        if (it->id == IT_BRIGHT) {
            int v = clampi(g_s.bright + dir * 5, 1, 100);
            if (sys_brightness_set(v) == 0) { g_s.bright = v; }
        } else if (it->id == IT_VOLUME) {
            int v = clampi(g_s.vol + dir * 5, 0, 100);
            if (sys_volume_set(v) == 0) {
                g_s.vol = v;
                if (v > 0) g_last_nonzero_vol = v;
            }
        } else if (it->id == IT_UISCALE) {
            /* short press: 1% step; held key auto-repeat: 5% step */
            int step = (press == 2) ? 5 : 1;
            cfg_scale = clampi(cfg_scale + dir * step, 100, 300);
            cfg_save();
            apply_ui_scale();
            osd_show(now, 5, cfg_scale);
        }
        break;
    case T_TOGGLE:
        item_toggle_set(it->id, !item_toggle_get(it->id), now);
        break;
    case T_CHOICE: {
        int cnt = item_choice_count(it->id);
        int cur = item_choice_cur(it->id);
        int nv = (cur + dir + cnt) % cnt;
        item_choice_set(it->id, nv, now);
        break;
    }
    default: break;
    }
}

/* ======================== text input ======================== */
static char char_for_key(int code, int shift, int caps)
{
    int upper = (shift ^ caps) != 0;
    if (code >= 2 && code <= 11) {
        static const char *digits = "1234567890";
        static const char *shifted = "!@#$%^&*()";
        char c = digits[code - 2];
        return shift ? shifted[code - 2] : c;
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

static int term_key_bytes(int code, int shift, int ctrl, int caps, char *out, size_t cap)
{
    if (cap < 2) return 0;
    const char *seq = NULL;
    if (code == 28 || code == 96) seq = "\r";
    else if (code == 14 || code == 111) seq = "\x7f";
    else if (code == 15) seq = "\t";
    else if (code == 103) seq = "\x1b[A";
    else if (code == 108) seq = "\x1b[B";
    else if (code == 106) seq = "\x1b[C";
    else if (code == 105) seq = "\x1b[D";
    else if (code == 102) seq = "\x1b[H";
    else if (code == 107) seq = "\x1b[F";
    else if (code == 110) seq = "\x1b[2~";
    if (seq) {
        size_t n = strlen(seq);
        if (n > cap - 1) n = cap - 1;
        memcpy(out, seq, n);
        out[n] = 0;
        return (int)n;
    }
    char c = char_for_key(code, shift, caps);
    if (!c) return 0;
    if (ctrl) {
        if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 1);
        else if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 1);
        else if (c == ' ' || c == '@' || c == '2') c = 0;
        else if (c == '[' || c == '3') c = 27;
        else if (c == '\\' || c == '4') c = 28;
        else if (c == ']' || c == '5') c = 29;
        else if (c == '^' || c == '6') c = 30;
        else if (c == '_' || c == '-') c = 31;
        else return 0;
    }
    out[0] = c;
    out[1] = 0;
    return 1;
}

static void text_apply(long long now)
{
    if (g_text_len > text_input_limit()) g_text_len = text_input_limit();
    g_text_buf[g_text_len] = 0;
    if (g_text_kind == TXT_BRAND) {
        if (g_text_len == 0) { toast_set(now, "%s", L("名称不能为空", "Name cannot be empty")); return; }
        snprintf(cfg_brand, sizeof(cfg_brand), "%s", g_text_buf);
        cfg_save();
        toast_set(now, "%s", L("名称已更新", "Name updated"));
        pop_page();
    } else if (g_text_kind == TXT_BT_ALIAS) {
        if (g_text_len == 0) { toast_set(now, "%s", L("名称不能为空", "Name cannot be empty")); return; }
        int rc = sys_bt_set_alias(g_text_buf);
        BtInfo bi;
        if (sys_bt_info(&bi) == 0) g_s.bt = bi;
        if (rc == 0) { toast_set(now, "%s", L("别名已更新", "Alias updated")); pop_page(); }
        else toast_set(now, "%s", L("设置别名失败", "Failed to set alias"));
    } else if (g_text_kind == TXT_WIFI_PASS) {
        char ssid[64];
        snprintf(ssid, sizeof(ssid), "%s", g_pending_ssid);
        do_wifi_connect(ssid, g_text_buf, now);
        if (sys_wifi_connected(NULL, 0) || g_sim) {
            /* success heuristic: connected check */
        }
        pop_page();
    } else if (g_text_kind == TXT_HIDDEN_SSID) {
        if (g_text_len == 0) { toast_set(now, "%s", L("名称不能为空", "Name cannot be empty")); return; }
        snprintf(g_pending_ssid, sizeof(g_pending_ssid), "%s", g_text_buf);
        g_text_kind = TXT_HIDDEN_PASS;
        g_text_buf[0] = 0;
        g_text_len = 0;
        g_text_cursor = 0;
        g_text_reveal = 0;
        snprintf(g_text_label, sizeof(g_text_label), "%s", L("密码（开放网络留空）", "Password (leave empty if open)"));
        snprintf(g_text_hint, sizeof(g_text_hint), "%s", L("输入 Wi-Fi 密码", "Enter Wi-Fi password"));
        g_text_blink = 1; g_text_blink_t = now;
    } else if (g_text_kind == TXT_HIDDEN_PASS) {
        char ssid[64];
        snprintf(ssid, sizeof(ssid), "%s", g_pending_ssid);
        do_wifi_connect(ssid, g_text_buf, now);
        pop_page();
    } else if (g_text_kind == TXT_USER_NAME) {
        if (!valid_username(g_text_buf)) {
            toast_set(now, "%s", L("用户名需以小写字母开头，仅含 a-z 0-9 _ -，最长 32 位",
                                   "Username needs a-z start, only a-z 0-9 _ -, max 32"));
            return;
        }
        char cur[64], host[128];
        sys_account_info(cur, sizeof(cur), host, sizeof(host));
        if (!strcmp(cur, g_text_buf)) {
            toast_set(now, "%s", L("用户名未改变", "Username unchanged"));
            return;
        }
        snprintf(g_pending_new_user, sizeof(g_pending_new_user), "%s", g_text_buf);
        audio_play(SND_ENTER);
        pop_page();
        open_confirm(CA_USER_RENAME);
    } else if (g_text_kind == TXT_USER_PASS) {
        if (g_text_len < 1) {
            toast_set(now, "%s", L("密码不能为空", "Password cannot be empty"));
            return;
        }
        if (strchr(g_text_buf, ':') || strchr(g_text_buf, '\n') || strchr(g_text_buf, '\r')) {
            toast_set(now, "%s", L("密码不能包含冒号或换行", "Password cannot contain colon or newline"));
            return;
        }
        snprintf(g_pending_new_pass, sizeof(g_pending_new_pass), "%s", g_text_buf);
        secure_zero(g_text_buf, sizeof(g_text_buf));
        g_text_len = 0;
        g_text_cursor = 0;
        g_text_reveal = 0;
        g_text_kind = TXT_USER_PASS2;
        snprintf(g_text_label, sizeof(g_text_label), "%s", L("确认新密码", "Confirm new password"));
        snprintf(g_text_hint, sizeof(g_text_hint), "%s",
                 L("再次输入新密码，两次一致后按 OK", "Re-enter the new password, then press OK"));
        g_text_blink = 1;
        g_text_blink_t = now;
    } else if (g_text_kind == TXT_USER_PASS2) {
        if (strcmp(g_text_buf, g_pending_new_pass) != 0) {
            toast_set(now, "%s", L("两次密码不一致，请重新输入", "Passwords do not match; try again"));
            secure_zero(g_text_buf, sizeof(g_text_buf));
            g_text_len = 0;
            g_text_cursor = 0;
            g_text_blink = 1;
            g_text_blink_t = now;
            return;
        }
        char msg[192] = "";
        g_busy = L("正在修改密码…", "Changing password…");
        if (sys_present_cb) sys_present_cb();
        int rc = sys_user_set_password(g_pending_new_pass, msg, sizeof(msg));
        g_busy = NULL;
        secure_zero(g_text_buf, sizeof(g_text_buf));
        secure_zero(g_pending_new_pass, sizeof(g_pending_new_pass));
        if (rc == 0) {
            toast_set(now, "%s", L("密码已更新", "Password updated"));
            pop_page();
        } else {
            toast_set(now, "%s", msg[0] ? msg : L("密码修改失败", "Failed to change password"));
        }
    } else if (g_text_kind == TXT_LOCK_PASS) {
        if (g_text_len == 0) {
            int had = cfg_lock_pass_enabled();
            cfg_lock_pass_hash[0] = 0;
            if (had) cfg_save();
            secure_zero(g_pending_lock_pass, sizeof(g_pending_lock_pass));
            secure_zero(g_text_buf, sizeof(g_text_buf));
            g_text_len = 0; g_text_cursor = 0; g_text_reveal = 0;
            toast_set(now, "%s", had ? L("锁屏密码已关闭", "Lock password disabled") : L("未设置锁屏密码", "No lock password set"));
            pop_page();
            return;
        }
        snprintf(g_pending_lock_pass, sizeof(g_pending_lock_pass), "%.*s", text_input_limit(), g_text_buf);
        secure_zero(g_text_buf, sizeof(g_text_buf));
        g_text_len = 0;
        g_text_cursor = 0;
        g_text_reveal = 0;
        g_text_kind = TXT_LOCK_PASS2;
        snprintf(g_text_label, sizeof(g_text_label), "%s", L("确认锁屏密码", "Confirm lock password"));
        snprintf(g_text_hint, sizeof(g_text_hint), "%s",
                 L("再次输入锁屏密码，两次一致后按 OK", "Re-enter the lock password, then press OK"));
        g_text_blink = 1;
        g_text_blink_t = now;
    } else if (g_text_kind == TXT_LOCK_PASS2) {
        if (strcmp(g_text_buf, g_pending_lock_pass) != 0) {
            toast_set(now, "%s", L("两次密码不一致，请重新输入", "Passwords do not match; try again"));
            secure_zero(g_text_buf, sizeof(g_text_buf));
            g_text_len = 0;
            g_text_cursor = 0;
            g_text_blink = 1;
            g_text_blink_t = now;
            return;
        }
        cfg_lock_pass_set(g_pending_lock_pass);
        cfg_save();
        secure_zero(g_pending_lock_pass, sizeof(g_pending_lock_pass));
        secure_zero(g_text_buf, sizeof(g_text_buf));
        g_text_len = 0; g_text_cursor = 0; g_text_reveal = 0;
        g_lock_pass_len = 0;
        g_lock_pass_wrong = 0;
        toast_set(now, "%s", L("锁屏密码已开启", "Lock password enabled"));
        pop_page();
    }
}

/* ======================== key handling ======================== */
static void quick_close_start(long long now)
{
    if (!g_quick_kind) return;
    g_quick_closing = 1;
    g_quick_close_t0 = now;
    g_toast_until = 0;
}

static void quick_open_panel(int kind, long long now)
{
    if (kind == QS_SETTINGS) {
        home_overlay_reset();
        open_cats(now);
        return;
    }
    g_drawer_open = 0;
    if (!g_quick_kind) g_quick_anim = 0.0f;
    g_quick_closing = 0;
    g_quick_kind = kind;
    g_quick_row = 0;
    if (kind == QS_BRIGHT) {
        int v = sys_brightness_get();
        if (v >= 0) g_s.bright = clampi(v, 1, 100);
    } else if (kind == QS_VOL) {
        int v = sys_volume_get();
        if (v >= 0) {
            g_s.vol = clampi(v, 0, 100);
            if (g_s.vol > 0) g_last_nonzero_vol = g_s.vol;
        }
    } else if (kind == QS_WIFI) {
        status_refresh_light();
        g_s.wifi_conn = sys_wifi_connected(g_s.ssid, sizeof(g_s.ssid));
    } else if (kind == QS_BT) {
        BtInfo bi;
        if (sys_bt_info(&bi) == 0) g_s.bt = bi;
    } else if (kind == QS_BATT) {
        g_s.bat = sys_battery();
    }
    (void)now;
}

static void home_activate(int idx, long long now)
{
    if (idx < 0 || idx >= g_app_n) return;
    recent_record(idx);
    home_overlay_reset();
    int at = car_index_of(idx);
    if (at < 0) at = 0;
    g_home_target = at;
    g_home_sel = at;
    g_car_pos = (float)at;
    g_car_start = (float)at;
    g_car_anim = 0;
    AppEntry *a = &g_apps[idx];
    if (a->term_mode == AK_CLI || a->term_mode == AK_PY) {
        open_term(a->term_mode, now);
    } else if (a->term_mode == AK_SSH) {
        open_ssh_page(now);
    } else if (a->term_mode == AK_IP) {
        open_ipinfo(now);
    } else if (a->term_mode == AK_SNAKE) {
        open_snake(now);
    } else if (a->term_mode == AK_TANK) {
        open_tank(now);
    } else if (a->is_settings) {
        open_cats(now);
    } else {
        g_busy = L("正在启动…", "Launching…");
        if (sys_present_cb) sys_present_cb();
        int rc = sys_launch(a->exec);
        g_busy = NULL;
        if (sys_drain_input_cb) sys_drain_input_cb();
        if (rc != 0) toast_set(now, L("启动失败：%s", "Failed to launch: %s"), app_display_name(a));
        apps_refresh_if_changed();
        status_refresh_heavy(now, 1);
    }
}

static void enter_screen_off(long long now)
{
    g_screen_off = 1;
    g_screen_off_t0 = now;
    g_lock_awake = 0;
    secure_zero(g_lock_pass_input, sizeof(g_lock_pass_input));
    g_lock_pass_len = 0;
    g_lock_pass_wrong = 0;
    g_lock_ok_count = 0;
    g_lock_shake_t0 = 0;
    g_held_key = 0;
    g_held_count = 0;
    g_car_hold_dir = 0;
    g_car_hold_code = 0;
    g_car_hold_next = 0;
    sys_backlight_raw(0);
}

static void wake_screen_off(long long now)
{
    g_screen_off = 0;
    g_screen_off_t0 = 0;
    g_lock_awake = 1;
    g_last_activity = now;
    g_lock_ok_count = 0;
    g_lock_shake_t0 = 0;
    if (g_locked) g_lock_t0 = now; /* restart post-lock screen-off delay */
    sys_brightness_set(g_s.bright > 0 ? g_s.bright : 80);
}

static void enter_lock(long long now)
{
    if (top()->kind == PAGE_TERM) {
        term_stop(&g_term);
        g_term_mode = 0;
        g_term_exited = 0;
        g_term_esc_t0 = 0;
        pop_page();
    }
    home_overlay_reset();
    g_screen_off = 0;
    g_screen_off_t0 = 0;
    g_locked = 1;
    g_lock_awake = 1; /* lock screen appears immediately; screen-off follows */
    g_lock_t0 = now;
    g_last_activity = now;
    secure_zero(g_lock_pass_input, sizeof(g_lock_pass_input));
    g_lock_pass_len = 0;
    g_lock_pass_wrong = 0;
    g_lock_ok_count = 0;
    g_lock_shake_t0 = 0;
    audio_play(SND_LOCK);
}

static void wake_lock(long long now)
{
    g_screen_off = 0;
    g_screen_off_t0 = 0;
    g_lock_awake = 1;
    g_last_activity = now;
    g_lock_t0 = now; /* restart post-lock screen-off delay */
    g_lock_pass_wrong = 0;
    g_lock_ok_count = 0;
    g_lock_shake_t0 = 0;
    sys_brightness_set(g_s.bright > 0 ? g_s.bright : 80);
}

static void unlock_now(long long now)
{
    g_locked = 0;
    g_lock_awake = 0;
    g_lock_t0 = 0;
    g_screen_off = 0;
    g_screen_off_t0 = 0;
    g_last_activity = now;
    secure_zero(g_lock_pass_input, sizeof(g_lock_pass_input));
    g_lock_pass_len = 0;
    g_lock_pass_wrong = 0;
    g_lock_ok_count = 0;
    g_lock_shake_t0 = 0;
    audio_play(SND_UNLOCK);
}

static void osd_show(long long now, int kind, int value)
{
    g_osd_kind = kind;
    g_osd_val = value;
    g_osd_t0 = now;
    g_osd_until = now + 1400;
}

static void volume_change(int delta, long long now)
{
    int v = clampi(g_s.vol + delta, 0, 100);
    if (sys_volume_set(v) == 0) {
        g_s.vol = v;
        if (v > 0) g_last_nonzero_vol = v;
        if (!(top()->kind == PAGE_HOME && g_quick_kind))
            osd_show(now, 1, v);
    }
}

static void brightness_change(int delta, long long now)
{
    int v = clampi(g_s.bright + delta, 5, 100);
    if (sys_brightness_set(v) == 0) {
        g_s.bright = v;
        if (!(top()->kind == PAGE_HOME && g_quick_kind))
            osd_show(now, 2, v);
    }
}

static void open_manage_menu(int app, int surface, long long now)
{
    if (app < 0 || app >= g_app_n) return;
    g_app_menu_app = app;
    g_app_menu_sel = 0;
    g_app_menu_open = 1;
    if (surface == 2) {
        if (!g_drawer_open) g_drawer_t0 = now;
        g_drawer_open = 1;
        g_drawer_anim = 1.0f;
        g_bar_focus = 0;
        g_quick_kind = 0;
    } else {
        g_drawer_open = 0;
        g_bar_focus = 0;
        g_quick_kind = 0;
    }
    audio_play(SND_SELECT);
}

static int ip_mask_prefix(const char *mask)
{
    unsigned a = 0, b = 0, c = 0, d = 0;
    if (!mask || sscanf(mask, "%u.%u.%u.%u", &a, &b, &c, &d) != 4) return -1;
    unsigned v = (a << 24) | (b << 16) | (c << 8) | d;
    int bits = 0;
    while (v & 0x80000000u) { bits++; v <<= 1; }
    return bits;
}

static int extra_page_key(int code, int press, int shift, int ctrl, int caps, long long now)
{
    Page *p = top();
    int helpkey = (code == 59 || code == 138); /* F1 / KEY_HELP */
    int rup = (code == 103), rdown = (code == 108), rleft = (code == 105), rright = (code == 106);
    int up = (rup || code == 33);
    int down = (rdown || code == 45);
    int left = (rleft || code == 44);
    int right = (rright || code == 46);
    int enter = (code == 28 || code == 96);
    int esc = (code == 1);
    int back = (code == 14);
    int space = (code == 57);
    if (press != 1 && press != 2) return 1;

    if (p->kind == PAGE_SSH) {
        /* SSH is a text-entry page: F/X/Z/C always type literal letters in
           every field. Only real arrow keys move fields/cursors. */
        if (press == 1 && code == 60) { ssh_profile_switch(-1); ssh_set_status(0, "已切换配置", "Profile switched"); audio_play(SND_SWITCH); return 1; }
        if (press == 1 && code == 61) { ssh_profile_switch(1); ssh_set_status(0, "已切换配置", "Profile switched"); audio_play(SND_SWITCH); return 1; }
        if (press == 1 && code == 62) { /* F4: save as new profile slot */
            if (ssh_validate()) {
                if (g_ssh_prof_n < SSH_PROFILES) { g_ssh_prof_cur = g_ssh_prof_n++; snprintf(g_ssh_prof[g_ssh_prof_cur][0], 128, "%s", g_ssh_edit[0]); }
                ssh_persist_profile();
                ssh_set_status(0, "已保存新配置", "New profile saved");
                audio_play(SND_ENTER);
            } else audio_play(SND_BLOCKED);
            return 1;
        }
        int ssh_up = rup;
        int ssh_down = rdown;
        int ssh_left = rleft;
        int ssh_right = rright;
        if (helpkey && press == 1) { g_ssh_help = !g_ssh_help; audio_play(SND_SELECT); return 1; }
        if (g_ssh_help) {
            if (press == 1 && (esc || back || enter)) { g_ssh_help = 0; audio_play(SND_BACK); }
            return 1;
        }
        if (press == 1 && esc) { audio_play(SND_BACK); pop_page(); return 1; }
        if (press == 1 && (ssh_up || ssh_down)) {
            if (ssh_up && g_ssh_field > 0) g_ssh_field--;
            else if (ssh_down && g_ssh_field < 3) g_ssh_field++;
            else { audio_play(SND_BLOCKED); return 1; }
            ssh_cursor_clamp(g_ssh_field);
            g_ssh_status[0] = 0; g_ssh_status_err = 0;
            audio_play(SND_SWITCH);
            return 1;
        }
        if ((press == 1 || press == 2) && (ssh_left || ssh_right)) {
            if (ssh_left) ssh_cursor_left(g_ssh_field);
            else ssh_cursor_right(g_ssh_field);
            g_ssh_status[0] = 0; g_ssh_status_err = 0;
            audio_play(SND_SWITCH);
            return 1;
        }
        if (press == 1 && code == 15) { /* Tab saves profile */
            if (ssh_validate()) { ssh_persist_profile(); ssh_set_status(0, "配置已保存", "Profile saved"); audio_play(SND_ENTER); }
            else audio_play(SND_BLOCKED);
            return 1;
        }
        if (press == 1 && enter) {
            if (!ssh_validate()) { audio_play(SND_BLOCKED); return 1; }
            ssh_persist_profile();
            g_ssh_status[0] = 0; g_ssh_status_err = 0;
            audio_play(SND_ENTER);
            open_ssh_terminal(now);
            return 1;
        }
        if (press == 1 && ctrl && (code == 22 || code == 17)) { /* Ctrl+U / Ctrl+W */
            char *buf = g_ssh_edit[g_ssh_field];
            size_t l = strlen(buf);
            if (code == 22) l = 0;
            else {
                while (l > 0 && buf[l - 1] == ' ') l--;
                while (l > 0 && buf[l - 1] != ' ') l--;
            }
            buf[l] = 0;
            g_ssh_cursor[g_ssh_field] = (int)l;
            g_ssh_status[0] = 0; g_ssh_status_err = 0;
            audio_play(SND_KEY_ENTER);
            return 1;
        }
        if ((press == 1 || press == 2) && (code == 14 || code == 111)) {
            char *buf = g_ssh_edit[g_ssh_field];
            int n = (int)strlen(buf);
            int *cur = &g_ssh_cursor[g_ssh_field];
            ssh_cursor_clamp(g_ssh_field);
            int changed = 0;
            if (code == 14) { /* Backspace: delete before cursor */
                if (*cur > 0) {
                    int a = *cur;
                    ssh_cursor_left(g_ssh_field);
                    int b = *cur;
                    memmove(buf + b, buf + a, (size_t)(n - a + 1));
                    changed = 1;
                }
            } else { /* Delete: delete at cursor */
                if (*cur < n) {
                    int a = *cur;
                    int b = a + 1;
                    while (b < n && ((unsigned char)buf[b] & 0xC0) == 0x80) b++;
                    memmove(buf + a, buf + b, (size_t)(n - b + 1));
                    changed = 1;
                }
            }
            if (changed) {
                g_ssh_status[0] = 0; g_ssh_status_err = 0;
                audio_play(SND_KEY_ENTER);
            } else audio_play(SND_BLOCKED);
            return 1;
        }
        if (press == 1 && !ctrl && code != 15 && code != 29 && code != 97 && code != 60 && code != 61 && code != 62) {
            char c = char_for_key(code, shift, caps);
            if (c) {
                char *buf = g_ssh_edit[g_ssh_field];
                int n = (int)strlen(buf);
                int *cur = &g_ssh_cursor[g_ssh_field];
                ssh_cursor_clamp(g_ssh_field);
                if (n + 1 < (int)sizeof(g_ssh_edit[0])) {
                    memmove(buf + *cur + 1, buf + *cur, (size_t)(n - *cur + 1));
                    buf[*cur] = c;
                    (*cur)++;
                    g_ssh_status[0] = 0; g_ssh_status_err = 0;
                    audio_play(SND_KEY_ENTER);
                } else audio_play(SND_BLOCKED);
            }
        }
        return 1;
    }

    if (p->kind == PAGE_STORAGE) {
        if (press == 1 && (esc || back)) { audio_play(SND_BACK); pop_page(); return 1; }
        if (press == 1 && (up || down)) {
            if (down) { if (p->sel < g_storage_n - 1) p->sel++; else p->sel = 0; }
            else { if (p->sel > 0) p->sel--; else p->sel = g_storage_n - 1; }
            if (p->sel < p->top) p->top = p->sel;
            if (p->sel >= p->top + UI_INFO_ROWS) p->top = p->sel - UI_INFO_ROWS + 1;
            if (p->top > g_storage_n - UI_INFO_ROWS) p->top = g_storage_n > UI_INFO_ROWS ? g_storage_n - UI_INFO_ROWS : 0;
            if (p->top < 0) p->top = 0;
            audio_play(SND_SWITCH);
            return 1;
        }
        if (press == 1 && (code == 19 || (shift && code == 15))) { storage_reload(); audio_play(SND_SELECT); return 1; } /* R */
        if (press == 1 && code == 38) { open_confirm(CA_STORAGE_LOGS); audio_play(SND_SELECT); return 1; } /* L */
        if (press == 1 && code == 46) { open_confirm(CA_STORAGE_CACHE); audio_play(SND_SELECT); return 1; } /* C */
        if (press == 1 && code == 22) { open_confirm(CA_USB_UNMOUNT); audio_play(SND_SELECT); return 1; } /* U */
        return 1;
    }

    if (p->kind == PAGE_IPINFO) {
        if (helpkey && press == 1) { g_ip_help = !g_ip_help; audio_play(SND_SELECT); return 1; }
        if (g_ip_help) {
            if (press == 1 && (esc || back || enter)) { g_ip_help = 0; audio_play(SND_BACK); }
            return 1;
        }
        if (press == 1 && (esc || back)) { audio_play(SND_BACK); pop_page(); return 1; }
        if (press == 1 && (up || down)) {
            if (g_ip_n > 0) {
                if (down) p->sel = (p->sel + 1) % g_ip_n;
                else p->sel = (p->sel - 1 + g_ip_n) % g_ip_n;
                const int rows = 4;
                if (p->sel < p->top) p->top = p->sel;
                if (p->sel >= p->top + rows) p->top = p->sel - rows + 1;
                if (p->top < 0) p->top = 0;
            }
            audio_play(SND_SWITCH);
            return 1;
        }
        return 1;
    }

    if (p->kind == PAGE_SNAKE) {
        if (press == 1 && (esc || back)) {
            if (g_snake.state == SNAKE_PLAY) {
                snake_reset_state(SNAKE_READY);
                audio_play(SND_BACK);
            } else {
                audio_play(SND_BACK);
                pop_page();
            }
            return 1;
        }
        if (press == 1 && enter) {
            if (g_snake.state != SNAKE_PLAY) {
                snake_reset_state(SNAKE_PLAY);
                g_snake.next = now + 200;
                audio_play(SND_ENTER);
            }
            return 1;
        }
        if (press == 1 && g_snake.state == SNAKE_PLAY) {
            int nd = -1;
            if (up) nd = TDIR_UP;
            else if (right) nd = TDIR_RIGHT;
            else if (down) nd = TDIR_DOWN;
            else if (left) nd = TDIR_LEFT;
            if (nd >= 0) {
                if ((nd + 2) % 4 != g_snake.dir) g_snake.queued = nd;
                audio_play(SND_SWITCH);
            }
        }
        return 1;
    }

    if (p->kind == PAGE_TANK) {
        if (helpkey && press == 1) {
            g_tank.help = !g_tank.help;
            if (!g_tank.help) g_tank.next = now + 80;
            audio_play(SND_SELECT);
            return 1;
        }
        if (g_tank.help) {
            if (press == 1 && (esc || back || enter)) { g_tank.help = 0; g_tank.next = now + 80; audio_play(SND_BACK); }
            return 1;
        }
        if (press == 1 && (esc || back)) { audio_play(SND_BACK); pop_page(); return 1; }
        if (g_tank.over) {
            if (press == 1 && (space || enter)) {
                tank_reset_state(now);
                audio_play(SND_ENTER);
            }
            return 1;
        }
        if (up) tank_move_player(TDIR_UP);
        else if (right) tank_move_player(TDIR_RIGHT);
        else if (down) tank_move_player(TDIR_DOWN);
        else if (left) tank_move_player(TDIR_LEFT);
        if (press == 1 && space) tank_player_fire();
        return 1;
    }
    return 0;
}

int app_text_mode(void)
{
    if (g_locked) return 0;
    return top()->kind == PAGE_TEXT || top()->kind == PAGE_TERM || top()->kind == PAGE_SSH;
}

static int home_lock_ready(void)
{
    return top()->kind == PAGE_HOME && !g_locked && !g_screen_off &&
           !g_move_mode && !g_bar_edit_open && !g_quick_kind && !g_quick_closing &&
           !g_app_menu_open && !g_drawer_open && !g_bar_focus && !g_help_open &&
           !g_lp_state && !g_lock_hold_bypass;
}

int app_key(int code, int press, int shift, int ctrl, int alt, int caps)
{
    long long now = sys_now_ms();
    if (press == 0) {
        if (g_lock_hold_active && code == g_lock_hold_code && !g_lock_hold_bypass) {
            g_lock_hold_active = 0;
            g_lock_hold_code = 0;
            g_lock_hold_t0 = 0;
            g_lock_hold_bypass = 1;
            app_key(code, 1, shift, ctrl, alt, caps);
            if (!g_locked) app_key(code, 0, shift, ctrl, alt, caps);
            g_lock_hold_bypass = 0;
            return 1;
        }
        if (g_lp_state && code == g_lp_code) {
            int st = g_lp_state, app = g_lp_app, surf = g_lp_surface;
            g_lp_state = 0; g_lp_code = 0; g_lp_app = -1; g_lp_surface = 0; g_lp_t0 = 0; g_lp_ui_next = 0;
            if (st == 1 && code == 57) open_manage_menu(app, surf, now);
            return 1;
        }
        if (code == g_held_key) { g_held_key = 0; g_held_count = 0; }
        if (code == g_car_hold_code) {
            g_car_hold_dir = 0;
            g_car_hold_code = 0;
            g_car_hold_next = 0;
        }
        if (code == 1 && top()->kind == PAGE_TERM) { g_term_esc_t0 = 0; g_lp_ui_next = 0; }
        return 1;
    }
    if (press == 1 && g_lp_state == 1 && code != g_lp_code) {
        g_lp_state = 0; g_lp_code = 0; g_lp_app = -1; g_lp_surface = 0; g_lp_t0 = 0; g_lp_ui_next = 0;
    }
    if (press == 1 && g_car_hold_dir && code != g_car_hold_code) {
        g_car_hold_dir = 0;
        g_car_hold_code = 0;
        g_car_hold_next = 0;
    }
    if (press == 1 && g_lock_hold_active && code != g_lock_hold_code) {
        g_lock_hold_active = 0;
        g_lock_hold_code = 0;
        g_lock_hold_t0 = 0;
    }
    if (g_locked) {
        if (press != 1 && press != 2) return 1;
        if (g_screen_off || !g_lock_awake) {
            if (press != 1) return 1;
            /* Waking the panel only lights the lock screen, even if the key is OK. */
            wake_lock(now);
            audio_play(SND_SELECT);
            return 1;
        }
        /* Keep the screen-off deadline anchored to when the lock screen
         * appeared (or was last woken).  Unlock attempts must not postpone
         * the configured screen-off time indefinitely. */
        g_last_activity = now;
        if (!cfg_lock_pass_enabled()) {
            if (press == 1 && (code == 28 || code == 96)) {
                g_lock_ok_count++;
                if (g_lock_ok_count >= 3) {
                    unlock_now(now);
                } else {
                    audio_play(SND_SELECT);
                }
            } else {
                if (press == 1) {
                    g_lock_ok_count = 0;
                    g_lock_shake_t0 = now;
                }
                audio_play(SND_BLOCKED);
            }
            return 1;
        }
        if (code == 28 || code == 96) {
            if (g_lock_pass_len > 0 && cfg_lock_pass_verify(g_lock_pass_input)) {
                unlock_now(now);
            } else if (g_lock_pass_len > 0) {
                secure_zero(g_lock_pass_input, sizeof(g_lock_pass_input));
                g_lock_pass_len = 0;
                g_lock_pass_wrong = 1;
                g_lock_pass_wrong_t0 = now;
                g_lock_shake_t0 = now;
                audio_play(SND_BLOCKED);
            } else {
                g_lock_shake_t0 = now;
                audio_play(SND_BLOCKED);
            }
            return 1;
        }
        if (press == 2 && code != 14 && code != 111) return 1;
        if (ctrl) {
            if (press == 1 && code == 22) { /* Ctrl+U: clear entered password */
                secure_zero(g_lock_pass_input, sizeof(g_lock_pass_input));
                g_lock_pass_len = 0;
                g_lock_pass_wrong = 0;
                g_lock_shake_t0 = 0;
                audio_play(SND_SELECT);
            }
            return 1;
        }
        if (code == 14 || code == 111) {
            if (code == 111) {
                secure_zero(g_lock_pass_input, sizeof(g_lock_pass_input));
                g_lock_pass_len = 0;
            } else if (g_lock_pass_len > 0) {
                g_lock_pass_input[--g_lock_pass_len] = 0;
            }
            g_lock_pass_wrong = 0;
            g_lock_shake_t0 = 0;
            return 1;
        }
        if (press == 1 && !alt) {
            char ch = char_for_key(code, shift, caps);
            if (ch >= 32 && ch < 127) {
                if (g_lock_pass_len < LOCK_PASS_MAX) {
                    g_lock_pass_input[g_lock_pass_len++] = ch;
                    g_lock_pass_input[g_lock_pass_len] = 0;
                }
                g_lock_pass_wrong = 0;
                g_lock_shake_t0 = 0;
            }
        }
        return 1;
    }
    g_last_activity = now;
    if (top()->kind == PAGE_TEXT && g_text_kind == TXT_LOCK_KEY) {
        if (press != 1) return 1;
        if (is_modifier_code(code) || code <= 0 || code > 255) return 1;
        cfg_lock_key = code;
        cfg_save();
        char kb[24];
        const char *nm = lock_key_name(code, kb, sizeof(kb));
        toast_set(now, L("长按锁屏键已设为 %s", "Hold-to-lock key set to %s"), nm);
        audio_play(SND_SELECT);
        pop_page();
        return 1;
    }
    if (g_lock_hold_active && code == g_lock_hold_code && !g_lock_hold_bypass) {
        if (press == 1 || press == 2) return 1;
    }
    if (press == 1 && !g_lock_hold_bypass && !is_modifier_code(code) &&
        code == cfg_lock_key && home_lock_ready()) {
        g_lock_hold_active = 1;
        g_lock_hold_code = code;
        g_lock_hold_t0 = now;
        audio_play(SND_SELECT);
        return 1;
    }
    if (g_help_open) {
        if (press == 1 && (code == 1 || code == 14 || code == 28 || code == 96 || code == 57 || code == 59 || code == 138)) {
            g_help_open = 0;
            audio_play(SND_BACK);
        }
        return 1;
    }
    if (press == 1 && (code == 59 || code == 138)) {
        g_help_open = 1;
        g_osd_kind = 0;
        g_osd_until = 0;
        audio_play(SND_SELECT);
        return 1;
    }
    if (press == 1) {
        int repeatable = (code == 1 || code == 103 || code == 108 ||
                          code == 105 || code == 106 || code == 14 || code == 111);
        if (repeatable) {
            g_held_key = code; g_held_t0 = now; g_held_next = now + (code == 1 ? 500 : 380); g_held_count = 0;
        }
    }

    /* global media / brightness keys */
    if (code == 115) { if (press == 1) audio_play(SND_SELECT); volume_change(5, now); return 1; }
    if (code == 114) { if (press == 1) audio_play(SND_SELECT); volume_change(-5, now); return 1; }
    if (code == 113) {
        if (press == 1) audio_play(SND_SELECT);
        if (g_s.vol > 0) {
            g_last_nonzero_vol = g_s.vol;
            if (sys_volume_set(0) == 0) g_s.vol = 0;
            if (press == 1) osd_show(now, 3, 0);
        } else {
            int v = g_last_nonzero_vol > 0 ? g_last_nonzero_vol : 50;
            if (sys_volume_set(v) == 0) g_s.vol = v;
            if (press == 1) osd_show(now, 1, v);
        }
        return 1;
    }
    if (code == 225) { if (press == 1) audio_play(SND_SELECT); brightness_change(10, now); return 1; }
    if (code == 224) { if (press == 1) audio_play(SND_SELECT); brightness_change(-10, now); return 1; }

    if (top()->kind == PAGE_SSH || top()->kind == PAGE_IPINFO ||
        top()->kind == PAGE_STORAGE ||
        top()->kind == PAGE_SNAKE || top()->kind == PAGE_TANK)
        return extra_page_key(code, press, shift, ctrl, caps, now);

    if (top()->kind == PAGE_TERM) {
        if (g_term_exited) {
            if (press == 1) {
                term_stop(&g_term);
                g_term_mode = 0;
                g_term_exited = 0;
                g_term_esc_t0 = 0;
                pop_page();
                audio_play(SND_BACK);
            }
            return 1;
        }
        if (press != 1 && press != 2) return 1;
        if (g_term_search_on) {
            if (press == 1 && code == 1) { g_term_search_on = 0; audio_play(SND_BACK); return 1; }
            if (code == 14 || code == 111) {
                if (g_term_search_n > 0) g_term_search[--g_term_search_n] = 0;
                return 1;
            }
            if (code == 28 || code == 96) {
                if (g_term_search_n > 0) {
                    int dir = shift ? -1 : 1;
                    if (term_search(&g_term, g_term_search, dir)) {
                        toast_set(now, L("已找到: %s", "Found: %s"), g_term_search);
                    } else {
                        toast_set(now, L("未找到: %s", "Not found: %s"), g_term_search);
                    }
                }
                return 1;
            }
            char sc = char_for_key(code, shift, caps);
            if (sc && g_term_search_n < (int)sizeof(g_term_search) - 1) {
                g_term_search[g_term_search_n++] = sc;
                g_term_search[g_term_search_n] = 0;
            }
            return 1;
        }
        if (press == 1 && ctrl && code == 33) { /* Ctrl+F search */
            g_term_search_on = 1;
            g_term_search_n = 0;
            g_term_search[0] = 0;
            audio_play(SND_SELECT);
            return 1;
        }
        if (code == 1) {
            if (press == 1) {
                if (!g_term_esc_t0) g_term_esc_t0 = now;
                term_write(&g_term, "\x1b", 1);
            }
            g_term_blink_t = now; g_term_cursor_on = 1;
            return 1;
        }
        if (code == 104) { if (press == 1) term_scroll_back(&g_term, 1); return 1; }
        if (code == 109) { if (press == 1) term_scroll_back(&g_term, -1); return 1; }
        if (g_term.view_off > 0 && press == 1) term_scroll_reset(&g_term);
        char tbuf[16];
        int tn = term_key_bytes(code, shift, ctrl, caps, tbuf, sizeof(tbuf));
        if (tn > 0) {
            term_write(&g_term, tbuf, (size_t)tn);
            g_term_blink_t = now; g_term_cursor_on = 1;
        }
        return 1;
    }

    Page *p = top();

    if (p->kind == PAGE_TEXT) {
        if (press == 1 && (code == 103 || code == 108 || code == 105 || code == 106 || code == 15))
            audio_play(SND_SWITCH);
        if (code == 1) {
            if (press == 1) {
                secure_zero(g_pending_new_pass, sizeof(g_pending_new_pass));
                if (g_text_kind == TXT_USER_PASS || g_text_kind == TXT_USER_PASS2)
                    secure_zero(g_text_buf, sizeof(g_text_buf));
                secure_zero(g_pending_lock_pass, sizeof(g_pending_lock_pass));
                if (g_text_kind == TXT_LOCK_PASS || g_text_kind == TXT_LOCK_PASS2)
                    secure_zero(g_text_buf, sizeof(g_text_buf));
                audio_play(SND_BACK);
                pop_page();
            }
            return 1;
        }
        if (code == 28 || code == 96) { if (press == 1) audio_play(SND_ENTER); text_apply(now); return 1; }
        if (g_text_cursor < 0) g_text_cursor = 0;
        if (g_text_cursor > g_text_len) g_text_cursor = g_text_len;
        if (press == 1 && ctrl) {
            if (code == 22) { g_text_len = 0; g_text_cursor = 0; g_text_buf[0] = 0; }
            else if (code == 17) {
                int c2 = g_text_cursor;
                while (c2 > 0 && g_text_buf[c2 - 1] == ' ') c2--;
                while (c2 > 0 && g_text_buf[c2 - 1] != ' ') c2--;
                memmove(g_text_buf + c2, g_text_buf + g_text_cursor, (size_t)(g_text_len - g_text_cursor + 1));
                g_text_len -= g_text_cursor - c2;
                g_text_cursor = c2;
            } else if (code == 46) { /* Ctrl+C: copy all */
                snprintf(g_clip, sizeof(g_clip), "%s", g_text_buf);
                audio_play(SND_SELECT);
                return 1;
            } else if (code == 47) { /* Ctrl+V: paste */
                size_t cl = strlen(g_clip), room = (size_t)text_input_limit() - (size_t)g_text_len;
                if (cl > room) cl = room;
                if (cl) {
                    memmove(g_text_buf + g_text_cursor + cl, g_text_buf + g_text_cursor, (size_t)(g_text_len - g_text_cursor + 1));
                    memcpy(g_text_buf + g_text_cursor, g_clip, cl);
                    g_text_cursor += (int)cl; g_text_len += (int)cl;
                }
            } else if (code == 19) { /* Ctrl+R: reveal password */
                g_text_reveal = !g_text_reveal;
            } else if (code == 30) { /* Ctrl+A: home */
                g_text_cursor = 0;
                return 1;
            } else if (code == 18) { /* Ctrl+E: end */
                g_text_cursor = g_text_len;
                return 1;
            }
            g_text_blink = 1; g_text_blink_t = now;
            audio_play(SND_KEY_ENTER);
            return 1;
        }
        if (press == 1 && code == 15) { g_text_reveal = !g_text_reveal; return 1; }
        if (press == 1 || press == 2) {
            if (code == 105) { if (g_text_cursor > 0) g_text_cursor--; g_text_blink = 1; g_text_blink_t = now; return 1; }
            if (code == 106) { if (g_text_cursor < g_text_len) g_text_cursor++; g_text_blink = 1; g_text_blink_t = now; return 1; }
            if (code == 102) { g_text_cursor = 0; g_text_blink = 1; g_text_blink_t = now; return 1; }
            if (code == 107) { g_text_cursor = g_text_len; g_text_blink = 1; g_text_blink_t = now; return 1; }
        }
        if (code == 14 || code == 111) {
            if (press == 1) audio_play(SND_KEY_ENTER);
            if (code == 14) {
                if (g_text_cursor > 0) {
                    memmove(g_text_buf + g_text_cursor - 1, g_text_buf + g_text_cursor, (size_t)(g_text_len - g_text_cursor + 1));
                    g_text_cursor--; g_text_len--;
                }
            } else if (g_text_cursor < g_text_len) {
                memmove(g_text_buf + g_text_cursor, g_text_buf + g_text_cursor + 1, (size_t)(g_text_len - g_text_cursor));
                g_text_len--;
            }
            g_text_blink = 1; g_text_blink_t = now;
            return 1;
        }
        char c = char_for_key(code, shift, caps);
        if (c && g_text_len < text_input_limit()) {
            if (press == 1) audio_play(SND_KEY_ENTER);
            memmove(g_text_buf + g_text_cursor + 1, g_text_buf + g_text_cursor, (size_t)(g_text_len - g_text_cursor + 1));
            g_text_buf[g_text_cursor++] = c;
            g_text_len++;
            g_text_blink = 1; g_text_blink_t = now;
        }
        return 1;
    }

    int rup = (code == 103), rdown = (code == 108), rleft = (code == 105), rright = (code == 106);
    int up = (rup || code == 33);
    int down = (rdown || code == 45);
    int left = (rleft || code == 44);
    int right = (rright || code == 46);
    int enter = (code == 28 || code == 96);
    int esc = (code == 1);
    int back = (code == 14);
    int tab = (code == 15);
    int space = (code == 57);
    int sym = (code == 127); /* KEY_COMPOSE: physical SYM key */

    /* Official launcher cues: switch.wav for movement, enter.wav for
       opening/confirming, key_back.wav for back/cancel. */
    if (press == 1) {
        if (enter) audio_play(SND_ENTER);
        else if (esc || back) audio_play(SND_BACK);
        else if (up || down || left || right || tab) audio_play(SND_SWITCH);
    }

    switch (p->kind) {
    case PAGE_HOME:
        if (g_move_mode) {
            if ((left || right) && (press == 1 || press == 2)) {
                int dir = right ? 1 : -1;
                if (!move_mode_shift(g_move_app, dir)) audio_play(SND_BLOCKED);
                return 1;
            }
            if ((code == 14 || code == 111) && press == 1) {
                int ai = g_move_app;
                if (ai >= 0 && car_index_of(ai) >= 0) {
                    carousel_remove(ai);
                    g_move_mode = 0; g_move_app = -1;
                    if (g_car_n > 0) {
                        if (g_home_target < 0) g_home_target = 0;
                        if (g_home_target >= g_car_n) g_home_target = g_car_n - 1;
                        g_home_sel = g_home_target;
                        g_car_pos = (float)g_home_target;
                        g_car_start = (float)g_home_target;
                    }
                    g_car_anim = 0; g_car_vel = 0;
                    apps_state_save();
                    rebuild_drawer();
                    audio_play(SND_BACK);
                    toast_set(now, "%s", L("已从滑动窗口移除", "Removed from carousel"));
                }
                return 1;
            }
            if (enter && press == 1) { finish_move_mode(now); return 1; }
            if ((esc || back) && press == 1) { cancel_move_mode(); return 1; }
            return 1;
        }
        if (g_bar_edit_open) {
            if (up) { g_bar_edit_sel = (g_bar_edit_sel + QS_TOTAL - 1) % QS_TOTAL; return 1; }
            if (down) { g_bar_edit_sel = (g_bar_edit_sel + 1) % QS_TOTAL; return 1; }
            if (left) { bar_edit_move(-1); return 1; }
            if (right) { bar_edit_move(1); return 1; }
            if (space && press == 1) {
                int id = cfg_bar_order[g_bar_edit_sel];
                if (id == QS_SETTINGS || id == QS_CLOCK) {
                    audio_play(SND_BLOCKED);
                } else {
                    cfg_bar_on[g_bar_edit_sel] = !cfg_bar_on[g_bar_edit_sel];
                    cfg_save();
                    audio_play(SND_SELECT);
                }
                return 1;
            }
            if (esc || back || tab || sym) {
                if (press == 1) {
                    if (sym) audio_play(SND_BACK);
                    g_bar_edit_open = 0;
                    g_bar_focus = 0;
                    cfg_save();
                }
                return 1;
            }
            return 1;
        }
        if (sym && press == 1 && !g_quick_closing && !g_app_menu_open && !g_drawer_open && !g_quick_kind) {
            g_bar_focus = 0;
            g_bar_edit_open = 1;
            g_bar_edit_sel = 0;
            audio_play(SND_SELECT);
            return 1;
        }
        if (g_quick_closing) {
            if (g_quick_anim <= 0.0f) { g_quick_kind = 0; g_quick_closing = 0; }
            return 1;
        }
        if (g_app_menu_open) {
            int m = app_menu_count();
            if (up && g_app_menu_sel > 0) { g_app_menu_sel--; return 1; }
            if (down && g_app_menu_sel < m - 1) { g_app_menu_sel++; return 1; }
            if (enter) { app_menu_perform(g_app_menu_sel, now); return 1; }
            if (esc || back || tab) { g_app_menu_open = 0; return 1; }
            return 1;
        }
        if (g_drawer_open) {
            int n = drawer_count();
            if (n > 0) g_drawer_sel = clampi(g_drawer_sel, 0, n - 1);
            int is_back = (code == 14 || code == 111);
            if (press == 1 && (esc || is_back)) {
                g_drawer_open = 0;
                g_drawer_sel = 0;
                return 1;
            }
            if (n > 0) {
                if (left && g_drawer_sel > 0) { g_drawer_sel--; g_drawer_t0 = now; return 1; }
                if (right && g_drawer_sel < n - 1) { g_drawer_sel++; g_drawer_t0 = now; return 1; }
                if (up) {
                    if (g_drawer_sel >= 5) { g_drawer_sel -= 5; g_drawer_t0 = now; }
                    else { g_drawer_open = 0; g_drawer_sel = 0; }
                    return 1;
                }
                if (down) {
                    int target = g_drawer_sel + 5;
                    if (target >= n) target = n - 1;
                    g_drawer_sel = target;
                    g_drawer_t0 = now;
                    return 1;
                }
                if (space && press == 1) {
                    if (!g_lp_state) {
                        g_lp_state = 1;
                        g_lp_code = 57;
                        g_lp_app = drawer_app_at(g_drawer_sel);
                        g_lp_surface = 2;
                        g_lp_t0 = now;
                        g_lp_ui_next = now + 100;
                    }
                    return 1;
                }
                if (enter && press == 1) {
                    int app = drawer_app_at(g_drawer_sel);
                    g_drawer_open = 0;
                    g_drawer_sel = 0;
                    home_activate(app, now);
                    return 1;
                }
            }
            if (tab) { g_drawer_open = 0; g_drawer_sel = 0; if (cfg_tab_bar) g_bar_focus = QS_SETTINGS; return 1; }
            return 1;
        }

        if (g_quick_kind) {
            int qk = g_quick_kind;
            if (qk == QS_BRIGHT || qk == QS_VOL) {
                if (left) {
                    if (qk == QS_VOL) volume_change(-5, now);
                    else brightness_change(-5, now);
                    return 1;
                }
                if (right) {
                    if (qk == QS_VOL) volume_change(5, now);
                    else brightness_change(5, now);
                    return 1;
                }
                if (up) { g_quick_kind = qs_cycle(qk, -1); g_quick_row = 0; return 1; }
                if (down) { g_quick_kind = qs_cycle(qk, 1); g_quick_row = 0; return 1; }
                if (enter || esc || back || tab) {
                    quick_close_start(now);
                    if (tab) g_bar_focus = 0;
                    return 1;
                }
                return 1;
            }
            if (qk == QS_WIFI) {
                if (up && g_quick_row > 0) { g_quick_row--; return 1; }
                if (down && g_quick_row < 1) { g_quick_row++; return 1; }
                if (g_quick_row == 0 && (left || right || enter)) {
                    int on = !g_s.wifi_en;
                    item_toggle_set(IT_WIFI_EN, on, now);
                    if (!on) { g_s.wifi_conn = 0; g_s.ssid[0] = 0; }
                    status_refresh_light();
                    return 1;
                }
                if (enter && g_quick_row == 1) {
                    g_quick_kind = 0; g_quick_closing = 0; g_quick_anim = 0; g_bar_focus = 0;
                    open_wifi(now);
                    return 1;
                }
                if (esc || back || tab) {
                    quick_close_start(now);
                    if (tab) g_bar_focus = 0;
                    return 1;
                }
                return 1;
            }
            if (qk == QS_BT) {
                if (up && g_quick_row > 0) { g_quick_row--; return 1; }
                if (down && g_quick_row < 2) { g_quick_row++; return 1; }
                if (g_quick_row == 0 && (left || right || enter)) {
                    int on = !(g_s.bt.present && g_s.bt.powered);
                    item_toggle_set(IT_BT_POWER, on, now);
                    return 1;
                }
                if (enter && (g_quick_row == 1 || g_quick_row == 2)) {
                    int scan = (g_quick_row == 2);
                    g_quick_kind = 0; g_quick_closing = 0; g_quick_anim = 0; g_bar_focus = 0;
                    open_bt_list(scan, now);
                    return 1;
                }
                if (esc || back || tab) {
                    quick_close_start(now);
                    if (tab) g_bar_focus = 0;
                    return 1;
                }
                return 1;
            }
            if (qk == QS_BATT) {
                if (enter) {
                    g_quick_kind = 0; g_quick_closing = 0; g_quick_anim = 0; g_bar_focus = 0;
                    open_info(INFO_BATTERY, now);
                    return 1;
                }
                if (esc || back || tab) {
                    quick_close_start(now);
                    if (tab) g_bar_focus = 0;
                    return 1;
                }
                return 1;
            }
            if (qk == QS_POWER) {
                if (up && g_quick_row > 0) { g_quick_row--; return 1; }
                if (down && g_quick_row < 2) { g_quick_row++; return 1; }
                if (enter) {
                    int row = g_quick_row;
                    g_quick_kind = 0; g_quick_closing = 0; g_quick_anim = 0; g_bar_focus = 0;
                    if (row == 0) enter_lock(now);
                    else if (row == 1) open_confirm(CA_REBOOT);
                    else open_confirm(CA_SHUTDOWN);
                    return 1;
                }
                if (esc || back || tab) {
                    quick_close_start(now);
                    if (tab) g_bar_focus = 0;
                    return 1;
                }
                return 1;
            }
            if (qk == QS_CLOCK) {
                if (enter) {
                    g_quick_kind = 0; g_quick_closing = 0; g_quick_anim = 0; g_bar_focus = 0;
                    open_info(INFO_TIME, now);
                    return 1;
                }
                if (esc || back || tab) {
                    quick_close_start(now);
                    if (tab) g_bar_focus = 0;
                    return 1;
                }
                return 1;
            }
            quick_close_start(now);
            return 1;
        }

        if (g_bar_focus) {
            if (left) { g_bar_focus = qs_cycle(g_bar_focus, -1); return 1; }
            if (right) { g_bar_focus = qs_cycle(g_bar_focus, 1); return 1; }
            if (enter) { quick_open_panel(g_bar_focus, now); return 1; }
            if (esc || back || down || tab) { g_bar_focus = 0; return 1; }
            return 1;
        }

        if (tab) { if (cfg_tab_bar) g_bar_focus = QS_SETTINGS; return 1; }
        if (up && !cfg_tab_bar) { g_bar_focus = QS_SETTINGS; return 1; }
        if (down && g_app_n > 0 && g_draw_n > 0) {
            /* Entering the drawer always starts at the first app of page 1. */
            g_drawer_open = 1;
            g_drawer_anim = 0.0f;
            g_drawer_sel = 0;
            g_drawer_t0 = now;
            return 1;
        }
        if (left || right) {
            int dir = right ? 1 : -1;
            if (press == 1) {
                car_move(dir, now);
                g_car_hold_dir = dir;
                g_car_hold_code = code;
                g_car_hold_next = now + CAR_HOLD_MS;
            }
            /* press==2 is the fast generic key repeat; the carousel uses its
             * own 0.5 s timer so held Left/Right advance at a steady pace. */
            return 1;
        }
        if (space && press == 1 && g_car_n > 0) {
            if (!g_lp_state) {
                int selpos = clampi(g_home_sel, 0, g_car_n - 1);
                g_lp_state = 1;
                g_lp_code = 57;
                g_lp_app = g_car_ids[selpos];
                g_lp_surface = 1;
                g_lp_t0 = now;
                g_lp_ui_next = now + 100;
            }
            return 1;
        }
        if (enter && press == 1 && g_car_n > 0) {
            int selpos = clampi(g_home_sel, 0, g_car_n - 1);
            home_activate(g_car_ids[selpos], now);
            return 1;
        }
        return 0;

    case PAGE_CATS:
        if (up || (tab && shift)) {
            if (p->sel > 0) p->sel--;
            else { p->sel = CAT_COUNT - 1; p->top = CAT_COUNT > UI_ROWS ? CAT_COUNT - UI_ROWS : 0; }
            if (p->sel < p->top) p->top = p->sel;
            return 1;
        }
        if (down || (tab && !shift)) {
            if (p->sel < CAT_COUNT - 1) p->sel++;
            else { p->sel = 0; p->top = 0; }
            if (p->sel >= p->top + UI_ROWS) p->top = p->sel - UI_ROWS + 1;
            return 1;
        }
        if (enter || (right && press == 1)) {
            if (code == 106 || code == 46) { g_held_key = 0; g_held_count = 0; }
            open_items(p->sel, now);
            return 1;
        }
        if (esc || back) { pop_page(); return 1; }
        return 0;

    case PAGE_ITEMS: {
        int cnt = g_cat_items[p->cat].n;
        if (up || (tab && shift)) {
            if (p->sel > 0) p->sel--;
            else { p->sel = cnt > 0 ? cnt - 1 : 0; p->top = cnt > UI_ROWS ? cnt - UI_ROWS : 0; }
            if (p->sel < p->top) p->top = p->sel;
            return 1;
        }
        if (down || (tab && !shift)) {
            if (p->sel < cnt - 1) p->sel++;
            else { p->sel = 0; p->top = 0; }
            if (p->sel >= p->top + UI_ROWS) p->top = p->sel - UI_ROWS + 1;
            return 1;
        }
        if (left) { if (p->sel < cnt) item_adjust(p, -1, press, now); return 1; }
        if (right) {
            if (p->sel < cnt) {
                const ItemDef *it = &g_cat_items[p->cat].items[p->sel];
                if (item_has_right_arrow(it)) {
                    /* Text editors and page/action entries open on Right; choices adjust. */
                    if (press == 1) {
                        g_held_key = 0;
                        g_held_count = 0;
                        item_enter(p, now);
                    }
                } else {
                    item_adjust(p, +1, press, now);
                }
            }
            return 1;
        }
        if (enter) { if (p->sel < cnt) item_enter(p, now); return 1; }
        if (esc || back) {
            status_refresh_heavy(now, 0);
            pop_page();
            return 1;
        }
        return 0;
    }

    case PAGE_CHOICE: {
        const ItemDef *it = &g_cat_items[p->cat].items[p->item_idx];
        int cnt = item_choice_count(it->id);
        if (up || (tab && shift)) {
            if (p->sel > 0) p->sel--;
            else { p->sel = cnt > 0 ? cnt - 1 : 0; p->top = cnt > UI_ROWS ? cnt - UI_ROWS : 0; }
            if (p->sel < p->top) p->top = p->sel;
            return 1;
        }
        if (down || (tab && !shift)) {
            if (p->sel < cnt - 1) p->sel++;
            else { p->sel = 0; p->top = 0; }
            if (p->sel >= p->top + UI_ROWS) p->top = p->sel - UI_ROWS + 1;
            return 1;
        }
        if (enter || (right && press == 1)) {
            if (code == 106 || code == 46) { g_held_key = 0; g_held_count = 0; }
            item_choice_set(it->id, p->sel, now);
            pop_page();
            return 1;
        }
        if (esc || back) { pop_page(); return 1; }
        return 0;
    }

    case PAGE_INFO:
        if (up && p->top > 0) { p->top--; return 1; }
        if (down) {
            int total = (p->info_kind == INFO_DEVICE) ? 9 : g_info_n;
            int mt = total > UI_INFO_ROWS ? total - UI_INFO_ROWS : 0;
            if (p->top < mt) { p->top++; return 1; }
        }
        if (esc || back) { pop_page(); return 1; }
        return 0;

    case PAGE_WIFI:
        if (left || right) {
            int nt = right ? 1 : 0;
            if (g_wifi_tab != nt) {
                g_wifi_tab = nt;
                if (nt) wifi_saved_reload(); else wifi_reload();
            }
            return 1;
        }
        if (!g_s.wifi_en) {
            if (esc || back) { pop_page(); return 1; }
            return 0;
        }
        if (g_wifi_tab == 1) {
            if (g_wsaved_n > 0) {
                if (g_wsaved_sel < 0) g_wsaved_sel = 0;
                if (up) {
                    if (g_wsaved_sel > 0) g_wsaved_sel--;
                    else { g_wsaved_sel = g_wsaved_n - 1; g_wsaved_top = g_wsaved_n > UI_ROWS ? g_wsaved_n - UI_ROWS : 0; }
                    if (g_wsaved_sel < g_wsaved_top) g_wsaved_top = g_wsaved_sel;
                    return 1;
                }
                if (down) {
                    if (g_wsaved_sel < g_wsaved_n - 1) g_wsaved_sel++;
                    else { g_wsaved_sel = 0; g_wsaved_top = 0; }
                    if (g_wsaved_sel >= g_wsaved_top + UI_ROWS) g_wsaved_top = g_wsaved_sel - UI_ROWS + 1;
                    return 1;
                }
                if (enter && g_wsaved_sel >= 0 && g_wsaved_sel < g_wsaved_n) {
                    do_wifi_activate(&g_wsaved[g_wsaved_sel], now);
                    return 1;
                }
                if (space && g_wsaved_sel >= 0 && g_wsaved_sel < g_wsaved_n) {
                    snprintf(g_confirm_id, sizeof(g_confirm_id), "%s", g_wsaved[g_wsaved_sel].uuid);
                    snprintf(g_confirm_name, sizeof(g_confirm_name), "%s", g_wsaved[g_wsaved_sel].name);
                    open_confirm(CA_WIFI_FORGET);
                    return 1;
                }
            }
            if (esc || back) { g_wifi_pending = 0; pop_page(); return 1; }
            return 0;
        }
        if (space) {
            sys_wifi_rescan_async();
            g_wifi_pending = 1;
            g_wifi_t = now + 1400;
            audio_play(SND_SELECT);
            toast_set(now, "%s", L("正在扫描 Wi-Fi…", "Scanning Wi-Fi…"));
            return 1;
        }
        if (g_wifi_n > 0) {
            if (g_wifi_sel < 0) g_wifi_sel = 0;
            if (up) {
                if (g_wifi_sel > 0) g_wifi_sel--;
                else { g_wifi_sel = g_wifi_n - 1; g_wifi_top = g_wifi_n > UI_ROWS ? g_wifi_n - UI_ROWS : 0; }
                if (g_wifi_sel < g_wifi_top) g_wifi_top = g_wifi_sel;
                return 1;
            }
            if (down) {
                if (g_wifi_sel < g_wifi_n - 1) g_wifi_sel++;
                else { g_wifi_sel = 0; g_wifi_top = 0; }
                if (g_wifi_sel >= g_wifi_top + UI_ROWS) g_wifi_top = g_wifi_sel - UI_ROWS + 1;
                return 1;
            }
        }
        if (enter && g_wifi_sel >= 0 && g_wifi_sel < g_wifi_n) {
            WifiNet *w = &g_wifi[g_wifi_sel];
            if (w->in_use) { toast_set(now, L("已连接到 %s", "Connected to %s"), w->ssid); return 1; }
            snprintf(g_pending_ssid, sizeof(g_pending_ssid), "%s", w->ssid);
            if (w->secure) {
                open_text(TXT_WIFI_PASS, L("输入密码", "Password"), w->ssid, "",
                          L("输入 Wi-Fi 密码后按 OK 连接", "Enter password and press OK"), now);
            } else {
                char s2[64];
                snprintf(s2, sizeof(s2), "%s", w->ssid);
                do_wifi_connect(s2, "", now);
            }
            return 1;
        }
        if (esc || back) { g_wifi_pending = 0; pop_page(); return 1; }
        return 0;

    case PAGE_BT:
        if (g_bt_n > 0) {
            if (g_bt_sel < 0) g_bt_sel = 0;
            if (up) {
                if (g_bt_sel > 0) g_bt_sel--;
                else { g_bt_sel = g_bt_n - 1; g_bt_top = g_bt_n > UI_ROWS ? g_bt_n - UI_ROWS : 0; }
                if (g_bt_sel < g_bt_top) g_bt_top = g_bt_sel;
                return 1;
            }
            if (down) {
                if (g_bt_sel < g_bt_n - 1) g_bt_sel++;
                else { g_bt_sel = 0; g_bt_top = 0; }
                if (g_bt_sel >= g_bt_top + UI_ROWS) g_bt_top = g_bt_sel - UI_ROWS + 1;
                return 1;
            }
            if (space && g_bt_sel >= 0 && g_bt_sel < g_bt_n && !g_bt_mode) {
                snprintf(g_confirm_id, sizeof(g_confirm_id), "%s", g_bt[g_bt_sel].mac);
                snprintf(g_confirm_name, sizeof(g_confirm_name), "%s", g_bt[g_bt_sel].name);
                open_confirm(CA_BT_REMOVE);
                return 1;
            }
        }
        if (enter && g_bt_sel >= 0 && g_bt_sel < g_bt_n) {
            if (g_bt_sel == g_bt_connected_idx) do_bt_disconnect(g_bt_sel, now);
            else do_bt_connect(g_bt_sel, now);
            return 1;
        }
        if (esc || back) { pop_page(); return 1; }
        return 0;

    case PAGE_TIMESET:
        if (up) {
            if (g_ts_field > 0) g_ts_field--;
            else { g_ts_field = 4; p->top = 5 > UI_ROWS ? 5 - UI_ROWS : 0; }
            if (g_ts_field < p->top) p->top = g_ts_field;
            return 1;
        }
        if (down) {
            if (g_ts_field < 4) g_ts_field++;
            else { g_ts_field = 0; p->top = 0; }
            if (g_ts_field >= p->top + UI_ROWS) p->top = g_ts_field - UI_ROWS + 1;
            return 1;
        }
        if (left || right) {
            int dir = right ? 1 : -1;
            int v = g_ts_vals[g_ts_field];
            int lo = 1, hi = 31;
            switch (g_ts_field) {
            case 0: lo = 2000; hi = 2099; break;
            case 1: lo = 1; hi = 12; break;
            case 2: lo = 1; hi = days_in_month(g_ts_vals[0], g_ts_vals[1]); break;
            case 3: lo = 0; hi = 23; break;
            case 4: lo = 0; hi = 59; break;
            }
            v += dir;
            if (v < lo) v = hi;
            if (v > hi) v = lo;
            g_ts_vals[g_ts_field] = v;
            int md = days_in_month(g_ts_vals[0], g_ts_vals[1]);
            if (g_ts_vals[2] > md) g_ts_vals[2] = md;
            return 1;
        }
        if (enter) {
            /* Official flow: ask "Write RTC?" before applying. */
            open_confirm(CA_TIME);
            return 1;
        }
        if (esc || back) { pop_page(); return 1; }
        return 0;

    case PAGE_CONFIRM:
        if (left || right) { p->sel = !p->sel; return 1; }
        if (enter) {
            if (p->sel == 1) {
                int act = p->confirm_action;
                pop_page();
                confirm_execute(act, now);
            } else pop_page();
            return 1;
        }
        if (esc || back) { pop_page(); return 1; }
        return 0;
    }
    return 0;
}

/* ======================== timers ======================== */
static int longpress_ring_active(long long *t0, int *dur)
{
    if (g_locked) return 0;
    if (g_lock_hold_active) { *t0 = g_lock_hold_t0; *dur = LOCK_HOLD_MS; return 1; }
    if (g_lp_state == 1) { *t0 = g_lp_t0; *dur = LP_APP_MS; return 1; }
    if (top()->kind == PAGE_TERM && !g_term_exited && g_term_esc_t0) {
        *t0 = g_term_esc_t0; *dur = LP_HOLD_MS; return 1;
    }
    return 0;
}

int app_power_save_active(void)
{
    return g_locked || g_screen_off;
}

int app_screen_off_active(void)
{
    return g_screen_off;
}

int app_tick(long long now)
{
    int dirty = 0;
    if (g_locked && g_screen_off) return 0;
    if (g_move_mode) dirty = 1;
    if (g_drawer_open && !g_app_menu_open && drawer_marquee_active()) dirty = 1;
    if (g_car_anim) {
        car_eval(now);
        dirty = 1;
    }
    /* home Space long-press -> move mode */
    if (g_lp_state == 1 && now - g_lp_t0 >= LP_APP_MS) {
        int app = g_lp_app;
        if (app >= 0 && app < g_app_n && car_index_of(app) >= 0) {
            start_move_mode(app, now);
            audio_play(SND_SELECT);
        } else {
            g_lp_state = 2; /* consume the eventual release */
            audio_play(SND_BLOCKED);
            toast_set(now, "%s", L("请先加入滑动窗口", "Add to carousel first"));
        }
        dirty = 1;
    }
    {
        long long rt0; int rdur;
        if (longpress_ring_active(&rt0, &rdur)) {
            if (now - rt0 >= 100 && now >= g_lp_ui_next) {
                g_lp_ui_next = now + 100;
                dirty = 1;
            }
        }
    }
    /* panel animations */
    if (g_last_ts == 0) g_last_ts = now;
    float adt = (float)(now - g_last_ts) / 1000.0f;
    g_last_ts = now;
    if (adt < 0.0f) adt = 0.0f;
    if (adt > 0.05f) adt = 0.05f;
    float dtarget = g_drawer_open ? 1.0f : 0.0f;
    if (fabsf(g_drawer_anim - dtarget) > 0.001f) {
        float step = adt / 0.16f;
        if (g_drawer_anim < dtarget) { g_drawer_anim += step; if (g_drawer_anim > dtarget) g_drawer_anim = dtarget; }
        else { g_drawer_anim -= step; if (g_drawer_anim < dtarget) g_drawer_anim = dtarget; }
        dirty = 1;
    }
    float qtarget = (g_quick_kind && !g_quick_closing) ? 1.0f : 0.0f;
    if (fabsf(g_quick_anim - qtarget) > 0.001f) {
        float step = adt / 0.13f;
        if (g_quick_anim < qtarget) { g_quick_anim += step; if (g_quick_anim > qtarget) g_quick_anim = qtarget; }
        else { g_quick_anim -= step; if (g_quick_anim < qtarget) g_quick_anim = qtarget; }
        dirty = 1;
    }
    if (g_quick_closing && g_quick_anim <= 0.001f) {
        g_quick_kind = 0;
        g_quick_closing = 0;
        g_quick_row = 0;
        dirty = 1;
    }
    if (g_locked) {
        if (g_lock_pass_wrong && now - g_lock_pass_wrong_t0 >= 1800) {
            g_lock_pass_wrong = 0;
            dirty = 1;
        }
        if (g_lock_shake_t0 > 0) {
            if (now - g_lock_shake_t0 >= LOCK_SHAKE_MS) g_lock_shake_t0 = 0;
            dirty = 1;
        }
        if (!g_screen_off) {
            int delay = cfg_screen_off_delay_seconds();
            if (delay >= 0 && now - g_lock_t0 >= (long long)delay * 1000) {
                enter_screen_off(now);
                dirty = 1;
            }
        }
        if (!g_screen_off) {
            struct tm tm;
            sys_localtime(&tm);
            char clk[16];
            snprintf(clk, sizeof(clk), "%02d:%02d", tm.tm_hour, tm.tm_min);
            if (strcmp(clk, g_last_clk_str) != 0) {
                snprintf(g_last_clk_str, sizeof(g_last_clk_str), "%s", clk);
                dirty = 1;
            }
        }
        return dirty;
    }
    if (top()->kind == PAGE_SNAKE && g_snake.state == SNAKE_PLAY && now >= g_snake.next) {
        snake_tick(now);
        dirty = 1;
    }
    if (top()->kind == PAGE_TANK && !g_tank.over && !g_tank.help && now >= g_tank.next) {
        tank_tick(now);
        dirty = 1;
    }
    if (top()->kind == PAGE_IPINFO && now >= g_ip_next) {
        ip_refresh(top());
        g_ip_next = now + 1000;
        dirty = 1;
    }
    if (top()->kind == PAGE_TERM) {
        if (!g_sim && g_term.running) {
            if (term_read(&g_term)) dirty = 1;
            if (term_poll_exit(&g_term)) {
                g_term_exited = 1;
                g_term_esc_t0 = 0;
                term_feed(&g_term, "\r\n-- Press any key to exit --\r\n", 32);
                dirty = 1;
            }
            if (!g_term_exited && g_term_esc_t0 && now - g_term_esc_t0 >= LP_HOLD_MS) {
                int was_running = g_term.running;
                term_stop(&g_term);
                g_term_mode = 0;
                g_term_exited = 0;
                g_term_esc_t0 = 0;
                pop_page();
                if (was_running) toast_set(now, "%s", L("已退出终端", "Terminal closed"));
                dirty = 1;
            }
            if (!g_term_exited && now - g_term_blink_t >= 500) {
                g_term_blink_t = now;
                g_term_cursor_on = !g_term_cursor_on;
                dirty = 1;
            }
        } else if (!g_sim && g_term_exited && !g_term_cursor_on) {
            g_term_cursor_on = 1;
            dirty = 1;
        }
    }
    /* clock minute */
    {
        struct tm tm;
        sys_localtime(&tm);
        char clk[16];
        snprintf(clk, sizeof(clk), "%02d:%02d", tm.tm_hour, tm.tm_min);
        if (strcmp(clk, g_last_clk_str) != 0) {
            snprintf(g_last_clk_str, sizeof(g_last_clk_str), "%s", clk);
            dirty = 1;
        }
    }
    /* toast */
    if (g_toast_until && now >= g_toast_until) { g_toast_until = 0; dirty = 1; }
    /* text cursor blink */
    if (top()->kind == PAGE_TEXT) {
        if (now - g_text_blink_t >= 500) {
            g_text_blink_t = now;
            g_text_blink = !g_text_blink;
            dirty = 1;
        }
    }
    /* wifi scan pending */
    if (g_wifi_pending && now >= g_wifi_t) {
        g_wifi_pending = 0;
        if (top()->kind == PAGE_WIFI) { wifi_reload(); dirty = 1; }
    }
    /* one deferred heavy refresh after the first frame is on screen */
    if (g_boot_heavy_at && now >= g_boot_heavy_at) {
        g_boot_heavy_at = 0;
        status_refresh_heavy(now, 1);
        dirty = 1;
    }
    /* periodic heavy status; defer while the carousel animates / keys are
     * active so synchronous helper commands never cause motion hitching */
    if (now - g_heavy_ts >= 8000 && !g_car_hold_dir && !g_car_anim &&
        now - g_last_activity >= 1000) {
        status_refresh_heavy(now, 0);
        dirty = 1;
    }
    if (now - g_light_ts >= 1000) {
        int ob = g_s.bat.pct, oe = g_s.wifi_en, ou = g_s.wlan_up, oc = g_s.wlan_carrier;
        int o55 = g_s.ext5v, og5 = g_s.grove5v, obr = g_s.bright;
        g_light_ts = now;
        status_refresh_light();
        if (ob != g_s.bat.pct || oe != g_s.wifi_en || ou != g_s.wlan_up ||
            oc != g_s.wlan_carrier || o55 != g_s.ext5v || og5 != g_s.grove5v ||
            obr != g_s.bright)
            dirty = 1;
    }
    /* OSD fade-in/out and expiry */
    if (g_osd_kind) {
        if (now >= g_osd_until) {
            g_osd_kind = 0;
            dirty = 1;
        } else if (now - g_osd_t0 < 140 || g_osd_until - now < 280) {
            dirty = 1;
        }
    }
    /* pick up apps installed by the Store while the launcher stays in the background */
    static long long app_scan_ts = 0;
    if (now - app_scan_ts >= 800) {
        app_scan_ts = now;
        if (top()->kind == PAGE_HOME && !g_app_menu_open && !g_move_mode && apps_refresh_if_changed()) dirty = 1;
    }
    /* carousel long-press: steady 0.5 s movement while Left/Right is held */
    if (g_car_hold_dir) {
        if (top()->kind == PAGE_HOME && !g_move_mode && !g_bar_edit_open &&
            !g_quick_kind && !g_quick_closing && !g_app_menu_open &&
            !g_drawer_open && !g_bar_focus && !g_locked && !g_help_open) {
            if (now >= g_car_hold_next) {
                car_move(g_car_hold_dir, now);
                g_car_hold_next = now + CAR_HOLD_MS;
                dirty = 1;
            }
        } else {
            g_car_hold_dir = 0;
            g_car_hold_code = 0;
            g_car_hold_next = 0;
        }
    }
    /* key auto-repeat with acceleration */
    if (g_held_key && now >= g_held_next) {
        int c = g_held_key;
        if (g_held_count < 120) {
            app_key(c, 2, 0, 0, 0, 0);
            g_held_count++;
            long long iv = 170 - (long long)g_held_count * 12;
            if (iv < 55) iv = 55;
            g_held_next = now + iv;
            dirty = 1;
        } else {
            g_held_key = 0;
        }
    }
    /* idle timeout locks the screen; screen-off follows after the lock delay */
    int lock_secs = cfg_lock_seconds();
    if (lock_secs > 0 && !g_locked && !g_screen_off &&
        now - g_last_activity >= (long long)lock_secs * 1000) {
        enter_lock(now);
        dirty = 1;
    }
    if (g_locked && !g_screen_off) {
        int delay = cfg_screen_off_delay_seconds();
        if (delay >= 0 && now - g_lock_t0 >= (long long)delay * 1000) {
            enter_screen_off(now);
            dirty = 1;
        }
    }
    /* long-press lock key on the clean home screen */
    if (g_lock_hold_active) {
        if (!g_locked && now >= g_lock_hold_t0 + LOCK_HOLD_MS) {
            g_lock_hold_active = 0;
            g_lock_hold_code = 0;
            g_lock_hold_t0 = 0;
            enter_lock(now);
            dirty = 1;
        } else if (!g_locked) {
            dirty = 1;
        }
    }
    return dirty;
}

int app_poll_ms(long long now)
{
    if (g_locked && g_screen_off) return 600000; /* screen off: no periodic work */
    if (g_car_anim) return 16;
    long long next = 1000;
    if (g_help_open) next = 200;
    if (g_osd_kind && now < g_osd_until) next = 30;
    if (g_boot_heavy_at) {
        long long rem = g_boot_heavy_at - now;
        if (rem < 1) rem = 1;
        if (rem < next) next = rem;
    }
    if (g_move_mode) next = 30;
    if (g_drawer_open && !g_app_menu_open && drawer_marquee_active() && next > 50) next = 50;
    {
        long long rt0; int rdur;
        if (longpress_ring_active(&rt0, &rdur)) {
            long long rem = g_lp_ui_next - now;
            if (now - rt0 < 100) rem = rt0 + 100 - now;
            if (rem < 16) rem = 16;
            if (rem < next) next = rem;
            if (g_lp_state == 1) {
                long long comp = g_lp_t0 + LP_APP_MS - now;
                if (comp < 16) comp = 16;
                if (comp < next) next = comp;
            }
        }
    }
    float dtarget = g_drawer_open ? 1.0f : 0.0f;
    float qtarget = (g_quick_kind && !g_quick_closing) ? 1.0f : 0.0f;
    if (fabsf(g_drawer_anim - dtarget) > 0.001f || fabsf(g_quick_anim - qtarget) > 0.001f ||
        (g_quick_closing && g_quick_kind)) return 16;
    if (g_car_hold_dir) {
        long long rem = g_car_hold_next - now;
        if (rem < 1) rem = 1;
        if (rem < next) next = rem;
    }
    if (g_held_key) {
        long long rem = g_held_next - now;
        if (rem < 1) rem = 1;
        if (rem < next) next = rem;
    }
    if (top()->kind == PAGE_TERM && !g_locked) {
        if (!g_sim && g_term.running) {
            if (next > 30) next = 30;
        } else {
            long long rem = 500 - ((now - g_term_blink_t) % 500);
            if (rem < 16) rem = 16;
            if (rem < next) next = rem;
        }
    }
    if (top()->kind == PAGE_SNAKE && g_snake.state == SNAKE_PLAY) {
        long long rem = g_snake.next - now;
        if (rem < 16) rem = 16;
        if (rem < next) next = rem;
    }
    if (top()->kind == PAGE_TANK && !g_tank.over && !g_tank.help) {
        long long rem = g_tank.next - now;
        if (rem < 16) rem = 16;
        if (rem < next) next = rem;
    }
    if (top()->kind == PAGE_IPINFO) {
        long long rem = g_ip_next - now;
        if (rem < 16) rem = 16;
        if (rem < next) next = rem;
    }
    if (g_locked) {
        long long best = 60000; /* lock clock refresh (minute boundary) */
        struct tm tm;
        sys_localtime(&tm);
        long long minute_rem = (long long)(60 - tm.tm_sec) * 1000;
        if (minute_rem < 16) minute_rem = 16;
        if (minute_rem < best) best = minute_rem;
        if (g_lock_shake_t0 > 0) {
            long long rem = g_lock_shake_t0 + LOCK_SHAKE_MS - now;
            if (rem < 16) rem = 16;
            if (rem < best) best = rem;
        }
        if (g_lock_pass_wrong) {
            long long rem = g_lock_pass_wrong_t0 + 1800 - now;
            if (rem < 16) rem = 16;
            if (rem < best) best = rem;
        }
        if (!g_screen_off) {
            int delay = cfg_screen_off_delay_seconds();
            if (delay >= 0) {
                long long rem = g_lock_t0 + (long long)delay * 1000 - now;
                if (rem < 16) rem = 16;
                if (rem < best) best = rem;
            }
        }
        return (int)best;
    }
    if (g_lock_hold_active) {
        long long rem = g_lock_hold_t0 + LOCK_HOLD_MS - now;
        if (rem < 16) rem = 16;
        if (rem < next) next = rem;
    }
    if (top()->kind == PAGE_TEXT) {
        long long rem = 500 - (now % 500);
        if (rem < 20) rem = 20;
        if (rem < next) next = rem;
    }
    if (g_toast_until) {
        long long rem = g_toast_until - now;
        if (rem < 16) rem = 16;
        if (rem < next) next = rem;
    }
    if (g_wifi_pending) {
        long long rem = g_wifi_t - now;
        if (rem < 16) rem = 16;
        if (rem < next) next = rem;
    }
    if (now - g_light_ts >= 1000) next = 16;
    int lock_secs = cfg_lock_seconds();
    if (lock_secs > 0 && !g_locked && !g_screen_off) {
        long long deadline = g_last_activity + (long long)lock_secs * 1000;
        long long rem = deadline - now;
        if (rem < 16) rem = 16;
        if (rem < next) next = rem;
    }
    if (next < 16) next = 16;
    return (int)next;
}

/* ======================== rendering ======================== */
static void draw_osd(long long now)
{
    if (!g_osd_kind || now >= g_osd_until || g_locked) return;
    float elapsed = (float)(now - g_osd_t0);
    float alpha = 1.0f;
    if (elapsed < 140.0f) alpha = elapsed / 140.0f;
    long long rem = g_osd_until - now;
    if (rem < 280) alpha = (float)rem / 280.0f;
    if (alpha < 0.0f) alpha = 0.0f;
    if (alpha > 1.0f) alpha = 1.0f;
    uint8_t a = (uint8_t)(alpha * 255.0f);
    const float x = 62.0f, y = 106.0f, w = 196.0f, h = 30.0f;
    gfx_rrect(x + 1.5f, y + 2.0f, w, h, 9.0f, RGB565(2, 5, 10), (uint8_t)(a * 150 / 255));
    gfx_rrect(x, y, w, h, 9.0f, C_CARD, a);
    gfx_rrect_stroke(x + 0.5f, y + 0.5f, w - 1, h - 1, 8.5f, 1.0f, C_HL_EDGE, a);
    uint16_t ic = g_osd_kind == 2 ? IC_BRIGHT : (g_osd_kind == 5 ? IC_SCREEN : (g_osd_kind == 3 || g_osd_val == 0 ? IC_SPEAKER_MUTE : IC_SPEAKER));
    gfx_icon(ic, x + 19.0f, y + 15.0f, 7.4f, C_TEXT, a);
    char label[16] = "", val[16] = "";
    if (g_osd_kind == 2) snprintf(label, sizeof(label), "%s", L("亮度", "Bright"));
    else if (g_osd_kind == 5) snprintf(label, sizeof(label), "%s", L("缩放", "Scale"));
    else snprintf(label, sizeof(label), "%s", L("音量", "Volume"));
    if (g_osd_kind == 3) snprintf(val, sizeof(val), "%s", L("静音", "Muted"));
    else snprintf(val, sizeof(val), "%d%%", g_osd_val);
    draw_text_cy((int)(x + 33.0f), y + 10.5f, label, UI_FS, C_DIM, a, 0);
    draw_text_cy((int)(x + w - 12.0f), y + 10.5f, val, UI_FS, C_TEXT, a, 2);
    float bx = x + 12.0f, bw = w - 24.0f, by = y + 21.0f;
    gfx_rrect(bx, by, bw, 4.0f, 2.0f, C_CARD_EDGE, a);
    float pct = g_osd_kind == 3 ? 0.0f : (float)g_osd_val / 100.0f;
    if (g_osd_kind == 2) pct = (float)(g_osd_val - 5) / 95.0f;
    if (g_osd_kind == 5) pct = (float)(g_osd_val - 100) / 200.0f;
    if (pct < 0.0f) pct = 0.0f;
    if (pct > 1.0f) pct = 1.0f;
    if (pct > 0.01f)
        gfx_rrect(bx, by, bw * pct, 4.0f, 2.0f, g_osd_kind == 2 ? C_YELLOW : C_ACCENT, a);
}

static void draw_help_overlay(long long now)
{
    (void)now;
    gfx_rrect(8, 16, 304, 147, 11.0f, C_CARD, 248);
    gfx_rrect_stroke(8.5f, 16.5f, 303.0f, 146.0f, 10.5f, 1.0f, C_HL_EDGE, 235);
    draw_text_cy(22, 29.0f, L("快捷键与帮助", "Shortcuts & Help"), UI_FS, C_TEXT, 255, 0);
    draw_text_cy(304, 29.0f, "F1 / Esc", 11.5f, C_DIMMER, 255, 2);
    gfx_fill_rect(16, 38, 288, 1, C_CARD_EDGE);
    const char *lines_zh[] = {
        "方向键 / F X Z C   导航",
        "OK 打开确认 · Esc 返回上一级",
        "Tab 顶栏 · SYM 编辑顶栏图标",
        "Down 抽屉 · Space 管理应用",
        "长按 Space 移动应用位置",
        "音量 / 亮度键   全局快捷调节",
        "CLI / SSH：长按 Esc 3 秒退出",
    };
    const char *lines_en[] = {
        "Arrows / F X Z C   Navigate",
        "OK Open/Confirm · Esc Back",
        "Tab Top bar · SYM Edit icons",
        "Down Drawer · Space Manage app",
        "Hold Space Move app position",
        "Volume / Bright keys Global OSD",
        "CLI / SSH: hold Esc 3s to exit",
    };
    const char **lines = cfg_lang ? lines_en : lines_zh;
    float cy = 48.0f;
    for (int i = 0; i < 7; i++) {
        draw_text_fit_cy(20, cy, lines[i], UI_FS, 280.0f, C_DIM, 255, 0);
        cy += 13.2f;
    }
    gfx_fill_rect(16, 135, 288, 1, C_CARD_EDGE);
    char diag[96];
    int used = g_dev.mem_total_mb - g_dev.mem_avail_mb;
    if (used < 0) used = 0;
    snprintf(diag, sizeof(diag), "%s %d/%d MB · %s", L("内存", "RAM"), used,
             g_dev.mem_total_mb, sys_ip_address());
    draw_text_fit_cy(20, 143.0f, diag, 11.5f, 280.0f, C_DIMMER, 255, 0);
}

static void draw_toast(long long now)
{
    if (!g_toast_until || now >= g_toast_until || !g_toast[0]) return;
    float px = UI_FS;
    int tw = gfx_text_w(g_toast, px);
    int w = tw + 24;
    if (w > 312) w = 312;
    int x = (FB_W - w) / 2;
    int y = 120;
    gfx_rrect((float)x, (float)y, (float)w, 20, 10, RGB565(18, 29, 48), 248);
    gfx_rrect_stroke((float)x + 0.5f, (float)y + 0.5f, (float)w - 1, 19, 9.5f, 1.0f, C_HL_EDGE, 220);
    draw_text_fit_cy(FB_W / 2, y + 10.0f, g_toast, px, (float)(w - 14), C_TEXT, 255, 1);
}

static void draw_busy(long long now)
{
    (void)now;
    if (!g_busy) return;
    gfx_blend_rect_rgb(0, 0, FB_W, FB_H, RGB565(3, 6, 12), 150);
    float px = UI_FS;
    int tw = gfx_text_w(g_busy, px);
    int w = tw + 44;
    if (w > 304) w = 304;
    int x = (FB_W - w) / 2, y = 66;
    gfx_rrect((float)x, (float)y, (float)w, 36, 11, C_CARD, 255);
    gfx_rrect_stroke((float)x + 0.5f, (float)y + 0.5f, (float)w - 1, 35, 10.5f, 1.2f, C_HL_EDGE, 230);
    /* spinner-ish dots */
    for (int i = 0; i < 3; i++) {
        int ph = (int)((now / 150 + i) % 3);
        gfx_circle((float)(x + 14 + i * 6), y + 18.0f, 1.9f, C_ACCENT, (uint8_t)(ph == 0 ? 255 : 110));
    }
    draw_text_fit_cy(x + (w + 22) / 2, y + 18.0f, g_busy, px, (float)(w - 38), C_TEXT, 255, 1);
}

/* ---- pixel-art Cardputer Zero + key/value helper ---- */
static void draw_pixel_cardputer(int x0, int y0, int u)
{
    int W = 52 * u, H = 22 * u;
    gfx_rrect((float)(x0 + 2 * u), (float)(y0 + H - u), (float)(W - 4 * u), (float)(2 * u), 1.0f * u,
              RGB565(3, 6, 12), 190);
    gfx_rrect((float)x0, (float)y0, (float)W, (float)H, 4.0f * u, RGB565(36, 44, 61), 255);
    gfx_rrect_stroke((float)x0 + 0.5f, (float)y0 + 0.5f, (float)W - 1, (float)H - 1, 4.0f * u,
                     1.4f, RGB565(134, 153, 181), 255);
    gfx_rrect((float)(x0 + 3 * u), (float)(y0 + 1 * u), (float)(W - 6 * u), 1.0f * u, 0.5f * u,
              RGB565(78, 96, 122), 150);
    /* screen bezel */
    int bx = x0 + 5 * u, by = y0 + 2 * u, bw = 42 * u, bh = 11 * u;
    gfx_rrect((float)bx, (float)by, (float)bw, (float)bh, 2.2f * u, RGB565(7, 11, 19), 255);
    gfx_rrect_stroke((float)bx + 0.5f, (float)by + 0.5f, (float)bw - 1, (float)bh - 1, 2.2f * u,
                     1.0f, RGB565(66, 84, 112), 220);
    int sx = bx + u, sy = by + u, sw = bw - 2 * u, sh = bh - 2 * u;
    gfx_fill_rect((float)sx, (float)sy, (float)sw, (float)sh, RGB565(11, 24, 45));
    gfx_fill_rect((float)sx, (float)sy, (float)sw, 3.0f * u, RGB565(16, 34, 62));
    gfx_fill_rect((float)sx, (float)(sy + sh - 2 * u), (float)sw, 2.0f * u, RGB565(14, 29, 53));
    /* mini top bar: ZERO, clock, wifi/battery */
    gfx_fill_rect((float)(sx + 2 * u), (float)(sy + u), 4.0f * u, 1.0f * u, C_YELLOW);
    gfx_fill_rect((float)(sx + sw / 2 - 2 * u), (float)(sy + u), 4.0f * u, 1.0f * u, C_TEXT);
    gfx_fill_rect((float)(sx + sw - 4 * u), (float)(sy + u), 2.0f * u, 1.0f * u, C_GREEN);
    /* three mini app tiles, middle selected */
    int tile = 5 * u, ty = sy + 4 * u;
    int xs[3] = { sx + sw / 2 - tile - 2 * u, sx + sw / 2 - tile / 2, sx + sw / 2 + 2 * u };
    uint16_t cols[3] = { RGB565(108, 158, 255), RGB565(138, 120, 235), RGB565(255, 148, 72) };
    for (int i = 0; i < 3; i++) {
        gfx_rrect((float)xs[i], (float)ty, (float)tile, (float)tile, 1.0f * u,
                  i == 1 ? RGB565(25, 43, 74) : RGB565(20, 36, 64), 255);
        if (i == 1) gfx_rrect_stroke((float)xs[i] + 0.5f, (float)ty + 0.5f, (float)tile - 1, (float)tile - 1,
                                     1.0f * u, 1.0f, C_ACCENT, 235);
        gfx_circle((float)(xs[i] + tile / 2), (float)(ty + tile / 2), (float)(tile * 0.30f), cols[i], 255);
        if (i == 1) gfx_circle((float)(xs[i] + tile / 2), (float)(ty + tile / 2), (float)(tile * 0.12f),
                               RGB565(25, 43, 74), 255);
    }
    for (int i = 0; i < 4; i++)
        gfx_fill_rect((float)(sx + sw / 2 - 3 * u + i * 2 * u), (float)(sy + sh - 2 * u), 1.0f * u, 1.0f * u,
                      i == 1 ? C_YELLOW : RGB565(60, 78, 104));
    /* glass reflection */
    gfx_line((float)(sx + 4 * u), (float)(sy + 2 * u), (float)(sx + 11 * u), (float)(sy + sh - 3 * u),
             1.0f, RGB565(175, 210, 255), 26);
    /* keyboard: 3 rows x 11 keys */
    int kw = 3 * u, kh = 2 * u, gap = u / 2;
    int kx0 = x0 + 7 * u, ky0 = y0 + 14 * u;
    for (int r = 0; r < 3; r++) {
        for (int c = 0; c < 11; c++) {
            int kx = kx0 + c * (kw + gap), ky = ky0 + r * (kh + gap);
            uint16_t kc = RGB565(148, 163, 188);
            if (r == 2 && c == 10) kc = RGB565(255, 150, 70);
            else if (r == 2 && c == 0) kc = RGB565(108, 158, 255);
            else if ((r + c) % 5 == 0) kc = RGB565(126, 143, 170);
            gfx_fill_rect((float)kx, (float)ky, (float)kw, (float)kh, kc);
            gfx_fill_rect((float)kx, (float)(ky + kh - 1), (float)kw, 1.0f, RGB565(88, 104, 131));
            gfx_fill_rect((float)(kx + 1), (float)ky, (float)(kw - 2), 1.0f, RGB565(198, 211, 230));
        }
    }
    /* status LED sits at the device's upper-right corner, not on the screen bezel */
    gfx_circle((float)(x0 + W - 2.5f * u), (float)(y0 + 3.0f * u), (float)(0.8f * u),
               g_s.wifi_en ? C_GREEN : RGB565(64, 84, 70), 255);
}

static void draw_kv_cy(float x, float cy, const char *label, const char *value,
                       float lpx, float vpx, float maxw)
{
    int lw = gfx_text_w(label, lpx);
    draw_text_cy((int)x, cy, label, lpx, C_DIM, 255, 0);
    float vx = x + (float)lw + 5.0f;
    if (vx > x + maxw - 14.0f) vx = x + maxw - 14.0f;
    draw_text_fit_cy((int)vx, cy, value, vpx, (x + maxw) - vx, C_TEXT, 255, 0);
}

/* ---- cats ---- */
static const char *lock_opt_for_summary(void)
{
    return lock_opt_short(cfg_lock_time);
}

static void build_cat_summary(int cat, char *out, size_t n)
{
    out[0] = 0;
    switch (cat) {
    case 0:
        snprintf(out, n, L("亮度 %d%% · 自动锁屏 %s", "Brightness %d%% · Auto lock %s"),
                 g_s.bright, lock_opt_for_summary());
        break;
    case 1:
        snprintf(out, n, L("音量 %d%%", "Volume %d%%"), g_s.vol);
        break;
    case 2:
        if (!g_s.wifi_en) snprintf(out, n, "%s", L("已关闭", "Off"));
        else if (g_s.wifi_conn) snprintf(out, n, L("已连接 %s", "Connected to %s"), g_s.ssid);
        else snprintf(out, n, "%s", L("未连接", "Not connected"));
        break;
    case 3:
        snprintf(out, n, "%s", cfg_eth_on ? L("已启用", "Enabled") : L("已禁用", "Disabled"));
        break;
    case 4:
        if (!g_s.bt.present) snprintf(out, n, "%s", L("未检测到适配器", "No adapter found"));
        else if (g_s.bt.powered) snprintf(out, n, L("已开启 · %s", "On · %s"), g_s.bt.alias);
        else snprintf(out, n, "%s", L("已关闭", "Off"));
        break;
    case 5:
        snprintf(out, n, "%s", cfg_external_kb ? L("外接键盘：开", "External keyboard: On") : L("外接键盘：关", "External keyboard: Off"));
        break;
    case 6:
        snprintf(out, n, "Ext 5V %s · Grove 5V %s", g_s.ext5v ? L("开", "On") : L("关", "Off"), g_s.grove5v ? L("开", "On") : L("关", "Off"));
        break;
    case 7: {
        const char *st = g_s.bat.charging ? L("充电中", "Charging") : (g_s.bat.full ? L("已充满", "Full") : L("放电中", "On battery"));
        snprintf(out, n, L("%d%% · %s · %.2f V\n温度 %.1f °C", "%d%% · %s · %.2f V\nTemp %.1f °C"),
                 g_s.bat.pct, st, g_s.bat.voltage_mv / 1000.0, g_s.bat.temp_c10 / 10.0);
        break;
    }
    case 8: {
        struct tm tm;
        sys_localtime(&tm);
        static const char *wd_zh[] = { "日", "一", "二", "三", "四", "五", "六" };
        static const char *wd_en[] = { "Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat" };
        if (cfg_lang) {
            static const char *mon[] = { "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };
            snprintf(out, n, "%02d:%02d · %s\n%s, %s %d\nNTP: %s",
                     tm.tm_hour, tm.tm_min, g_s.tz[0] ? g_s.tz : "UTC",
                     wd_en[tm.tm_wday], mon[tm.tm_mon % 12], tm.tm_mday, g_s.ntp ? "On" : "Off");
        } else {
            snprintf(out, n, "%02d:%02d · %s\n%d年%d月%d日 星期%s\n网络时间：%s",
                     tm.tm_hour, tm.tm_min, g_s.tz[0] ? g_s.tz : "UTC",
                     tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, wd_zh[tm.tm_wday], g_s.ntp ? "开" : "关");
        }
        break;
    }
    case 9:
        if (cfg_lang) snprintf(out, n, "Language: English\nCardputer Zero Launcher %s", ZERO_VERSION);
        else snprintf(out, n, "语言：简体中文\nCardputer Zero 启动器 %s", ZERO_VERSION);
        break;
    }
}

static void render_cats(long long now)
{
    draw_bg();
    draw_topbar(L("设置", "Settings"), now);
    Page *p = top();
    const int rows = UI_ROWS;
    if (p->sel < p->top) p->top = p->sel;
    if (p->sel >= p->top + rows) p->top = p->sel - rows + 1;
    if (p->top > CAT_COUNT - rows) p->top = CAT_COUNT - rows;
    if (p->top < 0) p->top = 0;
    /* left list */
    gfx_rrect(UI_CARD_X, UI_CARD_Y, 132.0f, UI_CARD_H, 9, C_CARD, 255);
    gfx_rrect_stroke(UI_CARD_X + 0.5f, UI_CARD_Y + 0.5f, 131.0f, UI_CARD_H - 1, 8.5f, 1.0f, C_CARD_EDGE, 255);
    for (int r = 0; r < rows; r++) {
        int idx = p->top + r;
        if (idx >= CAT_COUNT) break;
        float ry = UI_LIST_Y + r * UI_ROW_H;
        float cy = ry + 10.2f;
        int sel = (idx == p->sel);
        if (sel) {
            gfx_rrect(7.0f, ry, 126.0f, 20.2f, 6.8f, C_HL, 255);
            gfx_rrect_stroke(7.5f, ry + 0.5f, 125.0f, 19.2f, 6.3f, 1.0f, C_HL_EDGE, 200);
            gfx_rrect(10.3f, cy - 6.2f, 2.6f, 12.4f, 1.3f, C_ACCENT, 255);
        }
        uint16_t ic = sel ? C_TEXT : C_DIM;
        gfx_icon(g_cats[idx].icon, 25.5f, cy, 8.4f, ic, sel ? 255 : 215);
        draw_text_cy(35, cy, cfg_lang ? g_cats[idx].en : g_cats[idx].zh, UI_FS, sel ? C_TEXT : C_DIM, 255, 0);
        gfx_icon(IC_ARROW_RIGHT, 127.0f, cy, 5.0f, sel ? C_TEXT : C_DIMMER, sel ? 255 : 200);
    }
    if (CAT_COUNT > rows) {
        float th = 109.0f * rows / CAT_COUNT;
        float ty = 30.0f + (109.0f - th) * p->top / (CAT_COUNT - rows);
        gfx_rrect(133.6f, 30.0f, 2.2f, 109.0f, 1.1f, C_FAINT, 255);
        gfx_rrect(133.6f, ty, 2.2f, th, 1.1f, C_DIM, 220);
    }
    /* right card: pixel machine + machine summary (rg34xxsp style) */
    gfx_rrect(140, UI_CARD_Y, 176.0f, UI_CARD_H, 9, C_CARD, 255);
    gfx_rrect_stroke(140.5f, UI_CARD_Y + 0.5f, 175.0f, UI_CARD_H - 1, 8.5f, 1.0f, C_CARD_EDGE, 255);
    draw_pixel_cardputer(176, 31, 2);
    char model[64], mem[64], ip[64];
    const char *mdl = g_dev.model;
    if (strncmp(mdl, "M5Stack ", 8) == 0) mdl += 8;
    snprintf(model, sizeof(model), "%s", mdl[0] ? mdl : "-");
    if (g_dev.mem_total_mb > 0) {
        int used_mb = g_dev.mem_total_mb - g_dev.mem_avail_mb;
        if (used_mb < 0) used_mb = 0;
        snprintf(mem, sizeof(mem), "%d/%d MB", used_mb, g_dev.mem_total_mb);
    }
    else snprintf(mem, sizeof(mem), "-");
    snprintf(ip, sizeof(ip), "%s", sys_ip_address());
    float ly = 85.5f;
    draw_kv_cy(146.0f, ly,         L("型号", "Model"),  model, UI_FS, UI_FS, 164.0f);
    draw_kv_cy(146.0f, ly + 15.5f, "SoC",               g_dev.soc, UI_FS, UI_FS, 164.0f);
    draw_kv_cy(146.0f, ly + 31.0f, L("内存", "Memory"), mem,   UI_FS, UI_FS, 164.0f);
    draw_kv_cy(146.0f, ly + 46.5f, "IP",                ip,    UI_FS, UI_FS, 164.0f);
    Hint lh[] = { { IC_ARROW_UP, "", "" }, { IC_ARROW_DOWN, "", L("选择", "Select") } };
    Hint rh[] = { { 0, "OK", L("进入", "Open") }, { 0, "Esc", L("返回", "Back") } };
    draw_bottom(lh, 2, rh, 2);
}

static void compact_no_spaces(const char *in, char *out, size_t cap)
{
    size_t j = 0;
    for (const char *p = in; *p && j + 1 < cap; p++)
        if (*p != ' ' && *p != '\t') out[j++] = *p;
    out[j] = 0;
}

static void compact_os_name(const char *in, char *out, size_t cap)
{
    size_t j = 0;
    for (const char *p = in; *p && *p != '(' && j + 1 < cap; p++) out[j++] = *p;
    while (j > 0 && out[j - 1] == ' ') j--;
    out[j] = 0;
    if (!out[0]) snprintf(out, cap, "%s", in);
}

static void compact_kernel_name(const char *in, char *out, size_t cap)
{
    const char *p = strstr(in, "+rpt-");
    if (p) snprintf(out, cap, "%.*s+%.*s", (int)(p - in), in, (int)(strlen(p) - 5), p + 5);
    else snprintf(out, cap, "%s", in);
}

static void render_device_page(long long now)
{
    char os_short[64], launch_short[64];
    compact_os_name(g_dev.os, os_short, sizeof(os_short));
    if (strncmp(g_dev.launcher, "Zero Launcher ", 14) == 0)
        snprintf(launch_short, sizeof(launch_short), "Zero %s", g_dev.launcher + 14);
    else snprintf(launch_short, sizeof(launch_short), "%s", g_dev.launcher);
    draw_bg();
    draw_topbar(L("设备信息", "Device"), now);
    gfx_rrect(4, UI_CARD_Y, 112.0f, UI_CARD_H, 9, C_CARD, 255);
    gfx_rrect_stroke(4.5f, UI_CARD_Y + 0.5f, 111.0f, UI_CARD_H - 1, 8.5f, 1.0f, C_CARD_EDGE, 255);
    draw_pixel_cardputer(8, 31, 2);
    draw_text_fit_cy(60, 87.0f, "Cardputer", UI_FS, 104.0f, C_TEXT, 255, 1);
    draw_text_fit_cy(60, 102.0f, launch_short, UI_FS, 104.0f, C_ACCENT, 255, 1);
    draw_text_fit_cy(60, 118.0f, os_short, UI_FS, 104.0f, C_DIM, 255, 1);
    gfx_circle(48.0f, 134.0f, 2.0f, C_ACCENT, 255);
    gfx_circle(60.0f, 134.0f, 2.0f, C_GREEN, 255);
    gfx_circle(72.0f, 134.0f, 2.0f, C_YELLOW, 255);
    gfx_rrect(120, UI_CARD_Y, 196.0f, UI_CARD_H, 9, C_CARD, 255);
    gfx_rrect_stroke(120.5f, UI_CARD_Y + 0.5f, 195.0f, UI_CARD_H - 1, 8.5f, 1.0f, C_CARD_EDGE, 255);
    char used[32] = "-", total[32] = "-", avail[32] = "-", fs[32] = "";
    sys_storage_info(used, sizeof(used), total, sizeof(total), avail, sizeof(avail), fs, sizeof(fs));
    char model[64], mem[64], store[96], u2[32], t2[32], kern_short[64], bat[96];
    const char *mdl = g_dev.model;
    if (strncmp(mdl, "M5Stack ", 8) == 0) mdl += 8;
    snprintf(model, sizeof(model), "%s", mdl[0] ? mdl : "-");
    if (g_dev.mem_total_mb > 0) {
        int used_mb = g_dev.mem_total_mb - g_dev.mem_avail_mb;
        if (used_mb < 0) used_mb = 0;
        snprintf(mem, sizeof(mem), "%d/%d MB", used_mb, g_dev.mem_total_mb);
    }
    else snprintf(mem, sizeof(mem), "-");
    compact_no_spaces(used, u2, sizeof(u2));
    compact_no_spaces(total, t2, sizeof(t2));
    snprintf(store, sizeof(store), "%s/%s", u2, t2);
    compact_kernel_name(g_dev.kernel, kern_short, sizeof(kern_short));
    if (cfg_lang) {
        const char *st = g_s.bat.charging ? "Chg" : (g_s.bat.full ? "Full" : "Bat");
        snprintf(bat, sizeof(bat), "%d%% %.2fV %s", g_s.bat.pct, g_s.bat.voltage_mv / 1000.0, st);
    } else {
        const char *st = g_s.bat.charging ? "充电中" : (g_s.bat.full ? "已满" : "放电");
        snprintf(bat, sizeof(bat), "%d%% %.2fV %s", g_s.bat.pct, g_s.bat.voltage_mv / 1000.0, st);
    }
    const char *labels[9] = {
        L("型号", "Model"), "SoC", L("内存", "Memory"), L("存储", "Storage"),
        L("系统", "System"), L("内核", "Kernel"), "IP", L("启动器", "Launcher"), L("电池", "Battery")
    };
    const char *vals[9] = { model, g_dev.soc, mem, store, os_short, kern_short, sys_ip_address(), launch_short, bat };
    Page *p = top();
    int rows = UI_INFO_ROWS;
    int max_top = 9 > rows ? 9 - rows : 0;
    if (p->top > max_top) p->top = max_top;
    if (p->top < 0) p->top = 0;
    float ipitch = g_ui_info_pitch;
    if (ipitch > 19.5f) ipitch = 19.5f;
    for (int r = 0; r < rows; r++) {
        int i = p->top + r;
        if (i >= 9) break;
        draw_kv_cy(128.0f, 38.0f + r * ipitch, labels[i], vals[i], UI_FS, UI_FS, 182.0f);
    }
    if (max_top > 0) {
        float th = 109.0f * rows / 9.0f;
        float ty = 30.0f + (109.0f - th) * p->top / max_top;
        gfx_rrect(311.8f, 30.0f, 2.2f, 109.0f, 1.1f, C_FAINT, 255);
        gfx_rrect(311.8f, ty, 2.2f, th, 1.1f, C_DIM, 220);
    }
    if (max_top > 0) {
        Hint lh[] = { { IC_ARROW_UP, "", "" }, { IC_ARROW_DOWN, "", L("翻页", "Scroll") } };
        Hint rh[] = { { 0, "Esc", L("返回", "Back") } };
        draw_bottom(lh, 2, rh, 1);
    } else {
        Hint rh[] = { { 0, "Esc", L("返回", "Back") } };
        draw_bottom(NULL, 0, rh, 1);
    }
}

static void item_display_value(int cat, const ItemDef *it, char *out, size_t n)
{
    (void)cat;
    out[0] = 0;
    switch (it->type) {
    case T_SLIDER: {
        int v = (it->id == IT_BRIGHT) ? g_s.bright
              : (it->id == IT_UISCALE) ? cfg_scale : g_s.vol;
        snprintf(out, n, "%d%%", v);
        break;
    }
    case T_TOGGLE:
        snprintf(out, n, "%s", item_toggle_get(it->id) ? L("开", "On") : L("关", "Off"));
        break;
    case T_CHOICE:
        snprintf(out, n, "%s", item_choice_label(it->id, item_choice_cur(it->id), 1));
        break;
    case T_TEXT:
        if (it->id == IT_BT_ALIAS) snprintf(out, n, "%s", g_s.bt.alias[0] ? g_s.bt.alias : "-");
        else if (it->id == IT_BRAND) snprintf(out, n, "%s", cfg_brand[0] ? cfg_brand : "ZERO");
        else if (it->id == IT_LOCKKEY) {
            char kb[24];
            snprintf(out, n, "%s", lock_key_name(cfg_lock_key, kb, sizeof(kb)));
        } else if (it->id == IT_LOCKPASS) {
            snprintf(out, n, "%s", cfg_lock_pass_enabled() ? L("已开启", "Enabled") : L("未设置", "Off"));
        }
        break;
    default: break;
    }
}

static const char *item_top_title(const ItemDef *it)
{
    switch (it->id) {
    case IT_WIFI_HIDDEN: return L("隐藏网络", "Hidden");
    case IT_ETH_EN: return L("有线网络", "Ethernet");
    case IT_BT_POWER: return L("蓝牙", "Bluetooth");
    case IT_BT_DISC: return L("可被发现", "Visible");
    case IT_BT_NAMED: return L("仅已命名", "Named Only");
    case IT_BT_PAIRED: return L("已配对", "Paired");
    case IT_KB_EXT: return L("外接键盘", "Ext KB");
    case IT_EXT5V: return L("Ext 5V", "Ext 5V");
    case IT_GROVE5V: return L("Grove 5V", "Grove 5V");
    case IT_BAT_INFO: return L("电池信息", "Battery");
    case IT_USER_INFO: return L("账号信息", "Account");
    case IT_TIME_INFO: return L("日期时间", "Date/Time");
    case IT_NTP: return L("网络时间", "Network");
    case IT_TIME_MANUAL: return L("设置时间", "Set Time");
    case IT_DEVICE: return L("设备信息", "Device");
    case IT_ABOUT: return L("关于许可", "About");
    case IT_BRAND: return L("左上角名称", "Top-left Name");
    case IT_TAB_TOPBAR: return L("Tab 顶栏", "Tab Topbar");
    case IT_LOCKKEY: return L("长按锁屏键", "Hold-to-lock Key");
    case IT_LOCKPASS: return L("锁屏密码", "Lock Password");
    case IT_SWITCH_OFFICIAL: return L("官方桌面", "Official Desktop");
    case IT_LOCKTIME: return L("自动锁屏", "Auto Lock");
    case IT_SCREENOFF: return L("自动熄屏", "Screen Off");
    case IT_KEYSOUND: return L("按键音效", "Key Sounds");
    default: return cfg_lang ? it->en : it->zh;
    }
}

static void render_items(long long now)
{
    draw_bg();
    Page *p = top();
    if (p->cat < 0 || p->cat >= CAT_COUNT) return;
    draw_topbar(cfg_lang ? g_cats[p->cat].en : g_cats[p->cat].zh, now);
    gfx_rrect(UI_CARD_X, UI_CARD_Y, UI_CARD_W, UI_CARD_H, 9, C_CARD, 255);
    gfx_rrect_stroke(UI_CARD_X + 0.5f, UI_CARD_Y + 0.5f, UI_CARD_W - 1, UI_CARD_H - 1, 8.5f, 1.0f, C_CARD_EDGE, 255);
    const CatItems *ci = &g_cat_items[p->cat];
    if (p->sel >= ci->n) p->sel = ci->n - 1;
    if (p->sel < 0) p->sel = 0;
    const int rows = UI_ROWS;
    if (p->sel < p->top) p->top = p->sel;
    if (p->sel >= p->top + rows) p->top = p->sel - rows + 1;
    if (p->top > ci->n - rows) p->top = ci->n - rows;
    if (p->top < 0) p->top = 0;
    for (int r = 0; r < rows; r++) {
        int idx = p->top + r;
        if (idx >= ci->n) break;
        const ItemDef *it = &ci->items[idx];
        float ry = UI_LIST_Y + r * UI_ROW_H;
        float cy = ry + 10.2f;
        int sel = (idx == p->sel);
        if (sel) {
            gfx_rrect(7.0f, ry, 306.0f, UI_SEL_H, 6.8f, C_HL, 255);
            gfx_rrect_stroke(7.5f, ry + 0.5f, 305.0f, UI_SEL_H - 1, 6.3f, 1.0f, C_HL_EDGE, 190);
            gfx_rrect(10.5f, cy - 6.2f, 2.8f, 12.4f, 1.4f, C_ACCENT, 255);
        }
        const char *label = cfg_lang ? it->en : it->zh;
        uint16_t lcol = sel ? C_TEXT : C_DIM;
        draw_text_fit_cy(20, cy, label, UI_FS, 150.0f, lcol, 255, 0);
        char val[80];
        item_display_value(p->cat, it, val, sizeof(val));
        if (it->type == T_SLIDER) {
            int vmin = 0, vmax = 100;
            int v = (it->id == IT_BRIGHT) ? g_s.bright
                  : (it->id == IT_UISCALE) ? cfg_scale : g_s.vol;
            if (it->id == IT_UISCALE) { vmin = 100; vmax = 300; }
            float x0 = 128.0f, x1 = 250.0f;
            gfx_rrect(x0, cy - 2.0f, x1 - x0, 4.0f, 2.0f, RGB565(27, 41, 65), 255);
            float fw = (x1 - x0) * (float)clampi(v - vmin, 0, vmax - vmin) / (float)(vmax - vmin);
            if (fw > 0.5f)
                gfx_rrect(x0, cy - 2.0f, fw, 4.0f, 2.0f, sel ? C_ACCENT : C_ACCENT_D, 255);
            float kx = x0 + fw;
            gfx_circle(kx, cy, 5.4f, RGB565(10, 18, 31), 220);
            gfx_circle(kx, cy, 4.8f, C_TEXT, 255);
            if (sel) gfx_circle_stroke(kx, cy, 5.8f, 1.2f, C_ACCENT, 255);
            draw_text_fit_cy(304, cy, val, UI_FS, 44.0f, sel ? C_TEXT : C_DIM, 255, 2);
        } else if (it->type == T_TOGGLE) {
            int on = item_toggle_get(it->id);
            draw_text_fit_cy(274, cy, val, UI_FS, 60.0f, sel ? C_TEXT : C_DIM, 255, 2);
            float px0 = 282.0f, pw = 24.0f, ph = 14.0f;
            gfx_rrect(px0, cy - ph * 0.5f, pw, ph, ph * 0.5f, on ? C_ACCENT : RGB565(33, 49, 75), 255);
            if (!on) gfx_rrect_stroke(px0 + 0.5f, cy - ph * 0.5f + 0.5f, pw - 1, ph - 1, ph * 0.5f - 0.5f, 1.0f, C_CARD_EDGE, 255);
            float kx = on ? px0 + pw - 7.0f : px0 + 7.0f;
            gfx_circle(kx, cy, 5.3f, on ? C_TEXT : C_DIM, 255);
        } else if (it->type == T_TEXT) {
            draw_text_fit_cy(292, cy, val, UI_FS, 105.0f, sel ? C_TEXT : C_DIM, 255, 2);
            gfx_icon(IC_ARROW_RIGHT, 304.0f, cy, 4.8f, C_DIMMER, 255);
        } else if (it->type == T_CHOICE) {
            float vw = gfx_text_w(val, UI_FS);
            if (vw > 100.0f) vw = 100.0f;
            gfx_icon(IC_ARROW_LEFT, 292.0f - vw - 9.0f, cy, 4.8f, C_DIMMER, 255);
            draw_text_fit_cy(292, cy, val, UI_FS, 100.0f, sel ? C_TEXT : C_DIM, 255, 2);
            gfx_icon(IC_ARROW_RIGHT, 304.0f, cy, 4.8f, C_DIMMER, 255);
        } else {
            gfx_icon(IC_ARROW_RIGHT, 304.0f, cy, 5.0f, C_DIMMER, 255);
        }
    }
    if (ci->n > rows) {
        float th = 109.0f * rows / ci->n;
        float ty = 30.0f + (109.0f - th) * p->top / (ci->n - rows);
        gfx_rrect(312.2f, 30.0f, 2.2f, 109.0f, 1.1f, C_FAINT, 255);
        gfx_rrect(312.2f, ty, 2.2f, th, 1.1f, C_DIM, 220);
    }
    Hint lh[2];
    int nlh = 0;
    const ItemDef *sel_it = (ci->n > 0 && p->sel < ci->n) ? &ci->items[p->sel] : NULL;
    if (sel_it && (sel_it->type == T_SLIDER || sel_it->type == T_TOGGLE ||
                   sel_it->type == T_CHOICE)) {
        lh[nlh++] = (Hint){ IC_ARROW_LEFT, "", L("调整", "Adjust") };
        lh[nlh++] = (Hint){ IC_ARROW_RIGHT, "", L("调整", "Adjust") };
    }
    Hint rh[] = { { 0, "OK", L("确定", "Select") }, { 0, "Esc", L("返回", "Back") } };
    draw_bottom(lh, nlh, rh, 2);
}


/* ---- choice ---- */
static void render_choice(long long now)
{
    draw_bg();
    Page *p = top();
    if (p->cat < 0 || p->cat >= CAT_COUNT) return;
    const ItemDef *it = &g_cat_items[p->cat].items[p->item_idx];
    draw_topbar(item_top_title(it), now);
    gfx_rrect(UI_CARD_X, UI_CARD_Y, UI_CARD_W, UI_CARD_H, 9, C_CARD, 255);
    gfx_rrect_stroke(UI_CARD_X + 0.5f, UI_CARD_Y + 0.5f, UI_CARD_W - 1, UI_CARD_H - 1, 8.5f, 1.0f, C_CARD_EDGE, 255);
    int cnt = item_choice_count(it->id);
    int cur = item_choice_cur(it->id);
    const int rows = UI_ROWS;
    if (p->sel < p->top) p->top = p->sel;
    if (p->sel >= p->top + rows) p->top = p->sel - rows + 1;
    if (p->top > cnt - rows) p->top = cnt - rows;
    if (p->top < 0) p->top = 0;
    for (int r = 0; r < rows; r++) {
        int idx = p->top + r;
        if (idx >= cnt) break;
        float ry = UI_LIST_Y + r * UI_ROW_H;
        float cy = ry + 10.2f;
        int sel = (idx == p->sel);
        if (sel) {
            gfx_rrect(7.0f, ry, 306.0f, UI_SEL_H, 6.8f, C_HL, 255);
            gfx_rrect_stroke(7.5f, ry + 0.5f, 305.0f, UI_SEL_H - 1, 6.3f, 1.0f, C_HL_EDGE, 190);
            gfx_rrect(10.5f, cy - 6.2f, 2.8f, 12.4f, 1.4f, C_ACCENT, 255);
        }
        const char *lab = item_choice_label(it->id, idx, 0);
        draw_text_fit_cy(24, cy, lab, UI_FS, 250.0f, sel ? C_TEXT : C_DIM, 255, 0);
        if (idx == cur) gfx_icon(IC_CHECK, 303.0f, cy, 6.0f, sel ? C_ACCENT : C_DIM, 255);
    }
    if (cnt > rows) {
        float th = 109.0f * rows / cnt;
        float ty = 30.0f + (109.0f - th) * p->top / (cnt - rows);
        gfx_rrect(312.2f, 30.0f, 2.2f, 109.0f, 1.1f, C_FAINT, 255);
        gfx_rrect(312.2f, ty, 2.2f, th, 1.1f, C_DIM, 220);
    }
    Hint lh[] = { { IC_ARROW_UP, "", "" }, { IC_ARROW_DOWN, "", L("选择", "Select") },
                  { IC_ARROW_RIGHT, "", L("确定", "OK") } };
    Hint rh[] = { { 0, "OK", L("确定", "OK") }, { 0, "Esc", L("返回", "Back") } };
    draw_bottom(lh, 3, rh, 2);
}

/* ---- text ---- */
static void render_text(long long now)
{
    draw_bg();
    draw_topbar(g_text_title, now);
    gfx_rrect(UI_CARD_X, UI_CARD_Y, UI_CARD_W, UI_CARD_H, 9, C_CARD, 255);
    gfx_rrect_stroke(UI_CARD_X + 0.5f, UI_CARD_Y + 0.5f, UI_CARD_W - 1, UI_CARD_H - 1, 8.5f, 1.0f, C_CARD_EDGE, 255);
    if (g_text_kind == TXT_LOCK_KEY) {
        char kb[24];
        const char *nm = lock_key_name(cfg_lock_key, kb, sizeof(kb));
        draw_text_fit_cy(20, 42.0f, g_text_label, UI_FS, 284.0f, C_DIM, 255, 0);
        gfx_rrect(16, 53, 288, 40, 8, RGB565(14, 25, 42), 255);
        gfx_rrect_stroke(16.5f, 53.5f, 287.0f, 39.0f, 7.5f, 1.5f, C_HL_EDGE, 235);
        draw_text_fit_cy(160, 73.0f, nm, 22.0f, 220.0f, C_TEXT, 255, 1);
        draw_text_fit_cy(20, 108.0f, g_text_hint, UI_FS, 284.0f, C_DIMMER, 255, 0);
        Hint lh[] = { { 0, L("任意键", "Any key"), L("立即绑定", "Bind now") } };
        Hint rh[] = { { 0, "Esc", L("也可绑定", "also binds") } };
        draw_bottom(lh, 1, rh, 1);
        return;
    }
    draw_text_fit_cy(20, 42.0f, g_text_label, UI_FS, 284.0f, C_DIM, 255, 0);
    gfx_rrect(16, 53, 288, 40, 8, RGB565(14, 25, 42), 255);
    gfx_rrect_stroke(16.5f, 53.5f, 287.0f, 39.0f, 7.5f, 1.5f, C_HL_EDGE, 235);
    int is_pw = text_is_password_kind(g_text_kind);
    int masked = (is_pw && !g_text_reveal);
    if (g_text_cursor < 0) g_text_cursor = 0;
    if (g_text_cursor > g_text_len) g_text_cursor = g_text_len;
    char show[256];
    if (masked) {
        int l = g_text_len < 50 ? g_text_len : 50;
        memset(show, '*', (size_t)l);
        show[l] = 0;
    } else {
        snprintf(show, sizeof(show), "%s", g_text_buf);
    }
    float cy = 73.0f;
    if (g_text_len == 0) {
        draw_text_cy(28, cy, masked ? L("请输入密码", "Enter password") : L("请输入", "Type here"), UI_FS, C_DIMMER, 255, 0);
    } else {
        draw_text_fit_cy(28, cy, show, UI_FS, 264.0f, C_TEXT, 255, 0);
    }
    /* cursor at logical position */
    int vis_cur = g_text_cursor;
    if (masked && vis_cur > 50) vis_cur = 50;
    char pre[256];
    int pn = vis_cur < (int)sizeof(g_text_buf) ? vis_cur : (int)sizeof(g_text_buf) - 1;
    memcpy(pre, masked ? show : g_text_buf, (size_t)pn);
    pre[pn] = 0;
    int tw = gfx_text_w(pre, UI_FS);
    if (tw > 264) tw = 264;
    if (g_text_blink) {
        gfx_rrect((float)(28 + tw + 1), 63.0f, 1.8f, 20.0f, 0.9f, C_ACCENT, 255);
    }
    draw_text_fit_cy(20, 108.0f, g_text_hint, UI_FS, 284.0f, C_DIMMER, 255, 0);
    if (!masked || is_pw) {
        char cc[48];
        snprintf(cc, sizeof(cc), "%d/%d %s", g_text_len, text_input_limit(),
                 is_pw ? (g_text_reveal ? L("显示", "Show") : L("隐藏", "Hide")) : "");
        draw_text_cy(304, 130.0f, cc, UI_FS, C_DIMMER, 255, 2);
    }
    Hint lh[] = { { 0, "Esc", L("取消", "Cancel") }, { 0, "Ctrl+V", L("粘贴", "Paste") } };
    Hint rh[] = { { 0, "OK", L("确认", "Confirm") } };
    draw_bottom(lh, 2, rh, 1);
}

static void render_storage(long long now)
{
    draw_bg();
    Page *p = top();
    draw_topbar(L("存储与 USB", "Storage & USB"), now);
    gfx_rrect(UI_CARD_X, UI_CARD_Y, UI_CARD_W, UI_CARD_H, 9, C_CARD, 255);
    gfx_rrect_stroke(UI_CARD_X + 0.5f, UI_CARD_Y + 0.5f, UI_CARD_W - 1, UI_CARD_H - 1, 8.5f, 1.0f, C_CARD_EDGE, 255);
    int rows = UI_INFO_ROWS;
    int max_top = g_storage_n > rows ? g_storage_n - rows : 0;
    if (p->top > max_top) p->top = max_top;
    if (p->top < 0) p->top = 0;
    for (int r = 0; r < rows; r++) {
        int idx2 = p->top + r;
        if (idx2 >= g_storage_n) break;
        float cy = 39.0f + r * g_ui_info_pitch;
        if (idx2 == p->sel) {
            gfx_rrect(8, cy - 8.0f, 304, 16.0f, 6.0f, C_HL, 255);
            gfx_rrect(10.5f, cy - 5.2f, 2.6f, 10.4f, 1.3f, C_ACCENT, 255);
        }
        draw_text_fit_cy(18, cy, g_storage_lines[idx2], UI_FS, 284.0f,
                         idx2 == p->sel ? C_TEXT : RGB565(206, 218, 234), 255, 0);
    }
    Hint lh[] = { { 0, "R", L("刷新", "Refresh") }, { 0, "L", L("清日志", "Logs") }, { 0, "C", L("清缓存", "Cache") } };
    Hint rh[] = { { 0, "U", L("卸U盘", "Unmount") }, { 0, "Esc", L("返回", "Back") } };
    draw_bottom(lh, 3, rh, 2);
}

/* ---- info ---- */
static void render_info(long long now)
{
    draw_bg();
    Page *p = top();
    if (p->info_kind == INFO_DEVICE) { render_device_page(now); return; }
    draw_topbar(info_title(p->info_kind), now);
    gfx_rrect(UI_CARD_X, UI_CARD_Y, UI_CARD_W, UI_CARD_H, 9, C_CARD, 255);
    gfx_rrect_stroke(UI_CARD_X + 0.5f, UI_CARD_Y + 0.5f, UI_CARD_W - 1, UI_CARD_H - 1, 8.5f, 1.0f, C_CARD_EDGE, 255);
    int rows = UI_INFO_ROWS;
    int max_top = g_info_n > rows ? g_info_n - rows : 0;
    if (p->top > max_top) p->top = max_top;
    if (p->top < 0) p->top = 0;
    for (int r = 0; r < rows; r++) {
        int idx = p->top + r;
        if (idx >= g_info_n) break;
        float cy = 39.0f + r * g_ui_info_pitch;
        draw_text_fit_cy(18, cy, g_info[idx], UI_FS, 280.0f, idx == 0 ? C_TEXT : RGB565(206, 218, 234), 255, 0);
    }
    if (g_info_n > rows) {
        float th = 109.0f * rows / g_info_n;
        float ty = 30.0f + (109.0f - th) * p->top / (g_info_n - rows);
        gfx_rrect(311.8f, 30.0f, 2.2f, 109.0f, 1.1f, C_FAINT, 255);
        gfx_rrect(311.8f, ty, 2.2f, th, 1.1f, C_DIM, 220);
    }
    Hint lh[] = { { IC_ARROW_DOWN, "", L("翻页", "Scroll") } };
    Hint rh[] = { { 0, "Esc", L("返回", "Back") } };
    if (g_info_n > rows) draw_bottom(lh, 1, rh, 1);
    else draw_bottom(NULL, 0, rh, 1);
}

/* ---- wifi ---- */
static void draw_signal_bars(float right_x, float cy, int signal)
{
    uint16_t col = signal >= 66 ? C_GREEN : (signal >= 40 ? C_YELLOW : C_ORANGE);
    for (int i = 0; i < 4; i++) {
        float h = 2.5f + i * 1.8f;
        int on = signal >= (i + 1) * 20;
        float x = right_x - (4 - i) * 4.2f;
        gfx_rrect(x, cy + 4.5f - h, 2.8f, h, 1.0f, on ? col : RGB565(38, 54, 80), 255);
    }
}

static void render_wifi(long long now)
{
    draw_bg();
    draw_topbar(g_wifi_tab ? L("已保存网络", "Saved Networks") : L("Wi-Fi 网络", "Wi-Fi"), now);
    gfx_rrect(UI_CARD_X, UI_CARD_Y, UI_CARD_W, UI_CARD_H, 9, C_CARD, 255);
    gfx_rrect_stroke(UI_CARD_X + 0.5f, UI_CARD_Y + 0.5f, UI_CARD_W - 1, UI_CARD_H - 1, 8.5f, 1.0f, C_CARD_EDGE, 255);
    if (!g_s.wifi_en) {
        gfx_icon(IC_WIFI, 160.0f, 63.0f, 16.0f, C_DIMMER, 255);
        draw_text_cy(160, 93.0f, L("Wi-Fi 已关闭", "Wi-Fi is off"), UI_FS, C_DIM, 255, 1);
        draw_text_fit_cy(160, 112.0f, L("请先在 设置 → Wi-Fi 中启用", "Enable Wi-Fi in Settings first"), UI_FS, 280.0f, C_DIMMER, 255, 1);
        Hint rh[] = { { 0, "Esc", L("返回", "Back") } };
        draw_bottom(NULL, 0, rh, 1);
        draw_toast(now);
        return;
    }
    const int rows = UI_ROWS;
    if (g_wifi_tab) {
        if (g_wsaved_sel < g_wsaved_top) g_wsaved_top = g_wsaved_sel;
        if (g_wsaved_sel >= g_wsaved_top + rows) g_wsaved_top = g_wsaved_sel - rows + 1;
        if (g_wsaved_top > g_wsaved_n - rows) g_wsaved_top = g_wsaved_n - rows;
        if (g_wsaved_top < 0) g_wsaved_top = 0;
        if (g_wsaved_n == 0) {
            gfx_icon(IC_WIFI, 160.0f, 68.0f, 13.0f, C_DIMMER, 255);
            draw_text_cy(160, 96.0f, L("没有已保存的网络", "No saved networks"), UI_FS, C_DIM, 255, 1);
        }
        for (int r = 0; r < rows; r++) {
            int idx = g_wsaved_top + r;
            if (idx >= g_wsaved_n) break;
            WifiSaved *ws = &g_wsaved[idx];
            float ry = UI_LIST_Y + r * UI_ROW_H;
            float cy = ry + 10.2f;
            int sel = (idx == g_wsaved_sel);
            if (sel) {
                gfx_rrect(7.0f, ry, 306.0f, UI_SEL_H, 6.8f, C_HL, 255);
                gfx_rrect_stroke(7.5f, ry + 0.5f, 305.0f, UI_SEL_H - 1, 6.3f, 1.0f, C_HL_EDGE, 190);
                gfx_rrect(10.5f, cy - 6.2f, 2.8f, 12.4f, 1.4f, C_ACCENT, 255);
            }
            gfx_icon(IC_WIFI, 23.0f, cy, 5.2f, ws->active ? C_ACCENT : (sel ? C_DIM : C_DIMMER), 255);
            draw_text_fit_cy(36, cy, ws->name, UI_FS, 252.0f, sel ? C_TEXT : C_DIM, 255, 0);
            if (ws->active) gfx_icon(IC_CHECK, 303.0f, cy, 5.4f, C_ACCENT, 255);
        }
        if (g_wsaved_n > rows) {
            float th = 109.0f * rows / g_wsaved_n;
            float ty = 30.0f + (109.0f - th) * g_wsaved_top / (g_wsaved_n - rows);
            gfx_rrect(312.2f, 30.0f, 2.2f, 109.0f, 1.1f, C_FAINT, 255);
            gfx_rrect(312.2f, ty, 2.2f, th, 1.1f, C_DIM, 220);
        }
        Hint lh[] = { { IC_ARROW_UP, "", "" }, { IC_ARROW_DOWN, "", L("选择", "Select") },
                      { IC_ARROW_LEFT, "", "" }, { IC_ARROW_RIGHT, "", L("扫描", "Scan") } };
        Hint rh[] = { { 0, "OK", L("连接", "Connect") }, { 0, L("空格", "Space"), L("忘记", "Forget") } };
        draw_bottom(lh, 4, rh, 2);
        return;
    }
    if (g_wifi_sel < g_wifi_top) g_wifi_top = g_wifi_sel;
    if (g_wifi_sel >= g_wifi_top + rows) g_wifi_top = g_wifi_sel - rows + 1;
    if (g_wifi_top > g_wifi_n - rows) g_wifi_top = g_wifi_n - rows;
    if (g_wifi_top < 0) g_wifi_top = 0;
    if (g_wifi_n == 0) {
        if (g_wifi_pending) gfx_icon(IC_WIFI, 160.0f, 68.0f, 13.0f, C_ACCENT, 255);
        const char *msg = g_wifi_pending ? L("正在扫描…", "Scanning…") : L("未发现网络", "No networks found");
        draw_text_cy(160, 96.0f, msg, UI_FS, C_DIM, 255, 1);
    }
    for (int r = 0; r < rows; r++) {
        int idx = g_wifi_top + r;
        if (idx >= g_wifi_n) break;
        WifiNet *w = &g_wifi[idx];
        float ry = UI_LIST_Y + r * UI_ROW_H;
        float cy = ry + 10.2f;
        int sel = (idx == g_wifi_sel);
        if (sel) {
            gfx_rrect(7.0f, ry, 306.0f, UI_SEL_H, 6.8f, C_HL, 255);
            gfx_rrect_stroke(7.5f, ry + 0.5f, 305.0f, UI_SEL_H - 1, 6.3f, 1.0f, C_HL_EDGE, 190);
            gfx_rrect(10.5f, cy - 6.2f, 2.8f, 12.4f, 1.4f, C_ACCENT, 255);
        }
        draw_text_fit_cy(21, cy, w->ssid, UI_FS, 232.0f, sel ? C_TEXT : C_DIM, 255, 0);
        draw_signal_bars(279.0f, cy, w->signal);
        if (w->secure) gfx_icon(IC_LOCK, 290.0f, cy, 5.3f, sel ? C_DIM : C_DIMMER, 255);
        if (w->in_use) gfx_icon(IC_CHECK, 303.0f, cy, 5.4f, C_ACCENT, 255);
    }
    if (g_wifi_n > rows) {
        float th = 109.0f * rows / g_wifi_n;
        float ty = 30.0f + (109.0f - th) * g_wifi_top / (g_wifi_n - rows);
        gfx_rrect(312.2f, 30.0f, 2.2f, 109.0f, 1.1f, C_FAINT, 255);
        gfx_rrect(312.2f, ty, 2.2f, th, 1.1f, C_DIM, 220);
    }
    Hint lh[] = { { IC_ARROW_UP, "", "" }, { IC_ARROW_DOWN, "", L("选择", "Select") },
                  { IC_ARROW_LEFT, "", "" }, { IC_ARROW_RIGHT, "", L("已保存", "Saved") } };
    Hint rh[] = { { 0, "OK", L("连接", "Connect") }, { 0, L("空格", "Space"), L("扫描", "Scan") },
                  { 0, "Esc", L("返回", "Back") } };
    draw_bottom(lh, 4, rh, 3);
}

/* ---- bt list ---- */
static void render_bt(long long now)
{
    draw_bg();
    draw_topbar(g_bt_mode ? L("扫描设备", "Scan") : L("已配对", "Paired"), now);
    gfx_rrect(UI_CARD_X, UI_CARD_Y, UI_CARD_W, UI_CARD_H, 9, C_CARD, 255);
    gfx_rrect_stroke(UI_CARD_X + 0.5f, UI_CARD_Y + 0.5f, UI_CARD_W - 1, UI_CARD_H - 1, 8.5f, 1.0f, C_CARD_EDGE, 255);
    if (g_bt_n == 0) {
        draw_text_cy(160, 85.0f, L("未发现蓝牙设备", "No Bluetooth devices found"), UI_FS, C_DIM, 255, 1);
    }
    const int rows = UI_ROWS;
    if (g_bt_sel < g_bt_top) g_bt_top = g_bt_sel;
    if (g_bt_sel >= g_bt_top + rows) g_bt_top = g_bt_sel - rows + 1;
    if (g_bt_top > g_bt_n - rows) g_bt_top = g_bt_n - rows;
    if (g_bt_top < 0) g_bt_top = 0;
    for (int r = 0; r < rows; r++) {
        int idx = g_bt_top + r;
        if (idx >= g_bt_n) break;
        BtDev *d = &g_bt[idx];
        float ry = UI_LIST_Y + r * UI_ROW_H;
        float cy = ry + 10.2f;
        int sel = (idx == g_bt_sel);
        if (sel) {
            gfx_rrect(7.0f, ry, 306.0f, UI_SEL_H, 6.8f, C_HL, 255);
            gfx_rrect_stroke(7.5f, ry + 0.5f, 305.0f, UI_SEL_H - 1, 6.3f, 1.0f, C_HL_EDGE, 190);
            gfx_rrect(10.5f, cy - 6.2f, 2.8f, 12.4f, 1.4f, C_ACCENT, 255);
        }
        gfx_icon(IC_BLUETOOTH, 23.0f, cy, 5.2f, sel ? C_ACCENT : C_DIMMER, 255);
        draw_text_fit_cy(34, cy, d->name, UI_FS, 126.0f, sel ? C_TEXT : C_DIM, 255, 0);
        if (idx == g_bt_connected_idx)
            gfx_icon(IC_CHECK, 301.5f, cy, 5.6f, C_ACCENT, 255);
        else
            draw_text_cy(300, cy, d->mac, UI_FS, C_DIMMER, 255, 2);
    }
    if (g_bt_n > rows) {
        float th = 109.0f * rows / g_bt_n;
        float ty = 30.0f + (109.0f - th) * g_bt_top / (g_bt_n - rows);
        gfx_rrect(312.2f, 30.0f, 2.2f, 109.0f, 1.1f, C_FAINT, 255);
        gfx_rrect(312.2f, ty, 2.2f, th, 1.1f, C_DIM, 220);
    }
    Hint lh[] = { { IC_ARROW_UP, "", "" }, { IC_ARROW_DOWN, "", L("选择", "Select") } };
    if (!g_bt_mode && g_bt_n > 0) {
        int connected = (g_bt_sel == g_bt_connected_idx);
        Hint rh3[] = { { 0, "OK", connected ? L("断开", "Disconnect") : L("连接", "Connect") },
                       { 0, L("空格", "Space"), L("移除", "Remove") },
                       { 0, "Esc", L("返回", "Back") } };
        draw_bottom(lh, 2, rh3, 3);
    } else {
        Hint rh2[] = { { 0, "OK", L("连接", "Connect") }, { 0, "Esc", L("返回", "Back") } };
        draw_bottom(lh, 2, rh2, 2);
    }
}

/* ---- time set ---- */
static void render_timeset(long long now)
{
    (void)now;
    draw_bg();
    draw_topbar(L("设置时间", "Set Time"), now);
    gfx_rrect(UI_CARD_X, UI_CARD_Y, UI_CARD_W, UI_CARD_H, 9, C_CARD, 255);
    gfx_rrect_stroke(UI_CARD_X + 0.5f, UI_CARD_Y + 0.5f, UI_CARD_W - 1, UI_CARD_H - 1, 8.5f, 1.0f, C_CARD_EDGE, 255);
    const char *labs_zh[] = { "年", "月", "日", "时", "分" };
    const char *labs_en[] = { "Year", "Month", "Day", "Hour", "Minute" };
    Page *p = top();
    int rows = UI_ROWS;
    if (g_ts_field < p->top) p->top = g_ts_field;
    if (g_ts_field >= p->top + rows) p->top = g_ts_field - rows + 1;
    if (p->top > 5 - rows) p->top = 5 - rows;
    if (p->top < 0) p->top = 0;
    for (int r = 0; r < rows; r++) {
        int i = p->top + r;
        if (i >= 5) break;
        float ry = UI_LIST_Y + r * UI_ROW_H;
        float cy = ry + 10.2f;
        int sel = (i == g_ts_field);
        if (sel) {
            gfx_rrect(7.0f, ry, 306.0f, UI_SEL_H, 6.8f, C_HL, 255);
            gfx_rrect_stroke(7.5f, ry + 0.5f, 305.0f, UI_SEL_H - 1, 6.3f, 1.0f, C_HL_EDGE, 190);
            gfx_rrect(10.5f, cy - 6.2f, 2.8f, 12.4f, 1.4f, C_ACCENT, 255);
        }
        draw_text_cy(22, cy, cfg_lang ? labs_en[i] : labs_zh[i], UI_FS, sel ? C_TEXT : C_DIM, 255, 0);
        char val[16];
        if (i == 0) snprintf(val, sizeof(val), "%04d", g_ts_vals[i]);
        else snprintf(val, sizeof(val), "%02d", g_ts_vals[i]);
        draw_text_cy(306, cy, val, UI_FS, sel ? C_ACCENT : C_TEXT, 255, 2);
        if (sel) {
            gfx_icon(IC_ARROW_LEFT, 240.0f, cy, 4.8f, C_DIM, 255);
            gfx_icon(IC_ARROW_RIGHT, 264.0f, cy, 4.8f, C_DIM, 255);
        }
    }
    if (5 > rows) {
        float th = 109.0f * rows / 5.0f;
        float ty = 30.0f + (109.0f - th) * p->top / (5 - rows);
        gfx_rrect(312.2f, 30.0f, 2.2f, 109.0f, 1.1f, C_FAINT, 255);
        gfx_rrect(312.2f, ty, 2.2f, th, 1.1f, C_DIM, 220);
    }
    Hint lh[] = { { IC_ARROW_UP, "", "" }, { IC_ARROW_DOWN, "", L("选择", "Field") }, { IC_ARROW_LEFT, "", "" }, { IC_ARROW_RIGHT, "", L("调整", "Adjust") } };
    Hint rh[] = { { 0, "OK", L("下一步", "Next") }, { 0, "Esc", L("返回", "Back") } };
    draw_bottom(lh, 4, rh, 2);
}

/* ---- confirm ---- */
static void render_confirm(long long now)
{
    draw_bg();
    Page *p = top();
    draw_topbar(L("确认", "Confirm"), now);
    gfx_rrect(30, 29, 260, 112, 12, C_CARD, 255);
    gfx_rrect_stroke(30.5f, 29.5f, 259.0f, 111.0f, 11.5f, 1.4f, C_CARD_EDGE, 255);
    int act = p->confirm_action;
    int is_reboot = (act == CA_REBOOT);
    int is_shutdown = (act == CA_SHUTDOWN);
    int is_time = (act == CA_TIME);
    int is_wifi = (act == CA_WIFI_FORGET);
    int is_bt = (act == CA_BT_REMOVE);
    int is_user = (act == CA_USER_RENAME);
    int is_uninstall = (act == CA_APP_UNINSTALL);
    int is_logs = (act == CA_STORAGE_LOGS);
    int is_cache = (act == CA_STORAGE_CACHE);
    int is_usb = (act == CA_USB_UNMOUNT);
    int icon = IC_WARN;
    int icon_accent = (is_time || is_reboot || is_user);
    char titlebuf[96];
    char tmsg[64];
    const char *title = NULL;
    const char *msg = NULL;
    const char *bl = L("取消", "Cancel");
    const char *br = L("确定", "OK");

    if (is_time) {
        icon = IC_CLOCK;
        title = L("写入硬件时钟？", "Write to RTC?");
        snprintf(tmsg, sizeof(tmsg), "%04d-%02d-%02d %02d:%02d",
                 g_ts_vals[0], g_ts_vals[1], g_ts_vals[2], g_ts_vals[3], g_ts_vals[4]);
        msg = tmsg;
        bl = L("否", "No");
        br = L("是", "Yes");
    } else if (is_wifi) {
        icon = IC_WIFI;
        snprintf(titlebuf, sizeof(titlebuf), L("忘记 %s？", "Forget %s?"), g_confirm_name);
        title = titlebuf;
        msg = L("将删除已保存的 Wi-Fi 配置。", "The saved Wi-Fi profile will be deleted.");
        br = L("忘记", "Forget");
    } else if (is_bt) {
        icon = IC_BLUETOOTH;
        snprintf(titlebuf, sizeof(titlebuf), L("移除 %s？", "Remove %s?"), g_confirm_name);
        title = titlebuf;
        msg = L("将取消配对并忘记此设备。", "The device will be unpaired and forgotten.");
        br = L("移除", "Remove");
    } else if (is_user) {
        icon = IC_LOCK;
        snprintf(titlebuf, sizeof(titlebuf), L("改名为 %s？", "Rename to %s?"), g_pending_new_user);
        title = titlebuf;
        msg = L("迁移主目录并更新配置，然后重启。", "Rename account, migrate files, reboot.");
        br = L("确认", "Rename");
    } else if (is_reboot) {
        icon = IC_REBOOT;
        title = L("重启设备？", "Reboot device?");
        msg = L("设备将立即重启。", "The device will restart now.");
        br = L("重启", "Reboot");
    } else if (is_shutdown) {
        icon = IC_POWER;
        title = L("关闭设备？", "Power off device?");
        msg = L("设备将立即关机，需重新开机。", "The device will power off now.");
        br = L("关机", "Power Off");
    } else if (is_uninstall) {
        icon = IC_WARN;
        snprintf(titlebuf, sizeof(titlebuf), L("卸载 %s？", "Uninstall %s?"), g_confirm_name);
        title = titlebuf;
        msg = L("将删除该应用的启动项。", "The app launcher entry will be removed.");
        br = L("卸载", "Uninstall");
    } else if (is_logs) {
        icon = IC_STORAGE;
        title = L("清理系统日志？", "Clear system logs?");
        msg = L("系统日志将裁剪到最近 2 MB。", "System logs will be trimmed to 2 MB.");
        br = L("清理", "Clear");
    } else if (is_cache) {
        icon = IC_STORAGE;
        title = L("清理缓存？", "Clear cache?");
        msg = L("将删除缩略图与启动器缓存。", "Thumbnails and launcher caches will be deleted.");
        br = L("清理", "Clear");
    } else if (is_usb) {
        icon = IC_PLUG;
        title = L("安全卸载 U 盘？", "Safely unmount USB?");
        msg = L("将卸载所有已挂载的 U 盘。", "All mounted USB drives will be unmounted.");
        br = L("卸载", "Unmount");
    } else {
        icon = IC_WARN;
        title = L("确认操作？", "Confirm action?");
        msg = L("是否继续？", "Continue?");
    }
    gfx_icon(icon, 160.0f, 47.0f, 10.5f, icon_accent ? C_ACCENT : C_ORANGE, 255);
    draw_text_fit_cy(160, 68.0f, title, UI_FS, 236.0f, C_TEXT, 255, 1);
    draw_text_fit_cy(160, 84.0f, msg, UI_FS, 236.0f, C_DIM, 255, 1);
    float bw = 104.0f, bh = 28.0f;
    float bx0 = 51.0f, bx1 = 165.0f;
    float by = 99.0f;
    /* cancel */
    gfx_rrect(bx0, by, bw, bh, 8, p->sel == 0 ? C_HL : RGB565(16, 27, 45), 255);
    gfx_rrect_stroke(bx0 + 0.5f, by + 0.5f, bw - 1, bh - 1, 7.5f, 1.2f, p->sel == 0 ? C_HL_EDGE : C_CARD_EDGE, 255);
    draw_text_cy((int)(bx0 + bw * 0.5f), by + bh * 0.5f, bl, UI_FS, C_TEXT, 255, 1);
    /* confirm */
    uint16_t cfill = (is_time || is_reboot || is_wifi || is_bt || is_user) ? C_ACCENT : RGB565(186, 63, 73);
    gfx_rrect(bx1, by, bw, bh, 8, p->sel == 1 ? cfill : RGB565(16, 27, 45), 255);
    gfx_rrect_stroke(bx1 + 0.5f, by + 0.5f, bw - 1, bh - 1, 7.5f, 1.2f, p->sel == 1 ? cfill : C_CARD_EDGE, 255);
    draw_text_cy((int)(bx1 + bw * 0.5f), by + bh * 0.5f, br, UI_FS, C_TEXT, 255, 1);
    Hint lh[] = { { IC_ARROW_LEFT, "", "" }, { IC_ARROW_RIGHT, "", L("选择", "Select") } };
    Hint rh[] = { { 0, "OK", L("确定", "OK") }, { 0, "Esc", L("取消", "Cancel") } };
    draw_bottom(lh, 2, rh, 2);
}

/* ---- lock ---- */
static int lock_shaking(long long now)
{
    return g_lock_shake_t0 > 0 && now >= g_lock_shake_t0 && now - g_lock_shake_t0 < LOCK_SHAKE_MS;
}

static void draw_lock_dots(float cx, float cy, int total, int filled, int error, long long now)
{
    float dx = 0.0f;
    if (error && lock_shaking(now)) {
        long long el = now - g_lock_shake_t0;
        float damp = 1.0f - (float)el / (float)LOCK_SHAKE_MS;
        dx = sinf((float)el * 0.06f) * 7.0f * damp;
    }
    if (total < 1) total = 1;
    if (total > 63) total = 63;
    if (filled < 0) filled = 0;
    if (filled > total) filled = total;
    float step = 18.0f;
    if (total > 1 && (float)(total - 1) * step > 262.0f)
        step = 262.0f / (float)(total - 1);
    float r = step * 0.27f;
    if (r > 4.8f) r = 4.8f;
    if (r < 1.5f) r = 1.5f;
    uint16_t fill_col = error ? C_RED : C_ACCENT;
    uint16_t ring_col = error ? C_RED : C_HL_EDGE;
    for (int i = 0; i < total; i++) {
        float x = cx + dx + ((float)i - (float)(total - 1) * 0.5f) * step;
        if (i < filled) {
            gfx_circle(x, cy, r, fill_col, 255);
        } else {
            float hr = r > 2.0f ? r - 0.4f : r;
            float lw = r >= 3.0f ? 1.5f : 1.0f;
            gfx_circle_stroke(x, cy, hr, lw, ring_col, 230);
        }
    }
}

static void render_lock(long long now)
{
    gfx_gradient(RGB565(7, 12, 22), RGB565(4, 7, 13));
    /* subtle top/bottom vignette borders */
    struct tm tm;
    sys_localtime(&tm);
    char clk[16];
    snprintf(clk, sizeof(clk), "%02d:%02d", tm.tm_hour, tm.tm_min);
    gfx_icon(IC_LOCK, 160.0f, 20.0f, 8.0f, C_DIM, 255);
    draw_text_cy(160, 55.0f, clk, 48.0f, C_TEXT, 255, 1);
    static const char *wd_zh[] = { "日", "一", "二", "三", "四", "五", "六" };
    static const char *wd_en[] = { "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday" };
    static const char *mon_en[] = { "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };
    char date[64];
    if (cfg_lang) {
        snprintf(date, sizeof(date), "%s, %s %d", wd_en[tm.tm_wday % 7], mon_en[tm.tm_mon % 12], tm.tm_mday);
    } else {
        snprintf(date, sizeof(date), "%d年%d月%d日 星期%s", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, wd_zh[tm.tm_wday % 7]);
    }
    draw_text_cy(160, 93.0f, date, UI_FS, C_DIM, 255, 1);
    if (g_lock_awake) {
        int shaking = lock_shaking(now);
        if (cfg_lock_pass_enabled()) {
            int wrong = g_lock_pass_wrong || shaking;
            draw_text_cy(160, 111.0f,
                         g_lock_pass_wrong ? L("密码错误，请重试", "Wrong password, try again")
                                           : L("输入密码后按 OK 解锁", "Enter password, then OK"),
                         UI_FS, wrong ? C_RED : C_DIM, 255, 1);
            int total = cfg_lock_pass_len;
            if (total <= 0) total = g_lock_pass_len > 0 ? g_lock_pass_len : 4;
            if (g_lock_pass_len > total) total = g_lock_pass_len;
            draw_lock_dots(160.0f, 132.0f, total, g_lock_pass_len, wrong, now);
        } else {
            draw_text_cy(160, 111.0f, L("连续按 3 次 OK 解锁", "Press OK 3 times to unlock"),
                         UI_FS, C_DIM, 255, 1);
            draw_lock_dots(160.0f, 132.0f, 3, g_lock_ok_count, shaking, now);
        }
    }
    draw_text_cy(160, 157.0f, brand_name(), UI_FS, C_YELLOW, 180, 1);
}

/* ---- embedded terminal ---- */
static uint16_t term_rgb565(uint32_t c)
{
    int r = (int)((c >> 16) & 255), g = (int)((c >> 8) & 255), b = (int)(c & 255);
    return RGB565(r, g, b);
}

static const TermCell *term_view_row(const Terminal *t, int r)
{
    int idx = t->hist_n + r - t->view_off;
    if (idx < 0) return NULL;
    if (idx < t->hist_n) return t->hist[idx];
    idx -= t->hist_n;
    if (idx >= TERM_ROWS) return NULL;
    return t->cells[idx];
}

static int term_utf8_enc(uint32_t cp, char *out)
{
    if (cp < 0x80) { out[0] = (char)cp; return 1; }
    if (cp < 0x800) {
        out[0] = (char)(0xC0 | (cp >> 6));
        out[1] = (char)(0x80 | (cp & 0x3F));
        return 2;
    }
    if (cp < 0x10000) {
        out[0] = (char)(0xE0 | (cp >> 12));
        out[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
        out[2] = (char)(0x80 | (cp & 0x3F));
        return 3;
    }
    out[0] = (char)(0xF0 | (cp >> 18));
    out[1] = (char)(0x80 | ((cp >> 12) & 0x3F));
    out[2] = (char)(0x80 | ((cp >> 6) & 0x3F));
    out[3] = (char)(0x80 | (cp & 0x3F));
    return 4;
}

static void render_term(long long now)
{
    Page *p = top();
    const char *title = (p->top == 2) ? "Python" : (p->top == 3 ? "SSH" : "CLI");
    const uint16_t tbg = RGB565(8, 13, 22);
    const uint16_t tfg = RGB565(225, 235, 245);
    draw_bg();
    draw_topbar(title, now);
    gfx_rrect(4, 27, 312, 115, 9, tbg, 255);
    gfx_rrect_stroke(4.5f, 27.5f, 311.0f, 114.0f, 8.5f, 1.0f, C_CARD_EDGE, 180);

    /* Keep terminal text aligned with the unified UI size at common scales,
     * while capping it where the 38-column grid would no longer fit. */
    float saved_scale = g_ui_scale;
    float term_scale = g_ui_scale < 1.23f ? g_ui_scale : 1.23f;
    gfx_set_text_scale(term_scale);
    const float x0 = 4.0f, y0 = 31.0f, lh = 15.5f;
    float cw = gfx_text_w("0", UI_FS);
    /* Nerd Font fallback glyphs (p10k prompt icons) must fit the same grid. */
    float nw = gfx_text_w("\xee\x82\xb0", UI_FS);
    if (nw > cw) cw = nw;
    nw = gfx_text_w("\xef\x81\xbb", UI_FS);
    if (nw > cw) cw = nw;
    if (cw * TERM_COLS > 308.0f) {
        term_scale *= 308.0f / (cw * TERM_COLS);
        gfx_set_text_scale(term_scale);
        cw = gfx_text_w("0", UI_FS);
        nw = gfx_text_w("\xee\x82\xb0", UI_FS);
        if (nw > cw) cw = nw;
        nw = gfx_text_w("\xef\x81\xbb", UI_FS);
        if (nw > cw) cw = nw;
    }
    for (int r = 0; r < TERM_ROWS; r++) {
        const TermCell *row = term_view_row(&g_term, r);
        float ry = y0 + r * lh;
        for (int c = 0; c < TERM_COLS; c++) {
            uint32_t cp = ' ';
            uint32_t fg24 = TERM_DEFAULT_COLOR, bg24 = TERM_DEFAULT_COLOR;
            uint8_t attr = 0;
            if (row) {
                const TermCell *cell = &row[c];
                cp = cell->cp;
                fg24 = cell->fg;
                bg24 = cell->bg;
                attr = cell->attr;
            }
            uint16_t fg = fg24 == TERM_DEFAULT_COLOR ? tfg : term_rgb565(fg24);
            uint16_t bg = bg24 == TERM_DEFAULT_COLOR ? tbg : term_rgb565(bg24);
            if (attr & TERM_ATTR_REVERSE) { uint16_t tmp = fg; fg = bg; bg = tmp; }
            int cur = (!g_term_exited && g_term.running && g_term.view_off == 0 &&
                       g_term_cursor_on && g_term.cursor_visible &&
                       r == g_term.cy && c == g_term.cx);
            if (g_sim && r == g_term.cy && c == g_term.cx && g_term_cursor_on) cur = 1;
            if (cur) { uint16_t tmp = fg; fg = bg; bg = tmp; }
            if (bg != tbg) gfx_fill_rect(x0 + c * cw, ry, cw, lh, bg);
            if (cp > 32 && !(attr & TERM_ATTR_INVISIBLE)) {
                char ub[8];
                int n = term_utf8_enc(cp, ub);
                ub[n] = 0;
                uint8_t alpha = (attr & TERM_ATTR_FAINT) ? 190 : 255;
                gfx_text((int)(x0 + c * cw), (int)(ry + 1.0f), ub, UI_FS, fg, alpha, 0);
            }
            if (attr & TERM_ATTR_UNDERLINE)
                gfx_fill_rect(x0 + c * cw, ry + 14.5f, cw, 1.0f, fg);
        }
    }
    gfx_set_text_scale(saved_scale);

    if (g_term.hist_n > 0) {
        float track_x = 312.4f, track_y = 32.0f, track_h = 105.0f;
        gfx_rrect(track_x, track_y, 2.0f, track_h, 1.0f, gfx_dim(C_CARD_EDGE, 180), 255);
        int total = g_term.hist_n + TERM_ROWS;
        float th = track_h * (float)TERM_ROWS / (float)(total > 0 ? total : 1);
        if (th < 8.0f) th = 8.0f;
        float max_off = (float)g_term.hist_n;
        float pos = max_off > 0 ? (float)g_term.view_off / max_off : 0.0f;
        float ty = track_y + (track_h - th) * (1.0f - pos);
        gfx_rrect(track_x, ty, 2.0f, th, 1.0f, C_ACCENT, 255);
    }

    Hint lhints[] = { { 0, L("PgUp/Dn", "PgUp/Dn"), L("滚动", "Scroll") } };
    Hint rhints[] = { { 0, "Esc", L("长按退出", "Hold to exit") } };
    draw_bottom(lhints, 1, rhints, 1);
}

static void draw_help_box(const char *title, const char *const *lines, int n)
{
    if (n > 4) n = 4;
    int h = 34 + n * 18;
    int y = 26 + (119 - h) / 2;
    gfx_blend_rect_rgb(0, 26, FB_W, 119, RGB565(2, 5, 10), 155);
    gfx_rrect(20, (float)y, 280, (float)h, 10, C_CARD, 252);
    gfx_rrect_stroke(20.5f, (float)y + 0.5f, 279, (float)h - 1, 9.5f, 1.0f, C_HL_EDGE, 230);
    draw_text_fit_cy(160, (float)(y + 17), title, UI_FS, 252, C_ACCENT, 255, 1);
    for (int i = 0; i < n; i++)
        draw_text_fit_cy(32, (float)(y + 36 + i * 18), lines[i], UI_FS, 256, C_TEXT, 255, 0);
    if (g_term_search_on) {
        gfx_rrect(10, 124, 300, 18, 7, C_CARD, 250);
        gfx_rrect_stroke(10.5f, 124.5f, 299, 17, 6.5f, 1.0f, C_HL_EDGE, 230);
        char sp[96];
        snprintf(sp, sizeof(sp), "%s %s_", L("查找:", "Find:"), g_term_search);
        draw_text_fit_cy(18, 133.0f, sp, UI_FS, 284.0f, C_TEXT, 255, 0);
    }
}

static void render_ssh(long long now)
{
    draw_bg();
    draw_topbar(L("SSH 客户端", "SSH Client"), now);
    gfx_rrect(4, 25, 312, 117, 9, C_CARD, 255);
    gfx_rrect_stroke(4.5f, 25.5f, 311.0f, 116.0f, 8.5f, 1.0f, C_CARD_EDGE, 255);
    const char *labels[4] = { L("主机", "Host"), L("端口", "Port"), L("用户", "User"), L("密钥", "Key") };
    for (int i = 0; i < 4; i++) {
        float ry = 31.0f + i * 18.0f;
        float cy = ry + 8.6f;
        int sel = (i == g_ssh_field && !g_ssh_help);
        if (sel) {
            gfx_rrect(7, ry, 306, 17.0f, 6.0f, C_HL, 255);
            gfx_rrect_stroke(7.5f, ry + 0.5f, 305, 16.0f, 5.5f, 1.0f, C_HL_EDGE, 190);
            gfx_rrect(10.5f, cy - 5.4f, 2.6f, 10.8f, 1.3f, C_ACCENT, 255);
        }
        draw_text_fit_cy(18, cy, labels[i], UI_FS, 42.0f, sel ? C_TEXT : C_DIM, 255, 0);
        char val[240];
        if (sel) {
            int cur = g_ssh_cursor[i];
            int n = (int)strlen(g_ssh_edit[i]);
            if (cur < 0) cur = 0;
            if (cur > n) cur = n;
            snprintf(val, sizeof(val), "%.*s_%s", cur, g_ssh_edit[i], g_ssh_edit[i] + cur);
        } else {
            snprintf(val, sizeof(val), "%s", g_ssh_edit[i][0] ? g_ssh_edit[i] : "-");
        }
        draw_text_fit_cy(62, cy, val, UI_FS, 236.0f, sel ? C_TEXT : C_DIM, 255, 0);
    }
    char pv[32];
    snprintf(pv, sizeof(pv), "%d/%d", g_ssh_prof_cur + 1, g_ssh_prof_n > 0 ? g_ssh_prof_n : 1);
    draw_text_cy(304, 36.0f, pv, 10.5f, C_DIMMER, 255, 2);
    if (g_ssh_status[0])
        draw_text_fit_cy(160, 113.0f, g_ssh_status, UI_FS, 284.0f,
                         g_ssh_status_err ? C_RED : C_GREEN, 255, 1);
    Hint lh[] = { { 0, "F2", L("配置", "Next") }, { 0, "F4", L("新建", "New") } };
    Hint rh[] = { { 0, "Tab", L("保存", "Save") }, { 0, "OK", L("连接", "Connect") } };
    draw_bottom(lh, 2, rh, 2);
    if (g_ssh_help) {
        const char *lines[5] = {
            L("↑↓ 选择主机/端口/用户/密钥", "Up/Down: Host/Port/User/Key"),
            L("Tab 保存当前配置", "Tab: save current profile"),
            L("F2 切换多配置 F4 新建", "F2: next profile, F4: new"),
            L("OK 连接并打开终端", "OK: connect in terminal"),
            L("Esc 返回，F1 帮助", "Esc: back, F1: help"),
        };
        draw_help_box(L("SSH 帮助", "SSH Help"), lines, 5);
    }
}

static void render_ipinfo(long long now)
{
    Page *p = top();
    draw_bg();
    draw_topbar("IP INFO", now);
    gfx_rrect(4, 27, 312, 115, 9, C_CARD, 255);
    gfx_rrect_stroke(4.5f, 27.5f, 311.0f, 114.0f, 8.5f, 1.0f, C_CARD_EDGE, 255);
    char user[64], host[128];
    sys_account_info(user, sizeof(user), host, sizeof(host));
    char head[160];
    snprintf(head, sizeof(head), "%s", host[0] ? host : "M5StackZero");
    draw_text_fit_cy(160, 35.5f, head, UI_FS, 284.0f, C_ACCENT, 255, 1);
    if (g_ip_n <= 0) {
        draw_text_fit_cy(160, 83.0f, L("未发现网络接口", "No network interface found."),
                         UI_FS, 280.0f, C_DIM, 255, 1);
    } else {
        const int rows = 4;
        for (int r = 0; r < rows; r++) {
            int idx = p->top + r;
            if (idx >= g_ip_n) break;
            NetIface *it = &g_ip_if[idx];
            float ry = 44.0f + r * 21.5f;
            float cy = ry + 10.1f;
            int sel = (idx == p->sel);
            if (sel) {
                gfx_rrect(7, ry, 306, 20.2f, 6.6f, C_HL, 255);
                gfx_rrect_stroke(7.5f, ry + 0.5f, 305, 19.2f, 6.2f, 1.0f, C_HL_EDGE, 185);
                gfx_rrect(10.5f, cy - 6.0f, 2.8f, 12.0f, 1.4f, C_ACCENT, 255);
            }
            gfx_circle(21.0f, cy, 2.6f, it->up ? C_GREEN : C_DIMMER, 255);
            draw_text_fit_cy(28, cy, it->name, UI_FS, 62.0f, sel ? C_TEXT : C_DIM, 255, 0);
            char addr[96];
            int pref = ip_mask_prefix(it->netmask);
            if (pref >= 0 && strcmp(it->addr, "-") != 0)
                snprintf(addr, sizeof(addr), "%s/%d", it->addr, pref);
            else
                snprintf(addr, sizeof(addr), "%s", it->addr);
            draw_text_fit_cy(95, cy, addr, UI_FS, 154.0f, sel ? C_TEXT : C_DIM, 255, 0);
            draw_text_fit_cy(301, cy, it->up ? "UP" : "DOWN", UI_FS, 44.0f,
                             it->up ? C_GREEN : C_DIMMER, 255, 2);
        }
        if (g_ip_n > rows) {
            float track_y = 32.0f, track_h = 103.0f;
            gfx_rrect(312.4f, track_y, 2.0f, track_h, 1.0f, gfx_dim(C_CARD_EDGE, 180), 255);
            float th = track_h * (float)rows / (float)g_ip_n;
            if (th < 10.0f) th = 10.0f;
            float max_top = (float)(g_ip_n - rows);
            float pos = max_top > 0 ? (float)p->top / max_top : 0.0f;
            gfx_rrect(312.4f, track_y + (track_h - th) * pos, 2.0f, th, 1.0f, C_ACCENT, 255);
        }
    }
    Hint lh[] = {
        { IC_ARROW_UP, "", "" },
        { IC_ARROW_DOWN, "", L("选择", "Sel") },
        { 0, "F1", L("帮助", "Help") },
    };
    Hint rh[] = { { 0, "Esc", L("返回", "Back") } };
    draw_bottom(lh, 3, rh, 1);
    if (g_ip_help) {
        const char *lines[4] = {
            L("显示本机网络接口与 IPv4", "Lists local interfaces and IPv4"),
            L("IPv4/掩码前缀，圆点表示连接状态", "IPv4/prefix; dot shows link state"),
            L("↑↓ 选择接口", "Up/Down: select interface"),
            L("每 1 秒自动刷新", "Refreshes every second"),
        };
        draw_help_box(L("IP 帮助", "IP Help"), lines, 4);
    }
}

static void render_snake(long long now)
{
    draw_bg();
    draw_topbar(L("贪吃蛇", "Snake"), now);
    const uint16_t bg = RGB565(13, 17, 23);
    const uint16_t gridc = RGB565(25, 34, 46);
    const uint16_t body = RGB565(46, 204, 113);
    const uint16_t head = RGB565(61, 255, 133);
    const uint16_t food = RGB565(231, 76, 60);
    const uint16_t txt = RGB565(230, 237, 243);
    const uint16_t dim = RGB565(126, 168, 216);
    gfx_rrect(4, 27, 312, 115, 9, bg, 255);
    gfx_rrect_stroke(4.5f, 27.5f, 311.0f, 114.0f, 8.5f, 1.0f, RGB565(31, 58, 95), 230);
    char sc[48];
    snprintf(sc, sizeof(sc), L("得分 %d", "Score %d"), g_snake.score);
    draw_text_fit_cy(306, 35.5f, sc, UI_FS, 120.0f, dim, 255, 2);
    const float gx = 60.0f, gy = 44.0f, cell = 5.0f;
    const float gw = 40 * cell, gh = 18 * cell;
    for (int c = 0; c <= 40; c++)
        gfx_fill_rect(gx + c * cell, gy, 0.5f, gh, gridc);
    for (int r = 0; r <= 18; r++)
        gfx_fill_rect(gx, gy + r * cell, gw, 0.5f, gridc);
    gfx_rrect(gx + g_snake.foodx * cell + 0.5f, gy + g_snake.foody * cell + 0.5f, cell - 1, cell - 1, 1.2f, food, 255);
    for (int i = g_snake.len - 1; i >= 0; i--) {
        int x = g_snake.sx[i], y = g_snake.sy[i];
        if (x < 0 || x >= 40 || y < 0 || y >= 18) continue;
        gfx_rrect(gx + x * cell + 0.4f, gy + y * cell + 0.4f, cell - 0.8f, cell - 0.8f, 1.0f,
                  i == 0 ? head : body, 255);
    }
    if (g_snake.state == SNAKE_READY) {
        gfx_blend_rect_rgb(gx, gy, gw, gh, RGB565(3, 6, 12), 160);
        draw_text_fit_cy(160, 67, L("经典贪吃蛇", "Classic Snake"), UI_FS, 200, txt, 255, 1);
        draw_text_fit_cy(160, 86, L("方向键 / F X Z C 移动", "Arrows / F X Z C: move"),
                         UI_FS, 250, dim, 255, 1);
        draw_text_fit_cy(160, 102, L("OK 开始 · Esc 退出", "OK: start · Esc: exit"),
                         UI_FS, 250, dim, 255, 1);
        char hb[48];
        snprintf(hb, sizeof(hb), L("最高 %d", "Best %d"), cfg_snake_hi);
        draw_text_fit_cy(160, 118, hb, UI_FS, 220, dim, 255, 1);
    } else if (g_snake.state == SNAKE_OVER) {
        gfx_blend_rect_rgb(gx, gy, gw, gh, RGB565(3, 6, 12), 175);
        draw_text_fit_cy(160, 63, L("游戏结束！", "Game Over!"), UI_FS, 230, txt, 255, 1);
        char msg[64];
        snprintf(msg, sizeof(msg), L("得分 %d", "Score %d"), g_snake.score);
        draw_text_fit_cy(160, 82, msg, UI_FS, 230, dim, 255, 1);
        draw_text_fit_cy(160, 99, L("OK 重新开始 · Esc 退出", "OK: restart · Esc: quit"),
                         UI_FS, 260, dim, 255, 1);
        char hb[48];
        snprintf(hb, sizeof(hb), L("最高 %d", "Best %d"), cfg_snake_hi);
        draw_text_fit_cy(160, 116, hb, UI_FS, 220, dim, 255, 1);
    }
    Hint lh[] = { { 0, "OK", L("开始", "Start") } };
    Hint rh[] = { { 0, "Esc", L("返回", "Back") } };
    if (g_snake.state == SNAKE_PLAY) {
        lh[0].key = ""; lh[0].icon = IC_ARROW_LEFT;
        Hint lh2[] = { { IC_ARROW_LEFT, "", "" }, { IC_ARROW_RIGHT, "", L("移动", "Move") } };
        Hint rh2[] = { { 0, "Esc", L("暂停", "Pause") } };
        draw_bottom(lh2, 2, rh2, 1);
        return;
    }
    if (g_snake.state == SNAKE_OVER) lh[0].label = L("重来", "Restart");
    draw_bottom(lh, 1, rh, 1);
    (void)now;
}

static void tank_draw_unit(float x, float y, uint16_t color, int dir)
{
    gfx_rrect(x + 1.6f, y + 1.6f, 7.8f, 7.8f, 1.8f, color, 255);
    gfx_rrect(x + 3.4f, y + 3.4f, 4.2f, 4.2f, 1.0f, RGB565(16, 27, 32), 255);
    gfx_circle(x + 5.5f, y + 5.5f, 2.0f, color, 255);
    if (dir == TDIR_UP) gfx_fill_rect(x + 4.8f, y + 0.4f, 1.4f, 5.2f, color);
    else if (dir == TDIR_DOWN) gfx_fill_rect(x + 4.8f, y + 5.4f, 1.4f, 5.2f, color);
    else if (dir == TDIR_LEFT) gfx_fill_rect(x + 0.4f, y + 4.8f, 5.2f, 1.4f, color);
    else gfx_fill_rect(x + 5.4f, y + 4.8f, 5.2f, 1.4f, color);
}

static void render_tank(long long now)
{
    draw_bg();
    draw_topbar(L("坦克大战", "Tank"), now);
    const uint16_t bg = RGB565(11, 15, 20);
    const uint16_t line = RGB565(24, 34, 45);
    const uint16_t ptxt = RGB565(230, 237, 243);
    const uint16_t dim = RGB565(126, 168, 216);
    const uint16_t pcol = RGB565(53, 208, 127);
    const uint16_t ecol = RGB565(230, 80, 69);
    const uint16_t pb = RGB565(244, 208, 63);
    const uint16_t eb = RGB565(255, 140, 66);
    gfx_rrect(4, 27, 312, 115, 9, bg, 255);
    gfx_rrect_stroke(4.5f, 27.5f, 311.0f, 114.0f, 8.5f, 1.0f, RGB565(47, 63, 79), 255);
    char sc[64];
    snprintf(sc, sizeof(sc), L("得分 %d  敌人 %d", "Score %d  Enemy %d"),
             g_tank.score, tank_enemies_left());
    draw_text_fit_cy(16, 36.5f, sc, UI_FS, 288.0f, dim, 255, 0);
    const float gx = 61.0f, gy = 47.0f, cell = 11.0f;
    const float gw = 18 * cell, gh = 8 * cell;
    for (int c = 0; c <= 18; c++) gfx_fill_rect(gx + c * cell, gy, 0.5f, gh, line);
    for (int r = 0; r <= 8; r++) gfx_fill_rect(gx, gy + r * cell, gw, 0.5f, line);
    for (int i = 0; i < 5; i++) if (g_tank.en[i].alive)
        tank_draw_unit(gx + g_tank.en[i].x * cell, gy + g_tank.en[i].y * cell, ecol, g_tank.en[i].dir);
    if (g_tank.palive)
        tank_draw_unit(gx + g_tank.px * cell, gy + g_tank.py * cell, pcol, g_tank.pdir);
    for (int i = 0; i < 24; i++) if (g_tank.bl[i].alive)
        gfx_circle(gx + g_tank.bl[i].x * cell + cell * 0.5f,
                   gy + g_tank.bl[i].y * cell + cell * 0.5f, 2.1f,
                   g_tank.bl[i].player ? pb : eb, 255);
    if (g_tank.over) {
        gfx_rrect(50, 56, 220, 63, 9, RGB565(17, 24, 39), 246);
        gfx_rrect_stroke(50.5f, 56.5f, 219, 62, 8.5f, 2.0f, g_tank.won ? C_GREEN : C_RED, 255);
        draw_text_fit_cy(160, 71, g_tank.won ? L("胜利！", "YOU WIN") : L("游戏结束", "GAME OVER"),
                         UI_FS, 200, g_tank.won ? C_GREEN : C_RED, 255, 1);
        char hb[48];
        snprintf(hb, sizeof(hb), L("最高 %d", "Best %d"), cfg_tank_hi);
        draw_text_fit_cy(160, 89, hb, UI_FS, 190, dim, 255, 1);
        draw_text_fit_cy(160, 106, L("空格 / OK 重新开始", "Space / OK: restart"),
                         UI_FS, 204, ptxt, 255, 1);
    }
    if (g_tank.over) {
        Hint lh[] = { { 0, "OK", L("重来", "Restart") } };
        Hint rh[] = { { 0, "Esc", L("返回", "Back") } };
        draw_bottom(lh, 1, rh, 1);
    } else {
        Hint lh[] = {
            { IC_ARROW_LEFT, "", "" },
            { IC_ARROW_RIGHT, "", L("移动", "Move") },
            { 0, "Space", L("开火", "Fire") },
        };
        Hint rh[] = { { 0, "Esc", L("返回", "Back") } };
        draw_bottom(lh, 3, rh, 1);
    }
    if (g_tank.help) {
        const char *lines[4] = {
            L("方向键 / F X Z C：移动", "Arrows / F X Z C: move"),
            L("空格：开火", "Space: fire"),
            L("获胜：消灭全部敌人", "Win: destroy all enemies"),
            L("失败：被敌方炮弹击中", "Lose: hit by enemy bullet"),
        };
        draw_help_box(L("坦克大战帮助", "Tank Help"), lines, 4);
    }
    (void)now;
}

static void draw_longpress_ring(long long now)
{
    long long t0; int dur;
    if (!longpress_ring_active(&t0, &dur)) return;
    long long elapsed = now - t0;
    if (elapsed < 100) return;
    if (elapsed < 0) elapsed = 0;
    if (elapsed > dur) elapsed = dur;
    float prog = (float)elapsed / (float)dur;
    float remfrac = 1.0f - prog;
    if (remfrac < 0.0f) remfrac = 0.0f;
    const float cx = 296.0f, cy = 38.5f, r = 8.6f;
    gfx_circle(cx, cy, 11.2f, C_CARD, 242);
    gfx_circle_stroke(cx, cy, 11.2f, 1.0f, C_HL_EDGE, 235);
    gfx_circle_stroke(cx, cy, r, 1.8f, C_CARD_EDGE, 220);
    float a1 = -90.0f + 360.0f * remfrac;
    if (remfrac > 0.004f)
        gfx_arc(cx, cy, r, -90.0f, a1, 2.5f, C_ACCENT, 255);
    int secs = (int)ceilf((float)(dur - elapsed) / 1000.0f);
    if (secs < 1) secs = 1;
    char nb[16];
    snprintf(nb, sizeof(nb), "%d", secs);
    float npx = 10.2f - 2.8f * prog; /* number visibly shrinks over time */
    draw_text_cy((int)lroundf(cx), cy, nb, npx, C_TEXT, 255, 1);
}

/* ---- top-level render ---- */
void app_render(long long now)
{
    if (g_locked) {
        render_lock(now);
        if (g_busy) draw_busy(now);
        return;
    }
    Page *p = top();
    switch (p->kind) {
    case PAGE_HOME: render_home(now); break;
    case PAGE_CATS: render_cats(now); break;
    case PAGE_ITEMS: render_items(now); break;
    case PAGE_CHOICE: render_choice(now); break;
    case PAGE_TEXT: render_text(now); break;
    case PAGE_INFO: render_info(now); break;
    case PAGE_WIFI: render_wifi(now); break;
    case PAGE_BT: render_bt(now); break;
    case PAGE_TIMESET: render_timeset(now); break;
    case PAGE_CONFIRM: render_confirm(now); break;
    case PAGE_TERM: render_term(now); break;
    case PAGE_SSH: render_ssh(now); break;
    case PAGE_IPINFO: render_ipinfo(now); break;
    case PAGE_STORAGE: render_storage(now); break;
    case PAGE_SNAKE: render_snake(now); break;
    case PAGE_TANK: render_tank(now); break;
    default: render_home(now); break;
    }
    if (p->kind != PAGE_WIFI) draw_toast(now);
    draw_osd(now);
    if (g_busy) draw_busy(now);
    draw_longpress_ring(now);
    if (g_help_open) draw_help_overlay(now);
}

/* ======================== init ======================== */
void app_init(void)
{
    cfg_load();
    apply_font_profile(cfg_font);
    gfx_theme_set(cfg_theme);
    apply_ui_scale();
    g_s.bright = 100;
    g_s.vol = 60;
    snprintf(g_s.tz, sizeof(g_s.tz), "Asia/Shanghai");
    g_s.ntp = 1;
    g_s.synced = 1;
    g_s.rtc = 1;
    apps_load();
    apps_state_load();
    g_apps_fs_sig = apps_fs_sig();
    long long now = sys_now_ms();
    g_last_activity = now;
    g_screen_off = 0;
    g_screen_off_t0 = 0;
    g_lock_t0 = 0;
    g_lock_awake = 0;
    g_lock_hold_active = 0;
    g_lock_hold_code = 0;
    g_lock_hold_t0 = 0;
    secure_zero(g_lock_pass_input, sizeof(g_lock_pass_input));
    g_lock_pass_len = 0;
    g_lock_pass_wrong = 0;
    g_lock_ok_count = 0;
    g_lock_shake_t0 = 0;
    g_sp = 1;
    memset(&g_st[0], 0, sizeof(g_st[0]));
    g_st[0].kind = PAGE_HOME;
    g_home_target = 0;
    g_home_sel = 0;
    car_eval(now);
    device_info_refresh();
    status_refresh_light();
    /* Bluetooth status comes from bluetoothctl (an external process).  Do not
     * wait for it before the first frame; the deferred heavy refresh 250 ms
     * after startup fills it in. */
    memset(&g_s.bt, 0, sizeof(g_s.bt));
    struct tm tm;
    sys_localtime(&tm);
    snprintf(g_last_clk_str, sizeof(g_last_clk_str), "%02d:%02d", tm.tm_hour, tm.tm_min);
    g_last_clk_check = now;
    g_light_ts = now;
    g_heavy_ts = -1000000;
    g_boot_heavy_at = now + 250;
}

void app_set_lang(int lang)
{
    cfg_lang = lang ? 1 : 0;
}

/* ======================== simulation setups ======================== */
int app_sim_screen(const char *name)
{
    g_locked = 0;
    g_lock_awake = 0;
    g_screen_off = 0;
    g_screen_off_t0 = 0;
    g_lock_t0 = 0;
    g_lock_hold_active = 0;
    g_lock_hold_code = 0;
    g_lock_hold_t0 = 0;
    secure_zero(g_lock_pass_input, sizeof(g_lock_pass_input));
    g_lock_pass_len = 0;
    g_lock_pass_wrong = 0;
    g_lock_pass_wrong_t0 = 0;
    g_lock_ok_count = 0;
    g_lock_shake_t0 = 0;
    home_overlay_reset();
    g_busy = NULL;
    g_toast_until = 0;
    g_car_anim = 0;
    g_sp = 1;
    memset(&g_st[0], 0, sizeof(g_st[0]));
    g_st[0].kind = PAGE_HOME;
    g_home_target = 0;
    g_home_sel = 0;
    g_car_pos = 0.0f;
    g_last_ts = 0;
    long long now = sys_now_ms();
    g_last_activity = now;
    status_refresh_heavy(now, 1);
    g_boot_heavy_at = 0;
    if (!strcmp(name, "home")) return 1;
    if (!strcmp(name, "help")) { g_help_open = 1; return 1; }
    if (!strcmp(name, "osd")) { osd_show(now - 300, 1, 70); g_osd_until = now + 1100; return 1; }
    if (!strcmp(name, "wifi_off")) { sys_wifi_set_enabled(0); status_refresh_light(); return 1; }
    if (!strcmp(name, "drawer")) { rebuild_drawer(); g_drawer_open = 1; g_drawer_anim = 1.0f; g_drawer_sel = 0; g_drawer_t0 = now; return 1; }
    if (!strcmp(name, "drawer2")) { g_drawer_open = 1; g_drawer_anim = 1.0f; g_drawer_sel = g_draw_n > 12 ? 12 : (g_draw_n > 0 ? g_draw_n - 1 : 0); g_drawer_t0 = now; return 1; }
    if (!strcmp(name, "drawer_scroll")) {
        g_drawer_open = 1; g_drawer_anim = 1.0f;
        g_drawer_sel = g_draw_n > 12 ? 12 : (g_draw_n > 0 ? g_draw_n - 1 : 0);
        g_drawer_t0 = now - 1100;
        return 1;
    }
    if (!strcmp(name, "brand")) {
        snprintf(cfg_brand, sizeof(cfg_brand), "CARD");
        g_bar_focus = QS_SETTINGS;
        return 1;
    }
    if (!strcmp(name, "bar")) { g_bar_focus = QS_BRIGHT; return 1; }
    if (!strcmp(name, "bar_settings")) { g_bar_focus = QS_SETTINGS; return 1; }
    if (!strcmp(name, "bar_edit")) { g_bar_edit_open = 1; g_bar_edit_sel = 1; return 1; }
    if (!strcmp(name, "move")) {
        if (g_car_n > 0) start_move_mode(g_car_ids[0], now);
        return 1;
    }
    if (!strcmp(name, "lp")) {
        if (g_car_n > 0) {
            g_lp_state = 1; g_lp_code = 57; g_lp_app = g_car_ids[0];
            g_lp_surface = 1; g_lp_t0 = now - LP_APP_MS / 2; g_lp_ui_next = now;
        }
        return 1;
    }
    if (!strcmp(name, "bar_custom")) {
        int ord[8] = { QS_SETTINGS, QS_CLOCK, QS_WIFI, QS_BRIGHT, QS_VOL, QS_BATT, QS_POWER, QS_BT };
        int on[8] = { 1, 1, 1, 1, 1, 1, 0, 0 };
        for (int i = 0; i < 8; i++) { cfg_bar_order[i] = ord[i]; cfg_bar_on[i] = on[i]; }
        g_bar_focus = QS_WIFI;
        return 1;
    }
    if (!strcmp(name, "bar_nozero")) {
        cfg_bar_on[0] = 0; cfg_bar_on[7] = 0;
        g_bar_focus = QS_BRIGHT;
        return 1;
    }
    if (!strcmp(name, "bar_wifi")) { g_bar_focus = QS_WIFI; return 1; }
    if (!strcmp(name, "bar_power")) { g_bar_focus = QS_POWER; return 1; }
    if (!strcmp(name, "bar_clock")) { g_bar_focus = QS_CLOCK; return 1; }
    if (!strcmp(name, "quick_bright")) { g_bar_focus = QS_BRIGHT; quick_open_panel(QS_BRIGHT, now); g_quick_anim = 1.0f; return 1; }
    if (!strcmp(name, "quick_vol")) { g_bar_focus = QS_VOL; quick_open_panel(QS_VOL, now); g_quick_anim = 1.0f; return 1; }
    if (!strcmp(name, "quick_wifi")) { g_bar_focus = QS_WIFI; quick_open_panel(QS_WIFI, now); g_quick_anim = 1.0f; return 1; }
    if (!strcmp(name, "quick_bt")) { g_bar_focus = QS_BT; quick_open_panel(QS_BT, now); g_quick_anim = 1.0f; return 1; }
    if (!strcmp(name, "quick_batt")) { g_bar_focus = QS_BATT; quick_open_panel(QS_BATT, now); g_quick_anim = 1.0f; return 1; }
    if (!strcmp(name, "quick_power")) { g_bar_focus = QS_POWER; quick_open_panel(QS_POWER, now); g_quick_anim = 1.0f; return 1; }
    if (!strcmp(name, "quick_clock")) { g_bar_focus = QS_CLOCK; quick_open_panel(QS_CLOCK, now); g_quick_anim = 1.0f; return 1; }
    if (!strcmp(name, "menu")) { g_app_menu_open = 1; g_app_menu_app = 0; g_app_menu_sel = 0; return 1; }
    if (!strcmp(name, "lock")) { g_locked = 1; g_lock_awake = 1; g_lock_t0 = now + 600000; g_lock_ok_count = 0; return 1; }
    if (!strcmp(name, "lockdots")) { g_locked = 1; g_lock_awake = 1; g_lock_t0 = now + 600000; g_lock_ok_count = 2; return 1; }
    if (!strcmp(name, "lockshake")) { g_locked = 1; g_lock_awake = 1; g_lock_t0 = now + 600000; g_lock_ok_count = 0; g_lock_shake_t0 = now - 60; return 1; }
    if (!strcmp(name, "lockpass")) {
        cfg_lock_pass_set("1234");
        g_locked = 1; g_lock_awake = 1; g_lock_t0 = now + 600000; /* keep lit for screenshots */
        snprintf(g_lock_pass_input, sizeof(g_lock_pass_input), "12");
        g_lock_pass_len = 2;
        return 1;
    }
    if (!strcmp(name, "lockpassedit")) {
        Page c = {0}; c.kind = PAGE_CATS; c.sel = 0; push_page(&c);
        Page p = {0}; p.kind = PAGE_ITEMS; p.cat = 0; p.sel = 3; push_page(&p);
        open_text(TXT_LOCK_PASS, L("设置锁屏密码", "Set Lock Password"), L("锁屏密码", "Lock password"), "",
                  L("输入密码并确认（1-63 位）", "Enter and confirm a password (1-63 chars)"), now);
        return 1;
    }
    if (!strcmp(name, "cats")) { Page p = {0}; p.kind = PAGE_CATS; p.sel = 0; push_page(&p); return 1; }
    if (!strcmp(name, "cats_sys")) { Page p = {0}; p.kind = PAGE_CATS; p.sel = CAT_SYS; p.top = CAT_SYS - UI_ROWS + 1; push_page(&p); return 1; }
    if (!strcmp(name, "screen")) { Page p = {0}; p.kind = PAGE_ITEMS; p.cat = 0; p.sel = 0; push_page(&p); return 1; }
    if (!strcmp(name, "darktime")) {
        Page c = {0}; c.kind = PAGE_CATS; c.sel = 0; push_page(&c);
        Page p = {0}; p.kind = PAGE_ITEMS; p.cat = 0; p.sel = 1; push_page(&p);
        Page q = {0}; q.kind = PAGE_CHOICE; q.cat = 0; q.item_idx = 1; q.sel = 0; push_page(&q);
        return 1;
    }
    if (!strcmp(name, "sound")) { Page p = {0}; p.kind = PAGE_ITEMS; p.cat = 1; p.sel = 0; push_page(&p); return 1; }
    if (!strcmp(name, "wifi")) { Page p = {0}; p.kind = PAGE_ITEMS; p.cat = 2; p.sel = 0; push_page(&p); return 1; }
    if (!strcmp(name, "wifilist")) {
        Page p = {0}; p.kind = PAGE_WIFI; push_page(&p);
        g_wifi_sel = 0; g_wifi_top = 0; wifi_reload();
        g_wifi_pending = 0;
        return 1;
    }
    if (!strcmp(name, "wifipass")) {
        Page p = {0}; p.kind = PAGE_WIFI; push_page(&p);
        g_wifi_sel = 0; wifi_reload();
        open_text(TXT_WIFI_PASS, L("输入密码", "Password"), "BM_WIFI_2.4G", "abcd", L("输入 Wi-Fi 密码后按 OK 连接", "Enter password and press OK"), now);
        return 1;
    }
    if (!strcmp(name, "bt")) {
        sys_bt_set_powered(1);
        BtInfo bi; if (sys_bt_info(&bi) == 0) g_s.bt = bi;
        Page p = {0}; p.kind = PAGE_ITEMS; p.cat = 4; p.sel = 0; push_page(&p); return 1;
    }
    if (!strcmp(name, "wifisaved")) {
        Page p = {0}; p.kind = PAGE_WIFI; push_page(&p);
        g_wifi_sel = 0; g_wifi_top = 0; g_wifi_tab = 1;
        wifi_reload(); wifi_saved_reload();
        g_wsaved_sel = 1; g_wifi_pending = 0;
        return 1;
    }
    if (!strcmp(name, "btlist")) {
        g_bt_mode = 0; g_bt_n = sys_bt_scan(g_bt, 24, 1); g_bt_sel = 0; g_bt_top = 0; g_bt_connected_idx = 0;
        Page p = {0}; p.kind = PAGE_BT; push_page(&p); return 1;
    }
    if (!strcmp(name, "btscan")) {
        g_bt_mode = 1; g_bt_n = sys_bt_scan(g_bt, 24, 0); g_bt_sel = 1; g_bt_top = 0; g_bt_connected_idx = 0;
        Page p = {0}; p.kind = PAGE_BT; push_page(&p); return 1;
    }
    if (!strcmp(name, "ssh")) { open_ssh_page(now); return 1; }
    if (!strcmp(name, "ipinfo")) { open_ipinfo(now); return 1; }
    if (!strcmp(name, "snake")) {
        open_snake(now);
        g_snake.state = SNAKE_PLAY;
        g_snake.len = 9;
        for (int i = 1; i < g_snake.len; i++) { g_snake.sx[i] = 20 - i; g_snake.sy[i] = 9; }
        g_snake.score = 60;
        g_snake.foodx = 27; g_snake.foody = 7;
        g_snake.next = now + 200;
        return 1;
    }
    if (!strcmp(name, "tank")) {
        open_tank(now);
        g_tank.en[0].y = 2;
        g_tank.en[1].y = 1; g_tank.en[1].x = 6;
        g_tank.bl[0].x = 9; g_tank.bl[0].y = 5; g_tank.bl[0].dir = TDIR_UP; g_tank.bl[0].player = 1; g_tank.bl[0].alive = 1;
        g_tank.score = 100; g_tank.tick = 3;
        g_tank.next = now + 80;
        return 1;
    }
    if (!strcmp(name, "cli")) { open_term(1, now); return 1; }
    if (!strcmp(name, "python")) { open_term(2, now); return 1; }
    if (!strcmp(name, "nerd")) {
        open_term(1, now);
        const char *demo = "\r\n\xEE\x82\xA0 main \xEE\x82\xB0 \xEF\x81\xBB ~ \xEF\x80\x8C ok \xEF\x80\x97 12:34\r\n";
        term_feed(&g_term, demo, strlen(demo));
        return 1;
    }
    if (!strcmp(name, "ext")) { Page p = {0}; p.kind = PAGE_ITEMS; p.cat = CAT_EXT; p.sel = 0; push_page(&p); return 1; }
    if (!strcmp(name, "battery")) { open_info(INFO_BATTERY, now); return 1; }
    if (!strcmp(name, "datetime")) { Page p = {0}; p.kind = PAGE_ITEMS; p.cat = CAT_TIME; p.sel = 1; push_page(&p); return 1; }
    if (!strcmp(name, "timeinfo")) { open_info(INFO_TIME, now); return 1; }
    if (!strcmp(name, "timeset")) { open_time_set(now); return 1; }
    if (!strcmp(name, "system")) { Page p = {0}; p.kind = PAGE_ITEMS; p.cat = CAT_SYS; p.sel = 0; push_page(&p); return 1; }
    if (!strcmp(name, "storage")) { open_info(INFO_STORAGE, now); return 1; }
    if (!strcmp(name, "about")) { open_info(INFO_ABOUT, now); return 1; }
    if (!strcmp(name, "device")) { open_info(INFO_DEVICE, now); return 1; }
    if (!strcmp(name, "dev")) { Page p = {0}; p.kind = PAGE_ITEMS; p.cat = CAT_DEV; p.sel = 0; push_page(&p); return 1; }
    if (!strcmp(name, "user")) { Page p = {0}; p.kind = PAGE_ITEMS; p.cat = CAT_USER; p.sel = 0; push_page(&p); return 1; }
    if (!strcmp(name, "userinfo")) { open_info(INFO_USER, now); return 1; }
    if (!strcmp(name, "userrename")) {
        Page p = {0}; p.kind = PAGE_ITEMS; p.cat = CAT_USER; p.sel = 1; push_page(&p);
        char user[64], host[128]; sys_account_info(user, sizeof(user), host, sizeof(host));
        open_text(TXT_USER_NAME, L("修改用户名", "Change Username"), L("新用户名", "New username"), user,
                  L("小写字母开头，可含 a-z 0-9 _ -，最长 32 位；确认后自动重启",
                    "Start with a-z; a-z 0-9 _ -; max 32; reboots after confirm"), now);
        return 1;
    }
    if (!strcmp(name, "userpass")) {
        Page p = {0}; p.kind = PAGE_ITEMS; p.cat = CAT_USER; p.sel = 2; push_page(&p);
        open_text(TXT_USER_PASS, L("修改密码", "Change Password"), L("新密码", "New password"), "",
                  L("输入新密码（至少 1 位，支持字母数字符号）", "Enter new password (at least 1 char)"), now);
        return 1;
    }
    if (!strcmp(name, "userconfirm")) {
        Page p = {0}; p.kind = PAGE_ITEMS; p.cat = CAT_USER; p.sel = 1; push_page(&p);
        snprintf(g_pending_new_user, sizeof(g_pending_new_user), "newuser");
        open_confirm(CA_USER_RENAME);
        return 1;
    }
    if (!strcmp(name, "lockkey")) {
        Page p = {0}; p.kind = PAGE_ITEMS; p.cat = CAT_LAUNCHER; p.sel = 2; push_page(&p);
        char kb[24];
        open_text(TXT_LOCK_KEY, L("长按锁屏键", "Hold-to-lock Key"),
                  L("当前按键", "Current key"),
                  lock_key_name(cfg_lock_key, kb, sizeof(kb)),
                  L("按任意键绑定（Esc 也可）", "Press any key to bind (Esc allowed)"), now);
        return 1;
    }
    if (!strcmp(name, "adb")) { open_info(INFO_ADB, now); return 1; }
    if (!strcmp(name, "confirmtime")) { open_time_set(now); open_confirm(CA_TIME); return 1; }
    if (!strcmp(name, "lang")) {
        Page q = {0}; q.kind = PAGE_CHOICE; q.cat = CAT_SYS; q.item_idx = 1; q.sel = cfg_lang; push_page(&q); return 1;
    }
    if (!strcmp(name, "font")) {
        Page c = {0}; c.kind = PAGE_CATS; c.sel = 0; push_page(&c);
        Page p = {0}; p.kind = PAGE_ITEMS; p.cat = 0; p.sel = 4; push_page(&p);
        Page q = {0}; q.kind = PAGE_CHOICE; q.cat = 0; q.item_idx = 4; q.sel = cfg_font; push_page(&q);
        return 1;
    }
    if (name[0] == 'F' && name[1] >= '0' && name[1] <= '9') {
        int fidx = atoi(name + 1);
        if (fidx >= 0 && fidx < g_font_profile_count) {
            cfg_font = fidx;
            cfg_scale = font_recommended_scale(cfg_font);
        } else cfg_font = CFG_FONT_DEFAULT;
        apply_font_profile(cfg_font);
        apply_ui_scale();
        Page c = {0}; c.kind = PAGE_CATS; c.sel = 0; push_page(&c);
        Page p = {0}; p.kind = PAGE_ITEMS; p.cat = 0; p.sel = 2; push_page(&p);
        Page q = {0}; q.kind = PAGE_CHOICE; q.cat = 0; q.item_idx = 2; q.sel = cfg_font; push_page(&q);
        return 1;
    }
    if (!strcmp(name, "confirm")) { open_confirm(CA_REBOOT); return 1; }
    if (!strcmp(name, "uninstall")) {
        snprintf(g_confirm_path, sizeof(g_confirm_path), "%s/applications/demo.desktop", sys_root());
        snprintf(g_confirm_name, sizeof(g_confirm_name), "%s", L("示例应用", "Sample App"));
        open_confirm(CA_APP_UNINSTALL);
        return 1;
    }
    if (!strcmp(name, "text")) {
        open_text(TXT_BT_ALIAS, L("蓝牙别名", "Alias"), L("蓝牙名称", "Bluetooth name"), "M5Zero", L("其他设备搜索时显示的名称", "Name shown to other devices"), now);
        return 1;
    }
    if (!strcmp(name, "ethinfo")) { open_info(INFO_ETH, now); return 1; }
    if (!strcmp(name, "speaker")) { Page p = {0}; p.kind = PAGE_ITEMS; p.cat = CAT_ETH; p.sel = 0; push_page(&p); return 1; }
    if (!strcmp(name, "launcher")) { Page p = {0}; p.kind = PAGE_ITEMS; p.cat = CAT_LAUNCHER; p.sel = 0; push_page(&p); return 1; }
    if (!strcmp(name, "launcher_off")) { cfg_tab_bar = 0; Page p = {0}; p.kind = PAGE_ITEMS; p.cat = CAT_LAUNCHER; p.sel = 0; push_page(&p); return 1; }
    return 0;
}
