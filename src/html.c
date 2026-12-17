/* HTML -> albero (DOM) con gli stili gia' calcolati. L'impaginazione e'
   in layout.c. SPDX-License-Identifier: MIT */
#include "dom.h"

#define DEPTH 70

Doc *D;
Node *N;
char *P;
int nnodes, plen;
int view_w = 1040, view_h = 600;
static int quirks;                                              /* pagina senza <!DOCTYPE>: Chrome la tratta alla vecchia maniera */

#define starts url_starts

int url_starts(const char *s, const char *prefix)
{
    while (*prefix)
        if (lower(*s++) != *prefix++) return 0;
    return 1;
}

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
    {                                           /* data:, blob:, mailto:...: hanno gia' il loro schema */
        int k = 0;
        while ((href[k] >= 'a' && href[k] <= 'z') || (href[k] >= 'A' && href[k] <= 'Z') || (k && ((href[k] >= '0' && href[k] <= '9') || href[k] == '+' || href[k] == '-' || href[k] == '.'))) k++;
        if (k > 1 && href[k] == ':') { str_copy(to, href, URL_MAX); return; }
    }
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
        else for (cut = end; cut > host_end && base[cut - 1] != '/'; cut--) ;
    }
    for (i = 0; i < cut && i < URL_MAX - 2; i++) to[i] = base[i];
    to[i] = 0;
    if ((href[0] != '/' && href[0] != '?') && (!i || to[i - 1] != '/')) append(to, "/", URL_MAX);
    append(to, href, URL_MAX);
}

/* ---------- lettura dei tag ---------- */

