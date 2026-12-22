/* 农历 / 节气（1900-2100，本地算，不查表文件）
 *
 * 数据来源是流传很广的两张表：
 *   - lunarInfo：每年 1 个 32 位整数，闰月 + 12/13 个月的大小月
 *   - sTermInfo：24 节气的分钟偏移，配合 1900-01-06 02:05 的基准时刻
 * 精度：节气在 1900-2100 之间可能有 ±1 天误差（够做日历显示，不做天文用途）。
 */
#include "lunar.h"

#include <stdio.h>
#include <string.h>

static const unsigned lunarInfo[] = {
    0x04bd8, 0x04ae0, 0x0a570, 0x054d5, 0x0d260, 0x0d950, 0x16554, 0x056a0, 0x09ad0, 0x055d2,
    0x04ae0, 0x0a5b6, 0x0a4d0, 0x0d250, 0x1d255, 0x0b540, 0x0d6a0, 0x0ada2, 0x095b0, 0x14977,
    0x04970, 0x0a4b0, 0x0b4b5, 0x06a50, 0x06d40, 0x1ab54, 0x02b60, 0x09570, 0x052f2, 0x04970,
    0x06566, 0x0d4a0, 0x0ea50, 0x06e95, 0x05ad0, 0x02b60, 0x186e3, 0x092e0, 0x1c8d7, 0x0c950,
    0x0d4a0, 0x1d8a6, 0x0b550, 0x056a0, 0x1a5b4, 0x025d0, 0x092d0, 0x0d2b2, 0x0a950, 0x0b557,
    0x06ca0, 0x0b550, 0x15355, 0x04da0, 0x0a5d0, 0x14573, 0x052d0, 0x0a9a8, 0x0e950, 0x06aa0,
    0x0aea6, 0x0ab50, 0x04b60, 0x0aae4, 0x0a570, 0x05260, 0x0f263, 0x0d950, 0x05b57, 0x056a0,
    0x096d0, 0x04dd5, 0x04ad0, 0x0a4d0, 0x0d4d4, 0x0d250, 0x0d558, 0x0b540, 0x0b5a0, 0x195a6,
    0x095b0, 0x049b0, 0x0a974, 0x0a4b0, 0x0b27a, 0x06a50, 0x06d40, 0x0af46, 0x0ab60, 0x09570,
    0x04af5, 0x04970, 0x064b0, 0x074a3, 0x0ea50, 0x06b58, 0x05ac0, 0x0ab60, 0x096d5, 0x092e0,
    0x0c960, 0x0d954, 0x0d4a0, 0x0da50, 0x07552, 0x056a0, 0x0abb7, 0x025d0, 0x092d0, 0x0cab5,
    0x0a950, 0x0b4a0, 0x0baa4, 0x0ad50, 0x055d9, 0x04ba0, 0x0a5b0, 0x15176, 0x052b0, 0x0a930,
    0x07954, 0x06aa0, 0x0ad50, 0x05b52, 0x04b60, 0x0a6e6, 0x0a4e0, 0x0d260, 0x0ea65, 0x0d530,
    0x05aa0, 0x076a3, 0x096d0, 0x04afb, 0x04ad0, 0x0a4d0, 0x1d0b6, 0x0d250, 0x0d520, 0x0dd45,
    0x0b5a0, 0x056d0, 0x055b2, 0x049b0, 0x0a577, 0x0a4b0, 0x0aa50, 0x1b255, 0x06d20, 0x0ada0,
    0x14b63, 0x09370, 0x049f8, 0x04970, 0x064b0, 0x168a6, 0x0ea50, 0x06b20, 0x1a6c4, 0x0aae0,
    0x0a2e0, 0x0d2e3, 0x0c960, 0x0d557, 0x0d4a0, 0x0da50, 0x05d55, 0x056a0, 0x0a6d0, 0x055d4,
    0x052d0, 0x0a9b8, 0x0a950, 0x0b4a0, 0x0b6a6, 0x0ad50, 0x055a0, 0x0aba4, 0x0a5b0, 0x052b0,
    0x0b273, 0x06930, 0x07337, 0x06aa0, 0x0ad50, 0x14b55, 0x04b60, 0x0a570, 0x054e4, 0x0d160,
    0x0e968, 0x0d520, 0x0daa0, 0x16aa6, 0x056d0, 0x04ae0, 0x0a9d4, 0x0a2d0, 0x0d150, 0x0f252,
    0x0d520,
};
#define LUNAR_MIN_YEAR 1900
#define LUNAR_MAX_YEAR 2100
#define LUNAR_N ((int)(sizeof lunarInfo / sizeof lunarInfo[0]))

