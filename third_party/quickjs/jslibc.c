/* Libreria C minima per QuickJS dentro Tiglio OS: memoria, testo, stampa
   formattata, orologio. La matematica viene da musl (cartella libm).
   SPDX-License-Identifier: MIT */
#include <stddef.h>
#include <stdint.h>
#include <stdarg.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <time.h>
#include <math.h>
#include "dtoa.h"

#pragma function(strcmp, strcpy, strcat, memchr, abs, labs, llabs)

void *kmalloc(unsigned long long size);
void kfree(void *p);
extern volatile unsigned long long ticks;          /* 100 al secondo */
void __outbyte(unsigned short, unsigned char);
unsigned char __inbyte(unsigned short);
#pragma intrinsic(__outbyte, __inbyte)
void js_console_write(const char *s, int n);       /* in src/js.c */

int _fltused = 0;
int errno = 0;

/* ---------- memoria ----------
   L'allocatore del kernel scorre tutta la memoria a ogni chiamata: per i
   milioni di piccoli oggetti di JavaScript si usano classi di misura con
   liste libere, ricavate da blocchi grandi. Ogni oggetto ha 16 byte davanti
   con la sua classe (o la misura, per quelli grandi). */

#define SLAB (256 * 1024)
static const unsigned class_size[] = {16, 32, 48, 64, 80, 96, 128, 160, 192, 256, 320, 384, 512, 768, 1024, 1536, 2048, 3072, 4096};
#define NCLASS (sizeof(class_size) / sizeof(class_size[0]))
#define BIG 0xffffffffu
typedef struct { unsigned cls, pad; size_t size; } Head;
typedef struct FreeObj { struct FreeObj *next; } FreeObj;
static FreeObj *free_list[NCLASS];
static char *slab_at, *slab_end;
static size_t js_in_use;

static int class_of(size_t n)
{
    int i;
    for (i = 0; i < (int)NCLASS; i++) if (n <= class_size[i]) return i;
    return -1;
}

void *malloc(size_t n)
{
    int c = class_of(n);
    Head *h;
    if (c < 0) {
        h = kmalloc(n + sizeof(Head));
        if (!h) return 0;
        h->cls = BIG;
        h->size = n;
        js_in_use += n;
        return h + 1;
    }
    if (free_list[c]) {
        h = (Head *)free_list[c] - 1;
        free_list[c] = free_list[c]->next;
    } else {
        size_t need = sizeof(Head) + class_size[c];
        if (!slab_at || slab_at + need > slab_end) {
            slab_at = kmalloc(SLAB);
            if (!slab_at) return 0;
            slab_end = slab_at + SLAB;
        }
        h = (Head *)slab_at;
        slab_at += need;
    }
    h->cls = (unsigned)c;
    h->size = n;
    js_in_use += class_size[c];
    return h + 1;
}

void free(void *p)
{
    Head *h;
    if (!p) return;
    h = (Head *)p - 1;
    if (h->cls == BIG) { js_in_use -= h->size; kfree(h); return; }
    js_in_use -= class_size[h->cls];
    ((FreeObj *)p)->next = free_list[h->cls];
    free_list[h->cls] = p;
}

size_t _msize(void *p)
{
    Head *h = (Head *)p - 1;
    return h->cls == BIG ? h->size : class_size[h->cls];
}

void *calloc(size_t n, size_t size)
{
    void *p;
    if (size && n > (size_t)-1 / size) return 0;
    p = malloc(n * size);
    if (p) memset(p, 0, n * size);
    return p;
}

void *realloc(void *p, size_t n)
{
    void *q;
    size_t old;
    if (!p) return malloc(n);
    if (!n) { free(p); return 0; }
    old = _msize(p);
    if (n <= old && ((Head *)p - 1)->cls != BIG) { ((Head *)p - 1)->size = n; return p; }
    q = malloc(n);
    if (!q) return 0;
    memcpy(q, p, old < n ? old : n);
    free(p);
    return q;
}

