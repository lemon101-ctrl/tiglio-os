/* Impaginazione: blocchi, righe di testo, float, flexbox, griglia e tabelle.
   Produce la lista di elementi da disegnare (Doc.items). SPDX-License-Identifier: MIT */
#include "dom.h"

#define MAX_ITEMS (40000)
#define TEXT_POOL (900 * 1024)
#define ARENA     60000
#define MAXC      24

typedef struct { int x0, w, y, align, prev_mb, open, lx, lw, cx, first, lh, pend, floats; } Flow;

static int fl_lx, fl_lb, fl_rx, fl_rb;          /* float: bordo destro dei sinistri, fondo, bordo sinistro dei destri, fondo */
static int fl_placed;                           /* quanti float sono stati messi finora */
static int cur_link, last_mb, flow_trail;
static u32 cur_under;
static int arena[ARENA], arena_top;
static Item dummy_item;

static int layout_block(int n, int x, int y, int w, int ow, int *bgi);
static int flow_children(int n, int x0, int y0, int w);
static int layout_flex(int n, int x, int y, int w);
static int layout_table(int n, int x, int y, int w);
static int outer_mc(int c, int cap);
static void shift_items(int i0, int i1, int dy);
static int mc_children(int n, int cap);
static void walk(Flow *f, int n);

static int hidden(const Style *s) { return s->display == D_NONE || s->gone || s->vis || s->faded; }
static int gone(const Style *s) { return hidden(s) || s->pos == 2; }   /* i posizionati non occupano posto nel flusso */
static int is_abs(const Style *s) { return s->pos == 2 && !hidden(s); }

/* elementi position: absolute in attesa del loro contenitore posizionato */
#define ABS_MAX 512
static int abs_node[ABS_MAX], abs_sx[ABS_MAX], abs_sy[ABS_MAX], abs_n;
static void abs_push(int c, int sx, int sy)
{
    if (abs_n >= ABS_MAX) return;
    abs_node[abs_n] = c;
    abs_sx[abs_n] = sx;
    abs_sy[abs_n] = sy;
    abs_n++;
}
static int inline_level(int d) { return d == D_INLINE || d == D_IBLOCK || d == D_IFLEX || d == D_IGRID; }
static int imax(int a, int b) { return a > b ? a : b; }
static int imin(int a, int b) { return a < b ? a : b; }

static int len_px(Len l, int base)
{
    if (l.k == 4) return (int)((long long)base * (short)(l.v & 0xffff) / 10000) + (l.v >> 16);   /* calc(% + px) */
    return l.k == 1 ? l.v : l.k == 2 ? (int)((long long)base * l.v / 10000) : 0;
}

static int cur_node;                    /* elemento che si sta impaginando */
static Item *add_item(int type)
{
    Item *it;
    if (D->count >= MAX_ITEMS) { memset(&dummy_item, 0, sizeof(dummy_item)); return &dummy_item; }
    it = &D->items[D->count++];
    memset(it, 0, sizeof(*it));
    it->type = (u8)type;
    it->node = cur_node;
    return it;
}

static int pool_text(const char *s, int n)
{
    int at;
    if (D->text_len + n + 1 > TEXT_POOL) return 0;
    at = D->text_len;
    memcpy(D->text + at, s, n);
    D->text[at + n] = 0;
    D->text_len += n + 1;
    return at;
}

/* ---------- font e colori ---------- */

static int font_of(const Style *s)
{
    if (s->mono) return F_MONO;
    if (s->serif && !s->bold && s->fsize >= 25) return F_SERIF_BIG;     /* titoli con le grazie */
    if (s->serif && !s->bold && s->fsize >= 19) return F_SERIF;
    if (s->italic && !s->bold && s->fsize >= 14 && s->fsize <= 18) return F_ITALIC;
    if (s->fsize >= 31) return F_HERO;
    if (s->fsize >= 22) return F_TITLE;
    if (s->fsize <= 13) return F_SMALL;
    return s->bold ? F_BOLD : F_BODY;
}

static int lh_of(const Style *s, int font)
{
    int fh = ui_height(font), r = s->lineh ? s->lineh : 135, h = s->fsize * r / 100;
    return h < fh + 2 ? fh + 2 : h;
}

static int light(u32 c) { return (int)(((c >> 16) & 255) * 3 + ((c >> 8) & 255) * 6 + (c & 255)) / 10; }

/* Il colore chiesto dalla pagina, se si legge sul suo sfondo. */
static u32 readable(u32 color, u32 back)
{
    int d;
    if (back == NOCOLOR) back = 0xffffff;
    d = light(color) - light(back);
    if (d > 60 || d < -60) return color;
    return light(back) > 140 ? 0x202428 : 0xffffff;
}

static int word_w(const char *s, int n, int font) { return ui_width_n(s, n, font); }

/* cinese, giapponese: la riga puo' andare a capo tra due caratteri qualsiasi */
static int cjk(u32 c)
{
    return (c >= 0x2E80 && c <= 0x9FFF) || (c >= 0xF900 && c <= 0xFAFF) || (c >= 0xFF00 && c <= 0xFF60) || (c >= 0x20000 && c <= 0x3FFFF);
}
/* punteggiatura che non comincia una riga */
static int no_start(u32 c)
{
    return c == 0x3001 || c == 0x3002 || c == 0xFF0C || c == 0xFF0E || c == 0xFF09 || c == 0x300D || c == 0x300F || c == 0x3011 ||
           c == 0xFF01 || c == 0xFF1F || c == 0xFF1A || c == 0xFF1B || c == 0x30FC || c == 0x3009 || c == 0x300B || c == 0xFF3D ||
           c == ',' || c == '.' || c == ')' || c == '!' || c == '?' || c == ':' || c == ';' || (c >= 0x3041 && c <= 0x3049 && (c & 1)) ||
           c == 0x3063 || c == 0x30C3 || c == 0x3083 || c == 0x3085 || c == 0x3087 || c == 0x30E3 || c == 0x30E5 || c == 0x30E7;
}
/* punteggiatura che non chiude una riga */
static int no_end(u32 c)
{
    return c == 0x300C || c == 0x300E || c == 0x3010 || c == 0xFF08 || c == 0x3008 || c == 0x300A || c == 0xFF3B || c == '(' || c == '[';
}
/* fine della parola che comincia in i: fino allo spazio, oppure un solo carattere cinese/giapponese */
static int word_end(const char *t, int i, int len)
{
    int j = i, open = 0;
    while (j < len && t[j] != ' ' && t[j] != '\n' && t[j] != '\t' && t[j] != '\r') {
        const char *q = t + j;
        u32 c = utf8_get(&q), d;
        int next = (int)(q - t);
        if (next > len) next = len;
        if (cjk(c) && no_end(c) && j > i && !open) return j;  /* la parentesi va a capo con cio' che apre */
        if (cjk(c) && !no_end(c)) {
            if (j > i && !no_start(c) && !open) return j;    /* il carattere cinese comincia una parola nuova */
            j = next;
            while (j < len) {                                   /* la punteggiatura resta attaccata */
                q = t + j;
                d = utf8_get(&q);
                if (!no_start(d)) break;
                j = (int)(q - t);
            }
            return j > len ? len : j;
        }
        open = no_end(c);
        j = next;
    }
    return j;
}

/* quanti byte di s stanno in max senza spezzare un carattere UTF-8 */
static int utf8_cut(const char *s, int n, int max)
{
    if (n <= max) return n;
    while (max > 0 && ((u8)s[max] & 0xC0) == 0x80) max--;
    return max > 0 ? max : n < 4 ? n : 4;
}

/* ---------- immagini ---------- */