/* 24 节气的分钟偏移，从「小寒」开始 */
static const int sTermInfo[24] = {
    0,     21208, 42467, 63836, 85337, 107014, 128867, 150921,
    173149, 195551, 218072, 240693, 263343, 285989, 308563, 331033,
    353350, 375494, 397447, 419210, 440795, 462224, 483532, 504758,
};

static const char *const TERM_NAME[24] = {
    "小寒", "大寒", "立春", "雨水", "惊蛰", "春分", "清明", "谷雨",
    "立夏", "小满", "芒种", "夏至", "小暑", "大暑", "立秋", "处暑",
    "白露", "秋分", "寒露", "霜降", "立冬", "小雪", "大雪", "冬至",
};

static const char *const MONTH_NAME[12] = {
    "正月", "二月", "三月", "四月", "五月", "六月", "七月", "八月",
    "九月", "十月", "冬月", "腊月",
};

static const char *const DAY_NAME1[10] = { "初", "十", "廿", "三" };
static const char *const DAY_NAME2[10] = { "日", "一", "二", "三", "四", "五", "六", "七", "八", "九" };
static const char *const GAN[10] = { "甲", "乙", "丙", "丁", "戊", "己", "庚", "辛", "壬", "癸" };
static const char *const ZHI[12] = { "子", "丑", "寅", "卯", "辰", "巳", "午", "未", "申", "酉", "戌", "亥" };
static const char *const ZODIAC[12] = { "鼠", "牛", "虎", "兔", "龙", "蛇", "马", "羊", "猴", "鸡", "狗", "猪" };

static int year_info(int y)
{
    int i = y - LUNAR_MIN_YEAR;
    if (i < 0) i = 0;
    if (i >= LUNAR_N) i = LUNAR_N - 1;
    return (int)lunarInfo[i];
}

/* 某农历年闰几月（0 = 无闰月） */
static int leap_month(int y) { return year_info(y) & 0xf; }

/* 闰月天数 */
static int leap_days(int y)
{
    if (!leap_month(y)) return 0;
    return (year_info(y) & 0x10000) ? 30 : 29;
}

/* 某农历月天数（m = 1..12） */
static int month_days(int y, int m)
{
    return (year_info(y) & (0x10000 >> m)) ? 30 : 29;
}

/* 某农历年总天数 */
static int year_days(int y)
{
    int sum = 348; /* 12 * 29 */
    int info = year_info(y);
    for (int i = 0x8000; i > 0x8; i >>= 1)
        if (info & i) sum++;
    return sum + leap_days(y);
}

/* 公历 → 距 1900-01-31 的天数（1900-01-31 是农历 1900 年正月初一） */
static long solar_days(int y, int m, int d)
{
    static const int md[] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    long n = 0;
    for (int yy = 1900; yy < y; yy++) n += 365 + ((yy % 4 == 0 && yy % 100 != 0) || yy % 400 == 0);
    for (int mm = 1; mm < m; mm++) {
        n += md[mm - 1];
        if (mm == 2 && ((y % 4 == 0 && y % 100 != 0) || y % 400 == 0)) n++;
    }
    return n + (d - 31); /* 1900-01-31 作为 0 点 */
}

static const char *day_name(int d, char *buf, size_t n)
{
    if (d == 10) snprintf(buf, n, "初十");
    else if (d == 20) snprintf(buf, n, "二十");
    else if (d == 30) snprintf(buf, n, "三十");
    else snprintf(buf, n, "%s%s", DAY_NAME1[d / 10], DAY_NAME2[d % 10]);
    return buf;
}

