/* HTML e un sottoinsieme di CSS -> righe con colori, sfondi, grassetto,
   centratura e immagini. Selettori semplici (tag, .classe, #id); niente
   colonne, flex o JavaScript. SPDX-License-Identifier: MIT */
#include "page.h"

#define MAX_RULES 600
#define DEPTH     96
#define NONE      0xff000000u       /* colore non indicato */

typedef struct { u32 color, bg; signed char bold, center, hidden, big; } Style;
typedef struct { char sel[28]; Style style; } Rule;
typedef struct { char tag[12]; Style style; } Open;

static Rule rules[MAX_RULES];
static int rule_count;

static char lower(char c) { return c >= 'A' && c <= 'Z' ? (char)(c + 32) : c; }

int url_starts(const char *s, const char *prefix)
{
    while (*prefix)
        if (lower(*s++) != *prefix++) return 0;
    return 1;
}

#define starts url_starts

static void append(char *dst, const char *src, int max)
{
    int n = str_len(dst);
    str_copy(dst + n, src, max - n);
}

/* href, anche relativo, -> indirizzo completo rispetto a base. */
void url_absolute(char *to, const char *base, const char *href)
{
    int i, host_end, cut;
    if (starts(href, "http://") || starts(href, "https://")) { str_copy(to, href, URL_MAX); return; }
    if (href[0] == '/' && href[1] == '/') {
        str_copy(to, starts(base, "https:") ? "https:" : "http:", URL_MAX);
        append(to, href, URL_MAX);
        return;
    }
    for (host_end = 0, i = 0; base[host_end]; host_end++)
        if (base[host_end] == '/' && ++i == 3) break;
    if (href[0] == '/') cut = host_end;
    else {
        int end = 0;
        while (base[end] && base[end] != '?') end++;
        if (href[0] == '?') cut = end;
        else {
            for (cut = end; cut > host_end && base[cut - 1] != '/'; cut--) ;
        }
    }
    for (i = 0; i < cut && i < URL_MAX - 2; i++) to[i] = base[i];
    to[i] = 0;
    if ((href[0] != '/' && href[0] != '?') && (!i || to[i - 1] != '/')) append(to, "/", URL_MAX);
    append(to, href, URL_MAX);
}

/* ---------- CSS ---------- */

static const Style EMPTY = {NONE, NONE, -1, -1, -1, -1};

