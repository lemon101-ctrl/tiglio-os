/* Editor di testo comune a Tiglio Note e Tiglio Code: cursore, selezione,
   annulla, a capo automatico, numeri di riga e colori della sintassi.
   SPDX-License-Identifier: MIT */
#include "tiglio.h"

#define UNDO_MAX_BYTES (512 * 1024)

static int is_cont(char c) { return ((u8)c & 0xC0) == 0x80; }

static int grow(Editor *e, int need)
{
    char *d;
    int cap;
    if (need + 1 <= e->cap) return 1;
    if (need > FS_MAX) return 0;
    cap = e->cap ? e->cap : 4096;
    while (cap < need + 1) cap *= 2;
    if (cap > FS_MAX + 1) cap = FS_MAX + 1;
    d = kmalloc((u64)cap);
    if (!d) return 0;
    if (e->buf) { memcpy(d, e->buf, (u64)e->len); kfree(e->buf); }
    e->buf = d;
    e->cap = cap;
    e->buf[e->len] = 0;
    return 1;
}

static void clear_undo(Editor *e)
{
    int i;
    for (i = 0; i < e->undo_count; i++) if (e->undo[i].text) kfree(e->undo[i].text);
    e->undo_count = 0;
    e->group = 0;
}

void ed_init(Editor *e, int wrap)
{
    if (e->buf) kfree(e->buf);
    clear_undo(e);
    memset(e, 0, sizeof(*e));
    e->wrap = wrap;
    e->anchor = -1;
    e->want_col = -1;
    grow(e, 0);
}

void ed_set_text(Editor *e, const char *text, int len)
{
    clear_undo(e);
    e->len = 0;
    if (len < 0) len = 0;
    if (!grow(e, len)) len = 0;
    memcpy(e->buf, text, (u64)len);
    e->len = len;
    e->buf[len] = 0;
    e->cur = 0;
    e->anchor = -1;
    e->top = e->left = 0;
    e->dirty = 0;
    e->want_col = -1;
}

int ed_load(Editor *e, const char *path)
{
    File *f = fs_find(path);
    if (!f || f->dir) return 0;
    ed_set_text(e, f->data, f->len);
    str_copy(e->path, path, FS_NAME);
    return 1;
}

int ed_save(Editor *e, const char *path)
{
    if (path && path != e->path) str_copy(e->path, path, FS_NAME);
    if (!e->path[0] || !fs_save_file(e->path, e->buf, e->len)) return 0;
    e->dirty = 0;
    return 1;
}

/* ---------- annulla ---------- */

static void snapshot(Editor *e)
{
    char *copy;
    if (e->group || e->len > UNDO_MAX_BYTES) return;
    copy = kmalloc((u64)e->len + 1);
    if (!copy) return;
    memcpy(copy, e->buf, (u64)e->len);
    if (e->undo_count == ED_UNDO) {
        kfree(e->undo[0].text);
        memmove(&e->undo[0], &e->undo[1], sizeof(e->undo[0]) * (ED_UNDO - 1));
        e->undo_count--;
    }
    e->undo[e->undo_count].text = copy;
    e->undo[e->undo_count].len = e->len;
    e->undo[e->undo_count].cur = e->cur;
    e->undo_count++;
    e->group = 1;
}

static void undo(Editor *e)
{
    UndoStep *u;
    if (!e->undo_count) return;
    u = &e->undo[--e->undo_count];
    if (grow(e, u->len)) {
        memcpy(e->buf, u->text, (u64)u->len);
        e->len = u->len;
        e->buf[e->len] = 0;
        e->cur = u->cur > e->len ? e->len : u->cur;
    }
    kfree(u->text);
    u->text = 0;
    e->anchor = -1;
    e->group = 0;
    e->dirty = 1;
}

/* ---------- modifiche ---------- */

int ed_has_selection(Editor *e) { return e->anchor >= 0 && e->anchor != e->cur; }

static void sel_range(Editor *e, int *a, int *b)
{
    *a = e->anchor < e->cur ? e->anchor : e->cur;
    *b = e->anchor < e->cur ? e->cur : e->anchor;
}

