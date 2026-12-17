/* Browser di Tiglio: HTTP e HTTPS, schede, pagine con stile di base e
   immagini, scaricamenti per lo Store. La ricerca usa DuckDuckGo.
   SPDX-License-Identifier: MIT */
#include "page.h"

/* Le pagine e gli script moderni pesano anche diversi MB: il buffer si prende alla prima richiesta. */
#define PAGE_BIG   (12 * 1024 * 1024)
#define PAGE_SMALL (1024 * 1024)
#define PAGE_MAX   page_cap
#define WINDOW     65535
#define WSCALE     2
#define MSS_OUT    1400
#define MAX_TABS   4
#define TAB_W      210
#define MAX_SHEETS 24

static char page_none[1];
static char *page = page_none;
static int page_cap;
static int page_len;

typedef struct {
    Doc doc;
    int top;
    char current[URL_MAX], previous[URL_MAX];
    const char *status;
} Tab;
static Tab tabs[MAX_TABS];
static Tab *tab = tabs;
static int tab_count = 1, tab_now, visible = 20, view_width = 1000, view_height = 500;

/* cio' che si sta scaricando */
enum { GET_PAGE, GET_SHEET, GET_IMAGE, GET_FILE, GET_SCRIPT, GET_XHR, GET_MODULE };
static int job, image_job;
static FetchDone file_done;
static Tab *job_tab;
static char *html;                          /* la pagina, in attesa dei fogli di stile */
static char sheets[MAX_SHEETS][URL_MAX];
static int sheet_count, sheet_next;
static const char *net_status;

/* Gli indirizzi delle richieste possono essere lunghi: GitHub, per esempio, manda i file
   delle release a un indirizzo firmato di circa 900 caratteri. */
#define REQ_URL 2048
static char host[96], path[REQ_URL], request_url[REQ_URL];
static char bar[URL_MAX];
static int bar_len, redirects;

enum { IDLE, RESOLVE, CONNECT, TRANSFER };
static int state;
static u32 peer, snd_seq, rcv_next;
static u16 port = 40000;
static u64 last_activity, retry_at;
static char request[73728];                /* intestazioni e corpo (fino a 64 KB) */
static int request_len, request_done;
static int secure;
static u16 remote = 80;
static char out[12288];
static int out_len, out_acked, out_sent;
static u32 out_base;
static char tls_message[64];

#define starts url_starts

static void append(char *dst, const char *src, int max)
{
    int n = str_len(dst);
    str_copy(dst + n, src, max - n);
}

static void request_url_load(const char *url);
const char *web_page_url(void);
static void scripts_run(void);
#define MAX_SCRIPTS 200
static HtmlScript scripts[MAX_SCRIPTS];
static char *script_code[MAX_SCRIPTS];
static int script_count, script_next, script_ready;
static Tab *script_tab;
static char pending_nav[URL_MAX];

/* richieste degli script (fetch, XMLHttpRequest), una alla volta come tutto il resto */
#define MAX_REQ 32
#define REQ_BODY_MAX 65536
typedef struct { int id, len; char method[12]; char *url, *headers; u8 *body; } Req;
static Req reqs[MAX_REQ], cur;
static int req_count, cur_active;
static char module_url[URL_MAX];

static char *text_dup(const char *t)
{
    int n = str_len(t);
    char *c = kmalloc((u64)n + 1);
    if (c) memcpy(c, t, n + 1);
    return c;
}
static void req_free(Req *r)
{
    kfree(r->url); kfree(r->headers); kfree(r->body);
    memset(r, 0, sizeof(*r));
}
static void requests_drop(void)
{
    int i;
    for (i = 0; i < req_count; i++) req_free(&reqs[i]);
    req_count = 0;
    if (cur_active) req_free(&cur);
    cur_active = 0;
}

static void finish(void);

/* ---------- cookie ----------
   Restano solo in memoria e spariscono allo spegnimento. Si accettano e si mandano
   solo per le pagine aperte, mai per fogli o immagini di altri siti (niente tracciamento). */
#define MAX_COOKIES 120
typedef struct { char domain[64], path[64], name[64], value[420]; u8 used, secure, host_only, http_only; } Cookie;
static Cookie jar[MAX_COOKIES];
static int jar_next;
static char post_body[4096];
static int post_len;

static char lc(char c) { return c >= 'A' && c <= 'Z' ? (char)(c + 32) : c; }

static int year_now(void)
{
    int y, b;
    __outbyte(0x70, 9); y = __inbyte(0x71);
    __outbyte(0x70, 0x0B); b = __inbyte(0x71);
    if (!(b & 4)) y = (y & 15) + (y >> 4) * 10;
    return 2000 + y;
}

static int domain_match(const char *h, const char *d)
{
    int hl = str_len(h), dl = str_len(d);
    if (hl == dl) return url_starts(h, d);
    return hl > dl && h[hl - dl - 1] == '.' && url_starts(h + hl - dl, d);
}

static int path_match(const char *p, const char *cp)
{
    int n = str_len(cp);
    if (!url_starts(p, cp) && !str_eq(cp, "/")) return 0;
    return cp[n - 1] == '/' || p[n] == 0 || p[n] == '/' || p[n] == '?' || str_eq(cp, "/");
}

/* Set-Cookie: nome=valore; Domain=...; Path=...; Max-Age=...; Expires=...; Secure; HttpOnly
   from_script: da document.cookie, che non puo' toccare i cookie HttpOnly */
static void cookie_set_for(const char *s, const char *host, const char *path, int from_script)
{
    Cookie c;
    int i, k, gone = 0;
    memset(&c, 0, sizeof(c));
    while (*s == ' ') s++;
    for (k = 0; *s && *s != '=' && *s != ';' && *s != '\r' && k < 63; ) c.name[k++] = *s++;
    while (k && c.name[k - 1] == ' ') k--;
    c.name[k] = 0;
    if (*s != '=' || !k) return;
    s++;
    for (k = 0; *s && *s != ';' && *s != '\r' && *s != '\n'; s++) {
        if (k >= (int)sizeof(c.value) - 1) return;          /* troppo lungo: meglio non tenerlo a meta' */
        c.value[k++] = *s;
    }
    c.value[k] = 0;
    while (*s == ';') {
        char an[16], av[96];
        int a = 0, v = 0;
        for (s++; *s == ' '; s++) ;
        while (*s && *s != '=' && *s != ';' && *s != '\r' && *s != '\n') { if (a < 15) an[a++] = lc(*s); s++; }
        while (a && an[a - 1] == ' ') a--;
        an[a] = 0;
        if (*s == '=') for (s++; *s && *s != ';' && *s != '\r' && *s != '\n'; s++) if (v < 95) av[v++] = *s;
        av[v] = 0;
        if (str_eq(an, "domain") && av[0]) {
            const char *d = av[0] == '.' ? av + 1 : av;
            if (!domain_match(host, d)) return;               /* un sito non mette cookie ad altri */
            str_copy(c.domain, d, sizeof(c.domain));
        } else if (str_eq(an, "path") && av[0] == '/') str_copy(c.path, av, sizeof(c.path));
        else if (str_eq(an, "max-age")) { if (av[0] == '-' || av[0] == '0') gone = 1; }
        else if (str_eq(an, "expires")) {
            for (i = 0; av[i]; i++)
                if (av[i] >= '0' && av[i] <= '9' && av[i + 1] >= '0' && av[i + 2] >= '0' && av[i + 3] >= '0' &&
                    av[i + 1] <= '9' && av[i + 2] <= '9' && av[i + 3] <= '9' && (av[i + 4] < '0' || av[i + 4] > '9')) {
                    int y = (av[i] - '0') * 1000 + (av[i + 1] - '0') * 100 + (av[i + 2] - '0') * 10 + av[i + 3] - '0';
                    if (y < year_now()) gone = 1;
                    break;
                }
        } else if (str_eq(an, "secure")) c.secure = 1;
        else if (str_eq(an, "httponly")) c.http_only = 1;
    }
    if (from_script && c.http_only) return;
    if (!c.domain[0]) { str_copy(c.domain, host, sizeof(c.domain)); c.host_only = 1; }
    if (!c.path[0]) {                                         /* la cartella della pagina */
        int last = 0;
        for (i = 0; path[i] && path[i] != '?'; i++) if (path[i] == '/') last = i;
        str_copy(c.path, "/", sizeof(c.path));
        if (last > 0 && last < (int)sizeof(c.path)) { memcpy(c.path, path, last); c.path[last] = 0; }
    }
    c.used = 1;
    for (i = 0; i < MAX_COOKIES; i++)
        if (jar[i].used && str_eq(jar[i].name, c.name) && str_eq(jar[i].domain, c.domain) && str_eq(jar[i].path, c.path)) {
            if (from_script && jar[i].http_only) return;
            if (gone) jar[i].used = 0; else jar[i] = c;
            return;
        }
    if (gone) return;
    for (i = 0; i < MAX_COOKIES && jar[i].used; i++) ;
    if (i == MAX_COOKIES) { i = jar_next; jar_next = (jar_next + 1) % MAX_COOKIES; }
    jar[i] = c;
}

static void cookie_header_for(char *to, int max, const char *host, const char *path, int secure, int from_script)
{
    int i;
    to[0] = 0;
    for (i = 0; i < MAX_COOKIES; i++) {
        Cookie *c = &jar[i];
        if (!c->used || (c->secure && !secure) || (from_script && c->http_only)) continue;
        if (c->host_only ? !(str_len(host) == str_len(c->domain) && url_starts(host, c->domain)) : !domain_match(host, c->domain)) continue;
        if (!path_match(path, c->path)) continue;
        if (str_len(to) + str_len(c->name) + str_len(c->value) + 3 >= max) break;
        if (to[0]) append(to, "; ", max);
        append(to, c->name, max);
        append(to, "=", max);
        append(to, c->value, max);
    }
}

