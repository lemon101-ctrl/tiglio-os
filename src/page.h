/* Documento impaginato del browser (html.c lo crea, web.c lo mostra).
   SPDX-License-Identifier: MIT */
#pragma once
#include "tiglio.h"

#define MAX_LINES  2000
#define LINE_MAX   150
#define MAX_LINKS  250
#define MAX_IMAGES 24
#define URL_MAX    256
#define TEXT_W     820

enum { L_TITLE = 1, L_CENTER = 2, L_IMAGE = 4 };
enum { A_BOLD = 1 };

typedef struct {
    char url[URL_MAX];
    int want_w;             /* larghezza chiesta dalla pagina, 0 = la sua */
    int w, h;
    u32 *pixels;
    int tried, link;
} Image;

typedef struct {
    char text[LINE_MAX + 1];
    u8 link[LINE_MAX], color[LINE_MAX], attr[LINE_MAX];
    u8 flags, image;
    u32 bg;                 /* 0 = nessuno sfondo */
} Line;

typedef struct {
    Line line[MAX_LINES];
    int count;              /* indice dell'ultima riga */
    char links[MAX_LINKS][URL_MAX];
    int link_count;
    Image images[MAX_IMAGES];
    int image_count;
    u32 colors[256];
    int color_count;
    u32 page_bg, text_color;
    char title[64];
} Doc;

void doc_clear(Doc *d);
void css_reset(void);
void css_add(const char *text, int len);
/* Cerca i fogli di stile esterni della pagina; ritorna quanti. */
int  html_stylesheets(const char *html, const char *base, char urls[][URL_MAX], int max);
void html_render(Doc *d, const char *html, const char *base);
void url_absolute(char *to, const char *base, const char *href);
int  url_starts(const char *s, const char *prefix);
