/* JavaScript in Tiglio OS: il motore e' QuickJS-ng (third_party/quickjs).
   Qui ci sono le poche funzioni native che toccano la pagina (__dom.*); document,
   elementi, eventi e timer sono scritti in JavaScript sopra di esse (src/dom.js).
   SPDX-License-Identifier: MIT */
#include "quickjs.h"
#include "dom.h"

void js_switch_call(void (*fn)(void *), void *arg, void *stack_top);
size_t js_heap_in_use(void);
extern const char dom_js[];             /* src/dom.js, incluso dalla compilazione */
extern const int dom_js_len;

/* dal browser (web.c) */
const char *web_page_url(void);
void web_navigate(const char *url);
void web_cookie_get(const char *url, char *out, int max);
void web_cookie_put(const char *url, const char *line);
void tls_random(u8 *out, int n);
int JS_TiglioModuleRequest(JSContext *ctx, JSModuleDef *m, int i, char *buf, int size);

#define JS_STACK (1024 * 1024)
#define JS_MEMORY (64 * 1024 * 1024)
#define JS_SLICE 500                    /* centesimi di secondo per ogni chiamata: poi si interrompe */

static char *stack_mem;
static int depth;
static u64 deadline;

/* ---------- console ---------- */

#define CONSOLE_MAX 16384
static char console_buf[CONSOLE_MAX];
static int console_len;

void js_console_write(const char *s, int n)
{
    int i;
    if (n < 0) return;
    if (n > CONSOLE_MAX / 2) { s += n - CONSOLE_MAX / 2; n = CONSOLE_MAX / 2; }
    if (console_len + n >= CONSOLE_MAX) {                   /* si tiene la parte piu' recente */
        int cut = console_len + n - CONSOLE_MAX + 1024;
        for (i = cut; i < console_len; i++) console_buf[i - cut] = console_buf[i];
        console_len -= cut;
    }
    for (i = 0; i < n; i++) console_buf[console_len++] = s[i];
    console_buf[console_len] = 0;
}

const char *js_console_text(void) { return console_buf; }
void js_console_clear(void) { console_len = 0; console_buf[0] = 0; }

/* ---------- testo: la pagina e' in Latin-1, JavaScript in UTF-8 ---------- */

static JSValue lat_str(JSContext *ctx, const char *s, int n)
{
    static char buf[65536];
    char *b = buf;
    int i, o = 0;
    JSValue v;
    if (n < 0) n = str_len(s);
    if (n * 2 + 1 > (int)sizeof(buf)) b = kmalloc((u64)n * 2 + 1);
    if (!b) return JS_NewString(ctx, "");
    for (i = 0; i < n; i++) {
        u8 c = (u8)s[i];
        if (c < 0x80) b[o++] = (char)c;
        else { b[o++] = (char)(0xC0 | (c >> 6)); b[o++] = (char)(0x80 | (c & 63)); }
    }
    v = JS_NewStringLen(ctx, b, o);
    if (b != buf) kfree(b);
    return v;
}

/* UTF-8 -> Latin-1 sul posto; i caratteri fuori da Latin-1 diventano '?' o simili */
static int to_lat(char *s, int n)
{
    int i = 0, o = 0;
    while (i < n) {
        u8 c = (u8)s[i];
        if (c < 0x80) { s[o++] = (char)c; i++; continue; }
        if ((c & 0xE0) == 0xC0 && i + 1 < n) { s[o++] = (char)(((c & 31) << 6) | (s[i + 1] & 63)); i += 2; continue; }
        if ((c & 0xF0) == 0xE0 && i + 2 < n) {
            u32 u = ((c & 15) << 12) | ((s[i + 1] & 63) << 6) | (s[i + 2] & 63);
            s[o++] = u == 0x2019 || u == 0x2018 ? '\'' : u == 0x201C || u == 0x201D ? '"' : u == 0x2013 || u == 0x2014 ? '-' :
                     u == 0x2026 ? '.' : u == 0x20AC ? 'E' : u == 0xA0 ? ' ' : '?';
            i += 3;
            continue;
        }
        s[o++] = '?';
        i++;
        while (i < n && ((u8)s[i] & 0xC0) == 0x80) i++;
    }
    s[o] = 0;
    return o;
}

/* stringa JavaScript -> Latin-1 in un buffer (troncata a max) */
static int arg_lat(JSContext *ctx, JSValueConst v, char *out, int max)
{
    size_t len;
    const char *s = JS_ToCStringLen(ctx, &len, v);
    int n;
    if (!s) { out[0] = 0; return 0; }
    n = (int)len < max - 1 ? (int)len : max - 1;
    memcpy(out, s, n);
    JS_FreeCString(ctx, s);
    return to_lat(out, n);
}

/* ---------- la pagina ---------- */

static JSRuntime *page_rt;
static JSContext *page_ctx;
static Doc *page_doc;
static int dirty;
static long long next_timer = -1;       /* ms del prossimo timer, -1 nessuno */

static int node_arg(JSContext *ctx, JSValueConst v)
{
    int n = 0;
    JS_ToInt32(ctx, &n, v);
    return n > 0 && n < dom_count() ? n : 0;
}