static int hex(char c)
{
    c = lower(c);
    return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

static u32 css_color(const char *s, const char *end)
{
    static const struct { const char *name; u32 value; } named[] = {
        {"white", 0xffffff}, {"black", 0x000000}, {"red", 0xd32f2f}, {"green", 0x2e7d32}, {"blue", 0x1565c0},
        {"gray", 0x808080}, {"grey", 0x808080}, {"silver", 0xc0c0c0}, {"yellow", 0xfdd835}, {"orange", 0xfb8c00},
        {"purple", 0x6a1b9a}, {"navy", 0x0d1b5e}, {"teal", 0x00796b}, {"maroon", 0x7f1d1d}
    };
    int i, n;
    for (; s < end; s++) {
        if (*s == '#') {
            u32 v = 0;
            for (n = 0; s + 1 + n < end && hex(s[1 + n]) >= 0 && n < 8; n++) v = v * 16 + hex(s[1 + n]);
            if (n == 3) return ((v >> 8) * 17 << 16) | (((v >> 4) & 15) * 17 << 8) | ((v & 15) * 17);
            if (n == 6) return v;
            if (n == 8) return v >> 8;
            return NONE;
        }
        if (starts(s, "rgb")) {
            u32 v[3] = {0, 0, 0};
            while (s < end && *s != '(') s++;
            for (n = 0; n < 3; n++) {
                while (s < end && (*s < '0' || *s > '9')) s++;
                while (s < end && *s >= '0' && *s <= '9') v[n] = v[n] * 10 + *s++ - '0';
                while (s < end && (*s == '.' || (*s >= '0' && *s <= '9'))) s++;
                if (v[n] > 255) v[n] = 255;
            }
            return (v[0] << 16) | (v[1] << 8) | v[2];
        }
    }
    return NONE;
}

static void named_color(const char *s, const char *end, u32 *out)
{
    static const struct { const char *name; u32 value; } named[] = {
        {"white", 0xffffff}, {"black", 0x000000}, {"red", 0xd32f2f}, {"green", 0x2e7d32}, {"blue", 0x1565c0},
        {"gray", 0x808080}, {"grey", 0x808080}, {"silver", 0xc0c0c0}, {"yellow", 0xfdd835}, {"orange", 0xfb8c00},
        {"purple", 0x6a1b9a}, {"navy", 0x0d1b5e}, {"teal", 0x00796b}, {"maroon", 0x7f1d1d}
    };
    u32 c = css_color(s, end);
    int i;
    while (s < end && *s == ' ') s++;
    for (i = 0; c == NONE && i < 14; i++) {
        int n = str_len(named[i].name);
        if (starts(s, named[i].name) && (s + n >= end || s[n] == ' ' || s[n] == ';' || s[n] == '!' || s[n] == '"'))
            c = named[i].value;
    }
    if (c != NONE) *out = c;
}

/* "proprieta: valore; ..." */
static void declarations(const char *s, const char *end, Style *st)
{
    while (s < end) {
        const char *name, *colon, *stop;
        while (s < end && (*s == ' ' || *s == ';' || *s == '\n' || *s == '\r' || *s == '\t')) s++;
        name = s;
        while (s < end && *s != ':' && *s != ';') s++;
        if (s >= end || *s != ':') continue;
        colon = ++s;
        while (s < end && *s != ';') s++;
        stop = s;
        while (colon < stop && *colon == ' ') colon++;
        if (starts(name, "color:")) named_color(colon, stop, &st->color);
        else if (starts(name, "background:") || starts(name, "background-color:")) named_color(colon, stop, &st->bg);
        else if (starts(name, "display:")) st->hidden = (signed char)starts(colon, "none");
        else if (starts(name, "visibility:")) { if (starts(colon, "hidden")) st->hidden = 1; }
        else if (starts(name, "text-align:")) st->center = (signed char)starts(colon, "center");
        else if (starts(name, "font-weight:"))
            st->bold = (signed char)(starts(colon, "bold") || (colon[0] >= '6' && colon[0] <= '9' && colon[1] == '0'));
        else if (starts(name, "font-size:")) {
            int v = 0;
            const char *p = colon;
            while (p < stop && *p >= '0' && *p <= '9') v = v * 10 + *p++ - '0';
            if (starts(p, "px")) st->big = (signed char)(v >= 20);
        }
    }
}

void css_reset(void) { rule_count = 0; }

static void add_rule(const char *sel, const char *sel_end, const Style *st)
{
    int i, n = 0;
    char name[28];
    while (sel < sel_end && (*sel == ' ' || *sel == '\n' || *sel == '\r' || *sel == '\t')) sel++;
    while (sel_end > sel && (sel_end[-1] == ' ' || sel_end[-1] == '\n' || sel_end[-1] == '\r' || sel_end[-1] == '\t')) sel_end--;
    for (; sel < sel_end; sel++) {
        char c = lower(*sel);
        if (c == ' ' || c == '>' || c == ':' || c == '[' || c == '+' || c == '~' || c == '*') return;
        if ((c == '.' || c == '#') && n) return;                /* solo selettori semplici */
        if (n >= 27) return;
        name[n++] = c;
    }
    name[n] = 0;
    if (!n || name[0] == '@') return;
    for (i = 0; i < rule_count && !str_eq(rules[i].sel, name); i++) ;
    if (i == MAX_RULES) return;
    if (i == rule_count) {
        str_copy(rules[i].sel, name, 28);
        rules[i].style = EMPTY;
        rule_count++;
    }
    if (st->color != NONE) rules[i].style.color = st->color;
    if (st->bg != NONE) rules[i].style.bg = st->bg;
    if (st->bold >= 0) rules[i].style.bold = st->bold;
    if (st->center >= 0) rules[i].style.center = st->center;
    if (st->hidden >= 0) rules[i].style.hidden = st->hidden;
    if (st->big >= 0) rules[i].style.big = st->big;
}

void css_add(const char *p, int len)
{
    const char *end = p + len;
    while (p < end) {
        const char *sel = p, *body, *comma;
        Style st = EMPTY;
        int depth = 1;
        while (p < end && *p != '{' && *p != ';' && *p != '<') p++;
        if (p >= end || *p == '<') break;
        if (*p == ';') { p++; continue; }
        body = ++p;
        while (p < end && depth) {
            if (*p == '{') depth++;
            else if (*p == '}') depth--;
            p++;
        }
        for (comma = sel; comma < body - 1 && *comma != '@'; comma++) ;
        if (comma < body - 1) continue;                         /* @media e simili: si saltano */
        while (sel + 1 < body && sel[0] == '/' && sel[1] == '*') {  /* commenti in testa */
            for (sel += 2; sel + 1 < body && !(sel[0] == '*' && sel[1] == '/'); sel++) ;
            sel += 2;
            while (sel < body && (*sel == ' ' || *sel == '\n' || *sel == '\r')) sel++;
        }
        declarations(body, p - 1, &st);
        for (comma = sel; comma < body - 1; comma++)
            if (*comma == ',') { add_rule(sel, comma, &st); sel = comma + 1; }
        add_rule(sel, body - 1, &st);
    }
}

/* ---------- attributi ---------- */

/* Copia il valore dell'attributo "name" del tag [tag, end). */
static int attribute(const char *tag, const char *end, const char *name, char *out, int max)
{
    int n = str_len(name), i = 0;
    const char *p = tag;
    out[0] = 0;
    while (p < end && *p != ' ' && *p != '\n') p++;
    while (p < end) {
        const char *key;
        char quote = 0;
        int match;
        while (p < end && (*p == ' ' || *p == '\n' || *p == '\r' || *p == '\t' || *p == '/')) p++;
        key = p;
        while (p < end && *p != '=' && *p != ' ' && *p != '\n') p++;
        match = p - key == n && starts(key, name);
        if (p >= end || *p != '=') continue;
        p++;
        if (*p == '"' || *p == '\'') quote = *p++;
        while (p < end && (quote ? *p != quote : *p != ' ' && *p != '\n')) {
            if (match && i < max - 1) {
                if (starts(p, "&amp;")) { out[i++] = '&'; p += 5; continue; }
                out[i++] = *p;
            }
            p++;
        }
        if (match) { out[i] = 0; return 1; }
        if (quote && p < end) p++;
    }
    return 0;
}

static const char *tag_end(const char *p)
{
    while (*p && *p != '>') {                   /* un ">" tra virgolette non chiude il tag */
        if (*p == '=' && (p[1] == '"' || p[1] == '\'')) {
            char quote = p[1];
            for (p += 2; *p && *p != quote; p++) ;
            if (!*p) break;
        }
        p++;
    }
    return p;
}

static int tag_is(const char *tag, const char *name)
{
    int n = str_len(name);
    char c;
    if (!starts(tag, name)) return 0;
    c = tag[n];
    return c == ' ' || c == '>' || c == '/' || c == '\n' || c == '\r' || c == '\t' || c == 0;
}

static int in_list(const char *word, const char *list)     /* " a b c " */
{
    int n = str_len(word);
    for (; *list; list++)
        if (*list == ' ') {
            int i = 0;
            while (i < n && list[1 + i] == word[i]) i++;
            if (i == n && list[1 + n] == ' ') return 1;
        }
    return 0;
}

int html_stylesheets(const char *p, const char *base, char urls[][URL_MAX], int max)
{
    int n = 0;
    for (; *p && n < max; p++)
        if (*p == '<' && tag_is(p + 1, "link")) {
            const char *end = tag_end(p + 1);
            char rel[32], href[URL_MAX], media[32];
            attribute(p + 1, end, "rel", rel, sizeof(rel));
            attribute(p + 1, end, "media", media, sizeof(media));
            if (starts(rel, "stylesheet") && !starts(media, "print") && attribute(p + 1, end, "href", href, URL_MAX) && href[0])
                url_absolute(urls[n++], base, href);
        }
    return n;
}

/* ---------- impaginazione ---------- */

static Doc *doc;
static Open open[DEPTH];
static int depth, column, width, link_now;

static Line *now(void) { return &doc->line[doc->count]; }

static int font_of(const Line *l, int i) { return l->flags & L_TITLE ? F_TITLE : l->attr[i] & A_BOLD ? F_BOLD : F_BODY; }

void doc_clear(Doc *d)
{
    int i;
    for (i = 0; i < d->image_count; i++) kfree(d->images[i].pixels);
    memset(d, 0, sizeof(*d));
    d->page_bg = 0xffffff;
    d->text_color = 0x2d333b;
}

static Style computed(void)
{
    Style s = EMPTY;
    int i;
    for (i = 0; i < depth; i++) {
        const Style *t = &open[i].style;
        if (t->color != NONE) s.color = t->color;
        if (t->bg != NONE) s.bg = t->bg;
        if (t->bold >= 0) s.bold = t->bold;
        if (t->center >= 0) s.center = t->center;
        if (t->big >= 0) s.big = t->big;
        if (t->hidden == 1) s.hidden = 1;
    }
    return s;
}

static void new_line(void)
{
    if (doc->count < MAX_LINES - 1) doc->count++;
    column = width = 0;
    memset(now(), 0, sizeof(Line));
}

static void break_line(void) { if (column || now()->flags & L_IMAGE) new_line(); }

static void wrap(void)
{
    Line *from = now();
    int at = column - 1, n, i;
    u8 flags = from->flags;
    u32 bg = from->bg;
    while (at > 0 && from->text[at] != ' ') at--;
    n = at > 0 ? column - at - 1 : 0;
    new_line();
    now()->flags = flags;
    now()->bg = bg;
    if (!n || now() == from) return;
    for (i = 0; i < n; i++) {
        now()->text[i] = from->text[at + 1 + i];
        now()->link[i] = from->link[at + 1 + i];
        now()->color[i] = from->color[at + 1 + i];
        now()->attr[i] = from->attr[at + 1 + i];
        width += ui_char_width(now()->text[i], font_of(now(), i));
    }
    column = n;
    from->text[at] = 0;
}

static int color_index(u32 c)
{
    int i;
    if (c == NONE) return 0;
    for (i = 1; i <= doc->color_count; i++)
        if (doc->colors[i] == c) return i;
    if (doc->color_count == 255) return 0;
    doc->colors[++doc->color_count] = c;
    return doc->color_count;
}

static void put(char c)
{
    Style s = computed();
    Line *l;
    int font;
    if (s.hidden == 1) return;
    if (c == ' ' && (!column || now()->text[column - 1] == ' ')) return;
    if (now()->flags & L_IMAGE) new_line();
    font = s.big == 1 ? F_TITLE : s.bold == 1 ? F_BOLD : F_BODY;
    if (column == LINE_MAX || width + ui_char_width(c, font) > TEXT_W - 24) wrap();
    if (c == ' ' && !column) return;
    l = now();
    if (!column) {
        l->flags = (u8)((s.big == 1 ? L_TITLE : 0) | (s.center == 1 ? L_CENTER : 0));
        l->bg = s.bg == NONE || s.bg == doc->page_bg ? 0 : s.bg | 0x01000000;
    }
    l->link[column] = (u8)link_now;
    l->color[column] = (u8)color_index(s.color);
    l->attr[column] = s.bold == 1 ? A_BOLD : 0;
    width += ui_char_width(c, font_of(l, column));
    l->text[column++] = c;
    l->text[column] = 0;
}

/* Legge un'entita' o un carattere UTF-8 e ritorna un carattere Latin-1. */
static char decode(const char **p)
{
    const unsigned char *s = (const unsigned char *)*p;
    static const struct { const char *name; char value; } entity[] = {
        {"&amp;", '&'}, {"&lt;", '<'}, {"&gt;", '>'}, {"&quot;", '"'}, {"&nbsp;", ' '}, {"&apos;", '\''},
        {"&agrave;", '\340'}, {"&egrave;", '\350'}, {"&eacute;", '\351'}, {"&igrave;", '\354'}, {"&ograve;", '\362'},
        {"&ugrave;", '\371'}, {"&copy;", '\251'}, {"&middot;", '\267'}, {"&bull;", '\267'}, {"&mdash;", '-'},
        {"&ndash;", '-'}, {"&rsquo;", '\''}, {"&lsquo;", '\''}, {"&rdquo;", '"'}, {"&ldquo;", '"'}, {"&raquo;", '\273'}
    };
    int i;
    if (*s == '&') {
        for (i = 0; i < 22; i++)
            if (starts(*p, entity[i].name)) { *p += str_len(entity[i].name); return entity[i].value; }
        if (s[1] == '#') {
            int base = s[2] == 'x' || s[2] == 'X' ? 16 : 10, j = base == 16 ? 3 : 2, n = 0;
            while (j < 10 && hex((char)s[j]) >= 0 && hex((char)s[j]) < base) n = n * base + hex((char)s[j++]);
            if (s[j] == ';') {
                *p += j + 1;
                return (n >= 32 && n < 127) || (n >= 160 && n < 256) ? (char)n : n == 8217 || n == 8216 ? '\'' : n == 8212 || n == 8211 ? '-' : ' ';
            }
        }
    }
    if (*s < 128) { (*p)++; return (char)*s; }
    (*p)++;
    if ((*s == 0xC2 || *s == 0xC3) && s[1]) {
        (*p)++;
        return (char)(*s == 0xC2 ? s[1] : s[1] + 0x40);
    }
    if (*s == 0xE2 && s[1] == 0x80 && s[2]) {       /* virgolette e trattini */
        unsigned char c = s[2];
        *p += 2;
        return c == 0x98 || c == 0x99 ? '\'' : c == 0x9C || c == 0x9D ? '"' : '-';
    }
    while ((**p & 0xC0) == 0x80) (*p)++;
    return ' ';
}

static void tag_style(const char *tag, const char *end, const char *name, Style *st)
{
    char value[200], word[30];
    const char *v;
    int i, n;

    if (in_list(name, " b strong th ")) st->bold = 1;
    if (in_list(name, " h1 h2 h3 ")) st->big = 1;
    if (in_list(name, " h4 h5 h6 ")) st->bold = 1;
    if (str_eq(name, "center")) st->center = 1;
    for (i = 0; i < rule_count; i++)                        /* tag */
        if (str_eq(rules[i].sel, name)) goto apply;
    goto classes;
apply:
    declarations("", "", st);
    if (rules[i].style.color != NONE) st->color = rules[i].style.color;
    if (rules[i].style.bg != NONE) st->bg = rules[i].style.bg;
    if (rules[i].style.bold >= 0) st->bold = rules[i].style.bold;
    if (rules[i].style.center >= 0) st->center = rules[i].style.center;
    if (rules[i].style.hidden >= 0) st->hidden = rules[i].style.hidden;
    if (rules[i].style.big >= 0) st->big = rules[i].style.big;
classes:
    if (attribute(tag, end, "class", value, sizeof(value)) | attribute(tag, end, "id", word + 1, sizeof(word) - 1)) {
        v = value;
        for (;;) {
            while (*v == ' ') v++;
            if (*v) {
                word[0] = '.';
                for (n = 1; *v && *v != ' '; v++) if (n < 27) word[n++] = lower(*v);
                word[n] = 0;
            } else {
                if (!attribute(tag, end, "id", word + 1, sizeof(word) - 2)) break;
                word[0] = '#';
                for (n = 1; word[n]; n++) word[n] = lower(word[n]);
            }
            for (i = 0; i < rule_count; i++)
                if (str_eq(rules[i].sel, word)) {
                    const Style *r = &rules[i].style;
                    if (r->color != NONE) st->color = r->color;
                    if (r->bg != NONE) st->bg = r->bg;
                    if (r->bold >= 0) st->bold = r->bold;
                    if (r->center >= 0) st->center = r->center;
                    if (r->hidden >= 0) st->hidden = r->hidden;
                    if (r->big >= 0) st->big = r->big;
                }
            if (word[0] == '#') break;
        }
    }
    if (str_eq(name, "nav")) st->hidden = 1;                /* menu: senza script resterebbero aperti */
    if (attribute(tag, end, "class", value, sizeof(value))) {
        static const char *const unseen[] = {"dropdown", "sr-only", "screen-reader", "visually-hidden", "jump-link", "skip-link"};
        for (i = 0; i < 6; i++)
            for (v = value; *v; v++)
                if (starts(v, unseen[i])) st->hidden = 1;
    }
    if (attribute(tag, end, "style", value, sizeof(value))) declarations(value, value + str_len(value), st);
    if (attribute(tag, end, "bgcolor", value, sizeof(value))) named_color(value, value + str_len(value), &st->bg);
    if (str_eq(name, "font") && attribute(tag, end, "color", value, sizeof(value))) named_color(value, value + str_len(value), &st->color);
    if (attribute(tag, end, "align", value, sizeof(value)) && starts(value, "center")) st->center = 1;
    if (attribute(tag, end, "hidden", value, sizeof(value))) st->hidden = 1;
}

static void picture(const char *tag, const char *end, const char *base)
{
    char src[URL_MAX], number[12];
    const char *p;
    Image *im;
    int w = 0, h = 0, i;

    if (computed().hidden == 1 || doc->image_count == MAX_IMAGES) return;
    if (!attribute(tag, end, "data-src", src, URL_MAX)) attribute(tag, end, "src", src, URL_MAX);
    if (!src[0] || starts(src, "data:")) return;
    for (i = 0; src[i] && src[i] != '?'; i++)
        if (starts(src + i, ".svg") && (!src[i + 4] || src[i + 4] == '?')) return;
    attribute(tag, end, "width", number, sizeof(number));
    for (p = number; *p >= '0' && *p <= '9'; p++) w = w * 10 + *p - '0';
    if (*p == '%') w = 0;
    attribute(tag, end, "height", number, sizeof(number));
    for (p = number; *p >= '0' && *p <= '9'; p++) h = h * 10 + *p - '0';
    if ((w && w < 24) || (h && h < 24)) return;             /* puntini e contatori */
    break_line();
    im = &doc->images[doc->image_count];
    url_absolute(im->url, base, src);
    im->want_w = w > 4000 ? 0 : w;
    im->link = link_now;
    now()->flags = L_IMAGE | (computed().center == 1 ? L_CENTER : 0);
    now()->image = (u8)doc->image_count++;
    new_line();
}

void html_render(Doc *d, const char *html, const char *base)
{
    const char *p;
    int skip = 0, in_title = 0;
    char skip_tag[12];

    doc = d;
    depth = column = width = link_now = 0;

    /* prima i <style> della pagina, cosi' valgono per tutto il documento */
    for (p = html; *p; p++)
        if (*p == '<' && tag_is(p + 1, "style")) {
            const char *body = tag_end(p + 1), *stop;
            if (*body) body++;
            for (stop = body; *stop && !starts(stop, "</style"); stop++) ;
            css_add(body, (int)(stop - body));
            p = stop;
            if (!*p) break;
        }
    {                                                       /* sfondo e testo della pagina */
        int i;
        for (i = 0; i < rule_count; i++)
            if (str_eq(rules[i].sel, "body") || str_eq(rules[i].sel, "html")) {
                if (rules[i].style.bg != NONE) d->page_bg = rules[i].style.bg;
                if (rules[i].style.color != NONE) d->text_color = rules[i].style.color;
            }
    }

    for (p = html; *p;) {
        if (*p == '<') {
            const char *tag = p + 1, *end;
            int closing = *tag == '/', i;
            char name[12];
            if (starts(tag, "!--")) {
                for (end = tag; *end && !(end[0] == '-' && end[1] == '-' && end[2] == '>'); end++) ;
                p = *end ? end + 3 : end;
                continue;
            }
            end = tag_end(tag);
            if (closing) tag++;
            for (i = 0; i < 11 && ((lower(tag[i]) >= 'a' && lower(tag[i]) <= 'z') || (i && tag[i] >= '0' && tag[i] <= '9')); i++)
                name[i] = lower(tag[i]);
            name[i] = 0;
            p = *end ? end + 1 : end;
            if (skip) {                                 /* si esce solo dalla chiusura dello stesso tag */
                if (closing && str_eq(name, skip_tag)) skip = 0;
                continue;
            }
            if (in_list(name, " script style svg select noscript template iframe ")) {
                if (!closing && end[-1] != '/') {
                    skip = 1;
                    str_copy(skip_tag, name, 12);
                    if (str_eq(name, "script") || str_eq(name, "style")) {      /* contenuto grezzo, anche con "<" dentro */
                        const char *q;
                        for (q = p; *q && !(q[0] == '<' && q[1] == '/' && starts(q + 2, name)); q++) ;
                        p = q;
                    }
                }
                continue;
            }
            if (!name[0]) continue;
            if (str_eq(name, "title")) { in_title = !closing; continue; }
            if (in_list(name, " br p div li tr h1 h2 h3 h4 h5 h6 ul ol hr table section article nav header footer form center blockquote pre dt dd main aside "))
                break_line();
            if (str_eq(name, "img")) { if (!closing) picture(tag, end, base); continue; }
            if (str_eq(name, "br") || str_eq(name, "hr") || str_eq(name, "meta") || str_eq(name, "link") || str_eq(name, "input") || str_eq(name, "wbr")) continue;
            if (!closing) {
                Style st = EMPTY;
                if (depth == DEPTH) continue;
                tag_style(tag, end, name, &st);
                str_copy(open[depth].tag, name, 12);
                open[depth++].style = st;
                if (str_eq(name, "li")) { put('\267'); put(' '); }
                if (str_eq(name, "a") && d->link_count < MAX_LINKS) {
                    char href[URL_MAX];
                    if (attribute(tag, end, "href", href, URL_MAX) && href[0] && href[0] != '#' &&
                        !starts(href, "javascript:") && !starts(href, "mailto:")) {
                        url_absolute(d->links[d->link_count], base, href);
                        link_now = ++d->link_count;
                    }
                }
            } else {
                if (str_eq(name, "a")) link_now = 0;
                if (str_eq(name, "td") || str_eq(name, "th")) { put(' '); put(' '); }
                for (i = depth - 1; i >= 0; i--)
                    if (str_eq(open[i].tag, name)) { depth = i; break; }
            }
        } else {
            char c = decode(&p);
            if (skip) continue;
            if (c == '\n' || c == '\r' || c == '\t') c = ' ';
            if (in_title) {
                int n = str_len(d->title);
                if (n < 62 && (n || c != ' ')) { d->title[n] = c; d->title[n + 1] = 0; }
                continue;
            }
            put(c);
        }
    }
}