static void cookie_set(const char *s) { cookie_set_for(s, host, path, 0); }
static void cookie_header(char *to, int max) { cookie_header_for(to, max, host, path, secure, 0); }

/* host e percorso di un indirizzo, per document.cookie */
static void split_url(const char *url, char *h, int hmax, char *p, int pmax, int *sec)
{
    int n = 0;
    *sec = !url_starts(url, "http://");
    if (url_starts(url, "https://")) url += 8; else if (url_starts(url, "http://")) url += 7;
    while (*url && *url != '/' && *url != '?' && *url != '#' && *url != ':' && n < hmax - 1) h[n++] = lc(*url++);
    h[n] = 0;
    while (*url && *url != '/' && *url != '?') url++;
    str_copy(p, *url == '/' ? url : "/", pmax);
}

/* stesso sito della pagina (gli ultimi due nomi uguali): solo allora fetch manda e riceve cookie */
static const char *site_of(const char *h)
{
    int n = str_len(h), dots = 0;
    while (n > 0) {
        if (h[n - 1] == '.' && ++dots == 2) break;
        n--;
    }
    return h + n;
}
static int same_site(const char *h)
{
    char ph[96], pp[URL_MAX];
    int sec;
    split_url(web_page_url(), ph, sizeof(ph), pp, sizeof(pp), &sec);
    return str_len(site_of(ph)) == str_len(site_of(h)) && url_starts(site_of(ph), site_of(h));
}

void web_cookie_get(const char *url, char *out, int max)
{
    char h[96], p[URL_MAX];
    int sec;
    split_url(url, h, sizeof(h), p, sizeof(p), &sec);
    cookie_header_for(out, max, h, p, sec, 1);
}

void web_cookie_put(const char *url, const char *line)
{
    char h[96], p[URL_MAX];
    int sec;
    split_url(url, h, sizeof(h), p, sizeof(p), &sec);
    cookie_set_for(line, h, p, 1);
}

/* cookie per la stretta di mano di un WebSocket: solo dello stesso sito della pagina */
void web_ws_cookies(const char *h, const char *p, int sec, char *out, int max)
{
    out[0] = 0;
    if (same_site(h)) cookie_header_for(out, max, h, p, sec, 0);
}

int web_cookie_count(void)
{
    int i, n = 0;
    for (i = 0; i < MAX_COOKIES; i++) n += jar[i].used;
    return n;
}

void web_cookies_clear(void) { memset(jar, 0, sizeof(jar)); }

int inflate_body(const u8 *in, int n, u8 *out, int max, int zlib_header);
static void dlog(const char *a, const char *b)
{
    debug_log(a, str_len(a)); debug_log(" ", 1); debug_log(b, str_len(b)); debug_log("\n", 1);
}

static void fail(const char *why)
{
    int was = job;
    dlog("[web] FAIL", why); dlog("      url", request_url);
    state = IDLE;
    job = GET_PAGE;
    if (was == GET_FILE) { if (file_done) file_done(0, 0, 0); return; }
    if (was == GET_IMAGE) return;               /* si passa alla prossima */
    if (was == GET_SHEET) { job = GET_SHEET; finish(); return; }
    if (was == GET_XHR) {                       /* errore di rete: fetch lo rifiuta */
        if (cur_active) { int id = cur.id; req_free(&cur); cur_active = 0; js_page_response(id, 0, 0, 0, 0, 0, 0); }
        return;
    }
    if (was == GET_MODULE) { js_module_arrived(module_url, 0, 0, 0); return; }
    if (was == GET_SCRIPT) {                    /* script non scaricato: si salta */
        if (script_tab && script_next < script_count) {
            script_code[script_next] = kmalloc(1);
            if (script_code[script_next]) script_code[script_next][0] = 0;
            else script_next++;
        }
        scripts_run();
        return;
    }
    job_tab->status = why;
}

#define status net_status
#include "http.inc"
#undef status

/* ---------- JavaScript della pagina (src/js.c) ----------
   Gli script si eseguono in ordine dopo che la pagina e' gia' visibile: quelli
   nella pagina subito, quelli esterni appena scaricati. Poi DOMContentLoaded e load. */

static void scripts_drop(void)
{
    int i;
    for (i = 0; i < script_count; i++) { kfree(script_code[i]); script_code[i] = 0; }
    script_count = script_next = 0;
    script_ready = 1;
    script_tab = 0;
}

static void js_stop(void)
{
    if (state != IDLE && (job == GET_XHR || job == GET_MODULE)) { state = IDLE; job = GET_PAGE; }
    requests_drop();
    js_page_close(0);
    scripts_drop();
}

const char *web_page_url(void) { return script_tab ? script_tab->current : tab->current; }
static int pending_post = -1;                  /* dati da inviare con POST alla prossima navigazione, -1 nessuno */
static char pending_body[4096];
void web_navigate(const char *url) { str_copy(pending_nav, url, URL_MAX); pending_post = -1; }       /* dopo che lo script ha finito */
void web_navigate_post(const char *url, const char *body)
{
    str_copy(pending_nav, url, URL_MAX);
    str_copy(pending_body, body, sizeof(pending_body));
    pending_post = str_len(pending_body);
}

/* esegue gli script pronti, in ordine; si ferma al primo esterno da scaricare */
static void scripts_run(void)
{
    while (script_tab && script_next < script_count) {
        HtmlScript *s = &scripts[script_next];
        if (js_modules_busy()) return;                  /* un modulo aspetta i suoi import */
        if (s->kind == 1 && s->src[0]) {                /* i moduli si scaricano con i loro import */
            js_page_run(&script_tab->doc, 0, 0, s->src, 1);
            script_next++;
            continue;
        }
        if (s->src[0] && !script_code[script_next]) {
            if (state != IDLE || job != GET_PAGE || !net_ip()) return;
            job = GET_SCRIPT;
            job_tab = script_tab;
            redirects = 0;
            request_url_load(s->src);
            return;
        }
        if (script_code[script_next] && script_code[script_next][0])
            js_page_run(&script_tab->doc, script_code[script_next], str_len(script_code[script_next]), s->src[0] ? s->src : script_tab->current, s->kind);
        kfree(script_code[script_next]);
        script_code[script_next] = 0;
        script_next++;
    }
    if (script_tab && !script_ready && !js_modules_busy()) {
        script_ready = 1;
        js_page_ready(&script_tab->doc);
    }
}

static void show_page(void)
{
    Doc *d = &job_tab->doc;
    int i;
    js_stop();
    doc_clear(d);
    doc_build(d, html, job_tab->current, view_width);
    job_tab->top = 0;
    script_count = html_scripts(html, job_tab->current, scripts, MAX_SCRIPTS);
    for (i = 0; i < script_count; i++) {
        script_code[i] = 0;
        if (scripts[i].data) { script_code[i] = scripts[i].data; scripts[i].data = 0; }
        else if (!scripts[i].src[0]) {
            script_code[i] = kmalloc((u64)scripts[i].len + 1);
            if (script_code[i]) { memcpy(script_code[i], html + scripts[i].at, scripts[i].len); script_code[i][scripts[i].len] = 0; }
        }
    }
    kfree(html);
    html = 0;
    if (d->dom) {
        js_page_open(d);
        script_tab = job_tab;
        script_next = 0;
        script_ready = 0;
        scripts_run();
    }
}

/* ---------- download di file ---------- */

static int header_get(const char *name, char *out, int max)
{
    const char *p;
    int n = str_len(name), k = 0;
    out[0] = 0;
    for (p = page; *p; p++)
        if ((p == page || p[-1] == '\n') && starts(p, name) && p[n] == ':') {
            for (p += n + 1; *p == ' '; p++) ;
            while (*p && *p != '\r' && *p != '\n' && k < max - 1) out[k++] = *p++;
            out[k] = 0;
            return 1;
        }
    return 0;
}

static int is_download(const char *ctype, const char *disp)
{
    static const char *const ext[] = {".exe", ".msi", ".zip", ".7z", ".rar", ".tar", ".gz", ".tgz", ".iso", ".bin", ".tig", ".pdf",
                                      ".apk", ".dmg", ".deb", ".rpm", ".jpg", ".jpeg", ".png", ".gif", ".mp3", ".mp4", ".wav", ".dll"};
    int i, k, end = 0;
    for (i = 0; disp[i]; i++)
        if (starts(disp + i, "attachment")) return 1;
    while (request_url[end] && request_url[end] != '?' && request_url[end] != '#') end++;
    for (k = 0; k < (int)(sizeof(ext) / sizeof(ext[0])); k++) {          /* alcuni siti danno tutto come text/plain */
        int n = str_len(ext[k]);
        if (end >= n && url_starts(request_url + end - n, ext[k]) && request_url[end - n + n] == request_url[end]) return 1;
    }
    if (!ctype[0] || starts(ctype, "text/") || starts(ctype, "application/xhtml") ||
        starts(ctype, "application/json") || starts(ctype, "application/xml")) return 0;
    return 1;
}

/* Nome del file: dall'intestazione o dall'indirizzo, solo caratteri semplici, al massimo 16. */
static void download_name(char *out, const char *disp)
{
    char raw[96];
    const char *p = 0;
    int i, n = 0, len;
    for (i = 0; disp[i]; i++)
        if (starts(disp + i, "filename=")) { p = disp + i + 9; break; }
    if (p) {
        if (*p == '"') p++;
        while (*p && *p != '"' && *p != ';' && n < 95) raw[n++] = *p++;
    } else {
        const char *u = request_url, *last = u;
        for (; *u && *u != '?' && *u != '#'; u++)
            if (*u == '/') last = u + 1;
        while (last < u && n < 95) raw[n++] = *last++;
    }
    raw[n] = 0;
    len = 0;
    for (i = 0; i < n; i++) {
        char c = raw[i];
        if (c == '/' || c == '\\') { len = 0; continue; }
        out[len++] = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '-' ? c : '_';
        if (len > 90) break;
    }
    out[len] = 0;
    if (!len) { str_copy(out, "download", 16); return; }
    if (len > 16) {                                         /* si tiene la fine, con l'estensione */
        char tail[8];
        memcpy(tail, out + len - 6, 7);
        out[9] = '~';
        memcpy(out + 10, tail, 7);
    }
}