static JSValue f_kind(JSContext *ctx, JSValueConst t, int argc, JSValueConst *a)
{
    int n = node_arg(ctx, a[0]);
    (void)t; (void)argc;
    return JS_NewInt32(ctx, !n ? 0 : N[n].kind == K_TEXT ? 3 : 1);
}
static JSValue f_tag(JSContext *ctx, JSValueConst t, int argc, JSValueConst *a)
{
    (void)t; (void)argc;
    return JS_NewString(ctx, dom_tag(node_arg(ctx, a[0])));
}
static JSValue f_parent(JSContext *ctx, JSValueConst t, int argc, JSValueConst *a)
{ int n = node_arg(ctx, a[0]); (void)t; (void)argc; return JS_NewInt32(ctx, n ? N[n].parent : 0); }
static JSValue f_first(JSContext *ctx, JSValueConst t, int argc, JSValueConst *a)
{ int n = node_arg(ctx, a[0]); (void)t; (void)argc; return JS_NewInt32(ctx, n ? N[n].first : 0); }
static JSValue f_last(JSContext *ctx, JSValueConst t, int argc, JSValueConst *a)
{ int n = node_arg(ctx, a[0]); (void)t; (void)argc; return JS_NewInt32(ctx, n ? N[n].last : 0); }
static JSValue f_next(JSContext *ctx, JSValueConst t, int argc, JSValueConst *a)
{ int n = node_arg(ctx, a[0]); (void)t; (void)argc; return JS_NewInt32(ctx, n ? N[n].next : 0); }
static JSValue f_prev(JSContext *ctx, JSValueConst t, int argc, JSValueConst *a)
{
    int n = node_arg(ctx, a[0]), c, prev = 0;
    (void)t; (void)argc;
    if (!n || !N[n].parent) return JS_NewInt32(ctx, 0);
    for (c = N[N[n].parent].first; c && c != n; c = N[c].next) prev = c;
    return JS_NewInt32(ctx, prev);
}
static JSValue f_text(JSContext *ctx, JSValueConst t, int argc, JSValueConst *a)
{
    int n = node_arg(ctx, a[0]);
    (void)t; (void)argc;
    return n && N[n].kind == K_TEXT ? lat_str(ctx, P + N[n].text, N[n].tlen) : JS_NewString(ctx, "");
}
static JSValue f_set_text(JSContext *ctx, JSValueConst t, int argc, JSValueConst *a)
{
    static char buf[32768];
    int n = node_arg(ctx, a[0]), len;
    (void)t; (void)argc;
    if (!n) return JS_UNDEFINED;
    len = arg_lat(ctx, a[1], buf, sizeof(buf));
    dom_set_text(n, buf, len);
    dirty = 1;
    return JS_UNDEFINED;
}
static JSValue f_attr(JSContext *ctx, JSValueConst t, int argc, JSValueConst *a)
{
    char name[48], val[2048];
    int n = node_arg(ctx, a[0]);
    (void)t; (void)argc;
    arg_lat(ctx, a[1], name, sizeof(name));
    if (!n || !dom_get_attr(n, name, val, sizeof(val))) return JS_NULL;
    return lat_str(ctx, val, -1);
}
static JSValue f_set_attr(JSContext *ctx, JSValueConst t, int argc, JSValueConst *a)
{
    char name[48], val[2048];
    int n = node_arg(ctx, a[0]);
    (void)t; (void)argc;
    if (!n) return JS_UNDEFINED;
    arg_lat(ctx, a[1], name, sizeof(name));
    if (JS_IsNull(a[2]) || JS_IsUndefined(a[2])) dom_set_attr(n, name, 0);
    else { arg_lat(ctx, a[2], val, sizeof(val)); dom_set_attr(n, name, val); }
    dirty = 1;
    return JS_UNDEFINED;
}
static JSValue f_attrs(JSContext *ctx, JSValueConst t, int argc, JSValueConst *a)
{
    char name[48], val[2048];
    int n = node_arg(ctx, a[0]), i;
    JSValue arr = JS_NewArray(ctx);
    (void)t; (void)argc;
    for (i = 0; n && dom_attr_at(n, i, name, sizeof(name), val, sizeof(val)); i++) {
        JSValue pair = JS_NewArray(ctx);
        JS_SetPropertyUint32(ctx, pair, 0, JS_NewString(ctx, name));
        JS_SetPropertyUint32(ctx, pair, 1, lat_str(ctx, val, -1));
        JS_SetPropertyUint32(ctx, arr, i, pair);
    }
    return arr;
}
static JSValue f_select(JSContext *ctx, JSValueConst t, int argc, JSValueConst *a)
{
    static int found[MAX_NODES];
    char sel[1024];
    int root = argc > 1 ? node_arg(ctx, a[1]) : 0, n, i, max = 0x7fffffff;
    JSValue arr;
    (void)t;
    if (argc > 2) JS_ToInt32(ctx, &max, a[2]);
    arg_lat(ctx, a[0], sel, sizeof(sel));
    n = css_select(sel, root, found, max < MAX_NODES ? max : MAX_NODES);
    if (n < 0) return JS_ThrowSyntaxError(ctx, "'%s' is not a valid selector", sel);
    arr = JS_NewArray(ctx);
    for (i = 0; i < n; i++) JS_SetPropertyUint32(ctx, arr, i, JS_NewInt32(ctx, found[i]));
    return arr;
}
static JSValue f_by_id(JSContext *ctx, JSValueConst t, int argc, JSValueConst *a)
{
    char id[256], val[256];
    int n, k, len;
    u32 h;
    (void)t; (void)argc;
    len = arg_lat(ctx, a[0], id, sizeof(id));
    if (!len) return JS_NewInt32(ctx, 0);
    h = hash_name(id, len, 0);
    for (n = 2; n < dom_count(); n++) {
        if (N[n].kind != K_ELEM || N[n].idh != h) continue;
        for (k = n; k && k != 1; k = N[k].parent) ;
        if (k != 1) continue;                                   /* staccato dalla pagina */
        if (dom_get_attr(n, "id", val, sizeof(val)) && !str_eq(val, id)) continue;
        return JS_NewInt32(ctx, n);
    }
    return JS_NewInt32(ctx, 0);
}
static JSValue f_create(JSContext *ctx, JSValueConst t, int argc, JSValueConst *a)
{
    char name[32];
    (void)t; (void)argc;
    arg_lat(ctx, a[0], name, sizeof(name));
    return JS_NewInt32(ctx, dom_new_element(name));
}
static JSValue f_create_text(JSContext *ctx, JSValueConst t, int argc, JSValueConst *a)
{
    static char buf[32768];
    int len;
    (void)t; (void)argc;
    len = arg_lat(ctx, a[0], buf, sizeof(buf));
    return JS_NewInt32(ctx, dom_new_text(buf, len));
}
static JSValue f_insert(JSContext *ctx, JSValueConst t, int argc, JSValueConst *a)
{
    int p = node_arg(ctx, a[0]), n = node_arg(ctx, a[1]), ref = argc > 2 ? node_arg(ctx, a[2]) : 0;
    (void)t;
    if (p && n) { dom_insert(p, n, ref); dirty = 1; }
    return JS_UNDEFINED;
}
static JSValue f_remove(JSContext *ctx, JSValueConst t, int argc, JSValueConst *a)
{
    int n = node_arg(ctx, a[0]);
    (void)t; (void)argc;
    if (n) { dom_remove(n); dirty = 1; }
    return JS_UNDEFINED;
}
static JSValue f_set_html(JSContext *ctx, JSValueConst t, int argc, JSValueConst *a)
{
    int n = node_arg(ctx, a[0]);
    size_t len;
    const char *s;
    char *b;
    (void)t; (void)argc;
    if (!n) return JS_UNDEFINED;
    s = JS_ToCStringLen(ctx, &len, a[1]);
    if (!s) return JS_EXCEPTION;
    b = kmalloc(len + 1);
    if (b) {
        memcpy(b, s, len);
        b[len] = 0;
        dom_set_html(n, b, ((DomStore *)page_doc->dom)->base);     /* il parser HTML capisce gia' l'UTF-8 */
        kfree(b);
    }
    JS_FreeCString(ctx, s);
    dirty = 1;
    return JS_UNDEFINED;
}
static JSValue f_style(JSContext *ctx, JSValueConst t, int argc, JSValueConst *a)
{
    char decl[1024];
    int n = node_arg(ctx, a[0]);
    (void)t; (void)argc;
    if (!n) return JS_UNDEFINED;
    arg_lat(ctx, a[1], decl, sizeof(decl));
    dom_add_style(n, decl);
    dirty = 1;
    return JS_UNDEFINED;
}
static JSValue f_display(JSContext *ctx, JSValueConst t, int argc, JSValueConst *a)
{
    static const char *const names[] = {"inline", "block", "none", "flex", "grid", "list-item", "table", "table-row",
                                        "table-cell", "inline-block", "inline-flex", "inline-grid"};
    int n = node_arg(ctx, a[0]);
    (void)t; (void)argc;
    if (!n || N[n].kind != K_ELEM || N[n].st.display > 11) return JS_NewString(ctx, "inline");
    return JS_NewString(ctx, names[N[n].st.display]);
}
/* getBoundingClientRect: il riquadro di tutto cio' che l'elemento ha disegnato */
static JSValue f_rect(JSContext *ctx, JSValueConst t, int argc, JSValueConst *a)
{
    int n = node_arg(ctx, a[0]), i, x0 = 1 << 30, y0 = 1 << 30, x1 = -(1 << 30), y1 = -(1 << 30);
    JSValue arr = JS_NewArray(ctx);
    (void)t; (void)argc;
    for (i = 0; n && page_doc->items && i < page_doc->count; i++) {
        const Item *it = &page_doc->items[i];
        int k = it->node;
        while (k && k != n) k = N[k].parent;
        if (!k || it->type == I_GROUP) continue;
        if (it->x < x0) x0 = it->x;
        if (it->y < y0) y0 = it->y;
        if (it->x + it->w > x1) x1 = it->x + it->w;
        if (it->y + it->h > y1) y1 = it->y + it->h;
    }
    if (x1 < x0) x0 = y0 = x1 = y1 = 0;
    JS_SetPropertyUint32(ctx, arr, 0, JS_NewInt32(ctx, x0));
    JS_SetPropertyUint32(ctx, arr, 1, JS_NewInt32(ctx, y0));
    JS_SetPropertyUint32(ctx, arr, 2, JS_NewInt32(ctx, x1 - x0));
    JS_SetPropertyUint32(ctx, arr, 3, JS_NewInt32(ctx, y1 - y0));
    return arr;
}
static Field *field_of(int n) { return n && N[n].field && N[n].field <= page_doc->field_count ? &page_doc->fields[N[n].field - 1] : 0; }
static JSValue f_field_get(JSContext *ctx, JSValueConst t, int argc, JSValueConst *a)
{
    Field *f = field_of(node_arg(ctx, a[0]));
    (void)t; (void)argc;
    return f ? lat_str(ctx, f->value, -1) : JS_NULL;
}
static JSValue f_field_set(JSContext *ctx, JSValueConst t, int argc, JSValueConst *a)
{
    Field *f = field_of(node_arg(ctx, a[0]));
    (void)t; (void)argc;
    if (f) { arg_lat(ctx, a[1], f->value, sizeof(f->value)); f->edited = 1; }
    return JS_UNDEFINED;
}
static JSValue f_checked(JSContext *ctx, JSValueConst t, int argc, JSValueConst *a)
{
    Field *f = field_of(node_arg(ctx, a[0]));
    (void)t;
    if (!f) return JS_NULL;                                         /* non e' un campo della pagina */
    if (argc > 1) f->checked = (u8)JS_ToBool(ctx, a[1]);
    return JS_NewBool(ctx, f->checked);
}
static JSValue f_cookie(JSContext *ctx, JSValueConst t, int argc, JSValueConst *a)
{
    static char buf[4096];
    (void)t;
    if (argc > 0) {
        arg_lat(ctx, a[0], buf, sizeof(buf));
        web_cookie_put(web_page_url(), buf);
        return JS_UNDEFINED;
    }
    web_cookie_get(web_page_url(), buf, sizeof(buf));
    return lat_str(ctx, buf, -1);
}
static JSValue f_navigate(JSContext *ctx, JSValueConst t, int argc, JSValueConst *a)
{
    char url[URL_MAX], full[URL_MAX];
    (void)t; (void)argc;
    arg_lat(ctx, a[0], url, sizeof(url));
    url_absolute(full, web_page_url(), url);
    web_navigate(full);
    return JS_UNDEFINED;
}
static JSValue f_url(JSContext *ctx, JSValueConst t, int argc, JSValueConst *a)
{ (void)t; (void)argc; (void)a; return lat_str(ctx, web_page_url(), -1); }
static JSValue f_title(JSContext *ctx, JSValueConst t, int argc, JSValueConst *a)
{
    (void)t;
    if (argc > 0) { arg_lat(ctx, a[0], page_doc->title, sizeof(page_doc->title)); return JS_UNDEFINED; }
    return lat_str(ctx, page_doc->title, -1);
}
static JSValue f_log(JSContext *ctx, JSValueConst t, int argc, JSValueConst *a)
{
    size_t len;
    const char *s = JS_ToCStringLen(ctx, &len, a[0]);
    (void)t; (void)argc;
    if (s) { js_console_write(s, (int)len); js_console_write("\n", 1); JS_FreeCString(ctx, s); }
    return JS_UNDEFINED;
}
static JSValue f_now(JSContext *ctx, JSValueConst t, int argc, JSValueConst *a)
{ (void)t; (void)argc; (void)a; return JS_NewFloat64(ctx, (double)ticks * 10.0); }
static JSValue f_timer(JSContext *ctx, JSValueConst t, int argc, JSValueConst *a)
{
    double ms = -1;
    (void)t; (void)argc;
    JS_ToFloat64(ctx, &ms, a[0]);
    next_timer = ms < 0 ? -1 : (long long)ms;
    return JS_UNDEFINED;
}
static JSValue f_viewport(JSContext *ctx, JSValueConst t, int argc, JSValueConst *a)
{
    JSValue arr = JS_NewArray(ctx);
    (void)t; (void)argc; (void)a;
    JS_SetPropertyUint32(ctx, arr, 0, JS_NewInt32(ctx, view_w));
    JS_SetPropertyUint32(ctx, arr, 1, JS_NewInt32(ctx, view_h));
    return arr;
}