static void image_size(int n, int cap, int *pw, int *ph)
{
    Node *nd = &N[n];
    Style *st = &nd->st;
    Image *im = nd->img >= 0 ? &D->images[nd->img] : 0;
    int loaded = im && im->pixels, nw = loaded ? im->w : 0, nh = loaded ? im->h : 0, w = 0, h = 0, m;
    if (st->width.k == 1 || st->width.k == 2 || st->width.k == 4) w = len_px(st->width, cap);
    else if (nd->wattr) w = nd->wattr;
    if (st->height.k == 1) h = st->height.v;
    if (!h && !loaded && nd->hattr) h = nd->hattr;
    if (!w && !h) { w = nw; h = nh; }
    else if (!w) w = loaded && nh ? h * nw / nh : (nd->wattr ? nd->wattr : h);
    else if (!h) h = loaded && nw ? w * nh / nw : (nd->hattr ? nd->hattr : w * 3 / 4);
    if (!w || !h) { w = 48; h = 48; }
    if (st->maxw.k) {
        m = len_px(st->maxw, cap);
        if (m > 0 && w > m) { h = h * m / w; w = m; }
    }
    if (cap > 0 && w > cap) { h = h * cap / w; w = cap; }
    if (h < 1) h = 1;
    *pw = w;
    *ph = h;
}

/* ---------- misura del contenuto (larghezza massima senza andare a capo) ---------- */

static int mc_text(int c, const Style *st)
{
    const char *t = P + N[c].text;
    int len = N[c].tlen, i = 0, font = font_of(st), w = 0, sw = ui_char_width(' ', font), first = 1, line = 0, best = 0;
    if (st->pre) {
        for (i = 0; i < len; i++) {
            if (t[i] == '\n') { best = imax(best, line); line = 0; }
            else if (t[i] == '\t') line += ui_char_width(' ', font) * 4;
            else if (t[i] != '\r') {
                const char *q = t + i;
                u32 c = utf8_get(&q);
                line += ui_cp_width(c, font);
                i = (int)(q - t) - 1;
            }
        }
        return imax(best, line);
    }
    while (i < len) {
        int j, space = 0;
        while (i < len && (t[i] == ' ' || t[i] == '\n' || t[i] == '\t' || t[i] == '\r')) { i++; space = 1; }
        if (i >= len) { if (space) w += sw; break; }   /* anche un testo di soli spazi separa due parole */
        for (j = i; j < len && t[j] != ' ' && t[j] != '\n' && t[j] != '\t' && t[j] != '\r'; j++) ;
        w += (space ? sw : 0) + word_w(t + i, j - i, font);   /* gli spazi tra un pezzo e l'altro contano */
        first = 0;
        i = j;
    }
    return w;
}

static int outer_from_width(int c, Len l, int base)
{
    const Style *st = &N[c].st;
    int extra = st->padding[1] + st->padding[3] + st->border[1] + st->border[3], px = len_px(l, base);
    if (!st->bsize) px += extra;
    return px + st->margin[1] + st->margin[3];
}

static int mc_row(int n, int cap)               /* somma degli elementi di una riga */
{
    int c, sum = 0, k = 0, i;
    for (c = N[n].first; c; c = N[c].next) {
        if (N[c].kind == K_TEXT) {                /* testo dentro un flex: si impagina come un blocco */
            for (i = 0; i < N[c].tlen; i++)
                if (P[N[c].text + i] != ' ' && P[N[c].text + i] != '\n' && P[N[c].text + i] != '\t' && P[N[c].text + i] != '\r')
                    return mc_children(n, cap);
            continue;
        }
        if (gone(&N[c].st)) continue;
        sum += outer_mc(c, cap);
        k++;
    }
    return sum + (k > 1 ? (k - 1) * N[n].st.gap : 0);
}

static int collect_rows(int n, int *rows, int max)
{
    int c, k = 0, r;
    for (c = N[n].first; c && k < max; c = N[c].next) {
        if (N[c].kind != K_ELEM || gone(&N[c].st)) continue;
        if (N[c].st.display == D_ROW) rows[k++] = c;
        else if (N[c].st.display == D_BLOCK && N[c].tag != T_OTHER + 100)
            for (r = N[c].first; r && k < max; r = N[r].next)
                if (N[r].kind == K_ELEM && !gone(&N[r].st) && N[r].st.display == D_ROW) rows[k++] = r;
    }
    return k;
}

static int table_cols(int n, int cap, int *colw)
{
    int top = arena_top, *rows = arena + arena_top, nr, i, ncols = 0, c, col;
    arena_top += 300;
    nr = collect_rows(n, rows, 300);
    memset(colw, 0, MAXC * sizeof(int));
    for (i = 0; i < nr; i++) {
        col = 0;
        for (c = N[rows[i]].first; c; c = N[c].next) {
            int span;
            if (N[c].kind != K_ELEM || gone(&N[c].st)) continue;
            span = N[c].span > 1 ? N[c].span : 1;
            if (span == 1 && col < MAXC) colw[col] = imax(colw[col], outer_mc(c, cap));
            col += span;
        }
        ncols = imax(ncols, col);
    }
    arena_top = top;
    return ncols > MAXC ? MAXC : ncols;
}

static int mc_table(int n, int cap)
{
    int colw[MAXC], nc = table_cols(n, cap, colw), i, sum = 0;
    if (!nc) return mc_children(n, cap);          /* tabella senza righe: una cella implicita */
    for (i = 0; i < nc; i++) sum += colw[i];
    return sum;
}

static int mc_children(int n, int cap)
{
    int c, best = 0, run = 0;
    for (c = N[n].first; c; c = N[c].next) {
        Node *nd = &N[c];
        const Style *st = &nd->st;
        if (nd->kind == K_TEXT) { run += mc_text(c, &N[n].st); continue; }
        if (gone(st)) continue;
        if (nd->tag == T_BR) { best = imax(best, run); run = 0; continue; }
        if (st->flt || !inline_level(st->display)) {
            best = imax(best, run);
            run = 0;
            best = imax(best, outer_mc(c, cap));
            continue;
        }
        if (st->display == D_INLINE) run += mc_children(c, cap) + st->padding[1] + st->padding[3] + st->margin[1] + st->margin[3] + st->border[1] + st->border[3];
        else run += outer_mc(c, cap);
    }
    return imax(best, run);
}

static int outer_mc(int c, int cap)
{
    Node *nd = &N[c];
    Style *st = &nd->st;
    int extra = st->padding[1] + st->padding[3] + st->border[1] + st->border[3], inner, d = st->display;
    if (st->width.k == 1) inner = st->width.v + (st->bsize ? 0 : extra);
    else if (nd->tag == T_IMG) { int w, h; image_size(c, cap, &w, &h); inner = w + extra; }
    else if (d == D_FLEX || d == D_IFLEX) inner = (st->dir ? mc_children(c, cap) : mc_row(c, cap)) + extra;
    else if (d == D_GRID || d == D_IGRID || d == D_ROW) inner = mc_row(c, cap) + extra;
    else if (d == D_TABLE) inner = mc_table(c, cap) + extra;
    else inner = mc_children(c, cap) + extra;
    if (st->maxw.k == 1) inner = imin(inner, st->maxw.v + (st->bsize ? 0 : extra));
    if (st->minw.k == 1) inner = imax(inner, st->minw.v + (st->bsize ? 0 : extra));
    return inner + st->margin[1] + st->margin[3];
}

/* ---------- righe di testo ---------- */

/* elementi in linea con sfondo o bordo (pulsanti, etichette, <code>): un riquadro per ogni riga che toccano */
#define DECO_MAX 8
static int deco_node[DECO_MAX], deco_item[DECO_MAX], deco_n;

static int inline_deco(const Style *st)
{
    return st->bg != NOCOLOR || st->border[0] || st->border[1] || st->border[2] || st->border[3];
}

static void deco_open(Flow *f, int k, int x)
{
    const Style *st = &N[deco_node[k]].st;
    int font = font_of(st), lh = lh_of(st, font);
    Item *it;
    deco_item[k] = D->count < MAX_ITEMS ? D->count : -1;
    it = add_item(I_RECT);
    it->flags = IF_INLINE;
    it->x = x;
    it->w = 0;
    it->h = lh + st->padding[0] + st->padding[2] + st->border[0] + st->border[2];
    it->pad = (u16)(st->padding[0] + st->border[0]);
    it->aux = lh;
    it->color = st->bg;
    it->color2 = st->bcolor == UNSETCOLOR ? st->color : st->bcolor;
    it->color3 = cur_under;
    it->radius = (u8)(st->radius > 255 ? 255 : st->radius);
    it->bw[0] = (u8)st->border[0]; it->bw[1] = (u8)st->border[1]; it->bw[2] = (u8)st->border[2]; it->bw[3] = (u8)st->border[3];
    (void)f;
}