/* Una pagina con l'esito, al posto del documento. */
static void notice(const char *title, const char *line)
{
    kfree(html);
    html = kmalloc(1200);
    if (!html) return;
    html[0] = 0;
    append(html, "<html><body style=\"background:#f6f8f7;font-family:sans-serif\"><div style=\"max-width:560px;margin:70px auto;padding:28px;"
                 "background:#fff;border-radius:16px;border:1px solid #dfe5e2\"><h1>", 1200);
    append(html, title, 1200);
    append(html, "</h1><p>", 1200);
    append(html, line, 1200);
    append(html, "</p></div></body></html>", 1200);
    css_reset();
    show_page();
}

static void save_download(const char *body, int n)
{
    char name[24], disp[160], entry[32], line[300], size[16], total[16];
    int length = 0, i;
    header_get("content-disposition", disp, sizeof(disp));
    download_name(name, disp);
    if (header_get("content-length", total, sizeof(total)))
        for (i = 0; total[i] >= '0' && total[i] <= '9'; i++) length = length * 10 + total[i] - '0';
    if (length > APP_MAX || n > APP_MAX) {
        line[0] = 0;
        append(line, name, sizeof(line));
        append(line, T(" e' troppo grande: per ora i file scaricati possono pesare al massimo 255 KB.",
                       " is too big: downloaded files can be 255 KB at most for now."), sizeof(line));
        notice(T("Download non riuscito", "Download failed"), line);
        return;
    }
    {
        char why[80];
        if (defender_on && defender_check((const u8 *)body, n, why, sizeof(why))) {
            notify("Tiglio Defender", why);
            notice(T("Download bloccato da Tiglio Defender", "Download blocked by Tiglio Defender"), why);
            return;
        }
    }
    str_copy(entry, "dl:", sizeof(entry));
    append(entry, name, sizeof(entry));
    if (!apps_install(entry, "dl", (const u8 *)body, n)) {
        notice(T("Download non riuscito", "Download failed"),
               T("Non c'e' piu' spazio: disinstalla un'app o cancella un download.",
                 "There is no space left: uninstall an app or delete a download."));
        return;
    }
    str_num(size, (n + 1023) / 1024, 1);
    line[0] = 0;
    append(line, name, sizeof(line));
    append(line, " (", sizeof(line));
    append(line, size, sizeof(line));
    append(line, " KB). ", sizeof(line));
    append(line, T("Si trova nei download: scrivi downloads nel terminale. Se e' un programma .tig, aprilo con: open ",
                   "It is in your downloads: type downloads in the terminal. If it is a .tig program, open it with: open "), sizeof(line));
    append(line, entry, sizeof(line));
    notify(T("Download completato", "Download complete"), name);
    notice(T("Download completato", "Download complete"), line);
}

/* @import all'inizio di un foglio: i fogli importati si scaricano subito dopo, con la loro condizione media */
static void queue_imports(const char *b, int n)
{
    const char *p = b, *e = b + n;
    int at = sheet_next;
    char base[URL_MAX];
    if (sheet_next < 1) return;
    str_copy(base, sheets[sheet_next - 1], URL_MAX);
    while (p < e) {
        char href[URL_MAX], media[48];
        int k = 0, m = 0, i;
        char q = 0;
        while (p < e && (*p == ' ' || *p == '\n' || *p == '\r' || *p == '\t')) p++;
        if (p + 1 < e && p[0] == '/' && p[1] == '*') {
            for (p += 2; p + 1 < e && !(p[0] == '*' && p[1] == '/'); p++) ;
            p += 2;
            continue;
        }
        if (e - p > 8 && starts(p, "@charset")) { while (p < e && *p != ';') p++; p++; continue; }
        if (!(e - p > 8 && starts(p, "@import"))) break;    /* gli @import stanno solo in cima */
        p += 7;
        while (p < e && *p == ' ') p++;
        if (e - p > 4 && starts(p, "url(")) { p += 4; while (p < e && *p == ' ') p++; }
        if (p < e && (*p == '"' || *p == '\'')) q = *p++;
        while (p < e && k < URL_MAX - 1 && (q ? *p != q : (*p != ')' && *p != ' ' && *p != ';'))) href[k++] = *p++;
        href[k] = 0;
        while (p < e && (*p == '"' || *p == '\'' || *p == ')' || *p == ' ')) p++;
        if (e - p > 6 && starts(p, "layer")) {             /* layer(nome): non cambia nulla qui */
            while (p < e && *p != ')' && *p != ';' && *p != ' ') p++;
            if (p < e && *p == ')') p++;
            while (p < e && *p == ' ') p++;
        }
        while (p < e && *p != ';' && m < 47) media[m++] = *p++;
        while (m && media[m - 1] == ' ') m--;
        media[m] = 0;
        while (p < e && *p != ';') p++;
        p++;
        if (!href[0] || sheet_count >= MAX_SHEETS || sheet_count >= 64) continue;
        for (i = sheet_count; i > at; i--) {
            str_copy(sheets[i], sheets[i - 1], URL_MAX);
            str_copy(html_sheet_media[i], html_sheet_media[i - 1], 48);
        }
        url_absolute(sheets[at], base, href);
        str_copy(html_sheet_media[at], media, 48);
        at++;
        sheet_count++;
    }
}

static u64 page_arrived, last_preview;
static void next_sheet(void)
{
    /* molti fogli di stile e rete lenta: intanto si mostra la pagina con quelli gia' arrivati, come Chrome */
    if (sheet_next < sheet_count && sheet_next > 0 && html && ticks - page_arrived > 250 && ticks - last_preview > 500) {
        Doc *d = &job_tab->doc;
        doc_clear(d);
        doc_build(d, html, job_tab->current, view_width);
        last_preview = ticks;
    }
    if (sheet_next < sheet_count) {
        job = GET_SHEET;
        redirects = 0;
        request_url_load(sheets[sheet_next++]);
    } else show_page();
}

/* Transfer-Encoding: chunked -> corpo intero, sul posto. Ritorna la nuova lunghezza. */
static int dechunk(char *b, int n)
{
    int r = 0, w = 0;
    for (;;) {
        int size = 0, d, digits = 0, line = r;
        while (r < n && digits < 8) {
            char c = b[r];
            d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
            if (d < 0) break;
            size = size * 16 + d;
            digits++;
            r++;
        }
        while (r < n && r - line < 80 && b[r] != '\n') r++;     /* estensioni e fine riga */
        if (!digits || r >= n || b[r] != '\n') { r = line; break; }   /* non e' una riga di misura: struttura persa */
        r++;
        if (size <= 0) { r = n; break; }                      /* l'ultimo pezzo */
        if (size > n - r) size = n - r;
        memmove(b + w, b + r, size);
        w += size;
        r += size;
        if (r < n && b[r] == '\r') r++;
        if (r < n && b[r] == '\n') r++;
        else if (r < n) break;                                /* dopo i dati ci vuole un a-capo: altrimenti si tiene il resto */
    }
    if (r < n) {                                              /* dati arrivati male: il resto si tiene com'e' */
        memmove(b + w, b + r, n - r);
        w += n - r;
    }
    b[w] = 0;
    return w;
}