/* richiesta di rete da fetch o XMLHttpRequest: la risposta arriva dopo, con js_page_response */
static JSValue f_request(JSContext *ctx, JSValueConst t, int argc, JSValueConst *a)
{
    static char headers[6144];
    char method[16], url[URL_MAX];
    int id = 0;
    size_t blen = 0;
    const u8 *body = 0;
    (void)t; (void)argc;
    JS_ToInt32(ctx, &id, a[0]);
    arg_lat(ctx, a[1], method, sizeof(method));
    arg_lat(ctx, a[2], url, sizeof(url));
    arg_lat(ctx, a[3], headers, sizeof(headers));
    if (JS_IsObject(a[4])) {
        body = JS_GetUint8Array(ctx, &blen, a[4]);
        if (!body) { JS_FreeValue(ctx, JS_GetException(ctx)); blen = 0; }
    }
    return JS_NewBool(ctx, web_request(id, method, url, headers, body, (int)blen));
}
/* TextEncoder e TextDecoder: stringa <-> byte UTF-8 */
static JSValue f_encode(JSContext *ctx, JSValueConst t, int argc, JSValueConst *a)
{
    size_t len;
    const char *s = JS_ToCStringLen(ctx, &len, a[0]);
    JSValue r;
    (void)t; (void)argc;
    if (!s) return JS_EXCEPTION;
    r = JS_NewUint8ArrayCopy(ctx, (const u8 *)s, len);
    JS_FreeCString(ctx, s);
    return r;
}
static JSValue f_decode(JSContext *ctx, JSValueConst t, int argc, JSValueConst *a)
{
    size_t len = 0;
    const u8 *b = JS_GetUint8Array(ctx, &len, a[0]);
    (void)t; (void)argc;
    if (!b) return JS_EXCEPTION;
    return JS_NewStringLen(ctx, (const char *)b, len);
}
static JSValue f_random(JSContext *ctx, JSValueConst t, int argc, JSValueConst *a)
{
    size_t len = 0;
    u8 *b = JS_GetUint8Array(ctx, &len, a[0]);
    (void)t; (void)argc;
    if (!b) return JS_EXCEPTION;
    tls_random(b, (int)len);
    return JS_UNDEFINED;
}

/* ---------- canvas 2D ----------
   Il canvas e' un'immagine della pagina (ARGB, non premoltiplicato). dom.js tiene lo stato
   (colori, trasformazioni, percorsi) e manda qui solo poligoni gia' trasformati. */
int canvas_new(int w, int h);
void ui_request_redraw(void);

static Image *canvas_of(JSContext *ctx, JSValueConst v)
{
    int n = node_arg(ctx, v);
    return n && N[n].kind == K_ELEM && N[n].img >= 0 && N[n].img < page_doc->image_count ? &page_doc->images[N[n].img] : 0;
}

/* d sotto, colore c con opacita' a (0..255) sopra */
static u32 over(u32 d, u32 c, int a)
{
    int da = (int)(d >> 24), oa, i;
    u32 r = 0;
    if (a <= 0) return d;
    if (a >= 255 || !da) return ((u32)(a > 255 ? 255 : a) << 24) | (c & 0xffffff);
    oa = a + da * (255 - a) / 255;
    for (i = 0; i < 24; i += 8) {
        int sc = (int)((c >> i) & 255), dc = (int)((d >> i) & 255);
        int v = (sc * a + dc * da * (255 - a) / 255) / (oa ? oa : 1);
        r |= (u32)(v > 255 ? 255 : v) << i;
    }
    return ((u32)oa << 24) | r;
}

static JSValue f_canvas_size(JSContext *ctx, JSValueConst t, int argc, JSValueConst *a)
{
    int n = node_arg(ctx, a[0]), w = 300, h = 150;
    Image *im = canvas_of(ctx, a[0]);
    u32 *px;
    (void)t; (void)argc;
    JS_ToInt32(ctx, &w, a[1]);
    JS_ToInt32(ctx, &h, a[2]);
    if (w < 1) w = 1;
    if (h < 1) h = 1;
    if (w > 2048) w = 2048;
    if (h > 2048) h = 2048;
    if (!im) {                                              /* un canvas senza immagine (troppi): si riprova */
        if (n && N[n].kind == K_ELEM && N[n].tag == T_IMG && N[n].img < 0) N[n].img = (short)canvas_new(w, h);
        if (n) { N[n].wattr = (short)w; N[n].hattr = (short)h; dirty = 1; }
        return JS_UNDEFINED;
    }
    px = kmalloc((u64)w * h * 4);                           /* cambiare misura lo svuota, come nei browser */
    if (!px) return JS_ThrowOutOfMemory(ctx);
    memset(px, 0, (u64)w * h * 4);
    kfree(im->pixels);
    im->pixels = px;
    im->w = w;
    im->h = h;
    N[n].wattr = (short)w;
    N[n].hattr = (short)h;
    dirty = 1;
    return JS_UNDEFINED;
}

