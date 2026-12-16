/* WebSocket del browser (RFC 6455): ogni socket ha la sua connessione TCP, anche cifrata,
   accanto a quella con cui il browser scarica le pagine. Gli eventi vanno a js.c.
   SPDX-License-Identifier: MIT */
#include "tiglio.h"
#include "page.h"

#define WS_MAX     6
#define OUT_SIZE   65536            /* byte TCP spediti e non ancora confermati */
#define MSS        1400
#define WINDOW     32768
#define MSG_MAX    (4 * 1024 * 1024)  /* messaggio piu' grande accettato */
#define TX_MAX     (8 * 1024 * 1024)  /* dati in attesa di partire */

enum { W_FREE, W_RESOLVE, W_CONNECT, W_HANDSHAKE, W_OPEN, W_CLOSING, W_DONE };

typedef struct { u8 *p; int len, cap; } Buf;

typedef struct {
    int state, id, secure;
    char host[128], resource[URL_MAX], key[32], protos[256], origin[160];
    u16 port, lport;
    u32 peer, snd_seq, rcv_next, out_base;
    u8 *out;
    int out_len, out_acked, out_sent;
    Buf tx, in, msg;                /* in chiaro: da mandare, ricevuti, messaggio a pezzi */
    int msg_op, close_sent, fin_sent;
    void *tls;
    u64 last, retry, deadline;
} Ws;

static Ws socks[WS_MAX];
static u16 next_port = 31000;

/* ---------- piccoli aiuti ---------- */
static void put16(u8 *p, u16 v) { p[0] = (u8)(v >> 8); p[1] = (u8)v; }
static void put32(u8 *p, u32 v) { put16(p, (u16)(v >> 16)); put16(p + 2, (u16)v); }
static u16 get16(const u8 *p) { return (u16)((p[0] << 8) | p[1]); }
static u32 get32(const u8 *p) { return ((u32)get16(p) << 16) | get16(p + 2); }
static char lc(char c) { return c >= 'A' && c <= 'Z' ? (char)(c + 32) : c; }
static int starts_ci(const char *s, const char *p) { while (*p) if (lc(*s++) != lc(*p++)) return 0; return 1; }

static int buf_add(Buf *b, const void *data, int n, int limit)
{
    if (n <= 0) return 1;
    if (b->len + n > limit) return 0;
    if (b->len + n > b->cap) {
        int cap = b->cap ? b->cap : 4096;
        u8 *p;
        while (cap < b->len + n) cap *= 2;
        p = kmalloc((u64)cap);
        if (!p) return 0;
        if (b->len) memcpy(p, b->p, b->len);
        kfree(b->p);
        b->p = p;
        b->cap = cap;
    }
    memcpy(b->p + b->len, data, n);
    b->len += n;
    return 1;
}
static void buf_drop(Buf *b, int n)
{
    if (n >= b->len) { b->len = 0; return; }
    memmove(b->p, b->p + n, b->len - n);
    b->len -= n;
}
static void buf_free(Buf *b) { kfree(b->p); b->p = 0; b->len = b->cap = 0; }

