/* Banco di prova del motore del browser sul PC: legge una pagina e i suoi CSS
   salvati su disco e stampa lo stile dei nodi e cio' che verrebbe disegnato.
   Uso: browse sheets PAGINA.html BASE
        browse dump PAGINA.html BASE LARGHEZZA [foglio.css ...] > uscita.txt
   SPDX-License-Identifier: MIT */
#include <stdio.h>
#include <stdlib.h>
#include "../../src/dom.h"

void *kmalloc(u64 size) { return calloc(1, (size_t)size); }
void kfree(void *p) { free(p); }
int str_len(const char *s) { int n = 0; while (s[n]) n++; return n; }
int str_eq(const char *a, const char *b) { while (*a && *a == *b) { a++; b++; } return *a == *b; }
void str_copy(char *d, const char *s, int max) { int i = 0; if (max <= 0) return; while (s[i] && i < max - 1) { d[i] = s[i]; i++; } d[i] = 0; }
void str_num(char *d, u64 n, int min) { char t[24]; int k = 0, i = 0; do { t[k++] = (char)('0' + n % 10); n /= 10; } while (n); while (k < min) t[k++] = '0'; while (k) d[i++] = t[--k]; d[i] = 0; }
static const Glyph *glyph_of(const Font *f, char c) { u8 u = (u8)c; return &f->glyphs[u < 32 ? '?' - 32 : u - 32]; }
int ui_char_width(char c, int font) { return glyph_of(&fonts[font], c)->advance; }
int ui_height(int font) { return fonts[font].line; }

static char *slurp(const char *path, long *len)
{
    FILE *f = fopen(path, "rb");
    char *b;
    if (!f) { fprintf(stderr, "manca %s\n", path); exit(1); }
    fseek(f, 0, SEEK_END); *len = ftell(f); fseek(f, 0, SEEK_SET);
    b = malloc(*len + 1); fread(b, 1, *len, f); b[*len] = 0; fclose(f);
    return b;
}

static const char *const tags[] = {"?", "a", "img", "br", "ul", "ol", "li", "table", "input", "textarea", "select",
                                   "button", "html", "body", "td", "th", "tr", "center"};
static const char *const disp[] = {"inline", "block", "none", "flex", "grid", "li", "table", "row", "cell", "iblock", "iflex", "igrid"};

int css_debug_node;
static void dump_node(int n, int depth)
{
    Node *nd = &N[n];
    int c;
    if (nd->kind == K_TEXT) {
        int k, m = nd->tlen > 50 ? 50 : nd->tlen, any = 0;
        for (k = 0; k < nd->tlen; k++) if (P[nd->text + k] > ' ') any = 1;
        if (!any) return;
        printf("%*s\"", depth * 2, "");
        for (k = 0; k < m; k++) putchar(P[nd->text + k] == '\n' ? ' ' : P[nd->text + k]);
        printf("\"\n");
        return;
    }
    {
        Style *s = &nd->st;
        printf("%*s[%d]<%s#%u> %s%s%s w=%d/%d fs=%d m=%d,%d,%d,%d p=%d,%d,%d,%d b=%d,%d,%d,%d bg=%06x col=%06x%s%s%s\n", depth * 2, "",
               n, tags[nd->tag < 18 ? nd->tag : 0], nd->tagh % 100000, disp[s->display < 12 ? s->display : 0],
               s->flt ? (s->flt == 1 ? " float:left" : " float:right") : "", s->gone ? " GONE" : "",
               s->width.v, s->width.k, s->fsize, s->margin[0], s->margin[1], s->margin[2], s->margin[3],
               s->padding[0], s->padding[1], s->padding[2], s->padding[3], s->border[0], s->border[1], s->border[2], s->border[3],
               s->bg & 0xffffff, s->color & 0xffffff, s->bold ? (s->align == 1 ? " bold center" : s->align == 2 ? " bold right" : " bold") : (s->align == 1 ? " center" : s->align == 2 ? " right" : ""), s->italic ? " italic" : "", s->bfc ? " bfc" : "");
        if (s->display == D_NONE || s->gone) return;
    }
    for (c = nd->first; c; c = N[c].next) dump_node(c, depth + 1);
}

int main(int argc, char **argv)
{
    static Doc doc;
    static char urls[64][URL_MAX];
    long len;
    char *html;
    int i;
    if (argc < 4) return 2;
    html = slurp(argv[2], &len);
    if (getenv("NODE")) css_debug_node = atoi(getenv("NODE"));
    if (!strcmp(argv[1], "sheets")) {
        int n = html_stylesheets(html, argv[3], urls, 64);
        for (i = 0; i < n; i++) printf("%s\n", urls[i]);
        return 0;
    }
    css_reset();
    view_w = atoi(argv[4]);
    for (i = 5; i < argc; i++) { long l; char *c = slurp(argv[i], &l); css_add(c, (int)l); }
    doc_build(&doc, html, argv[3], atoi(argv[4]));
    if (getenv("RESIZE")) doc_layout(&doc, atoi(getenv("RESIZE")));   /* finestra ridimensionata dopo il caricamento */
    { extern int css_rule_count(void); fprintf(stderr, "regole: %d\n", css_rule_count()); }
    printf("== DOM\n");
    dump_node(1, 0);
    printf("== ITEMS %d, altezza %d\n", doc.count, doc.height);
    for (i = 0; i < doc.count; i++) {
        Item *it = &doc.items[i];
        static const char *const ty[] = {"none", "rect", "text", "image", "group"};
        printf("%s %d,%d %dx%d", ty[it->type], it->x, it->y, it->w, it->h);
        if (it->type == I_TEXT) printf(" f%d %06x \"%s\"", it->font, it->color & 0xffffff, doc.text + it->text);
        if (it->type == I_RECT) {
            if (it->color == NOCOLOR) printf(" bg=none"); else printf(" bg=%06x", it->color & 0xffffff);
            if (it->color2 == NOCOLOR) printf(" border=none"); else printf(" border=%06x", it->color2 & 0xffffff);
            printf(" bw=%d,%d,%d,%d", it->bw[0], it->bw[1], it->bw[2], it->bw[3]);
        }
        if (it->type == I_GROUP) printf(" (+%d)", it->aux);
        printf("\n");
    }
    return 0;
}