/* riempie i poligoni (punti x,y; NaN separa i sottopercorsi) con 4 sotto-righe per pixel: bordi morbidi */
typedef struct { double x0, y0, x1, y1; int dir; } Edge;
static JSValue f_canvas_fill(JSContext *ctx, JSValueConst t, int argc, JSValueConst *a)
{
    Image *im = canvas_of(ctx, a[0]);
    JSValue arr = a[1];
    u32 color = 0;
    int rule = 0, n = 0, i, ne = 0, y, y0 = 1 << 30, y1 = -(1 << 30), alpha;
    double *pt = 0, cross[512];
    int wind[512];
    Edge *e = 0;
    static int cov[2050];
    (void)t; (void)argc;
    if (!im) return JS_UNDEFINED;
    JS_ToUint32(ctx, &color, a[2]);
    JS_ToInt32(ctx, &rule, a[3]);
    alpha = (int)(color >> 24);
    if (!alpha) return JS_UNDEFINED;
    {
        int64_t len = 0;
        JS_GetLength(ctx, arr, &len);
        if (len < 6 || len > 400000) return JS_UNDEFINED;
        n = (int)len;
        pt = kmalloc((u64)n * sizeof(double));
        e = kmalloc((u64)n * sizeof(Edge));
        if (!pt || !e) { kfree(pt); kfree(e); return JS_ThrowOutOfMemory(ctx); }
        for (i = 0; i < n; i++) {
            JSValue v = JS_GetPropertyUint32(ctx, arr, (u32)i);
            JS_ToFloat64(ctx, &pt[i], v);
            JS_FreeValue(ctx, v);
        }
    }
    /* lati, chiudendo ogni sottopercorso */
    {
        int start = -1, prev = -1;
        for (i = 0; i + 1 < n + 2; i += 2) {
            int end = i + 1 >= n || pt[i] != pt[i] || pt[i + 1] != pt[i + 1], k;
            for (k = 0; k < 2; k++) {
                int p0 = k == 0 ? prev : (end ? prev : -1), p1 = k == 0 ? (end ? -1 : i) : start;
                double ax, ay, bx, by;
                if (k == 1 && !end) break;
                if (p0 < 0 || p1 < 0 || p0 == p1) continue;
                ax = pt[p0]; ay = pt[p0 + 1]; bx = pt[p1]; by = pt[p1 + 1];
                if (ay == by) continue;
                e[ne].x0 = ax; e[ne].y0 = ay; e[ne].x1 = bx; e[ne].y1 = by;
                e[ne].dir = by > ay ? 1 : -1;
                if ((ay < by ? ay : by) < y0) y0 = (int)(ay < by ? ay : by);
                if ((ay > by ? ay : by) + 1 > y1) y1 = (int)(ay > by ? ay : by) + 1;
                ne++;
            }
            if (end) { start = prev = -1; if (i + 1 >= n) break; continue; }
            if (start < 0) start = i;
            prev = i;
        }
    }
    if (y0 < 0) y0 = 0;
    if (y1 > im->h) y1 = im->h;
    for (y = y0; y < y1; y++) {
        int s, x, minx = im->w, maxx = -1;
        for (s = 0; s < 4; s++) {
            double sy = y + (s + 0.5) / 4.0;
            int nc = 0, k, w = 0;
            for (k = 0; k < ne && nc < 512; k++) {
                const Edge *g = &e[k];
                double lo = g->y0 < g->y1 ? g->y0 : g->y1, hi = g->y0 < g->y1 ? g->y1 : g->y0, cx;
                int m;
                if (sy < lo || sy >= hi) continue;
                cx = g->x0 + (sy - g->y0) * (g->x1 - g->x0) / (g->y1 - g->y0);
                for (m = nc; m > 0 && cross[m - 1] > cx; m--) { cross[m] = cross[m - 1]; wind[m] = wind[m - 1]; }
                cross[m] = cx;
                wind[m] = g->dir;
                nc++;
            }
            for (k = 0; k + 1 <= nc; k++) {
                int inside;
                w += rule ? 1 : wind[k];
                inside = rule ? (w & 1) : w != 0;
                if (inside && k + 1 < nc) {
                    double xa = cross[k], xb = cross[k + 1];
                    int ia, ib;
                    if (xa < 0) xa = 0;
                    if (xb > im->w) xb = im->w;
                    if (xb <= xa) continue;
                    ia = (int)xa;
                    ib = (int)xb;
                    if (ia < minx) minx = ia;
                    if (ib > maxx) maxx = ib;
                    if (ia == ib) { cov[ia] += (int)((xb - xa) * 64); continue; }
                    cov[ia] += (int)((ia + 1 - xa) * 64);
                    for (x = ia + 1; x < ib; x++) cov[x] += 64;
                    if (ib < im->w) cov[ib] += (int)((xb - ib) * 64);
                }
            }
        }
        if (maxx >= im->w) maxx = im->w - 1;
        for (x = minx; x <= maxx; x++) {
            int c = cov[x];
            cov[x] = 0;
            if (c > 256) c = 256;
            if (c > 0) {
                u32 *p = &im->pixels[y * im->w + x];
                *p = over(*p, color, alpha * c / 256);
            }
        }
    }
    kfree(pt);
    kfree(e);
    ui_request_redraw();
    return JS_UNDEFINED;
}

static JSValue f_canvas_clear(JSContext *ctx, JSValueConst t, int argc, JSValueConst *a)
{
    Image *im = canvas_of(ctx, a[0]);
    double v[4];
    int i, x0, y0, x1, y1, y;
    (void)t; (void)argc;
    if (!im) return JS_UNDEFINED;
    for (i = 0; i < 4; i++) JS_ToFloat64(ctx, &v[i], a[i + 1]);
    x0 = (int)v[0]; y0 = (int)v[1]; x1 = (int)(v[0] + v[2] + 0.999); y1 = (int)(v[1] + v[3] + 0.999);
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > im->w) x1 = im->w;
    if (y1 > im->h) y1 = im->h;
    for (y = y0; y < y1; y++) for (i = x0; i < x1; i++) im->pixels[y * im->w + i] = 0;
    ui_request_redraw();
    return JS_UNDEFINED;
}

/* testo con i caratteri del sistema: x, y in alto a sinistra */
static JSValue f_canvas_text(JSContext *ctx, JSValueConst t, int argc, JSValueConst *a)
{
    Image *im = canvas_of(ctx, a[0]);
    char text[512];
    double fx = 0, fy = 0;
    u32 color = 0, *tmp;
    int font = F_BODY, tw, th, x0, y0, i, j;
    (void)t; (void)argc;
    if (!im) return JS_UNDEFINED;
    arg_lat(ctx, a[1], text, sizeof(text));
    JS_ToFloat64(ctx, &fx, a[2]);
    JS_ToFloat64(ctx, &fy, a[3]);
    JS_ToUint32(ctx, &color, a[4]);
    JS_ToInt32(ctx, &font, a[5]);
    if (font < 0 || font > F_SERIF_BIG) font = F_BODY;
    tw = ui_width(text, font) + 2;
    th = ui_height(font) + 2;
    if (!text[0] || tw > 4096) return JS_UNDEFINED;
    tmp = kmalloc((u64)tw * th * 4);
    if (!tmp) return JS_UNDEFINED;
    memset(tmp, 0, (u64)tw * th * 4);
    gfx_target(tmp, tw, th);                                /* bianco su nero: il rosso dice quanto copre */
    ui_text(0, 0, text, 0xffffff, font);
    gfx_target(0, 0, 0);
    x0 = (int)(fx + (fx < 0 ? -0.5 : 0.5));
    y0 = (int)(fy + (fy < 0 ? -0.5 : 0.5));
    for (j = 0; j < th; j++) {
        int y = y0 + j;
        if (y < 0 || y >= im->h) continue;
        for (i = 0; i < tw; i++) {
            int x = x0 + i, c = (int)((tmp[j * tw + i] >> 16) & 255);
            if (x < 0 || x >= im->w || !c) continue;
            im->pixels[y * im->w + x] = over(im->pixels[y * im->w + x], color, (int)(color >> 24) * c / 255);
        }
    }
    kfree(tmp);
    ui_request_redraw();
    return JS_UNDEFINED;
}
static JSValue f_text_width(JSContext *ctx, JSValueConst t, int argc, JSValueConst *a)
{
    char text[1024];
    int font = F_BODY;
    (void)t; (void)argc;
    arg_lat(ctx, a[0], text, sizeof(text));
    JS_ToInt32(ctx, &font, a[1]);
    if (font < 0 || font > F_SERIF_BIG) font = F_BODY;
    return JS_NewInt32(ctx, ui_width(text, font));
}
static JSValue f_font_heights(JSContext *ctx, JSValueConst t, int argc, JSValueConst *a)
{
    JSValue arr = JS_NewArray(ctx);
    int i;
    (void)t; (void)argc; (void)a;
    for (i = 0; i <= F_SERIF_BIG; i++) JS_SetPropertyUint32(ctx, arr, (u32)i, JS_NewInt32(ctx, ui_height(i)));
    return arr;
}