static void finish(void)
{
    char *body, *p;
    int code = 0, i, was = job, n;
    state = IDLE;
    page[page_len] = 0;
    for (body = page; page_len >= 12 && body < page + page_len - 3; body++)
        if (body[0] == '\r' && body[1] == '\n' && body[2] == '\r' && body[3] == '\n') break;
    if (page_len < 12 || !starts(page, "http/") || body >= page + page_len - 3) {
        fail(T("Risposta non valida", "Invalid answer"));
        return;
    }
    for (p = page; *p && *p != ' '; p++) ;
    for (i = 1; i <= 3 && p[i] >= '0' && p[i] <= '9'; i++) code = code * 10 + p[i] - '0';
    { char t[24]; str_num(t, (u64)code, 1); append(t, was == GET_PAGE ? " page" : was == GET_SCRIPT ? " script" : was == GET_SHEET ? " css" : was == GET_IMAGE ? " img" : was == GET_XHR ? " xhr" : " other", sizeof(t)); dlog(t, request_url); }
    body[2] = 0;
    if (was == GET_PAGE || was == GET_FILE || (was == GET_XHR && same_site(host)))
        for (p = page; *p; p++)
            if ((p == page || p[-1] == '\n') && starts(p, "set-cookie:")) cookie_set(p + 11);
    body += 4;
    n = page_len - (int)(body - page);
    {                                           /* alcuni server mandano a pezzi anche a HTTP/1.0 */
        char te[32];
        if (header_get("transfer-encoding", te, sizeof(te)) && starts(te, "chunked")) n = dechunk(body, n);
        if (header_get("content-encoding", te, sizeof(te)) && (starts(te, "gzip") || starts(te, "x-gzip") || starts(te, "deflate"))) {
            int got = -1, size = 0, gz = te[0] != 'd';
            const u8 *z = (const u8 *)body, *zend = z + n;
            if (gz && n >= 18 && z[0] == 0x1f && z[1] == 0x8b && z[2] == 8) {
                u8 fl = z[3];
                size = zend[-4] | (zend[-3] << 8) | (zend[-2] << 16) | ((int)zend[-1] << 24);
                z += 10;
                if (fl & 4) { int x = z[0] | (z[1] << 8); z += 2 + x; }                 /* campo in piu' */
                if (fl & 8) { while (z < zend && *z) z++; z++; }                        /* nome del file */
                if (fl & 16) { while (z < zend && *z) z++; z++; }                       /* commento */
                if (fl & 2) z += 2;
            }
            {
                long long room = (long long)PAGE_MAX - (body - page) - 1;
                if (size <= 0 || size > n * 1100LL + 4096 || size > room) {           /* coda mancante (download interrotto) o deflate */
                    long long guess = (long long)n * 12 + 65536;
                    size = (int)(guess < room ? guess : room);
                }
            }
            if (size > 0 && z < zend) {
                u8 *tmp = kmalloc((u64)size + 1);
                if (tmp) {
                    got = inflate_body(z, (int)(zend - z), tmp, size, !gz);
                    if (got < 0 && !gz) got = inflate_body(z, (int)(zend - z), tmp, size, 0);   /* alcuni server mandano deflate senza intestazione */
                    if (got <= -2 && gz && -2 - got > 0) got = -2 - got;                 /* pagina a meta': meglio di niente, come fa Chrome */
                    if (got >= 0) { memcpy(body, tmp, got); n = got; body[n] = 0; page_len = (int)(body - page) + n; }
                    kfree(tmp);
                }
            }
            if (got < 0) {
                char t[120], k[16];
                str_copy(t, "[web] gzip non decompresso n=", sizeof(t)); str_num(k, (u64)n, 1); append(t, k, sizeof(t));
                append(t, " size=", sizeof(t)); str_num(k, (u64)(unsigned)size, 1); append(t, k, sizeof(t));
                append(t, " skip=", sizeof(t)); str_num(k, (u64)(z - (const u8 *)body), 1); append(t, k, sizeof(t));
                append(t, " head=", sizeof(t)); for (k[0] = 0, size = 0; size < 4 && size < n; size++) { str_num(k, (u8)body[size], 1); append(t, k, sizeof(t)); append(t, ",", sizeof(t)); }
                append(t, " te=", sizeof(t)); append(t, te, sizeof(t));
                dlog(t, request_url);
            }
        }
    }

    if (code >= 300 && code < 400) {
        for (p = page; *p; p++)
            if (p[0] == '\n' && starts(p + 1, "location:")) {
                static char target[REQ_URL], href[REQ_URL];
                int k = 0;
                for (p += 10; *p == ' '; p++) ;
                while (*p && *p != '\r' && *p != '\n' && k < REQ_URL - 1) href[k++] = *p++;
                href[k] = 0;
                if (starts(href, "http://") || starts(href, "https://")) str_copy(target, href, REQ_URL);
                else url_absolute(target, request_url, href);
                if (++redirects <= 5) {
                    if (was == GET_PAGE) str_copy(job_tab->current, target, URL_MAX);
                    if (was == GET_XHR && code != 307 && code != 308 && !str_eq(cur.method, "HEAD")) {
                        str_copy(cur.method, "GET", sizeof(cur.method));   /* come i browser: dopo 301/302/303 si chiede con GET */
                        cur.len = 0;
                    }
                    request_url_load(target);
                } else fail(T("Troppi reindirizzamenti", "Too many redirects"));
                return;
            }
    }

    job = GET_PAGE;
    if (was == GET_XHR) {
        if (cur_active) {
            int id = cur.id;
            req_free(&cur);
            cur_active = 0;
            js_page_response(id, code, page, (int)(body - page) - 4, body, n, request_url);
        }
    } else if (was == GET_MODULE) {
        js_module_arrived(module_url, body, n, code >= 200 && code < 300);
    } else if (was == GET_FILE) {
        if (file_done) file_done(code == 200, (u8 *)body, n);
    } else if (was == GET_IMAGE) {
        Image *im = &job_tab->doc.images[image_job];
        if (code == 200) {
            int iw = 0, ih = 0;
            im->pixels = img_load((u8 *)body, n, 900, 700, &iw, &ih);
            im->w = iw;
            im->h = ih;
            if (im->pixels) doc_layout(&job_tab->doc, job_tab->doc.layout_w);
        }
    } else if (was == GET_SCRIPT) {
        if (script_tab && script_next < script_count) {
            char *c = kmalloc((u64)n + 1);
            if (c && code == 200) { memcpy(c, body, n); c[n] = 0; }
            else if (c) c[0] = 0;
            script_code[script_next] = c;
        }
        scripts_run();
    } else if (was == GET_SHEET) {
        if (code == 200) {
            queue_imports(body, n);
            css_add_media(body, n, sheet_next > 0 && sheet_next <= 64 ? html_sheet_media[sheet_next - 1] : "");
        }
        next_sheet();
    } else {
        {
            char ctype[64], disp[160];
            header_get("content-type", ctype, sizeof(ctype));
            header_get("content-disposition", disp, sizeof(disp));
            if (code == 200 && is_download(ctype, disp)) { save_download(body, n); return; }
        }
        job_tab->status = code != 200 ? T("Il sito ha risposto con un errore", "The site answered with an error") : "";
        kfree(html);
        html = kmalloc(n + 1);
        if (!html) return;
        memcpy(html, body, n);
        html[n] = 0;
        css_reset();
        view_w = view_width;                    /* le @media guardano la larghezza vera */
        view_h = view_height;
        sheet_count = html_stylesheets(html, job_tab->current, sheets, MAX_SHEETS);
        sheet_next = 0;
        page_arrived = last_preview = ticks;
        next_sheet();
    }
}

static void request_url_load(const char *url)
{
    const char *p = url;
    int n = 0;
    u32 ip;
    str_copy(request_url, url, REQ_URL);
    url = request_url;
    p = url;
    secure = 1;                                 /* senza schema si usa HTTPS */
    if (starts(p, "https://")) p += 8;
    else if (starts(p, "http://")) { p += 7; secure = 0; }
    remote = secure ? 443 : 80;
    while (*p && *p != '/' && *p != '?' && *p != '#' && n < (int)sizeof(host) - 1) host[n++] = *p++;
    host[n] = 0;
    for (n = 0; host[n]; n++)                   /* porta scritta nell'indirizzo: host:8080 */
        if (host[n] == ':') {
            int k, v = 0;
            for (k = n + 1; host[k] >= '0' && host[k] <= '9' && v < 65536; k++) v = v * 10 + host[k] - '0';
            if (v > 0 && v < 65536 && !host[k]) { remote = (u16)v; host[n] = 0; }
            break;
        }
    str_copy(path, *p == '/' ? p : "/", REQ_URL);
    if (*p == '?') append(path, p, REQ_URL);
    for (n = 0; path[n]; n++) if (path[n] == '#') path[n] = 0;

    {
        const char *method = post_len ? "POST" : "GET", *body = post_body;
        int blen = post_len, i;
        if (job == GET_XHR && cur_active) { method = cur.method; body = (const char *)cur.body; blen = cur.len; }
        request[0] = 0;
        append(request, method, sizeof(request));
        append(request, " ", sizeof(request));
        append(request, path, sizeof(request));
        append(request, " HTTP/1.0\r\nHost: ", sizeof(request));
        append(request, host, sizeof(request));
        append(request, "\r\nUser-Agent: TiglioOS/" TIGLIO_VERSION " (hobby OS)\r\n", sizeof(request));
        if (job == GET_XHR && cur_active) {
            /* intestazioni dello script, tranne quelle che decide il browser */
            static const char *const forbidden[] = {"host:", "cookie:", "content-length:", "connection:", "user-agent:", "transfer-encoding:",
                                                    "accept-encoding:", "origin:", "referer:", "keep-alive:", "te:", "upgrade:", "trailer:"};
            const char *h = cur.headers ? cur.headers : "";
            char line[1024], origin[URL_MAX];
            int has_accept = 0;
            while (*h) {
                int k = 0, f, bad = 0;
                while (*h && *h != '\n' && k < (int)sizeof(line) - 3) { if (*h != '\r') line[k++] = *h; h++; }
                while (*h && *h != '\n') h++;
                if (*h) h++;
                line[k] = 0;
                if (k < 3) continue;
                for (f = 0; f < (int)(sizeof(forbidden) / sizeof(forbidden[0])); f++) if (starts(line, forbidden[f])) bad = 1;
                if (starts(line, "proxy-") || starts(line, "sec-")) bad = 1;
                if (bad) continue;
                if (starts(line, "accept:")) has_accept = 1;
                if (str_len(request) + k + 4 >= (int)sizeof(request) - REQ_BODY_MAX - 512) break;
                append(request, line, sizeof(request));
                append(request, "\r\n", sizeof(request));
            }
            if (!has_accept) append(request, "Accept: */*\r\n", sizeof(request));
            str_copy(origin, web_page_url(), URL_MAX);              /* Origin: schema e sito della pagina */
            for (i = 0; origin[i] && origin[i] != ':'; i++) ;
            if (origin[i] == ':' && origin[i + 1] == '/' && origin[i + 2] == '/') {
                for (i += 3; origin[i] && origin[i] != '/' && origin[i] != '?' && origin[i] != '#'; i++) ;
                origin[i] = 0;
                append(request, "Origin: ", sizeof(request));
                append(request, origin, sizeof(request));
                append(request, "\r\n", sizeof(request));
            }
        } else append(request, "Accept: text/html,image/png,image/jpeg,*/*\r\n", sizeof(request));
        if (job == GET_PAGE || job == GET_FILE || (job == GET_XHR && same_site(host))) {
            static char cookies[4096];
            cookie_header(cookies, sizeof(cookies));
            if (cookies[0]) {
                append(request, "Cookie: ", sizeof(request));
                append(request, cookies, sizeof(request));
                append(request, "\r\n", sizeof(request));
            }
        }
        if (post_len && job != GET_XHR) append(request, "Content-Type: application/x-www-form-urlencoded\r\n", sizeof(request));
        if (blen > 0 || str_eq(method, "POST") || str_eq(method, "PUT") || str_eq(method, "PATCH")) {
            char num[16];
            str_num(num, (u64)blen, 1);
            append(request, "Content-Length: ", sizeof(request));
            append(request, num, sizeof(request));
            append(request, "\r\n", sizeof(request));
        }
        append(request, "Accept-Encoding: gzip, deflate\r\n", sizeof(request));   /* 5-8 volte meno byte da scaricare */
        append(request, "Connection: close\r\n\r\n", sizeof(request));
        request_len = str_len(request);
        if (blen > 0 && request_len + blen <= (int)sizeof(request)) {
            memcpy(request + request_len, body, blen);
            request_len += blen;
        }
    }
    post_len = 0;                                   /* un reindirizzamento dopo l'invio si apre con GET */
    page_len = 0;
    if (!page_cap) {
        char *b = kmalloc(PAGE_BIG + 1);
        if (b) page_cap = PAGE_BIG; else if ((b = kmalloc(PAGE_SMALL + 1)) != 0) page_cap = PAGE_SMALL;
        if (b) { page = b; page[0] = 0; }
        else { fail(T("Memoria insufficiente", "Not enough memory")); return; }
    }

    if (!net_ip()) { fail(T("La rete non e' pronta", "The network is not ready")); return; }
    if (net_parse_ip(host, &ip)) connect_to(ip);
    else {
        state = RESOLVE;
        net_status = T("Cerco il sito...", "Looking up the site...");
        last_activity = ticks;
        net_dns_start(host);
    }
}

