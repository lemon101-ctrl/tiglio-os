/* Browser di Tiglio: TCP, HTTP/1.0, HTTPS e pagine HTML mostrate come testo,
   titoli e collegamenti. Niente CSS, JavaScript o immagini.
   La ricerca usa DuckDuckGo, che vede cio' che cerchi.
   SPDX-License-Identifier: MIT */
#include "tiglio.h"

#define PAGE_MAX   (768 * 1024)
#define MAX_LINES  3000
#define MAX_LINKS  250
#define URL_MAX    256
#define WINDOW     16384
#define MSS_OUT    1400

#define MAX_TABS   4
#define TAB_W      150

static char page[PAGE_MAX + 1];
static int page_len;

typedef struct {
    char lines[MAX_LINES][WEB_COLS + 1];
    int line_count, column, top;
    char links[MAX_LINKS][URL_MAX];
    int link_count;
    /* per ogni carattere: numero del link (0 = testo) e se sta in un titolo */
    u8 link_at[MAX_LINES][WEB_COLS], title_at[MAX_LINES];
    char current[URL_MAX], previous[URL_MAX];
    const char *status;
} Tab;
static Tab tabs[MAX_TABS];
static Tab *tab = tabs;
static int tab_count = 1, tab_now;
static int open_link, open_title;

/* il resto del file lavora sulla scheda in uso */
#define lines      (tab->lines)
#define line_count (tab->line_count)
#define column     (tab->column)
#define top        (tab->top)
#define links      (tab->links)
#define link_count (tab->link_count)
#define link_at    (tab->link_at)
#define title_at   (tab->title_at)
#define current    (tab->current)
#define previous   (tab->previous)
#define status     (tab->status)

static char host[96], path[URL_MAX];
static char bar[URL_MAX];
static int bar_len, redirects;

enum { IDLE, RESOLVE, CONNECT, TRANSFER };
static int state;
static u32 peer, snd_seq, rcv_next;
static u16 port = 40000;
static u64 last_activity, retry_at;
static char request[640];
static int request_len, request_done;
static int secure;                  /* la pagina corrente e' HTTPS */
static u16 remote = 80;
/* byte da spedire: restano qui finche' il server non li conferma */
static char out[6144];
static int out_len, out_acked, out_sent;
static u32 out_base;
static char tls_message[64];

/* ---------- testo della pagina ---------- */

static void new_line(void)
{
    if (line_count < MAX_LINES - 1) line_count++;
    column = 0;
    lines[line_count][0] = 0;
}

static void put_char(char c)
{
    if (column == WEB_COLS) new_line();
    if (c == ' ' && !column) return;
    link_at[line_count][column] = (u8)open_link;
    title_at[line_count] = (u8)open_title;
    lines[line_count][column++] = c;
    lines[line_count][column] = 0;
}

static void put_text(const char *s) { while (*s) put_char(*s++); }

static void break_line(void) { if (column) new_line(); }

static void clear_page(void)
{
    line_count = column = top = link_count = open_link = open_title = 0;
    memset(link_at, 0, sizeof(link_at));
    memset(title_at, 0, sizeof(title_at));
    lines[0][0] = 0;
}

static char lower(char c) { return c >= 'A' && c <= 'Z' ? (char)(c + 32) : c; }

static int starts(const char *s, const char *prefix)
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

/* Trasforma un href, anche relativo, in un indirizzo completo. */
static void absolute(char *to, const char *href)
{
    int i, slash = 0;
    to[0] = 0;
    if (starts(href, "http://") || starts(href, "https://")) { str_copy(to, href, URL_MAX); return; }
    if (href[0] == '/' && href[1] == '/') { str_copy(to, secure ? "https:" : "http:", URL_MAX); append(to, href, URL_MAX); return; }
    str_copy(to, secure ? "https://" : "http://", URL_MAX);
    append(to, host, URL_MAX);
    if (href[0] == '/') { append(to, href, URL_MAX); return; }
    for (i = 0; path[i] && path[i] != '?'; i++)
        if (path[i] == '/') slash = i;
    for (i = 0; i <= slash; i++) {
        char c[2];
        c[0] = path[i]; c[1] = 0;
        append(to, c, URL_MAX);
    }
    if (href[0] == '?') {                           /* stessa pagina, altra ricerca */
        str_copy(to, secure ? "https://" : "http://", URL_MAX);
        append(to, host, URL_MAX);
        for (i = 0; path[i] && path[i] != '?'; i++) ;
        {
            int n = str_len(out), j;
            for (j = 0; j < i && n < URL_MAX - 1; j++) to[n++] = path[j];
            to[n] = 0;
        }
    }
    append(to, href, URL_MAX);
}