/* getImageData: byte RGBA */
static JSValue f_canvas_get(JSContext *ctx, JSValueConst t, int argc, JSValueConst *a)
{
    Image *im = canvas_of(ctx, a[0]);
    int v[4], i, j;
    u8 *b;
    JSValue r;
    (void)t; (void)argc;
    for (i = 0; i < 4; i++) { v[i] = 0; JS_ToInt32(ctx, &v[i], a[i + 1]); }
    if (v[2] < 1 || v[3] < 1 || (long long)v[2] * v[3] > 4 * 1024 * 1024) return JS_ThrowRangeError(ctx, "getImageData: bad size");
    b = kmalloc((u64)v[2] * v[3] * 4);
    if (!b) return JS_ThrowOutOfMemory(ctx);
    memset(b, 0, (u64)v[2] * v[3] * 4);
    for (j = 0; im && j < v[3]; j++) {
        int y = v[1] + j;
        if (y < 0 || y >= im->h) continue;
        for (i = 0; i < v[2]; i++) {
            int x = v[0] + i;
            u32 c;
            u8 *o = b + ((u64)j * v[2] + i) * 4;
            if (x < 0 || x >= im->w) continue;
            c = im->pixels[y * im->w + x];
            o[0] = (u8)(c >> 16); o[1] = (u8)(c >> 8); o[2] = (u8)c; o[3] = (u8)(c >> 24);
        }
    }
    r = JS_NewUint8ArrayCopy(ctx, b, (size_t)v[2] * v[3] * 4);
    kfree(b);
    return r;
}
/* putImageData: sostituisce i pixel, senza fondere */
static JSValue f_canvas_put(JSContext *ctx, JSValueConst t, int argc, JSValueConst *a)
{
    Image *im = canvas_of(ctx, a[0]);
    size_t len = 0;
    const u8 *b = JS_GetUint8Array(ctx, &len, a[1]);
    int v[4], i, j;
    (void)t; (void)argc;
    if (!b) { JS_FreeValue(ctx, JS_GetException(ctx)); return JS_UNDEFINED; }
    for (i = 0; i < 4; i++) { v[i] = 0; JS_ToInt32(ctx, &v[i], a[i + 2]); }
    if (!im || (size_t)v[2] * v[3] * 4 > len) return JS_UNDEFINED;
    for (j = 0; j < v[3]; j++) {
        int y = v[1] + j;
        if (y < 0 || y >= im->h) continue;
        for (i = 0; i < v[2]; i++) {
            int x = v[0] + i;
            const u8 *p = b + ((size_t)j * v[2] + i) * 4;
            if (x < 0 || x >= im->w) continue;
            im->pixels[y * im->w + x] = ((u32)p[3] << 24) | ((u32)p[0] << 16) | ((u32)p[1] << 8) | p[2];
        }
    }
    ui_request_redraw();
    return JS_UNDEFINED;
}
/* drawImage da un altro canvas o da un'immagine gia' scaricata, punto piu' vicino */
static JSValue f_canvas_draw(JSContext *ctx, JSValueConst t, int argc, JSValueConst *a)
{
    Image *dst = canvas_of(ctx, a[0]), *src = canvas_of(ctx, a[1]);
    double v[8];
    int alpha = 255, i, j, x0, y0, x1, y1;
    (void)t; (void)argc;
    if (!dst || !src || !src->pixels) return JS_NewBool(ctx, 0);
    for (i = 0; i < 8; i++) JS_ToFloat64(ctx, &v[i], a[i + 2]);
    JS_ToInt32(ctx, &alpha, a[10]);
    if (v[2] <= 0 || v[3] <= 0 || v[6] <= 0 || v[7] <= 0) return JS_NewBool(ctx, 1);
    x0 = (int)v[4]; y0 = (int)v[5]; x1 = (int)(v[4] + v[6]); y1 = (int)(v[5] + v[7]);
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > dst->w) x1 = dst->w;
    if (y1 > dst->h) y1 = dst->h;
    for (j = y0; j < y1; j++) {
        int sy = (int)(v[1] + (j + 0.5 - v[5]) * v[3] / v[7]);
        if (sy < 0 || sy >= src->h) continue;
        for (i = x0; i < x1; i++) {
            int sx = (int)(v[0] + (i + 0.5 - v[4]) * v[2] / v[6]);
            u32 c;
            if (sx < 0 || sx >= src->w) continue;
            c = src->pixels[sy * src->w + sx];
            dst->pixels[j * dst->w + i] = over(dst->pixels[j * dst->w + i], c, (int)(c >> 24) * alpha / 255);
        }
    }
    ui_request_redraw();
    return JS_NewBool(ctx, 1);
}
static JSValue f_image_size(JSContext *ctx, JSValueConst t, int argc, JSValueConst *a)
{
    Image *im = canvas_of(ctx, a[0]);
    JSValue arr = JS_NewArray(ctx);
    (void)t; (void)argc;
    JS_SetPropertyUint32(ctx, arr, 0, JS_NewInt32(ctx, im && im->pixels ? im->w : 0));
    JS_SetPropertyUint32(ctx, arr, 1, JS_NewInt32(ctx, im && im->pixels ? im->h : 0));
    return arr;
}

static const JSCFunctionListEntry dom_funcs[] = {
    JS_CFUNC_DEF("kind", 1, f_kind), JS_CFUNC_DEF("tag", 1, f_tag), JS_CFUNC_DEF("parent", 1, f_parent),
    JS_CFUNC_DEF("first", 1, f_first), JS_CFUNC_DEF("last", 1, f_last), JS_CFUNC_DEF("next", 1, f_next),
    JS_CFUNC_DEF("prev", 1, f_prev), JS_CFUNC_DEF("text", 1, f_text), JS_CFUNC_DEF("setText", 2, f_set_text),
    JS_CFUNC_DEF("attr", 2, f_attr), JS_CFUNC_DEF("setAttr", 3, f_set_attr), JS_CFUNC_DEF("attrs", 1, f_attrs),
    JS_CFUNC_DEF("select", 3, f_select), JS_CFUNC_DEF("byId", 1, f_by_id), JS_CFUNC_DEF("create", 1, f_create), JS_CFUNC_DEF("createText", 1, f_create_text),
    JS_CFUNC_DEF("insert", 3, f_insert), JS_CFUNC_DEF("remove", 1, f_remove), JS_CFUNC_DEF("setHTML", 2, f_set_html),
    JS_CFUNC_DEF("style", 2, f_style), JS_CFUNC_DEF("display", 1, f_display), JS_CFUNC_DEF("rect", 1, f_rect),
    JS_CFUNC_DEF("fieldGet", 1, f_field_get), JS_CFUNC_DEF("fieldSet", 2, f_field_set), JS_CFUNC_DEF("checked", 2, f_checked),
    JS_CFUNC_DEF("cookie", 1, f_cookie), JS_CFUNC_DEF("navigate", 1, f_navigate), JS_CFUNC_DEF("url", 0, f_url),
    JS_CFUNC_DEF("title", 1, f_title), JS_CFUNC_DEF("log", 1, f_log), JS_CFUNC_DEF("now", 0, f_now),
    JS_CFUNC_DEF("timer", 1, f_timer), JS_CFUNC_DEF("viewport", 0, f_viewport),
    JS_CFUNC_DEF("request", 5, f_request), JS_CFUNC_DEF("encode", 1, f_encode), JS_CFUNC_DEF("decode", 1, f_decode),
    JS_CFUNC_DEF("random", 1, f_random),
    JS_CFUNC_DEF("canvasSize", 3, f_canvas_size), JS_CFUNC_DEF("canvasFill", 4, f_canvas_fill), JS_CFUNC_DEF("canvasClear", 5, f_canvas_clear),
    JS_CFUNC_DEF("canvasText", 6, f_canvas_text), JS_CFUNC_DEF("textWidth", 2, f_text_width), JS_CFUNC_DEF("fontHeights", 0, f_font_heights),
    JS_CFUNC_DEF("canvasGet", 5, f_canvas_get), JS_CFUNC_DEF("canvasPut", 6, f_canvas_put), JS_CFUNC_DEF("canvasDraw", 11, f_canvas_draw),
    JS_CFUNC_DEF("imageSize", 1, f_image_size),
};