/* Interrompe cio' che si sta scaricando. */
static void cancel(void)
{
    if (state != IDLE) state = IDLE;
    if (job == GET_FILE) store_cancelled();
    job = GET_PAGE;
    kfree(html);
    html = 0;
}

static int focus = -1;                          /* campo del modulo in cui si scrive, -1 la barra */

static void load(const char *url)
{
    focus = -1;
    cancel();
    js_stop();
    job_tab = tab;
    doc_clear(&tab->doc);                       /* mai il testo vecchio sotto un indirizzo nuovo */
    tab->top = 0;
    tab->status = "";
    str_copy(tab->current, "", URL_MAX);
    if (!starts(url, "http://") && !starts(url, "https://")) str_copy(tab->current, "https://", URL_MAX);
    append(tab->current, url, URL_MAX);
    request_url_load(tab->current);
}

int web_fetch_busy(void) { return state != IDLE || job != GET_PAGE; }

int web_fetch(const char *url, FetchDone done)
{
    if (web_fetch_busy()) return 0;
    job = GET_FILE;
    file_done = done;
    redirects = 0;
    request_url_load(url);
    return 1;
}

/* Dove finiscono le intestazioni della risposta, -1 se non sono ancora arrivate. */
static int header_end(void)
{
    int i;
    for (i = 0; i + 3 < page_len; i++)
        if (page[i] == '\r' && page[i + 1] == '\n' && page[i + 2] == '\r' && page[i + 3] == '\n') return i + 4;
    return -1;
}

/* Byte del contenuto ricevuti finora. */
int web_fetch_bytes(void)
{
    int he = header_end();
    return he < 0 ? 0 : page_len - he;
}

/* Percentuale vera (dai byte ricevuti e dalla lunghezza dichiarata dal sito),
   -1 se non si sta scaricando, -2 se il sito non dichiara la lunghezza. */
static int progress(void)
{
    int he = header_end(), i, total = 0;
    if (state == IDLE) return -1;
    if (he < 0) return state == TRANSFER ? 0 : -2;
    for (i = 0; i + 15 < he; i++)
        if ((i == 0 || page[i - 1] == '\n') && starts(page + i, "content-length:")) {
            for (i += 15; page[i] == ' '; i++) ;
            for (; page[i] >= '0' && page[i] <= '9'; i++) total = total * 10 + page[i] - '0';
            break;
        }
    if (total <= 0) return -2;
    i = (int)((long long)(page_len - he) * 100 / total);
    return i > 100 ? 100 : i;
}

/* Quando non c'e' altro da fare, scarica la prossima immagine della scheda. */
static void next_image(void)
{
    int i;
    if (state != IDLE || job != GET_PAGE || !net_ip()) return;
    for (i = 0; i < tab->doc.image_count; i++)
        if (!tab->doc.images[i].tried) {
            tab->doc.images[i].tried = 1;
            job = GET_IMAGE;
            job_tab = tab;
            image_job = i;
            redirects = 0;
            request_url_load(tab->doc.images[i].url);
            return;
        }
}

/* la prossima richiesta di fetch/XMLHttpRequest */
static void next_request(void)
{
    int i;
    if (!req_count || !script_tab || !net_ip() || state != IDLE || job != GET_PAGE) return;
    cur = reqs[0];
    cur_active = 1;
    for (i = 1; i < req_count; i++) reqs[i - 1] = reqs[i];
    req_count--;
    job = GET_XHR;
    job_tab = script_tab;
    redirects = 0;
    request_url_load(cur.url);
}

int web_request(int id, const char *method, const char *url, const char *headers, const u8 *body, int len)
{
    Req *r;
    int i;
    if (req_count >= MAX_REQ || len < 0 || len > REQ_BODY_MAX || !script_tab) return 0;
    if (!starts(url, "http://") && !starts(url, "https://")) return 0;
    r = &reqs[req_count];
    memset(r, 0, sizeof(*r));
    r->id = id;
    str_copy(r->method, method[0] ? method : "GET", sizeof(r->method));
    for (i = 0; r->method[i]; i++) {
        char c = r->method[i];
        if (c >= 'a' && c <= 'z') r->method[i] = (char)(c - 32);
        else if (!(c >= 'A' && c <= 'Z')) { r->method[i] = 0; break; }      /* niente spazi o a-capo nel metodo */
    }
    if (!r->method[0]) str_copy(r->method, "GET", sizeof(r->method));
    r->url = text_dup(url);
    r->headers = text_dup(headers ? headers : "");
    if (len) { r->body = kmalloc((u64)len); if (r->body) memcpy(r->body, body, len); }
    if (!r->url || !r->headers || (len && !r->body)) { req_free(r); return 0; }
    for (i = 0; r->url[i]; i++) if ((u8)r->url[i] <= ' ') { req_free(r); return 0; }
    r->len = len;
    req_count++;
    return 1;
}

void web_poll(void)
{
    u32 ip;
    if (state == RESOLVE) {
        int r = net_dns_result(&ip);
        if (r > 0) connect_to(ip);
        else if (r < 0) fail(T("Sito non trovato", "Site not found"));
    } else if (state >= CONNECT) {
        if (ticks - last_activity > 3000) {             /* 30 secondi di silenzio */
            if (page_len) finish(); else fail(T("Il sito non risponde", "The site does not answer"));
        } else if (ticks >= retry_at) {
            retry_at = ticks + (state == CONNECT ? 50 : 100);
            if (state == CONNECT) segment(0x02, snd_seq, 0, 0);
            else if (out_acked < out_sent) { out_sent = out_acked; send_queued(); }
        }
    } else {
        const char *mu = js_module_wanted();
        if (mu) {
            if (js_module_local(mu)) ;
            else if (!net_ip()) js_module_arrived(mu, 0, 0, 0);
            else {
                str_copy(module_url, mu, URL_MAX);
                job = GET_MODULE;
                job_tab = script_tab ? script_tab : tab;
                redirects = 0;
                request_url_load(module_url);
            }
        }
        if (state == IDLE && script_tab && (script_next < script_count || !script_ready)) scripts_run();
        if (state == IDLE) next_request();
        if (state == IDLE) next_image();
    }
    js_poll();
    if (pending_nav[0]) {                       /* location.href = ... da uno script */
        char u[URL_MAX];
        str_copy(u, pending_nav, URL_MAX);
        pending_nav[0] = 0;
        if (script_tab) tab = script_tab, tab_now = (int)(script_tab - tabs);
        str_copy(tab->previous, tab->current, URL_MAX);
        if (pending_post >= 0) {
            str_copy(post_body, pending_body, sizeof(post_body));
            post_len = pending_post;
            pending_post = -1;
            redirects = 0;
        }
        load(u);
    }
}

int web_loading(void) { return state != IDLE; }

/* ---------- schede e navigazione ---------- */

static void select_tab(int i)
{
    focus = -1;
    if (i == tab_now) return;
    if (job != GET_FILE) cancel();
    tab_now = i;
    tab = &tabs[i];
}

static void new_tab(void)
{
    if (tab_count == MAX_TABS) { tab->status = T("Massimo 4 schede", "4 tabs at most"); return; }
    select_tab(tab_count++);
    doc_clear(&tab->doc);
    tab->top = 0;
    tab->current[0] = tab->previous[0] = 0;
    tab->status = "";
}

static void close_tab(void)
{
    int i;
    if (job != GET_FILE) cancel();
    js_stop();                                  /* le schede si spostano: il motore non deve puntare a quella vecchia */
    bar_len = 0;
    bar[0] = 0;
    doc_clear(&tab->doc);
    if (tab_count == 1) { tab->current[0] = tab->previous[0] = 0; tab->status = ""; return; }
    for (i = tab_now; i < tab_count - 1; i++) memcpy(&tabs[i], &tabs[i + 1], sizeof(Tab));
    memset(&tabs[tab_count - 1], 0, sizeof(Tab));       /* le immagini ora sono della scheda prima */
    tab_count--;
    if (tab_now == tab_count) tab_now--;
    tab = &tabs[tab_now];
}

/* I risultati di ricerca passano da un reindirizzamento: si apre
   direttamente la pagina di destinazione. */