static void remove_range(Editor *e, int a, int b)
{
    if (a < 0) a = 0;
    if (b > e->len) b = e->len;
    if (b <= a) return;
    memmove(e->buf + a, e->buf + b, (u64)(e->len - b));
    e->len -= b - a;
    e->buf[e->len] = 0;
    e->cur = a;
    e->dirty = 1;
}

static void delete_selection(Editor *e)
{
    int a, b;
    if (!ed_has_selection(e)) { e->anchor = -1; return; }
    sel_range(e, &a, &b);
    remove_range(e, a, b);
    e->anchor = -1;
}

void ed_insert(Editor *e, const char *s, int n)
{
    snapshot(e);
    delete_selection(e);
    if (n <= 0 || !grow(e, e->len + n)) return;
    memmove(e->buf + e->cur + n, e->buf + e->cur, (u64)(e->len - e->cur));
    memcpy(e->buf + e->cur, s, (u64)n);
    e->len += n;
    e->cur += n;
    e->buf[e->len] = 0;
    e->dirty = 1;
}

void ed_replace_word(Editor *e, int start, const char *s)
{
    snapshot(e);
    e->anchor = -1;
    remove_range(e, start, e->cur);
    e->group = 1;
    ed_insert(e, s, str_len(s));
    e->group = 0;
}

int ed_copy(Editor *e, char *out, int max)
{
    int a, b, n;
    if (!ed_has_selection(e)) { a = 0; b = e->len; }    /* niente selezione: tutto */
    else sel_range(e, &a, &b);
    n = b - a < max - 1 ? b - a : max - 1;
    memcpy(out, e->buf + a, (u64)n);
    out[n] = 0;
    return n;
}

void ed_cut(Editor *e)
{
    snapshot(e);
    if (!ed_has_selection(e)) { e->anchor = 0; e->cur = e->len; }
    delete_selection(e);
    e->group = 0;
}

/* ---------- righe a schermo ---------- */

/* Una riga a schermo che parte da pos: end = dove finisce il testo mostrato,
   ritorna dove parte la riga dopo (o len + 1 alla fine). */
static int next_row(Editor *e, int pos, int cols, int *end)
{
    int i = pos, col = 0, space = -1;
    if (pos > e->len) { *end = e->len; return e->len + 1; }
    while (i < e->len && e->buf[i] != '\n') {
        if (!is_cont(e->buf[i])) {
            if (e->wrap && col >= cols) {
                if (space > pos) { *end = space; return space + 1; }
                *end = i;
                return i;
            }
            col += e->buf[i] == '\t' ? 4 - col % 4 : 1;
        }
        if (e->buf[i] == ' ') space = i;
        i++;
    }
    *end = i;
    return i + 1;
}

static int cols_of(Editor *e) { return e->cols > 4 ? e->cols : 80; }

/* riga a schermo e colonna del punto pos */
static void row_col(Editor *e, int pos, int *row, int *col)
{
    int p = 0, r = 0, end, next, i, c = 0;
    for (;;) {
        next = next_row(e, p, cols_of(e), &end);
        if (pos <= end || next > e->len) break;
        if (pos < next) break;                         /* sullo spazio dove va a capo */
        p = next;
        r++;
    }
    for (i = p; i < pos && i < e->len; i++)
        if (!is_cont(e->buf[i])) c += e->buf[i] == '\t' ? 4 - c % 4 : 1;
    *row = r;
    *col = c;
}

/* punto alla riga a schermo row, colonna col */
static int pos_at(Editor *e, int row, int col)
{
    int p = 0, end, next, c = 0, i;
    while (row > 0) {
        next = next_row(e, p, cols_of(e), &end);
        if (next > e->len) break;
        p = next;
        row--;
    }
    next_row(e, p, cols_of(e), &end);
    for (i = p; i < end; ) {
        int w = e->buf[i] == '\t' ? 4 - c % 4 : 1, j = i + 1;
        if (c + w > col || (c + w == col + 1 && w > 1 && col - c < w / 2)) break;
        c += w;
        while (j < end && is_cont(e->buf[j])) j++;
        i = j;
        if (c >= col) break;
    }
    return i;
}