/* ---------- esecuzione ---------- */

static int interrupt(JSContext *rt, void *opaque)
{
    (void)rt; (void)opaque;
    return ticks > deadline;                /* troppo lungo: si ferma, la pagina resta usabile */
}

static void report(JSContext *ctx)
{
    JSValue e = JS_GetException(ctx), st;
    const char *s = JS_ToCString(ctx, e);
    js_console_write("Errore: ", 8);
    if (s) { js_console_write(s, str_len(s)); JS_FreeCString(ctx, s); }
    js_console_write("\n", 1);
    st = JS_GetPropertyStr(ctx, e, "stack");
    if (!JS_IsUndefined(st)) {
        s = JS_ToCString(ctx, st);
        if (s) { js_console_write(s, str_len(s) > 400 ? 400 : str_len(s)); JS_FreeCString(ctx, s); }
    }
    JS_FreeValue(ctx, st);
    JS_FreeValue(ctx, e);
}

static JSRuntime *new_runtime(void)
{
    JSRuntime *rt = JS_NewRuntime();
    if (!rt) return 0;
    JS_SetMemoryLimit(rt, JS_MEMORY);
    JS_SetMaxStackSize(rt, JS_STACK - 64 * 1024);
    JS_SetInterruptHandler(rt, interrupt, 0);
    return rt;
}

/* Ogni ingresso nel motore passa di qui: pila propria, tempo limitato, lavori in sospeso (Promise). */
typedef struct { void (*fn)(void *); void *arg; JSRuntime *rt; } Entry;
static void enter_inner(void *p)
{
    Entry *e = p;
    JSContext *c;
    JS_UpdateStackTop(e->rt);
    e->fn(e->arg);
    while (JS_ExecutePendingJob(e->rt, &c) > 0 && ticks <= deadline) ;
}
static void enter(JSRuntime *rt, void (*fn)(void *), void *arg)
{
    Entry e;
    e.fn = fn; e.arg = arg; e.rt = rt;
    if (!stack_mem) stack_mem = kmalloc(JS_STACK);
    if (!stack_mem) return;
    deadline = ticks + JS_SLICE;
    depth++;
    if (depth == 1) js_switch_call(enter_inner, &e, stack_mem + JS_STACK - 64);
    else enter_inner(&e);
    depth--;
}

static void after_page_call(void)
{
    if (dirty && page_doc && page_doc->dom) {
        dirty = 0;
        dom_restyle(page_doc, page_doc->layout_w ? page_doc->layout_w : view_w);
    }
}

typedef struct { const char *code; int len; const char *name; int flags; JSValue result; } EvalArg;
static void do_eval(void *p)
{
    EvalArg *a = p;
    JSContext *ctx = page_ctx;
    a->result = JS_Eval(ctx, a->code, a->len, a->name, a->flags);
    if (JS_IsException(a->result)) report(ctx);
    JS_FreeValue(ctx, a->result);
}

static JSValue tig;                        /* __tiglio di dom.js: cosi' una pagina non lo puo' sostituire */
static int tig_set;

/* Promise rifiutate e mai gestite: nella console, come nei browser */
static void rejected(JSContext *ctx, JSValueConst promise, JSValueConst reason, bool handled, void *opaque)
{
    const char *s;
    JSValue st;
    (void)promise; (void)opaque;
    if (handled) return;
    s = JS_ToCString(ctx, reason);
    js_console_write("Promise rifiutata: ", 19);
    if (s) { js_console_write(s, str_len(s)); JS_FreeCString(ctx, s); }
    js_console_write("\n", 1);
    if (JS_IsObject(reason)) {
        st = JS_GetPropertyStr(ctx, reason, "stack");
        if (JS_IsString(st) && (s = JS_ToCString(ctx, st))) { js_console_write(s, str_len(s) > 300 ? 300 : str_len(s)); JS_FreeCString(ctx, s); }
        JS_FreeValue(ctx, st);
    }
    if (JS_HasException(ctx)) JS_FreeValue(ctx, JS_GetException(ctx));
}

/* ---------- moduli (type=module, import, import()) ----------
   QuickJS vuole i moduli subito, ma qui arrivano dalla rete. Allora ogni modulo si compila
   appena arriva, si guardano i suoi import e si scaricano; quando non manca piu' nulla,
   i moduli in attesa si eseguono. Niente si blocca nel frattempo. */

#define MOD_MAX 400
#define WAIT_MAX 64
typedef struct { char *url; u8 state; } Mod;         /* 0 da scaricare, 1 in arrivo, 2 pronto, 3 non riuscito */
typedef struct { u8 type; JSValue value; char *base, *spec; } Waiter;   /* 0 modulo nella pagina, 1 con src, 2 import() */
static Mod mods[MOD_MAX];
static int mod_count, inline_count;
static Waiter waiters[WAIT_MAX];
static int waiter_count;

static int mod_find(const char *url)
{
    int i;
    for (i = 0; i < mod_count; i++) if (str_eq(mods[i].url, url)) return i;
    return -1;
}
static void mod_want(const char *url)
{
    int n = str_len(url);
    if (mod_find(url) >= 0 || mod_count >= MOD_MAX) return;
    mods[mod_count].url = kmalloc((u64)n + 1);
    if (!mods[mod_count].url) return;
    memcpy(mods[mod_count].url, url, n + 1);
    mods[mod_count++].state = 0;
}
static int mod_pending(void)
{
    int i;
    for (i = 0; i < mod_count; i++) if (mods[i].state < 2) return 1;
    return 0;
}
static char *dup_text(const char *s)
{
    int n = str_len(s);
    char *c = kmalloc((u64)n + 1);
    if (c) memcpy(c, s, n + 1);
    return c;
}

/* specificatore -> indirizzo, con la mappa degli import della pagina (in dom.js) */
static char *mod_normalize(JSContext *ctx, const char *base, const char *name, void *opaque)
{
    JSValue f, args[2], r;
    char *out = 0;
    (void)opaque;
    if (!tig_set) { JS_ThrowTypeError(ctx, "modules are not available"); return 0; }
    f = JS_GetPropertyStr(ctx, tig, "resolve");
    args[0] = JS_NewString(ctx, name);
    args[1] = JS_NewString(ctx, base);
    r = JS_Call(ctx, f, tig, 2, args);
    if (!JS_IsException(r)) {
        const char *u = JS_IsString(r) ? JS_ToCString(ctx, r) : 0;
        if (u) { out = js_strdup(ctx, u); JS_FreeCString(ctx, u); }
        else JS_ThrowTypeError(ctx, "Failed to resolve module specifier \"%s\"", name);
    }
    JS_FreeValue(ctx, r);
    JS_FreeValue(ctx, args[0]);
    JS_FreeValue(ctx, args[1]);
    JS_FreeValue(ctx, f);
    return out;
}
/* chi arriva qui e' un modulo che non si e' potuto scaricare o compilare */
static JSModuleDef *mod_loader(JSContext *ctx, const char *name, void *opaque)
{
    (void)opaque;
    JS_ThrowReferenceError(ctx, "could not load module '%s'", name);
    return 0;
}

/* compila senza eseguire, mette import.meta.url e chiede i moduli importati */
static JSValue mod_compile(JSContext *ctx, const char *code, int len, const char *name, const char *url)
{
    char spec[URL_MAX];
    JSValue f = JS_Eval(ctx, code, len, name, JS_EVAL_TYPE_MODULE | JS_EVAL_FLAG_COMPILE_ONLY | JS_EVAL_FLAG_NO_RESOLVE), meta;
    JSModuleDef *m;
    int i;
    if (JS_IsException(f)) { report(ctx); return f; }
    m = JS_VALUE_GET_PTR(f);
    meta = JS_GetImportMeta(ctx, m);
    if (JS_IsObject(meta)) JS_SetPropertyStr(ctx, meta, "url", JS_NewString(ctx, url));
    JS_FreeValue(ctx, meta);
    for (i = 0; JS_TiglioModuleRequest(ctx, m, i, spec, sizeof(spec)); i++) {
        char *u = mod_normalize(ctx, name, spec, 0);
        if (!u) { report(ctx); continue; }
        mod_want(u);
        js_free(ctx, u);
    }
    return f;
}

