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

static void setup_page(void *p)
{
    JSContext *ctx = page_ctx;
    JSValue g = JS_GetGlobalObject(ctx), d = JS_NewObject(ctx), r;
    (void)p;
    JS_SetPropertyFunctionList(ctx, d, dom_funcs, (int)(sizeof(dom_funcs) / sizeof(dom_funcs[0])));
    JS_SetPropertyStr(ctx, g, "__dom", d);
    JS_FreeValue(ctx, g);
    r = JS_Eval(ctx, dom_js, dom_js_len, "dom.js", JS_EVAL_TYPE_GLOBAL);
    if (JS_IsException(r)) report(ctx);
    JS_FreeValue(ctx, r);
}

void js_page_close(Doc *d)
{
    if (!page_rt || (d && d != page_doc)) return;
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
    page_doc = d;
    dom_use(d);
    enter(page_rt, setup_page, 0);
    dom_done(d);
}

void js_page_run(Doc *d, const char *code, int len, const char *name)
{
    EvalArg a;
    char *copy;
    if (!page_rt || d != page_doc) return;
    copy = kmalloc((u64)len + 1);                           /* JS_Eval vuole il testo chiuso da uno zero */
    if (!copy) return;
    memcpy(copy, code, len);
    copy[len] = 0;
    a.code = copy; a.len = len; a.name = name; a.flags = JS_EVAL_TYPE_GLOBAL;
    dom_use(d);
    enter(page_rt, do_eval, &a);
    dom_done(d);
    kfree(copy);
    after_page_call();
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

u64 js_memory_used(void) { return js_heap_in_use(); }
