/* Tipi condivisi tra css.c, html.c e layout.c. SPDX-License-Identifier: MIT */
#pragma once
#include "page.h"

typedef struct { int v, k; } Len;       /* k: 0 auto, 1 px, 2 percento (v in centesimi), 3 fr (v in centesimi) */

enum { D_INLINE, D_BLOCK, D_NONE, D_FLEX, D_GRID, D_LI, D_TABLE, D_ROW, D_CELL, D_IBLOCK, D_IFLEX, D_IGRID };
enum { AL_LEFT, AL_CENTER, AL_RIGHT };

#define UNSETCOLOR 0xfe000000u

typedef struct {
    u32 color, bg, bcolor;
    Len width, minw, maxw, height, minh, basis, gcol[8];
    int gmin;                           /* griglia auto-fill: larghezza minima di una colonna */
    short fsize, lineh, radius, gap, rgap;
    short margin[4], padding[4];        /* alto, destra, basso, sinistra */
    u8 border[4];
    u8 display, gone, flt, clear, align, bold, italic, underline, upper, pre, nowrap, nolist, mono;
    u8 maskd, mauto_l, mauto_r, bsize, dir, wrap, justify, items, ncols, grow, shrink, vis;
} Style;

enum { K_ELEM, K_TEXT };
enum { T_OTHER, T_A, T_IMG, T_BR, T_UL, T_OL, T_LI, T_TABLE, T_INPUT, T_TEXTAREA, T_SELECT, T_BUTTON,
       T_HTML, T_BODY, T_TD, T_TH, T_TR, T_CENTER };

typedef struct {
    int parent, first, last, next;
    u8 kind, tag, ncls, pad;
    u16 link;
    short img, span;
    u32 tagh, idh, cls[8];
    int text, tlen;
    short wattr, hattr;
    Style st;
} Node;

#define MAX_NODES 9000
#define POOL_MAX  (700 * 1024)

typedef struct { Node *nodes; char *pool; int nnodes, plen; } DomStore;

extern Doc *D;                          /* documento in costruzione */
extern Node *N;                         /* l'albero: 0 non usato, 1 radice */
extern char *P;                         /* testi e valori degli attributi */
extern int nnodes, plen;
extern int view_w, view_h;

char lower(char c);
int  ieq(const char *a, int n, const char *lit);
u32  hash_name(const char *s, int n, int fold);
int  css_color(const char *s, int n, u32 cur, u32 *out);
void cascade(int n, const char *hint, int hl, const char *inl, int il);
