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
void web_navigate_post(const char *url, const char *body);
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
    debug_log(s, n);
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

/* ---------- testo: la pagina e JavaScript sono in UTF-8 ----------
   Nella pagina ci puo' essere qualche byte Latin-1 (vecchie pagine, testi del sistema): diventa il carattere giusto. */

static JSValue lat_str(JSContext *ctx, const char *s, int n)
{
    static char buf[65536];
    char *b = buf;
    const char *end;
    int o = 0;
    JSValue v;
    if (n < 0) n = str_len(s);
    end = s + n;
    if (n * 2 + 4 > (int)sizeof(buf)) b = kmalloc((u64)n * 2 + 4);
    if (!b) return JS_NewString(ctx, "");
    while (s < end) {
        const char *q = s;
        u32 c = utf8_get(&q);
        if (q == s) { q = s + 1; c = 0; }                   /* uno zero in mezzo */
        if (q > end) { c = (u8)*s; q = s + 1; }           /* carattere tagliato in fondo */
        o += utf8_put(c, b + o);
        s = q;
    }
    v = JS_NewStringLen(ctx, b, o);
    if (b != buf) kfree(b);
    return v;
}

/* UTF-8 lungo n: se in fondo c'e' un pezzo di carattere lo toglie */
static int to_lat(char *s, int n)
{
    int b = n - 1, need;
    while (b >= 0 && b > n - 4 && ((u8)s[b] & 0xC0) == 0x80) b--;
    if (b >= 0 && ((u8)s[b] & 0x80)) {
        need = (u8)s[b] >= 0xF0 ? 4 : (u8)s[b] >= 0xE0 ? 3 : (u8)s[b] >= 0xC0 ? 2 : 1;
        if (n - b < need) n = b;
    }
    s[n] = 0;
    return n;
}

/* stringa JavaScript -> UTF-8 in un buffer (troncata a max senza spezzare caratteri) */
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

#define arg_text arg_lat

/* ---------- la pagina ---------- */

static JSRuntime *page_rt;
static JSContext *page_ctx;
static Doc *page_doc;
static int dirty;
static long long next_timer = -1;       /* ms del prossimo timer, -1 nessuno */

/* ---------- worker: contesti in piu' nello stesso motore, con messaggi in coda ---------- */
#define WK_MAX 8
#define QUEUE_MAX (32 * 1024 * 1024)
typedef struct Msg { struct Msg *next; char type; int len; char data[1]; } Msg;
typedef struct {
    int used, ending;
    JSContext *ctx;
    JSValue tig;
    int tig_set;
    long long next_timer;
    Msg *in, *in_last, *out, *out_last;
    int in_bytes, out_bytes;
    char url[URL_MAX], name[64];
    char *start;                        /* codice da eseguire al primo giro */
    int start_len, start_module;
} Worker;
static Worker wks[WK_MAX + 1];          /* 0 e' la pagina */
static int wk_of(JSContext *ctx) { return ctx ? (int)(u64)JS_GetContextOpaque(ctx) : 0; }
static JSContext *ctx_of(int k) { return k > 0 && k <= WK_MAX && wks[k].used ? wks[k].ctx : k == 0 ? page_ctx : 0; }

static void msg_push(Msg **first, Msg **last, int *bytes, char type, const char *data, int len)
{
    Msg *m;
    if (*bytes + len > QUEUE_MAX) { js_console_write("Worker: troppi messaggi in coda\n", 32); return; }
    m = kmalloc(sizeof(Msg) + (u64)len);
    if (!m) return;
    m->next = 0;
    m->type = type;
    m->len = len;
    memcpy(m->data, data, len);
    m->data[len] = 0;
    if (*last) (*last)->next = m; else *first = m;
    *last = m;
    *bytes += len;
}
static Msg *msg_pop(Msg **first, Msg **last, int *bytes)
{
    Msg *m = *first;
    if (!m) return 0;
    *first = m->next;
    if (!*first) *last = 0;
    *bytes -= m->len;
    return m;
}

/* eventi dei WebSocket: arrivano dalla rete, si consegnano nel ciclo (js_poll) */
typedef struct WsEv { struct WsEv *next; int id, type, a, n; char data[1]; } WsEv;     /* type 0 aperto, 1 messaggio, 2 chiuso */
static WsEv *wsev_first, *wsev_last;
static void wsev_push(int id, int type, int a, const void *data, int n)
{
    WsEv *e = kmalloc(sizeof(WsEv) + (u64)n);
    if (!e) return;
    e->next = 0; e->id = id; e->type = type; e->a = a; e->n = n;
    if (n) memcpy(e->data, data, n);
    e->data[n] = 0;
    if (wsev_last) wsev_last->next = e; else wsev_first = e;
    wsev_last = e;
}
void js_ws_open(int id, const char *protocol) { wsev_push(id, 0, 0, protocol, str_len(protocol)); }
void js_ws_message(int id, const u8 *data, int n, int text) { wsev_push(id, 1, text, data, n); }
void js_ws_close(int id, int code, const char *reason, int clean) { wsev_push(id, 2, code | (clean ? 0x10000 : 0), reason, str_len(reason)); }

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
    if (argc > 1 && JS_IsString(a[1])) {                /* form.submit() con method="post" */
        static char body[4096];
        arg_lat(ctx, a[1], body, sizeof(body));
        web_navigate_post(full, body);
    } else web_navigate(full);
    return JS_UNDEFINED;
}
static JSValue f_url(JSContext *ctx, JSValueConst t, int argc, JSValueConst *a)
{
    int k = wk_of(ctx);
    (void)t; (void)argc; (void)a;
    return lat_str(ctx, k ? wks[k].url : web_page_url(), -1);
}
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
static void report(JSContext *ctx);
/* Script aggiunti dalla pagina (document.createElement('script')): si eseguono col loro nome,
   cosi' gli errori dicono da che file vengono. */
static JSValue f_eval(JSContext *ctx, JSValueConst t, int argc, JSValueConst *a)
{
    size_t len;
    const char *code = JS_ToCStringLen(ctx, &len, a[0]), *name = argc > 1 ? JS_ToCString(ctx, a[1]) : 0;
    JSValue r;
    int ok;
    (void)t;
    if (!code) { if (name) JS_FreeCString(ctx, name); return JS_FALSE; }
    r = JS_Eval(ctx, code, len, name ? name : "<script>", JS_EVAL_TYPE_GLOBAL);
    ok = !JS_IsException(r);
    if (!ok) report(ctx);
    JS_FreeValue(ctx, r);
    JS_FreeCString(ctx, code);
    if (name) JS_FreeCString(ctx, name);
    return JS_NewBool(ctx, ok);
}
static JSValue f_now(JSContext *ctx, JSValueConst t, int argc, JSValueConst *a)
{ (void)t; (void)argc; (void)a; return JS_NewFloat64(ctx, (double)ticks * 10.0); }
static JSValue f_timer(JSContext *ctx, JSValueConst t, int argc, JSValueConst *a)
{
    double ms = -1;
    (void)t; (void)argc;
    JS_ToFloat64(ctx, &ms, a[0]);
    if (wk_of(ctx)) wks[wk_of(ctx)].next_timer = ms < 0 ? -1 : (long long)ms;
    else next_timer = ms < 0 ? -1 : (long long)ms;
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
    id = (id & 0xffffff) | (wk_of(ctx) << 24);                /* la risposta torna al worker giusto */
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
    kfree(im->clip);
    im->clip = 0;
    im->pixels = px;
    im->w = w;
    im->h = h;
    N[n].wattr = (short)w;
    N[n].hattr = (short)h;
    dirty = 1;
    return JS_UNDEFINED;
}

