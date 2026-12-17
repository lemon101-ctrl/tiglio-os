/* CSS: fogli di stile, selettori, variabili, @media, cascata e valori.
   Selettori supportati: tag, #id, .classe, combinazioni, discendente e figlio.
   SPDX-License-Identifier: MIT */
#include "dom.h"

#define MAX_RULES 30000
#define CSS_MAX   (2600 * 1024)
#define MAX_VARS  8000
#define VBUCKETS  2048

/* pc: 1 :first-child, 2 :last-child, 4 :nth-child(na n + nb), 8 :empty.
   not_*: un selettore semplice dentro :not(). */
typedef struct { u32 tag, id, cls[3]; u8 ncls, comb, pc, not_pc; signed char na, nb; u32 not_tag, not_cls, not_id; u16 attr[2], not_attr; } Comp;

/* [nome], [nome=valore], ~= |= ^= $= *= */
#define MAX_ASEL 20000
typedef struct { u32 name; u8 op, icase, vlen; char val[45]; } ASel;
static ASel asels[MAX_ASEL + 1];
static int asel_count;
int css_late;                           /* qualche regola guarda i fratelli che vengono dopo */
#define SEL_PARTS 6
typedef struct { Comp *c; u8 n; u16 media; int spec, decl, dlen; } Rule;   /* c: n parti dentro cpool */
#define MAX_COMPS 70000
static Comp cpool[MAX_COMPS], tmpc[SEL_PARTS];
static int ccount;
typedef struct { u32 h; int off, len, next; } Var;      /* valore dentro css_pool */

static Rule rules[MAX_RULES];
#define RBUCKETS 4096
static int rhead[RBUCKETS], rnext[MAX_RULES], rindexed = -1, runiv;
static u32 rkey[MAX_RULES];

static int rule_count;
int css_rule_count(void) { return rule_count; }
static char css_pool[CSS_MAX];
static int css_len;
static Var vars[MAX_VARS];
static int var_count, vhead[VBUCKETS];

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

/* calc(), min(), max(), clamp(): valori fatti di una parte in percentuale e una in pixel.
   pct in centesimi di punto (100% = 10000), px in centesimi di pixel. */
typedef struct { long long pct, px; int ok, num; } CalcV;
static const char *cp, *ce;
static int cfs;
static int parse_len(const char *s, int n, int fs, Len *out);
static CalcV c_expr(void);
static void c_skip(void) { while (cp < ce && (*cp == ' ' || *cp == '\t' || *cp == '\n' || *cp == '\r')) cp++; }
static int c_fn(const char *name)
{
    int n = str_len(name);
    if (ce - cp >= n && ieq(cp, n, name)) { cp += n; return 1; }
    return 0;
}
static long long c_resolve(CalcV v) { return v.px + v.pct * view_w / 100; }   /* in centesimi di pixel */
static CalcV c_factor(void)
{
    CalcV r = {0, 0, 1, 0};
    const char *start;
    Len l;
    c_skip();
    if (cp >= ce) { r.ok = 0; return r; }
    if (*cp == '(' || c_fn("calc(")) {
        if (*cp == '(') cp++;
        r = c_expr();
        c_skip();
        if (cp < ce && *cp == ')') cp++;
        return r;
    }
    if (c_fn("min(") || c_fn("max(") || c_fn("clamp(")) {
        int kind;                                       /* 0 min, 1 max, 2 clamp */
        CalcV a[3];
        int k = 0;
        if (cp[-4] == 'a' && cp[-3] == 'm' && cp[-2] == 'p') kind = 2;
        else kind = cp[-3] == 'i' ? 0 : 1;
        for (;;) {
            CalcV v = c_expr();
            if (k < 3) a[k++] = v;
            c_skip();
            if (cp < ce && *cp == ',') { cp++; continue; }
            if (cp < ce && *cp == ')') cp++;
            break;
        }
        if (!k) { r.ok = 0; return r; }
        if (kind == 2 && k == 3) {
            long long lo = c_resolve(a[0]), mid = c_resolve(a[1]), hi = c_resolve(a[2]);
            return mid < lo ? a[0] : mid > hi ? a[2] : a[1];
        }
        r = a[0];
        for (; k > 1; k--) {
            long long x = c_resolve(r), y = c_resolve(a[k - 1]);
            if (kind == 0 ? y < x : y > x) r = a[k - 1];
        }
        return r;
    }
    start = cp;
    while (cp < ce && *cp != ' ' && *cp != ')' && *cp != ',' && *cp != '*' && *cp != '/') cp++;
    {
        const char *q = start;
        int v;
        if (parse_num(&q, cp, &v) && q == cp) { r.num = 1; r.px = v; return r; }
    }
    if (!parse_len(start, (int)(cp - start), cfs, &l)) { r.ok = 0; return r; }
    if (l.k == 2) r.pct = l.v;
    else if (l.k == 1) r.px = (long long)l.v * 100;
    else r.ok = 0;
    return r;
}
static CalcV c_term(void)
{
    CalcV f = c_factor();
    for (;;) {
        CalcV g;
        int mul;
        c_skip();
        if (cp >= ce || (*cp != '*' && *cp != '/')) return f;
        mul = *cp++ == '*';
        g = c_factor();
        f.ok &= g.ok;
        if (mul && f.num && !g.num) { long long k = f.px; f = g; f.pct = f.pct * k / 100; f.px = f.px * k / 100; }
        else if (mul) { f.pct = f.pct * g.px / 100; f.px = f.px * g.px / 100; }
        else if (g.px) { f.pct = f.pct * 100 / g.px; f.px = f.px * 100 / g.px; }
    }
}
static CalcV c_expr(void)
{
    CalcV t = c_term();
    for (;;) {
        CalcV u;
        int plus;
        c_skip();
        if (cp + 1 >= ce || (*cp != '+' && *cp != '-') || (cp[1] != ' ' && cp[1] != '(')) return t;
        plus = *cp++ == '+';
        u = c_term();
        t.ok &= u.ok;
        t.pct += plus ? u.pct : -u.pct;
        t.px += plus ? u.px : -u.px;
        t.num = t.num && u.num;
    }
}

static int parse_calc(const char *s, int n, int fs, Len *out)
{
    const char *scp = cp, *sce = ce;
    int sfs = cfs;
    CalcV v;
    cp = s; ce = s + n; cfs = fs;
    v = c_factor();
    cp = scp; ce = sce; cfs = sfs;
    if (!v.ok) return 0;
    if (!v.pct) { out->k = 1; out->v = (int)(v.px / 100); }
    else if (!v.px) { out->k = 2; out->v = (int)v.pct; }
    else {                                   /* percento e pixel insieme */
        long long px = v.px / 100;
        if (px > 32767) px = 32767;
        if (px < -32767) px = -32767;
        out->k = 4;
        out->v = (int)(px * 65536 + (v.pct & 0xffff));
    }
    return 1;
}

static int parse_len(const char *s, int n, int fs, Len *out)
;
static void set_inset(Style *s, int i, const char *v, int vl, int fs)
{
    Len l;
    if (parse_len(v, vl, fs, &l) && l.k != 3) s->inset[i] = l;     /* auto: k 0, lato libero */
}
static int parse_len(const char *s, int n, int fs, Len *out)
{
    const char *p = s, *e = s + n;
    int v;
    out->v = 0;
    out->k = 0;
    if (n > 4 && (ieq(s, 5, "calc(") || ieq(s, 4, "min(") || ieq(s, 4, "max(") || (n > 6 && ieq(s, 6, "clamp("))))
        return parse_calc(s, n, fs, out);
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
    else if (*p == 'v' || ((*p == 'd' || *p == 's' || *p == 'l') && p + 1 < e && p[1] == 'v')) {   /* vw vh vmin vmax, dvh svh lvh... */
        const char *u = *p == 'v' ? p : p + 1;
        css_vunits = 1;                                         /* la pagina va ricalcolata se la finestra cambia */
        if (pfx(u, (int)(e - u), "vw") || pfx(u, (int)(e - u), "vi")) out->v = view_w * v / 10000;
        else if (pfx(u, (int)(e - u), "vh") || pfx(u, (int)(e - u), "vb")) out->v = view_h * v / 10000;
        else if (pfx(u, (int)(e - u), "vmin")) out->v = (view_w < view_h ? view_w : view_h) * v / 10000;
        else if (pfx(u, (int)(e - u), "vmax")) out->v = (view_w > view_h ? view_w : view_h) * v / 10000;
        else return 0;
    }
    else if (pfx(p, (int)(e - p), "ex") || pfx(p, (int)(e - p), "ch")) out->v = v * fs / 200;
    else if (pfx(p, (int)(e - p), "cm")) out->v = v * 38 / 100;
    else if (pfx(p, (int)(e - p), "mm")) out->v = v * 38 / 1000;
    else if (pfx(p, (int)(e - p), "in")) out->v = v * 96 / 100;
    else return 0;
    return 1;
}

