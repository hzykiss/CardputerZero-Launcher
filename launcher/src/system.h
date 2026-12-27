#ifndef ZERO_LAUNCHER_SYSTEM_H
#define ZERO_LAUNCHER_SYSTEM_H

#include <stddef.h>
#include <stdint.h>
#include <time.h>

typedef struct {
    char ssid[64];
    int signal;
    int secure;
    int in_use;
} WifiNet;

typedef struct {
    char mac[20];
    char name[64];
    int paired;
    int connected;
} BtDev;

typedef struct {
    char uuid[64];
    char name[64];
    int active;
} WifiSaved;

typedef struct {
    int present;
    int powered;
    int discoverable;
    char alias[64];
    char mac[20];
} BtInfo;

typedef struct {
    int present;
    int pct;
    int charging;
    int full;
    int voltage_mv;
    int current_ma;
    int temp_c10;
    int remain_mah;
    int full_mah;
    int design_mah;
    int health_pct;
    int power_mw;
} BatteryInfo;

typedef struct {
    char sysname[32];
    char release[96];
    char hostname[64];
    char ip[40];
    int uptime_s;
} AboutInfo;

typedef struct {
    int valid;
    int enabled;
    int active;
    int peripheral;
    int auths;
} AdbInfo;

typedef struct {
    char name[32];
    char addr[64];
    char netmask[64];
    int up;
} NetIface;

extern int g_sim;
extern void (*sys_present_cb)(void);
extern void (*sys_drain_input_cb)(void);

void sys_set_root(const char *root);
const char *sys_root(void);
const char *sys_home(void);
long long sys_now_ms(void);
void sys_reap(void);
int  sys_read_file(const char *path, char *buf, size_t cap);
int  sys_read_int_file(const char *path, int def);
int  sys_write_int_file(const char *path, int val);
int  sys_write_file(const char *path, const char *data);

/* Font profiles.  A new font must be added here together with its tested
 * default UI scale (percent, 5-step 100..300) and persistent config id so
 * selecting it automatically picks the clearest scale.  Keep CFG_FONT_DEFAULT
 * in sync with its profile index. */
typedef struct {
    const char *file;
    const char *zh;
    const char *en;
    int default_scale;
    int persist_id;
} FontProfile;
extern const FontProfile g_font_profiles[];
extern const int g_font_profile_count;
#define CFG_FONT_DEFAULT 1 /* Pixel Mono profile index */

/* config */
extern int cfg_lang;       /* 0 = 中文, 1 = English */
extern int cfg_font;       /* UI font profile index */
extern int cfg_theme;      /* 0 = dark, 1 = light */
extern int cfg_icon_style; /* 0 = color, 1 = mono, 2 = accent */
extern int cfg_scale;      /* UI scale percent 100..300 */
extern int cfg_lock_time; /* index 0..6: idle timeout before locking */
extern int cfg_screen_off_delay; /* index 0..7: screen-off delay after lock */
extern int cfg_lock_key; /* evdev keycode for long-press lock on home */
extern char cfg_lock_pass_hash[65]; /* SHA-256 hex; empty = lock password disabled */
extern int cfg_lock_pass_len; /* configured password length (for lock-screen progress dots) */
extern int cfg_external_kb;
extern int cfg_eth_on;
extern int cfg_sound;     /* key sound effects on/off, default 1 */
extern int cfg_bt_named_only; /* hide unnamed BT devices (official default 1) */
extern int cfg_tab_bar; /* home Tab enters top bar (0: Up enters top bar) */
/* Saved SSH connection profile (official keys ssh_host/ssh_port/ssh_user). */
extern char cfg_brand[24]; /* configurable top-left brand name */
extern char cfg_ssh_host[128];
extern char cfg_ssh_port[16];
extern char cfg_ssh_user[128];
extern char cfg_ssh_key[256];
extern int cfg_snake_hi;
extern int cfg_tank_hi;
#define CFG_BAR_MAX 8
/* Top-bar quick icons (1..8): screen order left->right and visibility. */
extern int cfg_bar_order[CFG_BAR_MAX];
extern int cfg_bar_on[CFG_BAR_MAX];
void cfg_load(void);
void cfg_save(void);
int  cfg_lock_seconds(void); /* 0 = never */
int  cfg_screen_off_delay_seconds(void); /* -1 = never, 0 = immediate */
int  cfg_lock_pass_enabled(void);
void cfg_lock_pass_set(const char *password);
int  cfg_lock_pass_verify(const char *password);