static void unwrap(char *url)
{
    char real[URL_MAX];
    int i, n = 0;
    for (i = 0; url[i] && !starts(url + i, "duckduckgo.com/l/?uddg="); i++) ;
    if (!url[i]) return;
    for (i += 23; url[i] && url[i] != '&' && n < URL_MAX - 1; i++) {
        if (url[i] == '%' && url[i + 1] && url[i + 2]) {
            int a = url[i + 1] | 32, b = url[i + 2] | 32;
            a = a >= 'a' ? a - 'a' + 10 : a - '0';
            b = b >= 'a' ? b - 'a' + 10 : b - '0';
            real[n++] = (char)(a * 16 + b);
            i += 2;
        } else real[n++] = url[i];
    }
    real[n] = 0;
    if (starts(real, "http")) str_copy(url, real, URL_MAX);
}

enum { W_TAB = 20, W_CLOSE = 30, W_NEW = 40, W_BACK, W_RELOAD, W_BAR, W_PAGE, W_SITE = 50, W_LINK = 100 };
static int page_x0, page_y0;                   /* dove inizia la pagina sullo schermo */

/* ---------- moduli ---------- */

static int text_kind(const Field *f) { return f->kind == FK_TEXT || f->kind == FK_PASSWORD || f->kind == FK_AREA; }

/* nome=valore come application/x-www-form-urlencoded; i caratteri accentati vanno in UTF-8 */
static int form_pair(char *to, int n, int max, const char *name, const char *value)
{
    static const char hex[] = "0123456789ABCDEF";
    const char *parts[2];
    int k;
    parts[0] = name;
    parts[1] = value;
    if (n && n < max - 1) to[n++] = '&';
    for (k = 0; k < 2; k++) {
        const unsigned char *s = (const unsigned char *)parts[k];
        if (k && n < max - 1) to[n++] = '=';
        while (*s && n < max - 13) {
            unsigned c = *s;
            if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '*')
                to[n++] = (char)c;
            else if (c == ' ') to[n++] = '+';
            else if (c == '\n') { to[n++] = '%'; to[n++] = '0'; to[n++] = 'D'; to[n++] = '%'; to[n++] = '0'; to[n++] = 'A'; }
            else if (c >= 0x80) {                           /* il carattere in UTF-8, byte per byte */
                const char *q = (const char *)s;
                char u[4];
                int k, m = utf8_put(utf8_get(&q), u);
                for (k = 0; k < m; k++) { to[n++] = '%'; to[n++] = hex[(u8)u[k] >> 4]; to[n++] = hex[(u8)u[k] & 15]; }
                s = (const unsigned char *)q;
                continue;
            } else { to[n++] = '%'; to[n++] = hex[c >> 4]; to[n++] = hex[c & 15]; }
            s++;
        }
    }
    to[n] = 0;
    return n;
}

/* Invia il modulo: con GET i dati vanno nell'indirizzo, con POST nel corpo della richiesta. */
static void submit(int form, int by)
{
    Doc *d = &tab->doc;
    Form *fm;
    char url[URL_MAX];
    int i, n = 0;
    if (form < 1 || form > d->form_count) {             /* pulsante fuori da un modulo: lo gestiscono gli script */
        if (!js_page_active(d)) tab->status = T("Questo pulsante funziona solo con JavaScript", "This button needs JavaScript");
        return;
    }
    fm = &d->forms[form - 1];
    if (js_page_active(d) && fm->node && js_page_submit(d, fm->node)) return;     /* lo script invia da se' */
    if (by < 0)                                         /* Invio in una casella: vale il primo pulsante */
        for (i = 0; i < d->field_count; i++)
            if (d->fields[i].form == form && d->fields[i].kind == FK_SUBMIT) { by = i; break; }
    post_body[0] = 0;
    for (i = 0; i < d->field_count; i++) {
        Field *f = &d->fields[i];
        if (f->form != form || !f->name[0] || f->disabled || f->kind == FK_BUTTON || f->kind == FK_FILE) continue;
        if (f->kind == FK_SUBMIT && i != by) continue;
        if ((f->kind == FK_CHECK || f->kind == FK_RADIO) && !f->checked) continue;
        n = form_pair(post_body, n, sizeof(post_body), f->name, f->value);
    }
    str_copy(url, fm->action, URL_MAX);
    if (!fm->post) {
        for (i = 0; url[i] && url[i] != '?' && url[i] != '#'; i++) ;
        url[i] = 0;
        append(url, "?", URL_MAX);
        append(url, post_body, URL_MAX);
    }
    if (tab->current[0]) str_copy(tab->previous, tab->current, URL_MAX);
    redirects = 0;
    if (fm->post) post_len = n;                         /* la prossima richiesta porta i dati */
    load(url);
}

static void field_click(int i)
{
    Doc *d = &tab->doc;
    Field *f;
    if (i < 0 || i >= d->field_count) return;
    f = &d->fields[i];
    focus = -1;
    if (f->disabled) return;
    if (text_kind(f)) { focus = i; f->edited = 1; }
    else if (f->kind == FK_CHECK) f->checked = !f->checked;
    else if (f->kind == FK_RADIO) {
        int k;
        for (k = 0; k < d->field_count; k++)
            if (d->fields[k].kind == FK_RADIO && d->fields[k].form == f->form && str_eq(d->fields[k].name, f->name)) d->fields[k].checked = 0;
        f->checked = 1;
    } else if (f->kind == FK_SUBMIT) submit(f->form, i);
    else if (f->kind == FK_BUTTON && !js_page_active(d)) tab->status = T("Questo pulsante funziona solo con JavaScript", "This button needs JavaScript");
}

/* Un campo attivato (clic, Spazio, Invio): prima lo sanno gli script, che possono fermare l'invio. */
static void field_activate(int i)
{
    Doc *d = &tab->doc;
    int k, node = 0, prevented = 0;
    if (js_page_active(d) && d->items) {
        for (k = 0; k < d->count && !node; k++) if (d->items[k].link == FIELD_LINK + i) node = d->items[k].node;
        if (node) prevented = js_page_click(d, node);
    }
    if (i < 0 || i >= d->field_count) return;
    if (prevented && d->fields[i].kind == FK_SUBMIT) { focus = -1; return; }
    field_click(i);
}

/* Tab: il prossimo campo visibile, come nei browser; la pagina scorre fino a lui. */
int web_tab_key(void)
{
    Doc *d = &tab->doc;
    int k, i, j;
    if (!tab->current[0] || !d->field_count || !d->items) return 0;
    for (k = 1; k <= d->field_count; k++) {
        Field *f;
        i = (focus + k + d->field_count) % d->field_count;
        if (focus < 0) i = k - 1;
        f = &d->fields[i];
        if (f->disabled || f->kind == FK_HIDDEN || f->kind == FK_SELECT || f->kind == FK_FILE) continue;
        if (f->kind == FK_BUTTON && !js_page_active(d)) continue;
        for (j = 0; j < d->count; j++)
            if (d->items[j].link == FIELD_LINK + i && d->items[j].type != I_GROUP) break;
        if (j == d->count) continue;                    /* nascosto dalla pagina */
        focus = i;
        if (text_kind(f)) f->edited = 1;
        if (d->items[j].y < tab->top || d->items[j].y + d->items[j].h > tab->top + view_height)
            tab->top = d->items[j].y - view_height / 3;
        return 1;
    }
    return 0;
}

/* un tasto (Latin-1) scritto in fondo a un testo UTF-8 */
static void type_char(char *buf, int max, char c)
{
    int n = str_len(buf);
    char u[4];
    int k = utf8_put((u8)c, u);
    if (n + k < max) { memcpy(buf + n, u, k); buf[n + k] = 0; }
}
/* Backspace: via l'ultimo carattere intero */
static void back_char(char *buf)
{
    int n = str_len(buf);
    if (!n) return;
    n--;
    while (n > 0 && ((u8)buf[n] & 0xC0) == 0x80) n--;
    buf[n] = 0;
}

void web_key(int type, char c);
static void field_key(int type, char c)
{
    Field *f = &tab->doc.fields[focus];
    int n = str_len(f->value);
    if (type == EV_ESC) { focus = -1; return; }
    if (!text_kind(f)) {                                /* casella, scelta o pulsante: Spazio o Invio */
        if (type == EV_KEY && (c == ' ' || c == '\n')) { int i = focus; field_activate(i); if (focus < 0 && (f->kind != FK_SUBMIT || state == IDLE)) focus = i; }
        else if (type == EV_KEY && (u8)c > ' ') { focus = -1; web_key(type, c); }   /* si scrive: va nella barra */
        return;
    }
    if (type == EV_PASTE) {
        const char *clip = clipboard_text();
        if (clip) { append(f->value, clip, sizeof(f->value)); }
        return;
    }
    if (type != EV_KEY) return;
    if (c == '\n' && f->kind != FK_AREA) { focus = -1; submit(f->form, -1); return; }
    if (c == '\b') { back_char(f->value); return; }
    if (n < (int)sizeof(f->value) - 1 && ((u8)c >= ' ' || c == '\n')) type_char(f->value, sizeof(f->value), c);
}
static const char *const site[4][2] = {
    {"Wikipedia", "https://en.wikipedia.org/wiki/Main_Page"}, {"DuckDuckGo", "https://html.duckduckgo.com/html/"},
    {"GNU", "https://www.gnu.org/"}, {"Example", "https://example.com/"}};

