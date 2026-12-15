/* CSS: fogli di stile, selettori, variabili, @media, cascata e valori.
   Selettori supportati: tag, #id, .classe, combinazioni, discendente e figlio.
   SPDX-License-Identifier: MIT */
#include "dom.h"

#define MAX_RULES 3500
#define CSS_MAX   (700 * 1024)
#define MAX_VARS  300

typedef struct { u32 tag, id, cls[3]; u8 ncls, comb; } Comp;
typedef struct { Comp c[4]; u8 n; int spec, decl, dlen; } Rule;
typedef struct { char name[32]; char val[96]; } Var;

static Rule rules[MAX_RULES];
static int rule_count;
static char css_pool[CSS_MAX];
static int css_len;
static Var vars[MAX_VARS];
static int var_count;

char lower(char c) { return c >= 'A' && c <= 'Z' ? (char)(c + 32) : c; }

int ieq(const char *a, int n, const char *lit)
{
    int i;
    for (i = 0; i < n; i++)
        if (!lit[i] || lower(a[i]) != lit[i]) return 0;
    return lit[n] == 0;
}

static int pfx(const char *s, int n, const char *lit)
{
    int i;
    for (i = 0; lit[i]; i++)
        if (i >= n || lower(s[i]) != lit[i]) return 0;
    return 1;
}

u32 hash_name(const char *s, int n, int fold)
{
    u32 h = 2166136261u;
    int i;
    for (i = 0; i < n; i++) h = (h ^ (u8)(fold ? lower(s[i]) : s[i])) * 16777619u;
    return h ? h : 1;
}

