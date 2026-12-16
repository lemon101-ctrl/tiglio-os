/* Stringhe, memoria e file system in RAM. SPDX-License-Identifier: MIT */
#include "tiglio.h"

#pragma function(memset, memcpy, memmove, memcmp, strlen)

int lang_it = 0;

void __movsb(unsigned char *, unsigned char const *, unsigned __int64);
void __stosb(unsigned char *, unsigned char, unsigned __int64);
#pragma intrinsic(__movsb, __stosb)

void *memset(void *d, int c, unsigned __int64 n)
{
    __stosb(d, (u8)c, n);
    return d;
}

void *memcpy(void *d, const void *s, unsigned __int64 n)
{
    __movsb(d, s, n);
    return d;
}

int str_len(const char *s) { int n = 0; while (s[n]) n++; return n; }

int str_eq(const char *a, const char *b)
{
    while (*a && *a == *b) { a++; b++; }
    return *a == *b;
}

void str_copy(char *dst, const char *src, int max)
{
    int i;
    for (i = 0; i < max - 1 && src[i]; i++) dst[i] = src[i];
    dst[i] = 0;
}

void str_num(char *dst, u64 n, int min_digits)
{
    char tmp[24];
    int len = 0, i = 0;
    do { tmp[len++] = (char)('0' + n % 10); n /= 10; } while (n || len < min_digits);
    while (len) dst[i++] = tmp[--len];
    dst[i] = 0;
}

/* Orologio CMOS -> secondi dal 1/1/2000 (e ritorno). */
static u8 cmos_reg(u8 reg) { __outbyte(0x70, reg); return __inbyte(0x71); }
static const u16 month_days[12] = {0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334};

u32 clock_now(void)
{
    int r[6], i, b, wait = 100000;
    u32 days;
    while (wait-- && (cmos_reg(0x0A) & 0x80)) ;
    r[0] = cmos_reg(0); r[1] = cmos_reg(2); r[2] = cmos_reg(4) & 0x7F;
    r[3] = cmos_reg(7); r[4] = cmos_reg(8); r[5] = cmos_reg(9);
    b = cmos_reg(0x0B);
    if (!(b & 4)) for (i = 0; i < 6; i++) r[i] = (r[i] & 15) + (r[i] >> 4) * 10;
    if (r[4] < 1 || r[4] > 12) return 0;
    days = (u32)r[5] * 365 + ((u32)r[5] + 3) / 4 + month_days[r[4] - 1] + (u32)r[3] - 1;
    if (r[4] > 2 && r[5] % 4 == 0) days++;
    return days * 86400 + (u32)r[2] * 3600 + (u32)r[1] * 60 + (u32)r[0];
}

void clock_parts(u32 t, int *year, int *month, int *day, int *hour, int *minute)
{
    u32 days = t / 86400, y = 0, m = 0;
    *hour = (int)(t % 86400 / 3600);
    *minute = (int)(t % 3600 / 60);
    for (;;) {
        u32 len = y % 4 == 0 ? 366 : 365;
        if (days < len) break;
        days -= len;
        y++;
    }
    for (m = 11; m > 0; m--) {
        u32 start = month_days[m] + (m > 1 && y % 4 == 0 ? 1 : 0);
        if (days >= start) { days -= start; break; }
    }
    *year = 2000 + (int)y;
    *month = (int)m + 1;
    *day = (int)days + 1;
}

/* Servono a BearSSL. */
void *memmove(void *d, const void *s, unsigned __int64 n)
{
    volatile u8 *to = d;
    const u8 *from = s;
    if ((const u8 *)d <= from) while (n--) *to++ = *from++;
    else while (n--) to[n] = from[n];
    return d;
}

int memcmp(const void *a, const void *b, unsigned __int64 n)
{
    const u8 *x = a, *y = b;
    for (; n; n--, x++, y++)
        if (*x != *y) return *x - *y;
    return 0;
}

unsigned __int64 strlen(const char *s)
{
    unsigned __int64 n = 0;
    while (((volatile const char *)s)[n]) n++;
    return n;
}