static int total_rows(Editor *e)
{
    int p = 0, r = 0, end;
    for (;;) {
        int next = next_row(e, p, cols_of(e), &end);
        r++;
        if (next > e->len) return r;
        p = next;
    }
}

void ed_line_col(Editor *e, int *line, int *col)
{
    int i, l = 1, c = 1;
    for (i = 0; i < e->cur && i < e->len; i++) {
        if (e->buf[i] == '\n') { l++; c = 1; }
        else if (!is_cont(e->buf[i])) c++;
    }
    *line = l;
    *col = c;
}

int ed_lines(Editor *e)
{
    int i, n = 1;
    for (i = 0; i < e->len; i++) if (e->buf[i] == '\n') n++;
    return n;
}

/* inizio della parola prima del cursore (lettere, cifre, _ e .) */
int ed_word_start(Editor *e)
{
    int i = e->cur;
    while (i > 0) {
        char c = e->buf[i - 1];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '.' || (u8)c >= 0x80)) break;
        i--;
    }
    return i;
}

static void keep_visible(Editor *e)
{
    int row, col;
    row_col(e, e->cur, &row, &col);
    if (row < e->top) e->top = row;
    if (e->rows > 0 && row >= e->top + e->rows) e->top = row - e->rows + 1;
    if (!e->wrap && e->vis_cols > 4) {
        if (col < e->left) e->left = col > 4 ? col - 4 : 0;
        if (col >= e->left + e->vis_cols) e->left = col - e->vis_cols + 8;
    }
}

void ed_scroll(Editor *e, int rows)
{
    int max = total_rows(e) - (e->rows > 2 ? e->rows / 2 : 1);
    e->top += rows;
    if (e->top > max) e->top = max;
    if (e->top < 0) e->top = 0;
}

static int line_start(Editor *e, int pos) { while (pos > 0 && e->buf[pos - 1] != '\n') pos--; return pos; }

/* ---------- tasti ---------- */