/* Cio' che si scrive nella barra: indirizzo, ricerca, numero di link o b. */
void web_open(const char *text)
{
    int i, number = 0, digits = 1, dot = 0, space = 0;
    char url[URL_MAX];

    if (!*text) return;
    if (str_eq(text, "+")) { new_tab(); return; }
    if (str_eq(text, "-")) { close_tab(); return; }
    for (i = 0; text[i]; i++) {
        if (text[i] >= '0' && text[i] <= '9') number = number < 1000 ? number * 10 + text[i] - '0' : number;
        else digits = 0;
        if (text[i] == '.') dot = 1;
        if (text[i] == ' ') space = 1;
    }
    if (digits) {
        if (number < 1 || number > tab->doc.link_count) { tab->status = T("Link inesistente", "No such link"); return; }
        str_copy(url, tab->doc.links[number - 1], URL_MAX);
        unwrap(url);
    } else if (str_eq(text, "b")) {
        if (!tab->previous[0]) { tab->status = T("Non c'e' una pagina precedente", "There is no previous page"); return; }
        str_copy(url, tab->previous, URL_MAX);
    } else if (starts(text, "http://") || starts(text, "https://") || (dot && !space)) {
        static const char hex[] = "0123456789ABCDEF";
        int n = 0;
        for (i = 0; text[i] && n < URL_MAX - 4; i++) {      /* lettere non ASCII nell'indirizzo: in %XX */
            u8 c = (u8)text[i];
            if (c > ' ' && c < 0x7f) url[n++] = (char)c;
            else { url[n++] = '%'; url[n++] = hex[c >> 4]; url[n++] = hex[c & 15]; }
        }
        url[n] = 0;
    } else {                                            /* ricerca */
        static const char hex[] = "0123456789ABCDEF";
        int n;
        str_copy(url, "https://html.duckduckgo.com/html/?q=", URL_MAX);
        n = str_len(url);
        for (i = 0; text[i] && n < URL_MAX - 4; i++) {
            unsigned char c = (unsigned char)text[i];
            if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) url[n++] = (char)c;
            else if (c == ' ') url[n++] = '+';
            else { url[n++] = '%'; url[n++] = hex[c >> 4]; url[n++] = hex[c & 15]; }
        }
        url[n] = 0;
    }
    if (tab->current[0]) str_copy(tab->previous, tab->current, URL_MAX);
    redirects = 0;
    load(url);
}

void web_scroll(int n)
{
    int max = tab->doc.height - view_height + 20;
    tab->top += n * 26;
    if (tab->top > max) tab->top = max;
    if (tab->top < 0) tab->top = 0;
}

void web_key(int type, char c)
{
    if (focus >= 0 && focus < tab->doc.field_count && type != EV_F8 && type != EV_UP && type != EV_DOWN && type != EV_PGUP && type != EV_PGDN) {
        field_key(type, c);
        return;
    }
    if (type == EV_PASTE) {                             /* Ctrl+V nella barra */
        const char *clip = clipboard_text();
        int i;
        for (i = 0; clip && clip[i] && clip[i] != '\n' && bar_len < URL_MAX - 1; i++) bar[bar_len++] = clip[i];
        bar[bar_len] = 0;
        return;
    }
    if (type == EV_F8) select_tab((tab_now + 1) % tab_count);
    else if (type == EV_UP) web_scroll(-3);
    else if (type == EV_DOWN) web_scroll(3);
    else if (type == EV_PGUP) web_scroll(-(view_height / 26 - 2));
    else if (type == EV_PGDN) web_scroll(view_height / 26 - 2);
    else if (type != EV_KEY) return;
    else if (c == '\n') {
        web_open(bar);
        bar_len = 0;
        bar[0] = 0;
    } else if (c == '\b') {
        back_char(bar);
        bar_len = str_len(bar);
    } else if (bar_len < URL_MAX - 1) {
        type_char(bar, URL_MAX, c);
        bar_len = str_len(bar);
    }
}

/* l'elemento della pagina sotto il puntatore */
static int node_at_pointer(void)
{
    Doc *d = &tab->doc;
    int i, px = mouse_x - page_x0, py = mouse_y - page_y0 + tab->top;
    for (i = d->count - 1; i >= 0 && d->items; i--) {
        const Item *it = &d->items[i];
        if (it->type == I_GROUP || !it->node) continue;
        if (px >= it->x && px < it->x + it->w && py >= it->y && py < it->y + it->h) return it->node;
    }
    return 1;
}

void web_click(int code, int mx)
{
    (void)mx;
    if (code >= W_LINK + FIELD_LINK) { field_activate(code - W_LINK - FIELD_LINK); return; }
    if (code == W_PAGE || code >= W_LINK) {
        int prevented = js_page_active(&tab->doc) ? js_page_click(&tab->doc, node_at_pointer()) : 0;
        if (code == W_PAGE) return;
        if (prevented && code < W_LINK + FIELD_LINK) return;   /* lo script gestisce il link da se' */
    }
    if (code >= W_LINK + FIELD_LINK) { field_click(code - W_LINK - FIELD_LINK); return; }
    focus = -1;
    if (code == W_BAR) return;                          /* si torna a scrivere nella barra */
    if (code >= W_LINK) {
        char num[8];
        str_num(num, code - W_LINK, 1);
        web_open(num);
    } else if (code >= W_SITE) {
        if (tab->current[0]) str_copy(tab->previous, tab->current, URL_MAX);
        redirects = 0;
        load(site[code - W_SITE][1]);
    } else if (code == W_BACK) web_open("b");
    else if (code == W_RELOAD) {
        if (tab->current[0]) { char again[URL_MAX]; str_copy(again, tab->current, URL_MAX); redirects = 0; load(again); }
    } else if (code == W_NEW) new_tab();
    else if (code >= W_CLOSE) { select_tab(code - W_CLOSE); close_tab(); }
    else if (code >= W_TAB) select_tab(code - W_TAB);
}

static void draw_start(int x, int y, int w, int h)
{
    static const u32 tint[4] = {0x374151, 0xde5833, 0xa16207, 0x2563eb};
    int i, bx = x + w / 2 - 290, sx = x + w / 2 - 250;
    (void)h;
    gfx_icon(6, x + w / 2 - 28, y + 70, 0);
    ui_center(x, y + 136, w, "Tiglio Search", 0x1b1f24, F_HERO);
    gfx_shadow(bx, y + 204, 580, 52, 26, 14, 40);
    gfx_round(bx, y + 204, 580, 52, 26, 0xffffff, 255);
    gfx_glyph(G_SEARCH, bx + 22, y + 222, 0x6b7280);
    if (bar_len) {
        ui_fit(bx + 52, y + 219, bar, 0x1b1f24, F_BODY, 500);
        gfx_rect(bx + 53 + (ui_width(bar, F_BODY) > 500 ? 500 : ui_width(bar, F_BODY)), y + 221, 2, 18, 0x178a5e);
    } else ui_text(bx + 52, y + 219, T("Cerca sul web o scrivi un indirizzo", "Search the web or type an address"), 0x9ca3af, F_BODY);
    ui_center(x, y + 272, w, T("La ricerca usa DuckDuckGo", "Search uses DuckDuckGo"), 0x9ca3af, F_SMALL);
    for (i = 0; i < 4; i++) {
        int cx = sx + i * 132, cy = y + 310;
        char initial[2];
        initial[0] = site[i][0][0];
        initial[1] = 0;
        if (ui_hover(cx, cy, 108, 96)) gfx_round(cx, cy, 108, 96, 14, 0xf3f4f6, 255);
        gfx_round(cx + 30, cy + 10, 48, 48, 24, tint[i], 255);
        ui_center(cx + 30, cy + 20, 48, initial, 0xffffff, F_TITLE);
        ui_center(cx, cy + 68, 108, site[i][0], 0x374151, F_SMALL);
        ui_hit(cx, cy, 108, 96, W_SITE + i);
    }
}

/* Zona cliccabile di un link: le parole vicine della stessa riga si uniscono. */
static int hl, hx, hy, hw, hh;
static void link_flush(void)
{
    if (hl) ui_hit(hx, hy, hw, hh, W_LINK + hl);
    hl = 0;
}
static void link_add(int link, int x, int y, int w, int h)
{
    if (hl == link && hy == y && x <= hx + hw + 14) { hw = x + w - hx; if (h > hh) hh = h; return; }
    link_flush();
    hl = link; hx = x; hy = y; hw = w; hh = h;
}

static void draw_border(const Item *it, int x, int y)
{
    int w = it->w, h = it->h, r = it->radius, t = it->bw[0], rt = it->bw[1], b = it->bw[2], l = it->bw[3];
    u32 bg = it->color != NOCOLOR ? it->color : it->color3;
    if (it->color2 == NOCOLOR) {                            /* bordo trasparente: resta solo lo sfondo */
        if (it->color != NOCOLOR) gfx_round(x, y, w, h, r, it->color, 255);
        return;
    }
    if (r > 0 && (t || rt || b || l)) {
        int ir = r - (t > l ? t : l);
        gfx_round(x, y, w, h, r, it->color2, 255);
        gfx_round(x + l, y + t, w - l - rt, h - t - b, ir > 0 ? ir : 0, bg, 255);
        return;
    }
    if (it->color != NOCOLOR) gfx_round(x, y, w, h, r, it->color, 255);
    if (t) gfx_rect(x, y, w, t, it->color2);
    if (b) gfx_rect(x, y + h - b, w, b, it->color2);
    if (l) gfx_rect(x, y, l, h, it->color2);
    if (rt) gfx_rect(x + w - rt, y, rt, h, it->color2);
}