static void begin_line(Flow *f)
{
    int left, right;
    for (;;) {
        left = f->x0;
        right = f->x0 + f->w;
        if (f->y < fl_lb && fl_lx > left) left = fl_lx;
        if (f->y < fl_rb && fl_rx < right) right = fl_rx;
        if (right - left >= 60 || (f->y >= fl_lb && f->y >= fl_rb)) break;
        f->y = f->y < fl_lb && (f->y >= fl_rb || fl_lb < fl_rb) ? fl_lb : fl_rb;
    }
    f->lx = left;
    f->lw = right - left;
    f->cx = 0;
    f->first = D->count;
    f->lh = 0;
    f->pend = 0;
    f->open = 1;
    {
        int k;
        for (k = 0; k < deco_n; k++) {                  /* l'elemento continua sulla riga nuova */
            deco_open(f, k, f->lx);
            if (deco_item[k] >= 0) D->items[deco_item[k]].bw[3] = 0;
        }
    }
}

/* direzione di un pezzo della riga: 1 da destra, 0 da sinistra, -1 neutro (spazi, numeri soli, immagini...) */
static int item_dir(const Item *it)
{
    const char *s;
    if (it->type != I_TEXT) return -1;
    s = D->text + it->text;
    while (*s) {
        u32 c = utf8_get(&s);
        if ((c >= 0x0590 && c <= 0x08FF) || (c >= 0xFB1D && c <= 0xFDFF) || (c >= 0xFE70 && c <= 0xFEFF)) return 1;
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= 0xC0 && c != 0xD7 && c != 0xF7 && !(c >= 0x2000 && c <= 0x2BFF) && !(c >= 0x3000 && c <= 0x303F) && !(c >= 0x300 && c <= 0x36F))) return 0;
    }
    return -1;
}
/* scambia le posizioni dei pezzi [a, b) della riga come in uno specchio */
static void mirror_items(int *idx, int a, int b)
{
    int lo = 1 << 30, hi = -(1 << 30), k;
    for (k = a; k < b; k++) {
        Item *it = &D->items[idx[k]];
        int w = it->w;
        if (it->x < lo) lo = it->x;
        if (it->x + w > hi) hi = it->x + w;
    }
    for (k = a; k < b; k++) {
        Item *it = &D->items[idx[k]];
        it->x = lo + hi - it->x - it->w;
    }
}
/* Riga con testo da destra a sinistra: i pezzi cambiano ordine. Ritorna 1 se tutta la riga va da destra. */
static int bidi_line(Flow *f)
{
    static int idx[600], dir[600];
    int n = 0, i, base = -1, any = 0;
    for (i = f->first; i < D->count && n < 600; i++) {
        Item *it = &D->items[i];
        if (it->type != I_TEXT && it->type != I_GROUP && it->type != I_IMAGE) continue;
        if (it->type == I_TEXT && (it->flags & IF_INLINE)) continue;
        idx[n] = i;
        dir[n] = item_dir(it);
        if (dir[n] == 1) any = 1;
        if (base < 0 && dir[n] >= 0) base = dir[n];
        n++;
        if (it->type == I_GROUP) i += it->aux;
    }
    if (!any || n < 1) return 0;
    if (base == 1) {                                    /* riga da destra: tutto girato, i pezzi latini rimessi dritti */
        mirror_items(idx, 0, n);
        for (i = 0; i < n; ) {
            int a;
            if (dir[i] != 0) { i++; continue; }
            a = i;
            while (i < n && dir[i] != 1) i++;
            while (i > a && dir[i - 1] != 0) i--;
            if (i - a > 1) mirror_items(idx, a, i);
            if (i == a) i++;
        }
        return 1;
    }
    for (i = 0; i < n; ) {                              /* riga da sinistra con parole da destra */
        int a;
        if (dir[i] != 1) { i++; continue; }
        a = i;
        while (i < n && dir[i] != 0) i++;
        while (i > a && dir[i - 1] != 1) i--;
        if (i - a > 1) mirror_items(idx, a, i);
        if (i == a) i++;
    }
    return 0;
}

static void flush_line(Flow *f)
{
    int i, L, free, shift;
    if (!f->open) return;
    f->open = 0;
    if (f->first >= D->count) {
        f->y += f->lh;
        f->lh = 0;
        return;
    }
    {
        int k;
        for (k = 0; k < deco_n; k++)                    /* chi continua sulla riga dopo arriva fino in fondo a questa */
            if (deco_item[k] >= f->first && deco_item[k] < D->count) {
                Item *r = &D->items[deco_item[k]];
                r->w = f->lx + f->cx - r->x;
                r->bw[1] = 0;                           /* il bordo destro arriva solo alla fine */
                deco_item[k] = -1;
            }
    }
    L = f->lh > 0 ? f->lh : 18;
    free = f->lw - f->cx;
    if (free < 0) free = 0;
    {
        int rtl_line = bidi_line(f);
        shift = f->align == AL_CENTER ? free / 2 : f->align == AL_RIGHT || (rtl_line && f->align == AL_LEFT) ? free : 0;
    }
    for (i = f->first; i < D->count; i++) {
        Item *it = &D->items[i];
        if (it->type == I_GROUP) {
            int dx = it->x + shift, dy = f->y + L - it->h, k;
            for (k = 1; k <= it->aux && i + k < D->count; k++) {
                D->items[i + k].x += dx;
                D->items[i + k].y += dy;
            }
            i += it->aux;
        } else if (it->type == I_TEXT) {
            it->x += shift;
            it->y = f->y + (L - it->h) / 2;
        } else if (it->flags & IF_INLINE) {
            it->x += shift;
            it->y = f->y + (L - it->aux) / 2 - it->pad;
        } else {
            it->x += shift;
            it->y = f->y + L - it->h;
        }
    }
    f->y += L;
    f->lh = 0;
    f->cx = 0;
    f->prev_mb = 0;
}

static void put_word(Flow *f, const char *s, int n, const Style *st, int font, int lh)
{
    char buf[130];
    int ww, sp, i;
    Item *it;
    while (n > 100) {                                   /* parole lunghissime: a pezzi */
        int k = utf8_cut(s, n, 100);
        put_word(f, s, k, st, font, lh);
        f->pend = 0;
        s += k;
        n -= k;
    }
    if (st->upper) {
        for (i = 0; i < n; i++) {
            u8 c = (u8)s[i];
            buf[i] = c >= 'a' && c <= 'z' ? (char)(c - 32) : s[i];
            if (i && (u8)s[i - 1] == 0xC3 && c >= 0xA0 && c <= 0xBE && c != 0xB7) buf[i] = (char)(c - 0x20);   /* lettere accentate */
        }
        s = buf;
    }
    ww = word_w(s, n, font);
    if (!f->open) begin_line(f);
    sp = f->cx > 0 && f->pend ? ui_char_width(' ', font) : 0;
    if (!st->nowrap && f->cx > 0 && f->cx + sp + ww > f->lw) {
        flush_line(f);
        begin_line(f);
        sp = 0;
    }
    it = add_item(I_TEXT);
    it->x = f->lx + f->cx + sp;
    it->w = ww;
    it->h = lh;
    it->font = (u8)font;
    it->color = readable(st->color, cur_under);
    it->flags = st->underline ? IF_UNDERLINE : 0;
    it->link = (u16)cur_link;
    it->text = pool_text(s, n);
    f->cx += sp + ww;
    f->pend = 0;
    if (lh > f->lh) f->lh = lh;
}

static void br_line(Flow *f, const Style *st)
{
    if (!f->open) begin_line(f);
    if (f->lh == 0) f->lh = lh_of(st, font_of(st));
    flush_line(f);
}

