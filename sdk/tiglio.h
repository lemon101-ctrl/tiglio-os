/* Tiglio SDK: scrivere app in C per Tiglio OS.
   Lo schermo e' 640x400 a colori: si disegna in tg_screen e si mostra con
   tg_present(). Compila con: python tools/tigc.py mia_app.c
   SPDX-License-Identifier: MIT */
#pragma once

#define TG_W 640
#define TG_H 400

enum { TG_UP = 1000, TG_DOWN, TG_LEFT, TG_RIGHT };
enum { TG_SMALL, TG_BIG };

long long tg_syscall(long long number, long long a, long long b, long long c);

#include "font.h"

int _fltused;
void *memset(void *d, int c, unsigned long long n);
void *memcpy(void *d, const void *s, unsigned long long n);
#pragma function(memset, memcpy)
void *memset(void *d, int c, unsigned long long n) { volatile unsigned char *p = d; while (n--) *p++ = (unsigned char)c; return d; }
void *memcpy(void *d, const void *s, unsigned long long n) { volatile unsigned char *p = d; const unsigned char *q = s; while (n--) *p++ = *q++; return d; }

static unsigned tg_screen[TG_W * TG_H];

/* ---------- sistema ---------- */
static int tg_text_length(const char *s) { int n = 0; while (s[n]) n++; return n; }
static void tg_exit(void) { tg_syscall(0, 0, 0, 0); for (;;) ; }
static void tg_print(const char *s) { int n = tg_text_length(s); tg_syscall(1, (long long)s, n > 60 ? 60 : n, 0); }
static void tg_present(void) { tg_syscall(100, (long long)tg_screen, 0, 0); }
static int  tg_key(void) { return (int)tg_syscall(101, 0, 0, 0); }               /* 0 = nessun tasto */
static long long tg_ticks(void) { return tg_syscall(103, 0, 0, 0); }             /* centesimi di secondo */
static void tg_sleep(int hundredths) { tg_syscall(5, hundredths, 0, 0); }
static int  tg_random(int n) { return (int)tg_syscall(6, n, 0, 0); }              /* da 0 a n-1 */
/* Il tema scelto nelle Impostazioni e il suo colore principale: usalo per i pulsanti. */
static int  tg_theme(void) { return (int)tg_syscall(107, 0, 0, 0); }
static unsigned tg_accent(void)
{
    static const unsigned accent[4] = {0x178a5e, 0x2f6fd0, 0xd97706, 0x7c3aed};
    return accent[tg_theme() & 3];
}
static int  tg_italian(void) { return (int)tg_syscall(106, 0, 0, 0); }
static void tg_save(const void *data, int len) { tg_syscall(104, (long long)data, len, 0); }  /* max 2047 byte */
static int  tg_load(void *data, int max) { return (int)tg_syscall(105, (long long)data, max, 0); }

/* ---------- suono (scheda HD Audio) ----------
   Frame stereo a 16 bit, 48000 al secondo: sinistro, destro, sinistro, ...
   tg_audio_space dice quanti frame si possono scrivere ora (-1 senza audio). */
static int tg_audio_space(void) { return (int)tg_syscall(111, 0, 0, 0); }
static int tg_audio_write(const short *frames, int count) { return (int)tg_syscall(110, (long long)frames, count, 0); }

/* ---------- appunti, notifiche e file di musica (.tmu, comuni alle app) ---------- */
static void tg_clipboard(const char *text, int len) { tg_syscall(112, (long long)text, len, 0); }
static void tg_notify(const char *title, const char *text) { tg_syscall(116, (long long)title, (long long)text, 0); }
static int  tg_music_read(const char *name, void *out, int max) { return (int)tg_syscall(113, (long long)name, (long long)out, max); }
static int  tg_music_write(const char *name, const void *data, int len) { return (int)tg_syscall(114, (long long)name, (long long)data, len); }
static int  tg_music_name(int index, char name[24]) { return (int)tg_syscall(115, index, (long long)name, 0); }