/* Valore di un campo sopra la sua casella: testo scritto, puntini della password, segno di spunta. */
static u8 field_drawn[MAX_FIELDS];
static void draw_field(Field *f, int fi, int x, int y, int w, int h, int left)
{
    field_drawn[fi] = 1;
    if (fi == focus && !text_kind(f)) {                 /* anello di selezione intorno a caselle e pulsanti */
        gfx_rect(x - 2, y - 2, w + 4, 2, 0x1a73e8); gfx_rect(x - 2, y + h, w + 4, 2, 0x1a73e8);
        gfx_rect(x - 2, y - 2, 2, h + 4, 0x1a73e8); gfx_rect(x + w, y - 2, 2, h + 4, 0x1a73e8);
    }
    if (f->kind == FK_CHECK || f->kind == FK_RADIO) {
        if (f->checked) gfx_round(x + 3, y + 3, w - 6, h - 6, f->kind == FK_RADIO ? (w - 6) / 2 : 2, 0x1a73e8, 255);
        return;
    }
    if (!text_kind(f) || (!f->edited && fi != focus)) return;
    {
        char shown[256];
        int i, n = 0, tx = x + left + 4, maxw = w - left - 10, lh = ui_height(F_BODY), ty = y + (h - lh) / 2, tw;
        const char *s;
        for (i = 0; f->value[i] && n < 255; i++) {
            if (f->kind == FK_PASSWORD) { if (((u8)f->value[i] & 0xC0) != 0x80) shown[n++] = '*'; }
            else shown[n++] = f->value[i] == '\n' ? ' ' : f->value[i];
        }
        while (n && ((u8)shown[n - 1] & 0xC0) == 0x80 && n == 255) n--;
        shown[n] = 0;
        s = shown;
        while (*s && ui_width(s, F_BODY) > maxw) { s++; while (((u8)*s & 0xC0) == 0x80) s++; }   /* si vede la fine di cio' che si scrive */
        gfx_rect(x + left + 1, y + 2, w - left * 2 - 2 > 0 ? w - left * 2 - 2 : 1, h - 4 > 0 ? h - 4 : 1, 0xffffff);
        ui_text(tx, ty, s, 0x1b1f24, F_BODY);
        tw = ui_width(s, F_BODY);
        if (fi == focus) {
            gfx_rect(tx + tw + 1, ty + 2, 2, lh - 4, 0x1a73e8);
            gfx_rect(x, y, w, 2, 0x1a73e8); gfx_rect(x, y + h - 2, w, 2, 0x1a73e8);
            gfx_rect(x, y, 2, h, 0x1a73e8); gfx_rect(x + w - 2, y, 2, h, 0x1a73e8);
        }
    }
}

static void draw_document(int x, int py, int w, int bottom)
{
    Doc *d = &tab->doc;
    int i, view = bottom - py;
    u32 back = d->page_bg;

    gfx_rect(x, py, w, view, back);
    page_x0 = x;
    page_y0 = py;
    if (js_page_active(d)) ui_hit(x, py, w, view, W_PAGE);       /* i clic arrivano agli script anche fuori dai link */
    view_height = view;
    view_h = view;
    view_width = w - 14;                        /* anche prima della prima pagina: si costruisce gia' alla misura giusta */
    if (!d->items) return;
    if (d->dom && d->layout_w != view_width) doc_layout(d, view_width);
    if (tab->top > d->height - view + 20) tab->top = d->height - view + 20;
    if (tab->top < 0) tab->top = 0;
    hl = 0;
    memset(field_drawn, 0, sizeof(field_drawn));
    for (i = 0; i < d->count; i++) {
        const Item *it = &d->items[i];
        int sy = py + it->y - tab->top, sx = x + it->x, fi = it->link >= FIELD_LINK ? it->link - FIELD_LINK : -1;
        Field *f = fi >= 0 && fi < d->field_count ? &d->fields[fi] : 0;
        if (it->type == I_GROUP) continue;
        if (sy > bottom || sy + it->h < py) continue;
        if (it->type == I_RECT) {
            draw_border(it, sx, sy);
            if (f) {
                link_flush();
                ui_hit(sx, sy, it->w, it->h, W_LINK + it->link);
                if (!field_drawn[fi]) draw_field(f, fi, sx, sy, it->w, it->h, it->bw[3]);
            }
        } else if (it->type == I_TEXT && f && text_kind(f) && (f->edited || fi == focus)) {
            if (!field_drawn[fi]) draw_field(f, fi, sx - 4, sy, it->w + 8, it->h, 0);       /* casella senza bordo */
            link_add(it->link, sx, sy, it->w, it->h);
        } else if (it->type == I_TEXT) {
            const char *s = d->text + it->text;
            ui_text(sx, sy, s, it->color, it->font);
            if (it->link) {
                int over = ui_hover(sx, sy, it->w, it->h);
                if ((it->flags & IF_UNDERLINE) || over) gfx_rect(sx, sy + it->h - 4, it->w, 1, it->color);
                link_add(it->link, sx, sy, it->w, it->h);
            } else if (it->flags & IF_UNDERLINE) gfx_rect(sx, sy + it->h - 4, it->w, 1, it->color);
        } else if (it->type == I_IMAGE) {
            Image *im = it->aux >= 0 ? &d->images[it->aux] : 0;
            if (im && im->pixels) gfx_image_scaled(sx, sy, it->w, it->h, im->pixels, im->w, im->h);
            else gfx_round(sx, sy, it->w, it->h, 6, 0xeceff1, 255);
            if (it->link) { link_flush(); ui_hit(sx, sy, it->w, it->h, W_LINK + it->link); }
        }
    }
    link_flush();
    if (d->height > view) {                                 /* barra di scorrimento */
        int track = view - 16, size = track * view / d->height;
        if (size < 30) size = 30;
        gfx_round(x + w - 10, py + 8 + (track - size) * tab->top / (d->height - view + 20 > 0 ? d->height - view + 20 : 1), 6, size, 3, 0x9aa1ab, 200);
    }
}

void web_draw(int x, int y, int w, int h)
{
    const char *message;
    int i, ax, aw, py, loading = state != IDLE && job != GET_FILE;

    /* schede nella barra del titolo */
    for (i = 0; i < tab_count; i++) {
        int tx = x + 12 + i * (TAB_W + 4), on = i == tab_now;
        Tab *t = &tabs[i];
        const char *name = t->doc.title[0] ? t->doc.title : t->current[0] ? t->current : T("Nuova scheda", "New tab");
        if (on) {
            gfx_round(tx, y + 7, TAB_W, 44, 10, 0xffffff, 255);
        } else if (ui_hover(tx, y + 7, TAB_W, 30)) gfx_round(tx, y + 7, TAB_W, 30, 10, 0xd7dade, 255);
        ui_fit(tx + 14, y + 12, name, on ? 0x1b1f24 : 0x4b5563, F_SMALL, TAB_W - 46);
        ui_hit(tx, y + 7, TAB_W, 33, W_TAB + i);
        gfx_glyph(G_CLOSE, tx + TAB_W - 24, y + 14, ui_hover(tx + TAB_W - 26, y + 12, 20, 20) ? 0xc53030 : 0x8a919c);
        ui_hit(tx + TAB_W - 26, y + 12, 20, 20, W_CLOSE + i);
    }
    if (tab_count < MAX_TABS) {
        int px = x + 16 + tab_count * (TAB_W + 4);
        if (ui_hover(px, y + 9, 28, 28)) gfx_round(px, y + 9, 28, 28, 14, 0xd7dade, 255);
        gfx_glyph(G_PLUS, px + 6, y + 15, 0x374151);
        ui_hit(px, y + 9, 28, 28, W_NEW);
    }

    /* barra degli strumenti */
    gfx_rect(x, y + 40, w, 48, 0xffffff);
    gfx_rect(x, y + 88, w, 1, 0xe5e7eb);
    for (i = 0; i < 2; i++) {
        int bx = x + 14 + i * 38, can = i ? tab->current[0] != 0 : tab->previous[0] != 0;
        if (can && ui_hover(bx, y + 47, 32, 32)) gfx_round(bx, y + 47, 32, 32, 16, 0xeef0f2, 255);
        gfx_glyph(i ? G_RELOAD : G_BACK, bx + 8, y + 55, can ? 0x374151 : 0xc4c9d0);
        ui_hit(bx, y + 47, 32, 32, i ? W_RELOAD : W_BACK);
    }
    ax = x + 96;
    aw = w - 116;
    gfx_round(ax, y + 46, aw, 34, 17, focus < 0 ? 0xf1f3f4 : 0xf8f9fa, 255);
    ui_hit(ax, y + 46, aw, 34, W_BAR);
    gfx_glyph(tab->current[0] && !bar_len && starts(tab->current, "https:") ? G_LOCK : G_SEARCH, ax + 14, y + 55,
              tab->current[0] && !bar_len && starts(tab->current, "https:") ? 0x178a5e : 0x6b7280);
    if (bar_len) {
        ui_fit(ax + 40, y + 53, bar, 0x1b1f24, F_BODY, aw - 60);
        if (ui_width(bar, F_BODY) < aw - 60) gfx_rect(ax + 41 + ui_width(bar, F_BODY), y + 54, 2, 18, 0x178a5e);
    } else
        ui_fit(ax + 40, y + 53, tab->current[0] ? tab->current : T("Cerca o scrivi un indirizzo", "Search or type an address"),
               tab->current[0] ? 0x374151 : 0x9ca3af, F_BODY, aw - 60);
    if (starts(tab->current, "http:") && !bar_len)
        ui_text(ax + aw - 100, y + 54, T("Non sicuro", "Not secure"), 0xc53030, F_SMALL);
    if (state != IDLE && job != GET_FILE) {             /* avanzamento vero: byte ricevuti / byte dichiarati */
        int pct = progress();
        if (pct >= 0) gfx_rect(x, y + 88, w * pct / 100, 3, 0x22b37d);
    }

    py = y + 90;
    gfx_clip(x, py, w, y + h - 8 - py);
    if (!tab->current[0]) draw_start(x, py, w, h - 90);
    else draw_document(x, py, w, y + h - 8);
    gfx_clip_off();
    message = state != IDLE && job != GET_IMAGE && job != GET_FILE ? net_status : tab->status;
    if (message == net_status && state == TRANSFER) {     /* "Scarico... 123 KB" */
        static char shown[64];
        str_copy(shown, net_status, 40);
        append(shown, " ", 64);
        str_num(shown + str_len(shown), web_fetch_bytes() / 1024, 1);
        append(shown, " KB", 64);
        message = shown;
    }
    if (message && *message) {                          /* messaggio in basso */
        int tw = ui_width(message, F_SMALL) + 28;
        gfx_round(x + 14, y + h - 40, tw, 28, 14, 0x1b1f24, 230);
        ui_text(x + 28, y + h - 36, message, 0xffffff, F_SMALL);
    }
}