static void flow_text(Flow *f, int c)
{
    const Style *st = &N[N[c].parent].st;
    const char *t = P + N[c].text;
    int len = N[c].tlen, i = 0, font = font_of(st), lh = lh_of(st, font);
    if (st->tihide) return;
    if (st->pre) {
        while (i <= len) {
            int j = i;
            char line[130];
            int o = 0;
            while (j < len && t[j] != '\n') {
                if (t[j] == '\t') { int k; for (k = 0; k < 4 && o < 120; k++) line[o++] = ' '; }
                else if (t[j] != '\r' && o < 120) line[o++] = t[j];
                j++;
            }
            while (o && ((u8)line[o - 1] & 0x80)) {             /* niente pezzi di carattere in fondo */
                int b = o - 1, need;
                while (b > 0 && ((u8)line[b] & 0xC0) == 0x80) b--;
                need = (u8)line[b] >= 0xF0 ? 4 : (u8)line[b] >= 0xE0 ? 3 : (u8)line[b] >= 0xC0 ? 2 : 1;
                if (o - b >= need) break;
                o = b;
            }
            if (o) {
                Item *it;
                int ww = word_w(line, o, font);
                if (!f->open) begin_line(f);
                it = add_item(I_TEXT);
                it->x = f->lx + f->cx;
                it->w = ww;
                it->h = lh;
                it->font = (u8)font;
                it->color = readable(st->color, cur_under);
                it->link = (u16)cur_link;
                it->text = pool_text(line, o);
                f->cx += ww;
                if (lh > f->lh) f->lh = lh;
            }
            if (j < len) { if (!f->open) begin_line(f); if (!f->lh) f->lh = lh; flush_line(f); }
            i = j + 1;
        }
        return;
    }
    while (i < len) {
        int j;
        if (t[i] == ' ' || t[i] == '\n' || t[i] == '\t' || t[i] == '\r') { f->pend = 1; i++; continue; }
        j = word_end(t, i, len);
        put_word(f, t + i, j - i, st, font, lh);
        i = j;
    }
}

/* ---------- elementi in linea, float e blocchi ---------- */

static void put_iblock(Flow *f, int n)
{
    Style *st = &N[n].st;
    int ow, sp, mi, h, hh, s_lx = fl_lx, s_lb = fl_lb, s_rx = fl_rx, s_rb = fl_rb, avail;
    if (!f->open) begin_line(f);
    avail = f->lw > 0 ? f->lw : f->w;
    if (st->width.k) ow = outer_from_width(n, st->width, avail);
    else ow = imin(outer_mc(n, avail), avail);
    if (ow < 1) ow = 1;
    sp = f->cx > 0 && f->pend ? ui_char_width(' ', font_of(&N[N[n].parent].st)) : 0;
    if (f->cx > 0 && f->cx + sp + ow > f->lw) { flush_line(f); begin_line(f); sp = 0; }
    mi = D->count;
    {
        Item *m = add_item(I_GROUP);
        m->x = f->lx + f->cx + sp;
    }
    fl_lx = fl_lb = fl_rx = fl_rb = 0;
    h = layout_block(n, 0, st->margin[0], avail, ow, 0);
    fl_lx = s_lx; fl_lb = s_lb; fl_rx = s_rx; fl_rb = s_rb;
    hh = h + st->margin[0] + st->margin[2];
    if (mi < MAX_ITEMS) {
        D->items[mi].aux = D->count - mi - 1;
        D->items[mi].w = ow;
        D->items[mi].h = hh;
    }
    f->cx += sp + ow;
    f->pend = 0;
    if (hh > f->lh) f->lh = hh;
}

static void place_float(Flow *f, int c)
{
    Style *st = &N[c].st;
    int ow, y, lx, rx, h, x, s_lx = fl_lx, s_lb = fl_lb, s_rx = fl_rx, s_rb = fl_rb, outer;
    flush_line(f);
    if (st->width.k) ow = outer_from_width(c, st->width, f->w);
    else ow = imin(outer_mc(c, f->w), f->w);
    if (ow < 1 && st->margin[1] >= 0 && st->margin[3] >= 0) ow = 1;   /* con margini negativi puo' essere 0 o meno: entra accanto */
    if (ow == -1) ow = 0;
    y = f->y;
    for (;;) {
        lx = f->x0;
        rx = f->x0 + f->w;
        if (y < fl_lb && fl_lx > lx) lx = fl_lx;
        if (y < fl_rb && fl_rx < rx) rx = fl_rx;
        if (ow <= rx - lx || (y >= fl_lb && y >= fl_rb)) break;
        y = y < fl_lb && (y >= fl_rb || fl_lb < fl_rb) ? fl_lb : fl_rb;
    }
    x = st->flt == 1 ? lx : rx - ow;
    fl_lx = fl_lb = fl_rx = fl_rb = 0;
    h = layout_block(c, x, y + st->margin[0], f->w, ow, 0);
    fl_lx = s_lx; fl_lb = s_lb; fl_rx = s_rx; fl_rb = s_rb;
    outer = h + st->margin[0] + st->margin[2];
    if (st->flt == 1) { fl_lx = x + ow; fl_lb = imax(y + outer, y < fl_lb ? fl_lb : 0); }
    else { fl_rx = x; fl_rb = imax(y + outer, y < fl_rb ? fl_rb : 0); }
    f->floats++;
    fl_placed++;
}

/* Contenitori che racchiudono i propri float (CSS: block formatting context).
   Gli altri blocchi lasciano che un float scorra accanto ai fratelli che seguono. */
static int is_bfc(int n)
{
    const Style *st = &N[n].st;
    int d = st->display, pd = N[n].parent ? N[N[n].parent].st.display : D_BLOCK;
    if (n <= 1 || N[n].tag == T_HTML || N[n].tag == T_BODY || N[n].tag == T_TD || N[n].tag == T_TH) return 1;
    if (st->flt || st->bfc || st->pos == 2) return 1;
    if (d != D_BLOCK && d != D_LI) return 1;
    return pd == D_FLEX || pd == D_IFLEX || pd == D_GRID || pd == D_IGRID || pd == D_ROW;
}

static void flow_block_child(Flow *f, int c)
{
    Style *st = &N[c].st;
    int mt, gap, h, x = f->x0, w = f->w;
    flush_line(f);
    if ((st->clear & 1) && f->y < fl_lb) f->y = fl_lb;
    if ((st->clear & 2) && f->y < fl_rb) f->y = fl_rb;
    mt = st->margin[0];
    gap = f->prev_mb >= 0 && mt >= 0 ? imax(f->prev_mb, mt) : f->prev_mb + mt;
    f->y += gap;
    if (is_bfc(c) && ((f->y < fl_lb && fl_lx > f->x0) || (f->y < fl_rb && fl_rx < f->x0 + f->w))) {
        /* tabelle, flex e overflow non passano sotto un float: si mettono accanto, o sotto se non c'e' posto */
        int need = imin(outer_mc(c, f->w), f->w / 2), lx, rx;
        for (;;) {
            lx = f->x0;
            rx = f->x0 + f->w;
            if (f->y < fl_lb && fl_lx > lx) lx = fl_lx;
            if (f->y < fl_rb && fl_rx < rx) rx = fl_rx;
            if (rx - lx >= need || (f->y >= fl_lb && f->y >= fl_rb)) break;
            f->y = f->y < fl_lb && (f->y >= fl_rb || fl_lb < fl_rb) ? fl_lb : fl_rb;
        }
        x = lx;
        w = rx - lx;
    }
    h = layout_block(c, x, f->y, w, -1, 0);
    f->y += h;
    f->prev_mb = last_mb;
}

