/* Documento del browser: html.c lo costruisce e lo impagina in una lista di
   elementi da disegnare, web.c la mostra. SPDX-License-Identifier: MIT */
#pragma once
#include "tiglio.h"

#define URL_MAX    640
#define MAX_LINKS  400
#define MAX_IMAGES 40
#define NOCOLOR    0xff000000u

typedef struct {
    char url[URL_MAX];
    u32 *pixels;
    int w, h, tried;
} Image;

enum { I_NONE, I_RECT, I_TEXT, I_IMAGE, I_GROUP };
enum { IF_UNDERLINE = 1, IF_INLINE = 2 };   /* IF_INLINE: sfondo di un elemento in linea, si sistema a fine riga */

typedef struct {
    u8 type, font, flags, radius;
    u8 bw[4];                   /* spessore dei bordi: alto, destra, basso, sinistra */
    u16 link, pad;              /* link: 0 nessuno, altrimenti numero (da 1) */
    int aux;                    /* immagine: numero; gruppo: quanti elementi seguono */
    int x, y, w, h;
    u32 color, color2, color3;  /* testo: colore; rettangolo: sfondo, bordo, sfondo sotto */
    int text;                   /* posizione del testo in Doc.text */
} Item;

/* Moduli: caselle di testo, scelte e pulsanti che si inviano al sito. */
#define MAX_FORMS  24
#define MAX_FIELDS 160
#define FIELD_LINK 0x4000       /* link da qui in su: campo di un modulo (link - FIELD_LINK) */
enum { FK_TEXT, FK_PASSWORD, FK_HIDDEN, FK_CHECK, FK_RADIO, FK_SUBMIT, FK_BUTTON, FK_SELECT, FK_AREA, FK_FILE };
typedef struct { char action[URL_MAX]; u8 post; } Form;
typedef struct {
    short form;                 /* 1.. numero del modulo, 0 fuori da ogni modulo */
    u8 kind, checked, disabled, edited;
    int opt;                    /* <select>: nodo dell'opzione mostrata */
    char name[64], value[256];
} Field;

typedef struct {
    Item *items;
    int count;
    char *text;
    int text_len;
    char links[MAX_LINKS][URL_MAX];
    int link_count;
    Image images[MAX_IMAGES];
    int image_count;
    int height, layout_w;
    u32 page_bg;
    char title[64];
    void *dom;
    Form forms[MAX_FORMS];
    int form_count;
    Field fields[MAX_FIELDS];
    int field_count;
} Doc;

extern int view_w, view_h;              /* finestra, per le unita' vw e vh */
void doc_clear(Doc *d);
void css_reset(void);                   /* azzera i fogli di stile e rimette quello di base */
void css_add(const char *text, int len);
int  html_stylesheets(const char *html, const char *base, char urls[][URL_MAX], int max);
extern char html_sheet_media[64][48];     /* media="..." di ogni foglio, nello stesso ordine */
void css_add_media(const char *css, int len, const char *media);
void doc_build(Doc *d, const char *html, const char *base, int width);
void doc_layout(Doc *d, int width);     /* rifa' l'impaginazione (nuova larghezza o immagini arrivate) */
void url_absolute(char *to, const char *base, const char *href);
int  url_starts(const char *s, const char *prefix);
void gfx_image_scaled(int x, int y, int w, int h, const u32 *argb, int sw, int sh);