/* Legge un'entita' o un carattere UTF-8 e ritorna un carattere ASCII. */
static char decode(const char **p)
{
    const unsigned char *s = (const unsigned char *)*p;
    static const struct { const char *name; char value; } entity[] = {
        {"&amp;", '&'}, {"&lt;", '<'}, {"&gt;", '>'}, {"&quot;", '"'}, {"&nbsp;", ' '},
        {"&apos;", '\''}, {"&agrave;", 'a'}, {"&egrave;", 'e'}, {"&igrave;", 'i'},
        {"&ograve;", 'o'}, {"&ugrave;", 'u'}
    };
    int i;
    if (*s == '&') {
        for (i = 0; i < 11; i++)
            if (starts(*p, entity[i].name)) { *p += str_len(entity[i].name); return entity[i].value; }
        if (s[1] == '#' && (s[2] == 'x' || s[2] == 'X')) {      /* esadecimale */
            int n = 0, j = 3, d;
            while (j < 9) {
                d = s[j] >= '0' && s[j] <= '9' ? s[j] - '0' : (s[j] | 32) >= 'a' && (s[j] | 32) <= 'f' ? (s[j] | 32) - 'a' + 10 : -1;
                if (d < 0) break;
                n = n * 16 + d;
                j++;
            }
            if (s[j] == ';') { *p += j + 1; return n >= 32 && n < 127 ? (char)n : '?'; }
        }
        if (s[1] == '#') {
            int n = 0, j = 2;
            while (s[j] >= '0' && s[j] <= '9' && j < 9) n = n * 10 + s[j++] - '0';
            if (s[j] == ';') {
                *p += j + 1;
                return n >= 32 && n < 127 ? (char)n : n == 8217 || n == 8216 ? '\'' : '?';
            }
        }
    }
    if (*s < 128) { (*p)++; return (char)*s; }
    (*p)++;
    if (*s == 0xC3 && s[1]) {                       /* lettere accentate */
        unsigned char c = (unsigned char)(s[1] | 0x20);
        (*p)++;
        if (c >= 0xA0 && c <= 0xA5) return 'a';
        if (c >= 0xA8 && c <= 0xAB) return 'e';
        if (c >= 0xAC && c <= 0xAF) return 'i';
        if (c >= 0xB2 && c <= 0xB6) return 'o';
        if (c >= 0xB9 && c <= 0xBC) return 'u';
        return '?';
    }
    if (*s == 0xE2 && s[1] == 0x80 && s[2]) {       /* virgolette e trattini */
        unsigned char c = s[2];
        *p += 2;
        return c == 0x98 || c == 0x99 ? '\'' : c == 0x9C || c == 0x9D ? '"' : '-';
    }
    while ((**p & 0xC0) == 0x80) (*p)++;
    return '?';
}