static void walk(Flow *f, int n)
{
    int c;
    for (c = N[n].first; c; c = N[c].next) {
        Node *nd = &N[c];
        Style *st = &nd->st;
        if (D->count >= MAX_ITEMS - 32) return;
        if (nd->kind == K_TEXT) { flow_text(f, c); continue; }
        if (is_abs(st)) { abs_push(c, f->open ? f->lx + f->cx : f->x0, f->y); continue; }
        if (gone(st)) continue;
        if (nd->tag == T_BR) { br_line(f, &N[n].st); continue; }
        if (st->flt) {
            if ((st->clear & 1) && f->y < fl_lb) f->y = fl_lb;
            place_float(f, c);
            continue;
        }
        if (st->display == D_INLINE) {
            int save = cur_link, lead = st->margin[3] + st->padding[3] + st->border[3], tail = st->margin[1] + st->padding[1] + st->border[1];
            int deco = inline_deco(st) && deco_n < DECO_MAX, k = deco_n;
            u32 save_under = cur_under;
            int save_node = cur_node;
            cur_node = c;
            if (nd->link) cur_link = nd->link;
            if (deco) {
                if (!f->open) begin_line(f);
                deco_node[k] = c;
                deco_n++;
                deco_open(f, k, f->lx + f->cx + (f->cx > 0 && f->pend ? ui_char_width(' ', font_of(&N[n].st)) : 0) + st->margin[3]);
                if (f->cx > 0 && f->pend) { f->cx += ui_char_width(' ', font_of(&N[n].st)); f->pend = 0; }
                if (st->bg != NOCOLOR) cur_under = st->bg;
            }
            if (lead > 0) { if (!f->open) begin_line(f); f->cx += lead; }
            walk(f, c);
            if (tail > 0 && f->open) f->cx += tail;
            if (deco) {
                if (deco_item[k] >= 0 && deco_item[k] < D->count) {
                    Item *r = &D->items[deco_item[k]];
                    r->w = f->lx + f->cx - st->margin[1] - r->x;
                }
                deco_n = k;
                cur_under = save_under;
            }
            cur_link = save;
            cur_node = save_node;
        } else if (inline_level(st->display)) put_iblock(f, c);
        else flow_block_child(f, c);
    }
}

static int flow_children(int n, int x0, int y0, int w)
{
    Flow f;
    int s_lx = fl_lx, s_lb = fl_lb, s_rx = fl_rx, s_rb = fl_rb, bfc = is_bfc(n), placed = fl_placed;
    int s_deco = deco_n, s_dn[DECO_MAX], s_di[DECO_MAX];
    memcpy(s_dn, deco_node, sizeof(s_dn));
    memcpy(s_di, deco_item, sizeof(s_di));
    deco_n = 0;                                         /* un blocco dentro un elemento in linea ha righe sue */
    if (bfc) fl_lx = fl_lb = fl_rx = fl_rb = 0;        /* i float di fuori non entrano */
    memset(&f, 0, sizeof(f));
    f.x0 = x0;
    f.w = w < 1 ? 1 : w;
    f.y = y0;
    f.align = N[n].st.align == AL_WCENTER ? AL_CENTER : N[n].st.align;
    walk(&f, n);
    flush_line(&f);
    if (bfc) {                                          /* il contenitore racchiude i suoi float */
        if (fl_placed != placed) {
            if (fl_lb > f.y) f.y = fl_lb;
            if (fl_rb > f.y) f.y = fl_rb;
            f.prev_mb = 0;
        }
        fl_lx = s_lx; fl_lb = s_lb; fl_rx = s_rx; fl_rb = s_rb;
    }
    flow_trail = f.prev_mb;
    deco_n = s_deco;
    memcpy(deco_node, s_dn, sizeof(s_dn));
    memcpy(deco_item, s_di, sizeof(s_di));
    return f.y - y0;
}

/* ---------- flexbox e griglia ---------- */

static void shift_items(int i0, int i1, int dy)
{
    int i;
    if (!dy) return;
    for (i = i0; i < i1 && i < D->count; i++) D->items[i].y += dy;
}

/* ---------- griglia CSS ---------- */

#define GR_MAX 24

