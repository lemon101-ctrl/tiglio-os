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

