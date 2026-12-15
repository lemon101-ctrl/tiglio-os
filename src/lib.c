/* Stringhe, memoria e file system in RAM. SPDX-License-Identifier: MIT */
#include "tiglio.h"

#pragma function(memset, memcpy, memmove, memcmp, strlen)

File fs[FS_FILES];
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

File *fs_find(const char *name)
{
    int i;
    for (i = 0; i < FS_FILES; i++)
        if (fs[i].used && str_eq(fs[i].name, name)) return &fs[i];
    return 0;
}

File *fs_create(const char *name)
{
    int i;
    File *f = fs_find(name);
    if (f) return f;
    for (i = 0; i < FS_FILES; i++)
        if (!fs[i].used) {
            fs[i].used = 1;
            fs[i].len = 0;
            fs[i].data[0] = 0;
            str_copy(fs[i].name, name, FS_NAME);
            return &fs[i];
        }
    return 0;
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