static int len_px(Len l, int base)
{
    if (l.k == 4) return (int)((long long)base * (short)(l.v & 0xffff) / 10000) + (l.v >> 16);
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

/* b..e sta dentro css_pool: i valori restano li' */
static void collect_vars(const char *b, const char *e)
{
    const char *ns, *ne, *vs, *ve, *p = b;
    while (next_decl(&p, e, &ns, &ne, &vs, &ve)) {
        u32 h;
        int k, bk;
        if (ne - ns < 3 || ns[0] != '-' || ns[1] != '-' || ne - ns > 60 || ve - vs > 1000 || var_count >= MAX_VARS) continue;
        h = hash_name(ns, (int)(ne - ns), 0);
        bk = (int)(h & (VBUCKETS - 1));
        for (k = vhead[bk]; k; k = vars[k - 1].next)
            if (vars[k - 1].h == h) break;
        if (k) continue;                                /* vale la prima definizione */
        vars[var_count].h = h;
        vars[var_count].off = (int)(vs - css_pool);
        vars[var_count].len = (int)(ve - vs);
        vars[var_count].next = vhead[bk];
        vhead[bk] = ++var_count;
    }
}

static int self_ref(const char *v, int vl, const char *name, int nl);

static int global_var(const char *name, int nl)
{
    u32 h = hash_name(name, nl, 0);
    int k;
    for (k = vhead[h & (VBUCKETS - 1)]; k; k = vars[k - 1].next)
        if (vars[k - 1].h == h) return self_ref(css_pool + vars[k - 1].off, vars[k - 1].len, name, nl) ? -1 : k - 1;
    return -1;
}

/* Variabili per elemento: ogni elemento tiene le --nome delle sue regole, i figli le ereditano. */
#define NVAR_MAX 60000
typedef struct { u32 h; const char *v; int len, next; } NodeVar;
static NodeVar nvars[NVAR_MAX];
static int nvar_count, cas_node;

static void node_var_set(int n, const char *ns, int nl, const char *vs, int vl)
{
    u32 h = hash_name(ns, nl, 0);
    int k, a;
    for (k = N[n].vars; k; k = nvars[k - 1].next)
        if (nvars[k - 1].h == h) { nvars[k - 1].v = vs; nvars[k - 1].len = vl; return; }
    for (a = N[n].parent; a; a = N[a].parent) {         /* uguale a quella ereditata (regole come *{}): non serve */
        for (k = N[a].vars; k; k = nvars[k - 1].next)
            if (nvars[k - 1].h == h) break;
        if (k) {
            if (nvars[k - 1].v == vs && nvars[k - 1].len == vl) return;
            break;
        }
    }
    if (nvar_count >= NVAR_MAX) return;
    nvars[nvar_count].h = h;
    nvars[nvar_count].v = vs;
    nvars[nvar_count].len = vl;
    nvars[nvar_count].next = N[n].vars;
    N[n].vars = ++nvar_count;
}

/* vero se il valore usa la stessa variabile: un ciclo, che per il CSS non vale */
static int self_ref(const char *v, int vl, const char *name, int nl)
{
    int i;
    for (i = 0; i + 4 + nl <= vl; i++)
        if (v[i] == 'v' && v[i + 1] == 'a' && v[i + 2] == 'r' && v[i + 3] == '(') {
            int j = i + 4;
            while (j < vl && v[j] == ' ') j++;
            if (j + nl <= vl && ieq(v + j, nl, name) && (j + nl == vl || v[j + nl] == ',' || v[j + nl] == ')' || v[j + nl] == ' ')) {
                char tmp[64];
                memcpy(tmp, v + j, nl);
                tmp[nl] = 0;
                if (ieq(name, nl, tmp)) return 1;
            }
        }
    return 0;
}

static int node_var_find(const char *name, int nl, const char **v, int *vl)
{
    u32 h = hash_name(name, nl, 0);
    int a, k;
    for (a = cas_node; a; a = N[a].parent)
        for (k = N[a].vars; k; k = nvars[k - 1].next)
            if (nvars[k - 1].h == h) {
                if (self_ref(nvars[k - 1].v, nvars[k - 1].len, name, nl)) return -1;
                *v = nvars[k - 1].v; *vl = nvars[k - 1].len; return 1;
            }
    return 0;
}

static int ident(char c);

/* Sostituisce var(--nome, riserva) nel valore, come i browser: una variabile che non c'e', vale "initial"
   o contiene a sua volta un var() non valido fa usare la riserva; senza riserva tutto il valore non vale (-1). */
static int var_subst(const char *v, int vl, char *out, int max, int depth)
{
    int i = 0, o = 0;
    if (depth > 10) return -1;
    while (i < vl) {
        if (i + 4 <= vl && v[i] == 'v' && v[i + 1] == 'a' && v[i + 2] == 'r' && v[i + 3] == '(' &&
            (i == 0 || !ident(v[i - 1]))) {
            int j = i + 4, ne, k, d = 1, fb = -1, fbe = -1, r = -1, got;
            const char *nv = 0;
            int nvl = 0;
            while (j < vl && v[j] == ' ') j++;
            ne = j;
            while (ne < vl && v[ne] != ',' && v[ne] != ')' && v[ne] != ' ') ne++;
            for (k = ne; k < vl && d; k++) {                    /* fine del var(): parentesi bilanciate */
                if (v[k] == '(') d++;
                else if (v[k] == ')') { d--; if (!d) break; }
                else if (v[k] == ',' && d == 1 && fb < 0) fb = k + 1;
            }
            if (fb >= 0) { fbe = k; while (fb < fbe && v[fb] == ' ') fb++; }
            got = cas_node ? node_var_find(v + j, ne - j, &nv, &nvl) : 0;
            if (got > 0) {
                while (nvl > 0 && (*nv == ' ' || *nv == '\t' || *nv == '\n')) { nv++; nvl--; }
                if (nvl == 7 && ieq(nv, 7, "initial")) got = -1;      /* initial: come se non ci fosse */
            }
            if (got == 0 && (!cas_node || nvar_count >= NVAR_MAX)) {   /* solo se mancano le variabili per elemento */
                int g = global_var(v + j, ne - j);
                if (g >= 0) {
                    nv = css_pool + vars[g].off;
                    nvl = vars[g].len;
                    while (nvl > 0 && (*nv == ' ' || *nv == '\t' || *nv == '\n')) { nv++; nvl--; }
                    got = nvl == 7 && ieq(nv, 7, "initial") ? -1 : 1;
                }
            }
            if (got > 0) r = var_subst(nv, nvl, out + o, max - o, depth + 1);
            if (r < 0 && fb >= 0) r = var_subst(v + fb, fbe - fb, out + o, max - o, depth + 1);
            if (r < 0) return -1;
            o += r;
            i = k < vl ? k + 1 : vl;
        } else {
            if (o >= max - 1) return -1;
            out[o++] = v[i++];
        }
    }
    return o;
}

static int resolve_vars(const char *v, int vl, char *out, int max)
{
    int n = var_subst(v, vl, out, max - 1, 0);
    if (n < 0) { out[0] = 0; return -1; }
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
    {                                           /* conta il primo nome della lista */
        static const char *const serifs[] = {"serif", "georgia", "times", "libertine", "garamond", "palatino", "cambria",
                                             "merriweather", "playfair", "lora", "baskerville", "charter", "book antiqua",
                                             "source serif", "pt serif", "noto serif", "roboto slab", "crimson", 0};
        int end = 0, k, found = 0;
        while (end < vl && v[end] != ',') end++;
        for (i = 0; i < end && !found; i++) {
            if (pfx(v + i, end - i, "sans")) break;
            for (k = 0; serifs[k]; k++)
                if (pfx(v + i, end - i, serifs[k])) { found = 1; break; }
        }
        if (!mono) s->serif = (u8)found;
    }
}

static GridTpl gtpls[48];
static int gtpl_count;

const GridTpl *grid_tpl(int i) { return i >= 0 && i < gtpl_count ? &gtpls[i] : 0; }

/* grid-template-areas: "a a" "b c" ... ritorna 0 se non ci sono righe tra virgolette */
static void grid_areas(Style *s, const char *v, int vl)
{
    GridTpl t;
    const char *p = v, *e = v + vl;
    int i;
    memset(&t, 0, sizeof(t));
    while (p < e && t.rows < GT_MAX) {
        char qc;
        const char *q;
        int c = 0;
        while (p < e && *p != '"' && *p != '\'') p++;
        if (p >= e) break;
        qc = *p++;
        q = p;
        while (q < e && *q != qc) q++;
        while (p < q) {
            const char *b;
            while (p < q && (*p == ' ' || *p == '\t' || *p == '\n')) p++;
            if (p >= q) break;
            b = p;
            while (p < q && *p != ' ' && *p != '\t' && *p != '\n') p++;
            if (c < GT_MAX) t.name[t.rows][c++] = (p - b == 1 && *b == '.') ? 0 : hash_name(b, (int)(p - b), 0);
        }
        if (c > t.cols) t.cols = (u8)c;
        t.rows++;
        p = q + 1;
    }
    if (!t.rows) { s->gtpl = 0; return; }
    for (i = 0; i < gtpl_count; i++)
        if (!memcmp(&gtpls[i], &t, sizeof(t))) { s->gtpl = (u8)(i + 1); return; }
    if (gtpl_count >= 48) return;
    gtpls[gtpl_count] = t;
    s->gtpl = (u8)++gtpl_count;
}

/* grid-column: 2 / -1, span 3, 1 / span 2 ... */
static void grid_line(const char *v, int vl, signed char *a, signed char *b, u8 *span)
{
    const char *p = v, *e = v + vl;
    int side = 0;
    *a = *b = 0;
    *span = 0;
    while (p < e && side < 2) {
        int neg = 0, num = 0, has = 0, sp = 0;
        while (p < e && *p == ' ') p++;
        if (p + 4 <= e && ieq(p, 4, "span")) { sp = 1; p += 4; while (p < e && *p == ' ') p++; }
        if (p < e && *p == '-') { neg = 1; p++; }
        while (p < e && *p >= '0' && *p <= '9') { num = num * 10 + *p++ - '0'; has = 1; }
        if (num > 60) num = 60;
        if (sp) *span = (u8)(has ? num : 1);
        else if (has) { if (side == 0) *a = (signed char)(neg ? -num : num); else *b = (signed char)(neg ? -num : num); }
        while (p < e && *p != '/') p++;
        if (p < e) p++;
        side++;
    }
}

static void grid_columns(Style *s, const char *v, int vl, int fs)
{
    const char *p = v, *e = v + vl, *ts;
    int tn, k = 0;
    s->ncols = 0;
    s->gmin = 0;
    while (k < 8) {
        Len l;
        p = skipws(p, e);
        if (p < e && *p == '[') {                           /* nomi delle linee: [content-start] */
            while (p < e && *p != ']') p++;
            if (p < e) p++;
            continue;
        }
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
        if (pfx(ts, tn, "minmax(")) {                       /* minmax(min, max): conta il massimo */
            const char *q = ts + 7, *z;
            while (q < ts + tn && *q != ',') q++;
            q++;
            while (q < ts + tn && *q == ' ') q++;
            for (z = q; z < ts + tn && *z != ')'; z++) ;
            if (z - q >= 2 && z[-2] == 'f' && z[-1] == 'r') { l.k = 3; l.v = 100; }
            else if (parse_len(q, (int)(z - q), fs, &l) && l.k == 1) l.k = 6;
            else { l.k = 3; l.v = 100; }
            s->gcol[k++] = l;
            continue;
        }
        if (ieq(ts, tn, "auto") || ieq(ts, tn, "min-content") || ieq(ts, tn, "max-content") || pfx(ts, tn, "fit-content")) {
            l.k = 5; l.v = ieq(ts, tn, "auto"); s->gcol[k++] = l; continue;
        }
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
    {   /* proprieta' logiche (testo da sinistra a destra): margin-inline, padding-block, inline-size... */
        static const char *const one[][2] = {
            {"margin-inline-start", "margin-left"}, {"margin-inline-end", "margin-right"}, {"margin-block-start", "margin-top"},
            {"margin-block-end", "margin-bottom"}, {"padding-inline-start", "padding-left"}, {"padding-inline-end", "padding-right"},
            {"padding-block-start", "padding-top"}, {"padding-block-end", "padding-bottom"}, {"border-inline-start", "border-left"},
            {"border-inline-end", "border-right"}, {"border-block-start", "border-top"}, {"border-block-end", "border-bottom"},
            {"inline-size", "width"}, {"block-size", "height"}, {"min-inline-size", "min-width"}, {"max-inline-size", "max-width"},
            {"min-block-size", "min-height"}, {"max-block-size", "max-height"}, {"inset-inline-start", "left"}, {"inset-block-start", "top"}
        };
        static const char *const two[][3] = {
            {"margin-inline", "margin-left", "margin-right"}, {"margin-block", "margin-top", "margin-bottom"},
            {"padding-inline", "padding-left", "padding-right"}, {"padding-block", "padding-top", "padding-bottom"},
            {"border-inline", "border-left", "border-right"}, {"border-block", "border-top", "border-bottom"}
        };
        int k;
        if (nl > 6 && nl < 24) {
            for (k = 0; k < (int)(sizeof(one) / sizeof(one[0])); k++)
                if (IS(one[k][0])) { declare(s, one[k][1], str_len(one[k][1]), v, vl, pfs); return; }
            for (k = 0; k < (int)(sizeof(two) / sizeof(two[0])); k++)
                if (IS(two[k][0])) {
                    const char *a1 = v, *e1 = v + vl, *b1;
                    int d = 0;
                    if (k >= 4) {                               /* border-inline: stesso valore ai due lati */
                        declare(s, two[k][1], str_len(two[k][1]), v, vl, pfs);
                        declare(s, two[k][2], str_len(two[k][2]), v, vl, pfs);
                        return;
                    }
                    for (b1 = a1; b1 < e1 && (d || *b1 != ' '); b1++) { if (*b1 == '(') d++; else if (*b1 == ')') d--; }
                    declare(s, two[k][1], str_len(two[k][1]), a1, (int)(b1 - a1), pfs);
                    while (b1 < e1 && *b1 == ' ') b1++;
                    if (b1 < e1) declare(s, two[k][2], str_len(two[k][2]), b1, (int)(e1 - b1), pfs);
                    else declare(s, two[k][2], str_len(two[k][2]), a1, (int)(e1 - a1), pfs);
                    return;
                }
        }
    }
    if (IS("color")) { if (css_color(v, vl, s->color, &c)) s->color = c; }
    else if (IS("background-color")) {
        if (ieq(v, vl, "initial") || ieq(v, vl, "unset") || ieq(v, vl, "revert") || ieq(v, vl, "revert-layer")) s->bg = NOCOLOR;
        else if (css_color(v, vl, s->color, &c)) s->bg = c;
    } else if (IS("background") || IS("background-image")) {
        if (IS("background") && (ieq(v, vl, "none") || ieq(v, vl, "initial") || ieq(v, vl, "unset") || ieq(v, vl, "revert") ||
                                 ieq(v, vl, "0 0") || ieq(v, vl, "0"))) s->bg = NOCOLOR;
        bg_decl(s, v, vl);
    } else if (IS("display")) {
        if (ieq(v, vl, "flow-root")) s->bfc = 1;
        if (!pfx(v, vl, "-")) s->contents = (u8)ieq(v, vl, "contents");   /* display: contents: i figli prendono il suo posto */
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
    } else if (IS("position")) {                                 /* valori sconosciuti: si ignorano, come in Chrome */
        if (ieq(v, vl, "absolute")) { s->pos = 2; s->gone = 0; }      /* messo dal layout rispetto al contenitore posizionato */
        else if (ieq(v, vl, "fixed")) { s->pos = 3; s->gone = 1; }    /* barre e banner sopra la pagina: senza strati restano fuori */
        else if (ieq(v, vl, "static")) { s->pos = 0; s->gone = 0; }
        else if (ieq(v, vl, "relative")) { s->pos = 1; s->gone = 0; }
        else if (ieq(v, vl, "sticky") || ieq(v, vl, "-webkit-sticky")) { s->pos = 4; s->gone = 0; }
    } else if (IS("top") || IS("inset-block-start")) set_inset(s, 0, v, vl, fs);
    else if (IS("right") || IS("inset-inline-end")) set_inset(s, 1, v, vl, fs);
    else if (IS("bottom") || IS("inset-block-end")) set_inset(s, 2, v, vl, fs);
    else if (IS("left") || IS("inset-inline-start")) set_inset(s, 3, v, vl, fs);
    else if (IS("inset") || IS("inset-block") || IS("inset-inline")) {
        const char *p = v, *e = v + vl, *w[4];
        int wl[4], k = 0, i;
        while (p < e && k < 4) {
            while (p < e && *p == ' ') p++;
            if (p >= e) break;
            w[k] = p;
            while (p < e && *p != ' ') p++;
            wl[k] = (int)(p - w[k]);
            k++;
        }
        if (IS("inset-block")) { if (k) { set_inset(s, 0, w[0], wl[0], fs); set_inset(s, 2, w[k > 1], wl[k > 1], fs); } }
        else if (IS("inset-inline")) { if (k) { set_inset(s, 3, w[0], wl[0], fs); set_inset(s, 1, w[k > 1], wl[k > 1], fs); } }
        else if (k) {
            static const int pick[4][4] = {{0, 0, 0, 0}, {0, 1, 0, 1}, {0, 1, 2, 1}, {0, 1, 2, 3}};
            for (i = 0; i < 4; i++) set_inset(s, i, w[pick[k - 1][i]], wl[pick[k - 1][i]], fs);
        }
    } else if (IS("clip")) s->clipz = (u8)(vl > 5 && ieq(v, 5, "rect("));
    else if (IS("clip-path")) s->clipz = (u8)(vl >= 10 && (ieq(v, 10, "inset(50%)") || ieq(v, 10, "inset(100%")));
    else if (IS("z-index")) { s->zneg = (u8)(vl > 1 && v[0] == '-'); }
    else if (IS("text-indent")) {                              /* text-indent: -9999px: testo spostato fuori, resta il logo */
        if (parse_len(v, vl, fs, &l)) s->tihide = (u8)(l.k == 1 && l.v < -500);
    } else if (IS("visibility")) {
        if (ieq(v, vl, "hidden") || ieq(v, vl, "collapse")) s->vis = 1;
        else if (ieq(v, vl, "visible")) s->vis = 0;
    } else if (IS("opacity")) {
        const char *p = v;
        int o;
        if (parse_num(&p, v + vl, &o)) s->faded = (u8)(p < v + vl && *p == '%' ? o < 500 : o < 5);
    }
    else if (IS("overflow") || IS("overflow-x") || IS("overflow-y"))
        s->bfc = (u8)(ieq(v, vl, "hidden") || ieq(v, vl, "auto") || ieq(v, vl, "scroll") || ieq(v, vl, "clip") ||
                      (vl > 7 && (ieq(v, 6, "hidden") || ieq(v, 4, "auto"))));
    else if (IS("float")) s->flt = (u8)(ieq(v, vl, "left") ? 1 : ieq(v, vl, "right") ? 2 : 0);
    else if (IS("clear")) s->clear = (u8)(ieq(v, vl, "left") ? 1 : ieq(v, vl, "right") ? 2 : ieq(v, vl, "both") ? 3 : 0);
    else if (IS("text-align")) {
        if (ieq(v, vl, "-webkit-center") || ieq(v, vl, "-moz-center")) s->align = AL_WCENTER;
        else if (ieq(v, vl, "center")) s->align = AL_CENTER;
        else if (ieq(v, vl, "right") || ieq(v, vl, "end") || ieq(v, vl, "-webkit-right")) s->align = AL_RIGHT;
        else if (ieq(v, vl, "left") || ieq(v, vl, "start") || ieq(v, vl, "justify") || ieq(v, vl, "initial") ||
                 ieq(v, vl, "-webkit-left") || ieq(v, vl, "unset")) s->align = AL_LEFT;
    }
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
        if (ieq(v, vl, "pre") || ieq(v, vl, "pre-wrap") || ieq(v, vl, "break-spaces") || ieq(v, vl, "normal") ||
            ieq(v, vl, "nowrap") || ieq(v, vl, "pre-line")) {       /* -o-pre-wrap e simili: ignorati */
            s->pre = (u8)(ieq(v, vl, "pre") || ieq(v, vl, "pre-wrap") || ieq(v, vl, "break-spaces"));
            s->nowrap = (u8)ieq(v, vl, "nowrap");
        }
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
    else if (IS("grid-template-areas")) grid_areas(s, v, vl);
    else if (IS("grid-template")) {                     /* righe / colonne, con o senza aree */
        int sl;
        for (sl = 0; sl < vl && v[sl] != '/'; sl++) ;
        grid_areas(s, v, sl);
        if (sl < vl) grid_columns(s, v + sl + 1, vl - sl - 1, fs);
    }
    else if (IS("grid-area")) {
        int k;
        for (k = 0; k < vl && ident(v[k]); k++) ;
        if (k == vl && vl && !(v[0] >= '0' && v[0] <= '9')) s->garea = hash_name(v, vl, 0);
        else {                                          /* riga-inizio / colonna-inizio / riga-fine / colonna-fine */
            int nums[4] = {0, 0, 0, 0}, c = 0, neg = 0;
            for (k = 0; k < vl && c < 4; k++) {
                if (v[k] == '-') neg = 1;
                else if (v[k] >= '0' && v[k] <= '9') { int x = 0; while (k < vl && v[k] >= '0' && v[k] <= '9') x = x * 10 + v[k++] - '0'; nums[c++] = neg ? -x : x; neg = 0; k--; }
            }
            s->grs = (signed char)nums[0]; s->gcs = (signed char)nums[1]; s->gre = (signed char)nums[2]; s->gce = (signed char)nums[3];
        }
    }
    else if (IS("grid-column")) grid_line(v, vl, &s->gcs, &s->gce, &s->gcspan);
    else if (IS("grid-row")) grid_line(v, vl, &s->grs, &s->gre, &s->grspan);
    else if (IS("grid-column-start")) grid_line(v, vl, &s->gcs, &s->gce, &s->gcspan);
    else if (IS("grid-row-start")) grid_line(v, vl, &s->grs, &s->gre, &s->grspan);
#undef IS
}

/* vars: 1 registra solo le --nome dell'elemento, 0 applica solo le proprieta' normali */
static void apply_decls_mode(Style *s, const char *b, int len, int pfs, int vars_only)
{
    const char *p = b, *e = b + len, *ns, *ne, *vs, *ve;
    char tmp[1200];
    while (next_decl(&p, e, &ns, &ne, &vs, &ve)) {
        if (ne - ns >= 2 && ns[0] == '-' && ns[1] == '-') {
            if (vars_only && cas_node && ne - ns < 60) node_var_set(cas_node, ns, (int)(ne - ns), vs, (int)(ve - vs));
            continue;
        }
        if (vars_only) continue;
        if (ve - vs > 4) {
            const char *q;
            for (q = vs; q + 4 <= ve; q++)
                if (q[0] == 'v' && q[1] == 'a' && q[2] == 'r' && q[3] == '(') {
                    int n = resolve_vars(vs, (int)(ve - vs), tmp, sizeof(tmp));
                    if (n < 0) { vs = 0; break; }                   /* var() non valido: dichiarazione ignorata */
#ifdef WEBTEST
                    { extern int css_debug_node; extern int printf(const char *, ...);
                      if (cas_node == css_debug_node) printf("var %.*s: %.*s -> %s\n", (int)(ne - ns), ns, (int)(ve - vs), vs, tmp); }
#endif
                    declare(s, ns, (int)(ne - ns), tmp, n, pfs);
                    vs = 0;
                    break;
                }
            if (!vs) continue;
        }
        declare(s, ns, (int)(ne - ns), vs, (int)(ve - vs), pfs);
    }
}

static void apply_decls(Style *s, const char *b, int len, int pfs) { apply_decls_mode(s, b, len, pfs, 0); }

/* ---------- selettori e regole ---------- */

static int ident(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || (unsigned char)c >= 128;
}

/* :nth-child(): odd, even, 3, 2n+1, -n+3 */
static int parse_nth(const char *s, int n, Comp *c)
{
    const char *p = s, *e = s + n;
    int a = 0, b = 0, sign = 1, v = 0, has = 0;
    while (p < e && *p == ' ') p++;
    if (ieq(p, (int)(e - p), "odd")) { c->na = 2; c->nb = 1; return 1; }
    if (ieq(p, (int)(e - p), "even")) { c->na = 2; c->nb = 0; return 1; }
    if (p < e && (*p == '-' || *p == '+')) { sign = *p == '-' ? -1 : 1; p++; }
    while (p < e && *p >= '0' && *p <= '9') { v = v * 10 + *p++ - '0'; has = 1; }
    if (p < e && (*p == 'n' || *p == 'N')) {
        a = sign * (has ? v : 1);
        p++;
        while (p < e && *p == ' ') p++;
        if (p < e && (*p == '+' || *p == '-')) {
            sign = *p == '-' ? -1 : 1;
            p++;
            while (p < e && *p == ' ') p++;
            v = 0;
            while (p < e && *p >= '0' && *p <= '9') v = v * 10 + *p++ - '0';
            b = sign * v;
        }
    } else if (has) b = sign * v;
    else return 0;
    while (p < e && *p == ' ') p++;
    if (p != e || a > 100 || a < -100 || b > 120 || b < -120) return 0;
    c->na = (signed char)a;
    c->nb = (signed char)b;
    return 1;
}

/* :not() con un selettore semplice: tag, .classe, #id o una delle pseudo-classi sopra */
static int parse_not(const char *s, const char *e, Comp *c)
{
    while (s < e && *s == ' ') s++;
    while (e > s && e[-1] == ' ') e--;
    if (s >= e) return 0;
    if (*s == '.' || *s == '#') {
        const char *b = s + 1, *q = b;
        while (q < e && ident(*q)) q++;
        if (q != e || q == b) return 0;
        if (*s == '.') c->not_cls = hash_name(b, (int)(q - b), 0);
        else c->not_id = hash_name(b, (int)(q - b), 0);
        return 1;
    }
    if (*s == ':') {
        int len = (int)(e - s - 1);
        if (ieq(s + 1, len, "first-child")) c->not_pc = 1;
        else if (ieq(s + 1, len, "last-child")) { c->not_pc = 2; css_late = 1; }
        else if (ieq(s + 1, len, "only-child")) { c->not_pc = 3; css_late = 1; }
        else if (ieq(s + 1, len, "empty")) { c->not_pc = 8; css_late = 1; }
        else if (ieq(s + 1, len, "focus") || ieq(s + 1, len, "hover") || ieq(s + 1, len, "active") || ieq(s + 1, len, "focus-visible") ||
                 ieq(s + 1, len, "focus-within") || ieq(s + 1, len, "target") || ieq(s + 1, len, "visited") || ieq(s + 1, len, "disabled")) ;     /* qui nulla ha il fuoco o il mouse sopra: :not(...) e' sempre vero */
        else return 0;
        return 1;
    }
    {
        const char *q = s;
        while (q < e && ident(*q)) q++;
        if (q != e) return 0;
        c->not_tag = hash_name(s, (int)(e - s), 1);
        return 1;
    }
}

/* legge [ ... ] da s (che punta a '['): ritorna l'indice del selettore, 0 se non va, e sposta *ps dopo ']' */
static int parse_attr(const char **ps, const char *e)
{
    const char *s = *ps + 1, *nb, *vb = 0, *ve = 0;
    ASel a;
    int nl;
    memset(&a, 0, sizeof(a));
    while (s < e && *s == ' ') s++;
    nb = s;
    while (s < e && (ident(*s) || *s == ':')) s++;
    nl = (int)(s - nb);
    while (s < e && *s == ' ') s++;
    if (!nl || nl > 40) return 0;
    a.op = 1;
    if (s < e && *s != ']') {
        char o = *s;
        if (o == '=') { a.op = 2; s++; }
        else if (s + 1 < e && s[1] == '=') {
            a.op = o == '~' ? 3 : o == '|' ? 4 : o == '^' ? 5 : o == '$' ? 6 : o == '*' ? 7 : 0;
            if (!a.op) return 0;
            s += 2;
        } else return 0;
        while (s < e && *s == ' ') s++;
        if (s < e && (*s == '"' || *s == '\'')) {
            char q = *s++;
            vb = s;
            while (s < e && *s != q) s++;
            ve = s;
            if (s < e) s++;
        } else {
            vb = s;
            while (s < e && *s != ']' && *s != ' ') s++;
            ve = s;
        }
        while (s < e && *s == ' ') s++;
        if (s < e && (*s == 'i' || *s == 'I')) { a.icase = 1; s++; while (s < e && *s == ' ') s++; }
        else if (s < e && (*s == 's' || *s == 'S')) { s++; while (s < e && *s == ' ') s++; }
        if (ve - vb > 44) return 0;
        a.vlen = (u8)(ve - vb);
        memcpy(a.val, vb, a.vlen);
    }
    if (s >= e || *s != ']') return 0;
    *ps = s + 1;
    {
        char low[41];
        int k;
        for (k = 0; k < nl; k++) low[k] = lower(nb[k]);
        a.name = hash_name(low, nl, 1);
    }
    if (asel_count >= MAX_ASEL) return 0;
    asels[++asel_count] = a;
    return asel_count;
}

/* fine delle parentesi che si aprono in s (s punta a '(') */
static const char *paren_end(const char *s, const char *e)
{
    int d = 0;
    for (; s < e; s++) {
        if (*s == '(') d++;
        else if (*s == ')' && --d == 0) return s;
        else if (*s == '"' || *s == '\'') { char q = *s++; while (s < e && *s != q) s++; }
    }
    return 0;
}

static int sel_stop(char c) { return c == ' ' || c == '>' || c == '\n' || c == '\t' || c == '\r' || c == '+' || c == '~'; }

/* Una parte composta (tag.classe#id[attr]:pseudo): legge fino a uno spazio o combinatore */
static int parse_compound(const char **ps, const char *e, Comp *c, Rule *r)
{
    const char *s = *ps;
    while (s < e && !sel_stop(*s)) {
        if (*s == '*') { s++; continue; }
        if (*s == '#' || *s == '.') {
            char k = *s++;
            const char *b = s;
            while (s < e && ident(*s)) s++;
            if (s == b) return 0;
            if (k == '#') { c->id = hash_name(b, (int)(s - b), 0); r->spec += 10000; }
            else { if (c->ncls == 3) return 0; c->cls[c->ncls++] = hash_name(b, (int)(s - b), 0); r->spec += 100; }
        } else if (*s == '[') {
            int a = parse_attr(&s, e);
            if (!a) return 0;
            if (!c->attr[0]) c->attr[0] = (u16)a;
            else if (!c->attr[1]) c->attr[1] = (u16)a;
            else return 0;
            r->spec += 100;
        } else if (*s == ':') {
            const char *b = s + 1, *q;
            int len;
            if (b < e && *b == ':') return 0;
            for (q = b; q < e && ident(*q); q++) ;
            len = (int)(q - b);
            s = q;
            if (ieq(b, len, "root")) { c->tag = hash_name("html", 4, 1); r->spec += 1; }
            else if (ieq(b, len, "first-child")) { c->pc |= 1; r->spec += 100; }
            else if (ieq(b, len, "last-child")) { c->pc |= 2; r->spec += 100; css_late = 1; }
            else if (ieq(b, len, "only-child")) { c->pc |= 3; r->spec += 100; css_late = 1; }
            else if (ieq(b, len, "empty")) { c->pc |= 8; r->spec += 100; css_late = 1; }
            else if (ieq(b, len, "enabled")) r->spec += 100;            /* qui non c'e' nulla di disattivato */
            else if (ieq(b, len, "nth-child") && s < e && *s == '(') {
                const char *a0 = ++s;
                while (s < e && *s != ')') s++;
                if (s >= e || !parse_nth(a0, (int)(s - a0), c)) return 0;
                s++;
                c->pc |= 4;
                r->spec += 100;
            } else if (ieq(b, len, "not") && s < e && *s == '(') {
                const char *a0 = s + 1, *z = paren_end(s, e);
                if (!z) return 0;
                if (*a0 == '[' || (a0 < z && *a0 == ' ' && a0[1] == '[')) {
                    const char *t = a0;
                    while (*t == ' ') t++;
                    c->not_attr = (u16)parse_attr(&t, z);
                    if (!c->not_attr || t != z) return 0;
                } else if (!parse_not(a0, z, c)) return 0;
                s = z + 1;
                r->spec += 100;
            } else if ((ieq(b, len, "where") || ieq(b, len, "is") || ieq(b, len, "matches")) && s < e && *s == '(') {
                const char *a0 = s + 1, *z = paren_end(s, e), *t;
                int spec = r->spec, k;
                if (!z) return 0;
                for (t = a0; t < z; t++) if (*t == ',') return 0;          /* solo una scelta */
                while (a0 < z && *a0 == ' ') a0++;
                if (a0 >= z) return 0;                                      /* :is() vuoto: nessun elemento */
                t = a0;
                if (!parse_compound(&t, z, c, r)) return 0;
                for (k = 0; t + k < z; k++) if (t[k] != ' ') return 0;
                if (ieq(b, len, "where")) r->spec = spec;                  /* :where non pesa */
                s = z + 1;
            } else if (ieq(b, len, "link") || ieq(b, len, "any-link")) {   /* nessun link risulta visitato: niente cronologia */
                u32 a = hash_name("a", 1, 1);
                if (c->tag && c->tag != a) return 0;
                c->tag = a;
                r->spec += 100;
            } else return 0;                                            /* :visited, :hover, :focus...: non valgono */
            if (s < e && *s == '(') return 0;
        } else if (ident(*s)) {
            const char *b = s;
            if (c->tag || c->id || c->ncls) return 0;
            while (s < e && ident(*s)) s++;
            c->tag = hash_name(b, (int)(s - b), 1);
            r->spec += 1;
        } else return 0;
    }
    *ps = s;
    return 1;
}

static int parse_selector(const char *s, const char *e, Rule *r)
{
    int n = 0;
    char comb = ' ';
    r->spec = 0;
    r->c = tmpc;
    while (s < e) {
        Comp *c;
        while (s < e && (*s == ' ' || *s == '\n' || *s == '\t' || *s == '\r')) s++;
        if (s >= e) break;
        if (*s == '>' || *s == '+' || *s == '~') { comb = *s; s++; continue; }
        if (n == SEL_PARTS) {                   /* troppo lungo: contano le parti a destra */
            memcpy(&r->c[0], &r->c[1], sizeof(Comp) * (SEL_PARTS - 1));
            r->c[0].comb = 0;
            n--;
        }
        c = &r->c[n];
        memset(c, 0, sizeof(*c));
        c->comb = (u8)(n ? comb : 0);
        if (!parse_compound(&s, e, c, r)) return 0;
        n++;
        comb = ' ';
    }
    r->n = (u8)n;
    return n > 0;
}

/* @media: vero se la condizione vale per questa finestra (chiara, senza stampa). */
/* (width >= 1012px), (400px < width <= 700px): ritorna 1 se era un confronto, e in *ok se vale */
static int media_range(const char *s, int n, int *ok)
{
    const char *e = s + n, *ts[3];
    int tl[3], op[2], nt = 0, nop = 0, v[3], i;
    while (s < e) {
        while (s < e && *s == ' ') s++;
        if (s >= e) break;
        if (*s == '<' || *s == '>' || *s == '=') {
            int o = *s == '<' ? 1 : *s == '>' ? 3 : 5;
            s++;
            if (o != 5 && s < e && *s == '=') { o++; s++; }
            if (nop == 2 || nop != nt - 1) return 0;
            op[nop++] = o;
            continue;
        }
        if (nt == 3) return 0;
        ts[nt] = s;
        {
            int d = 0;                              /* calc( ... ) resta un pezzo solo */
            while (s < e && (d || (*s != ' ' && *s != '<' && *s != '>' && *s != '='))) {
                if (*s == '(') d++;
                else if (*s == ')' && d) d--;
                s++;
            }
        }
        tl[nt] = (int)(s - ts[nt]);
        nt++;
    }
    if (!nop || nt != nop + 1) return 0;
    for (i = 0; i < nt; i++) {
        Len l;
        if (ieq(ts[i], tl[i], "width")) v[i] = view_w;
        else if (ieq(ts[i], tl[i], "height")) v[i] = view_h;
        else if (parse_len(ts[i], tl[i], 16, &l) && l.k == 1) v[i] = l.v;
        else return 0;
    }
    *ok = 1;
    for (i = 0; i < nop; i++) {
        int a = v[i], b = v[i + 1], r;
        switch (op[i]) {
        case 1: r = a < b; break;
        case 2: r = a <= b; break;
        case 3: r = a > b; break;
        case 4: r = a >= b; break;
        default: r = a == b; break;
        }
        if (!r) *ok = 0;
    }
    return 1;
}

static int media_one(const char *q, int n)                     /* una parte della lista, senza virgole */
{
    int i, neg = 0;
    while (n && *q == ' ') { q++; n--; }
    if (pfx(q, n, "not ")) { neg = 1; q += 4; n -= 4; }
    for (i = 0; i < n; i++)
        if (q[i] == '(') {
            int j = i + 1, ok, d = 1;
            while (j < n && d) { if (q[j] == '(') d++; else if (q[j] == ')') d--; if (d) j++; }
            if (media_range(q + i + 1, j - i - 1, &ok) && !ok) return neg;
        }
    for (i = 0; i < n; i++) {
        if (pfx(q + i, n - i, "print") || pfx(q + i, n - i, "speech") || pfx(q + i, n - i, "dark") || pfx(q + i, n - i, "reduce") ||
            pfx(q + i, n - i, "hover: none") || pfx(q + i, n - i, "hover:none") || pfx(q + i, n - i, "pointer: coarse") ||
            pfx(q + i, n - i, "pointer:coarse") || pfx(q + i, n - i, "forced-colors: active") || pfx(q + i, n - i, "forced-colors:active") ||
            pfx(q + i, n - i, "inverted-colors") || pfx(q + i, n - i, "-webkit-min-device-pixel-ratio: 2") ||
            pfx(q + i, n - i, "min-resolution: 2") || pfx(q + i, n - i, "min-resolution:2") || pfx(q + i, n - i, "contrast: more")) return neg;
        if (pfx(q + i, n - i, "orientation")) {
            const char *p = q + i + 11;
            while (p < q + n && (*p == ':' || *p == ' ')) p++;
            if (pfx(p, (int)(q + n - p), "portrait") ? view_w > view_h : view_w < view_h) return neg;
        }
        if (pfx(q + i, n - i, "min-width") || pfx(q + i, n - i, "max-width") ||
            pfx(q + i, n - i, "min-height") || pfx(q + i, n - i, "max-height") ||
            pfx(q + i, n - i, "min-aspect-ratio") || pfx(q + i, n - i, "max-aspect-ratio")) {
            const char *p = q + i;
            int min = p[1] == 'i', w = p[4] == 'w' || p[4] == 'W', asp = p[4] == 'a', v;
            Len l;
            while (p < q + n && *p != ':') p++;
            p++;
            while (p < q + n && *p == ' ') p++;
            if (asp) {                                          /* min-aspect-ratio: 16/9 */
                int a = 0, b = 0;
                while (p < q + n && *p >= '0' && *p <= '9') a = a * 10 + *p++ - '0';
                while (p < q + n && (*p == ' ' || *p == '/')) p++;
                while (p < q + n && *p >= '0' && *p <= '9') b = b * 10 + *p++ - '0';
                if (a && b && view_h) { long long l1 = (long long)view_w * b, r1 = (long long)view_h * a; if (min ? l1 < r1 : l1 > r1) return neg; }
            } else if (parse_len(p, (int)(q + n - p), 16, &l) && l.k == 1) {
                v = l.v;
                if (w) { if (min ? view_w < v : view_w > v) return neg; }
                else { if (min ? view_h < v : view_h > v) return neg; }
            }
        }
    }
    return !neg;
}

static int media_ok(const char *q, int n)                      /* "a, b, c" e "a or b": basta che una sia vera */
{
    int i, d = 0, start = 0;
    for (i = 0; i <= n; i++) {
        int skip = -1;
        if (i == n) skip = 0;
        else if (q[i] == '(') d++;
        else if (q[i] == ')') { if (d) d--; }
        else if (!d && q[i] == ',') skip = 1;
        else if (!d && q[i] == ' ' && i + 4 <= n && ieq(q + i, 4, " or ")) skip = 4;
        if (skip >= 0) {
            if (media_one(q + start, i - start)) return 1;
            start = i + skip;
            if (skip) i = start - 1;
        }
    }
    return 0;
}

/* @media che dipendono dalla finestra: si valutano a ogni calcolo dello stile, non quando si legge il foglio */
#define MAX_MEDIA 6000
static struct { int off, len, parent; } medias[MAX_MEDIA + 1];
static int media_count, msp;
static u8 media_on[MAX_MEDIA + 1];
static u16 mid[6];
static const char *mend[6];
int css_gen, css_vunits;

int css_media_eval(void)
{
    int i, changed = 0;
    media_on[0] = 1;
    for (i = 1; i <= media_count; i++) {
        u8 v = (u8)(media_ok(css_pool + medias[i].off, medias[i].len) && media_on[medias[i].parent]);
        if (v != media_on[i]) changed = 1;
        media_on[i] = v;
    }
    return changed;
}

static int media_dynamic(const char *q, int n)
{
    int i;
    for (i = 0; i + 5 <= n; i++)
        if (pfx(q + i, n - i, "width") || pfx(q + i, n - i, "height") || pfx(q + i, n - i, "orientation") || pfx(q + i, n - i, "aspect")) return 1;
    return 0;
}

/* :is(a, b) x  ->  :is(a) x, :is(b) x  (anche :where, :matches, :-webkit-any). Ritorna 0 se non c'e' nulla da espandere. */
static int expand_is(const char *s, const char *e, char *out, int cap)
{
    const char *k;
    for (k = s; k + 4 < e; k++) {
        int pl = pfx(k, (int)(e - k), ":is(") ? 4 : pfx(k, (int)(e - k), ":where(") ? 7 : pfx(k, (int)(e - k), ":matches(") ? 9 :
                 pfx(k, (int)(e - k), ":-webkit-any(") ? 13 : 0;
        const char *a, *z, *c;
        int d = 0, o = 0, has = 0;
        if (!pl) continue;
        a = k + pl;
        for (z = a; z < e; z++) { if (*z == '(') d++; else if (*z == ')') { if (!d) break; d--; } else if (*z == ',' && !d) has = 1; }
        if (z >= e || !has) continue;
        for (c = a; c < z;) {                                   /* una copia per ogni alternativa */
            const char *ce = c;
            int dd = 0, n1 = (int)(k - s), n2, n3 = (int)(e - z);
            while (ce < z && (dd || *ce != ',')) { if (*ce == '(') dd++; else if (*ce == ')') dd--; ce++; }
            n2 = (int)(ce - c);
            if (o + n1 + pl + n2 + n3 + 2 >= cap) return 0;
            if (o) out[o++] = ',';
            memcpy(out + o, s, n1); o += n1;
            memcpy(out + o, k, pl); o += pl;
            memcpy(out + o, c, n2); o += n2;
            memcpy(out + o, z, n3); o += n3;
            c = ce < z ? ce + 1 : ce;
        }
        return o;
    }
    return 0;
}

static void add_rules_at(const char *sel, const char *sel_end, int off, int len, int lvl);

static void add_rules(const char *sel, const char *sel_end, const char *body, const char *body_end)
{
    int off, len = (int)(body_end - body);
    if (css_len + len + 1 >= CSS_MAX) return;
    off = css_len;
    memcpy(css_pool + css_len, body, len);
    css_len += len;
    css_pool[css_len++] = 0;
    collect_vars(css_pool + off, css_pool + off + len);
    add_rules_at(sel, sel_end, off, len, 0);
}

static void add_rules_at(const char *sel, const char *sel_end, int off, int len, int lvl)
{
    int i;
    const char *s = sel;
    for (i = 0; s <= sel_end && rule_count < MAX_RULES; i++) {
        const char *comma = s;
        int depth = 0;
        while (comma < sel_end && (depth || *comma != ',')) {
            if (*comma == '(') depth++;
            else if (*comma == ')' && depth) depth--;
            comma++;
        }
        if (lvl < 4) {                                          /* :is(a, b): si divide in piu' selettori */
            char ex[1024];
            int n = expand_is(s, comma, ex, sizeof(ex));
            if (n) { add_rules_at(ex, ex + n, off, len, lvl + 1); s = comma + 1; continue; }
        }
        if (parse_selector(s, comma, &rules[rule_count]) && ccount + rules[rule_count].n <= MAX_COMPS) {
            memcpy(cpool + ccount, tmpc, sizeof(Comp) * rules[rule_count].n);
            rules[rule_count].c = cpool + ccount;
            ccount += rules[rule_count].n;
            rules[rule_count].decl = off;
            rules[rule_count].dlen = len;
            rules[rule_count].media = msp ? mid[msp - 1] : 0;
            rule_count++;
        }
        s = comma + 1;
    }
}

/* toglie i commenti prima di leggere: dentro possono esserci apostrofi, graffe o perfino HTML */
#define STRIP_MAX (1536 * 1024)
static char strip_buf[STRIP_MAX];

static int strip_comments(const char *s, int n, char *out)
{
    int i = 0, o = 0;
    while (i < n) {
        char c = s[i];
        if (c == '/' && i + 1 < n && s[i + 1] == '*') {
            for (i += 2; i + 1 < n && !(s[i] == '*' && s[i + 1] == '/'); i++) ;
            i += 2;
            out[o++] = ' ';
        } else if (c == '"' || c == '\'') {
            out[o++] = s[i++];
            while (i < n && s[i] != c && s[i] != '\n') {
                if (s[i] == '\\' && i + 1 < n) out[o++] = s[i++];
                out[o++] = s[i++];
            }
            if (i < n) out[o++] = s[i++];
        } else out[o++] = s[i++];
    }
    return o;
}

static void css_parse(const char *p, int len);

/* ---------- CSS annidato: .a { color: red; & b { ... } .c { ... } @media (...) { ... } } ---------- */

#define NEST_MAX (256 * 1024)
static char nest_buf[NEST_MAX];
static int nest_top;

static const char *skip_str(const char *q, const char *e)
{
    char c = *q++;
    while (q < e && *q != c) { if (*q == '\\' && q + 1 < e) q++; q++; }
    return q < e ? q + 1 : q;
}

static int has_block(const char *b, const char *e)
{
    while (b < e) {
        if (*b == '"' || *b == '\'') { b = skip_str(b, e); continue; }
        if (*b == '{') return 1;
        b++;
    }
    return 0;
}

/* fine di un pezzo: ';' '{' o '}' fuori da parentesi e stringhe */
static const char *piece_end(const char *q, const char *e)
{
    int pd = 0;
    while (q < e) {
        if (*q == '"' || *q == '\'') { q = skip_str(q, e); continue; }
        if (*q == '(') pd++;
        else if (*q == ')' && pd) pd--;
        else if (!pd && (*q == ';' || *q == '{' || *q == '}')) break;
        q++;
    }
    return q;
}

static const char *block_end(const char *q, const char *e)    /* q dopo '{': ritorna dopo la '}' che chiude */
{
    int d = 1;
    while (q < e && d) {
        if (*q == '"' || *q == '\'') { q = skip_str(q, e); continue; }
        if (*q == '{') d++;
        else if (*q == '}') d--;
        q++;
    }
    return q;
}

static const char *next_part(const char *s, const char *e)    /* fine della parte, fino alla virgola di primo livello */
{
    int d = 0;
    while (s < e && (d || *s != ',')) {
        if (*s == '(' || *s == '[') d++;
        else if ((*s == ')' || *s == ']') && d) d--;
        s++;
    }
    return s;
}

/* genitore "a, b" + figlio "& x, y" -> "a x, b x, a y, b y" (con & al posto del genitore) */
static int nest_selector(const char *ps, const char *pe, const char *cs, const char *ce, char *out, int cap)
{
    int o = 0;
    const char *c = cs;
    while (c < ce) {
        const char *cend = next_part(c, ce), *pp = ps;
        const char *c0 = c, *c1 = cend;
        int amp = 0;
        const char *k;
        while (c0 < c1 && (*c0 == ' ' || *c0 == '\n' || *c0 == '\t' || *c0 == '\r')) c0++;
        while (c1 > c0 && (c1[-1] == ' ' || c1[-1] == '\n' || c1[-1] == '\t' || c1[-1] == '\r')) c1--;
        for (k = c0; k < c1; k++) if (*k == '&') amp = 1;
        while (pp < pe) {
            const char *pend = next_part(pp, pe), *p0 = pp, *p1 = pend;
            while (p0 < p1 && (*p0 == ' ' || *p0 == '\n' || *p0 == '\t' || *p0 == '\r')) p0++;
            while (p1 > p0 && (p1[-1] == ' ' || p1[-1] == '\n' || p1[-1] == '\t' || p1[-1] == '\r')) p1--;
            if (p1 > p0 && c1 > c0) {
                if (o && o < cap) out[o++] = ',';
                if (amp) {
                    for (k = c0; k < c1 && o < cap; k++) {
                        if (*k == '&') { int n = (int)(p1 - p0); if (o + n >= cap) return 0; memcpy(out + o, p0, n); o += n; }
                        else out[o++] = *k;
                    }
                } else {
                    int n = (int)(p1 - p0), m = (int)(c1 - c0);
                    if (o + n + m + 2 >= cap) return 0;
                    memcpy(out + o, p0, n); o += n;
                    out[o++] = ' ';
                    memcpy(out + o, c0, m); o += m;
                }
            }
            pp = pend < pe ? pend + 1 : pend;
        }
        c = cend < ce ? cend + 1 : cend;
    }
    return o < cap ? o : 0;
}

static void nest_rule(const char *sel, const char *se, const char *b, const char *e, int lvl)
{
    int top = nest_top, dlen = 0;
    char *decl;
    const char *p;
    if (lvl > 6 || nest_top + (int)(e - b) + 4 > NEST_MAX) return;
    decl = nest_buf + nest_top;
    nest_top += (int)(e - b) + 4;
    /* prima le dichiarazioni del genitore (valgono prima delle regole annidate) */
    for (p = b; p < e;) {
        const char *q;
        p = skipws(p, e);
        if (p >= e) break;
        q = piece_end(p, e);
        if (q < e && *q == '{') { p = block_end(q + 1, e); continue; }
        memcpy(decl + dlen, p, q - p);
        dlen += (int)(q - p);
        decl[dlen++] = ';';
        p = q < e ? q + 1 : q;
    }
    if (dlen) add_rules(sel, se, decl, decl + dlen);
    /* poi le regole annidate, in ordine */
    for (p = b; p < e;) {
        const char *q, *bb, *z;
        p = skipws(p, e);
        if (p >= e) break;
        q = piece_end(p, e);
        if (q >= e || *q != '{') { p = q < e ? q + 1 : q; continue; }
        bb = q + 1;
        z = block_end(bb, e);
        if (*p == '@') {
            int ql = (int)(q - p);
            if (pfx(p, ql, "@media")) {
                const char *mq = p + 6;
                int ml = ql - 6;
                if (media_dynamic(mq, ml) && media_count < MAX_MEDIA && msp < 6 && css_len + ml + 1 < CSS_MAX) {
                    int id = ++media_count;
                    medias[id].off = css_len;
                    medias[id].len = ml;
                    medias[id].parent = msp ? mid[msp - 1] : 0;
                    memcpy(css_pool + css_len, mq, ml);
                    css_len += ml;
                    css_pool[css_len++] = 0;
                    mid[msp] = (u16)id;
                    mend[msp++] = e + 1;                         /* lo toglie nest_rule, non il ciclo di fuori */
                    nest_rule(sel, se, bb, z - 1, lvl + 1);
                    msp--;
                } else if (media_ok(mq, ml)) nest_rule(sel, se, bb, z - 1, lvl + 1);
            } else if (pfx(p, ql, "@supports") || pfx(p, ql, "@layer")) nest_rule(sel, se, bb, z - 1, lvl + 1);
        } else {
            int cap = NEST_MAX - nest_top - 1, n;
            char *out = nest_buf + nest_top;
            if (cap > 8192) cap = 8192;
            n = cap > 16 ? nest_selector(sel, se, p, q, out, cap) : 0;
            if (n) {
                nest_top += n + 1;
                nest_rule(out, out + n, bb, z - 1, lvl + 1);
                nest_top -= n + 1;
            }
        }
        p = z;
    }
    nest_top = top;
}

void css_add(const char *p, int len)
{
    if (len > 0 && len <= STRIP_MAX) { len = strip_comments(p, len, strip_buf); p = strip_buf; }
    css_parse(p, len);
}

/* un foglio con media="...": si legge come se fosse dentro @media ... { } */
void css_add_media(const char *p, int len, const char *media)
{
    int ml = 0, o;
    while (media && media[ml]) ml++;
    while (ml && media[ml - 1] == ' ') ml--;
    if (!ml || ieq(media, ml, "all") || ieq(media, ml, "screen")) { css_add(p, len); return; }
    if (len <= 0 || len + ml + 16 > STRIP_MAX) { if (media_ok(media, ml)) css_add(p, len); return; }
    memcpy(strip_buf, "@media ", 7);
    memcpy(strip_buf + 7, media, ml);
    o = 7 + ml;
    strip_buf[o++] = '{';
    o += strip_comments(p, len, strip_buf + o);
    strip_buf[o++] = '}';
    css_parse(strip_buf, o);
}

static void css_parse(const char *p, int len)
{
    const char *e = p + len;
    msp = 0;
    while (p < e) {
        const char *sel, *sel_end, *body, *q;
        int depth;
        p = skipws(p, e);
        while (msp && p >= mend[msp - 1]) msp--;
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
                int ql = (int)(q - p - 6);
                if (media_dynamic(p + 6, ql) && media_count < MAX_MEDIA && msp < 6 && css_len + ql + 1 < CSS_MAX) {
                    const char *z;
                    int id = ++media_count;
                    medias[id].off = css_len;
                    medias[id].len = ql;
                    medias[id].parent = msp ? mid[msp - 1] : 0;
                    memcpy(css_pool + css_len, p + 6, ql);
                    css_len += ql;
                    css_pool[css_len++] = 0;
                    depth = 1;
                    for (z = q + 1; z < e && depth; z++) { if (*z == '{') depth++; else if (*z == '}') depth--; }
                    mid[msp] = (u16)id;
                    mend[msp++] = z - 1;                        /* la graffa che la chiude */
                    p = q + 1;
                } else if (media_ok(p + 6, ql)) p = q + 1;      /* il contenuto si legge come regole normali */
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
        if (depth == 0) {
            if (has_block(body, p - 1)) nest_rule(sel, sel_end, body, p - 1, 0);
            else add_rules(sel, sel_end, body, p - 1);
        }
    }
}

static const char ua_css[] =
    "html,body,div,section,article,header,footer,nav,main,aside,form,fieldset,address,center,details,summary,figure,"
    "figcaption,blockquote,dl,dt,dd,hgroup,menu,p,pre,ul,ol,h1,h2,h3,h4,h5,h6,hr,caption,tbody,thead,tfoot,legend{display:block}"
    "head,script,style,title,meta,link,template,base,option,datalist,area,param,source,track,dialog,video,audio,object,embed,map{display:none}"
    "table{display:table}tr{display:table-row}td,th{display:table-cell;padding:1px}li{display:list-item}"
    "img,canvas,input,button,textarea,select{display:inline-block}"
    "html{color:#000}body{margin:8px}"
    "h1{font-size:32px;font-weight:bold;margin:21px 0}h2{font-size:24px;font-weight:bold;margin:20px 0}"
    "h3{font-size:19px;font-weight:bold;margin:19px 0}h4{font-size:16px;font-weight:bold;margin:21px 0}"
    "h5{font-size:13px;font-weight:bold;margin:22px 0}h6{font-size:11px;font-weight:bold;margin:25px 0}"
    "p{margin:16px 0}blockquote{margin:16px 40px}ul,ol,menu{margin:16px 0;padding-left:40px}dl{margin:16px 0}dd{margin-left:40px}"
    "ul ul,ul ol,ol ul,ol ol,ul dl,ol dl,dl ul,dl ol,menu ul,ul menu,menu ol,ol menu,dl dl{margin-top:0;margin-bottom:0}"
    "pre{margin:13px 0;white-space:pre;font-family:monospace}fieldset{margin:0 2px;padding:6px 12px;border:1px solid #c0c0c0}"
    "a{color:#0000ee;text-decoration:underline}b,strong,th{font-weight:bold}th{text-align:center}"
    "code,kbd,samp,tt{font-family:monospace}small{font-size:13px}sub,sup{font-size:12px}big{font-size:19px}"
    "u,ins{text-decoration:underline}mark{background:#ff0}center{text-align:-webkit-center}"
    "hr{margin:8px 0;height:1px;background:#9a9a9a}"
    "button{background:#efefef;border:1px solid #767676;border-radius:3px;padding:2px 8px;text-align:center;color:#000}"
    "input{border:1px solid #767676;padding:2px 4px;background:#fff;width:170px;color:#000;border-radius:2px}"
    "textarea{border:1px solid #767676;padding:2px;background:#fff;width:240px;height:64px;color:#000;white-space:pre}"
    "select{border:1px solid #767676;padding:2px 4px;background:#fff;width:130px;height:22px;border-radius:3px;color:#000}"
    "img{max-width:100%}";

int css_inline_added;                   /* gli <style> della pagina sono gia' dentro (anteprima mentre arrivano i fogli) */
void css_reset(void)
{
    css_late = 0;
    css_inline_added = 0;
    rindexed = -1;
    ccount = 0;
    asel_count = 0;
    media_count = msp = css_vunits = 0;
    css_gen++;
    rule_count = 0;
    css_len = 0;
    var_count = 0;
    memset(vhead, 0, sizeof(vhead));
    css_add(ua_css, (int)sizeof(ua_css) - 1);
}

/* ---------- cascata ---------- */

static int prev_elem(int n)
{
    int c, last = 0;
    if (!N[n].parent) return 0;
    for (c = N[N[n].parent].first; c && c != n; c = N[c].next)
        if (N[c].kind == K_ELEM) last = c;
    return last;
}

static int next_elem(int n)
{
    int c;
    for (c = N[n].next; c; c = N[c].next)
        if (N[c].kind == K_ELEM) return c;
    return 0;
}

/* vero se l'elemento ha tutte le pseudo-classi in pc */
static int pc_match(int pc, int n, const Comp *c)
{
    if ((pc & 1) && prev_elem(n)) return 0;
    if ((pc & 2) && next_elem(n)) return 0;
    if (pc & 4) {
        int k = 1, p = n, a = c->na, b = c->nb;
        while ((p = prev_elem(p)) != 0) k++;
        if (a == 0) { if (k != b) return 0; }
        else if ((k - b) % a != 0 || (k - b) / a < 0) return 0;
    }
    if (pc & 8) {
        int ch;
        for (ch = N[n].first; ch; ch = N[ch].next)
            if (N[ch].kind == K_ELEM || N[ch].tlen) return 0;
    }
    return 1;
}

static int ci_eq(const char *a, const char *b, int n, int ic)
{
    while (n--) { if (ic ? lower(*a) != lower(*b) : *a != *b) return 0; a++; b++; }
    return 1;
}

static int attr_match(int idx, int n)
{
    const ASel *a = &asels[idx];
    const char *p;
    if (!N[n].attrs) return 0;
    for (p = P + N[n].attrs; *p;) {
        const char *k = p, *v, *ve;
        while (*p && *p != 1) p++;
        if (!*p) return 0;
        v = ++p;
        while (*p) p++;
        ve = p++;
        if (hash_name(k, (int)(v - 1 - k), 1) != a->name) continue;
        {
            int vl = (int)(ve - v), L = a->vlen, i;
            switch (a->op) {
            case 1: return 1;
            case 2: return vl == L && ci_eq(v, a->val, L, a->icase);
            case 4: return (vl == L || (vl > L && v[L] == '-')) && ci_eq(v, a->val, L, a->icase);
            case 5: return L && vl >= L && ci_eq(v, a->val, L, a->icase);
            case 6: return L && vl >= L && ci_eq(ve - L, a->val, L, a->icase);
            case 7:
                for (i = 0; L && i + L <= vl; i++) if (ci_eq(v + i, a->val, L, a->icase)) return 1;
                return 0;
            case 3:
                for (i = 0; i < vl;) {
                    int j = i;
                    while (j < vl && v[j] != ' ') j++;
                    if (j - i == L && ci_eq(v + i, a->val, L, a->icase)) return 1;
                    i = j + 1;
                }
                return 0;
            }
            return 0;
        }
    }
    return 0;
}

static int comp_match(const Comp *c, int n)
{
    const Node *nd = &N[n];
    int i, j;
    if (c->tag && c->tag != nd->tagh) return 0;
    if (c->id && c->id != nd->idh) return 0;
    for (i = 0; i < c->ncls; i++) {
        for (j = 0; j < nd->ncls && nd->cls[j] != c->cls[i]; j++) ;
        if (j == nd->ncls) return 0;
    }
    if (c->pc && !pc_match(c->pc, n, c)) return 0;
    if (c->attr[0] && !attr_match(c->attr[0], n)) return 0;
    if (c->attr[1] && !attr_match(c->attr[1], n)) return 0;
    if (c->not_attr && attr_match(c->not_attr, n)) return 0;
    if (c->not_tag && c->not_tag == nd->tagh) return 0;
    if (c->not_id && c->not_id == nd->idh) return 0;
    if (c->not_cls) for (j = 0; j < nd->ncls; j++) if (nd->cls[j] == c->not_cls) return 0;
    if (c->not_pc && pc_match(c->not_pc, n, c)) return 0;
    return 1;
}

static int rule_match(const Rule *r, int n)
{
    int k = r->n - 1, cur = n;
    if (!comp_match(&r->c[k], n)) return 0;
    while (k > 0) {
        char comb = (char)r->c[k].comb;
        int a;
        k--;
        if (comb == '>') {
            a = N[cur].parent;
            if (!a || !comp_match(&r->c[k], a)) return 0;
        } else if (comb == '+') {
            a = prev_elem(cur);
            if (!a || !comp_match(&r->c[k], a)) return 0;
        } else if (comb == '~') {
            for (a = prev_elem(cur); a && !comp_match(&r->c[k], a); a = prev_elem(a)) ;
            if (!a) return 0;
        } else {
            for (a = N[cur].parent; a && !comp_match(&r->c[k], a); a = N[a].parent) ;
            if (!a) return 0;
        }
        cur = a;
    }
    return 1;
}

/* document.querySelectorAll: gli elementi dentro root (0 tutta la pagina), in ordine,
   che corrispondono a uno dei selettori separati da virgole. Ritorna quanti, -1 se il selettore non vale. */
int css_select(const char *sel, int root, int *out, int max)
{
    static Comp parts[8][SEL_PARTS];
    static u8 np[8];
    int nsel = 0, found = 0, n, i, keep = asel_count;
    const char *s = sel;
    while (*s && nsel < 8) {
        const char *b = s;
        int depth = 0;
        Rule r;
        while (*s && (depth || *s != ',')) { if (*s == '(' || *s == '[') depth++; else if ((*s == ')' || *s == ']') && depth) depth--; s++; }
        if (!parse_selector(b, s, &r)) { asel_count = keep; return -1; }
        memcpy(parts[nsel], r.c, sizeof(Comp) * r.n);
        np[nsel++] = r.n;
        if (*s == ',') s++;
    }
    for (n = 2; n < nnodes && found < max; n++) {
        int a;
        if (N[n].kind != K_ELEM) continue;
        if (root) { for (a = N[n].parent; a && a != root; a = N[a].parent) ; if (!a) continue; }
        else { for (a = n; a && a != 1; a = N[a].parent) ; if (!a) continue; }    /* staccati: no */
        for (i = 0; i < nsel; i++) {
            Rule r;
            r.c = parts[i];
            r.n = np[i];
            if (rule_match(&r, n)) { out[found++] = n; break; }
        }
    }
    asel_count = keep;
    return found;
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
        s->nowrap = p->nowrap; s->nolist = p->nolist; s->mono = p->mono; s->vis = p->vis; s->tihide = p->tihide; s->serif = p->serif;
    } else {
        s->color = 0x000000;
        s->fsize = 16;
    }
}

/* Indice delle regole per la parte piu' a destra del selettore: #id, .classe, tag o nessuno.
   Cosi' ogni elemento prova solo le regole che possono riguardarlo. */

static void rule_index(void)
{
    int i, b;
    if (rindexed == rule_count) return;
    for (b = 0; b < RBUCKETS; b++) rhead[b] = -1;
    runiv = -1;
    for (i = rule_count - 1; i >= 0; i--) {             /* all'indietro: le catene restano in ordine */
        const Comp *c = &rules[i].c[rules[i].n - 1];
        u32 k = c->id ? c->id : c->ncls ? c->cls[0] : c->tag;
        rkey[i] = k;
        if (!k) { rnext[i] = runiv; runiv = i; continue; }
        b = (int)(k & (RBUCKETS - 1));
        rnext[i] = rhead[b];
        rhead[b] = i;
    }
    rindexed = rule_count;
}

static int cand_add(int *cand, int nc, int list, u32 key)
{
    for (; list >= 0 && nc < 1500; list = rnext[list])
        if (rkey[list] == key) cand[nc++] = list;
    return nc;
}

void cascade(int n, const char *hint, int hl, const char *inl, int il)
{
    Node *nd = &N[n];
    Style *s = &nd->st;
    const Style *p = nd->parent ? &N[nd->parent].st : 0;
    static int cand[1500];
    int matched[200], mc = 0, i, j, pfs = p ? p->fsize : 16, nc = 0;

    style_init(s, p);
    if (n == 1) nvar_count = gtpl_count = 0;                     /* pagina nuova */
    nd->vars = 0;
    cas_node = n;
    if (hl > 0) apply_decls(s, hint, hl, pfs);
    rule_index();
    nc = cand_add(cand, nc, runiv, 0);
    if (nd->idh) nc = cand_add(cand, nc, rhead[nd->idh & (RBUCKETS - 1)], nd->idh);
    for (i = 0; i < nd->ncls; i++) {
        for (j = 0; j < i && nd->cls[j] != nd->cls[i]; j++) ;
        if (j == i) nc = cand_add(cand, nc, rhead[nd->cls[i] & (RBUCKETS - 1)], nd->cls[i]);
    }
    nc = cand_add(cand, nc, rhead[nd->tagh & (RBUCKETS - 1)], nd->tagh);
    for (i = 1; i < nc; i++) {                                  /* in ordine di foglio */
        int v = cand[i];
        for (j = i - 1; j >= 0 && cand[j] > v; j--) cand[j + 1] = cand[j];
        cand[j + 1] = v;
    }
    for (i = 0; i < nc && mc < 200; i++) {
        const Rule *r = &rules[cand[i]];
        if (i && cand[i] == cand[i - 1]) continue;
        if (r->c[r->n - 1].tag && r->c[r->n - 1].tag != nd->tagh) continue;
        if (r->media && !media_on[r->media]) continue;
        if (rule_match(r, n)) matched[mc++] = cand[i];
    }
    for (i = 1; i < mc; i++) {                                  /* ordine: specificita', poi posizione */
        int v = matched[i];
        for (j = i - 1; j >= 0 && rules[matched[j]].spec > rules[v].spec; j--) matched[j + 1] = matched[j];
        matched[j + 1] = v;
    }
    for (i = 0; i < mc; i++) apply_decls_mode(s, css_pool + rules[matched[i]].decl, rules[matched[i]].dlen, pfs, 1);
    if (il > 0) apply_decls_mode(s, inl, il, pfs, 1);         /* prima le variabili, poi chi le usa */
    for (i = 0; i < mc; i++) {
#ifdef WEBTEST
        {
            extern int css_debug_node;
            extern int printf(const char *, ...);
            if (n == css_debug_node) printf("regola %d spec %d: %.*s\n", matched[i], rules[matched[i]].spec, rules[matched[i]].dlen, css_pool + rules[matched[i]].decl);
        }
#endif
        apply_decls(s, css_pool + rules[matched[i]].decl, rules[matched[i]].dlen, pfs);
    }
    if (il > 0) apply_decls(s, inl, il, pfs);
    cas_node = 0;
}