static int layout_grid(int n, int *kid0, int nk, int x, int y, int w)
{
    Style *st = &N[n].st;
    const GridTpl *tp = st->gtpl ? grid_tpl(st->gtpl - 1) : 0;
    int top = arena_top, gap = st->gap, rgap = st->rgap, ncols, nrows = 0, i, k, r, c;
    int colw[GR_MAX], colx[GR_MAX], rowh[GR_MAX], rowy[GR_MAX + 1];
    int *kid = arena + arena_top, *r0, *c0, *r1, *c1, *hh, *i0, *i1, *bgi;
    u8 used[GR_MAX][GR_MAX];
    if (arena_top + 120 * 9 >= ARENA) return 0;
    arena_top += 120 * 9;
    r0 = kid + 120; c0 = r0 + 120; r1 = c0 + 120; c1 = r1 + 120; hh = c1 + 120; i0 = hh + 120; i1 = i0 + 120; bgi = i1 + 120;
    for (i = 0; i < nk; i++) kid[i] = kid0[i];

    /* colonne */
    if (st->gmin) {
        ncols = (w + gap) / (st->gmin + gap);
        if (ncols < 1) ncols = 1;
        if (ncols > 12) ncols = 12;
    } else ncols = st->ncols ? st->ncols : 1;
    if (tp && tp->cols > ncols) ncols = tp->cols;
    if (ncols > GR_MAX) ncols = GR_MAX;
    memset(used, 0, sizeof(used));

    /* posizionamento: prima le aree con nome e le linee esplicite, poi il resto in ordine */
    for (i = 0; i < nk; i++) {
        Style *cs = &N[kid[i]].st;
        r0[i] = c0[i] = -1;
        if (tp && cs->garea) {
            int a = 99, b = 99, e1 = -1, e2 = -1;
            for (r = 0; r < tp->rows; r++)
                for (c = 0; c < tp->cols; c++)
                    if (tp->name[r][c] == cs->garea) { a = imin(a, r); b = imin(b, c); e1 = imax(e1, r); e2 = imax(e2, c); }
            if (e1 >= 0) { r0[i] = a; c0[i] = b; r1[i] = e1 + 1; c1[i] = e2 + 1; }
            else { kid[i] = -kid[i]; continue; }        /* area che non esiste: l'elemento sparisce dalla griglia */
        } else if (cs->gcs || cs->grs) {
            int lines = ncols + 1;
            int a = cs->gcs > 0 ? cs->gcs - 1 : cs->gcs < 0 ? lines + cs->gcs : 0;
            int b = cs->gce > 0 ? cs->gce - 1 : cs->gce < 0 ? lines + cs->gce : a + (cs->gcspan ? cs->gcspan : 1);
            if (a < 0) a = 0;
            if (a >= ncols) a = ncols - 1;
            if (b <= a) b = a + 1;
            if (b > ncols) b = ncols;
            c0[i] = a; c1[i] = b;
            if (cs->grs > 0) { r0[i] = cs->grs - 1; r1[i] = cs->gre > 0 ? cs->gre - 1 : r0[i] + (cs->grspan ? cs->grspan : 1); }
            if (r0[i] >= 0 && r1[i] <= r0[i]) r1[i] = r0[i] + 1;
        }
        if (r0[i] >= GR_MAX - 1) r0[i] = GR_MAX - 2;
        if (r0[i] >= 0) {
            if (r1[i] > GR_MAX) r1[i] = GR_MAX;
            for (r = r0[i]; r < r1[i]; r++) for (c = c0[i]; c < c1[i]; c++) used[r][c] = 1;
        }
    }
    {
        int cr = 0, cc = 0;
        for (i = 0; i < nk; i++) {
            Style *cs;
            int span;
            if (kid[i] < 0 || r0[i] >= 0) continue;
            cs = &N[kid[i]].st;
            if (c0[i] >= 0) {                           /* colonna fissa, riga libera */
                for (r = 0; r < GR_MAX - 1; r++) {
                    for (c = c0[i]; c < c1[i] && !used[r][c]; c++) ;
                    if (c == c1[i]) break;
                }
                r0[i] = r; r1[i] = r + 1;
            } else {
                span = cs->gcspan ? imin(cs->gcspan, ncols) : 1;
                for (;;) {
                    if (cc + span > ncols) { cc = 0; cr++; }
                    if (cr >= GR_MAX - 1) break;
                    for (c = cc; c < cc + span && !used[cr][c]; c++) ;
                    if (c == cc + span) break;
                    cc++;
                }
                if (cr >= GR_MAX - 1) cr = GR_MAX - 2;
                r0[i] = cr; r1[i] = cr + 1; c0[i] = cc; c1[i] = cc + span;
                cc += span;
            }
            for (r = r0[i]; r < r1[i]; r++) for (c = c0[i]; c < c1[i]; c++) used[r][c] = 1;
        }
    }
    for (i = 0; i < nk; i++) if (kid[i] > 0) nrows = imax(nrows, r1[i]);
    if (tp) nrows = imax(nrows, tp->rows);
    if (nrows > GR_MAX) nrows = GR_MAX;

    /* larghezze: fisse, poi secondo il contenuto, poi minmax(0, px), poi le frazioni */
    {
        int fixed = gap * (ncols - 1), frs = 0, rem;
        for (c = 0; c < ncols; c++) {
            Len l = c < st->ncols ? st->gcol[c] : (Len){0, 0};
            if (st->gmin) { colw[c] = (w - gap * (ncols - 1)) / ncols; continue; }
            if (!l.k) { l.k = 5; l.v = 1; }               /* colonna implicita: auto */
            colw[c] = -l.k;                             /* da decidere */
            if (l.k == 1 || l.k == 2 || l.k == 4) { colw[c] = len_px(l, w); fixed += colw[c]; }
        }
        if (!st->gmin) {
            int autos = 0;
            for (c = 0; c < ncols; c++) {                   /* secondo il contenuto */
                if (colw[c] != -5) continue;
                if (c >= st->ncols || st->gcol[c].v) autos++;
                colw[c] = 0;
                for (i = 0; i < nk; i++)
                    if (kid[i] > 0 && c0[i] == c && c1[i] == c + 1) colw[c] = imax(colw[c], outer_mc(kid[i], w));
                if (colw[c] > w - fixed) colw[c] = imax(0, w - fixed);
                fixed += colw[c];
            }
            for (c = 0; c < ncols; c++) {
                if (colw[c] != -6) continue;
                colw[c] = imin(st->gcol[c].v, imax(0, w - fixed));
                fixed += colw[c];
            }
            for (c = 0; c < ncols; c++) if (colw[c] == -3) frs += c < st->ncols && st->gcol[c].k == 3 ? st->gcol[c].v : 100;
            rem = imax(0, w - fixed);
            for (c = 0; c < ncols; c++)
                if (colw[c] == -3) colw[c] = frs ? (int)((long long)rem * (c < st->ncols && st->gcol[c].k == 3 ? st->gcol[c].v : 100) / frs) : 0;
            if (!frs && autos && rem > 0)                   /* le colonne auto si allargano nello spazio libero */
                for (c = 0; c < ncols; c++)
                    if ((c >= st->ncols || (st->gcol[c].k == 5 && st->gcol[c].v)) ) colw[c] += rem / autos;
        }
        colx[0] = x;
        for (c = 1; c < ncols; c++) colx[c] = colx[c - 1] + colw[c - 1] + gap;
    }

    /* ogni elemento al suo posto, con y provvisoria 0 */
    for (i = 0; i < nk; i++) {
        Style *cs;
        int s_lx = fl_lx, s_lb = fl_lb, s_rx = fl_rx, s_rb = fl_rb, cw, b;
        if (kid[i] < 0) continue;
        cs = &N[kid[i]].st;
        cw = colx[c1[i] - 1] + colw[c1[i] - 1] - colx[c0[i]];
        fl_lx = fl_lb = fl_rx = fl_rb = 0;
        i0[i] = D->count;
        hh[i] = layout_block(kid[i], colx[c0[i]], cs->margin[0], w, imax(cw, 1), &b) + cs->margin[0] + cs->margin[2];
        i1[i] = D->count;
        bgi[i] = b;
        fl_lx = s_lx; fl_lb = s_lb; fl_rx = s_rx; fl_rb = s_rb;
    }
    /* altezze delle righe: prima chi occupa una riga sola, poi chi ne occupa piu' d'una */
    for (r = 0; r < nrows; r++) rowh[r] = 0;
    for (i = 0; i < nk; i++) if (kid[i] > 0 && r1[i] == r0[i] + 1) rowh[r0[i]] = imax(rowh[r0[i]], hh[i]);
    for (i = 0; i < nk; i++)
        if (kid[i] > 0 && r1[i] > r0[i] + 1) {
            int have = rgap * (r1[i] - r0[i] - 1);
            for (r = r0[i]; r < r1[i]; r++) have += rowh[r];
            if (hh[i] > have) rowh[r1[i] - 1] += hh[i] - have;
        }
    rowy[0] = y;
    for (r = 0; r < nrows; r++) rowy[r + 1] = rowy[r] + rowh[r] + (rowh[r] ? rgap : 0);
    for (i = 0; i < nk; i++) {
        int area_h;
        if (kid[i] < 0) continue;
        area_h = rowy[r1[i]] - rowy[r0[i]] - (rowh[r1[i] - 1] ? rgap : 0);
        shift_items(i0[i], i1[i], rowy[r0[i]]);
        if (bgi[i] >= 0 && N[kid[i]].st.height.k == 0 && st->items == 0)
            D->items[bgi[i]].h = area_h - N[kid[i]].st.margin[0] - N[kid[i]].st.margin[2];
        else if (st->items == 1) shift_items(i0[i], i1[i], (area_h - hh[i]) / 2);
        else if (st->items == 2) shift_items(i0[i], i1[i], area_h - hh[i]);
    }
    arena_top = top;
    return imax(0, rowy[nrows] - y - (nrows && rowh[nrows - 1] ? rgap : 0));
}