static const char *skipws(const char *p, const char *e)
{
    while (p < e && (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r')) p++;
    return p;
}

/* Prossimo pezzo di un valore: separato da spazi o virgole fuori dalle parentesi. */
static const char *tok(const char *p, const char *e, const char **s, int *n)
{
    int depth = 0;
    for (;;) {
        p = skipws(p, e);
        while (p < e && *p == ',') p = skipws(p + 1, e);
        *s = p;
        while (p < e) {
            if (*p == '(') depth++;
            else if (*p == ')') { if (depth) depth--; }
            else if (!depth && (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r' || *p == ',')) break;
            p++;
        }
        *n = (int)(p - *s);
        return p;
    }
}

/* ---------- numeri e lunghezze ---------- */

static int hexv(char c)
{
    c = lower(c);
    return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

static int parse_num(const char **pp, const char *e, int *v100)
{
    const char *p = *pp;
    int neg = 0, v = 0, frac = 0, fd = 0, digits = 0;
    if (p < e && (*p == '-' || *p == '+')) { neg = *p == '-'; p++; }
    while (p < e && *p >= '0' && *p <= '9') { if (v < 100000) v = v * 10 + *p - '0'; p++; digits = 1; }
    if (p < e && *p == '.') {
        p++;
        while (p < e && *p >= '0' && *p <= '9') { if (fd < 2) { frac = frac * 10 + *p - '0'; fd++; } p++; digits = 1; }
    }
    if (!digits) return 0;
    while (fd < 2) { frac *= 10; fd++; }
    *v100 = (neg ? -1 : 1) * (v * 100 + frac);
    *pp = p;
    return 1;
}

static int parse_len(const char *s, int n, int fs, Len *out)
{
    const char *p = s, *e = s + n;
    int v;
    out->v = 0;
    out->k = 0;
    if (ieq(s, n, "auto") || ieq(s, n, "none") || ieq(s, n, "normal") || ieq(s, n, "fit-content") ||
        ieq(s, n, "max-content") || ieq(s, n, "min-content")) return 1;
    if (!parse_num(&p, e, &v)) return 0;
    if (p >= e) { out->k = 1; return v == 0; }
    if (*p == '%') { out->k = 2; out->v = v; return 1; }
    if (pfx(p, (int)(e - p), "fr")) { out->k = 3; out->v = v; return 1; }
    out->k = 1;
    if (pfx(p, (int)(e - p), "px")) out->v = v / 100;
    else if (pfx(p, (int)(e - p), "rem")) out->v = v * 16 / 100;
    else if (pfx(p, (int)(e - p), "em")) out->v = v * fs / 100;
    else if (pfx(p, (int)(e - p), "pt")) out->v = v * 4 / 300;
    else if (pfx(p, (int)(e - p), "vw")) out->v = view_w * v / 10000;
    else if (pfx(p, (int)(e - p), "vh")) out->v = view_h * v / 10000;
    else if (pfx(p, (int)(e - p), "vmin")) out->v = view_h * v / 10000;
    else if (pfx(p, (int)(e - p), "vmax")) out->v = view_w * v / 10000;
    else if (pfx(p, (int)(e - p), "ex") || pfx(p, (int)(e - p), "ch")) out->v = v * fs / 200;
    else if (pfx(p, (int)(e - p), "cm")) out->v = v * 38 / 100;
    else if (pfx(p, (int)(e - p), "mm")) out->v = v * 38 / 1000;
    else if (pfx(p, (int)(e - p), "in")) out->v = v * 96 / 100;
    else return 0;
    return 1;
}

static int len_px(Len l, int base)
{
    return l.k == 1 ? l.v : l.k == 2 ? (int)((long long)base * l.v / 10000) : 0;
}

/* ---------- colori ---------- */

static const struct { const char *name; u32 value; } named[] = {
    {"black", 0x000000}, {"white", 0xffffff}, {"red", 0xff0000}, {"green", 0x008000}, {"blue", 0x0000ff},
    {"lime", 0x00ff00}, {"yellow", 0xffff00}, {"orange", 0xffa500}, {"gray", 0x808080}, {"grey", 0x808080},
    {"silver", 0xc0c0c0}, {"maroon", 0x800000}, {"purple", 0x800080}, {"teal", 0x008080}, {"navy", 0x000080},
    {"fuchsia", 0xff00ff}, {"magenta", 0xff00ff}, {"aqua", 0x00ffff}, {"cyan", 0x00ffff}, {"brown", 0xa52a2a},
    {"pink", 0xffc0cb}, {"gold", 0xffd700}, {"crimson", 0xdc143c}, {"indigo", 0x4b0082}, {"violet", 0xee82ee},
    {"coral", 0xff7f50}, {"salmon", 0xfa8072}, {"tomato", 0xff6347}, {"darkgreen", 0x006400},
    {"darkblue", 0x00008b}, {"darkred", 0x8b0000}, {"darkgray", 0xa9a9a9}, {"darkgrey", 0xa9a9a9},
    {"lightgray", 0xd3d3d3}, {"lightgrey", 0xd3d3d3}, {"lightblue", 0xadd8e6}, {"lightgreen", 0x90ee90},
    {"lightyellow", 0xffffe0}, {"whitesmoke", 0xf5f5f5}, {"gainsboro", 0xdcdcdc}, {"dimgray", 0x696969},
    {"dimgrey", 0x696969}, {"steelblue", 0x4682b4}, {"royalblue", 0x4169e1}, {"skyblue", 0x87ceeb},
    {"turquoise", 0x40e0d0}, {"beige", 0xf5f5dc}, {"ivory", 0xfffff0}, {"khaki", 0xf0e68c}, {"orchid", 0xda70d6},
    {"plum", 0xdda0dd}, {"tan", 0xd2b48c}, {"chocolate", 0xd2691e}, {"firebrick", 0xb22222},
    {"forestgreen", 0x228b22}, {"seagreen", 0x2e8b57}, {"slategray", 0x708090}, {"slategrey", 0x708090},
    {"midnightblue", 0x191970}, {"olive", 0x808000}, {"linen", 0xfaf0e6}, {"snow", 0xfffafa},
    {"azure", 0xf0ffff}, {"aliceblue", 0xf0f8ff}, {"honeydew", 0xf0fff0}, {"mintcream", 0xf5fffa},
    {"lavender", 0xe6e6fa}, {"darkorange", 0xff8c00}, {"deeppink", 0xff1493}, {"hotpink", 0xff69b4},
    {"limegreen", 0x32cd32}, {"dodgerblue", 0x1e90ff}, {"cornflowerblue", 0x6495ed}, {"darkslategray", 0x2f4f4f},
    {"lightsteelblue", 0xb0c4de}, {"goldenrod", 0xdaa520}, {"sienna", 0xa0522d}, {"peru", 0xcd853f}
};

static u32 hsl_rgb(int h, int s, int l)         /* h 0-359, s e l in percento */
{
    int c, x, m, r = 0, g = 0, b = 0, hh;
    c = (100 - (2 * l > 100 ? 2 * l - 100 : 100 - 2 * l)) * s / 100;
    hh = h / 60;
    x = c * (60 - (h % 120 > 60 ? h % 120 - 60 : 60 - h % 120)) / 60;
    m = l - c / 2;
    if (hh == 0) { r = c; g = x; } else if (hh == 1) { r = x; g = c; } else if (hh == 2) { g = c; b = x; }
    else if (hh == 3) { g = x; b = c; } else if (hh == 4) { r = x; b = c; } else { r = c; b = x; }
    r = (r + m) * 255 / 100; g = (g + m) * 255 / 100; b = (b + m) * 255 / 100;
    return ((u32)(r < 0 ? 0 : r > 255 ? 255 : r) << 16) | ((u32)(g < 0 ? 0 : g > 255 ? 255 : g) << 8) |
           (u32)(b < 0 ? 0 : b > 255 ? 255 : b);
}

int css_color(const char *s, int n, u32 cur, u32 *out)
{
    int i;
    if (n <= 0) return 0;
    if (s[0] == '#') {
        u32 v = 0;
        for (i = 1; i < n; i++) { int h = hexv(s[i]); if (h < 0) return 0; v = v * 16 + (u32)h; }
        if (n == 4) { *out = ((v >> 8) * 17 << 16) | (((v >> 4) & 15) * 17 << 8) | ((v & 15) * 17); return 1; }
        if (n == 5) {
            if ((v & 15) < 8) *out = NOCOLOR;
            else { v >>= 4; *out = ((v >> 8) * 17 << 16) | (((v >> 4) & 15) * 17 << 8) | ((v & 15) * 17); }
            return 1;
        }
        if (n == 7) { *out = v; return 1; }
        if (n == 9) { *out = (v & 255) < 128 ? NOCOLOR : v >> 8; return 1; }
        return 0;
    }
    if (pfx(s, n, "rgb") || pfx(s, n, "hsl")) {
        const char *p = s, *e = s + n;
        int val[4] = {0, 0, 0, 100}, pct[4] = {0, 0, 0, 0}, k = 0, v, hsl = pfx(s, n, "hsl");
        while (p < e && *p != '(') p++;
        p++;
        while (p < e && k < 4) {
            while (p < e && !((*p >= '0' && *p <= '9') || *p == '.' || *p == '-')) p++;
            if (p >= e || !parse_num(&p, e, &v)) break;
            val[k] = v;
            if (p < e && *p == '%') { pct[k] = 1; p++; }
            k++;
        }
        if (k < 3) return 0;
        if (k == 4 && (pct[3] ? val[3] / 100 : val[3]) < 50) { *out = NOCOLOR; return 1; }
        if (hsl) { *out = hsl_rgb(((val[0] / 100) % 360 + 360) % 360, val[1] / 100, val[2] / 100); return 1; }
        for (i = 0; i < 3; i++) {
            v = pct[i] ? val[i] * 255 / 10000 : val[i] / 100;
            val[i] = v < 0 ? 0 : v > 255 ? 255 : v;
        }
        *out = ((u32)val[0] << 16) | ((u32)val[1] << 8) | (u32)val[2];
        return 1;
    }
    if (pfx(s, n, "light-dark(")) {                     /* tema chiaro: il primo colore */
        int k = 11, depth = 0, e = 11;
        while (e < n && (depth || s[e] != ',')) { if (s[e] == '(') depth++; else if (s[e] == ')') depth--; e++; }
        while (k < e && s[k] == ' ') k++;
        return css_color(s + k, e - k, cur, out);
    }
    if (ieq(s, n, "transparent")) { *out = NOCOLOR; return 1; }
    if (ieq(s, n, "currentcolor")) { *out = cur; return 1; }
    for (i = 0; i < (int)(sizeof(named) / sizeof(named[0])); i++)
        if (ieq(s, n, named[i].name)) { *out = named[i].value; return 1; }
    return 0;
}

/* ---------- variabili e dichiarazioni ---------- */

/* Prossima "nome: valore" in un blocco; ritorna 0 alla fine. */
static int next_decl(const char **pp, const char *e, const char **ns, const char **ne, const char **vs, const char **ve)
{
    const char *p = *pp;
    int depth = 0;
    for (;;) {
        p = skipws(p, e);
        while (p < e && *p == ';') p = skipws(p + 1, e);
        if (p >= e) { *pp = p; return 0; }
        *ns = p;
        while (p < e && *p != ':' && *p != ';') p++;
        if (p >= e || *p == ';') continue;
        *ne = p;
        while (*ne > *ns && ((*ne)[-1] == ' ' || (*ne)[-1] == '\t' || (*ne)[-1] == '\n' || (*ne)[-1] == '\r')) (*ne)--;
        p = skipws(p + 1, e);
        *vs = p;
        while (p < e && (depth || *p != ';')) {
            if (*p == '"' || *p == '\'') {
                char q = *p++;
                while (p < e && *p != q) p++;
                if (p < e) p++;
                continue;
            }
            if (*p == '(') depth++;
            else if (*p == ')' && depth) depth--;
            p++;
        }
        *ve = p;
        *pp = p < e ? p + 1 : p;
        while (*ve > *vs && ((*ve)[-1] == ' ' || (*ve)[-1] == '\t' || (*ve)[-1] == '\n' || (*ve)[-1] == '\r')) (*ve)--;
        if (*ve - *vs >= 10 && ieq(*ve - 10, 10, "!important")) {
            *ve -= 10;
            while (*ve > *vs && (*ve)[-1] == ' ') (*ve)--;
        }
        return 1;
    }
}

static void collect_vars(const char *b, const char *e)
{
    const char *ns, *ne, *vs, *ve, *p = b;
    int i;
    while (next_decl(&p, e, &ns, &ne, &vs, &ve)) {
        if (ne - ns < 3 || ns[0] != '-' || ns[1] != '-' || ne - ns > 31 || ve - vs > 95 || var_count >= MAX_VARS) continue;
        for (i = 0; i < var_count; i++)
            if ((int)str_len(vars[i].name) == ne - ns && ieq(ns, (int)(ne - ns), vars[i].name)) break;
        if (i < var_count) continue;                    /* vale la prima definizione */
        memcpy(vars[i].name, ns, ne - ns);
        vars[i].name[ne - ns] = 0;
        memcpy(vars[i].val, vs, ve - vs);
        vars[i].val[ve - vs] = 0;
        var_count++;
    }
}

/* Sostituisce var(--nome, riserva) nel valore. Ritorna la nuova lunghezza. */
static int resolve_vars(const char *v, int vl, char *out, int max)
{
    char a[300], b[300];
    int pass, n = vl > 299 ? 299 : vl, i;
    memcpy(a, v, n);
    a[n] = 0;
    for (pass = 0; pass < 4; pass++) {
        int o = 0, changed = 0;
        for (i = 0; a[i] && o < 290;) {
            if (a[i] == 'v' && a[i + 1] == 'a' && a[i + 2] == 'r' && a[i + 3] == '(') {
                int j = i + 4, depth = 1, name_end, k, found = -1, fb = -1, fbl = 0;
                while (a[j] == ' ') j++;
                name_end = j;
                while (a[name_end] && a[name_end] != ',' && a[name_end] != ')' && a[name_end] != ' ') name_end++;
                for (k = 0; k < var_count; k++)
                    if ((int)str_len(vars[k].name) == name_end - j && ieq(a + j, name_end - j, vars[k].name)) { found = k; break; }
                k = name_end;
                while (a[k] && a[k] != ',' && a[k] != ')') k++;
                if (a[k] == ',') {
                    fb = k + 1;
                    while (a[fb] == ' ') fb++;
                    k = fb;
                    while (a[k] && depth) { if (a[k] == '(') depth++; else if (a[k] == ')') { depth--; if (!depth) break; } k++; }
                    fbl = k - fb;
                }
                if (found >= 0) {
                    int l = (int)str_len(vars[found].val);
                    if (o + l < 290) { memcpy(b + o, vars[found].val, l); o += l; }
                } else if (fb >= 0 && o + fbl < 290) { memcpy(b + o, a + fb, fbl); o += fbl; }
                changed = 1;
                i = a[k] ? k + 1 : k;
            } else b[o++] = a[i++];
        }
        b[o] = 0;
        memcpy(a, b, o + 1);
        if (!changed) break;
    }
    n = (int)str_len(a);
    if (n >= max) n = max - 1;
    memcpy(out, a, n);
    out[n] = 0;
    return n;
}

static void set4(short *dst, const char *v, int vl, int fs, u8 *auto_r, u8 *auto_l)
{
    const char *p = v, *e = v + vl, *ts;
    short val[4];
    u8 au[4] = {0, 0, 0, 0};
    int k = 0, tn;
    while (k < 4) {
        Len l;
        p = tok(p, e, &ts, &tn);
        if (!tn) break;
        if (!parse_len(ts, tn, fs, &l)) return;
        au[k] = (u8)(l.k == 0 && ieq(ts, tn, "auto"));
        val[k] = (short)(l.k == 1 ? l.v : 0);
        k++;
    }
    if (!k) return;
    dst[0] = val[0];
    dst[1] = k > 1 ? val[1] : val[0];
    dst[2] = k > 2 ? val[2] : val[0];
    dst[3] = k > 3 ? val[3] : k > 1 ? val[1] : val[0];
    if (auto_r) {
        *auto_r = au[k > 1 ? 1 : 0];
        *auto_l = au[k > 3 ? 3 : k > 1 ? 1 : 0];
    }
}

static void border_decl(Style *s, int mask, const char *v, int vl, int fs)
{
    const char *p = v, *e = v + vl, *ts;
    int tn, width = -1, none = 0, i;
    u32 c, color = NOCOLOR;
    int have_color = 0;
    while (1) {
        Len l;
        p = tok(p, e, &ts, &tn);
        if (!tn) break;
        if (ieq(ts, tn, "none") || ieq(ts, tn, "hidden")) none = 1;
        else if (ieq(ts, tn, "thin")) width = 1;
        else if (ieq(ts, tn, "medium")) width = 3;
        else if (ieq(ts, tn, "thick")) width = 5;
        else if (parse_len(ts, tn, fs, &l) && l.k == 1) width = l.v;
        else if (css_color(ts, tn, s->color, &c)) { color = c; have_color = 1; }
    }
    if (none) width = 0;
    else if (width < 0) width = 3;
    if (width > 20) width = 20;
    for (i = 0; i < 4; i++)
        if (mask & (1 << i)) s->border[i] = (u8)width;
    if (have_color) s->bcolor = color;
}

static void bg_decl(Style *s, const char *v, int vl)
{
    const char *p = v, *e = v + vl, *ts;
    int tn;
    u32 c;
    while (1) {
        p = tok(p, e, &ts, &tn);
        if (!tn) break;
        if (pfx(ts, tn, "linear-gradient(") || pfx(ts, tn, "radial-gradient(") || pfx(ts, tn, "conic-gradient(")) {
            const char *q = ts + 16, *qs;               /* il primo colore del gradiente vale come tinta unita */
            int qn;
            while (q < ts + tn) {
                q = tok(q, ts + tn, &qs, &qn);
                if (qn && css_color(qs, qn, s->color, &c)) { s->bg = c; break; }
                if (!qn) break;
            }
        } else if (pfx(ts, tn, "url(")) continue;
        else if (css_color(ts, tn, s->color, &c)) s->bg = c;
    }
}

static int font_px(const char *s, int n, int pfs)
{
    Len l;
    if (ieq(s, n, "xx-small")) return 9;
    if (ieq(s, n, "x-small")) return 10;
    if (ieq(s, n, "small")) return 13;
    if (ieq(s, n, "medium")) return 16;
    if (ieq(s, n, "large")) return 18;
    if (ieq(s, n, "x-large")) return 24;
    if (ieq(s, n, "xx-large")) return 32;
    if (ieq(s, n, "smaller")) return pfs * 5 / 6;
    if (ieq(s, n, "larger")) return pfs * 6 / 5;
    if (!parse_len(s, n, pfs, &l)) return 0;
    if (l.k == 2) return pfs * l.v / 10000;
    return l.k == 1 ? l.v : 0;
}

static void family(Style *s, const char *v, int vl)
{
    int i, mono = 0, other = 0;
    for (i = 0; i + 4 <= vl; i++)
        if (pfx(v + i, vl - i, "mono") || pfx(v + i, vl - i, "courier") || pfx(v + i, vl - i, "consolas")) mono = 1;
    for (i = 0; i < vl; i++)
        if (pfx(v + i, vl - i, "sans") || pfx(v + i, vl - i, "serif") || pfx(v + i, vl - i, "arial") ||
            pfx(v + i, vl - i, "helvetica") || pfx(v + i, vl - i, "system-ui")) other = 1;
    if (mono && !other) s->mono = 1;
    else if (other) s->mono = 0;
}

static void grid_columns(Style *s, const char *v, int vl, int fs)
{
    const char *p = v, *e = v + vl, *ts;
    int tn, k = 0;
    s->ncols = 0;
    s->gmin = 0;
    while (k < 8) {
        Len l;
        p = tok(p, e, &ts, &tn);
        if (!tn) break;
        if (pfx(ts, tn, "repeat(")) {
            const char *q = ts + 7, *qs;
            int qn, count = 0, rep = 0;
            Len item;
            if (pfx(q, (int)(ts + tn - q), "auto-fill") || pfx(q, (int)(ts + tn - q), "auto-fit")) {
                while (q < ts + tn && *q != ',') q++;
                q++;
                while (q < ts + tn && *q == ' ') q++;
                if (pfx(q, (int)(ts + tn - q), "minmax(")) {
                    q += 7;
                    if (parse_len(q, (int)(ts + tn - q), fs, &item) || 1) {
                        const char *z = q;
                        int vv;
                        if (parse_num(&z, ts + tn, &vv)) s->gmin = vv / 100;
                    }
                } else {
                    const char *z = q;
                    int vv;
                    if (parse_num(&z, ts + tn, &vv)) s->gmin = vv / 100;
                }
                if (s->gmin < 40) s->gmin = 40;
                return;
            }
            while (q < ts + tn && *q >= '0' && *q <= '9') count = count * 10 + *q++ - '0';
            while (q < ts + tn && (*q == ',' || *q == ' ')) q++;
            q = tok(q, ts + tn - 1, &qs, &qn);
            if (qn && parse_len(qs, qn, fs, &item)) rep = 1;
            if (count > 8) count = 8;
            while (rep && count-- > 0 && k < 8) s->gcol[k++] = item;
            continue;
        }
        if (pfx(ts, tn, "minmax(")) { l.k = 3; l.v = 100; s->gcol[k++] = l; continue; }
        if (parse_len(ts, tn, fs, &l)) s->gcol[k++] = l;
    }
    s->ncols = (u8)k;
}

static void declare(Style *s, const char *nm, int nl, const char *v, int vl, int pfs)
{
    Len l;
    u32 c;
    int fs = s->fsize, px;
#define IS(x) ieq(nm, nl, x)
    if (IS("color")) { if (css_color(v, vl, s->color, &c)) s->color = c; }
    else if (IS("background-color")) { if (css_color(v, vl, s->color, &c)) s->bg = c; }
    else if (IS("background") || IS("background-image")) {
        if (IS("background") && ieq(v, vl, "none")) s->bg = NOCOLOR;
        bg_decl(s, v, vl);
    } else if (IS("display")) {
        if (ieq(v, vl, "none")) s->display = D_NONE;
        else if (ieq(v, vl, "block") || ieq(v, vl, "flow-root") || ieq(v, vl, "table-row-group") ||
                 ieq(v, vl, "table-header-group") || ieq(v, vl, "table-footer-group") || ieq(v, vl, "table-caption")) s->display = D_BLOCK;
        else if (ieq(v, vl, "inline") || ieq(v, vl, "contents")) s->display = D_INLINE;
        else if (ieq(v, vl, "inline-block") || ieq(v, vl, "inline-table")) s->display = D_IBLOCK;
        else if (ieq(v, vl, "flex")) s->display = D_FLEX;
        else if (ieq(v, vl, "inline-flex")) s->display = D_IFLEX;
        else if (ieq(v, vl, "grid")) s->display = D_GRID;
        else if (ieq(v, vl, "inline-grid")) s->display = D_IGRID;
        else if (ieq(v, vl, "list-item")) s->display = D_LI;
        else if (ieq(v, vl, "table")) s->display = D_TABLE;
        else if (ieq(v, vl, "table-row")) s->display = D_ROW;
        else if (ieq(v, vl, "table-cell")) s->display = D_CELL;
    } else if (IS("mask-image") || IS("-webkit-mask-image") || IS("mask") || IS("-webkit-mask")) {
        if (!ieq(v, vl, "none")) s->maskd = 1;
    } else if (IS("position")) s->gone = (u8)(ieq(v, vl, "absolute") || ieq(v, vl, "fixed"));
    else if (IS("visibility")) s->vis = (u8)(ieq(v, vl, "hidden") || ieq(v, vl, "collapse"));
    else if (IS("opacity")) { const char *p = v; int o; if (parse_num(&p, v + vl, &o) && o < 5) s->gone = 1; }
    else if (IS("float")) s->flt = (u8)(ieq(v, vl, "left") ? 1 : ieq(v, vl, "right") ? 2 : 0);
    else if (IS("clear")) s->clear = (u8)(ieq(v, vl, "left") ? 1 : ieq(v, vl, "right") ? 2 : ieq(v, vl, "both") ? 3 : 0);
    else if (IS("text-align")) s->align = (u8)(ieq(v, vl, "center") || ieq(v, vl, "-webkit-center") ? AL_CENTER : ieq(v, vl, "right") || ieq(v, vl, "end") ? AL_RIGHT : AL_LEFT);
    else if (IS("font-weight")) {
        const char *p = v; int w;
        if (ieq(v, vl, "bold") || ieq(v, vl, "bolder")) s->bold = 1;
        else if (ieq(v, vl, "normal") || ieq(v, vl, "lighter")) s->bold = 0;
        else if (parse_num(&p, v + vl, &w)) s->bold = (u8)(w >= 60000);
    } else if (IS("font-style")) s->italic = (u8)(ieq(v, vl, "italic") || ieq(v, vl, "oblique"));
    else if (IS("font-size")) { px = font_px(v, vl, pfs); if (px > 0) s->fsize = (short)(px > 200 ? 200 : px); }
    else if (IS("font-family")) family(s, v, vl);
    else if (IS("font")) {
        const char *p = v, *e = v + vl, *ts;
        int tn, got = 0;
        while (1) {
            p = tok(p, e, &ts, &tn);
            if (!tn) break;
            if (ieq(ts, tn, "bold") || (tn == 3 && ts[0] >= '6' && ts[0] <= '9' && ts[1] == '0' && ts[2] == '0')) s->bold = 1;
            else if (ieq(ts, tn, "normal") || ieq(ts, tn, "italic")) ;
            else if (!got && ts[0] >= '0' && ts[0] <= '9') {
                int k = 0;
                while (k < tn && ts[k] != '/') k++;
                px = font_px(ts, k, pfs);
                if (px > 0) {
                    s->fsize = (short)px;
                    got = 1;
                    if (k < tn - 1) {
                        const char *z = ts + k + 1;
                        int num;
                        if (parse_num(&z, ts + tn, &num) && z >= ts + tn) s->lineh = (short)num;
                    }
                }
            } else if (got) { family(s, ts, (int)(e - ts)); break; }
        }
    } else if (IS("line-height")) {
        const char *p = v; int num;
        if (ieq(v, vl, "normal")) s->lineh = 0;
        else if (parse_num(&p, v + vl, &num)) {
            if (p >= v + vl) s->lineh = (short)num;                                 /* senza unita': rapporto */
            else if (*p == '%') s->lineh = (short)(num / 100);
            else if (parse_len(v, vl, fs, &l) && l.k == 1 && fs > 0) s->lineh = (short)(l.v * 100 / fs);
        }
    } else if (IS("text-decoration") || IS("text-decoration-line")) {
        int i;
        s->underline = 0;
        for (i = 0; i < vl; i++) if (pfx(v + i, vl - i, "underline")) s->underline = 1;
    } else if (IS("text-transform")) s->upper = (u8)ieq(v, vl, "uppercase");
    else if (IS("white-space")) {
        s->pre = (u8)(ieq(v, vl, "pre") || ieq(v, vl, "pre-wrap") || ieq(v, vl, "break-spaces"));
        s->nowrap = (u8)ieq(v, vl, "nowrap");
    } else if (IS("list-style") || IS("list-style-type")) s->nolist = (u8)(vl >= 4 && pfx(v, vl, "none"));
    else if (IS("width")) { if (parse_len(v, vl, fs, &l)) s->width = l; }
    else if (IS("min-width")) { if (parse_len(v, vl, fs, &l)) s->minw = l; }
    else if (IS("max-width")) { if (parse_len(v, vl, fs, &l)) s->maxw = l; }
    else if (IS("height")) { if (parse_len(v, vl, fs, &l)) s->height = l; }
    else if (IS("min-height")) { if (parse_len(v, vl, fs, &l)) s->minh = l; }
    else if (IS("margin")) set4(s->margin, v, vl, fs, &s->mauto_r, &s->mauto_l);
    else if (IS("margin-top") || IS("margin-bottom")) { if (parse_len(v, vl, fs, &l) && l.k == 1) s->margin[IS("margin-top") ? 0 : 2] = (short)l.v; }
    else if (IS("margin-left") || IS("margin-right")) {
        int left = IS("margin-left");
        if (ieq(v, vl, "auto")) { if (left) s->mauto_l = 1; else s->mauto_r = 1; }
        else if (parse_len(v, vl, fs, &l) && l.k == 1) { s->margin[left ? 3 : 1] = (short)l.v; if (left) s->mauto_l = 0; else s->mauto_r = 0; }
    } else if (IS("padding")) set4(s->padding, v, vl, fs, 0, 0);
    else if (IS("padding-top")) { if (parse_len(v, vl, fs, &l) && l.k == 1) s->padding[0] = (short)l.v; }
    else if (IS("padding-right")) { if (parse_len(v, vl, fs, &l) && l.k == 1) s->padding[1] = (short)l.v; }
    else if (IS("padding-bottom")) { if (parse_len(v, vl, fs, &l) && l.k == 1) s->padding[2] = (short)l.v; }
    else if (IS("padding-left")) { if (parse_len(v, vl, fs, &l) && l.k == 1) s->padding[3] = (short)l.v; }
    else if (IS("border")) border_decl(s, 15, v, vl, fs);
    else if (IS("border-top")) border_decl(s, 1, v, vl, fs);
    else if (IS("border-right")) border_decl(s, 2, v, vl, fs);
    else if (IS("border-bottom")) border_decl(s, 4, v, vl, fs);
    else if (IS("border-left")) border_decl(s, 8, v, vl, fs);
    else if (IS("border-width")) { if (parse_len(v, vl, fs, &l) && l.k == 1) s->border[0] = s->border[1] = s->border[2] = s->border[3] = (u8)(l.v > 20 ? 20 : l.v); }
    else if (IS("border-color")) { if (css_color(v, vl, s->color, &c)) s->bcolor = c; }
    else if (IS("border-style")) { if (ieq(v, vl, "none") || ieq(v, vl, "hidden")) s->border[0] = s->border[1] = s->border[2] = s->border[3] = 0; }
    else if (IS("border-bottom-width") || IS("border-top-width") || IS("border-left-width") || IS("border-right-width")) {
        if (parse_len(v, vl, fs, &l) && l.k == 1)
            s->border[nm[7] == 't' ? 0 : nm[7] == 'r' ? 1 : nm[7] == 'b' ? 2 : 3] = (u8)(l.v > 20 ? 20 : l.v);
    } else if (IS("border-radius")) {
        const char *ts; int tn;
        tok(v, v + vl, &ts, &tn);
        if (parse_len(ts, tn, fs, &l)) s->radius = (short)(l.k == 2 ? 999 : l.v > 999 ? 999 : l.v);
    } else if (IS("box-sizing")) s->bsize = (u8)ieq(v, vl, "border-box");
    else if (IS("flex")) {
        const char *p = v, *e = v + vl, *ts;
        int tn, k = 0, num;
        if (ieq(v, vl, "none")) { s->grow = 0; s->shrink = 0; s->basis.k = 0; }
        else if (ieq(v, vl, "auto")) { s->grow = 1; s->shrink = 1; s->basis.k = 0; }
        else {
            s->grow = 0; s->shrink = 1; s->basis.k = 0;
            while (1) {
                const char *z;
                p = tok(p, e, &ts, &tn);
                if (!tn) break;
                z = ts;
                if (k < 2 && parse_num(&z, ts + tn, &num) && z >= ts + tn) {
                    if (k == 0) { s->grow = (u8)(num / 100); s->basis.k = 2; s->basis.v = 0; }
                    else s->shrink = (u8)(num / 100);
                    k++;
                } else if (parse_len(ts, tn, fs, &l)) s->basis = l;
            }
        }
    } else if (IS("flex-grow")) { const char *p = v; int n; if (parse_num(&p, v + vl, &n)) s->grow = (u8)(n / 100); }
    else if (IS("flex-shrink")) { const char *p = v; int n; if (parse_num(&p, v + vl, &n)) s->shrink = (u8)(n / 100); }
    else if (IS("flex-basis")) { if (parse_len(v, vl, fs, &l)) s->basis = l; }
    else if (IS("flex-direction")) s->dir = (u8)(vl >= 6 && pfx(v, vl, "column"));
    else if (IS("flex-wrap")) s->wrap = (u8)(vl >= 4 && pfx(v, vl, "wrap"));
    else if (IS("flex-flow")) { s->dir = (u8)(vl >= 6 && pfx(v, vl, "column")); { int i; for (i = 0; i + 4 <= vl; i++) if (pfx(v + i, vl - i, "wrap") && (i == 0 || v[i - 1] == ' ')) s->wrap = 1; } }
    else if (IS("justify-content"))
        s->justify = (u8)(ieq(v, vl, "center") ? 1 : ieq(v, vl, "flex-end") || ieq(v, vl, "end") || ieq(v, vl, "right") ? 2 :
                          ieq(v, vl, "space-between") ? 3 : ieq(v, vl, "space-around") ? 4 : ieq(v, vl, "space-evenly") ? 5 : 0);
    else if (IS("align-items"))
        s->items = (u8)(ieq(v, vl, "center") ? 1 : ieq(v, vl, "flex-end") || ieq(v, vl, "end") ? 2 :
                        ieq(v, vl, "flex-start") || ieq(v, vl, "start") || ieq(v, vl, "baseline") ? 3 : 0);
    else if (IS("gap") || IS("grid-gap")) {
        const char *ts; int tn; Len a, b;
        const char *p = tok(v, v + vl, &ts, &tn);
        if (parse_len(ts, tn, fs, &a) && a.k == 1) {
            s->rgap = s->gap = (short)a.v;
            tok(p, v + vl, &ts, &tn);
            if (tn && parse_len(ts, tn, fs, &b) && b.k == 1) s->gap = (short)b.v;
        }
    } else if (IS("column-gap") || IS("grid-column-gap")) { if (parse_len(v, vl, fs, &l) && l.k == 1) s->gap = (short)l.v; }
    else if (IS("row-gap") || IS("grid-row-gap")) { if (parse_len(v, vl, fs, &l) && l.k == 1) s->rgap = (short)l.v; }
    else if (IS("grid-template-columns")) grid_columns(s, v, vl, fs);
#undef IS
}

static void apply_decls(Style *s, const char *b, int len, int pfs)
{
    const char *p = b, *e = b + len, *ns, *ne, *vs, *ve;
    char tmp[300];
    while (next_decl(&p, e, &ns, &ne, &vs, &ve)) {
        if (ne - ns >= 2 && ns[0] == '-' && ns[1] == '-') continue;
        if (ve - vs > 4) {
            const char *q;
            for (q = vs; q + 4 <= ve; q++)
                if (q[0] == 'v' && q[1] == 'a' && q[2] == 'r' && q[3] == '(') {
                    int n = resolve_vars(vs, (int)(ve - vs), tmp, sizeof(tmp));
                    declare(s, ns, (int)(ne - ns), tmp, n, pfs);
                    vs = 0;
                    break;
                }
            if (!vs) continue;
        }
        declare(s, ns, (int)(ne - ns), vs, (int)(ve - vs), pfs);
    }
}

/* ---------- selettori e regole ---------- */

static int ident(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || (unsigned char)c >= 128;
}

static int parse_selector(const char *s, const char *e, Rule *r)
{
    int n = 0;
    char comb = ' ';
    r->spec = 0;
    while (s < e) {
        Comp *c;
        while (s < e && (*s == ' ' || *s == '\n' || *s == '\t' || *s == '\r')) s++;
        if (s >= e) break;
        if (*s == '>') { comb = '>'; s++; continue; }
        if (*s == '+' || *s == '~') return 0;
        if (n == 4) return 0;
        c = &r->c[n];
        memset(c, 0, sizeof(*c));
        c->comb = (u8)(n ? comb : 0);
        while (s < e && *s != ' ' && *s != '>' && *s != '\n' && *s != '\t' && *s != '\r' && *s != '+' && *s != '~') {
            if (*s == '*') { s++; continue; }
            if (*s == '#' || *s == '.') {
                char k = *s++;
                const char *b = s;
                while (s < e && ident(*s)) s++;
                if (s == b) return 0;
                if (k == '#') { c->id = hash_name(b, (int)(s - b), 0); r->spec += 10000; }
                else { if (c->ncls == 3) return 0; c->cls[c->ncls++] = hash_name(b, (int)(s - b), 0); r->spec += 100; }
            } else if (*s == ':') {
                const char *b = s + 1, *q;
                int len;
                if (b < e && *b == ':') return 0;
                for (q = b; q < e && ident(*q); q++) ;
                len = (int)(q - b);
                if (ieq(b, len, "root")) { c->tag = hash_name("html", 4, 1); r->spec += 1; }
                else if (!(ieq(b, len, "link") || ieq(b, len, "visited") || ieq(b, len, "any-link"))) return 0;
                s = q;
                if (s < e && *s == '(') return 0;
            } else if (ident(*s)) {
                const char *b = s;
                if (c->tag || c->id || c->ncls) return 0;
                while (s < e && ident(*s)) s++;
                c->tag = hash_name(b, (int)(s - b), 1);
                r->spec += 1;
            } else return 0;
        }
        n++;
        comb = ' ';
    }
    r->n = (u8)n;
    return n > 0;
}

/* @media: vero se la condizione vale per questa finestra (chiara, senza stampa). */
static int media_ok(const char *q, int n)
{
    int i;
    for (i = 0; i < n; i++) {
        if (pfx(q + i, n - i, "print") || pfx(q + i, n - i, "dark") || pfx(q + i, n - i, "reduce") ||
            pfx(q + i, n - i, "hover: none") || pfx(q + i, n - i, "pointer: coarse")) return 0;
        if (pfx(q + i, n - i, "min-width") || pfx(q + i, n - i, "max-width") ||
            pfx(q + i, n - i, "min-height") || pfx(q + i, n - i, "max-height")) {
            const char *p = q + i;
            int min = p[1] == 'i', w = p[4] == 'w' || p[5] == 'w' || p[4] == 'W', v, em = 1;
            Len l;
            while (p < q + n && *p != ':') p++;
            p++;
            while (p < q + n && *p == ' ') p++;
            if (parse_len(p, (int)(q + n - p), 16, &l) && l.k == 1) {
                v = l.v;
                (void)em;
                if (w) { if (min ? view_w < v : view_w > v) return 0; }
                else { if (min ? view_h < v : view_h > v) return 0; }
            }
        }
    }
    return 1;
}

static void add_rules(const char *sel, const char *sel_end, const char *body, const char *body_end)
{
    int off, len = (int)(body_end - body), i;
    const char *s = sel;
    if (css_len + len + 1 >= CSS_MAX) return;
    off = css_len;
    memcpy(css_pool + css_len, body, len);
    css_len += len;
    css_pool[css_len++] = 0;
    collect_vars(body, body_end);
    for (i = 0; s <= sel_end && rule_count < MAX_RULES; i++) {
        const char *comma = s;
        int depth = 0;
        while (comma < sel_end && (depth || *comma != ',')) {
            if (*comma == '(') depth++;
            else if (*comma == ')' && depth) depth--;
            comma++;
        }
        if (parse_selector(s, comma, &rules[rule_count])) {
            rules[rule_count].decl = off;
            rules[rule_count].dlen = len;
            rule_count++;
        }
        s = comma + 1;
    }
}

void css_add(const char *p, int len)
{
    const char *e = p + len;
    while (p < e) {
        const char *sel, *sel_end, *body, *q;
        int depth;
        p = skipws(p, e);
        if (p + 1 < e && p[0] == '/' && p[1] == '*') {
            for (p += 2; p + 1 < e && !(p[0] == '*' && p[1] == '/'); p++) ;
            p += 2;
            continue;
        }
        if (p >= e) break;
        if (*p == '<') break;                                   /* e' arrivato HTML invece di CSS */
        if (*p == '}') { p++; continue; }
        if (*p == '@') {
            q = p;
            while (q < e && *q != '{' && *q != ';') q++;
            if (q >= e) break;
            if (*q == ';') { p = q + 1; continue; }             /* @import, @charset, @layer a,b; */
            if (pfx(p, (int)(q - p), "@media")) {
                if (media_ok(p + 6, (int)(q - p - 6))) p = q + 1;       /* il contenuto si legge come regole normali */
                else {
                    depth = 1;
                    for (p = q + 1; p < e && depth; p++) { if (*p == '{') depth++; else if (*p == '}') depth--; }
                }
            } else if (pfx(p, (int)(q - p), "@supports") || pfx(p, (int)(q - p), "@layer") || pfx(p, (int)(q - p), "@container")) {
                if (pfx(p, (int)(q - p), "@container")) {
                    depth = 1;
                    for (p = q + 1; p < e && depth; p++) { if (*p == '{') depth++; else if (*p == '}') depth--; }
                } else p = q + 1;
            } else {
                depth = 1;
                for (p = q + 1; p < e && depth; p++) { if (*p == '{') depth++; else if (*p == '}') depth--; }
            }
            continue;
        }
        sel = p;
        while (p < e && *p != '{') p++;
        if (p >= e) break;
        sel_end = p;
        body = ++p;
        depth = 1;
        while (p < e && depth) {
            if (*p == '"' || *p == '\'') {
                char qc = *p++;
                while (p < e && *p != qc) p++;
                if (p < e) p++;
                continue;
            }
            if (*p == '{') depth++;
            else if (*p == '}') depth--;
            p++;
        }
        if (depth == 0) add_rules(sel, sel_end, body, p - 1);
    }
}

static const char ua_css[] =
    "html,body,div,section,article,header,footer,nav,main,aside,form,fieldset,address,center,details,summary,figure,"
    "figcaption,blockquote,dl,dt,dd,hgroup,menu,p,pre,ul,ol,h1,h2,h3,h4,h5,h6,hr,caption,tbody,thead,tfoot,legend{display:block}"
    "head,script,style,title,meta,link,template,base,option,datalist,area,param,source,track,dialog,video,audio,canvas,object,embed,map{display:none}"
    "table{display:table}tr{display:table-row}td,th{display:table-cell;padding:1px}li{display:list-item}"
    "img,input,button,textarea,select{display:inline-block}"
    "html{color:#000}body{margin:8px}"
    "h1{font-size:32px;font-weight:bold;margin:21px 0}h2{font-size:24px;font-weight:bold;margin:20px 0}"
    "h3{font-size:19px;font-weight:bold;margin:19px 0}h4{font-size:16px;font-weight:bold;margin:21px 0}"
    "h5{font-size:13px;font-weight:bold;margin:22px 0}h6{font-size:11px;font-weight:bold;margin:25px 0}"
    "p{margin:16px 0}blockquote{margin:16px 40px}ul,ol,menu{margin:16px 0;padding-left:40px}dl{margin:16px 0}dd{margin-left:40px}"
    "pre{margin:13px 0;white-space:pre;font-family:monospace}fieldset{margin:0 2px;padding:6px 12px;border:1px solid #c0c0c0}"
    "a{color:#0000ee;text-decoration:underline}b,strong,th{font-weight:bold}th{text-align:center}"
    "code,kbd,samp,tt{font-family:monospace}small{font-size:13px}sub,sup{font-size:12px}big{font-size:19px}"
    "u,ins{text-decoration:underline}mark{background:#ff0}center{text-align:center}"
    "hr{margin:8px 0;height:1px;background:#9a9a9a}"
    "button{background:#efefef;border:1px solid #767676;border-radius:3px;padding:2px 8px;text-align:center;color:#000}"
    "input{border:1px solid #767676;padding:2px 4px;background:#fff;width:170px;color:#000;border-radius:2px}"
    "textarea{border:1px solid #767676;padding:2px;background:#fff;width:240px;height:64px;color:#000;white-space:pre}"
    "select{border:1px solid #767676;padding:2px 4px;background:#fff;width:130px;height:22px;border-radius:3px;color:#000}"
    "img{max-width:100%}";

void css_reset(void)
{
    rule_count = 0;
    css_len = 0;
    var_count = 0;
    css_add(ua_css, (int)sizeof(ua_css) - 1);
}

/* ---------- cascata ---------- */

static int comp_match(const Comp *c, const Node *nd)
{
    int i, j;
    if (c->tag && c->tag != nd->tagh) return 0;
    if (c->id && c->id != nd->idh) return 0;
    for (i = 0; i < c->ncls; i++) {
        for (j = 0; j < nd->ncls && nd->cls[j] != c->cls[i]; j++) ;
        if (j == nd->ncls) return 0;
    }
    return 1;
}

static int rule_match(const Rule *r, int n)
{
    int k = r->n - 1, a;
    if (!comp_match(&r->c[k], &N[n])) return 0;
    a = N[n].parent;
    while (k > 0) {
        char comb = (char)r->c[k].comb;
        k--;
        if (comb == '>') {
            if (!a || !comp_match(&r->c[k], &N[a])) return 0;
            a = N[a].parent;
        } else {
            while (a && !comp_match(&r->c[k], &N[a])) a = N[a].parent;
            if (!a) return 0;
            a = N[a].parent;
        }
    }
    return 1;
}

static void style_init(Style *s, const Style *p)
{
    memset(s, 0, sizeof(*s));
    s->bg = NOCOLOR;
    s->bcolor = UNSETCOLOR;
    s->shrink = 1;
    if (p) {
        s->color = p->color; s->fsize = p->fsize; s->lineh = p->lineh; s->align = p->align; s->bold = p->bold;
        s->italic = p->italic; s->underline = p->underline; s->upper = p->upper; s->pre = p->pre;
        s->nowrap = p->nowrap; s->nolist = p->nolist; s->mono = p->mono; s->vis = p->vis;
    } else {
        s->color = 0x000000;
        s->fsize = 16;
    }
}

void cascade(int n, const char *hint, int hl, const char *inl, int il)
{
    Node *nd = &N[n];
    Style *s = &nd->st;
    const Style *p = nd->parent ? &N[nd->parent].st : 0;
    int matched[96], mc = 0, i, j, pfs = p ? p->fsize : 16;

    style_init(s, p);
    if (hl > 0) apply_decls(s, hint, hl, pfs);
    for (i = 0; i < rule_count && mc < 96; i++) {
        const Rule *r = &rules[i];
        if (r->c[r->n - 1].tag && r->c[r->n - 1].tag != nd->tagh) continue;
        if (rule_match(r, n)) matched[mc++] = i;
    }
    for (i = 1; i < mc; i++) {                                  /* ordine: specificita', poi posizione */
        int v = matched[i];
        for (j = i - 1; j >= 0 && rules[matched[j]].spec > rules[v].spec; j--) matched[j + 1] = matched[j];
        matched[j + 1] = v;
    }
    for (i = 0; i < mc; i++) apply_decls(s, css_pool + rules[matched[i]].decl, rules[matched[i]].dlen, pfs);
    if (il > 0) apply_decls(s, inl, il, pfs);
}