/* Ritorna 1 se il puntatore e' sull'app; buttons: 1 sinistro, 2 destro. */
static int tg_mouse(int *x, int *y, int *buttons)
{
    long long m = tg_syscall(102, 0, 0, 0);
    if (m < 0) { *x = *y = -1; *buttons = 0; return 0; }
    *x = (int)(m & 0xffff);
    *y = (int)((m >> 16) & 0xffff);
    *buttons = (int)(m >> 32);
    return 1;
}

/* ---------- disegno (colori 0xRRGGBB) ---------- */
static void tg_dot(int x, int y, unsigned color)
{
    if (x >= 0 && y >= 0 && x < TG_W && y < TG_H) tg_screen[y * TG_W + x] = color;
}

static void tg_rect(int x, int y, int w, int h, unsigned color)
{
    int i, j;
    for (j = y; j < y + h; j++)
        for (i = x; i < x + w; i++) tg_dot(i, j, color);
}

static void tg_clear(unsigned color) { tg_rect(0, 0, TG_W, TG_H, color); }

static void tg_round(int x, int y, int w, int h, int r, unsigned color)
{
    int i, j;
    if (r > w / 2) r = w / 2;
    if (r > h / 2) r = h / 2;
    for (j = 0; j < h; j++)
        for (i = 0; i < w; i++) {
            int dx = i < r ? r - i : i >= w - r ? i - (w - r - 1) : 0;
            int dy = j < r ? r - j : j >= h - r ? j - (h - r - 1) : 0;
            if (dx * dx + dy * dy <= r * r + r / 2) tg_dot(x + i, y + j, color);
        }
}

static void tg_circle(int cx, int cy, int r, unsigned color) { tg_round(cx - r, cy - r, 2 * r + 1, 2 * r + 1, r, color); }

static void tg_line(int x0, int y0, int x1, int y1, int thick, unsigned color)
{
    int dx = x1 > x0 ? x1 - x0 : x0 - x1, dy = y1 > y0 ? y1 - y0 : y0 - y1, n = dx > dy ? dx : dy, i;
    for (i = 0; i <= n; i++) {
        int x = x0 + (n ? (x1 - x0) * i / n : 0), y = y0 + (n ? (y1 - y0) * i / n : 0);
        if (thick > 1) tg_circle(x, y, thick / 2, color);
        else tg_dot(x, y, color);
    }
}

/* ---------- testo ---------- */
static int tg_width(const char *s, int size)
{
    int n = 0;
    for (; *s; s++) n += tg_glyphs[size][(*s < 32 || *s > 126 ? '?' : *s) - 32].advance;
    return n;
}

static void tg_text(int x, int y, const char *s, unsigned color, int size)
{
    for (; *s; s++) {
        const TgGlyph *g = &tg_glyphs[size][(*s < 32 || *s > 126 ? '?' : *s) - 32];
        const unsigned char *p = tg_pixels[size] + g->offset;
        int i, j;
        for (j = 0; j < g->h; j++)
            for (i = 0; i < g->w; i++) {
                int a = p[j * g->w + i], px = x + g->x + i, py = y + g->y + j;
                if (a && px >= 0 && py >= 0 && px < TG_W && py < TG_H) {
                    unsigned d = tg_screen[py * TG_W + px];
                    unsigned rb = ((color & 0xff00ff) * a + (d & 0xff00ff) * (255 - a)) >> 8;
                    unsigned gg = ((color & 0x00ff00) * a + (d & 0x00ff00) * (255 - a)) >> 8;
                    tg_screen[py * TG_W + px] = (rb & 0xff00ff) | (gg & 0x00ff00);
                }
            }
        x += g->advance;
    }
}

static void tg_center(int x, int y, int w, const char *s, unsigned color, int size)
{
    tg_text(x + (w - tg_width(s, size)) / 2, y, s, color, size);
}

static void tg_format(long long v, char *out)
{
    char tmp[24];
    int n = 0, i = 0;
    unsigned long long u = v < 0 ? 0 - (unsigned long long)v : (unsigned long long)v;
    do { tmp[n++] = (char)('0' + u % 10); u /= 10; } while (u);
    if (v < 0) out[i++] = '-';
    while (n) out[i++] = tmp[--n];
    out[i] = 0;
}

/* ---------- ingresso ---------- */
int main(void);
void _start(void)
{
    main();
    tg_exit();
}