int lunar_from_solar(int y, int m, int d, LunarDate *out)
{
    if (!out) return -1;
    memset(out, 0, sizeof *out);
    if (y < LUNAR_MIN_YEAR || y > LUNAR_MAX_YEAR) return -1;
    long offset = solar_days(y, m, d);
    if (offset < 0) return -1;

    int ly = LUNAR_MIN_YEAR;
    while (ly <= LUNAR_MAX_YEAR && offset >= year_days(ly)) {
        offset -= year_days(ly);
        ly++;
    }
    if (ly > LUNAR_MAX_YEAR) return -1;

    int leap = leap_month(ly);
    int is_leap = 0, lm = 1;
    for (lm = 1; lm <= 12; lm++) {
        int days = (is_leap ? leap_days(ly) : month_days(ly, lm));
        if (offset < days) break;
        offset -= days;
        if (leap == lm && !is_leap) { /* 闰月在 lm 之后再来一次 */
            is_leap = 1;
            lm--; /* 让循环重跑同一个 lm（闰月） */
        } else {
            is_leap = 0;
        }
    }
    if (lm > 12) lm = 12;

    out->year = ly;
    out->month = lm;
    out->day = (int)offset + 1;
    out->leap = is_leap;
    snprintf(out->month_name, sizeof out->month_name, "%s%s", is_leap ? "闰" : "", MONTH_NAME[lm - 1]);
    char tmp[8];
    snprintf(out->day_name, sizeof out->day_name, "%s", day_name(out->day, tmp, sizeof tmp));
    snprintf(out->ganzhi, sizeof out->ganzhi, "%s%s", GAN[(ly - 4) % 10], ZHI[(ly - 4) % 12]);
    snprintf(out->zodiac, sizeof out->zodiac, "%s", ZODIAC[(ly - 4) % 12]);
    return 0;
}

/* 某年第 n 个节气（n = 0..23，0 = 小寒）的公历日期 */
static void term_date(int y, int n, int *tm, int *td)
{
    if (n < 0) n = 0;
    if (n > 23) n = 23;
    /* 基准：1900-01-06 02:05 UTC+8 起算，回归年长度 31556925974.7 ms */
    double ms = 31556925974.7 * (double)(y - 1900) + (double)sTermInfo[n] * 60000.0;
    long minutes = (long)(ms / 60000.0);
    /* 1900-01-06 02:05 起的分钟数 → 日期（用简化儒略日换算，避开时区库） */
    long total = minutes + 5; /* 02:05 -> 从 00:00 起 125 分钟 = 2*60+5 */
    long days = total / (24 * 60);
    /* 1900-01-06 的日序（相对 1900-01-01） */
    long base = 5; /* Jan 6 是第 6 天，0 基 = 5 */
    long dd = base + days;
    int yy = 1900;
    for (;;) {
        int len = 365 + ((yy % 4 == 0 && yy % 100 != 0) || yy % 400 == 0);
        if (dd < len) break;
        dd -= len;
        yy++;
    }
    static const int md[] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    int mm = 1;
    for (;;) {
        int len = md[mm - 1];
        if (mm == 2 && ((yy % 4 == 0 && yy % 100 != 0) || yy % 400 == 0)) len = 29;
        if (dd < len) break;
        dd -= len;
        mm++;
    }
    if (tm) *tm = mm;
    if (td) *td = (int)dd + 1;
}

const char *solar_term_on(int y, int m, int d)
{
    if (y < LUNAR_MIN_YEAR || y > LUNAR_MAX_YEAR) return NULL;
    for (int n = 0; n < 24; n++) {
        int tm, td;
        term_date(y, n, &tm, &td);
        if (tm == m && td == d) return TERM_NAME[n];
    }
    return NULL;
}

const char *solar_term_name(int idx) { return (idx >= 0 && idx < 24) ? TERM_NAME[idx] : ""; }