/* ---- pittura: colore, sfumature, motivi; ritaglio; modi di fusione ---- */
double sqrt(double);
double atan2(double, double);
double floor(double);

typedef struct {
    int kind;                       /* 0 colore, 1 lineare, 2 radiale, 3 conica, 4 motivo */
    u32 color;
    int alpha;                      /* opacita' globale per sfumature e motivi */
    double inv[6], p[6];            /* inv: dal dispositivo allo spazio della sfumatura */
    u32 lut[256];
    Image *src;
    int rep;                        /* motivo: bit 0 ripete in x, bit 1 in y */
} Paint;

static double num_at(JSContext *ctx, JSValueConst arr, int i)
{
    double d = 0;
    JSValue v = JS_GetPropertyUint32(ctx, arr, (u32)i);
    JS_ToFloat64(ctx, &d, v);
    JS_FreeValue(ctx, v);
    return d;
}

static u32 mix(u32 a, u32 b, double t)
{
    u32 r = 0;
    int i;
    for (i = 0; i < 32; i += 8) {
        double x = (double)((a >> i) & 255), y = (double)((b >> i) & 255);
        int v = (int)(x + (y - x) * t + 0.5);
        r |= (u32)(v < 0 ? 0 : v > 255 ? 255 : v) << i;
    }
    return r;
}

/* JS manda [tipo, inv(6), parametri..., numero di tappe, (posizione, colore)...] oppure [4, inv(6), immagine, ripetizione] */
static int paint_read(JSContext *ctx, JSValueConst desc, u32 color, Paint *pa)
{
    int i, np, ns, at;
    memset(pa, 0, sizeof(*pa));
    pa->color = color;
    pa->alpha = (int)(color >> 24);
    if (!JS_IsObject(desc)) return 1;
    pa->kind = (int)num_at(ctx, desc, 0);
    for (i = 0; i < 6; i++) pa->inv[i] = num_at(ctx, desc, 1 + i);
    if (pa->kind == 4) {
        JSValue s = JS_GetPropertyUint32(ctx, desc, 7);
        pa->src = canvas_of(ctx, s);
        JS_FreeValue(ctx, s);
        pa->rep = (int)num_at(ctx, desc, 8);
        return pa->src && pa->src->pixels;
    }
    np = pa->kind == 1 ? 4 : pa->kind == 2 ? 6 : pa->kind == 3 ? 3 : 0;
    if (!np) { pa->kind = 0; return 1; }
    for (i = 0; i < np; i++) pa->p[i] = num_at(ctx, desc, 7 + i);
    at = 7 + np;
    ns = (int)num_at(ctx, desc, at++);
    if (ns <= 0 || ns > 256) return 0;
    for (i = 0; i < 256; i++) {
        double t = i / 255.0, o0 = num_at(ctx, desc, at), o1;
        int k;
        u32 c0 = (u32)num_at(ctx, desc, at + 1), c1;
        if (t <= o0 || ns == 1) { pa->lut[i] = c0; continue; }
        for (k = 1; k < ns; k++) {
            o1 = num_at(ctx, desc, at + 2 * k);
            c1 = (u32)num_at(ctx, desc, at + 2 * k + 1);
            if (t <= o1) break;
            o0 = o1;
            c0 = c1;
        }
        if (k == ns) pa->lut[i] = c0;
        else pa->lut[i] = o1 > o0 ? mix(c0, c1, (t - o0) / (o1 - o0)) : c1;
    }
    return 1;
}

/* colore (ARGB) nel punto x, y del canvas; alfa 0 fuori dalla sfumatura */
static u32 paint_at(const Paint *pa, double x, double y)
{
    double u, v, t = 0;
    u32 c;
    if (!pa->kind) return pa->color;
    u = pa->inv[0] * x + pa->inv[2] * y + pa->inv[4];
    v = pa->inv[1] * x + pa->inv[3] * y + pa->inv[5];
    if (pa->kind == 1) {
        double dx = pa->p[2] - pa->p[0], dy = pa->p[3] - pa->p[1], l = dx * dx + dy * dy;
        t = l > 0 ? ((u - pa->p[0]) * dx + (v - pa->p[1]) * dy) / l : 0;
    } else if (pa->kind == 2) {                                  /* due cerchi: il t piu' grande con raggio >= 0 */
        double cx = pa->p[3] - pa->p[0], cy = pa->p[4] - pa->p[1], dr = pa->p[5] - pa->p[2];
        double px = u - pa->p[0], py = v - pa->p[1];
        double A = cx * cx + cy * cy - dr * dr, B = px * cx + py * cy + pa->p[2] * dr, C = px * px + py * py - pa->p[2] * pa->p[2];
        if (A > -1e-9 && A < 1e-9) {
            if (B == 0) return 0;
            t = C / (2 * B);
        } else {
            double d = B * B - A * C, s, t1, t2;
            if (d < 0) return 0;
            s = sqrt(d);
            t1 = (B + s) / A;
            t2 = (B - s) / A;
            t = t1 > t2 ? t1 : t2;
            if (pa->p[2] + t * dr < 0) t = t1 > t2 ? t2 : t1;
        }
        if (pa->p[2] + t * dr < 0) return 0;
    } else if (pa->kind == 3) {
        t = (atan2(v - pa->p[2], u - pa->p[1]) - pa->p[0]) / 6.283185307179586;
        t -= floor(t);
    } else if (pa->kind == 4) {
        Image *s = pa->src;
        int sx = (int)floor(u), sy = (int)floor(v);
        if (pa->rep & 1) { sx %= s->w; if (sx < 0) sx += s->w; } else if (sx < 0 || sx >= s->w) return 0;
        if (pa->rep & 2) { sy %= s->h; if (sy < 0) sy += s->h; } else if (sy < 0 || sy >= s->h) return 0;
        c = s->pixels[sy * s->w + sx];
        return (c & 0xffffff) | ((u32)((int)(c >> 24) * pa->alpha / 255) << 24);
    }
    if (t < 0) t = 0;
    if (t > 1) t = 1;
    c = pa->lut[(int)(t * 255 + 0.5)];
    return (c & 0xffffff) | ((u32)((int)(c >> 24) * pa->alpha / 255) << 24);
}

