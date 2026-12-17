/* TCP e TLS del browser, inclusi da web.c. SPDX-License-Identifier: MIT */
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
    static u8 s[28 + MSS_OUT];
    int head = flags & 2 ? 28 : 20;
    memset(s, 0, head);
    put16(s, port);
    put16(s + 2, remote);
    put32(s + 4, seq);
    put32(s + 8, flags & 0x10 ? rcv_next : 0);
    s[12] = (u8)((head / 4) << 4);
    s[13] = flags;
    put16(s + 14, WINDOW);
    if (flags & 2) {
        s[20] = 2; s[21] = 4; put16(s + 22, 1460);                  /* MSS */
        s[24] = 1; s[25] = 3; s[26] = 3; s[27] = WSCALE;            /* finestra x4: fino a 256 KB in viaggio */
    }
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

/* La risposta e' arrivata tutta? Molti server lasciano aperta la connessione anche se chiediamo
   di chiuderla: senza questo controllo si aspettavano 30 secondi a ogni file. */
static int resp_he = -1, resp_cl, resp_chunk, resp_nobody;
static int response_complete(void)
{
    if (resp_he < 0) {
        int i, k, code = 0;
        const char *q;
        for (i = 0; i + 3 < page_len; i++)
            if (page[i] == '\r' && page[i + 1] == '\n' && page[i + 2] == '\r' && page[i + 3] == '\n') break;
        if (i + 3 >= page_len) return 0;
        resp_he = i + 4;
        resp_cl = -1;
        resp_chunk = resp_nobody = 0;
        for (q = page; q < page + resp_he && *q != ' '; q++) ;
        for (k = 1; k <= 3 && q[k] >= '0' && q[k] <= '9'; k++) code = code * 10 + q[k] - '0';
        if (code >= 100 && code < 200) { resp_he = -1; return 0; }    /* risposta provvisoria: arriva l'altra */
        if (code == 204 || code == 304) resp_nobody = 1;
        if (job == GET_XHR && cur_active && str_eq(cur.method, "HEAD")) resp_nobody = 1;
        for (i = 0; i < resp_he; i++) {
            if (i && page[i - 1] != '\n') continue;
            if (starts(page + i, "content-length:")) {
                int v = 0;
                for (k = i + 15; page[k] == ' '; k++) ;
                if (page[k] >= '0' && page[k] <= '9') { for (; page[k] >= '0' && page[k] <= '9'; k++) v = v * 10 + page[k] - '0'; resp_cl = v; }
            } else if (starts(page + i, "transfer-encoding:")) {
                for (k = i + 18; k < resp_he && page[k] != '\r'; k++) if (starts(page + k, "chunked")) resp_chunk = 1;
            }
        }
        if (resp_chunk) resp_cl = -1;
    }
    if (resp_nobody) return 1;
    if (resp_chunk) {
        int n = page_len - resp_he;
        return n >= 5 && memcmp(page + page_len - 5, "0\r\n\r\n", 5) == 0 && (n == 5 || page[page_len - 6] == '\n');
    }
    return resp_cl >= 0 && page_len - resp_he >= resp_cl;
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
        else request_done = queue(request, request_len);
        send_queued();
        return;
    }
    confirmed = get32(p + 8) - out_base;
    if ((flags & 0x10) && confirmed <= (u32)out_len && (int)confirmed > out_acked) {
        out_acked = (int)confirmed;
        /* richieste lunghe (fetch con un corpo): il resto parte man mano che il sito conferma */
        if (!secure && request_done < request_len && out_acked == out_len) request_done += queue(request + request_done, request_len - request_done);
        else if (secure && state == TRANSFER) tls_pump(0, 0);
        send_queued();
    }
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
    if ((flags & 1) || page_len == PAGE_MAX || (secure && (tls_state() & TLS_CLOSED)) || (size && state == TRANSFER && response_complete())) {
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
    resp_he = -1;
    if (secure && !tls_start(host)) {
        fail(T("HTTPS non disponibile su questo processore", "HTTPS not available on this processor"));
        return;
    }
    state = CONNECT;
    status = T("Mi collego...", "Connecting...");
    last_activity = ticks;
    retry_at = ticks;
}