/* Copia il valore dell'attributo "name" del tag [tag, end). */
static int decode(const char **p, char *out);
static int attribute(const char *tag, const char *end, const char *name, char *out, int max)
{
    int n = str_len(name), i = 0;
    const char *p = tag;
    out[0] = 0;
    while (p < end && *p != ' ' && *p != '\n' && *p != '\t') p++;
    while (p < end) {
        const char *key;
        char quote = 0;
        int match;
        while (p < end && (*p == ' ' || *p == '\n' || *p == '\r' || *p == '\t' || *p == '/')) p++;
        key = p;
        while (p < end && *p != '=' && *p != ' ' && *p != '\n' && *p != '\t') p++;
        match = p - key == n && starts(key, name);
        if (p >= end || *p != '=') continue;
        p++;
        if (*p == '"' || *p == '\'') quote = *p++;
        while (p < end && (quote ? *p != quote : *p != ' ' && *p != '\n' && *p != '\t')) {
            if (match && i < max - 1) {
                if (*p == '&') {                                /* entita': il carattere in UTF-8 */
                    char tmp[4];
                    const char *q = p;
                    int k = decode(&q, tmp);
                    if (i + k < max) { memcpy(out + i, tmp, k); i += k; }
                    p = q;
                    continue;
                }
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

char html_sheet_media[64][48];                                  /* l'attributo media di ogni foglio trovato */

int html_stylesheets(const char *p, const char *base, char urls[][URL_MAX], int max)
{
    int n = 0;
    for (; *p && n < max; p++)
        if (*p == '<' && tag_is(p + 1, "link")) {
            const char *end = tag_end(p + 1);
            char rel[32], href[URL_MAX], media[48];
            attribute(p + 1, end, "rel", rel, sizeof(rel));
            attribute(p + 1, end, "media", media, sizeof(media));
            if (starts(rel, "stylesheet") && !starts(media, "print") && attribute(p + 1, end, "href", href, URL_MAX) && href[0]) {
                /* temi ad alto contrasto e per daltonici: non servono. Quelli scuri si tengono,
                   perche' alcune parti (come l'intestazione di GitHub) li usano anche col tema chiaro */
                int k, skip = 0;
                for (k = 0; href[k]; k++)
                    if (starts(href + k, "high_contrast") || starts(href + k, "high-contrast") ||
                        starts(href + k, "colorblind") || starts(href + k, "tritanopia")) skip = 1;
                if (!skip) {
                    if (n < 64) str_copy(html_sheet_media[n], media, sizeof(html_sheet_media[n]));
                    url_absolute(urls[n++], base, href);
                }
            }
        }
    return n;
}

/* C'e' l'attributo senza valore (nomodule, async)? */
static int has_flag(const char *tag, const char *end, const char *name)
{
    int n = str_len(name);
    const char *p = tag;
    while (p < end && *p != ' ' && *p != '\n' && *p != '\t') p++;
    while (p < end) {
        const char *key;
        while (p < end && (*p == ' ' || *p == '\n' || *p == '\r' || *p == '\t' || *p == '/')) p++;
        key = p;
        while (p < end && *p != '=' && *p != ' ' && *p != '\n' && *p != '\t' && *p != '/') p++;
        if (p - key == n && starts(key, name)) return 1;
        if (p < end && *p == '=') {
            char quote = 0;
            p++;
            if (*p == '"' || *p == '\'') quote = *p++;
            while (p < end && (quote ? *p != quote : *p != ' ' && *p != '\n' && *p != '\t')) p++;
            if (quote && p < end) p++;
        }
    }
    return 0;
}

/* <script>: in ordine, quelli esterni con l'indirizzo, quelli nella pagina con posizione e lunghezza del codice.
   JavaScript classico, moduli (type=module) e mappe degli import; i dati (JSON, modelli) restano fuori,
   e anche gli script nomodule, che servono solo ai browser senza moduli. */
static int hexd(char c);
static int b64v(char c)
{
    return c >= 'A' && c <= 'Z' ? c - 'A' : c >= 'a' && c <= 'z' ? c - 'a' + 26 : c >= '0' && c <= '9' ? c - '0' + 52 :
           c == '+' || c == '-' ? 62 : c == '/' || c == '_' ? 63 : -1;
}

/* data:[tipo][;base64],dati -> i byte veri in out. */
int data_url_decode(const char *url, char *out, int max)
{
    const char *p = url + 5, *comma;
    int b64 = 0, n = 0;
    if (!starts(url, "data:")) return -1;
    for (comma = p; *comma && *comma != ','; comma++) ;
    if (!*comma) return -1;
    for (; p < comma; p++) if (*p == ';' && starts(p + 1, "base64")) b64 = 1;
    p = comma + 1;
    if (!b64) {
        while (*p && n < max) {
            if (*p == '%' && hexd(p[1]) >= 0 && hexd(p[2]) >= 0) { out[n++] = (char)(hexd(p[1]) * 16 + hexd(p[2])); p += 3; }
            else out[n++] = *p++;
        }
        return n;
    }
    {
        u32 acc = 0;
        int bits = 0;
        for (; *p && n < max; p++) {
            int v = b64v(*p);
            if (*p == '%' && p[1] == '3' && (p[2] == 'D' || p[2] == 'd')) break;
            if (v < 0) continue;
            acc = (acc << 6) | (u32)v;
            bits += 6;
            if (bits >= 8) { bits -= 8; out[n++] = (char)((acc >> bits) & 255); }
        }
    }
    return n;
}

int html_scripts(const char *html, const char *base, HtmlScript *out, int max)
{
    const char *p = html;
    int n = 0;
    for (; *p && n < max; p++)
        if (*p == '<' && (p[1] == 's' || p[1] == 'S') && tag_is(p + 1, "script")) {
            const char *end = tag_end(p + 1), *code, *q;
            char type[48], src[URL_MAX];
            type[0] = 0;
            attribute(p + 1, end, "type", type, sizeof(type));
            if (!*end) break;
            code = end + 1;
            for (q = code; *q && !(q[0] == '<' && q[1] == '/' && starts(q + 2, "script")); q++) ;
            {
                int kind = -1;
                if (!type[0] || starts(type, "text/javascript") || starts(type, "application/javascript") ||
                    starts(type, "text/ecmascript") || starts(type, "application/x-javascript"))
                    kind = has_flag(p + 1, end, "nomodule") ? -1 : 0;
                else if (str_eq(type, "module")) kind = 1;
                else if (str_eq(type, "importmap")) kind = 2;
                if (kind < 0) { p = *q ? q : q - 1; continue; }
                HtmlScript *s = &out[n];
                s->kind = (u8)kind;
                s->src[0] = 0;
                s->at = (int)(code - html);
                s->len = (int)(q - code);
                s->data = 0;
                if (kind != 2 && attribute(p + 1, end, "src", src, URL_MAX) && src[0]) {
                    if (starts(src, "data:")) {             /* il codice e' nell'indirizzo stesso */
                        static char raw[512 * 1024];
                        int dl;
                        attribute(p + 1, end, "src", raw, sizeof(raw));
                        s->data = kmalloc(sizeof(raw));
                        dl = s->data ? data_url_decode(raw, s->data, sizeof(raw) - 1) : -1;
                        if (dl < 0) { kfree(s->data); s->data = 0; }
                        else s->data[dl] = 0;
                        s->len = 0;
                    } else { url_absolute(s->src, base, src); s->len = 0; }
                }
                if (s->src[0] || s->len > 0 || s->data) n++;
            }
            p = *q ? q : q - 1;
        }
    return n;
}

/* ---------- testo ---------- */

static int hexd(char c)
{
    c = lower(c);
    return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

static int exact_prefix(const char *s, const char *pre)        /* le entita' distinguono maiuscole e minuscole */
{
    while (*pre) if (*s++ != *pre++) return 0;
    return 1;
}

/* Legge un'entita' o un carattere e lo scrive in UTF-8 in out (al massimo 4 byte); ritorna quanti byte.
   Un byte che non forma UTF-8 valido viene da una pagina in windows-1252 / Latin-1 e si converte. */
static int decode(const char **p, char *out)
{
    const unsigned char *s = (const unsigned char *)*p;
    static const struct { const char *name; u16 value; } entity[] = {
        {"&amp;", 38}, {"&lt;", 60}, {"&gt;", 62}, {"&quot;", 34}, {"&nbsp;", 160}, {"&mdash;", 8212}, {"&ndash;", 8211},
        {"&rdquo;", 8221}, {"&ldquo;", 8220}, {"&hellip;", 8230}, {"&euro;", 8364}, {"&equiv;", 8801}, {"&rarr;", 8594},
        {"&larr;", 8592}, {"&harr;", 8596}, {"&uarr;", 8593}, {"&darr;", 8595}, {"&le;", 8804}, {"&ge;", 8805},
        {"&ne;", 8800}, {"&minus;", 8722}, {"&thinsp;", 8201}, {"&ensp;", 8194}, {"&emsp;", 8195}, {"&sbquo;", 8218},
        {"&bdquo;", 8222}, {"&Prime;", 8243}, {"&trade;", 8482}, {"&dagger;", 8224}, {"&lsaquo;", 8249}, {"&rsaquo;", 8250},
        {"&lowast;", 8727}, {"&approx;", 8776}, {"&sim;", 8764}, {"&infin;", 8734}, {"&check;", 10003}, {"&star;", 9734},
        {"&colon;", 58}, {"&comma;", 44}, {"&period;", 46}, {"&excl;", 33}, {"&num;", 35}, {"&dollar;", 36},
        {"&percnt;", 37}, {"&lpar;", 40}, {"&rpar;", 41}, {"&ast;", 42}, {"&plus;", 43}, {"&sol;", 47}, {"&semi;", 59},
        {"&equals;", 61}, {"&quest;", 63}, {"&commat;", 64}, {"&lsqb;", 91}, {"&rsqb;", 93}, {"&lowbar;", 95},
        {"&lcub;", 123}, {"&rcub;", 125}, {"&verbar;", 124}, {"&vert;", 124}, {"&Hat;", 94}, {"&grave;", 96},
        {"&tilde;", 126}, {"&NewLine;", 10}, {"&Tab;", 9}, {"&shy;", 173}, {"&Alpha;", 913}, {"&Beta;", 914},
        {"&Gamma;", 915}, {"&Delta;", 916}, {"&Theta;", 920}, {"&Lambda;", 923}, {"&Pi;", 928}, {"&Sigma;", 931},
        {"&Phi;", 934}, {"&Psi;", 936}, {"&Omega;", 937}, {"&alpha;", 945}, {"&beta;", 946}, {"&gamma;", 947},
        {"&delta;", 948}, {"&epsilon;", 949}, {"&zeta;", 950}, {"&eta;", 951}, {"&theta;", 952}, {"&iota;", 953},
        {"&kappa;", 954}, {"&lambda;", 955}, {"&mu;", 956}, {"&nu;", 957}, {"&xi;", 958}, {"&omicron;", 959}, {"&pi;", 960},
        {"&rho;", 961}, {"&sigma;", 963}, {"&tau;", 964}, {"&upsilon;", 965}, {"&phi;", 966}, {"&chi;", 967}, {"&psi;", 968},
        {"&omega;", 969}, {"&OElig;", 338}, {"&oelig;", 339}, {"&Scaron;", 352}, {"&scaron;", 353}, {"&Yuml;", 376},
        {"&fnof;", 402}, {"&circ;", 710}, {"&zwnj;", 8204}, {"&zwj;", 8205}, {"&lrm;", 8206}, {"&rlm;", 8207},
        {"&Dagger;", 8225}, {"&permil;", 8240}, {"&oline;", 8254}, {"&frasl;", 8260}, {"&hArr;", 8660}, {"&rArr;", 8658},
        {"&lArr;", 8656}, {"&forall;", 8704}, {"&part;", 8706}, {"&exist;", 8707}, {"&empty;", 8709}, {"&nabla;", 8711},
        {"&isin;", 8712}, {"&notin;", 8713}, {"&prod;", 8719}, {"&sum;", 8721}, {"&radic;", 8730}, {"&prop;", 8733},
        {"&and;", 8743}, {"&or;", 8744}, {"&cap;", 8745}, {"&cup;", 8746}, {"&int;", 8747}, {"&there4;", 8756},
        {"&cong;", 8773}, {"&sub;", 8834}, {"&sup;", 8835}, {"&loz;", 9674}, {"&spades;", 9824}, {"&clubs;", 9827},
        {"&hearts;", 9829}, {"&diams;", 9830}, {"&curren;", 164}, {"&brvbar;", 166}, {"&uml;", 168}, {"&macr;", 175},
        {"&acute;", 180}, {"&cedil;", 184}, {"&sup1;", 185}, {"&ETH;", 208}, {"&eth;", 240}, {"&THORN;", 222},
        {"&thorn;", 254}, {"&Aacute;", 193}, {"&laquo;", 171}
    };
    static const u16 cp1252[32] = {0x20AC, 0x81, 0x201A, 0x192, 0x201E, 0x2026, 0x2020, 0x2021, 0x2C6, 0x2030, 0x160, 0x2039, 0x152, 0x8D,
                                   0x17D, 0x8F, 0x90, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014, 0x2DC, 0x2122, 0x161,
                                   0x203A, 0x153, 0x9D, 0x17E, 0x178};
    int i;
    u32 c;
    if (*s == '&') {
        for (i = 0; i < (int)(sizeof(entity) / sizeof(entity[0])); i++)
            if (exact_prefix(*p, entity[i].name)) {
                u32 v = entity[i].value;
                *p += str_len(entity[i].name);
                if (v == 0xA0) v = ' ';                     /* lo spazio fisso si mostra come spazio */
                if (v == 0xAD) return 0;                    /* trattino facoltativo: non si vede */
                return utf8_put(v, out);
            }
        if (s[1] == '#') {
            int base = s[2] == 'x' || s[2] == 'X' ? 16 : 10, j = base == 16 ? 3 : 2;
            u32 n = 0;
            while (j < 12 && hexd((char)s[j]) >= 0 && hexd((char)s[j]) < base) n = n * base + hexd((char)s[j++]);
            if (s[j] == ';' && j > (base == 16 ? 3 : 2)) {
                *p += j + 1;
                if (n >= 0x80 && n < 0xA0) n = cp1252[n - 0x80];
                if (n == 0xA0) n = ' ';
                if (n == 0xAD) return 0;
                if ((n < 32 && n != 9 && n != 10 && n != 13) || n > 0x10FFFF || (n >= 0xD800 && n < 0xE000)) n = 0xFFFD;
                return utf8_put(n, out);
            }
        }
    }
    if (*s < 128) { (*p)++; out[0] = (char)*s; return 1; }
    {
        const char *q = *p;
        c = utf8_get(&q);
        if (q - *p > 1) {                                   /* UTF-8 valido: si copia com'e' */
            int n = (int)(q - *p);
            *p = q;
            if (c == 0xA0) { out[0] = ' '; return 1; }
            if (c == 0xAD) return 0;
            memcpy(out, s, n);
            return n;
        }
    }
    (*p)++;
    c = *s < 0xA0 ? cp1252[*s - 0x80] : *s;
    if (c == 0xA0) c = ' ';
    return utf8_put(c, out);
}

/* ---------- costruzione dell'albero ---------- */

static int stk[DEPTH], sp;
static char hint[400];

static int pool_str(const char *s, int n)
{
    int at = plen;
    if (plen + n + 1 >= POOL_MAX) return 0;
    memcpy(P + plen, s, n);
    plen += n;
    P[plen++] = 0;
    return at;
}

static int has_sub(const char *s, const char *sub)        /* sub minuscolo, s in qualsiasi maiuscolo */
{
    int n = str_len(sub);
    for (; *s; s++) if (starts(s, sub)) return 1;
    (void)n;
    return 0;
}
static int new_node(int parent, int kind)
{
    int n;
    if (nnodes >= MAX_NODES) return 0;
    n = nnodes++;
    memset(&N[n], 0, sizeof(Node));
    N[n].kind = (u8)kind;
    N[n].parent = parent;
    N[n].img = -1;
    if (parent) {
        if (N[parent].last) N[N[parent].last].next = n; else N[parent].first = n;
        N[parent].last = n;
    }
    return n;
}

static int ws_only(const char *s, int n)
{
    while (n--) {
        if (*s != ' ' && *s != '\n' && *s != '\t' && *s != '\r') return 0;
        s++;
    }
    return 1;
}

static void add_text(int parent, const char *s, int n)
{
    int t, d;
    if (!n || !parent) return;
    d = N[parent].st.display;
    if (N[parent].pad & 4) return;                      /* testo dentro un <details> chiuso */
    if (!N[parent].st.pre && ws_only(s, n) && (d == D_FLEX || d == D_GRID || d == D_TABLE || d == D_ROW || d == D_IFLEX)) return;
    t = new_node(parent, K_TEXT);
    if (!t) return;
    N[t].text = pool_str(s, n);
    N[t].tlen = n;
}

static const struct { const char *name; int id; } tags[] = {
    {"a", T_A}, {"img", T_IMG}, {"br", T_BR}, {"ul", T_UL}, {"ol", T_OL}, {"li", T_LI}, {"table", T_TABLE},
    {"input", T_INPUT}, {"textarea", T_TEXTAREA}, {"select", T_SELECT}, {"button", T_BUTTON}, {"html", T_HTML},
    {"body", T_BODY}, {"td", T_TD}, {"th", T_TH}, {"tr", T_TR}, {"center", T_CENTER}
};

static int tag_id(const char *s, int n)
{
    int i;
    for (i = 0; i < (int)(sizeof(tags) / sizeof(tags[0])); i++)
        if (ieq(s, n, tags[i].name)) return tags[i].id;
    return T_OTHER;
}

static int is_void(const char *s, int n)
{
    static const char *const v[] = {"br", "hr", "img", "input", "meta", "link", "wbr", "area", "base", "col", "embed", "source", "track", "param"};
    int i;
    for (i = 0; i < 14; i++)
        if (ieq(s, n, v[i])) return 1;
    return 0;
}

static int in_names(const char *s, int n, const char *list)      /* " a b c " */
{
    int i;
    for (i = 0; list[i]; i++)
        if (list[i] == ' ') {
            int k = 0;
            while (k < n && lower(list[i + 1 + k]) == lower(s[k])) k++;
            if (k == n && list[i + 1 + n] == ' ') return 1;
        }
    return 0;
}

static int top_is(const char *name)
{
    return sp > 1 && N[stk[sp - 1]].tagh == hash_name(name, str_len(name), 1);
}

/* Chiude gli elementi aperti fino al piu' vicino "name" (compreso), senza passare per "stop". */
/* <li> chiude solo un <li> della stessa lista: si ferma a ul, ol e menu */
static void close_li(void)
{
    u32 h = hash_name("li", 2, 1), u = hash_name("ul", 2, 1), o = hash_name("ol", 2, 1), m = hash_name("menu", 4, 1);
    int i;
    for (i = sp - 1; i > 1; i--) {
        u32 t = N[stk[i]].tagh;
        if (t == h) { sp = i; return; }
        if (t == u || t == o || t == m) return;
    }
}

static void close_to(const char *name, const char *stop)
{
    u32 h = hash_name(name, str_len(name), 1), s1 = stop ? hash_name(stop, str_len(stop), 1) : 0;
    int i;
    for (i = sp - 1; i > 1; i--) {
        if (N[stk[i]].tagh == h) { sp = i; return; }
        if (s1 && N[stk[i]].tagh == s1) return;
    }
}

static int register_image(const char *url)
{
    int i;
    for (i = 0; i < D->image_count; i++)
        if (str_eq(D->images[i].url, url)) return i;
    if (D->image_count >= MAX_IMAGES) return -1;
    str_copy(D->images[D->image_count].url, url, URL_MAX);
    return D->image_count++;
}

/* <canvas>: un'immagine trasparente in cui disegnano gli script (js.c) */
int canvas_new(int w, int h)
{
    Image *im;
    if (w < 1) w = 1;
    if (h < 1) h = 1;
    if (w > 2048) w = 2048;
    if (h > 2048) h = 2048;
    if (D->image_count >= MAX_IMAGES) return -1;
    im = &D->images[D->image_count];
    im->pixels = kmalloc((u64)w * h * 4);
    if (!im->pixels) return -1;
    memset(im->pixels, 0, (u64)w * h * 4);
    str_copy(im->url, "canvas:", URL_MAX);
    im->tried = 1;
    im->w = w;
    im->h = h;
    return D->image_count++;
}

static int number(const char *s)
{
    int v = 0;
    while (*s >= '0' && *s <= '9') v = v * 10 + *s++ - '0';
    return v > 5000 ? 5000 : v;
}

static int css_display;

/* Gli attributi brevi dell'elemento, per i selettori [nome=valore]: "nome\1valore\0...\0" nel pool */
static int record_attrs(const char *tag, const char *end)
{
    char buf[900];
    int o = 0;
    const char *p = tag;
    while (p < end && *p != ' ' && *p != '\n' && *p != '\t' && *p != '\r') p++;
    while (p < end) {
        const char *key, *ke, *v = 0, *ve = 0;
        char quote = 0;
        while (p < end && (*p == ' ' || *p == '\n' || *p == '\r' || *p == '\t' || *p == '/')) p++;
        if (p >= end) break;
        key = p;
        while (p < end && *p != '=' && *p != ' ' && *p != '\n' && *p != '\t' && *p != '\r' && *p != '/') p++;
        ke = p;
        if (p < end && *p == '=') {
            p++;
            if (p < end && (*p == '"' || *p == '\'')) quote = *p++;
            v = p;
            while (p < end && (quote ? *p != quote : *p != ' ' && *p != '\n' && *p != '\t' && *p != '\r')) p++;
            ve = p;
            if (quote && p < end) p++;
        }
        if (ke == key) { p++; continue; }
        if (ke - key > 40 || (v && ve - v > 120) || (ke - key == 5 && starts(key, "style")) || starts(key, "data-hydro") ||
            (ke - key == 1 && *key == 'd') || starts(key, "srcset")) continue;
        if (o + (ke - key) + (v ? ve - v : 0) + 4 >= (int)sizeof(buf)) break;
        { int k; for (k = 0; k < ke - key; k++) buf[o++] = lower(key[k]); }
        buf[o++] = 1;
        if (v) { memcpy(buf + o, v, ve - v); o += (int)(ve - v); }
        buf[o++] = 0;
    }
    if (!o) return 0;
    buf[o++] = 0;
    return pool_str(buf, o - 1);
}

/* Un campo di un modulo: <input>, <button>, <textarea>, <select>. */
static void add_field(int n, int tg, const char *tag, const char *end)
{
    Field *f;
    char type[16], v[8];
    if (D->field_count >= MAX_FIELDS) return;
    f = &D->fields[D->field_count];
    memset(f, 0, sizeof(*f));
    f->form = N[n].form;
    attribute(tag, end, "name", f->name, sizeof(f->name));
    type[0] = 0;
    attribute(tag, end, "type", type, sizeof(type));
    f->disabled = (u8)attribute(tag, end, "disabled", v, sizeof(v));
    if (tg == T_INPUT) {
        f->kind = starts(type, "hidden") ? FK_HIDDEN : starts(type, "password") ? FK_PASSWORD :
                  starts(type, "checkbox") ? FK_CHECK : starts(type, "radio") ? FK_RADIO :
                  starts(type, "submit") || starts(type, "image") ? FK_SUBMIT :
                  starts(type, "button") || starts(type, "reset") ? FK_BUTTON : starts(type, "file") ? FK_FILE : FK_TEXT;
        if (!attribute(tag, end, "value", f->value, sizeof(f->value)) && (f->kind == FK_CHECK || f->kind == FK_RADIO))
            str_copy(f->value, "on", 4);
        f->checked = (u8)attribute(tag, end, "checked", v, sizeof(v));
    } else if (tg == T_BUTTON) {
        f->kind = starts(type, "button") || starts(type, "reset") ? FK_BUTTON : FK_SUBMIT;
        attribute(tag, end, "value", f->value, sizeof(f->value));
    } else f->kind = tg == T_TEXTAREA ? FK_AREA : FK_SELECT;
    N[n].field = (short)++D->field_count;
    if (f->kind != FK_HIDDEN && f->kind != FK_SELECT) N[n].link = (u16)(FIELD_LINK + D->field_count - 1);
}

/* <option>: il <select> mostra solo quella scelta (selected, o la prima). */
static void add_option(int n, int parent, const char *tag, const char *end)
{
    int s = parent, k;
    char v[8];
    Field *f;
    for (k = 0; k < 3 && s > 1 && N[s].tag != T_SELECT; k++) s = N[s].parent;     /* anche dentro <optgroup> */
    if (s <= 1 || N[s].tag != T_SELECT || !N[s].field) return;
    f = &D->fields[N[s].field - 1];
    if (f->opt && !attribute(tag, end, "selected", v, sizeof(v))) {
        N[n].st.display = D_NONE;
        N[n].pad |= 1;
        return;
    }
    if (f->opt) { N[f->opt].st.display = D_NONE; N[f->opt].pad |= 1; }
    f->opt = n;
    if (!attribute(tag, end, "value", f->value, sizeof(f->value))) {      /* senza value: il testo dell'opzione */
        const char *q = *end ? end + 1 : end;
        int i = 0;
        while (*q == ' ' || *q == '\n' || *q == '\r' || *q == '\t') q++;
        while (*q && *q != '<' && i < (int)sizeof(f->value) - 1) f->value[i++] = *q++;
        while (i && (f->value[i - 1] == ' ' || f->value[i - 1] == '\n' || f->value[i - 1] == '\r')) i--;
        f->value[i] = 0;
    }
}

static void open_element(const char *tag, const char *end, const char *base, int closing_slash)
{
    char name[16], cls[1400], id[48], style[420], value[URL_MAX];
    int nl = 0, n, parent, tg, i;
    const char *q;

    while (nl < 15 && ((lower(tag[nl]) >= 'a' && lower(tag[nl]) <= 'z') || (tag[nl] >= '0' && tag[nl] <= '9') || tag[nl] == '-' || tag[nl] == ':'))
        { name[nl] = lower(tag[nl]); nl++; }
    name[nl] = 0;
    if (!nl) return;
    tg = tag_id(name, nl);

    /* chiusure implicite */
    if (in_names(name, nl, " address article aside blockquote div dl fieldset footer form h1 h2 h3 h4 h5 h6 header hr main nav ol p pre section table ul li dd dt ") && top_is("p")) sp--;
    if (tg == T_LI) close_li();
    else if (ieq(name, nl, "dt") || ieq(name, nl, "dd")) { close_to("dt", "dl"); close_to("dd", "dl"); }
    else if (tg == T_TR) close_to("tr", "table");
    else if (tg == T_TD || tg == T_TH) { close_to("td", "tr"); close_to("th", "tr"); }
    else if (ieq(name, nl, "thead") || ieq(name, nl, "tbody") || ieq(name, nl, "tfoot")) { close_to("thead", "table"); close_to("tbody", "table"); close_to("tfoot", "table"); }

    parent = stk[sp - 1];
    n = new_node(parent, K_ELEM);
    if (!n) return;
    N[n].tag = (u8)tg;
    N[n].tagh = hash_name(name, nl, 1);
    N[n].tname = pool_str(name, nl);
    if (ieq(name, nl, "canvas")) {                              /* si mostra come un'immagine */
        int cw = attribute(tag, end, "width", value, 12) ? number(value) : 300, ch = attribute(tag, end, "height", value, 12) ? number(value) : 150;
        N[n].tag = T_IMG;
        tg = T_OTHER;                                           /* niente regole delle immagini qui sotto */
        N[n].img = (short)canvas_new(cw > 0 ? cw : 300, ch > 0 ? ch : 150);
        N[n].wattr = (short)(cw > 0 ? cw : 300);
        N[n].hattr = (short)(ch > 0 ? ch : 150);
        if (N[n].img < 0) N[n].st.display = D_NONE;
    }

    attribute(tag, end, "class", cls, sizeof(cls));
    for (q = cls; *q;) {
        const char *b;
        while (*q == ' ' || *q == '\n' || *q == '\t') q++;
        b = q;
        while (*q && *q != ' ' && *q != '\n' && *q != '\t') q++;
        if (q > b && N[n].ncls < 24) N[n].cls[N[n].ncls++] = hash_name(b, (int)(q - b), 0);
    }
    attribute(tag, end, "id", id, sizeof(id));
    if (id[0]) N[n].idh = hash_name(id, str_len(id), 0);
    attribute(tag, end, "style", style, sizeof(style));

    /* suggerimenti dagli attributi vecchio stile: valgono meno delle regole CSS */
    hint[0] = 0;
    if (attribute(tag, end, "bgcolor", value, 32)) { append(hint, "background-color:", sizeof(hint)); append(hint, value, sizeof(hint)); append(hint, ";", sizeof(hint)); }
    if (ieq(name, nl, "font") && attribute(tag, end, "color", value, 32)) { append(hint, "color:", sizeof(hint)); append(hint, value, sizeof(hint)); append(hint, ";", sizeof(hint)); }
    if (attribute(tag, end, "align", value, 16)) {
        if (starts(value, "center")) append(hint, ieq(name, nl, "table") ? "margin-left:auto;margin-right:auto;" : "text-align:-webkit-center;", sizeof(hint));
        else if (starts(value, "right")) append(hint, ieq(name, nl, "table") ? "float:right;" : "text-align:right;", sizeof(hint));
    }
    if (tg == T_TABLE && quirks)                                /* pagine senza DOCTYPE: le tabelle non ereditano testo e allineamento */
        append(hint, "text-align:left;white-space:normal;line-height:normal;font-weight:normal;font-style:normal;font-size:medium;", sizeof(hint));
    if (tg != T_IMG) {
        if (attribute(tag, end, "width", value, 16) && value[0]) {
            append(hint, "width:", sizeof(hint));
            append(hint, value, sizeof(hint));
            if (value[str_len(value) - 1] != '%') append(hint, "px", sizeof(hint));
            append(hint, ";", sizeof(hint));
        }
        if ((tg == T_TD || tg == T_TH || tg == T_TABLE) && attribute(tag, end, "height", value, 16) && value[0] && value[str_len(value) - 1] != '%') {
            append(hint, "height:", sizeof(hint));
            append(hint, value, sizeof(hint));
            append(hint, "px;", sizeof(hint));
        }
    }
    N[n].attrs = record_attrs(tag, end);
    if (hint[0]) N[n].hint_at = pool_str(hint, str_len(hint));
    if (style[0]) N[n].style_at = pool_str(style, str_len(style));
    cascade(n, hint, str_len(hint), N[n].style_at ? P + N[n].style_at : "", N[n].style_at ? str_len(P + N[n].style_at) : 0);
    css_display = N[n].st.display;

    /* contenuti che le pagine nascondono con menu a tendina o per i lettori di schermo */
    for (q = cls; *q; q++)
        if (starts(q, "dropdown-content") || starts(q, "sr-only") || starts(q, "screen-reader") ||
            starts(q, "visually-hidden") || starts(q, "jump-link") || starts(q, "skip-link"))
            N[n].st.display = D_NONE;
    if (attribute(tag, end, "hidden", value, 8)) N[n].st.display = D_NONE;
    if (ieq(name, nl, "details") && !attribute(tag, end, "open", value, 8)) N[n].pad |= 4;   /* <details> chiuso */
    if ((N[parent].pad & 4) && !ieq(name, nl, "summary")) N[n].st.display = D_NONE;       /* si vede solo il <summary> */

    if (tg == T_A && attribute(tag, end, "href", value, URL_MAX) && value[0] && value[0] != '#' &&
        !starts(value, "javascript:") && !starts(value, "mailto:") && !starts(value, "tel:") && D->link_count < MAX_LINKS) {
        url_absolute(D->links[D->link_count], base, value);
        N[n].link = (u16)++D->link_count;
    }
    if (tg == T_IMG) {
        if (!attribute(tag, end, "src", value, URL_MAX) || !value[0] || starts(value, "data:"))
            if (!attribute(tag, end, "data-src", value, URL_MAX) && !attribute(tag, end, "data-original", value, URL_MAX)) value[0] = 0;
        if (value[0] && !starts(value, "data:")) {
            char full[URL_MAX];
            url_absolute(full, base, value);
            for (i = 0; full[i] && full[i] != '?'; i++)
                if (starts(full + i, ".svg") && (!full[i + 4] || full[i + 4] == '?')) full[0] = 0;
            if (full[0]) N[n].img = (short)register_image(full);
        }
        if (N[n].img < 0) N[n].st.display = D_NONE;
        if (attribute(tag, end, "width", value, 12)) N[n].wattr = (short)number(value);
        if (attribute(tag, end, "height", value, 12)) N[n].hattr = (short)number(value);
        if ((N[n].wattr && N[n].wattr < 24) || (N[n].hattr && N[n].hattr < 24)) N[n].st.display = D_NONE;     /* puntini e contatori */
    }
    if ((tg == T_TD || tg == T_TH) && attribute(tag, end, "colspan", value, 8)) N[n].span = (short)number(value);

    /* moduli: ogni elemento sa in quale <form> sta */
    N[n].form = N[parent].form;
    if (ieq(name, nl, "form") && D->form_count < MAX_FORMS) {
        Form *f = &D->forms[D->form_count];
        if (attribute(tag, end, "action", value, URL_MAX) && value[0] && !starts(value, "javascript:")) url_absolute(f->action, base, value);
        else str_copy(f->action, base, URL_MAX);
        f->post = (u8)(attribute(tag, end, "method", value, 8) && lower(value[0]) == 'p');
        f->node = n;
        N[n].form = (short)++D->form_count;
    }
    if (tg == T_INPUT || tg == T_BUTTON || tg == T_TEXTAREA || tg == T_SELECT) add_field(n, tg, tag, end);
    if (ieq(name, nl, "option")) add_option(n, parent, tag, end);
    if (tg == T_INPUT) {
        char type[16];
        attribute(tag, end, "type", type, sizeof(type));
        if (starts(type, "hidden")) N[n].st.display = D_NONE;
        else if (starts(type, "checkbox") || starts(type, "radio")) {
            N[n].st.width.k = 1; N[n].st.width.v = 14;
            N[n].st.height.k = 1; N[n].st.height.v = 14;
            N[n].st.padding[0] = N[n].st.padding[1] = N[n].st.padding[2] = N[n].st.padding[3] = 0;
            N[n].st.radius = (short)(starts(type, "radio") ? 7 : 3);
        } else {
            int ph = 0, button = starts(type, "submit") || starts(type, "button") || starts(type, "reset");
            const char *text = 0;
            if (attribute(tag, end, "value", value, 100) && value[0]) text = value;
            else if (starts(type, "submit")) { str_copy(value, "Submit", 8); text = value; }
            else if (!button && !starts(type, "image") && attribute(tag, end, "placeholder", value, 100) && value[0]) { text = value; ph = 1; }
            if (button) {
                N[n].st.bg = 0xefefef;
                N[n].st.align = AL_CENTER;
                N[n].st.width.k = 0;
                N[n].st.padding[1] = N[n].st.padding[3] = 10;
                N[n].st.radius = 3;
            }
            if (ph) N[n].st.color = 0x757575;
            if (text) add_text(n, text, str_len(text));
        }
    }
    if (N[n].st.display == D_NONE && css_display != D_NONE) N[n].pad |= 1;   /* nascosto da qui, non dal CSS */
    if (tg == T_INPUT) N[n].pad |= 2;
    if (!is_void(name, nl) && !closing_slash && sp < DEPTH) stk[sp++] = n;
}

/* Secondo giro della cascata, a pagina intera: :last-child e simili guardano i fratelli che vengono dopo. */
static void recascade(void)
{
    int n;
    cascade(1, "", 0, "", 0);
    N[1].st.display = D_BLOCK;
    for (n = 2; n < nnodes; n++) {
        Node *nd = &N[n];
        if (nd->kind != K_ELEM || (nd->pad & 2)) continue;
        cascade(n, nd->hint_at ? P + nd->hint_at : "", nd->hint_at ? str_len(P + nd->hint_at) : 0,
                nd->style_at ? P + nd->style_at : "", nd->style_at ? str_len(P + nd->style_at) : 0);
        if ((nd->pad & 1) || (nd->tag == T_IMG && nd->img < 0)) nd->st.display = D_NONE;
    }
}

static void close_element(const char *tag)
{
    int i, nl = 0;
    char name[16];
    u32 h;
    while (nl < 15 && ((lower(tag[nl]) >= 'a' && lower(tag[nl]) <= 'z') || (tag[nl] >= '0' && tag[nl] <= '9') || tag[nl] == '-' || tag[nl] == ':'))
        { name[nl] = lower(tag[nl]); nl++; }
    if (!nl) return;
    h = hash_name(name, nl, 1);
    for (i = sp - 1; i > 1; i--)
        if (N[stk[i]].tagh == h) { sp = i; return; }
}

static int in_title;
static void parse_html(const char *html, const char *base);

static void build_dom(const char *html, const char *base)
{
    memset(&N[1], 0, sizeof(Node));
    N[1].kind = K_ELEM;
    N[1].img = -1;
    N[1].tagh = hash_name("html", 4, 1);
    N[1].tag = T_HTML;
    N[1].tname = pool_str("html", 4);
    cascade(1, "", 0, "", 0);
    N[1].st.display = D_BLOCK;
    stk[0] = 0;
    stk[1] = 1;
    sp = 2;
    in_title = 0;
    parse_html(html, base);
}

static void parse_html(const char *html, const char *base)
{
    const char *p = html;
    while (*p && nnodes < MAX_NODES - 8 && plen < POOL_MAX - 4000) {
        if (*p == '<') {
            const char *tag = p + 1, *end;
            char name[16];
            int closing = *tag == '/', nl = 0, selfc;
            if (starts(tag, "!--")) {
                for (end = tag; *end && !(end[0] == '-' && end[1] == '-' && end[2] == '>'); end++) ;
                p = *end ? end + 3 : end;
                continue;
            }
            if (*tag == '!' || *tag == '?') { end = tag_end(tag); p = *end ? end + 1 : end; continue; }
            end = tag_end(tag);
            if (closing) tag++;
            while (nl < 15 && ((lower(tag[nl]) >= 'a' && lower(tag[nl]) <= 'z') || (tag[nl] >= '0' && tag[nl] <= '9') || tag[nl] == '-' || tag[nl] == ':'))
                { name[nl] = lower(tag[nl]); nl++; }
            name[nl] = 0;
            selfc = end > tag && end[-1] == '/';
            p = *end ? end + 1 : end;
            if (!nl) continue;
            if (closing) {
                if (ieq(name, nl, "title")) in_title = 0;
                close_element(tag);
                continue;
            }
            if (ieq(name, nl, "script") || ieq(name, nl, "style") || ieq(name, nl, "svg") || ieq(name, nl, "iframe")) {
                const char *q;
                int el = 0;
                /* script, style e iframe restano nel DOM (nascosti), come nei browser: molti caricatori cercano
                   document.getElementsByTagName('script')[0]; i dati JSON nei <script> si leggono dal testo */
                if (!ieq(name, nl, "svg") && sp < DEPTH) {
                    int before = sp;
                    open_element(tag, end, base, 0);
                    if (sp > before) {
                        el = stk[sp - 1];
                        N[el].st.display = D_NONE;
                        N[el].pad |= 1;
                    }
                }
                if (selfc) { if (el && sp > 2) sp--; continue; }
                for (q = p; *q && !(q[0] == '<' && q[1] == '/' && starts(q + 2, name)); q++) ;
                if (el && ieq(name, nl, "script")) {
                    char type[48];
                    int len = (int)(q - p);
                    type[0] = 0;
                    attribute(tag, end, "type", type, sizeof(type));
                    if (len > 0 && len < 256 * 1024 && plen + len + 2 < POOL_MAX - 64 * 1024 &&
                        (has_sub(type, "json") || has_sub(type, "template") || has_sub(type, "text/html") || has_sub(type, "text/x-") || len < 4096)) {
                        int at = plen, t;
                        memcpy(P + at, p, len);
                        P[at + len] = 0;
                        plen += len + 1;
                        t = new_node(el, K_TEXT);
                        if (t) { N[t].text = at; N[t].tlen = len; }
                    }
                }
                if (el && sp > 2) sp--;
                p = q;
                while (*p && *p != '>') p++;
                if (*p) p++;
                continue;
            }
            if (ieq(name, nl, "textarea")) {
                const char *q;
                int len, at;
                open_element(tag, end, base, 0);
                for (q = p; *q && !(q[0] == '<' && q[1] == '/' && starts(q + 2, "textarea")); q++) ;
                len = (int)(q - p);
                at = plen;
                if (len < 600 && plen + len * 3 + 2 < POOL_MAX) {
                    const char *s = p;
                    int o = 0;
                    while (s < q) o += decode(&s, P + at + o);
                    P[at + o] = 0;
                    plen += o + 1;
                    if (N[stk[sp - 1]].tag == T_TEXTAREA && N[stk[sp - 1]].field)     /* testo iniziale = valore */
                        str_copy(D->fields[N[stk[sp - 1]].field - 1].value, P + at, 256);
                    if (o) {
                        int t = new_node(stk[sp - 1], K_TEXT);
                        if (t) { N[t].text = at; N[t].tlen = o; }
                    }
                }
                if (sp > 2) sp--;
                p = q;
                while (*p && *p != '>') p++;
                if (*p) p++;
                continue;
            }
            if (ieq(name, nl, "title")) in_title = 1;
            open_element(tag, end, base, selfc);
        } else {
            int at = plen, o = 0;
            if (plen + 2 >= POOL_MAX) break;
            while (*p && *p != '<' && plen + o + 6 < POOL_MAX) o += decode(&p, P + at + o);
            if (in_title) {
                int k = str_len(D->title), j;
                for (j = 0; j < o && k < 62; j++)
                    if (P[at + j] != '\n' && P[at + j] != '\r' && (k || P[at + j] != ' ')) D->title[k++] = P[at + j];
                while (k && ((u8)D->title[k - 1] & 0x80)) {          /* niente pezzi di carattere in fondo */
                    int b = k - 1, need;
                    while (b > 0 && ((u8)D->title[b] & 0xC0) == 0x80) b--;
                    need = (u8)D->title[b] >= 0xF0 ? 4 : (u8)D->title[b] >= 0xE0 ? 3 : (u8)D->title[b] >= 0xC0 ? 2 : 1;
                    if (k - b >= need) break;
                    k = b;
                }
                D->title[k] = 0;
            } else if (o) {
                int before = nnodes;
                P[at + o] = 0;
                add_text(stk[sp - 1], P + at, o);
                if (nnodes == before) plen = at;                /* scartato: si riprende lo spazio */
            }
        }
    }
}

/* I fogli <style> della pagina, dopo quelli collegati. */
static void inline_styles(const char *p)
{
    for (; *p; p++) {
        if (p[0] == '<' && tag_is(p + 1, "style")) {
            const char *end = tag_end(p + 1), *q;
            char media[48];
            attribute(p + 1, end, "media", media, sizeof(media));
            if (!*end) return;
            for (q = end + 1; *q && !(q[0] == '<' && q[1] == '/' && starts(q + 2, "style")); q++) ;
            css_add_media(end + 1, (int)(q - end - 1), media);
            p = q;
            if (!*p) return;
        }
    }
}

void doc_clear(Doc *d)
{
    int i;
    DomStore *s = (DomStore *)d->dom;
    for (i = 0; i < d->image_count; i++) { kfree(d->images[i].pixels); kfree(d->images[i].clip); }
    kfree(d->items);
    kfree(d->text);
    if (s) { kfree(s->nodes); kfree(s->pool); kfree(s); }
    memset(d, 0, sizeof(*d));
    d->page_bg = 0xffffff;
}

void layout_root(Doc *d, int width);

void doc_build(Doc *d, const char *html, const char *base, int width)
{
    DomStore *s = kmalloc(sizeof(DomStore));
    int h, b;
    if (!s) return;
    s->nodes = kmalloc((u64)MAX_NODES * sizeof(Node));
    s->pool = kmalloc(POOL_MAX);
    if (!s->nodes || !s->pool) { kfree(s->nodes); kfree(s->pool); kfree(s); return; }
    D = d;
    N = s->nodes;
    P = s->pool;
    str_copy(s->base, base, URL_MAX);
    memset(&N[0], 0, sizeof(Node));
    nnodes = 2;
    plen = 1;
    P[0] = 0;
    view_w = width;
    {
        const char *q = html;
        while (*q == ' ' || *q == '\n' || *q == '\r' || *q == '\t' || (u8)*q == 0xef || (u8)*q == 0xbb || (u8)*q == 0xbf) q++;
        while (starts(q, "<!--")) { while (*q && !starts(q, "-->")) q++; if (*q) q += 3; while (*q == ' ' || *q == '\n' || *q == '\r') q++; }
        quirks = !(q[0] == '<' && q[1] == '!' && (q[2] == 'D' || q[2] == 'd'));
    }
    {
        extern int css_inline_added;
        if (!css_inline_added) inline_styles(html);
        css_inline_added = 1;
    }
    css_media_eval();
    build_dom(html, base);
    if (css_late) recascade();
    s->nnodes = nnodes;
    s->plen = plen;
    s->css_gen = css_gen;
    d->dom = s;
    d->page_bg = 0xffffff;
    h = N[1].first;
    while (h && N[h].tag != T_HTML) h = N[h].next;
    b = 0;
    if (h) for (b = N[h].first; b && N[b].tag != T_BODY; b = N[b].next) ;
    if (h && N[h].st.bg != NOCOLOR) d->page_bg = N[h].st.bg;
    else if (b && N[b].st.bg != NOCOLOR) d->page_bg = N[b].st.bg;
    layout_root(d, width);
}

void doc_layout(Doc *d, int width)
{
    DomStore *s = (DomStore *)d->dom;
    if (!s) return;
    D = d;
    N = s->nodes;
    P = s->pool;
    nnodes = s->nnodes;
    plen = s->plen;
    view_w = width;
    if (s->css_gen == css_gen && width != d->layout_w && (css_media_eval() | css_vunits))
        recascade();                                            /* la finestra ha passato un limite delle @media, o la pagina usa vw */
    layout_root(d, width);
}

/* ---------- l'albero per JavaScript (src/js.c) ---------- */

void dom_use(Doc *d)
{
    DomStore *s = (DomStore *)d->dom;
    D = d;
    if (!s) return;
    N = s->nodes;
    P = s->pool;
    nnodes = s->nnodes;
    plen = s->plen;
}

void dom_done(Doc *d)
{
    DomStore *s = (DomStore *)d->dom;
    if (!s) return;
    s->nnodes = nnodes;
    s->plen = plen;
}

int dom_count(void) { return nnodes; }
const char *dom_text(int n) { return N[n].kind == K_TEXT ? P + N[n].text : ""; }
const char *dom_tag(int n) { return N[n].kind == K_ELEM && N[n].tname ? P + N[n].tname : ""; }

static void unlink_node(int n)
{
    int p = N[n].parent, c, prev = 0;
    if (!p) return;
    for (c = N[p].first; c && c != n; c = N[c].next) prev = c;
    if (c == n) {
        if (prev) N[prev].next = N[n].next; else N[p].first = N[n].next;
        if (N[p].last == n) N[p].last = prev;
    }
    N[n].parent = 0;
    N[n].next = 0;
}

void dom_remove(int n) { if (n > 1 && n < nnodes) unlink_node(n); }

/* Mette n dentro parent, prima di ref (0: in fondo). */
void dom_insert(int parent, int n, int ref)
{
    int c, prev = 0, a;
    if (n <= 1 || parent <= 0 || n >= nnodes || parent >= nnodes) return;
    for (a = parent; a; a = N[a].parent) if (a == n) return;     /* non dentro se stesso */
    if (ref == n) ref = N[n].next;                      /* prima di se stesso: resta dov'e' (come vuole il DOM) */
    if (ref && (ref >= nnodes || N[ref].parent != parent)) ref = 0;
    unlink_node(n);
    N[n].parent = parent;
    if (ref) {
        for (c = N[parent].first; c && c != ref; c = N[c].next) prev = c;
        N[n].next = ref;
        if (prev) N[prev].next = n; else N[parent].first = n;
    } else {
        N[n].next = 0;
        if (N[parent].last) N[N[parent].last].next = n; else N[parent].first = n;
        N[parent].last = n;
    }
}

int dom_new_element(const char *name)
{
    int n = new_node(0, K_ELEM), nl = 0;
    char low[16];
    if (!n) return 0;
    while (name[nl] && nl < 15) { low[nl] = lower(name[nl]); nl++; }
    low[nl] = 0;
    N[n].tag = (u8)tag_id(low, nl);
    N[n].tagh = hash_name(low, nl, 1);
    N[n].tname = pool_str(low, nl);
    if (str_eq(low, "canvas")) {
        N[n].tag = T_IMG;
        N[n].img = (short)canvas_new(300, 150);
        N[n].wattr = 300;
        N[n].hattr = 150;
    }
    return n;
}

int dom_new_text(const char *s, int n)
{
    int t = new_node(0, K_TEXT);
    if (!t) return 0;
    N[t].text = pool_str(s, n);
    N[t].tlen = n;
    return t;
}

void dom_set_text(int n, const char *s, int len)
{
    if (N[n].kind == K_TEXT) { N[n].text = pool_str(s, len); N[n].tlen = len; return; }
    while (N[n].first) unlink_node(N[n].first);
    if (len) { int t = dom_new_text(s, len); if (t) dom_insert(n, t, 0); }
}

/* innerHTML: i figli vengono dal testo HTML, con gli stili della pagina */
void dom_set_html(int n, const char *html, const char *base)
{
    if (N[n].kind != K_ELEM) return;
    while (N[n].first) unlink_node(N[n].first);
    if (D->dom && ((DomStore *)D->dom)->css_gen == css_gen) inline_styles(html);    /* <style> aggiunti dagli script */
    stk[0] = 0;
    stk[1] = n;
    sp = 2;
    in_title = 0;
    parse_html(html, base);
}

/* attributi: "nome\1valore\0...\0" */
int dom_get_attr(int n, const char *name, char *out, int max)
{
    const char *a;
    int nl = str_len(name);
    out[0] = 0;
    if (N[n].kind != K_ELEM || !N[n].attrs) return 0;
    for (a = P + N[n].attrs; *a; a += str_len(a) + 1) {
        int k = 0;
        while (k < nl && a[k] == lower(name[k])) k++;
        if (k == nl && a[k] == 1) { str_copy(out, a + k + 1, max); return 1; }
    }
    return 0;
}

/* nome e valore di un attributo dato il numero (per element.attributes); 0 se non c'e' */
int dom_attr_at(int n, int i, char *name, int nmax, char *val, int vmax)
{
    const char *a;
    if (N[n].kind != K_ELEM || !N[n].attrs) return 0;
    for (a = P + N[n].attrs; *a; a += str_len(a) + 1, i--)
        if (!i) {
            int k = 0;
            while (a[k] && a[k] != 1 && k < nmax - 1) { name[k] = a[k]; k++; }
            name[k] = 0;
            str_copy(val, a[k] == 1 ? a + k + 1 : "", vmax);
            return 1;
        }
    return 0;
}

static void set_classes(int n, const char *v)
{
    N[n].ncls = 0;
    while (*v) {
        const char *b;
        while (*v == ' ' || *v == '\t' || *v == '\n') v++;
        b = v;
        while (*v && *v != ' ' && *v != '\t' && *v != '\n') v++;
        if (v > b && N[n].ncls < 24) N[n].cls[N[n].ncls++] = hash_name(b, (int)(v - b), 0);
    }
}

/* value 0: toglie l'attributo */
void dom_set_attr(int n, const char *name, const char *value)
{
    static char buf[4096];
    const char *a;
    int o = 0, nl = str_len(name), k;
    if (N[n].kind != K_ELEM || nl > 40) return;
    if (N[n].attrs)
        for (a = P + N[n].attrs; *a; a += str_len(a) + 1) {
            int l = str_len(a);
            for (k = 0; k < nl && a[k] == lower(name[k]); k++) ;
            if (k == nl && a[k] == 1) continue;                     /* quello vecchio */
            if (o + l + 2 >= (int)sizeof(buf)) break;
            memcpy(buf + o, a, l + 1);
            o += l + 1;
        }
    if (value && o + nl + str_len(value) + 3 < (int)sizeof(buf)) {
        for (k = 0; k < nl; k++) buf[o++] = lower(name[k]);
        buf[o++] = 1;
        k = str_len(value);
        memcpy(buf + o, value, k);
        o += k;
        buf[o++] = 0;
    }
    buf[o] = 0;
    N[n].attrs = o ? pool_str(buf, o) : 0;
    if (ieq(name, nl, "id")) N[n].idh = value && *value ? hash_name(value, str_len(value), 0) : 0;
    else if (ieq(name, nl, "class")) set_classes(n, value ? value : "");
    else if (ieq(name, nl, "style")) N[n].style_at = value ? pool_str(value, str_len(value)) : 0;
    else if (ieq(name, nl, "hidden")) { if (value) N[n].pad |= 1; else N[n].pad &= (u8)~1; }
    else if (ieq(name, nl, "href") && N[n].tag == T_A && value && D->link_count < MAX_LINKS &&
             !starts(value, "javascript:") && value[0] != '#') {
        url_absolute(D->links[D->link_count], ((DomStore *)D->dom)->base, value);
        N[n].link = (u16)++D->link_count;
    }
}

/* style.prop = valore: si aggiunge in fondo allo style="" dell'elemento */
void dom_add_style(int n, const char *decl)
{
    static char buf[2048];
    if (N[n].kind != K_ELEM) return;
    buf[0] = 0;
    if (N[n].style_at) str_copy(buf, P + N[n].style_at, sizeof(buf) - 200);
    append(buf, ";", sizeof(buf));
    append(buf, decl, sizeof(buf));
    N[n].style_at = pool_str(buf, str_len(buf));
}

/* Dopo le modifiche di JavaScript: stili di nuovo per tutta la pagina, poi impaginazione. */
void dom_restyle(Doc *d, int width)
{
    int n;
    dom_use(d);
    cascade(1, "", 0, "", 0);
    N[1].st.display = D_BLOCK;
    for (n = N[1].first; n; ) {                         /* in ordine d'albero: prima il genitore */
        Node *nd = &N[n];
        if (nd->kind == K_ELEM && !(nd->pad & 2)) {
            cascade(n, nd->hint_at ? P + nd->hint_at : "", nd->hint_at ? str_len(P + nd->hint_at) : 0,
                    nd->style_at ? P + nd->style_at : "", nd->style_at ? str_len(P + nd->style_at) : 0);
            if ((nd->pad & 1) || (nd->tag == T_IMG && nd->img < 0)) nd->st.display = D_NONE;
        }
        if (nd->kind == K_ELEM && nd->first) { n = nd->first; continue; }
        while (n && !N[n].next) n = N[n].parent;
        if (n) n = N[n].next;
    }
    dom_done(d);
    layout_root(d, width);
}