/* fusione in spazio premoltiplicato: d sotto, s sopra con opacita' sa (0..255) */
static u32 blend(u32 d, u32 s, int sa, int op)
{
    int da = (int)(d >> 24), ra, i, sc, dc, rc[3];
    if (op == 0) return over(d, s, sa);
    switch (op) {
    case 1: ra = sa * (255 - da) / 255 + da; break;                 /* destination-over */
    case 2: ra = da * (255 - sa) / 255; break;                      /* destination-out */
    case 3: ra = da * sa / 255; break;                              /* destination-in */
    case 4: ra = sa * da / 255; break;                              /* source-in */
    case 5: ra = da; break;                                         /* source-atop */
    case 6: ra = sa + da > 255 ? 255 : sa + da; break;              /* lighter */
    case 7: ra = sa; break;                                         /* copy */
    case 8: ra = sa * (255 - da) / 255 + da * (255 - sa) / 255; break; /* xor */
    default: ra = sa + da * (255 - sa) / 255; break;                /* multiply, screen, darken, lighten */
    }
    if (ra <= 0) return 0;
    for (i = 0; i < 3; i++) {
        int sh = 16 - 8 * i, v;
        sc = (int)((s >> sh) & 255) * sa / 255;
        dc = (int)((d >> sh) & 255) * da / 255;
        switch (op) {
        case 1: v = sc * (255 - da) / 255 + dc; break;
        case 2: v = dc * (255 - sa) / 255; break;
        case 3: v = dc * sa / 255; break;
        case 4: v = sc * da / 255; break;
        case 5: v = sc * da / 255 + dc * (255 - sa) / 255; break;
        case 6: v = sc + dc; break;
        case 7: v = sc; break;
        case 8: v = sc * (255 - da) / 255 + dc * (255 - sa) / 255; break;
        case 9: v = sc * dc / 255 + sc * (255 - da) / 255 + dc * (255 - sa) / 255; break;
        case 10: v = sc + dc - sc * dc / 255; break;
        case 11: case 12: {
            int a1 = sc * da, a2 = dc * sa;
            v = (op == 11 ? (a1 < a2 ? a1 : a2) : (a1 > a2 ? a1 : a2)) / 255 + sc * (255 - da) / 255 + dc * (255 - sa) / 255;
            break; }
        default: v = sc + dc * (255 - sa) / 255; break;
        }
        v = v * 255 / ra;
        rc[i] = v > 255 ? 255 : v < 0 ? 0 : v;
    }
    return ((u32)(ra > 255 ? 255 : ra) << 24) | ((u32)rc[0] << 16) | ((u32)rc[1] << 8) | (u32)rc[2];
}

/* un pixel del canvas: copertura cov 0..256, rispettando il ritaglio */
static void put_px(Image *im, int x, int y, u32 s, int cov, int op)
{
    u32 *p = &im->pixels[y * im->w + x];
    int sa;
    if (cov <= 0) return;
    if (im->clip) cov = cov * im->clip[y * im->w + x] / 255;
    if (cov <= 0) return;
    sa = (int)(s >> 24) * cov / 256;
    if (sa <= 0 && (op == 0 || op == 1 || op == 6 || op >= 9)) return;
    *p = blend(*p, s, sa, op);
}

/* poligoni (punti x,y; NaN separa i sottopercorsi) -> copertura per riga, 4 sotto-righe per pixel: bordi morbidi */
typedef struct { double x0, y0, x1, y1; int dir; } Edge;
typedef void (*RowFn)(void *ud, int y, int x0, int x1, const int *cov);
static int cov_row[2050];

static int read_points(JSContext *ctx, JSValueConst arr, double **out)
{
    int64_t len = 0;
    int i, n;
    double *pt;
    *out = 0;
    JS_GetLength(ctx, arr, &len);
    if (len < 6 || len > 400000) return 0;
    n = (int)len;
    pt = kmalloc((u64)n * sizeof(double));
    if (!pt) return -1;
    for (i = 0; i < n; i++) pt[i] = num_at(ctx, arr, i);
    *out = pt;
    return n;
}

static int rasterize(const double *pt, int n, int rule, int W, int H, RowFn fn, void *ud)
{
    double cross[512];
    int wind[512], ne = 0, i, y, y0 = 1 << 30, y1 = -(1 << 30);
    Edge *e = kmalloc((u64)n * sizeof(Edge));
    if (!e) return -1;
    {                                                       /* lati, chiudendo ogni sottopercorso */
        int start = -1, prev = -1;
        for (i = 0; i + 1 < n + 2; i += 2) {
            int end = i + 1 >= n || pt[i] != pt[i] || pt[i + 1] != pt[i + 1], k;
            for (k = 0; k < 2; k++) {
                int p0 = k == 0 ? prev : (end ? prev : -1), p1 = k == 0 ? (end ? -1 : i) : start;
                double ax, ay, bx, by;
                if (k == 1 && !end) break;
                if (p0 < 0 || p1 < 0 || p0 == p1) continue;
                ax = pt[p0]; ay = pt[p0 + 1]; bx = pt[p1]; by = pt[p1 + 1];
                if (ay == by || ax != ax || bx != bx) continue;
                e[ne].x0 = ax; e[ne].y0 = ay; e[ne].x1 = bx; e[ne].y1 = by;
                e[ne].dir = by > ay ? 1 : -1;
                if ((ay < by ? ay : by) < y0) y0 = (int)floor(ay < by ? ay : by);
                if ((ay > by ? ay : by) + 1 > y1) y1 = (int)(ay > by ? ay : by) + 1;
                ne++;
            }
            if (end) { start = prev = -1; if (i + 1 >= n) break; continue; }
            if (start < 0) start = i;
            prev = i;
        }
    }
    if (y0 < 0) y0 = 0;
    if (y1 > H) y1 = H;
    for (y = y0; y < y1; y++) {
        int s, x, minx = W, maxx = -1;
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
                    if (xb > W) xb = W;
                    if (xb <= xa) continue;
                    ia = (int)xa;
                    ib = (int)xb;
                    if (ia < minx) minx = ia;
                    if (ib > maxx) maxx = ib;
                    if (ia == ib) { cov_row[ia] += (int)((xb - xa) * 64); continue; }
                    cov_row[ia] += (int)((ia + 1 - xa) * 64);
                    for (x = ia + 1; x < ib; x++) cov_row[x] += 64;
                    if (ib < W) cov_row[ib] += (int)((xb - ib) * 64);
                }
            }
        }
        if (maxx >= W) maxx = W - 1;
        if (maxx >= minx) {
            for (x = minx; x <= maxx; x++) if (cov_row[x] > 256) cov_row[x] = 256;
            fn(ud, y, minx, maxx, cov_row);
            for (x = minx; x <= maxx; x++) cov_row[x] = 0;
        }
    }
    kfree(e);
    return 0;
}

typedef struct { Image *im; Paint *pa; int op; } FillJob;
static void fill_row(void *ud, int y, int x0, int x1, const int *cov)
{
    FillJob *j = ud;
    int x;
    for (x = x0; x <= x1; x++)
        if (cov[x] > 0) put_px(j->im, x, y, j->pa->kind ? paint_at(j->pa, x + 0.5, y + 0.5) : j->pa->color, cov[x], j->op);
}

/* canvasFill(canvas, punti, colore, regola, pittura, modo) */
static JSValue f_canvas_fill(JSContext *ctx, JSValueConst t, int argc, JSValueConst *a)
{
    Image *im = canvas_of(ctx, a[0]);
    u32 color = 0;
    int rule = 0, op = 0, n;
    double *pt;
    Paint pa;
    FillJob job;
    (void)t;
    if (!im || !im->pixels || im->w > 2048) return JS_UNDEFINED;
    JS_ToUint32(ctx, &color, a[2]);
    JS_ToInt32(ctx, &rule, a[3]);
    if (argc > 5) JS_ToInt32(ctx, &op, a[5]);
    if (!paint_read(ctx, argc > 4 ? a[4] : JS_UNDEFINED, color, &pa)) return JS_UNDEFINED;
    if (!pa.alpha && (op == 0 || op == 1 || op == 6 || op >= 9)) return JS_UNDEFINED;
    n = read_points(ctx, a[1], &pt);
    if (n < 0) return JS_ThrowOutOfMemory(ctx);
    if (!n) return JS_UNDEFINED;
    job.im = im;
    job.pa = &pa;
    job.op = op;
    rasterize(pt, n, rule, im->w, im->h, fill_row, &job);
    kfree(pt);
    ui_request_redraw();
    return JS_UNDEFINED;
}