size_t js_heap_in_use(void) { return js_in_use; }

/* ---------- errori gravi ---------- */

__declspec(noreturn) void abort(void)
{
    js_console_write("[JavaScript] errore interno: abort\n", 35);
    for (;;) ;
}
__declspec(noreturn) void exit(int code) { (void)code; abort(); }
void tiglio_assert_fail(const char *expr, const char *file, int line)
{
    (void)expr; (void)file; (void)line;
    abort();
}

/* ---------- testo ---------- */

/* strlen viene dal kernel (src/lib.c) */
size_t strnlen(const char *s, size_t n) { size_t i = 0; while (i < n && s[i]) i++; return i; }
int strcmp(const char *a, const char *b)
{
    while (*a && *a == *b) a++, b++;
    return (unsigned char)*a - (unsigned char)*b;
}
int strncmp(const char *a, const char *b, size_t n)
{
    for (; n; n--, a++, b++) {
        if (*a != *b) return (unsigned char)*a - (unsigned char)*b;
        if (!*a) return 0;
    }
    return 0;
}
char *strcpy(char *d, const char *s) { char *r = d; while ((*d++ = *s++)) ; return r; }
char *strncpy(char *d, const char *s, size_t n)
{
    size_t i = 0;
    for (; i < n && s[i]; i++) d[i] = s[i];
    for (; i < n; i++) d[i] = 0;
    return d;
}
char *strcat(char *d, const char *s) { strcpy(d + strlen(d), s); return d; }
char *strchr(const char *s, int c)
{
    for (;; s++) {
        if (*s == (char)c) return (char *)s;
        if (!*s) return 0;
    }
}
char *strrchr(const char *s, int c)
{
    const char *r = 0;
    for (;; s++) {
        if (*s == (char)c) r = s;
        if (!*s) return (char *)r;
    }
}
char *strstr(const char *h, const char *n)
{
    size_t k = strlen(n);
    if (!k) return (char *)h;
    for (; *h; h++) if (*h == *n && !strncmp(h, n, k)) return (char *)h;
    return 0;
}
void *memchr(const void *s, int c, size_t n)
{
    const unsigned char *p = s;
    for (; n; n--, p++) if (*p == (unsigned char)c) return (void *)p;
    return 0;
}
char *strdup(const char *s)
{
    size_t n = strlen(s) + 1;
    char *d = malloc(n);
    if (d) memcpy(d, s, n);
    return d;
}
char *strerror(int e) { (void)e; return "error"; }
size_t strspn(const char *s, const char *a) { size_t n = 0; while (s[n] && strchr(a, s[n])) n++; return n; }
size_t strcspn(const char *s, const char *r) { size_t n = 0; while (s[n] && !strchr(r, s[n])) n++; return n; }
int abs(int x) { return x < 0 ? -x : x; }
long labs(long x) { return x < 0 ? -x : x; }
long long llabs(long long x) { return x < 0 ? -x : x; }
char *getenv(const char *name) { (void)name; return 0; }

/* ---------- numeri dal testo ---------- */

double strtod(const char *s, char **end)
{
    JSATODTempMem tmp;
    const char *next;
    double d = js_atod(s, &next, 10, 0, &tmp);
    if (end) *end = (char *)next;
    return d;
}

