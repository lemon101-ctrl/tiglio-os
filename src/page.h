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
    u8 *clip;                   /* canvas: ritaglio, 0..255 per pixel (0 = nessuno) */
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
    int node;                   /* elemento dell'albero che l'ha prodotto (per i clic di JavaScript) */
} Item;

/* Moduli: caselle di testo, scelte e pulsanti che si inviano al sito. */
#define MAX_FORMS  24
#define MAX_FIELDS 160
#define FIELD_LINK 0x4000       /* link da qui in su: campo di un modulo (link - FIELD_LINK) */
enum { FK_TEXT, FK_PASSWORD, FK_HIDDEN, FK_CHECK, FK_RADIO, FK_SUBMIT, FK_BUTTON, FK_SELECT, FK_AREA, FK_FILE };
typedef struct { char action[URL_MAX]; u8 post; int node; } Form;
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
typedef struct { char src[URL_MAX]; int at, len; u8 kind; char *data; } HtmlScript;      /* data: codice gia' decodificato da un src="data:..." */
int  data_url_decode(const char *url, char *out, int max);   /* data:[tipo][;base64],... -> byte, -1 se non e' un data: */      /* kind: 0 classico, 1 modulo, 2 importmap */
int  html_scripts(const char *html, const char *base, HtmlScript *out, int max);

/* albero della pagina per JavaScript (html.c) */
void dom_use(Doc *d);
void dom_done(Doc *d);
int  dom_count(void);
const char *dom_text(int n);
const char *dom_tag(int n);
void dom_remove(int n);
void dom_insert(int parent, int n, int ref);
int  dom_new_element(const char *name);
int  dom_new_text(const char *s, int n);
void dom_set_text(int n, const char *s, int len);
void dom_set_html(int n, const char *html, const char *base);
int  dom_get_attr(int n, const char *name, char *out, int max);
int  dom_attr_at(int n, int i, char *name, int nmax, char *val, int vmax);
void dom_set_attr(int n, const char *name, const char *value);
void dom_add_style(int n, const char *decl);
void dom_restyle(Doc *d, int width);
int  css_select(const char *sel, int root, int *out, int max);
int  url_starts(const char *s, const char *prefix);
void gfx_image_scaled(int x, int y, int w, int h, const u32 *argb, int sw, int sh);

/* JavaScript (js.c) */
void js_page_open(Doc *d);
void js_page_close(Doc *d);
void js_page_run(Doc *d, const char *code, int len, const char *name, int kind);
int  js_modules_busy(void);                         /* un modulo aspetta i file che importa */
const char *js_module_wanted(void);                 /* il prossimo modulo da scaricare, 0 nessuno */
void js_module_arrived(const char *url, const char *body, int n, int ok);
int  js_module_local(const char *url);       /* blob: e data: senza rete; 1 se l'ha gestito */
void js_page_response(int id, int status, const char *head, int hlen, const char *body, int n, const char *url);
const char *web_page_url(void);
void web_ws_cookies(const char *host, const char *path, int secure, char *out, int max);

/* WebSocket (ws.c); negli 8 bit alti dell'id il worker che l'ha aperto (0 la pagina) */
int  ws_open(int id, const char *url, const char *protocols);
int  ws_send(int id, const u8 *data, int n, int text);
void ws_close(int id, int code, const char *reason);
int  ws_buffered(int id);
void ws_drop_owner(int owner);          /* -1: tutti */
void js_ws_open(int id, const char *protocol);
void js_ws_message(int id, const u8 *data, int n, int text);
void js_ws_close(int id, int code, const char *reason, int clean);
int  web_request(int id, const char *method, const char *url, const char *headers, const u8 *body, int len);
void js_page_ready(Doc *d);
int  js_page_click(Doc *d, int node);
int  js_page_submit(Doc *d, int node);
int  js_page_active(Doc *d);
void js_poll(void);
