/* Tipi condivisi tra css.c, html.c e layout.c. SPDX-License-Identifier: MIT */
#pragma once
#include "page.h"

typedef struct { int v, k; } Len;       /* k: 0 auto, 1 px, 2 percento (v in centesimi), 3 fr (v in centesimi), 4 percento + px (calc) */

enum { D_INLINE, D_BLOCK, D_NONE, D_FLEX, D_GRID, D_LI, D_TABLE, D_ROW, D_CELL, D_IBLOCK, D_IFLEX, D_IGRID };
enum { AL_LEFT, AL_CENTER, AL_RIGHT, AL_WCENTER };   /* AL_WCENTER: <center> e align=center, centra anche i blocchi */

#define UNSETCOLOR 0xfe000000u

typedef struct {
    u32 color, bg, bcolor;
    Len width, minw, maxw, height, minh, basis, gcol[8];   /* gcol k: 3 fr, 5 auto/min-content, 6 minmax(0, px) */
    int gmin;                           /* griglia auto-fill: larghezza minima di una colonna */
    short fsize, lineh, radius, gap, rgap;
    short margin[4], padding[4];        /* alto, destra, basso, sinistra */
    u8 border[4];
    u8 display, gone, flt, clear, align, bold, italic, underline, upper, pre, nowrap, nolist, mono;
    u8 faded, tihide, contents, maskd, mauto_l, mauto_r, bsize, dir, wrap, justify, items, ncols, grow, shrink, vis;
    u8 bfc;                             /* overflow o flow-root: racchiude i suoi float */
    u8 serif;                           /* carattere con le grazie (Georgia, Times, serif...) */
    u8 gtpl;                            /* griglia: modello delle aree (indice + 1), 0 nessuno */
    signed char gcs, gce, grs, gre;     /* grid-column / grid-row: inizio e fine (negativi dal fondo), 0 auto */
    u8 gcspan, grspan;                  /* span N */
    u32 garea;                          /* grid-area: nome dell'area */
    Len inset[4];                       /* top right bottom left (k 0: auto) */
    u8 pos;                             /* 0 static, 1 relative, 2 absolute, 3 fixed, 4 sticky */
    u8 clipz;                           /* clip: rect(...) o clip-path: inset(50%): testo solo per i lettori di schermo */
    u8 zneg;                            /* z-index negativo: sta dietro al contenuto */
} Style;

/* grid-template-areas: righe x colonne di nomi (0 = cella vuota) */
#define GT_MAX 8
typedef struct { u8 rows, cols; u32 name[GT_MAX][GT_MAX]; } GridTpl;
const GridTpl *grid_tpl(int i);

enum { K_ELEM, K_TEXT };
enum { T_OTHER, T_A, T_IMG, T_BR, T_UL, T_OL, T_LI, T_TABLE, T_INPUT, T_TEXTAREA, T_SELECT, T_BUTTON,
       T_HTML, T_BODY, T_TD, T_TH, T_TR, T_CENTER };

typedef struct {
    int parent, first, last, next;
    u8 kind, tag, ncls, pad;
    u16 link;
    short img, span;
    short form, field;                  /* modulo in cui sta (da 1), campo (da 1) */
    int tname;                          /* nome del tag nel pool (minuscolo), per JavaScript */
    u32 tagh, idh, cls[24];
    int text, tlen;
    short wattr, hattr;
    int hint_at, style_at;              /* stili dagli attributi e style="", per ricalcolare */
    int vars;                           /* variabili CSS definite qui (--nome), 0 nessuna */
    int attrs;                          /* attributi brevi nel pool: "nome\1valore\0...", 0 nessuno */
    Style st;
} Node;

#define MAX_NODES 9000
#define POOL_MAX  (700 * 1024)

typedef struct { Node *nodes; char *pool; int nnodes, plen, css_gen; char base[URL_MAX]; } DomStore;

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
extern int css_late, css_gen, css_vunits;   /* css_vunits: la pagina usa vw/vh */
int css_media_eval(void);             /* ricalcola le @media per view_w/view_h: 1 se qualcosa e' cambiato */