unsigned long long strtoull(const char *s, char **end, int base)
{
    unsigned long long v = 0;
    int neg = 0;
    while (*s == ' ' || *s == '\t' || *s == '\n') s++;
    if (*s == '-' || *s == '+') neg = *s++ == '-';
    if ((!base || base == 16) && s[0] == '0' && (s[1] | 32) == 'x') { s += 2; base = 16; }
    else if (!base) base = s[0] == '0' ? 8 : 10;
    for (;; s++) {
        int d = *s >= '0' && *s <= '9' ? *s - '0' : (*s | 32) >= 'a' && (*s | 32) <= 'z' ? (*s | 32) - 'a' + 10 : 99;
        if (d >= base) break;
        v = v * base + d;
    }
    if (end) *end = (char *)s;
    return neg ? (unsigned long long)-(long long)v : v;
}
long long strtoll(const char *s, char **end, int base) { return (long long)strtoull(s, end, base); }
long strtol(const char *s, char **end, int base) { return (long)strtoull(s, end, base); }
unsigned long strtoul(const char *s, char **end, int base) { return (unsigned long)strtoull(s, end, base); }
int atoi(const char *s) { return (int)strtol(s, 0, 10); }

/* ---------- stampa formattata ---------- */

typedef struct { char *buf; size_t cap, len; } Out;
static void put(Out *o, char c) { if (o->len + 1 < o->cap) o->buf[o->len] = c; o->len++; }

static void put_num(Out *o, unsigned long long v, int base, int upper, int neg, int width, int prec, int left, int zero, int plus)
{
    char tmp[32];
    const char *dig = upper ? "0123456789ABCDEF" : "0123456789abcdef";
    int n = 0, len, pad;
    do { tmp[n++] = dig[v % base]; v /= base; } while (v);
    while (n < prec) tmp[n++] = '0';
    len = n + (neg || plus);
    pad = width > len ? width - len : 0;
    if (!left && !zero) while (pad-- > 0) put(o, ' ');
    if (neg) put(o, '-'); else if (plus) put(o, '+');
    if (!left && zero) while (pad-- > 0) put(o, '0');
    while (n) put(o, tmp[--n]);
    if (left) while (pad-- > 0) put(o, ' ');
}

/* %f %e %g: solo per i messaggi di diagnosi, non per i numeri di JavaScript (quelli usano dtoa) */
static void put_float(Out *o, double d, int prec, char conv)
{
    unsigned long long ip;
    double frac;
    int i, e = 0;
    if (d != d) { put(o, 'N'); put(o, 'a'); put(o, 'N'); return; }
    if (d < 0) { put(o, '-'); d = -d; }
    if (d > 1e300) { put(o, 'I'); put(o, 'n'); put(o, 'f'); return; }
    if (prec < 0) prec = 6;
    if (conv == 'g' || conv == 'e') {
        while (d >= 1e15) { d /= 10; e++; }
        if (conv == 'e' || e) {
            while (d >= 10) { d /= 10; e++; }
            while (d && d < 1) { d *= 10; e--; }
        }
        if (conv == 'g' && prec > 0) prec = prec > 15 ? 15 : prec - 1;
    }
    ip = (unsigned long long)d;
    frac = d - (double)ip;
    put_num(o, ip, 10, 0, 0, 0, 0, 0, 0, 0);
    if (prec) {
        put(o, '.');
        for (i = 0; i < prec; i++) { frac *= 10; put(o, (char)('0' + (int)frac % 10)); frac -= (int)frac; }
    }
    if (e) { put(o, 'e'); put_num(o, e < 0 ? -e : e, 10, 0, e < 0, 0, 2, 0, 0, 1); }
}

