/* Impaginazione: blocchi, righe di testo, float, flexbox, griglia e tabelle.
   Produce la lista di elementi da disegnare (Doc.items). SPDX-License-Identifier: MIT */
#include "dom.h"

#define MAX_ITEMS (40000)
#define TEXT_POOL (900 * 1024)
#define ARENA     60000
#define MAXC      24

typedef struct { int x0, w, y, align, prev_mb, open, lx, lw, cx, first, lh, pend, floats; } Flow;

static int fl_lx, fl_lb, fl_rx, fl_rb;          /* float: bordo destro dei sinistri, fondo, bordo sinistro dei destri, fondo */
static int cur_link, last_mb, flow_trail;
static u32 cur_under;
static int arena[ARENA], arena_top;
static Item dummy_item;

static int layout_block(int n, int x, int y, int w, int ow, int *bgi);
static int flow_children(int n, int x0, int y0, int w);
static int layout_flex(int n, int x, int y, int w);
static int layout_table(int n, int x, int y, int w);
static int outer_mc(int c, int cap);
static int mc_children(int n, int cap);
static void walk(Flow *f, int n);

static int gone(const Style *s) { return s->display == D_NONE || s->gone || s->vis; }
static int inline_level(int d) { return d == D_INLINE || d == D_IBLOCK || d == D_IFLEX || d == D_IGRID; }
static int imax(int a, int b) { return a > b ? a : b; }
static int imin(int a, int b) { return a < b ? a : b; }

static int len_px(Len l, int base)
{
    return l.k == 1 ? l.v : l.k == 2 ? (int)((long long)base * l.v / 10000) : 0;
}

static Item *add_item(int type)
{
    Item *it;
    if (D->count >= MAX_ITEMS) { memset(&dummy_item, 0, sizeof(dummy_item)); return &dummy_item; }
    it = &D->items[D->count++];
    memset(it, 0, sizeof(*it));
    it->type = (u8)type;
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

static int word_w(const char *s, int n, int font)
{
    int w = 0;
    while (n--) w += ui_char_width(*s++, font);
    return w;
}

/* ---------- immagini ---------- */

static void image_size(int n, int cap, int *pw, int *ph)
{
    Node *nd = &N[n];
    Style *st = &nd->st;
    Image *im = nd->img >= 0 ? &D->images[nd->img] : 0;
    int loaded = im && im->pixels, nw = loaded ? im->w : 0, nh = loaded ? im->h : 0, w = 0, h = 0, m;
    if (st->width.k == 1 || st->width.k == 2) w = len_px(st->width, cap);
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
            else line += ui_char_width(t[i] == '\t' ? ' ' : t[i], font) * (t[i] == '\t' ? 4 : 1);
        }
        return imax(best, line);
    }
    while (i < len) {
        int j;
        while (i < len && (t[i] == ' ' || t[i] == '\n' || t[i] == '\t' || t[i] == '\r')) i++;
        if (i >= len) break;
        for (j = i; j < len && t[j] != ' ' && t[j] != '\n' && t[j] != '\t' && t[j] != '\r'; j++) ;
        w += (first ? 0 : sw) + word_w(t + i, j - i, font);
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
    int c, sum = 0, k = 0;
    for (c = N[n].first; c; c = N[c].next) {
        if (N[c].kind != K_ELEM || gone(&N[c].st)) continue;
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
        if (st->display == D_INLINE) run += mc_children(c, cap) + st->padding[1] + st->padding[3];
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
    L = f->lh > 0 ? f->lh : 18;
    free = f->lw - f->cx;
    if (free < 0) free = 0;
    shift = f->align == AL_CENTER ? free / 2 : f->align == AL_RIGHT ? free : 0;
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
        put_word(f, s, 100, st, font, lh);
        f->pend = 0;
        s += 100;
        n -= 100;
    }
    if (st->upper) {
        for (i = 0; i < n; i++) buf[i] = s[i] >= 'a' && s[i] <= 'z' ? (char)(s[i] - 32) : s[i];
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
        for (j = i; j < len && t[j] != ' ' && t[j] != '\n' && t[j] != '\t' && t[j] != '\r'; j++) ;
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
    if (ow < 1) ow = 1;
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
}

static void flow_block_child(Flow *f, int c)
{
    Style *st = &N[c].st;
    int mt, gap, h;
    flush_line(f);
    if ((st->clear & 1) && f->y < fl_lb) f->y = fl_lb;
    if ((st->clear & 2) && f->y < fl_rb) f->y = fl_rb;
    mt = st->margin[0];
    gap = f->prev_mb >= 0 && mt >= 0 ? imax(f->prev_mb, mt) : f->prev_mb + mt;
    f->y += gap;
    h = layout_block(c, f->x0, f->y, f->w, -1, 0);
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
        if (gone(st)) continue;
        if (nd->tag == T_BR) { br_line(f, &N[n].st); continue; }
        if (st->flt) {
            if ((st->clear & 1) && f->y < fl_lb) f->y = fl_lb;
            place_float(f, c);
            continue;
        }
        if (st->display == D_INLINE) {
            int save = cur_link;
            if (nd->link) cur_link = nd->link;
            walk(f, c);
            cur_link = save;
        } else if (inline_level(st->display)) put_iblock(f, c);
        else flow_block_child(f, c);
    }
}

static int flow_children(int n, int x0, int y0, int w)
{
    Flow f;
    int s_lx = fl_lx, s_lb = fl_lb, s_rx = fl_rx, s_rb = fl_rb;
    memset(&f, 0, sizeof(f));
    f.x0 = x0;
    f.w = w < 1 ? 1 : w;
    f.y = y0;
    f.align = N[n].st.align;
    walk(&f, n);
    flush_line(&f);
    if (f.floats) {                                     /* il contenitore racchiude i suoi float */
        if (fl_lb > f.y) f.y = fl_lb;
        if (fl_rb > f.y) f.y = fl_rb;
        fl_lx = s_lx; fl_lb = s_lb; fl_rx = s_rx; fl_rb = s_rb;
        f.prev_mb = 0;
    }
    flow_trail = f.prev_mb;
    return f.y - y0;
}