static int tag_is(const char *tag, const char *name)
{
    int n = str_len(name);
    char c;
    if (!starts(tag, name)) return 0;
    c = tag[n];
    return c == ' ' || c == '>' || c == '/' || c == '\n' || c == '\r' || c == 0;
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

static void render_html(const char *p)
{
    int skip = 0, pending = 0;              /* pending: numero del link aperto */
    while (*p) {
        if (*p == '<') {
            const char *tag = p + 1, *end = p + 1;
            int closing = *tag == '/';
            if (starts(tag, "!--")) {
                while (*end && !(end[0] == '-' && end[1] == '-' && end[2] == '>')) end++;
                p = *end ? end + 3 : end;
                continue;
            }
            while (*end && *end != '>') end++;
            if (closing) tag++;
            if (tag_is(tag, "script") || tag_is(tag, "style") || tag_is(tag, "svg") || tag_is(tag, "select")) skip = !closing;
            else if (!skip) {
                if (tag_is(tag, "br") || tag_is(tag, "p") || tag_is(tag, "div") || tag_is(tag, "li") ||
                    tag_is(tag, "tr") || tag_is(tag, "h1") || tag_is(tag, "h2") || tag_is(tag, "h3") ||
                    tag_is(tag, "title") || tag_is(tag, "ul") || tag_is(tag, "hr")) {
                    break_line();
                    if (!closing && tag_is(tag, "li")) put_text("- ");
                    if (tag_is(tag, "h1") || tag_is(tag, "h2") || tag_is(tag, "h3"))
                        open_title = !closing;
                }
                if (closing && (tag_is(tag, "td") || tag_is(tag, "th"))) put_char(' ');
                if (!closing && tag_is(tag, "a") && link_count < MAX_LINKS) {
                    const char *a = tag + 1;
                    while (a < end && !starts(a, "href=")) a++;
                    if (a < end) {
                        char href[URL_MAX];
                        int n = 0;
                        char quote = 0;
                        a += 5;
                        if (*a == '"' || *a == '\'') quote = *a++;
                        while (a < end && n < URL_MAX - 1 && (quote ? *a != quote : *a != ' ')) {
                            if (starts(a, "&amp;")) { href[n++] = '&'; a += 5; }
                            else href[n++] = *a++;
                        }
                        href[n] = 0;
                        if (n && href[0] != '#' && !starts(href, "javascript:") && !starts(href, "mailto:")) {
                            absolute(links[link_count], href);
                            unwrap(links[link_count]);
                            pending = ++link_count;
                            open_link = pending;
                        }
                    }
                }
                if (closing && tag_is(tag, "a") && pending) {
                    char num[8];
                    open_link = 0;
                    put_char('[');
                    str_num(num, pending, 1);
                    put_text(num);
                    put_char(']');
                    pending = 0;
                }
            }
            p = *end ? end + 1 : end;
        } else {
            char c = decode(&p);
            if (skip) continue;
            if (c == '\n' || c == '\r' || c == '\t') c = ' ';
            if (c == ' ' && column && lines[line_count][column - 1] == ' ') continue;
            put_char(c);
        }
    }
}

/* ---------- HTTP ---------- */

static void load(const char *url);

static void fail(const char *why) { status = why; state = IDLE; }

static void finish(void)
{
    char *body, *p;
    int code = 0, i;
    state = IDLE;
    page[page_len] = 0;
    if (page_len < 12 || !starts(page, "http/")) { status = T("Risposta non valida", "Invalid answer"); return; }
    for (p = page; *p && *p != ' '; p++) ;
    for (i = 1; i <= 3 && p[i] >= '0' && p[i] <= '9'; i++) code = code * 10 + p[i] - '0';
    for (body = page; *body; body++)
        if (body[0] == '\r' && body[1] == '\n' && body[2] == '\r' && body[3] == '\n') break;
    if (!*body) { status = T("Risposta incompleta", "Incomplete answer"); return; }
    body[2] = 0;
    body += 4;
    if (code >= 300 && code < 400) {
        for (p = page; *p; p++)
            if (p[0] == '\n' && starts(p + 1, "location:")) {
                char target[URL_MAX], href[URL_MAX];
                int n = 0;
                for (p += 10; *p == ' '; p++) ;
                while (*p && *p != '\r' && *p != '\n' && n < URL_MAX - 1) href[n++] = *p++;
                href[n] = 0;
                absolute(target, href);
                if (++redirects <= 5) load(target);
                else status = T("Troppi reindirizzamenti", "Too many redirects");
                return;
            }
    }
    clear_page();
    render_html(body);
    status = code != 200 ? T("Il sito ha risposto con un errore", "The site answered with an error")
           : secure ? T("HTTPS, certificato valido. Clic o numero apre, b torna", "HTTPS, valid certificate. Click or number opens, b back")
                    : T("Connessione NON cifrata. Clic o numero apre, b torna", "Connection NOT encrypted. Click or number opens, b back");
}

/* ---------- TCP (una connessione alla volta) ---------- */

static void put16(u8 *p, u16 v) { p[0] = (u8)(v >> 8); p[1] = (u8)v; }
static void put32(u8 *p, u32 v) { put16(p, (u16)(v >> 16)); put16(p + 2, (u16)v); }
static u16 get16(const u8 *p) { return (u16)((p[0] << 8) | p[1]); }
static u32 get32(const u8 *p) { return ((u32)get16(p) << 16) | get16(p + 2); }

static u16 tcp_checksum(u32 src, u32 dst, const u8 *p, int n)
{
    u32 sum = (src >> 16) + (src & 0xFFFF) + (dst >> 16) + (dst & 0xFFFF) + 6 + n;
    for (; n > 1; n -= 2, p += 2) sum += get16(p);
    if (n) sum += (u32)p[0] << 8;
    while (sum >> 16) sum = (sum & 0xFFFF) + (sum >> 16);
    return (u16)~sum;
}

static void segment(u8 flags, u32 seq, const char *data, int len)
{
    static u8 s[24 + MSS_OUT];
    int head = flags & 2 ? 24 : 20;
    memset(s, 0, head);
    put16(s, port);
    put16(s + 2, remote);
    put32(s + 4, seq);
    put32(s + 8, flags & 0x10 ? rcv_next : 0);
    s[12] = (u8)((head / 4) << 4);
    s[13] = flags;
    put16(s + 14, WINDOW);
    if (flags & 2) { s[20] = 2; s[21] = 4; put16(s + 22, 1460); }   /* MSS */
    if (len) memcpy(s + head, data, len);
    put16(s + 16, tcp_checksum(net_ip(), peer, s, head + len));
    net_send_tcp(peer, s, head + len);
}

/* Mette in coda cio' che ci sta e ritorna quanti byte ha preso. */
static int queue(const void *data, int n)
{
    if (out_acked == out_len) {
        out_base += out_len;
        out_len = out_acked = out_sent = 0;
    }
    if (n > (int)sizeof(out) - out_len) n = (int)sizeof(out) - out_len;
    memcpy(out + out_len, data, n);
    out_len += n;
    return n;
}

static void send_queued(void)
{
    while (out_sent < out_len) {
        int n = out_len - out_sent < MSS_OUT ? out_len - out_sent : MSS_OUT;
        segment(0x18, out_base + out_sent, out + out_sent, n);
        out_sent += n;
        retry_at = ticks + 100;
    }
}

static void add_to_page(const void *data, int n)
{
    if (n > PAGE_MAX - page_len) n = PAGE_MAX - page_len;
    memcpy(page + page_len, data, n);
    page_len += n;
}

/* Fa avanzare la cifratura con i byte appena arrivati (anche nessuno). */
static void tls_pump(const u8 *in, int n)
{
    for (;;) {
        int s = tls_state(), len;
        u8 *buf;
        if (s & TLS_FROM_APP) {
            buf = tls_buffer(TLS_FROM_APP, &len);
            add_to_page(buf, len);
            tls_done(TLS_FROM_APP, len);
        } else if (s & TLS_CLOSED) {
            return;
        } else if ((s & TLS_TO_NET) && (buf = tls_buffer(TLS_TO_NET, &len), (len = queue(buf, len)) > 0)) {
            tls_done(TLS_TO_NET, len);
        } else if ((s & TLS_TO_APP) && request_done < request_len) {
            buf = tls_buffer(TLS_TO_APP, &len);
            if (len > request_len - request_done) len = request_len - request_done;
            memcpy(buf, request + request_done, len);
            tls_done(TLS_TO_APP, len);
            request_done += len;
            if (request_done == request_len) tls_flush();
        } else if ((s & TLS_FROM_NET) && n) {
            buf = tls_buffer(TLS_FROM_NET, &len);
            if (len > n) len = n;
            memcpy(buf, in, len);
            tls_done(TLS_FROM_NET, len);
            in += len;
            n -= len;
        } else {
            return;
        }
    }
}

/* La connessione e' finita: mostra la pagina oppure spiega perche' no. */
static void closed(void)
{
    int error = secure ? tls_error() : 0;
    if (page_len) { finish(); return; }
    if (error) {
        char num[8];
        str_copy(tls_message, error == 54 || error == 56 || error == 62
                 ? T("Certificato non valido: pagina non aperta, errore ", "Bad certificate: page not opened, error ")
                 : T("HTTPS non riuscito, errore ", "HTTPS failed, error "), sizeof(tls_message) - 8);
        str_num(num, error, 1);
        append(tls_message, num, sizeof(tls_message));
        fail(tls_message);
    } else fail(T("Il sito ha chiuso senza rispondere", "The site closed without answering"));
}

void web_receive(u32 from, const u8 *p, int len)
{
    int head, size;
    u32 seq, confirmed;
    u8 flags;
    if (state < CONNECT || from != peer || len < 20) return;
    if (get16(p) != remote || get16(p + 2) != port) return;
    head = (p[12] >> 4) * 4;
    if (head < 20 || head > len || tcp_checksum(from, net_ip(), p, len)) return;
    seq = get32(p + 4);
    flags = p[13];
    size = len - head;
    if (flags & 4) {
        if (page_len) finish(); else fail(T("Connessione rifiutata", "Connection refused"));
        return;
    }
    if (state == CONNECT) {
        if ((flags & 0x12) != 0x12 || get32(p + 8) != snd_seq + 1) return;
        snd_seq++;
        rcv_next = seq + 1;
        out_base = snd_seq;
        out_len = out_acked = out_sent = 0;
        state = TRANSFER;
        status = T("Scarico la pagina...", "Downloading...");
        last_activity = ticks;
        retry_at = ticks + 100;
        if (secure) tls_pump(0, 0);
        else queue(request, request_len);
        send_queued();
        return;
    }
    confirmed = get32(p + 8) - out_base;
    if ((flags & 0x10) && confirmed <= (u32)out_len && (int)confirmed > out_acked) out_acked = (int)confirmed;
    if (seq != rcv_next) { segment(0x10, out_base + out_sent, 0, 0); return; }
    if (size) {
        rcv_next += size;
        last_activity = ticks;
        if (secure) tls_pump(p + head, size);
        else add_to_page(p + head, size);
        send_queued();
    }
    if (flags & 1) rcv_next++;
    if (size || (flags & 1)) segment(0x10, out_base + out_sent, 0, 0);
    if ((flags & 1) || page_len == PAGE_MAX || (secure && (tls_state() & TLS_CLOSED))) {
        segment(0x11, out_base + out_sent, 0, 0);
        closed();
    }
}

static void connect_to(u32 ip)
{
    peer = ip;
    port = (u16)(40000 + (ticks % 20000));
    snd_seq = (u32)ticks * 64007u + 1;
    page_len = request_done = 0;
    if (secure && !tls_start(host)) {
        fail(T("HTTPS non disponibile su questo processore", "HTTPS not available on this processor"));
        return;
    }
    state = CONNECT;
    status = T("Mi collego...", "Connecting...");
    last_activity = ticks;
    retry_at = ticks;
}

static void load(const char *url)
{
    const char *p = url;
    int n = 0;
    u32 ip;
    secure = 1;                                 /* senza schema si usa HTTPS */
    if (starts(p, "https://")) p += 8;
    else if (starts(p, "http://")) { p += 7; secure = 0; }
    remote = secure ? 443 : 80;
    while (*p && *p != '/' && *p != '?' && n < (int)sizeof(host) - 1) host[n++] = *p++;
    host[n] = 0;
    str_copy(path, *p == '/' ? p : "/", URL_MAX);
    if (*p == '?') append(path, p, URL_MAX);
    str_copy(current, secure ? "https://" : "http://", URL_MAX);
    append(current, host, URL_MAX);
    append(current, path, URL_MAX);

    request[0] = 0;
    append(request, "GET ", sizeof(request));
    append(request, path, sizeof(request));
    append(request, " HTTP/1.0\r\nHost: ", sizeof(request));
    append(request, host, sizeof(request));
    append(request, "\r\nUser-Agent: TiglioOS\r\nAccept: text/html,*/*\r\nConnection: close\r\n\r\n", sizeof(request));
    request_len = str_len(request);
    clear_page();                       /* mai il testo vecchio sotto un indirizzo nuovo */

    if (!net_ip()) { fail(T("La rete non e' pronta", "The network is not ready")); return; }
    if (net_parse_ip(host, &ip)) connect_to(ip);
    else {
        state = RESOLVE;
        status = T("Cerco il sito...", "Looking up the site...");
        last_activity = ticks;
        net_dns_start(host);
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
        if (ticks - last_activity > 1000) {             /* 10 secondi di silenzio */
            if (page_len) finish(); else fail(T("Il sito non risponde", "The site does not answer"));
        } else if (ticks >= retry_at) {
            retry_at = ticks + (state == CONNECT ? 50 : 100);
            if (state == CONNECT) segment(0x02, snd_seq, 0, 0);
            else if (out_acked < out_sent) { out_sent = out_acked; send_queued(); }
        }
    }
}

/* ---------- interfaccia ---------- */

static void select_tab(int i)
{
    if (i == tab_now) return;
    if (state != IDLE) fail(T("Caricamento interrotto", "Loading stopped"));
    tab_now = i;
    tab = &tabs[i];
}

static void new_tab(void)
{
    if (tab_count == MAX_TABS) { status = T("Massimo 4 schede", "4 tabs at most"); return; }
    select_tab(tab_count++);
    memset(tab, 0, sizeof(*tab));
}

static void close_tab(void)
{
    int i;
    if (state != IDLE) state = IDLE;
    if (tab_count == 1) { memset(tab, 0, sizeof(*tab)); return; }
    for (i = tab_now; i < tab_count - 1; i++) memcpy(&tabs[i], &tabs[i + 1], sizeof(Tab));
    tab_count--;
    if (tab_now == tab_count) tab_now--;
    tab = &tabs[tab_now];
}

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
        if (number < 1 || number > link_count) { status = T("Link inesistente", "No such link"); return; }
        str_copy(url, links[number - 1], URL_MAX);
    } else if (str_eq(text, "b")) {
        if (!previous[0]) { status = T("Non c'e' una pagina precedente", "There is no previous page"); return; }
        str_copy(url, previous, URL_MAX);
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
    if (current[0]) str_copy(previous, current, URL_MAX);
    redirects = 0;
    load(url);
}