int vsnprintf(char *buf, size_t cap, const char *f, va_list ap)
{
    Out o;
    o.buf = buf; o.cap = cap; o.len = 0;
    for (; *f; f++) {
        int left = 0, zero = 0, plus = 0, width = 0, prec = -1, is64 = 0;
        if (*f != '%') { put(&o, *f); continue; }
        f++;
        for (;; f++) {
            if (*f == '-') left = 1;
            else if (*f == '0') zero = 1;
            else if (*f == '+') plus = 1;
            else if (*f == ' ' || *f == '#') ;
            else break;
        }
        if (*f == '*') { width = va_arg(ap, int); if (width < 0) { left = 1; width = -width; } f++; }
        else while (*f >= '0' && *f <= '9') width = width * 10 + *f++ - '0';
        if (*f == '.') {
            f++;
            prec = 0;
            if (*f == '*') { prec = va_arg(ap, int); f++; }
            else while (*f >= '0' && *f <= '9') prec = prec * 10 + *f++ - '0';
        }
        if (*f == 'l') { f++; if (*f == 'l') { is64 = 1; f++; } }          /* long e' a 32 bit, come in Windows */
        else if (*f == 'z' || *f == 't' || *f == 'j') { is64 = 1; f++; }
        else if (*f == 'h') { f++; if (*f == 'h') f++; }
        else if (*f == 'L') f++;
        switch (*f) {
        case 'd': case 'i': {
            long long v = is64 ? va_arg(ap, long long) : va_arg(ap, int);
            put_num(&o, v < 0 ? (unsigned long long)-v : (unsigned long long)v, 10, 0, v < 0, width, prec, left, zero, plus);
            break;
        }
        case 'u': case 'x': case 'X': case 'o': {
            unsigned long long v = is64 ? va_arg(ap, unsigned long long) : va_arg(ap, unsigned);
            put_num(&o, v, *f == 'u' ? 10 : *f == 'o' ? 8 : 16, *f == 'X', 0, width, prec, left, zero, 0);
            break;
        }
        case 'p':
            put(&o, '0'); put(&o, 'x');
            put_num(&o, (unsigned long long)(uintptr_t)va_arg(ap, void *), 16, 0, 0, width > 2 ? width - 2 : 0, 0, left, zero, 0);
            break;
        case 'c': put(&o, (char)va_arg(ap, int)); break;
        case 's': {
            const char *s = va_arg(ap, const char *);
            int n, pad;
            if (!s) s = "(null)";
            n = prec >= 0 ? (int)strnlen(s, prec) : (int)strlen(s);
            pad = width > n ? width - n : 0;
            if (!left) while (pad-- > 0) put(&o, ' ');
            while (n--) put(&o, *s++);
            if (left) while (pad-- > 0) put(&o, ' ');
            break;
        }
        case 'f': case 'g': case 'e': case 'F': case 'G': case 'E':
            put_float(&o, va_arg(ap, double), prec, (char)(*f | 32));
            break;
        case '%': put(&o, '%'); break;
        default: if (!*f) f--; break;
        }
    }
    if (cap) buf[o.len < cap ? o.len : cap - 1] = 0;
    return (int)o.len;
}

int snprintf(char *buf, size_t n, const char *f, ...)
{
    va_list ap;
    int r;
    va_start(ap, f);
    r = vsnprintf(buf, n, f, ap);
    va_end(ap);
    return r;
}

int sprintf(char *buf, const char *f, ...)
{
    va_list ap;
    int r;
    va_start(ap, f);
    r = vsnprintf(buf, 1 << 20, f, ap);
    va_end(ap);
    return r;
}

/* stdout e stderr vanno alla console del browser */
FILE *stdout = (FILE *)1, *stderr = (FILE *)2, *stdin = (FILE *)0;

int vfprintf(FILE *fp, const char *f, va_list ap)
{
    char buf[512];
    int n = vsnprintf(buf, sizeof(buf), f, ap);
    (void)fp;
    js_console_write(buf, n < (int)sizeof(buf) ? n : (int)sizeof(buf) - 1);
    return n;
}
int fprintf(FILE *fp, const char *f, ...)
{
    va_list ap;
    int r;
    va_start(ap, f);
    r = vfprintf(fp, f, ap);
    va_end(ap);
    return r;
}
int printf(const char *f, ...)
{
    va_list ap;
    int r;
    va_start(ap, f);
    r = vfprintf(stdout, f, ap);
    va_end(ap);
    return r;
}
int fputc(int c, FILE *fp) { char ch = (char)c; (void)fp; js_console_write(&ch, 1); return c; }
int putchar(int c) { return fputc(c, stdout); }
int fputs(const char *s, FILE *fp) { (void)fp; js_console_write(s, (int)strlen(s)); return 0; }
int puts(const char *s) { fputs(s, stdout); return fputc('\n', stdout); }
size_t fwrite(const void *p, size_t size, size_t n, FILE *fp) { (void)fp; js_console_write(p, (int)(size * n)); return n; }
int fflush(FILE *fp) { (void)fp; return 0; }