int ed_key(Editor *e, int type, char c)
{
    int row, col, moved = 0, before = e->cur, changed = 0;
    if (e->want_col < 0) { row_col(e, e->cur, &row, &col); e->want_col = col; }
    switch (type) {
    case EV_LEFT: case EV_RIGHT: case EV_UP: case EV_DOWN: case EV_HOME: case EV_END: case EV_PGUP: case EV_PGDN:
        if (key_shift && e->anchor < 0) e->anchor = e->cur;
        if (!key_shift && ed_has_selection(e) && (type == EV_LEFT || type == EV_RIGHT)) {
            int a, b;
            sel_range(e, &a, &b);
            e->cur = type == EV_LEFT ? a : b;
            e->anchor = -1;
            e->want_col = -1;
            keep_visible(e);
            return 0;
        }
        if (!key_shift) e->anchor = -1;
        moved = 1;
        break;
    }
    e->group = moved ? 0 : e->group;
    row_col(e, e->cur, &row, &col);
    switch (type) {
    case EV_LEFT:
        if (e->cur > 0) { e->cur--; while (e->cur > 0 && is_cont(e->buf[e->cur])) e->cur--; }
        e->want_col = -1;
        break;
    case EV_RIGHT:
        if (e->cur < e->len) { e->cur++; while (e->cur < e->len && is_cont(e->buf[e->cur])) e->cur++; }
        e->want_col = -1;
        break;
    case EV_UP:   if (row > 0) e->cur = pos_at(e, row - 1, e->want_col); else e->cur = 0; break;
    case EV_DOWN: if (row + 1 < total_rows(e)) e->cur = pos_at(e, row + 1, e->want_col); else e->cur = e->len; break;
    case EV_PGUP: e->cur = pos_at(e, row > e->rows ? row - e->rows : 0, e->want_col); ed_scroll(e, -e->rows); break;
    case EV_PGDN: e->cur = pos_at(e, row + e->rows, e->want_col); ed_scroll(e, e->rows); break;
    case EV_HOME: {
        int ls = pos_at(e, row, 0), first = ls;            /* prima il rientro, poi l'inizio */
        while (first < e->len && (e->buf[first] == ' ' || e->buf[first] == '\t')) first++;
        e->cur = e->cur == first ? ls : first;
        e->want_col = -1;
        break;
    }
    case EV_END: { int end; next_row(e, pos_at(e, row, 0), cols_of(e), &end); e->cur = end; e->want_col = -1; break; }
    case EV_SELALL: e->anchor = 0; e->cur = e->len; e->want_col = -1; break;
    case EV_UNDO: undo(e); changed = 1; e->want_col = -1; break;
    case EV_DEL:
        snapshot(e);
        if (ed_has_selection(e)) delete_selection(e);
        else if (e->cur < e->len) { int j = e->cur + 1; while (j < e->len && is_cont(e->buf[j])) j++; remove_range(e, e->cur, j); }
        changed = 1;
        e->want_col = -1;
        break;
    case EV_TAB:
        ed_insert(e, "    ", 4 - col % 4);
        changed = 1;
        e->want_col = -1;
        break;
    case EV_KEY:
        if (c == '\b') {
            snapshot(e);
            if (ed_has_selection(e)) delete_selection(e);
            else if (e->cur > 0) {
                int j = e->cur - 1, ls = line_start(e, e->cur), k;
                while (j > 0 && is_cont(e->buf[j])) j--;
                for (k = ls; k < e->cur && e->buf[k] == ' '; k++) ;
                if (e->auto_indent && k == e->cur && e->cur > ls)       /* solo spazi prima: torna indietro di un livello */
                    j = e->cur - ((e->cur - ls - 1) % 4 + 1);
                remove_range(e, j, e->cur);
            }
        } else if (c == '\n') {
            char indent[64];
            int ls = line_start(e, e->cur), n = 0;
            e->group = 0;
            indent[n++] = '\n';
            while (e->auto_indent && n < 60 && ls + n - 1 < e->cur && (e->buf[ls + n - 1] == ' ' || e->buf[ls + n - 1] == '\t')) {
                indent[n] = e->buf[ls + n - 1];
                n++;
            }
            if (e->auto_indent && e->indent_after && e->indent_after(e->buf + ls, e->cur - ls) && n < 60) {
                int k;
                for (k = 0; k < 4; k++) indent[n++] = ' ';
            }
            ed_insert(e, indent, n);
            e->group = 0;
        } else {
            if (c == ' ') e->group = 0;
            ed_insert(e, &c, 1);
        }
        changed = 1;
        e->want_col = -1;
        break;
    default:
        return 0;
    }
    if (!moved) e->anchor = ed_has_selection(e) ? e->anchor : -1;
    if (moved && e->cur == before && !key_shift) e->anchor = -1;
    if (e->cur > e->len) e->cur = e->len;
    e->typed = ticks;
    keep_visible(e);
    return changed;
}

/* ---------- mouse ---------- */

void ed_click(Editor *e, int px, int py, int drag)
{
    int row = e->top + (py < 0 ? -1 : py / e->lh), col = (px + e->cw / 2) / (e->cw ? e->cw : 8) + e->left, pos;
    if (row < 0) row = 0;
    pos = pos_at(e, row, col < 0 ? 0 : col);
    if (!drag) { e->anchor = -1; e->cur = pos; e->drag_from = pos; }
    else { e->anchor = e->drag_from; e->cur = pos; if (e->anchor == e->cur) e->anchor = -1; }
    e->want_col = -1;
    e->group = 0;
    if (drag) keep_visible(e);
}

/* ---------- disegno ---------- */