static void run_waiters(void *p)
{
    JSContext *ctx = page_ctx;
    (void)p;
    while (waiter_count && !mod_pending()) {
        Waiter w = waiters[0];
        JSValue r, ex = JS_UNDEFINED;
        int i;
        for (i = 1; i < waiter_count; i++) waiters[i - 1] = waiters[i];
        waiter_count--;
        if (w.type == 0) {                                          /* modulo scritto nella pagina */
            if (JS_ResolveModule(ctx, w.value) < 0) { report(ctx); continue; }   /* QuickJS ha gia' liberato i moduli non risolti */
            r = JS_EvalFunction(ctx, w.value);
            if (JS_IsException(r)) report(ctx);
            JS_FreeValue(ctx, r);
        } else if (w.type == 1) {                                   /* <script type=module src=...> */
            r = JS_LoadModule(ctx, w.base, w.spec, JS_UNDEFINED);
            if (JS_IsException(r)) report(ctx);
            JS_FreeValue(ctx, r);
        } else {                                                    /* import() */
            r = JS_LoadModule(ctx, w.base, w.spec, JS_UNDEFINED);
            if (JS_IsException(r)) ex = JS_GetException(ctx);
            JS_FinishDynamicImport(ctx, w.value, r, ex);
        }
        kfree(w.base);
        kfree(w.spec);
    }
}

static void add_waiter(int type, JSValue v, const char *base, const char *spec)
{
    Waiter *w;
    if (waiter_count >= WAIT_MAX) { JS_FreeValue(page_ctx, v); return; }
    w = &waiters[waiter_count++];
    w->type = (u8)type;
    w->value = v;
    w->base = base ? dup_text(base) : 0;
    w->spec = spec ? dup_text(spec) : 0;
}

static void mod_dynamic(JSContext *ctx, const char *base, const char *spec, JSValue token, JSValueConst attrs, void *opaque)
{
    char *u = mod_normalize(ctx, base, spec, 0);
    (void)attrs; (void)opaque;
    if (!u) { JS_FinishDynamicImport(ctx, token, JS_EXCEPTION, JS_GetException(ctx)); return; }
    mod_want(u);
    js_free(ctx, u);
    add_waiter(2, token, base, spec);
    if (!mod_pending()) run_waiters(0);
}

int js_modules_busy(void)
{
    int i;
    for (i = 0; i < waiter_count; i++) if (waiters[i].type < 2) return 1;
    return 0;
}

const char *js_module_wanted(void)
{
    int i;
    if (!page_rt) return 0;
    for (i = 0; i < mod_count; i++)
        if (mods[i].state == 0) { mods[i].state = 1; return mods[i].url; }
    return 0;
}

typedef struct { const char *code; int len; const char *name, *url; int ok; } CompileArg;
static void do_compile(void *p)
{
    CompileArg *a = p;
    JSValue f = mod_compile(page_ctx, a->code, a->len, a->name, a->url);
    a->ok = !JS_IsException(f);
    JS_FreeValue(page_ctx, f);
}

void js_module_arrived(const char *url, const char *body, int n, int ok)
{
    int i = mod_find(url);
    if (!page_rt || i < 0) return;
    mods[i].state = 3;
    if (ok && body) {
        char *copy = kmalloc((u64)n + 1);
        if (copy) {
            CompileArg a;
            memcpy(copy, body, n);
            copy[n] = 0;
            a.code = copy; a.len = n; a.name = url; a.url = url; a.ok = 0;
            dom_use(page_doc);
            enter(page_rt, do_compile, &a);
            dom_done(page_doc);
            if (a.ok) mods[i].state = 2;
            kfree(copy);
        }
    } else {
        js_console_write("Modulo non scaricato: ", 22);
        js_console_write(url, str_len(url));
        js_console_write("\n", 1);
    }
    if (!mod_pending() && waiter_count) {
        dom_use(page_doc);
        enter(page_rt, run_waiters, 0);
        dom_done(page_doc);
        after_page_call();
    }
}

static void setup_page(void *p)
{
    JSContext *ctx = page_ctx;
    JSValue g = JS_GetGlobalObject(ctx), d = JS_NewObject(ctx), r;
    (void)p;
    JS_SetPropertyFunctionList(ctx, d, dom_funcs, (int)(sizeof(dom_funcs) / sizeof(dom_funcs[0])));
    JS_SetPropertyStr(ctx, g, "__dom", d);
    r = JS_Eval(ctx, dom_js, dom_js_len, "dom.js", JS_EVAL_TYPE_GLOBAL);
    if (JS_IsException(r)) report(ctx);
    JS_FreeValue(ctx, r);
    tig = JS_GetPropertyStr(ctx, g, "__tiglio");
    tig_set = 1;
    JS_FreeValue(ctx, g);
}

void js_page_close(Doc *d)
{
    int i;
    if (!page_rt || (d && d != page_doc)) return;
    for (i = 0; i < waiter_count; i++) { JS_FreeValue(page_ctx, waiters[i].value); kfree(waiters[i].base); kfree(waiters[i].spec); }
    waiter_count = 0;
    for (i = 0; i < mod_count; i++) kfree(mods[i].url);
    mod_count = inline_count = 0;
    if (tig_set) JS_FreeValue(page_ctx, tig);
    tig_set = 0;
    JS_FreeContext(page_ctx);
    JS_FreeRuntime(page_rt);
    page_rt = 0;
    page_ctx = 0;
    page_doc = 0;
    next_timer = -1;
}

void js_page_open(Doc *d)
{
    js_page_close(0);
    if (!d->dom) return;
    page_rt = new_runtime();
    if (!page_rt) return;
    page_ctx = JS_NewContext(page_rt);
    if (!page_ctx) { JS_FreeRuntime(page_rt); page_rt = 0; return; }
    JS_SetModuleLoaderFunc(page_rt, mod_normalize, mod_loader, 0);
    JS_SetDynamicImportFunc(page_rt, mod_dynamic, 0);
    JS_SetHostPromiseRejectionTracker(page_rt, rejected, 0);
    page_doc = d;
    dom_use(d);
    enter(page_rt, setup_page, 0);
    dom_done(d);
}

/* chiama __tiglio.<name>(args) */
typedef struct { const char *name; int argc; JSValue *argv; } TigCall;
static void do_tig_call(void *p)
{
    TigCall *c = p;
    JSValue f, r;
    int i;
    if (!tig_set) { for (i = 0; i < c->argc; i++) JS_FreeValue(page_ctx, c->argv[i]); return; }
    f = JS_GetPropertyStr(page_ctx, tig, c->name);
    r = JS_Call(page_ctx, f, tig, c->argc, c->argv);
    if (JS_IsException(r)) report(page_ctx);
    JS_FreeValue(page_ctx, r);
    JS_FreeValue(page_ctx, f);
    for (i = 0; i < c->argc; i++) JS_FreeValue(page_ctx, c->argv[i]);
}
static void tig_call(const char *name, int argc, JSValue *argv)
{
    TigCall c;
    c.name = name; c.argc = argc; c.argv = argv;
    dom_use(page_doc);
    enter(page_rt, do_tig_call, &c);
    dom_done(page_doc);
    after_page_call();
}

/* kind: 0 script classico, 1 modulo (code 0: da scaricare da name), 2 mappa degli import */
typedef struct { const char *code; int len; const char *name; int kind; } RunArg;
static void do_run(void *p)
{
    RunArg *a = p;
    JSContext *ctx = page_ctx;
    if (a->kind == 0) {
        JSValue r = JS_Eval(ctx, a->code, a->len, a->name, JS_EVAL_TYPE_GLOBAL);
        if (JS_IsException(r)) report(ctx);
        JS_FreeValue(ctx, r);
    } else if (a->kind == 1 && !a->code) {
        mod_want(a->name);
        add_waiter(1, JS_UNDEFINED, a->name, a->name);
    } else if (a->kind == 1) {
        char name[URL_MAX + 16], num[12];
        JSValue f;
        int k;
        str_copy(name, a->name, URL_MAX);                         /* ogni modulo nella pagina ha il suo nome */
        for (k = 0; name[k] && name[k] != '#'; k++) ;
        name[k] = 0;
        str_num(num, (u64)++inline_count, 1);
        str_copy(name + str_len(name), "#module", 8);
        str_copy(name + str_len(name), num, 12);
        f = mod_compile(ctx, a->code, a->len, name, a->name);
        if (!JS_IsException(f)) add_waiter(0, f, 0, 0);
    } else if (tig_set) {
        JSValue f = JS_GetPropertyStr(ctx, tig, "importmap"), arg = JS_NewStringLen(ctx, a->code, a->len), r;
        r = JS_Call(ctx, f, tig, 1, &arg);
        if (JS_IsException(r)) report(ctx);
        JS_FreeValue(ctx, r);
        JS_FreeValue(ctx, arg);
        JS_FreeValue(ctx, f);
    }
    if (a->kind == 1 && !mod_pending()) run_waiters(0);
}