/* canvasClip(canvas, punti, regola): restringe il ritaglio; senza punti lo toglie */
typedef struct { u8 *m; int w; } ClipJob;
static void clip_row(void *ud, int y, int x0, int x1, const int *cov)
{
    ClipJob *j = ud;
    int x;
    for (x = x0; x <= x1; x++) j->m[y * j->w + x] = (u8)(cov[x] * 255 / 256);
}
static JSValue f_canvas_clip(JSContext *ctx, JSValueConst t, int argc, JSValueConst *a)
{
    Image *im = canvas_of(ctx, a[0]);
    int rule = 0, n, i;
    double *pt;
    ClipJob job;
    (void)t; (void)argc;
    if (!im || !im->pixels || im->w > 2048) return JS_UNDEFINED;
    if (!JS_IsObject(a[1])) { kfree(im->clip); im->clip = 0; return JS_UNDEFINED; }
    JS_ToInt32(ctx, &rule, a[2]);
    job.w = im->w;
    job.m = kmalloc((u64)im->w * im->h);
    if (!job.m) return JS_ThrowOutOfMemory(ctx);
    memset(job.m, 0, (u64)im->w * im->h);
    n = read_points(ctx, a[1], &pt);
    if (n < 0) { kfree(job.m); return JS_ThrowOutOfMemory(ctx); }
    if (n) { rasterize(pt, n, rule, im->w, im->h, clip_row, &job); kfree(pt); }
    if (im->clip) {
        for (i = 0; i < im->w * im->h; i++) im->clip[i] = (u8)(im->clip[i] * job.m[i] / 255);
        kfree(job.m);
    } else im->clip = job.m;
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

/* testo con i caratteri del sistema: x, y in alto a sinistra; canvasText(canvas, testo, x, y, colore, font, pittura, modo) */
static JSValue f_canvas_text(JSContext *ctx, JSValueConst t, int argc, JSValueConst *a)
{
    Image *im = canvas_of(ctx, a[0]);
    char text[1024];
    double fx = 0, fy = 0;
    u32 color = 0, *tmp;
    int font = F_BODY, tw, th, x0, y0, i, j, op = 0;
    Paint pa;
    (void)t;
    if (!im || !im->pixels) return JS_UNDEFINED;
    arg_text(ctx, a[1], text, sizeof(text));
    JS_ToFloat64(ctx, &fx, a[2]);
    JS_ToFloat64(ctx, &fy, a[3]);
    JS_ToUint32(ctx, &color, a[4]);
    JS_ToInt32(ctx, &font, a[5]);
    if (argc > 7) JS_ToInt32(ctx, &op, a[7]);
    if (!paint_read(ctx, argc > 6 ? a[6] : JS_UNDEFINED, color, &pa)) return JS_UNDEFINED;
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
    x0 = (int)floor(fx + 0.5);
    y0 = (int)floor(fy + 0.5);
    for (j = 0; j < th; j++) {
        int y = y0 + j;
        if (y < 0 || y >= im->h) continue;
        for (i = 0; i < tw; i++) {
            int x = x0 + i, c = (int)((tmp[j * tw + i] >> 16) & 255);
            if (x < 0 || x >= im->w || !c) continue;
            put_px(im, x, y, pa.kind ? paint_at(&pa, x + 0.5, y + 0.5) : pa.color, c * 256 / 255, op);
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
    arg_text(ctx, a[0], text, sizeof(text));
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
    for (j = 0; im && im->pixels && j < v[3]; j++) {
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
/* putImageData: sostituisce i pixel, senza fondere (il ritaglio non conta, come nei browser) */
static JSValue f_canvas_put(JSContext *ctx, JSValueConst t, int argc, JSValueConst *a)
{
    Image *im = canvas_of(ctx, a[0]);
    size_t len = 0;
    const u8 *b = JS_GetUint8Array(ctx, &len, a[1]);
    int v[4], i, j;
    (void)t; (void)argc;
    if (!b) { JS_FreeValue(ctx, JS_GetException(ctx)); return JS_UNDEFINED; }
    for (i = 0; i < 4; i++) { v[i] = 0; JS_ToInt32(ctx, &v[i], a[i + 2]); }
    if (!im || !im->pixels || (size_t)v[2] * v[3] * 4 > len) return JS_UNDEFINED;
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
/* drawImage(canvas, sorgente, sx, sy, sw, sh, dx, dy, dw, dh, opacita', matrice[6], modo, liscio):
   ogni pixel del canvas torna nello spazio dell'immagine, cosi' rotazioni e inclinazioni funzionano */
static JSValue f_canvas_draw(JSContext *ctx, JSValueConst t, int argc, JSValueConst *a)
{
    Image *dst = canvas_of(ctx, a[0]), *src = canvas_of(ctx, a[1]);
    double v[8], m[6] = {1, 0, 0, 1, 0, 0}, inv[6], det, bx0 = 1e18, by0 = 1e18, bx1 = -1e18, by1 = -1e18;
    int alpha = 255, op = 0, smooth = 1, i, j, x0, y0, x1, y1, k;
    (void)t;
    if (!dst || !dst->pixels || !src || !src->pixels) return JS_NewBool(ctx, 0);
    for (i = 0; i < 8; i++) JS_ToFloat64(ctx, &v[i], a[i + 2]);
    JS_ToInt32(ctx, &alpha, a[10]);
    if (argc > 11 && JS_IsObject(a[11])) for (i = 0; i < 6; i++) m[i] = num_at(ctx, a[11], i);
    if (argc > 12) JS_ToInt32(ctx, &op, a[12]);
    if (argc > 13) smooth = JS_ToBool(ctx, a[13]);
    if (v[2] == 0 || v[3] == 0 || v[6] == 0 || v[7] == 0) return JS_NewBool(ctx, 1);
    det = m[0] * m[3] - m[1] * m[2];
    if (det == 0) return JS_NewBool(ctx, 1);
    inv[0] = m[3] / det; inv[1] = -m[1] / det; inv[2] = -m[2] / det; inv[3] = m[0] / det;
    inv[4] = -(inv[0] * m[4] + inv[2] * m[5]); inv[5] = -(inv[1] * m[4] + inv[3] * m[5]);
    for (k = 0; k < 4; k++) {                               /* rettangolo di arrivo sullo schermo del canvas */
        double ux = v[4] + ((k & 1) ? v[6] : 0), uy = v[5] + ((k & 2) ? v[7] : 0);
        double X = m[0] * ux + m[2] * uy + m[4], Y = m[1] * ux + m[3] * uy + m[5];
        if (X < bx0) bx0 = X;
        if (X > bx1) bx1 = X;
        if (Y < by0) by0 = Y;
        if (Y > by1) by1 = Y;
    }
    x0 = bx0 < 0 ? 0 : (int)bx0; y0 = by0 < 0 ? 0 : (int)by0;
    x1 = bx1 > dst->w ? dst->w : (int)bx1 + 1; y1 = by1 > dst->h ? dst->h : (int)by1 + 1;
    for (j = y0; j < y1; j++) {
        for (i = x0; i < x1; i++) {
            double ux = inv[0] * (i + 0.5) + inv[2] * (j + 0.5) + inv[4], uy = inv[1] * (i + 0.5) + inv[3] * (j + 0.5) + inv[5];
            double fx = (ux - v[4]) / v[6], fy = (uy - v[5]) / v[7], sx, sy;
            u32 c;
            if (fx < 0 || fx >= 1 || fy < 0 || fy >= 1) continue;
            sx = v[0] + fx * v[2];
            sy = v[1] + fy * v[3];
            if (smooth && (v[6] > v[2] * 1.01 || v[6] < v[2] * 0.99 || m[1] != 0 || m[2] != 0)) {
                double gx = sx - 0.5, gy = sy - 0.5;           /* bilineare */
                int ix = (int)floor(gx), iy = (int)floor(gy), q;
                double tx = gx - ix, ty = gy - iy;
                u32 p[4];
                for (q = 0; q < 4; q++) {
                    int qx = ix + (q & 1), qy = iy + (q >> 1);
                    if (qx < 0) qx = 0;
                    if (qy < 0) qy = 0;
                    if (qx >= src->w) qx = src->w - 1;
                    if (qy >= src->h) qy = src->h - 1;
                    p[q] = src->pixels[qy * src->w + qx];
                }
                c = mix(mix(p[0], p[1], tx), mix(p[2], p[3], tx), ty);
            } else {
                int ix = (int)sx, iy = (int)sy;
                if (ix < 0 || iy < 0 || ix >= src->w || iy >= src->h) continue;
                c = src->pixels[iy * src->w + ix];
            }
            put_px(dst, i, j, c, alpha * 256 / 255, op);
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

/* ---------- WebSocket (src/ws.c) ---------- */
static JSValue f_ws_open(JSContext *ctx, JSValueConst t, int argc, JSValueConst *a)
{
    char url[URL_MAX], protos[256];
    int id = 0;
    (void)t; (void)argc;
    JS_ToInt32(ctx, &id, a[0]);
    arg_lat(ctx, a[1], url, sizeof(url));
    arg_lat(ctx, a[2], protos, sizeof(protos));
    return JS_NewBool(ctx, ws_open((id & 0xffffff) | (wk_of(ctx) << 24), url, protos));
}
static JSValue f_ws_send(JSContext *ctx, JSValueConst t, int argc, JSValueConst *a)
{
    int id = 0, text = 0;
    size_t len = 0;
    const u8 *b = JS_GetUint8Array(ctx, &len, a[1]);
    (void)t; (void)argc;
    if (!b) return JS_EXCEPTION;
    JS_ToInt32(ctx, &id, a[0]);
    text = JS_ToBool(ctx, a[2]) > 0;
    return JS_NewBool(ctx, ws_send((id & 0xffffff) | (wk_of(ctx) << 24), b, (int)len, text));
}
static JSValue f_ws_close(JSContext *ctx, JSValueConst t, int argc, JSValueConst *a)
{
    int id = 0, code = 0;
    size_t len = 0;
    const char *r = JS_ToCStringLen(ctx, &len, a[2]);
    char reason[128];
    (void)t; (void)argc;
    JS_ToInt32(ctx, &id, a[0]);
    JS_ToInt32(ctx, &code, a[1]);
    if (len > 123) len = 123;
    if (r) { memcpy(reason, r, len); JS_FreeCString(ctx, r); } else len = 0;
    reason[len] = 0;
    ws_close((id & 0xffffff) | (wk_of(ctx) << 24), code, reason);
    return JS_UNDEFINED;
}
static JSValue f_ws_buffered(JSContext *ctx, JSValueConst t, int argc, JSValueConst *a)
{
    int id = 0;
    (void)t; (void)argc;
    JS_ToInt32(ctx, &id, a[0]);
    return JS_NewInt32(ctx, ws_buffered((id & 0xffffff) | (wk_of(ctx) << 24)));
}

/* ---------- worker ---------- */
static JSValue f_name(JSContext *ctx, JSValueConst t, int argc, JSValueConst *a)
{
    (void)t; (void)argc; (void)a;
    return JS_NewString(ctx, wks[wk_of(ctx)].name);
}
/* dal worker alla pagina: post(tipo, testo) */
static JSValue f_post(JSContext *ctx, JSValueConst t, int argc, JSValueConst *a)
{
    int k = wk_of(ctx);
    size_t len;
    const char *type = JS_ToCString(ctx, a[0]), *txt = JS_ToCStringLen(ctx, &len, a[1]);
    (void)t; (void)argc;
    if (k && type && txt && !wks[k].ending) msg_push(&wks[k].out, &wks[k].out_last, &wks[k].out_bytes, type[0], txt, (int)len);
    if (type) JS_FreeCString(ctx, type);
    if (txt) JS_FreeCString(ctx, txt);
    return JS_UNDEFINED;
}
static JSValue f_close(JSContext *ctx, JSValueConst t, int argc, JSValueConst *a)
{
    (void)t; (void)argc; (void)a;
    if (wk_of(ctx)) wks[wk_of(ctx)].ending = 1;
    return JS_UNDEFINED;
}
static const JSCFunctionListEntry worker_funcs[] = {
    JS_CFUNC_DEF("log", 1, f_log), JS_CFUNC_DEF("now", 0, f_now), JS_CFUNC_DEF("timer", 1, f_timer),
    JS_CFUNC_DEF("request", 5, f_request), JS_CFUNC_DEF("encode", 1, f_encode), JS_CFUNC_DEF("decode", 1, f_decode),
    JS_CFUNC_DEF("random", 1, f_random), JS_CFUNC_DEF("url", 0, f_url), JS_CFUNC_DEF("name", 0, f_name),
    JS_CFUNC_DEF("post", 2, f_post), JS_CFUNC_DEF("close", 0, f_close),
    JS_CFUNC_DEF("wsOpen", 3, f_ws_open), JS_CFUNC_DEF("wsSend", 3, f_ws_send), JS_CFUNC_DEF("wsClose", 3, f_ws_close),
    JS_CFUNC_DEF("wsBuffered", 1, f_ws_buffered),
};
static JSValue f_worker_new(JSContext *ctx, JSValueConst t, int argc, JSValueConst *a);
static JSValue f_worker_post(JSContext *ctx, JSValueConst t, int argc, JSValueConst *a)
{
    int k = 0;
    size_t len;
    const char *type, *txt;
    (void)t; (void)argc;
    JS_ToInt32(ctx, &k, a[0]);
    if (k < 1 || k > WK_MAX || !wks[k].used || wks[k].ending) return JS_UNDEFINED;
    type = JS_ToCString(ctx, a[1]);
    txt = JS_ToCStringLen(ctx, &len, a[2]);
    if (type && txt) msg_push(&wks[k].in, &wks[k].in_last, &wks[k].in_bytes, type[0], txt, (int)len);
    if (type) JS_FreeCString(ctx, type);
    if (txt) JS_FreeCString(ctx, txt);
    return JS_UNDEFINED;
}
static JSValue f_worker_end(JSContext *ctx, JSValueConst t, int argc, JSValueConst *a)
{
    int k = 0;
    (void)t; (void)argc;
    JS_ToInt32(ctx, &k, a[0]);
    if (k >= 1 && k <= WK_MAX && wks[k].used) wks[k].ending = 1;
    return JS_UNDEFINED;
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
    JS_CFUNC_DEF("cookie", 1, f_cookie), JS_CFUNC_DEF("navigate", 2, f_navigate), JS_CFUNC_DEF("url", 0, f_url),
    JS_CFUNC_DEF("title", 1, f_title), JS_CFUNC_DEF("evalScript", 2, f_eval), JS_CFUNC_DEF("log", 1, f_log), JS_CFUNC_DEF("now", 0, f_now),
    JS_CFUNC_DEF("timer", 1, f_timer), JS_CFUNC_DEF("viewport", 0, f_viewport),
    JS_CFUNC_DEF("request", 5, f_request), JS_CFUNC_DEF("encode", 1, f_encode), JS_CFUNC_DEF("decode", 1, f_decode),
    JS_CFUNC_DEF("random", 1, f_random),
    JS_CFUNC_DEF("canvasSize", 3, f_canvas_size), JS_CFUNC_DEF("canvasFill", 6, f_canvas_fill), JS_CFUNC_DEF("canvasClip", 3, f_canvas_clip), JS_CFUNC_DEF("canvasClear", 5, f_canvas_clear),
    JS_CFUNC_DEF("canvasText", 8, f_canvas_text), JS_CFUNC_DEF("textWidth", 2, f_text_width), JS_CFUNC_DEF("fontHeights", 0, f_font_heights),
    JS_CFUNC_DEF("canvasGet", 5, f_canvas_get), JS_CFUNC_DEF("canvasPut", 6, f_canvas_put), JS_CFUNC_DEF("canvasDraw", 14, f_canvas_draw),
    JS_CFUNC_DEF("imageSize", 1, f_image_size),
    JS_CFUNC_DEF("wsOpen", 3, f_ws_open), JS_CFUNC_DEF("wsSend", 3, f_ws_send), JS_CFUNC_DEF("wsClose", 3, f_ws_close),
    JS_CFUNC_DEF("wsBuffered", 1, f_ws_buffered),
    JS_CFUNC_DEF("workerNew", 4, f_worker_new), JS_CFUNC_DEF("workerPost", 3, f_worker_post), JS_CFUNC_DEF("workerEnd", 1, f_worker_end),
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
    int k = wk_of(ctx);
    js_console_write("Errore: ", 8);
    if (k) js_console_write("(worker) ", 9);
    if (s) {
        js_console_write(s, str_len(s));
        if (k && wks[k].used) msg_push(&wks[k].out, &wks[k].out_last, &wks[k].out_bytes, 'e', s, str_len(s));   /* evento error del Worker */
        JS_FreeCString(ctx, s);
    }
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
    {                                       /* i siti grandi (YouTube, Reddit) chiedono centinaia di MB */
        u64 lim = mem_free_bytes() / 2;
        if (lim > 384ULL * 1024 * 1024) lim = 384ULL * 1024 * 1024;
        if (lim < JS_MEMORY) lim = JS_MEMORY;
        JS_SetMemoryLimit(rt, (size_t)lim);
    }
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
typedef struct { char *url; u8 state; u8 wk; } Mod;         /* 0 da scaricare, 1 in arrivo, 2 pronto, 3 non riuscito; wk: 0 pagina, k worker */
typedef struct { u8 type, wk; JSValue value; char *base, *spec; } Waiter;   /* 0 modulo gia' compilato, 1 con src, 2 import() */
static Mod mods[MOD_MAX];
static int mod_count, inline_count;
static Waiter waiters[WAIT_MAX];
static int waiter_count;

static int mod_find(const char *url, int wk)
{
    int i;
    for (i = 0; i < mod_count; i++) if (mods[i].wk == wk && str_eq(mods[i].url, url)) return i;
    return -1;
}
static void mod_want(const char *url, int wk)
{
    int n = str_len(url);
    if (mod_find(url, wk) >= 0 || mod_count >= MOD_MAX) return;
    mods[mod_count].url = kmalloc((u64)n + 1);
    if (!mods[mod_count].url) return;
    memcpy(mods[mod_count].url, url, n + 1);
    mods[mod_count].wk = (u8)wk;
    mods[mod_count++].state = 0;
}
static int mod_pending(int wk)
{
    int i;
    for (i = 0; i < mod_count; i++) if (mods[i].wk == wk && mods[i].state < 2) return 1;
    return 0;
}
static char *dup_text(const char *s)
{
    int n = str_len(s);
    char *c = kmalloc((u64)n + 1);
    if (c) memcpy(c, s, n + 1);
    return c;
}
static JSValue *tig_of(JSContext *ctx)
{
    int k = wk_of(ctx);
    if (k) return wks[k].tig_set ? &wks[k].tig : 0;
    return tig_set ? &tig : 0;
}

/* specificatore -> indirizzo, con la mappa degli import della pagina (in dom.js) */
static char *mod_normalize(JSContext *ctx, const char *base, const char *name, void *opaque)
{
    JSValue f, args[2], r, *tg = tig_of(ctx);
    char *out = 0;
    (void)opaque;
    if (!tg) { JS_ThrowTypeError(ctx, "modules are not available"); return 0; }
    f = JS_GetPropertyStr(ctx, *tg, "resolve");
    args[0] = JS_NewString(ctx, name);
    args[1] = JS_NewString(ctx, base);
    r = JS_Call(ctx, f, *tg, 2, args);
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
        mod_want(u, wk_of(ctx));
        js_free(ctx, u);
    }
    return f;
}

/* esegue, in ordine, chi aspettava moduli ormai tutti arrivati (per ogni contesto) */
static void run_waiters(void *p)
{
    int i, again = 1;
    (void)p;
    while (again) {
        again = 0;
        for (i = 0; i < waiter_count; i++) {
            Waiter w = waiters[i];
            JSContext *ctx = ctx_of(w.wk);
            JSValue r, ex = JS_UNDEFINED;
            int j;
            if (ctx && mod_pending(w.wk)) continue;
            for (j = i + 1; j < waiter_count; j++) waiters[j - 1] = waiters[j];
            waiter_count--;
            again = 1;
            if (!ctx) { kfree(w.base); kfree(w.spec); break; }       /* il suo worker non c'e' piu' */
            if (w.type == 0) {                                      /* modulo scritto nella pagina o dato al worker */
                if (JS_ResolveModule(ctx, w.value) < 0) report(ctx);   /* QuickJS ha gia' liberato i moduli non risolti */
                else {
                    r = JS_EvalFunction(ctx, w.value);
                    if (JS_IsException(r)) report(ctx);
                    JS_FreeValue(ctx, r);
                }
            } else if (w.type == 1) {                               /* <script type=module src=...> o worker modulo */
                r = JS_LoadModule(ctx, w.base, w.spec, JS_UNDEFINED);
                if (JS_IsException(r)) report(ctx);
                JS_FreeValue(ctx, r);
            } else {                                                /* import() */
                r = JS_LoadModule(ctx, w.base, w.spec, JS_UNDEFINED);
                if (JS_IsException(r)) ex = JS_GetException(ctx);
                JS_FinishDynamicImport(ctx, w.value, r, ex);
            }
            kfree(w.base);
            kfree(w.spec);
            break;
        }
    }
}

static void add_waiter(int type, JSValue v, const char *base, const char *spec, int wk)
{
    Waiter *w;
    if (waiter_count >= WAIT_MAX) { JS_FreeValue(ctx_of(wk), v); return; }
    w = &waiters[waiter_count++];
    w->type = (u8)type;
    w->wk = (u8)wk;
    w->value = v;
    w->base = base ? dup_text(base) : 0;
    w->spec = spec ? dup_text(spec) : 0;
}

static void mod_dynamic(JSContext *ctx, const char *base, const char *spec, JSValue token, JSValueConst attrs, void *opaque)
{
    char *u = mod_normalize(ctx, base, spec, 0);
    int k = wk_of(ctx);
    (void)attrs; (void)opaque;
    if (!u) { JS_FinishDynamicImport(ctx, token, JS_EXCEPTION, JS_GetException(ctx)); return; }
    mod_want(u, k);
    js_free(ctx, u);
    add_waiter(2, token, base, spec, k);
    if (!mod_pending(k)) run_waiters(0);
}

int js_modules_busy(void)
{
    int i;
    for (i = 0; i < waiter_count; i++) if (waiters[i].wk == 0 && waiters[i].type < 2) return 1;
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

typedef struct { const char *code; int len; const char *name, *url; int ok; JSContext *ctx; } CompileArg;
static void do_compile(void *p)
{
    CompileArg *a = p;
    JSValue f = mod_compile(a->ctx, a->code, a->len, a->name, a->url);
    a->ok = !JS_IsException(f);
    JS_FreeValue(a->ctx, f);
}

void js_module_arrived(const char *url, const char *body, int n, int ok)
{
    int i;
    if (!page_rt) return;
    for (i = 0; i < mod_count; i++) if (mods[i].state == 1 && str_eq(mods[i].url, url)) break;
    if (i == mod_count) return;
    mods[i].state = 3;
    if (ok && body && ctx_of(mods[i].wk)) {
        char *copy = kmalloc((u64)n + 1);
        if (copy) {
            CompileArg a;
            memcpy(copy, body, n);
            copy[n] = 0;
            a.code = copy; a.len = n; a.name = url; a.url = url; a.ok = 0; a.ctx = ctx_of(mods[i].wk);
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
    if (waiter_count) {
        dom_use(page_doc);
        enter(page_rt, run_waiters, 0);
        dom_done(page_doc);
        after_page_call();
    }
}

/* moduli blob: (fatti dalla pagina con URL.createObjectURL) e data: non passano dalla rete */
typedef struct { const char *url; char *out; int n; } BlobArg;
static void do_blob(void *p)
{
    BlobArg *a = p;
    JSContext *ctx = page_ctx;
    JSValue f = JS_GetPropertyStr(ctx, tig, "blobText"), u = JS_NewString(ctx, a->url), r = JS_Call(ctx, f, tig, 1, &u);
    if (JS_IsString(r)) {
        size_t len;
        const char *s = JS_ToCStringLen(ctx, &len, r);
        if (s) {
            a->out = kmalloc((u64)len + 1);
            if (a->out) { memcpy(a->out, s, len); a->out[len] = 0; a->n = (int)len; }
            JS_FreeCString(ctx, s);
        }
    } else if (JS_IsException(r)) report(ctx);
    JS_FreeValue(ctx, r);
    JS_FreeValue(ctx, u);
    JS_FreeValue(ctx, f);
}
int js_module_local(const char *url)
{
    BlobArg a;
    if (!page_rt) return 0;
    if (!url_starts(url, "blob:") && !url_starts(url, "data:")) return 0;
    a.url = url; a.out = 0; a.n = -1;
    if (url_starts(url, "data:")) {
        a.out = kmalloc(1 << 20);
        if (a.out) a.n = data_url_decode(url, a.out, (1 << 20) - 1);
    } else if (tig_set) {
        dom_use(page_doc);
        enter(page_rt, do_blob, &a);
        dom_done(page_doc);
    }
    js_module_arrived(url, a.out, a.n < 0 ? 0 : a.n, a.out && a.n >= 0);
    if (a.out) kfree(a.out);
    return 1;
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

static void worker_free(int k)
{
    Worker *w = &wks[k];
    Msg *m;
    int i;
    if (!w->used) return;
    ws_drop_owner(k);
    for (i = 0; i < waiter_count; ) {                           /* moduli che aspettava */
        if (waiters[i].wk != k) { i++; continue; }
        JS_FreeValue(w->ctx, waiters[i].value);
        kfree(waiters[i].base);
        kfree(waiters[i].spec);
        memmove(&waiters[i], &waiters[i + 1], sizeof(Waiter) * (waiter_count - i - 1));
        waiter_count--;
    }
    for (i = 0; i < mod_count; i++) if (mods[i].wk == k && mods[i].state < 2) mods[i].state = 3;
    for (i = 0; i < mod_count; i++) if (mods[i].wk == k) mods[i].wk = 255;      /* non lo cerca piu' nessuno */
    while ((m = msg_pop(&w->in, &w->in_last, &w->in_bytes))) kfree(m);
    while ((m = msg_pop(&w->out, &w->out_last, &w->out_bytes))) kfree(m);
    kfree(w->start);
    if (w->tig_set) JS_FreeValue(w->ctx, w->tig);
    JS_FreeContext(w->ctx);
    memset(w, 0, sizeof(*w));
}

/* new Worker: un contesto con dom.js in modo worker e le sue funzioni native */
static JSValue f_worker_new(JSContext *ctx, JSValueConst t, int argc, JSValueConst *a)
{
    int k, module;
    Worker *w;
    JSContext *c;
    JSValue g, d, r;
    (void)t; (void)argc;
    if (wk_of(ctx)) return JS_NewInt32(ctx, 0);                 /* worker dentro worker: no */
    for (k = 1; k <= WK_MAX && wks[k].used; k++) ;
    if (k > WK_MAX) { js_console_write("Worker: troppi worker aperti\n", 29); return JS_NewInt32(ctx, 0); }
    c = JS_NewContext(page_rt);
    if (!c) return JS_NewInt32(ctx, 0);
    w = &wks[k];
    memset(w, 0, sizeof(*w));
    w->used = 1;
    w->ctx = c;
    w->next_timer = -1;
    JS_SetContextOpaque(c, (void *)(u64)k);
    arg_lat(ctx, a[0], w->url, sizeof(w->url));
    arg_lat(ctx, a[3], w->name, sizeof(w->name));
    module = JS_ToBool(ctx, a[2]) > 0;
    g = JS_GetGlobalObject(c);
    d = JS_NewObject(c);
    JS_SetPropertyFunctionList(c, d, worker_funcs, (int)(sizeof(worker_funcs) / sizeof(worker_funcs[0])));
    JS_SetPropertyStr(c, g, "__dom", d);
    JS_SetPropertyStr(c, g, "__worker", JS_TRUE);
    r = JS_Eval(c, dom_js, dom_js_len, "dom.js", JS_EVAL_TYPE_GLOBAL);
    if (JS_IsException(r)) report(c);
    JS_FreeValue(c, r);
    w->tig = JS_GetPropertyStr(c, g, "__tiglio");
    w->tig_set = 1;
    JS_FreeValue(c, g);
    if (JS_IsString(a[1])) {                                    /* il codice c'e' gia': parte al prossimo giro */
        size_t len;
        const char *code = JS_ToCStringLen(ctx, &len, a[1]);
        if (code) {
            w->start = kmalloc((u64)len + 1);
            if (w->start) { memcpy(w->start, code, len); w->start[len] = 0; w->start_len = (int)len; }
            JS_FreeCString(ctx, code);
        }
        w->start_module = module;
    } else if (module) {                                        /* modulo da scaricare */
        mod_want(w->url, k);
        add_waiter(1, JS_UNDEFINED, w->url, w->url, k);
    }
    return JS_NewInt32(ctx, k);
}

/* chiama __tiglio.<name>(...) di un worker */
typedef struct { JSContext *ctx; JSValue *tig; const char *name; int argc; JSValue *argv; } CtxCall;
static void do_ctx_call(void *p)
{
    CtxCall *c = p;
    JSValue f = JS_GetPropertyStr(c->ctx, *c->tig, c->name), r;
    int i;
    r = JS_Call(c->ctx, f, *c->tig, c->argc, c->argv);
    if (JS_IsException(r)) report(c->ctx);
    JS_FreeValue(c->ctx, r);
    JS_FreeValue(c->ctx, f);
    for (i = 0; i < c->argc; i++) JS_FreeValue(c->ctx, c->argv[i]);
}
static void worker_call(int k, const char *name, int argc, JSValue *argv)
{
    CtxCall c;
    int i;
    if (!wks[k].used || !wks[k].tig_set) { for (i = 0; i < argc; i++) JS_FreeValue(wks[k].ctx, argv[i]); return; }
    c.ctx = wks[k].ctx; c.tig = &wks[k].tig; c.name = name; c.argc = argc; c.argv = argv;
    enter(page_rt, do_ctx_call, &c);
}
typedef struct { int k; } StartArg;
static void do_worker_start(void *p)
{
    StartArg *a = p;
    Worker *w = &wks[a->k];
    char *code = w->start;
    w->start = 0;
    if (w->start_module) {
        JSValue f = mod_compile(w->ctx, code, w->start_len, w->url, w->url);
        if (!JS_IsException(f)) add_waiter(0, f, 0, 0, a->k);
        if (!mod_pending(a->k)) run_waiters(0);
    } else {
        JSValue r = JS_Eval(w->ctx, code, w->start_len, w->url, JS_EVAL_TYPE_GLOBAL);
        if (JS_IsException(r)) report(w->ctx);
        JS_FreeValue(w->ctx, r);
    }
    kfree(code);
}

void js_page_close(Doc *d)
{
    int i;
    WsEv *e;
    if (!page_rt || (d && d != page_doc)) return;
    ws_drop_owner(-1);
    while ((e = wsev_first)) { wsev_first = e->next; kfree(e); }
    wsev_last = 0;
    for (i = 1; i <= WK_MAX; i++) worker_free(i);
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
        JSValue r, g = JS_GetGlobalObject(ctx);
        JS_SetPropertyStr(ctx, g, "__tiglio_src", JS_NewString(ctx, a->name ? a->name : ""));   /* document.currentScript */
        JS_FreeValue(ctx, g);
        r = JS_Eval(ctx, a->code, a->len, a->name, JS_EVAL_TYPE_GLOBAL);
        if (JS_IsException(r)) report(ctx);
        JS_FreeValue(ctx, r);
    } else if (a->kind == 1 && !a->code) {
        mod_want(a->name, 0);
        add_waiter(1, JS_UNDEFINED, a->name, a->name, 0);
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
        if (!JS_IsException(f)) add_waiter(0, f, 0, 0, 0);
    } else if (tig_set) {
        JSValue f = JS_GetPropertyStr(ctx, tig, "importmap"), arg = JS_NewStringLen(ctx, a->code, a->len), r;
        r = JS_Call(ctx, f, tig, 1, &arg);
        if (JS_IsException(r)) report(ctx);
        JS_FreeValue(ctx, r);
        JS_FreeValue(ctx, arg);
        JS_FreeValue(ctx, f);
    }
    if (a->kind == 1 && !mod_pending(0)) run_waiters(0);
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
    if (id >> 24) {                                             /* era di un worker */
        int k = (id >> 24) & 0x7f, i;
        if (k > WK_MAX || !wks[k].used) { for (i = 0; i < 5; i++) JS_FreeValue(page_ctx, argv[i]); return; }
        JS_FreeValue(page_ctx, argv[3]);                        /* i byte si rifanno nel contesto del worker */
        argv[3] = JS_NewUint8ArrayCopy(wks[k].ctx, (const u8 *)(body ? body : ""), body ? n : 0);
        argv[0] = JS_NewInt32(page_ctx, id & 0xffffff);
        worker_call(k, "response", 5, argv);
        return;
    }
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

/* worker, messaggi e WebSocket: un giro per volta dal ciclo principale */
static void poll_workers(void)
{
    int k;
    WsEv *e;
    for (k = 1; k <= WK_MAX; k++) {
        Worker *w = &wks[k];
        Msg *m;
        int budget = 64;
        if (!w->used) continue;
        if (w->ending) { worker_free(k); continue; }
        if (w->start) { StartArg a; a.k = k; dom_use(page_doc); enter(page_rt, do_worker_start, &a); dom_done(page_doc); }
        while (budget-- && w->used && !w->ending && (m = msg_pop(&w->in, &w->in_last, &w->in_bytes))) {
            JSValue argv[2];
            char type[2];
            type[0] = m->type; type[1] = 0;
            argv[0] = JS_NewString(w->ctx, type);
            argv[1] = JS_NewStringLen(w->ctx, m->data, m->len);
            kfree(m);
            worker_call(k, "message", 2, argv);
        }
        if (w->used && w->next_timer >= 0 && (long long)ticks * 10 >= w->next_timer) {
            w->next_timer = -1;
            worker_call(k, "tick", 0, 0);
        }
    }
    for (k = 1; k <= WK_MAX; k++) {                             /* dai worker alla pagina */
        Msg *m;
        int budget = 64;
        while (budget-- && wks[k].used && (m = msg_pop(&wks[k].out, &wks[k].out_last, &wks[k].out_bytes))) {
            JSValue argv[3];
            char type[2];
            type[0] = m->type; type[1] = 0;
            argv[0] = JS_NewInt32(page_ctx, k);
            argv[1] = JS_NewString(page_ctx, type);
            argv[2] = JS_NewStringLen(page_ctx, m->data, m->len);
            kfree(m);
            tig_call("worker", 3, argv);
        }
    }
    while ((e = wsev_first)) {                                  /* eventi dei WebSocket */
        int k = (e->id >> 24) & 0x7f;
        JSContext *c = ctx_of(k);
        wsev_first = e->next;
        if (!wsev_first) wsev_last = 0;
        if (c) {
            JSValue argv[5];
            argv[0] = JS_NewInt32(c, e->id & 0xffffff);
            argv[1] = JS_NewString(c, e->type == 0 ? "open" : e->type == 1 ? "message" : "close");
            if (e->type == 1) {
                argv[2] = JS_NewUint8ArrayCopy(c, (const u8 *)e->data, e->n);
                argv[3] = JS_NewBool(c, e->a);
                argv[4] = JS_UNDEFINED;
            } else if (e->type == 2) {
                argv[2] = JS_NewInt32(c, e->a & 0xffff);
                argv[3] = JS_NewStringLen(c, e->data, e->n);
                argv[4] = JS_NewBool(c, (e->a >> 16) & 1);
            } else {
                argv[2] = JS_NewStringLen(c, e->data, e->n);
                argv[3] = argv[4] = JS_UNDEFINED;
            }
            if (k) worker_call(k, "ws", 5, argv);
            else tig_call("ws", 5, argv);
        }
        kfree(e);
    }
}

/* Timer di setTimeout/setInterval e animazioni: si chiama dal ciclo principale. */
void js_poll(void)
{
    if (!page_rt) return;
    poll_workers();
    if (page_rt && waiter_count) {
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