/* ---------- flexbox e griglia ---------- */

static void shift_items(int i0, int i1, int dy)
{
    int i;
    if (!dy) return;
    for (i = i0; i < i1 && i < D->count; i++) D->items[i].y += dy;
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
    for (c = N[n].first; c && nk < 120; c = N[c].next) {
        if (N[c].kind == K_TEXT) {
            int k, text = 0;
            for (k = 0; k < N[c].tlen; k++)
                if (P[N[c].text + k] != ' ' && P[N[c].text + k] != '\n' && P[N[c].text + k] != '\t' && P[N[c].text + k] != '\r') text = 1;
            if (text) { arena_top = top; return flow_children(n, x, y, w); }
            continue;
        }
        if (gone(&N[c].st)) continue;
        kid[nk++] = c;
    }
    if (!nk) { arena_top = top; return 0; }
    if (st->dir == 1 && !grid && st->display != D_ROW) { arena_top = top; return flow_children(n, x, y, w); }

    if (grid) {
        int fixed = 0, frs = 0, rem;
        if (st->gmin) {
            ncols = (w + gap) / (st->gmin + gap);
            if (ncols < 1) ncols = 1;
            if (ncols > 12) ncols = 12;
            for (i = 0; i < ncols; i++) colw[i] = (w - gap * (ncols - 1)) / ncols;
        } else if (st->ncols) {
            ncols = st->ncols;
            for (i = 0; i < ncols; i++) {
                if (st->gcol[i].k == 3) frs += st->gcol[i].v;
                else if (st->gcol[i].k) { colw[i] = len_px(st->gcol[i], w); fixed += colw[i]; }
                else { colw[i] = 0; frs += 100; st->gcol[i].k = 3; st->gcol[i].v = 100; }
            }
            rem = w - fixed - gap * (ncols - 1);
            if (rem < 0) rem = 0;
            for (i = 0; i < ncols; i++)
                if (st->gcol[i].k == 3) colw[i] = frs ? (int)((long long)rem * st->gcol[i].v / frs) : 0;
        } else { ncols = 1; colw[0] = w; }
        for (i = 0; i < nk; ) {
            int row_h = 0, cx = x, k;
            for (k = 0; k < ncols && i < nk; k++, i++) {
                Style *cs = &N[kid[i]].st;
                int s_lx = fl_lx, s_lb = fl_lb, s_rx = fl_rx, s_rb = fl_rb, h, b;
                fl_lx = fl_lb = fl_rx = fl_rb = 0;
                h = layout_block(kid[i], cx, y + cs->margin[0], w, colw[k], &b);
                fl_lx = s_lx; fl_lb = s_lb; fl_rx = s_rx; fl_rb = s_rb;
                ow[i] = h + cs->margin[0] + cs->margin[2];
                bgi[i] = b;
                row_h = imax(row_h, ow[i]);
                cx += colw[k] + gap;
            }
            for (k = i - 1; k >= 0 && k >= i - ncols; k--)
                if (bgi[k] >= 0 && N[kid[k]].st.height.k == 0 && st->items == 0)
                    D->items[bgi[k]].h = row_h - N[kid[k]].st.margin[0] - N[kid[k]].st.margin[2];
            y += row_h + rgap;
        }
        arena_top = top;
        return imax(0, y - rgap - y0);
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

static int layout_block(int n, int x, int y, int w, int ow, int *bgi_out)
{
    Node *nd = &N[n];
    Style *st = &nd->st;
    int ml = st->margin[3], mr = st->margin[1];
    int pt = st->padding[0], pr = st->padding[1], pb = st->padding[2], pl = st->padding[3];
    int bt = st->border[0], br = st->border[1], bb = st->border[2], bl = st->border[3];
    int extra = pl + pr + bl + br, aw, bw, cw, bx, rect = -1, inner_x, inner_y, h, total, trail = 0, d = st->display;
    int save_link = cur_link;
    u32 save_under = cur_under;

    if (nd->link) cur_link = nd->link;
    aw = (ow >= 0 ? ow : w) - ml - mr;
    if (aw < 0) aw = 0;
    if (ow >= 0) bw = aw;
    else {
        if (st->width.k == 1 || st->width.k == 2) {
            bw = len_px(st->width, w);
            if (!st->bsize) bw += extra;
        } else if (nd->tag == T_IMG) { int iw, ih; image_size(n, aw, &iw, &ih); bw = iw + extra; }
        else if (d == D_TABLE) { int m = outer_mc(n, w) - ml - mr; bw = m < aw ? m : aw; }
        else bw = aw;
        if (st->maxw.k == 1 || st->maxw.k == 2) {
            int m = len_px(st->maxw, w);
            if (!st->bsize) m += extra;
            if (bw > m) bw = m;
        }
        if (st->minw.k == 1 || st->minw.k == 2) {
            int m = len_px(st->minw, w);
            if (!st->bsize) m += extra;
            if (bw < m) bw = m;
        }
        if (bw < aw) {
            if (st->mauto_l && st->mauto_r) ml += (aw - bw) / 2;
            else if (st->mauto_l) ml += aw - bw;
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
    cur_under = save_under;
    cur_link = save_link;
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
    cur_link = 0;
    arena_top = 0;
    cur_under = d->page_bg;
    d->height = layout_block(1, 0, 0, width, -1, 0);
}