static int layout_flex(int n, int x, int y, int w)
{
    Style *st = &N[n].st;
    int top = arena_top, nk = 0, c, i, y0 = y, grid = st->display == D_GRID || st->display == D_IGRID, gap = st->gap, rgap = st->rgap;
    int *kid = arena + arena_top, *base, *ow, *hh, *i0, *i1, *bgi;
    int colw[16], ncols = 0, ret;
    if (w < 1) w = 1;
    arena_top += 120 * 7;
    base = kid + 120; ow = base + 120; hh = ow + 120; i0 = hh + 120; i1 = i0 + 120; bgi = i1 + 120;
    {
        int stack[8], sd = 0;
        c = N[n].first;
        while (nk < 120) {
            if (!c) {                                   /* fine di un display: contents: si torna su */
                if (!sd) break;
                c = N[stack[--sd]].next;
                continue;
            }
            if (N[c].kind == K_TEXT) {
                int k, text = 0;
                for (k = 0; k < N[c].tlen; k++)
                    if (P[N[c].text + k] != ' ' && P[N[c].text + k] != '\n' && P[N[c].text + k] != '\t' && P[N[c].text + k] != '\r') text = 1;
                if (text) { arena_top = top; return flow_children(n, x, y, w); }
                c = N[c].next;
                continue;
            }
            if (!gone(&N[c].st) && N[c].st.contents && N[c].first && sd < 8) { stack[sd++] = c; c = N[c].first; continue; }
            if (is_abs(&N[c].st)) abs_push(c, x, y);
            else if (!gone(&N[c].st)) kid[nk++] = c;
            c = N[c].next;
        }
    }
    if (!nk) { arena_top = top; return 0; }
    if (st->dir == 1 && !grid && st->display != D_ROW) { arena_top = top; return flow_children(n, x, y, w); }

    if (grid) {
        arena_top = top;
        return layout_grid(n, kid, nk, x, y, w);
    }

    /* riga flessibile */
    for (i = 0; i < nk; i++) {
        Style *cs = &N[kid[i]].st;
        if (cs->basis.k) base[i] = outer_from_width(kid[i], cs->basis, w);
        else if (cs->width.k) base[i] = outer_from_width(kid[i], cs->width, w);
        else base[i] = outer_mc(kid[i], w);
        if (base[i] < cs->margin[1] + cs->margin[3]) base[i] = cs->margin[1] + cs->margin[3];
    }
    for (i = 0; i < nk; ) {
        int a = i, b, total, free, sumg = 0, sums = 0, lead = 0, extra = 0, cx, line_h = 0, k;
        total = base[i];
        b = i + 1;
        while (b < nk && (!st->wrap || total + gap + base[b] <= w)) { total += gap + base[b]; b++; }
        for (k = a; k < b; k++) { sumg += N[kid[k]].st.grow; sums += N[kid[k]].st.shrink * base[k]; ow[k] = base[k]; }
        free = w - total;
        if (free >= 0) {
            if (sumg > 0) {
                int used = 0;
                for (k = a; k < b; k++) {
                    int add = N[kid[k]].st.grow ? (int)((long long)free * N[kid[k]].st.grow / sumg) : 0;
                    ow[k] += add;
                    used += add;
                }
                for (k = b - 1; k >= a; k--) if (N[kid[k]].st.grow) { ow[k] += free - used; break; }
            } else {
                int cnt = b - a;
                switch (st->justify) {
                case 1: lead = free / 2; break;
                case 2: lead = free; break;
                case 3: if (cnt > 1) extra = free / (cnt - 1); break;
                case 4: extra = free / cnt; lead = extra / 2; break;
                case 5: extra = free / (cnt + 1); lead = extra; break;
                }
            }
        } else if (sums > 0) {
            for (k = a; k < b; k++) {
                int v = ow[k] + (int)((long long)free * N[kid[k]].st.shrink * base[k] / sums);
                int minw = N[kid[k]].st.margin[1] + N[kid[k]].st.margin[3] + N[kid[k]].st.padding[1] + N[kid[k]].st.padding[3] + 4;
                ow[k] = v < minw ? minw : v;
            }
        }
        cx = x + lead;
#ifdef WEBTEST
        { extern int css_debug_node; extern int printf(const char *, ...);
          if (n == css_debug_node) for (k = a; k < b; k++) printf("flex %d: kid %d base %d ow %d w %d x %d\n", n, kid[k], base[k], ow[k], w, x); }
#endif
        for (k = a; k < b; k++) {
            Style *cs = &N[kid[k]].st;
            int s_lx = fl_lx, s_lb = fl_lb, s_rx = fl_rx, s_rb = fl_rb, h, bg;
            i0[k] = D->count;
            fl_lx = fl_lb = fl_rx = fl_rb = 0;
            h = layout_block(kid[k], cx, y + cs->margin[0], w, ow[k], &bg);
            fl_lx = s_lx; fl_lb = s_lb; fl_rx = s_rx; fl_rb = s_rb;
            i1[k] = D->count;
            bgi[k] = bg;
            hh[k] = h + cs->margin[0] + cs->margin[2];
            line_h = imax(line_h, hh[k]);
            cx += ow[k] + gap + extra;
        }
        for (k = a; k < b; k++) {
            Style *cs = &N[kid[k]].st;
            if (st->items == 0 && cs->height.k == 0 && bgi[k] >= 0) D->items[bgi[k]].h = line_h - cs->margin[0] - cs->margin[2];
            else if (st->items == 1) shift_items(i0[k], i1[k], (line_h - hh[k]) / 2);
            else if (st->items == 2) shift_items(i0[k], i1[k], line_h - hh[k]);
        }
        y += line_h + rgap;
        i = b;
    }
    ret = imax(0, y - rgap - y0);
    arena_top = top;
    return ret;
}

/* ---------- tabelle ---------- */

static int layout_table(int n, int x, int y, int w)
{
    int top = arena_top, *rows = arena + arena_top, nr, ncols, colw[MAXC], i, total = 0, y0 = y, c, col;
    arena_top += 300;
    nr = collect_rows(n, rows, 300);
    if (!nr) { arena_top = top; return flow_children(n, x, y, w); }   /* niente righe: una cella implicita */
    ncols = table_cols(n, w, colw);
    for (i = 0; i < ncols; i++) total += colw[i];
    if (ncols && total > 0 && total != w) {
        int used = 0;
        for (i = 0; i < ncols; i++) { colw[i] = (int)((long long)colw[i] * w / total); used += colw[i]; }
        colw[ncols - 1] += w - used;
    } else if (ncols && total == 0)
        for (i = 0; i < ncols; i++) colw[i] = w / ncols;
    for (i = 0; i < nr; i++) {
        Style *rs = &N[rows[i]].st;
        int rect = -1, H = 0, cx = x, nb = 0, bgs[MAXC], hs[MAXC];
        if (rs->bg != NOCOLOR) {
            rect = D->count < MAX_ITEMS ? D->count : -1;
            { Item *it = add_item(I_RECT); it->x = x; it->y = y; it->w = w; it->color = rs->bg; it->color2 = NOCOLOR; it->color3 = cur_under; }
        }
        col = 0;
        for (c = N[rows[i]].first; c; c = N[c].next) {
            int span, cwid = 0, k, h, bg, s_lx = fl_lx, s_lb = fl_lb, s_rx = fl_rx, s_rb = fl_rb;
            if (N[c].kind != K_ELEM || gone(&N[c].st)) continue;
            span = N[c].span > 1 ? N[c].span : 1;
            for (k = col; k < col + span && k < ncols; k++) cwid += colw[k];
            fl_lx = fl_lb = fl_rx = fl_rb = 0;
            h = layout_block(c, cx, y, cwid, cwid, &bg);
            fl_lx = s_lx; fl_lb = s_lb; fl_rx = s_rx; fl_rb = s_rb;
            H = imax(H, h);
            if (nb < MAXC) { bgs[nb] = bg; hs[nb++] = h; }
            cx += cwid;
            col += span;
        }
        for (c = 0; c < nb; c++)
            if (bgs[c] >= 0) D->items[bgs[c]].h = H;
        (void)hs;
        if (rect >= 0) D->items[rect].h = H;
        y += H;
    }
    arena_top = top;
    return y - y0;
}

/* ---------- blocchi ---------- */

static int set(Len l) { return l.k == 1 || l.k == 2 || l.k == 4; }

/* mette un elemento assoluto nel riquadro (cx, cy, cw, ch) del suo contenitore; sx, sy: dove sarebbe stato nel flusso */
static void rev_items(int a, int b)
{
    while (a < --b) { Item t = D->items[a]; D->items[a] = D->items[b]; D->items[b] = t; a++; }
}
static void place_abs(int c, int sx, int sy, int cx, int cy, int cw, int ch, int under)
{
    Style *st = &N[c].st;
    int hasT = set(st->inset[0]), hasR = set(st->inset[1]), hasB = set(st->inset[2]), hasL = set(st->inset[3]);
    int T = hasT ? len_px(st->inset[0], ch) : 0, R = hasR ? len_px(st->inset[1], cw) : 0;
    int B = hasB ? len_px(st->inset[2], ch) : 0, L = hasL ? len_px(st->inset[3], cw) : 0;
    int ow, xx, yy, i0, h, save_mb = last_mb;
    int extra = st->padding[1] + st->padding[3] + st->border[1] + st->border[3];
    if (st->clipz || st->zneg) return;                              /* solo per lettori di schermo, o dietro al contenuto */
    if ((hasL && L < -500) || (hasT && T < -500) || (hasR && R < -500 && !hasL)) return;   /* spostato fuori dallo schermo */
    if ((st->width.k == 1 && st->width.v <= 1) || (st->height.k == 1 && st->height.v <= 1 && !N[c].first)) return;
    if (set(st->width)) {
        ow = len_px(st->width, cw) + (st->bsize ? 0 : extra) + st->margin[1] + st->margin[3];
    } else if (hasL && hasR) ow = cw - L - R;
    else {
        int room = cw - (hasL ? L : 0) - (hasR ? R : 0);
        ow = outer_mc(c, room > 0 ? room : cw);
        if (room > 0 && ow > room) ow = room;
    }
    if (ow < 0) ow = 0;
    if (hasL && hasR && set(st->width) && st->mauto_l && st->mauto_r) xx = cx + L + (cw - L - R - ow) / 2;
    else if (hasL) xx = cx + L;
    else if (hasR) xx = cx + cw - R - ow;
    else xx = sx;
    yy = hasT ? cy + T : sy;
    i0 = D->count;
    h = layout_block(c, xx, yy, ow, ow, 0);
    if (!hasT && hasB) shift_items(i0, D->count, cy + ch - B - h - yy);
    /* sfondi e velature grandi quanto il contenitore: in Chrome il contenuto posizionato ci sta sopra.
       Qui si disegnano prima del resto del contenitore, cosi' non coprono il testo. */
    if (under >= 0 && under < i0 && D->count > i0 && (long long)ow * h * 10 >= (long long)cw * ch * 6 && cw > 0 && ch > 0) {
        int i1 = D->count;
        rev_items(under, i0);
        rev_items(i0, i1);
        rev_items(under, i1);
    }
    last_mb = save_mb;
}