/* screen */
int  sys_brightness_get(void);
int  sys_brightness_set(int pct);
void sys_backlight_raw(int raw);
int  sys_backlight_max(void);
int  sys_saved_brightness_get(void);

/* volume */
int  sys_volume_get(void);
int  sys_volume_set(int pct);

/* wifi */
int  sys_wlan_link_up(void);
int  sys_wlan_carrier(void);
int  sys_wifi_enabled(void);
int  sys_wifi_set_enabled(int on);
int  sys_wifi_connected(char *ssid, size_t n);
int  sys_wifi_scan(WifiNet *nets, int max);
void sys_wifi_rescan_async(void);
int  sys_wifi_connect(const char *ssid, const char *pass);
int  sys_wifi_saved(WifiSaved *out, int max);
int  sys_wifi_activate(const char *uuid, const char *name);
int  sys_wifi_forget(const char *uuid, const char *name);

/* ethernet */
int  sys_eth_info(char lines[][96], int max);
int  sys_eth_set_enabled(int on);

/* bluetooth */
int  sys_bt_info(BtInfo *out);
void sys_bt_quick(int *present, int *powered);
int  sys_bt_set_powered(int on);
int  sys_bt_set_alias(const char *alias);
int  sys_bt_set_discoverable(int on);
int  sys_bt_scan(BtDev *devs, int max, int paired_only);
int  sys_bt_connect(const char *mac);
int  sys_bt_disconnect(const char *mac);
int  sys_bt_remove(const char *mac);

/* gpio leds */
int  sys_led_get(const char *name);
void sys_led_set(const char *name, int on);

/* battery */
BatteryInfo sys_battery(void);

/* time */
int  sys_ntp_get(void);
int  sys_ntp_set(int on);
int  sys_set_time(int year, int mon, int day, int hour, int min);
void sys_localtime(struct tm *tm);
int  sys_timezone(char *out, size_t n);
void sys_time_status(int *ntp, int *synced, char *tz, size_t tzn);
int  sys_timezone_set(const char *tz);
int  sys_clock_synced(void);
int  sys_rtc_present(void);

/* info */
void sys_storage_info(char *used, size_t un, char *total, size_t tn, char *avail, size_t an, char *fs, size_t fn);
void sys_about_info(AboutInfo *out);
int  sys_reboot(void);
int  sys_poweroff(void);
int  sys_launch(const char *cmd);
const char *sys_ip_address(void);
int  sys_net_ifaces(NetIface *out, int max);
void sys_account_info(char *user, size_t un, char *host, size_t hn);
int  sys_adb_status(AdbInfo *out);
int  sys_adb_set(int on);

/* storage / USB management */
int  sys_storage_list(char lines[][96], int max);
int  sys_usb_list(char lines[][96], int max);
int  sys_storage_cleanup(int mode); /* 0 logs, 1 caches, 2 both */
int  sys_usb_unmount_all(void);
/* Low-power helper: on = force powersave cpufreq governor while locked/off,
 * off = restore the governors saved when entering low-power mode. */
int  sys_power_save(int enable);

/* screenshot / diagnostics / app management */
int  sys_diag_export(char *path, size_t pn, const char *extra);
int  sys_boot_time(char *out, size_t n);
int  sys_app_uninstall(const char *desktop_file);
int  sys_ssh_known_hosts_clear(void);

/* account management (root helper, optional error message) */
int  sys_user_rename(const char *new_name, char *msg, size_t msg_n);
int  sys_user_set_password(const char *password, char *msg, size_t msg_n);

/* Store-edition launcher switcher actions (credentials supplied by the user).
 * action is "deploy" (install full launcher/autostart) or "switch" (switch
 * the active desktop to the installed launcher). */
int  sys_store_action(const char *action, const char *admin_user, const char *password,
                      char *msg, size_t msg_n);

#endif
