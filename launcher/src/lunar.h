/* 农历 / 节气（见 lunar.c 的说明） */
#ifndef LUNAR_H
#define LUNAR_H

#include <stddef.h>

typedef struct LunarDate {
    int year, month, day, leap;     /* 农历年 / 月(1..12) / 日(1..30) / 是否闰月 */
    char month_name[16];            /* 正月 / 闰四月 / 闰腊月（「闰」+2 字 = 9 字节，8 不够） */
    char day_name[8];               /* 初一 / 廿三 / 三十 */
    char ganzhi[8];                 /* 丙午 … */
    char zodiac[8];                 /* 马 … */
} LunarDate;

/* 公历 → 农历；超出 1900-2100 返回 -1 */
int lunar_from_solar(int y, int m, int d, LunarDate *out);

/* 该公历日是节气就返回名字（如「小雪」），否则 NULL */
const char *solar_term_on(int y, int m, int d);

/* 第 idx 个节气（0 = 小寒）的名字 */
const char *solar_term_name(int idx);

#endif