static void b64(const u8 *in, int n, char *out)
{
    static const char t[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    int i, o = 0;
    for (i = 0; i < n; i += 3) {
        u32 v = (u32)in[i] << 16 | (i + 1 < n ? (u32)in[i + 1] << 8 : 0) | (i + 2 < n ? in[i + 2] : 0);
        out[o++] = t[v >> 18 & 63];
        out[o++] = t[v >> 12 & 63];
        out[o++] = i + 1 < n ? t[v >> 6 & 63] : '=';
        out[o++] = i + 2 < n ? t[v & 63] : '=';
    }
    out[o] = 0;
}

static Ws *find(int id)
{
    int i;
    for (i = 0; i < WS_MAX; i++) if (socks[i].state != W_FREE && socks[i].id == id) return &socks[i];
    return 0;
}

/* ---------- TCP ---------- */
static u16 tcp_sum(u32 src, u32 dst, const u8 *p, int n)
{
    u32 sum = (src >> 16) + (src & 0xFFFF) + (dst >> 16) + (dst & 0xFFFF) + 6 + n;
    for (; n > 1; n -= 2, p += 2) sum += get16(p);
    if (n) sum += (u32)p[0] << 8;
    while (sum >> 16) sum = (sum & 0xFFFF) + (sum >> 16);
    return (u16)~sum;
}

static void segment(Ws *w, u8 flags, u32 seq, const u8 *data, int len)
{
    static u8 s[24 + MSS];
    int head = flags & 2 ? 24 : 20;
    memset(s, 0, head);
    put16(s, w->lport);
    put16(s + 2, w->port);
    put32(s + 4, seq);
    put32(s + 8, flags & 0x10 ? w->rcv_next : 0);
    s[12] = (u8)((head / 4) << 4);
    s[13] = flags;
    put16(s + 14, WINDOW);
    if (flags & 2) { s[20] = 2; s[21] = 4; put16(s + 22, 1460); }
    if (len) memcpy(s + head, data, len);
    put16(s + 16, tcp_sum(net_ip(), w->peer, s, head + len));
    net_send_tcp(w->peer, s, head + len);
}

/* byte TCP da spedire: ritorna quanti ne ha presi */
static int out_queue(Ws *w, const u8 *data, int n)
{
    if (w->out_acked > 0 && w->out_len + n > OUT_SIZE) {         /* fa posto togliendo i byte confermati */
        memmove(w->out, w->out + w->out_acked, w->out_len - w->out_acked);
        w->out_base += w->out_acked;
        w->out_len -= w->out_acked;
        w->out_sent -= w->out_acked;
        w->out_acked = 0;
    }
    if (n > OUT_SIZE - w->out_len) n = OUT_SIZE - w->out_len;
    if (n <= 0) return 0;
    memcpy(w->out + w->out_len, data, n);
    w->out_len += n;
    return n;
}
static void out_send(Ws *w)
{
    while (w->out_sent < w->out_len) {
        int n = w->out_len - w->out_sent < MSS ? w->out_len - w->out_sent : MSS;
        segment(w, 0x18, w->out_base + w->out_sent, w->out + w->out_sent, n);
        w->out_sent += n;
        w->retry = ticks + 100;
    }
}

/* fa scorrere i dati: in chiaro -> (cifratura) -> TCP; TCP -> (cifratura) -> in chiaro */
static void pump(Ws *w, const u8 *net, int n)
{
    if (!w->secure) {
        if (net && n) buf_add(&w->in, net, n, MSG_MAX + 65536);
        if (w->tx.len) buf_drop(&w->tx, out_queue(w, w->tx.p, w->tx.len));
        return;
    }
    for (;;) {
        int s = tlsx_state(w->tls), len;
        u8 *b;
        if (s & TLS_FROM_APP) {
            b = tlsx_buffer(w->tls, TLS_FROM_APP, &len);
            if (!buf_add(&w->in, b, len, MSG_MAX + 65536)) return;
            tlsx_done(w->tls, TLS_FROM_APP, len);
        } else if (s & TLS_CLOSED) {
            return;
        } else if ((s & TLS_TO_NET) && (b = tlsx_buffer(w->tls, TLS_TO_NET, &len), (len = out_queue(w, b, len)) > 0)) {
            tlsx_done(w->tls, TLS_TO_NET, len);
        } else if ((s & TLS_TO_APP) && w->tx.len && w->state >= W_HANDSHAKE) {
            b = tlsx_buffer(w->tls, TLS_TO_APP, &len);
            if (len > w->tx.len) len = w->tx.len;
            memcpy(b, w->tx.p, len);
            tlsx_done(w->tls, TLS_TO_APP, len);
            buf_drop(&w->tx, len);
            if (!w->tx.len) tlsx_flush(w->tls);
        } else if ((s & TLS_FROM_NET) && n) {
            b = tlsx_buffer(w->tls, TLS_FROM_NET, &len);
            if (len > n) len = n;
            memcpy(b, net, len);
            tlsx_done(w->tls, TLS_FROM_NET, len);
            net += len;
            n -= len;
        } else {
            return;
        }
    }
}

/* ---------- fine di un socket ---------- */
static void release(Ws *w)
{
    buf_free(&w->tx);
    buf_free(&w->in);
    buf_free(&w->msg);
    kfree(w->out);
    if (w->tls) tlsx_free(w->tls);
    memset(w, 0, sizeof(*w));
}
static void finish(Ws *w, int code, const char *reason, int clean)
{
    int id = w->id;
    if (w->state >= W_HANDSHAKE && !w->fin_sent) segment(w, 0x11, w->out_base + w->out_sent, 0, 0);
    release(w);
    js_ws_close(id, code, reason, clean);
}

/* ---------- trame WebSocket ---------- */
static void send_frame(Ws *w, int op, const u8 *data, int n)
{
    u8 head[14], mask[4];
    int h = 2, i;
    head[0] = (u8)(0x80 | op);
    if (n < 126) head[1] = (u8)(0x80 | n);
    else if (n < 65536) { head[1] = 0x80 | 126; put16(head + 2, (u16)n); h = 4; }
    else { head[1] = 0x80 | 127; put32(head + 2, 0); put32(head + 6, (u32)n); h = 10; }
    tls_random(mask, 4);                                    /* chi parte dal browser maschera sempre */
    memcpy(head + h, mask, 4);
    h += 4;
    if (!buf_add(&w->tx, head, h, TX_MAX + 16)) return;
    if (n && !buf_add(&w->tx, data, n, TX_MAX + 16 + n)) { w->tx.len -= h; return; }
    for (i = 0; i < n; i++) w->tx.p[w->tx.len - n + i] ^= mask[i & 3];
}

static void fail(Ws *w, int code)
{
    if (w->state == W_OPEN && !w->close_sent) {                /* prova a dirlo al server */
        u8 c[2];
        put16(c, (u16)code);
        send_frame(w, 8, c, 2);
        w->close_sent = 1;
        pump(w, 0, 0);
        out_send(w);
    }
    finish(w, 1006, "", 0);
}

/* la risposta del server: 101 con le intestazioni giuste */
static int handshake(Ws *w)
{
    char line[512], accept[40], proto[128] = "";
    u8 sum[20];
    char want[64];
    int i, end = -1, at, ok_up = 0, ok_conn = 0, ok_acc = 0, status;
    for (i = 0; i + 3 < w->in.len; i++)
        if (w->in.p[i] == '\r' && w->in.p[i + 1] == '\n' && w->in.p[i + 2] == '\r' && w->in.p[i + 3] == '\n') { end = i; break; }
    if (end < 0) return w->in.len > 16384 ? -1 : 0;
    if (end < 12 || !starts_ci((const char *)w->in.p, "HTTP/1.1 ")) return -1;
    status = (w->in.p[9] - '0') * 100 + (w->in.p[10] - '0') * 10 + (w->in.p[11] - '0');
    if (status != 101) return -1;
    str_copy(want, w->key, sizeof(want));
    str_copy(want + str_len(want), "258EAFA5-E914-47DA-95CA-C5AB0DC85B11", 40);
    sha1_raw(want, str_len(want), sum);
    b64(sum, 20, accept);
    at = 0;
    while (at < end) {
        int n = 0;
        char *v;
        while (at < end && w->in.p[at] != '\r' && n < (int)sizeof(line) - 1) line[n++] = (char)w->in.p[at++];
        line[n] = 0;
        while (at < end && w->in.p[at] != '\n') at++;
        at++;
        for (v = line; *v && *v != ':'; v++) ;
        if (!*v) continue;
        v++;
        while (*v == ' ' || *v == '\t') v++;
        for (n = str_len(v); n > 0 && (v[n - 1] == ' ' || v[n - 1] == '\t'); n--) v[n - 1] = 0;
        if (starts_ci(line, "upgrade:")) ok_up = starts_ci(v, "websocket");
        else if (starts_ci(line, "connection:")) {
            char *c;
            for (c = v; *c; c++) if (starts_ci(c, "upgrade")) ok_conn = 1;
        } else if (starts_ci(line, "sec-websocket-accept:")) ok_acc = str_eq(v, accept);
        else if (starts_ci(line, "sec-websocket-protocol:")) str_copy(proto, v, sizeof(proto));
        else if (starts_ci(line, "sec-websocket-extensions:") && v[0]) return -1;   /* non ne abbiamo chieste */
    }
    if (!ok_up || !ok_conn || !ok_acc) return -1;
    if (proto[0]) {                                             /* deve essere uno di quelli chiesti */
        const char *p = w->protos;
        int found = 0, k = str_len(proto);
        while (*p) {
            while (*p == ' ' || *p == ',') p++;
            if (starts_ci(p, proto) && (p[k] == 0 || p[k] == ',' || p[k] == ' ')) found = 1;
            while (*p && *p != ',') p++;
        }
        if (!found) return -1;
    }
    buf_drop(&w->in, end + 4);
    w->state = W_OPEN;
    js_ws_open(w->id, proto);
    return 1;
}

/* legge le trame arrivate; 0 se il socket e' stato chiuso */
static int frames(Ws *w)
{
    while (w->in.len >= 2) {
        u8 *p = w->in.p;
        int fin = p[0] & 0x80, op = p[0] & 15, h = 2, id = w->id;
        u64 len = p[1] & 127;
        if (p[0] & 0x70) { fail(w, 1002); return 0; }              /* niente estensioni */
        if (p[1] & 0x80) { fail(w, 1002); return 0; }              /* il server non maschera */
        if (len == 126) { if (w->in.len < 4) return 1; len = get16(p + 2); h = 4; }
        else if (len == 127) { if (w->in.len < 10) return 1; len = ((u64)get32(p + 2) << 32) | get32(p + 6); h = 10; }
        if (len > MSG_MAX) { fail(w, 1009); return 0; }
        if ((u64)w->in.len < h + len) return 1;
        if (op >= 8) {                                            /* controllo */
            if (!fin || len > 125) { fail(w, 1002); return 0; }
            if (op == 8) {
                int code = len >= 2 ? get16(p + h) : 1005;
                char reason[128];
                int rn = len > 2 ? (int)len - 2 : 0;
                memcpy(reason, p + h + 2, rn);
                reason[rn] = 0;
                if (!w->close_sent) {
                    u8 c[2];
                    put16(c, (u16)(code == 1005 ? 1000 : code));
                    send_frame(w, 8, len >= 2 ? c : 0, len >= 2 ? 2 : 0);
                    w->close_sent = 1;
                    pump(w, 0, 0);
                    out_send(w);
                }
                finish(w, code, reason, 1);
                return 0;
            }
            if (op == 9) { send_frame(w, 10, p + h, (int)len); pump(w, 0, 0); out_send(w); }
        } else if (op == 0 || op == 1 || op == 2) {
            if (op && w->msg_op) { fail(w, 1002); return 0; }      /* nuovo messaggio a meta' di un altro */
            if (!op && !w->msg_op) { fail(w, 1002); return 0; }
            if (op) w->msg_op = op;
            if (!buf_add(&w->msg, p + h, (int)len, MSG_MAX)) { fail(w, 1009); return 0; }
            if (fin) {
                int text = w->msg_op == 1;
                w->msg_op = 0;
                buf_drop(&w->in, h + (int)len);
                js_ws_message(id, w->msg.p, w->msg.len, text);
                w = find(id);                                     /* lo script puo' averlo chiuso */
                if (!w) return 0;
                w->msg.len = 0;
                continue;
            }
        } else { fail(w, 1002); return 0; }
        buf_drop(&w->in, h + (int)len);
    }
    return 1;
}

/* ---------- da js.c ---------- */
int ws_open(int id, const char *url, const char *protocols)
{
    Ws *w = 0;
    int i, n, port = 0, sec;
    char origin_host[96];
    const char *u = url, *page = web_page_url();
    for (i = 0; i < WS_MAX; i++) if (socks[i].state == W_FREE) { w = &socks[i]; break; }
    if (!w || !net_ip()) return 0;
    if (starts_ci(u, "wss://")) { sec = 1; u += 6; }
    else if (starts_ci(u, "ws://")) { sec = 0; u += 5; }
    else return 0;
    memset(w, 0, sizeof(*w));
    for (n = 0; *u && *u != '/' && *u != '?' && *u != ':' && n < (int)sizeof(w->host) - 1; ) w->host[n++] = lc(*u++);
    w->host[n] = 0;
    if (*u == ':') { u++; while (*u >= '0' && *u <= '9') port = port * 10 + (*u++ - '0'); }
    if (!n || port > 65535) return 0;
    str_copy(w->resource, *u == '/' ? u : "/", sizeof(w->resource) - 2);
    if (*u == '?') { w->resource[0] = '/'; str_copy(w->resource + 1, u, sizeof(w->resource) - 1); }
    w->secure = sec;
    w->port = (u16)(port ? port : sec ? 443 : 80);
    str_copy(w->protos, protocols ? protocols : "", sizeof(w->protos));
    /* l'origine della pagina, come fanno i browser */
    n = 0;
    if (starts_ci(page, "https://")) str_copy(w->origin, "https://", 9), page += 8;
    else if (starts_ci(page, "http://")) str_copy(w->origin, "http://", 8), page += 7;
    else str_copy(w->origin, "null", 5), page = "";
    while (*page && *page != '/' && *page != '?' && *page != '#' && n < (int)sizeof(origin_host) - 1) origin_host[n++] = lc(*page++);
    origin_host[n] = 0;
    if (str_len(w->origin) > 4) str_copy(w->origin + str_len(w->origin), origin_host, sizeof(w->origin) - str_len(w->origin));
    w->out = kmalloc(OUT_SIZE);
    if (!w->out) return 0;
    {
        u8 k[16];
        tls_random(k, 16);
        b64(k, 16, w->key);
    }
    w->id = id;
    w->state = W_RESOLVE;
    w->deadline = ticks + 2000;                                 /* 20 s per aprirsi */
    return 1;
}

static void start_handshake(Ws *w)
{
    static char req[2048];
    char num[8], cookies[2048];
    str_copy(req, "GET ", sizeof(req));
    str_copy(req + str_len(req), w->resource, sizeof(req) - str_len(req));
    str_copy(req + str_len(req), " HTTP/1.1\r\nHost: ", sizeof(req) - str_len(req));
    str_copy(req + str_len(req), w->host, sizeof(req) - str_len(req));
    if (w->port != (w->secure ? 443 : 80)) {
        str_num(num, w->port, 1);
        str_copy(req + str_len(req), ":", sizeof(req) - str_len(req));
        str_copy(req + str_len(req), num, sizeof(req) - str_len(req));
    }
    str_copy(req + str_len(req), "\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Version: 13\r\nSec-WebSocket-Key: ", sizeof(req) - str_len(req));
    str_copy(req + str_len(req), w->key, sizeof(req) - str_len(req));
    str_copy(req + str_len(req), "\r\nOrigin: ", sizeof(req) - str_len(req));
    str_copy(req + str_len(req), w->origin, sizeof(req) - str_len(req));
    str_copy(req + str_len(req), "\r\nUser-Agent: TiglioOS/0.12 (hobby OS)\r\n", sizeof(req) - str_len(req));
    if (w->protos[0]) {
        str_copy(req + str_len(req), "Sec-WebSocket-Protocol: ", sizeof(req) - str_len(req));
        str_copy(req + str_len(req), w->protos, sizeof(req) - str_len(req));
        str_copy(req + str_len(req), "\r\n", sizeof(req) - str_len(req));
    }
    web_ws_cookies(w->host, w->resource, w->secure, cookies, sizeof(cookies));
    if (cookies[0] && str_len(req) + str_len(cookies) + 16 < (int)sizeof(req)) {
        str_copy(req + str_len(req), "Cookie: ", sizeof(req) - str_len(req));
        str_copy(req + str_len(req), cookies, sizeof(req) - str_len(req));
        str_copy(req + str_len(req), "\r\n", sizeof(req) - str_len(req));
    }
    str_copy(req + str_len(req), "\r\n", sizeof(req) - str_len(req));
    buf_add(&w->tx, req, str_len(req), TX_MAX);
    w->state = W_HANDSHAKE;
}

int ws_send(int id, const u8 *data, int n, int text)
{
    Ws *w = find(id);
    if (!w || w->state != W_OPEN || w->close_sent) return 0;
    if (w->tx.len + n > TX_MAX) { fail(w, 1009); return 0; }
    send_frame(w, text ? 1 : 2, data, n);
    pump(w, 0, 0);
    out_send(w);
    return 1;
}

void ws_close(int id, int code, const char *reason)
{
    Ws *w = find(id);
    u8 body[128];
    int n = 0;
    if (!w) return;
    if (w->state < W_OPEN) { finish(w, 1006, "", 0); return; }
    if (w->close_sent) return;
    if (code) {
        put16(body, (u16)code);
        n = str_len(reason);
        if (n > 123) n = 123;
        memcpy(body + 2, reason, n);
        n += 2;
    }
    send_frame(w, 8, body, n);
    w->close_sent = 1;
    w->state = W_CLOSING;
    w->deadline = ticks + 500;                                  /* 5 s per la risposta del server */
    pump(w, 0, 0);
    out_send(w);
}

int ws_buffered(int id)
{
    Ws *w = find(id);
    return w ? w->tx.len + (w->out_len - w->out_acked) : 0;
}

/* la pagina (owner -1) o un worker se ne vanno: si chiude senza eventi */
void ws_drop_owner(int owner)
{
    int i;
    for (i = 0; i < WS_MAX; i++) {
        Ws *w = &socks[i];
        if (w->state == W_FREE || (owner >= 0 && (w->id >> 24) != owner)) continue;
        if (w->state >= W_CONNECT) segment(w, 0x14, w->out_base + w->out_sent, 0, 0);   /* RST */
        release(w);
    }
}

/* ---------- dalla rete ---------- */
int ws_receive(u32 from, const u8 *p, int len)
{
    int i, head, size;
    u32 seq, confirmed;
    u8 flags;
    Ws *w = 0;
    if (len < 20) return 0;
    for (i = 0; i < WS_MAX; i++)
        if (socks[i].state >= W_CONNECT && socks[i].peer == from && socks[i].port == get16(p) && socks[i].lport == get16(p + 2)) { w = &socks[i]; break; }
    if (!w) return 0;
    head = (p[12] >> 4) * 4;
    if (head < 20 || head > len || tcp_sum(from, net_ip(), p, len)) return 1;
    seq = get32(p + 4);
    flags = p[13];
    size = len - head;
    if (flags & 4) { finish(w, 1006, "", 0); return 1; }
    if (w->state == W_CONNECT) {
        if ((flags & 0x12) != 0x12 || get32(p + 8) != w->snd_seq + 1) return 1;
        w->snd_seq++;
        w->rcv_next = seq + 1;
        w->out_base = w->snd_seq;
        w->out_len = w->out_acked = w->out_sent = 0;
        w->last = ticks;
        start_handshake(w);
        if (w->secure) {
            w->tls = tlsx_new(w->host);
            if (!w->tls) { finish(w, 1006, "", 0); return 1; }
        }
        segment(w, 0x10, w->out_base, 0, 0);
        pump(w, 0, 0);
        out_send(w);
        return 1;
    }
    confirmed = get32(p + 8) - w->out_base;
    if ((flags & 0x10) && confirmed <= (u32)w->out_len && (int)confirmed > w->out_acked) {
        w->out_acked = (int)confirmed;
        pump(w, 0, 0);
        out_send(w);
    }
    if (seq != w->rcv_next) { if (size || (flags & 1)) segment(w, 0x10, w->out_base + w->out_sent, 0, 0); return 1; }
    if (size) {
        int id = w->id;
        w->rcv_next += size;
        w->last = ticks;
        pump(w, p + head, size);
        if (w->secure && (tlsx_state(w->tls) & TLS_CLOSED) && tlsx_error(w->tls)) { finish(w, 1015, "", 0); return 1; }
        segment(w, 0x10, w->out_base + w->out_sent, 0, 0);
        if (w->state == W_HANDSHAKE) {
            int r = handshake(w);
            if (r < 0) { finish(w, 1006, "", 0); return 1; }
            w = find(id);
            if (!w) return 1;
        }
        if (w->state >= W_OPEN && !frames(w)) return 1;
        pump(w, 0, 0);
        out_send(w);
    }
    if (flags & 1) {                                            /* il server chiude */
        w->rcv_next++;
        segment(w, 0x11, w->out_base + w->out_sent, 0, 0);
        w->fin_sent = 1;
        finish(w, 1006, "", 0);
    }
    return 1;
}

void ws_poll(void)
{
    int i;
    for (i = 0; i < WS_MAX; i++) {
        Ws *w = &socks[i];
        if (w->state == W_FREE) continue;
        if ((w->state < W_OPEN || w->state == W_CLOSING) && ticks > w->deadline) { finish(w, 1006, "", 0); continue; }
        if (w->state == W_RESOLVE) {
            u32 ip;
            int r = net_resolve(w->host, &ip);
            if (r < 0) { finish(w, 1006, "", 0); continue; }
            if (r > 0) {
                w->peer = ip;
                w->lport = next_port;
                next_port = (u16)(next_port >= 38999 ? 31000 : next_port + 1);
                w->snd_seq = (u32)ticks * 69069u + (u32)i * 7919u + 1;
                w->state = W_CONNECT;
                w->retry = ticks;
            }
        } else if (w->state == W_CONNECT) {
            if (ticks >= w->retry) { w->retry = ticks + 50; segment(w, 0x02, w->snd_seq, 0, 0); }
        } else if (ticks >= w->retry && w->out_acked < w->out_sent) {
            w->retry = ticks + 100;                             /* niente conferma: si rimanda */
            w->out_sent = w->out_acked;
            out_send(w);
        }
    }
}