void js_page_run(Doc *d, const char *code, int len, const char *name, int kind)
{
    RunArg a;
    char *copy = 0;
    if (!page_rt || d != page_doc) return;
    if (code) {
        copy = kmalloc((u64)len + 1);                           /* JS_Eval vuole il testo chiuso da uno zero */
        if (!copy) return;
        memcpy(copy, code, len);
        copy[len] = 0;
    }
    a.code = copy; a.len = len; a.name = name; a.kind = kind;
    dom_use(d);
    enter(page_rt, do_run, &a);
    dom_done(d);
    kfree(copy);
    after_page_call();
}

/* risposta a una richiesta di fetch/XMLHttpRequest; status 0: errore di rete */
void js_page_response(int id, int status, const char *head, int hlen, const char *body, int n, const char *url)
{
    JSValue argv[5];
    if (!page_rt) return;
    argv[0] = JS_NewInt32(page_ctx, id);
    argv[1] = JS_NewInt32(page_ctx, status);
    argv[2] = lat_str(page_ctx, head ? head : "", head ? hlen : 0);
    argv[3] = JS_NewUint8ArrayCopy(page_ctx, (const u8 *)(body ? body : ""), body ? n : 0);
    argv[4] = lat_str(page_ctx, url ? url : "", -1);
    tig_call("response", 5, argv);
}

static void call_global(const char *what)
{
    char code[96];
    int n;
    str_copy(code, what, sizeof(code));
    n = str_len(code);
    {
        EvalArg a;
        a.code = code; a.len = n; a.name = "<tiglio>"; a.flags = JS_EVAL_TYPE_GLOBAL;
        enter(page_rt, do_eval, &a);
    }
}

void js_page_ready(Doc *d)
{
    if (!page_rt || d != page_doc) return;
    dom_use(d);
    call_global("__tiglio.ready()");
    dom_done(d);
    after_page_call();
}

/* Clic o invio di un modulo: ritorna 1 se uno script ha chiesto di fermarlo (preventDefault). */
static int page_event(Doc *d, int node, const char *what)
{
    char code[64], num[16];
    JSValue g, r;
    int prevented = 0;
    if (!page_rt || d != page_doc || node <= 0) return 0;
    str_copy(code, what, sizeof(code));
    str_num(num, (u64)node, 1);
    str_copy(code + str_len(code), num, 16);
    str_copy(code + str_len(code), ")", 2);
    dom_use(d);
    call_global(code);
    g = JS_GetGlobalObject(page_ctx);
    r = JS_GetPropertyStr(page_ctx, g, "__tiglio_prevented");
    prevented = JS_ToBool(page_ctx, r) > 0;
    JS_FreeValue(page_ctx, r);
    JS_FreeValue(page_ctx, g);
    dom_done(d);
    after_page_call();
    return prevented;
}
int js_page_click(Doc *d, int node) { return page_event(d, node, "__tiglio.click("); }
int js_page_submit(Doc *d, int node) { return page_event(d, node, "__tiglio.submit("); }

/* Timer di setTimeout/setInterval e animazioni: si chiama dal ciclo principale. */
void js_poll(void)
{
    if (page_rt && waiter_count && !mod_pending()) {
        dom_use(page_doc);
        enter(page_rt, run_waiters, 0);
        dom_done(page_doc);
        after_page_call();
    }
    if (!page_rt || next_timer < 0 || (long long)ticks * 10 < next_timer) return;
    next_timer = -1;
    dom_use(page_doc);
    call_global("__tiglio.tick()");
    dom_done(page_doc);
    after_page_call();
}

int js_page_active(Doc *d) { return page_rt && d == page_doc; }

/* ---------- il comando js del terminale ---------- */

static JSRuntime *term_rt;
static JSContext *term_ctx;
typedef struct { const char *src; char *out; int max; } TermArg;

static void term_eval(void *p)
{
    TermArg *a = p;
    JSValue v = JS_Eval(term_ctx, a->src, str_len(a->src), "<terminale>", JS_EVAL_TYPE_GLOBAL);
    const char *s;
    if (JS_IsException(v)) {
        JSValue e = JS_GetException(term_ctx);
        s = JS_ToCString(term_ctx, e);
        str_copy(a->out, "Errore: ", a->max);
        if (s) { str_copy(a->out + 8, s, a->max - 8); JS_FreeCString(term_ctx, s); }
        JS_FreeValue(term_ctx, e);
    } else {
        s = JS_ToCString(term_ctx, v);
        str_copy(a->out, s ? s : "", a->max);
        if (s) JS_FreeCString(term_ctx, s);
    }
    JS_FreeValue(term_ctx, v);
    to_lat(a->out, str_len(a->out));
}

static void term_setup(void *p)
{
    static const char prelude[] =
        "globalThis.console={log:(...a)=>__log(a.map(String).join(' ')),error:(...a)=>__log(a.map(String).join(' ')),"
        "warn:(...a)=>__log(a.map(String).join(' ')),info:(...a)=>__log(a.map(String).join(' '))};";
    JSValue g = JS_GetGlobalObject(term_ctx), r;
    (void)p;
    JS_SetPropertyStr(term_ctx, g, "__log", JS_NewCFunction(term_ctx, f_log, "__log", 1));
    JS_FreeValue(term_ctx, g);
    r = JS_Eval(term_ctx, prelude, sizeof(prelude) - 1, "<prelude>", JS_EVAL_TYPE_GLOBAL);
    JS_FreeValue(term_ctx, r);
}

int js_eval_terminal(const char *src, char *out, int max)
{
    TermArg a;
    if (!term_rt) {
        term_rt = new_runtime();
        if (!term_rt) { str_copy(out, "Memoria insufficiente", max); return 0; }
        term_ctx = JS_NewContext(term_rt);
        if (!term_ctx) { str_copy(out, "Memoria insufficiente", max); return 0; }
        enter(term_rt, term_setup, 0);
    }
    a.src = src; a.out = out; a.max = max;
    enter(term_rt, term_eval, &a);
    return 1;
}

/* jsp: come js, ma nella pagina aperta (per capire cosa fa un sito) */
typedef struct { const char *src; char *out; int max; } PageEvalArg;
static void page_eval(void *p)
{
    PageEvalArg *a = p;
    JSValue v = JS_Eval(page_ctx, a->src, str_len(a->src), "<jsp>", JS_EVAL_TYPE_GLOBAL);
    const char *s;
    if (JS_IsException(v)) {
        JSValue e = JS_GetException(page_ctx);
        s = JS_ToCString(page_ctx, e);
        str_copy(a->out, "Errore: ", a->max);
        if (s) { str_copy(a->out + 8, s, a->max - 8); JS_FreeCString(page_ctx, s); }
        JS_FreeValue(page_ctx, e);
    } else {
        s = JS_ToCString(page_ctx, v);
        str_copy(a->out, s ? s : "", a->max);
        if (s) JS_FreeCString(page_ctx, s);
    }
    JS_FreeValue(page_ctx, v);
    to_lat(a->out, str_len(a->out));
}
int js_eval_page(const char *src, char *out, int max)
{
    PageEvalArg a;
    if (!page_rt) { str_copy(out, "Nessuna pagina con JavaScript aperta", max); return 0; }
    a.src = src; a.out = out; a.max = max;
    dom_use(page_doc);
    enter(page_rt, page_eval, &a);
    dom_done(page_doc);
    after_page_call();
    return 1;
}

u64 js_memory_used(void) { return js_heap_in_use(); }