static int layout_block(int n, int x, int y, int w, int ow, int *bgi_out)
{
    Node *nd = &N[n];
    Style *st = &nd->st;
    int ml = st->margin[3], mr = st->margin[1];
    int pt = st->padding[0], pr = st->padding[1], pb = st->padding[2], pl = st->padding[3];
    int bt = st->border[0], br = st->border[1], bb = st->border[2], bl = st->border[3];
    int extra = pl + pr + bl + br, aw, bw, cw, bx, rect = -1, inner_x, inner_y, h, total, trail = 0, d = st->display;
    int save_link = cur_link, save_node = cur_node, abs0 = abs_n, i_start = D->count;
    u32 save_under = cur_under;

    cur_node = n;
    if (nd->link) cur_link = nd->link;
    aw = (ow != -1 ? ow : w) - ml - mr;              /* -1: larghezza libera; altri valori (anche negativi) sono la larghezza esterna */
    if (aw < 0) aw = 0;
    if (ow != -1) bw = aw;
    else {
        if (st->width.k == 1 || st->width.k == 2 || st->width.k == 4) {
            bw = len_px(st->width, w);
            if (!st->bsize) bw += extra;
        } else if (nd->tag == T_IMG) { int iw, ih; image_size(n, aw, &iw, &ih); bw = iw + extra; }
        else if (d == D_TABLE) { int m = outer_mc(n, w) - ml - mr; bw = m < aw ? m : aw; }
        else bw = aw;
        if (st->maxw.k == 1 || st->maxw.k == 2 || st->maxw.k == 4) {
            int m = len_px(st->maxw, w);
            if (!st->bsize) m += extra;
            if (bw > m) bw = m;
        }
        if (st->minw.k == 1 || st->minw.k == 2 || st->minw.k == 4) {
            int m = len_px(st->minw, w);
            if (!st->bsize) m += extra;
            if (bw < m) bw = m;
        }
        if (bw < aw) {
            if (st->mauto_l && st->mauto_r) ml += (aw - bw) / 2;
            else if (st->mauto_l) ml += aw - bw;
            else if (!st->mauto_r && nd->parent && N[nd->parent].st.align == AL_WCENTER) ml += (aw - bw) / 2;   /* dentro <center> */
        }
    }
    if (bw < extra) bw = extra;
    bx = x + ml;
    cw = bw - extra;

    if (st->maskd) st->bg = NOCOLOR;                    /* icone fatte con maschere: senza immagine restano vuote */
    if (st->bg != NOCOLOR || bt || br || bb || bl) {
        Item *it;
        rect = D->count < MAX_ITEMS ? D->count : -1;
        it = add_item(I_RECT);
        it->x = bx;
        it->y = y;
        it->w = bw;
        it->color = st->bg;
        it->color2 = st->bcolor == UNSETCOLOR ? st->color : st->bcolor;
        it->color3 = cur_under;
        it->radius = (u8)(st->radius > 255 ? 255 : st->radius);
        it->bw[0] = (u8)bt; it->bw[1] = (u8)br; it->bw[2] = (u8)bb; it->bw[3] = (u8)bl;
        it->link = (u16)cur_link;
    }
    if (st->bg != NOCOLOR) cur_under = st->bg;
    inner_x = bx + bl + pl;
    inner_y = y + bt + pt;

    if (nd->tag == T_IMG) {
        int iw, ih;
        Item *it;
        image_size(n, aw > 0 ? aw : w, &iw, &ih);
        it = add_item(I_IMAGE);
        it->x = inner_x;
        it->y = inner_y;
        it->w = iw;
        it->h = ih;
        it->aux = nd->img;
        it->link = (u16)cur_link;
        h = ih;
    } else {
        if (d == D_LI && !st->nolist) {                 /* puntino o numero */
            char mk[16];
            int font = font_of(st), mw, lh = lh_of(st, font);
            Item *it;
            if (nd->parent && N[nd->parent].tag == T_OL) {
                int k = 1, s;
                for (s = N[nd->parent].first; s && s != n; s = N[s].next) if (N[s].tag == T_LI) k++;
                str_num(mk, k, 1);
                str_copy(mk + str_len(mk), ".", 2);
            } else { mk[0] = '\267'; mk[1] = 0; }
            mw = word_w(mk, str_len(mk), font);
            it = add_item(I_TEXT);
            it->x = inner_x - mw - 6;
            it->y = inner_y;
            it->w = mw;
            it->h = lh;
            it->font = (u8)font;
            it->color = readable(st->color, cur_under);
            it->text = pool_text(mk, str_len(mk));
        }
        if (d == D_FLEX || d == D_IFLEX || d == D_GRID || d == D_IGRID || d == D_ROW) h = layout_flex(n, inner_x, inner_y, cw);
        else if (d == D_TABLE) h = layout_table(n, inner_x, inner_y, cw);
        else {
            flow_trail = 0;
            h = flow_children(n, inner_x, inner_y, cw);
            trail = flow_trail;
        }
        if (nd->tag == T_INPUT && st->height.k != 1) {        /* casella vuota: alta una riga, come nei browser */
            int lh = lh_of(st, font_of(st));
            if (h < lh) h = lh;
        }
    }
    total = bt + pt + h + pb + bb;
    if (st->height.k == 1) {
        int hh = st->height.v + (st->bsize ? 0 : pt + pb + bt + bb);
        if (total < hh) total = hh;
    }
    if (st->minh.k == 1) {
        int hh = st->minh.v + (st->bsize ? 0 : pt + pb + bt + bb);
        if (total < hh) total = hh;
    }
    if (rect >= 0) D->items[rect].h = total;
    if ((st->pos == 1 || st->pos == 2 || st->pos == 4 || n == 1) && abs_n > abs0) {   /* contenitore posizionato: tocca ai suoi assoluti */
        int k, j, cnt = abs_n;
        for (k = abs0; k < cnt; k++) {
            for (j = abs0; j < k && abs_node[j] != abs_node[k]; j++) ;
            if (j < k || D->count >= MAX_ITEMS - 64) continue;
            place_abs(abs_node[k], abs_sx[k], abs_sy[k], bx + bl, y + bt, bw - bl - br, total - bt - bb, i_start + (rect >= 0));
        }
        abs_n = abs0;
    }
    if (st->pos == 1) {                                 /* relative: si sposta senza toccare gli altri */
        int dx = set(st->inset[3]) ? len_px(st->inset[3], w) : set(st->inset[1]) ? -len_px(st->inset[1], w) : 0;
        int dy = set(st->inset[0]) ? len_px(st->inset[0], 0) : set(st->inset[2]) ? -len_px(st->inset[2], 0) : 0;
        int i;
        if (dx > -2000 && dx < 2000 && dy > -2000 && dy < 2000 && (dx || dy))
            for (i = i_start; i < D->count; i++) { D->items[i].x += dx; D->items[i].y += dy; }
    }
    cur_under = save_under;
    cur_link = save_link;
    cur_node = save_node;
    last_mb = st->margin[2];
    if (!pb && !bb && trail > last_mb) last_mb = trail;
    if (bgi_out) *bgi_out = rect;
    return total;
}

void layout_root(Doc *d, int width)
{
    D = d;
    if (!d->items) d->items = kmalloc((u64)MAX_ITEMS * sizeof(Item));
    if (!d->text) d->text = kmalloc(TEXT_POOL);
    if (!d->items || !d->text) return;
    d->count = 0;
    d->text_len = 1;
    d->text[0] = 0;
    d->layout_w = width;
    fl_lx = fl_lb = fl_rx = fl_rb = 0;
    fl_placed = 0;
    cur_link = 0;
    arena_top = 0;
    deco_n = 0;
    abs_n = 0;
    cur_under = d->page_bg;
    d->height = layout_block(1, 0, 0, width, -1, 0);
}