void ed_draw(Editor *e, int x, int y, int w, int h, const EdStyle *st, int focused)
{
    static u32 colors[2048];
    int gutter = st->numbers ? 54 : 0, p = 0, row = 0, end, next, sa = -1, sb = -1;
    int crow, ccol, line_no = 1, line_first = 1;
    e->cw = ui_char_width('m', F_MONO);
    e->lh = st->line_h ? st->line_h : 20;
    e->rows = h / e->lh;
    e->vis_cols = (w - gutter - 16) / e->cw;
    e->cols = e->wrap ? e->vis_cols : 100000;
    e->text_x = x + gutter + 10;
    e->text_y = y + 4;
    if (ed_has_selection(e)) sel_range(e, &sa, &sb);
    gfx_rect(x, y, w, h, st->bg);
    if (gutter) gfx_rect(x, y, gutter, h, st->gutter_bg);
    row_col(e, e->cur, &crow, &ccol);
    gfx_clip(x, y, w, h);
    for (;;) {
        next = next_row(e, p, cols_of(e), &end);
        if (row >= e->top && row < e->top + e->rows + 1) {
            int ry = y + 4 + (row - e->top) * e->lh, i, col = 0, n = end - p;
            if (row == crow && st->line_bg && !ed_has_selection(e)) gfx_rect(x + gutter, ry, w - gutter, e->lh, st->line_bg);
            if (gutter && line_first) {
                char num[12];
                str_num(num, (u64)line_no, 1);
                ui_text(x + gutter - 10 - ui_width(num, F_MONO), ry + (e->lh - 18) / 2, num, row == crow ? st->number_on : st->number, F_MONO);
            }
            if (st->paint && line_first && n < 2048) st->paint(e->buf + p, n, colors);
            for (i = p; i < end; ) {
                int j = i + 1, cx = x + gutter + 10 + (col - e->left) * e->cw, wch = e->buf[i] == '\t' ? 4 - col % 4 : 1;
                while (j < end && is_cont(e->buf[j])) j++;
                if (i >= sa && i < sb && col >= e->left) gfx_rect(cx, ry, wch * e->cw, e->lh, st->sel);
                if (col >= e->left && cx < x + w && e->buf[i] != '\t' && e->buf[i] != ' ') {
                    char one[8];
                    memcpy(one, e->buf + i, (u64)(j - i));
                    one[j - i] = 0;
                    ui_text(cx, ry + (e->lh - 18) / 2, one, st->paint && line_first && n < 2048 ? colors[i - p] : st->ink, F_MONO);
                }
                col += wch;
                i = j;
            }
            if (sa >= 0 && end < sb && end >= sa && next <= e->len)      /* il ritorno a capo selezionato */
                gfx_rect(x + gutter + 10 + (col - e->left) * e->cw, ry, e->cw / 2, e->lh, st->sel);
        }
        if (next > e->len || row >= e->top + e->rows + 1) break;
        if (end < e->len && e->buf[end] == '\n') { line_first = 1; line_no++; }
        else line_first = 0;
        p = next;
        row++;
    }
    {
        int cx = x + gutter + 10 + (ccol - e->left) * e->cw, cy = y + 4 + (crow - e->top) * e->lh;
        e->caret_x = cx;
        e->caret_y = cy;
        if (focused && crow >= e->top && crow < e->top + e->rows && cx >= x + gutter && ((ticks / 50) % 2 == 0 || ticks - e->typed < 60))
            gfx_rect(cx, cy + 1, 2, e->lh - 2, st->caret);
    }
    {   /* barra di scorrimento */
        int total = total_rows(e);
        if (total > e->rows && e->rows > 0) {
            int bh = h * e->rows / total, by = y + (h - bh) * e->top / (total - e->rows > 0 ? total - e->rows : 1);
            if (bh < 24) bh = 24;
            if (by + bh > y + h) by = y + h - bh;
            gfx_round(x + w - 8, by, 5, bh, 2, st->number, 140);
        }
    }
    gfx_clip_off();
}

/* toglie un pezzo di testo (con annullamento) */
void remove_range_pub(Editor *e, int from, int to)
{
    snapshot(e);
    remove_range(e, from, to);
    e->dirty = 1;
}
