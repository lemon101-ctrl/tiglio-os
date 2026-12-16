/* Browser di Tiglio: HTTP e HTTPS, schede, pagine con stile di base e
   immagini, scaricamenti per lo Store. La ricerca usa DuckDuckGo.
   SPDX-License-Identifier: MIT */
#include "page.h"

#define PAGE_MAX   (768 * 1024)
#define WINDOW     16384
#define MSS_OUT    1400
#define MAX_TABS   4
#define TAB_W      210
#define MAX_SHEETS 24

static char page[PAGE_MAX + 1];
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
enum { GET_PAGE, GET_SHEET, GET_IMAGE, GET_FILE };
static int job, image_job;
static FetchDone file_done;
static Tab *job_tab;
static char *html;                          /* la pagina, in attesa dei fogli di stile */
static char sheets[MAX_SHEETS][URL_MAX];
static int sheet_count, sheet_next;
static const char *net_status;

static char host[96], path[URL_MAX], request_url[URL_MAX];
static char bar[URL_MAX];
static int bar_len, redirects;

enum { IDLE, RESOLVE, CONNECT, TRANSFER };
static int state;
static u32 peer, snd_seq, rcv_next;
static u16 port = 40000;
static u64 last_activity, retry_at;
static char request[1100];
static int request_len, request_done;
static int secure;
static u16 remote = 80;
static char out[6144];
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
static void finish(void);

static void fail(const char *why)
{
    int was = job;
    state = IDLE;
    job = GET_PAGE;
    if (was == GET_FILE) { if (file_done) file_done(0, 0, 0); return; }
    if (was == GET_IMAGE) return;               /* si passa alla prossima */
    if (was == GET_SHEET) { job = GET_SHEET; finish(); return; }
    job_tab->status = why;
}

#define status net_status
#include "http.inc"
#undef status

static void show_page(void)
{
    Doc *d = &job_tab->doc;
    doc_clear(d);
    doc_build(d, html, job_tab->current, view_width);
    job_tab->top = 0;
    kfree(html);
    html = 0;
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

static void next_sheet(void)
{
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
    body[2] = 0;
    body += 4;
    n = page_len - (int)(body - page);
    {                                           /* alcuni server mandano a pezzi anche a HTTP/1.0 */
        char te[32];
        if (header_get("transfer-encoding", te, sizeof(te)) && starts(te, "chunked")) n = dechunk(body, n);
    }

    if (code >= 300 && code < 400) {
        for (p = page; *p; p++)
            if (p[0] == '\n' && starts(p + 1, "location:")) {
                char target[URL_MAX], href[URL_MAX];
                int k = 0;
                for (p += 10; *p == ' '; p++) ;
                while (*p && *p != '\r' && *p != '\n' && k < URL_MAX - 1) href[k++] = *p++;
                href[k] = 0;
                url_absolute(target, request_url, href);
                if (++redirects <= 5) {
                    if (was == GET_PAGE) str_copy(job_tab->current, target, URL_MAX);
                    request_url_load(target);
                } else fail(T("Troppi reindirizzamenti", "Too many redirects"));
                return;
            }
    }

    job = GET_PAGE;
    if (was == GET_FILE) {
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
        next_sheet();
    }
}

static void request_url_load(const char *url)
{
    const char *p = url;
    int n = 0;
    u32 ip;
    str_copy(request_url, url, URL_MAX);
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
    str_copy(path, *p == '/' ? p : "/", URL_MAX);
    if (*p == '?') append(path, p, URL_MAX);
    for (n = 0; path[n]; n++) if (path[n] == '#') path[n] = 0;

    request[0] = 0;
    append(request, "GET ", sizeof(request));
    append(request, path, sizeof(request));
    append(request, " HTTP/1.0\r\nHost: ", sizeof(request));
    append(request, host, sizeof(request));
    append(request, "\r\nUser-Agent: TiglioOS/0.12 (hobby OS)\r\nAccept: text/html,image/png,image/jpeg,*/*\r\nConnection: close\r\n\r\n", sizeof(request));
    request_len = str_len(request);
    page_len = 0;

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

static void load(const char *url)
{
    cancel();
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
    } else next_image();
}

int web_loading(void) { return state != IDLE; }

/* ---------- schede e navigazione ---------- */

static void select_tab(int i)
{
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

enum { W_TAB = 20, W_CLOSE = 30, W_NEW = 40, W_BACK, W_RELOAD, W_SITE = 50, W_LINK = 100 };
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
        str_copy(url, text, URL_MAX);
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
        if (bar_len) bar[--bar_len] = 0;
    } else if (bar_len < URL_MAX - 1) {
        bar[bar_len++] = c;
        bar[bar_len] = 0;
    }
}

void web_click(int code, int mx)
{
    (void)mx;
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

static void draw_document(int x, int py, int w, int bottom)
{
    Doc *d = &tab->doc;
    int i, view = bottom - py;
    u32 back = d->page_bg;

    gfx_rect(x, py, w, view, back);
    view_height = view;
    view_h = view;
    view_width = w - 14;                        /* anche prima della prima pagina: si costruisce gia' alla misura giusta */
    if (!d->items) return;
    if (d->dom && d->layout_w != view_width) doc_layout(d, view_width);
    if (tab->top > d->height - view + 20) tab->top = d->height - view + 20;
    if (tab->top < 0) tab->top = 0;
    hl = 0;
    for (i = 0; i < d->count; i++) {
        const Item *it = &d->items[i];
        int sy = py + it->y - tab->top, sx = x + it->x;
        if (it->type == I_GROUP) continue;
        if (sy > bottom || sy + it->h < py) continue;
        if (it->type == I_RECT) draw_border(it, sx, sy);
        else if (it->type == I_TEXT) {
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
    gfx_round(ax, y + 46, aw, 34, 17, 0xf1f3f4, 255);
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