void web_key(int type, char c)
{
    if (type == EV_F8) select_tab((tab_now + 1) % tab_count);
    else if (type == EV_UP) top = top > WEB_ROWS - 4 ? top - (WEB_ROWS - 4) : 0;
    else if (type == EV_DOWN) { if (top + WEB_ROWS <= line_count) top += WEB_ROWS - 4; }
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

/* Clic a (px, py) rispetto al contenuto della finestra. */
void web_click(int px, int py)
{
    int col, row;
    char num[8];
    if (py < 22) {                                      /* linguette */
        int i = (px - 8) / TAB_W;
        if (px < 8) return;
        if (i < tab_count) select_tab(i);
        else if (px < 8 + tab_count * TAB_W + 30) new_tab();
        return;
    }
    py -= 22;
    col = (px - 12) / 12;
    row = top + (py - 50) / 18;
    if (px < 12 || py < 50 || col >= WEB_COLS || row > line_count) return;
    if (col >= str_len(lines[row]) || !link_at[row][col]) return;
    str_num(num, link_at[row][col], 1);
    web_open(num);
}

void web_draw(int x, int y)
{
    int i;
    const char *shown = bar_len > WEB_COLS - 2 ? bar + bar_len - (WEB_COLS - 2) : bar;
    for (i = 0; i < tab_count; i++) {
        char name[20];
        const char *title;
        Tab *in_use = tab;
        tab = &tabs[i];                 /* "lines" si riferisce alla scheda in uso */
        title = lines[0][0] ? lines[0] : T("Nuova scheda", "New tab");
        tab = in_use;
        str_copy(name, title, sizeof(name));
        gfx_rect(x + 8 + i * TAB_W, y + 3, TAB_W - 4, 19, i == tab_now ? 0xffffff : 0xcfd8d2);
        gfx_text(x + 14 + i * TAB_W, y + 9, name, 0x20242b, 1);
    }
    if (tab_count < MAX_TABS) gfx_text(x + 14 + tab_count * TAB_W, y + 6, "+", 0x2f6f48, 2);
    y += 22;
    gfx_rect(x + 8, y + 6, WEB_COLS * 12 + 8, 24, 0xffffff);
    if (bar_len) {
        gfx_text(x + 12, y + 11, shown, 0x20242b, 2);
        gfx_rect(x + 12 + str_len(shown) * 12, y + 11, 2, 14, 0x20242b);
    } else gfx_text(x + 12, y + 11, current[0] ? current + (str_len(current) > WEB_COLS ? str_len(current) - WEB_COLS : 0)
                                               : T("indirizzo o ricerca", "address or search"), 0x6b7a72, 2);
    gfx_text(x + 12, y + 36, status && *status ? status : T("Indirizzo o ricerca, poi Invio. La ricerca usa DuckDuckGo.",
             "Address or search, then Enter. Search uses DuckDuckGo."), 0x2f6f48, 1);
    for (i = 0; i < WEB_ROWS && top + i <= line_count; i++) {
        int row = top + i, j, ly = y + 50 + i * 18;
        if (title_at[row] && lines[row][0]) gfx_rect(x + 8, ly - 2, WEB_COLS * 12 + 8, 18, 0xdcefe2);
        for (j = 0; lines[row][j]; j++) {
            int link = link_at[row][j];
            gfx_char(x + 12 + j * 12, ly, lines[row][j],
                     link ? 0x1d5fd0 : title_at[row] ? 0x1d5c3a : 0x20242b, 2);
            if (link) gfx_rect(x + 12 + j * 12, ly + 15, 12, 1, 0x1d5fd0);
        }
    }
}