/* ---------- orologio ----------
   Data e ora dall'orologio del PC (in UTC), i millisecondi dal contatore del kernel. */

static int cmos(int reg) { __outbyte(0x70, (unsigned char)reg); return __inbyte(0x71); }

static long long rtc_seconds(void)
{
    int r[6], i, b, wait = 100000;
    long long y, m, era, yoe, doy, days;
    while (wait-- && (cmos(0x0A) & 0x80)) ;
    r[0] = cmos(0); r[1] = cmos(2); r[2] = cmos(4) & 0x7F;
    r[3] = cmos(7); r[4] = cmos(8); r[5] = cmos(9);
    b = cmos(0x0B);
    if (!(b & 4)) for (i = 0; i < 6; i++) r[i] = (r[i] & 15) + (r[i] >> 4) * 10;
    y = 2000 + r[5];
    m = r[4];
    if (m <= 2) y--;
    era = y / 400;
    yoe = y - era * 400;
    doy = (153 * (m > 2 ? m - 3 : m + 9) + 2) / 5 + r[3] - 1;
    days = era * 146097 + yoe * 365 + yoe / 4 - yoe / 100 + doy - 719468;     /* dal 1/1/1970 */
    return days * 86400 + r[2] * 3600 + r[1] * 60 + r[0];
}

static long long boot_seconds = -1;
static unsigned long long boot_ticks;

int gettimeofday(struct timeval *tv, void *tz)
{
    unsigned long long t = ticks;
    (void)tz;
    if (boot_seconds < 0) { boot_seconds = rtc_seconds(); boot_ticks = t; }
    tv->tv_sec = boot_seconds + (long long)(t - boot_ticks) / 100;
    tv->tv_usec = (long)((t - boot_ticks) % 100) * 10000;
    return 0;
}

int clock_gettime(int clk, struct timespec *ts)
{
    if (clk == CLOCK_MONOTONIC) {
        unsigned long long t = ticks;
        ts->tv_sec = (time_t)(t / 100);
        ts->tv_nsec = (long)(t % 100) * 10000000;
    } else {
        struct timeval tv;
        gettimeofday(&tv, 0);
        ts->tv_sec = tv.tv_sec;
        ts->tv_nsec = tv.tv_usec * 1000;
    }
    return 0;
}

time_t time(time_t *t)
{
    struct timeval tv;
    gettimeofday(&tv, 0);
    if (t) *t = tv.tv_sec;
    return tv.tv_sec;
}

/* ---------- aiuti per math.h ---------- */

int tiglio_fpclassify(double x)
{
    union { double d; uint64_t u; } v;
    int e;
    v.d = x;
    e = (int)(v.u >> 52 & 0x7ff);
    if (e == 0x7ff) return v.u << 12 ? FP_NAN : FP_INFINITE;
    if (!e) return v.u << 1 ? FP_SUBNORMAL : FP_ZERO;
    return FP_NORMAL;
}

int tiglio_signbit(double x)
{
    union { double d; uint64_t u; } v;
    v.d = x;
    return (int)(v.u >> 63);
}

#pragma function(sqrt, fabs)
#include <emmintrin.h>
double sqrt(double x) { return _mm_cvtsd_f64(_mm_sqrt_sd(_mm_set_sd(x), _mm_set_sd(x))); }
double fabs(double x) { union { double d; uint64_t u; } v; v.d = x; v.u &= ~(1ULL << 63); return v.d; }
