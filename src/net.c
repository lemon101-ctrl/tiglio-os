/* Rete via cavo: driver Intel 82540EM (e1000), Ethernet, ARP, IPv4, DHCP,
   ICMP (ping) e DNS. Tutto a interrogazione: net_poll() gira nel desktop.
   Ogni pacchetto ricevuto viene controllato prima di essere letto.
   SPDX-License-Identifier: MIT */
#include "tiglio.h"

#define RX_COUNT 256
#define TX_COUNT 8
#define BUF_SIZE 2048

typedef struct { u64 addr; u16 len, sum; u8 status, errors; u16 special; } RxDesc;
typedef struct { u64 addr; u16 len; u8 cso, cmd, status, css; u16 special; } TxDesc;

static __declspec(align(16)) volatile RxDesc rx[RX_COUNT];
static __declspec(align(16)) volatile TxDesc tx[TX_COUNT];
static u8 rx_buf[RX_COUNT][BUF_SIZE], tx_buf[TX_COUNT][BUF_SIZE];
static volatile u32 *regs;
static int rx_next, tx_next;

static u8 mac[6];
static u32 my_ip, netmask, gateway, dns_server;

#define ARP_SLOTS 8
static struct { u32 ip; u8 mac[6]; } arp[ARP_SLOTS];
static int arp_next;

/* DHCP */
static u32 xid = 0x7161C001, offered_ip, server_ip;
static int dhcp_state;              /* 0 cerca, 1 chiede, 2 ha un indirizzo */
static u64 dhcp_timer;

/* ping in corso */
static struct {
    int stage;                      /* 0 niente, 1 risolve il nome, 2 aspetta */
    u32 ip;
    u16 seq;
    int sent, web;                  /* web: il nome serve al browser */
    u64 start, retry;
    char name[64];
} job;

static u32 dns_ip;
static int dns_done;

int net_present(void) { return regs != 0; }
u32 net_ip(void) { return my_ip; }

static void reg_write(u32 reg, u32 v) { regs[reg / 4] = v; }
static u32 reg_read(u32 reg) { return regs[reg / 4]; }

/* --- numeri in ordine di rete --- */
static void put16(u8 *p, u16 v) { p[0] = (u8)(v >> 8); p[1] = (u8)v; }
static void put32(u8 *p, u32 v) { put16(p, (u16)(v >> 16)); put16(p + 2, (u16)v); }
static u16 get16(const u8 *p) { return (u16)((p[0] << 8) | p[1]); }
static u32 get32(const u8 *p) { return ((u32)get16(p) << 16) | get16(p + 2); }

static u16 checksum(const u8 *p, int n)
{
    u32 sum = 0;
    for (; n > 1; n -= 2, p += 2) sum += get16(p);
    if (n) sum += (u32)p[0] << 8;
    while (sum >> 16) sum = (sum & 0xFFFF) + (sum >> 16);
    return (u16)~sum;
}

void net_format_ip(char *out, u32 ip)
{
    int i;
    out[0] = 0;
    for (i = 3; i >= 0; i--) {
        str_num(out + str_len(out), (ip >> (i * 8)) & 255, 1);
        if (i) str_copy(out + str_len(out), ".", 2);
    }
}

/* --- Ethernet --- */
static void send_frame(const u8 *dst, u16 type, const u8 *data, int len)
{
    u8 *f = tx_buf[tx_next];
    volatile TxDesc *d = &tx[tx_next];
    int total = len + 14;
    if (!regs || total > 1514 || !(d->status & 1)) return;   /* coda piena */
    memcpy(f, dst, 6);
    memcpy(f + 6, mac, 6);
    put16(f + 12, type);
    memcpy(f + 14, data, len);
    d->len = (u16)total;
    d->cmd = 0x0B;                  /* fine pacchetto, aggiungi CRC, segnala */
    d->status = 0;
    tx_next = (tx_next + 1) % TX_COUNT;
    reg_write(0x3818, tx_next);
}

static const u8 broadcast[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};

/* --- ARP --- */
static const u8 *arp_find(u32 ip)
{
    int i;
    for (i = 0; i < ARP_SLOTS; i++)
        if (arp[i].ip == ip && ip) return arp[i].mac;
    return 0;
}

static void arp_store(u32 ip, const u8 *who)
{
    int i;
    for (i = 0; i < ARP_SLOTS; i++)
        if (arp[i].ip == ip) break;
    if (i == ARP_SLOTS) { i = arp_next; arp_next = (arp_next + 1) % ARP_SLOTS; }
    arp[i].ip = ip;
    memcpy(arp[i].mac, who, 6);
}

static void arp_send(u16 op, const u8 *dst_mac, u32 dst_ip)
{
    u8 p[28];
    put16(p, 1);
    put16(p + 2, 0x0800);
    p[4] = 6; p[5] = 4;
    put16(p + 6, op);
    memcpy(p + 8, mac, 6);
    put32(p + 14, my_ip);
    if (op == 1) memset(p + 18, 0, 6); else memcpy(p + 18, dst_mac, 6);
    put32(p + 24, dst_ip);
    send_frame(op == 1 ? broadcast : dst_mac, 0x0806, p, 28);
}

/* --- IPv4 --- ritorna 0 se serve ancora l'indirizzo fisico (ARP) */
static int send_ip(u32 dst, u8 protocol, const u8 *data, int len)
{
    static u8 p[1500];
    const u8 *hw = broadcast;
    if (len > 1480) return 0;
    if (dst != 0xFFFFFFFF) {
        u32 hop = ((dst ^ my_ip) & netmask) ? gateway : dst;
        hw = arp_find(hop);
        if (!hw) { arp_send(1, broadcast, hop); return 0; }
    }
    memset(p, 0, 20);
    p[0] = 0x45;
    put16(p + 2, (u16)(len + 20));
    p[8] = 64;
    p[9] = protocol;
    put32(p + 12, my_ip);
    put32(p + 16, dst);
    put16(p + 10, checksum(p, 20));
    memcpy(p + 20, data, len);
    send_frame(hw, 0x0800, p, len + 20);
    return 1;
}

static int send_udp(u32 dst, u16 sport, u16 dport, const u8 *data, int len)
{
    static u8 p[1400];
    if (len > 1392) return 0;
    put16(p, sport);
    put16(p + 2, dport);
    put16(p + 4, (u16)(len + 8));
    put16(p + 6, 0);                    /* in IPv4 la somma UDP e' facoltativa */
    memcpy(p + 8, data, len);
    return send_ip(dst, 17, p, len + 8);
}

/* --- DHCP --- */
static void dhcp_send(int type)
{
    static u8 p[300];
    int n = 240;
    memset(p, 0, sizeof(p));
    p[0] = 1; p[1] = 1; p[2] = 6;
    put32(p + 4, xid);
    put16(p + 10, 0x8000);              /* risposta in broadcast */
    memcpy(p + 28, mac, 6);
    put32(p + 236, 0x63825363);
    p[n++] = 53; p[n++] = 1; p[n++] = (u8)type;
    if (type == 3) {
        p[n++] = 50; p[n++] = 4; put32(p + n, offered_ip); n += 4;
        p[n++] = 54; p[n++] = 4; put32(p + n, server_ip); n += 4;
    }
    p[n++] = 55; p[n++] = 3; p[n++] = 1; p[n++] = 3; p[n++] = 6;
    p[n++] = 255;
    send_udp(0xFFFFFFFF, 68, 67, p, sizeof(p));
}

static void dhcp_receive(const u8 *p, int len)
{
    u32 mask = 0, router = 0, dns = 0, server = 0;
    int type = 0, i = 240;
    char text[64];

    if (len < 244 || p[0] != 2 || get32(p + 4) != xid || get32(p + 236) != 0x63825363) return;
    while (i < len && p[i] != 255) {
        int code = p[i], size;
        if (!code) { i++; continue; }
        if (i + 1 >= len) return;
        size = p[i + 1];
        if (i + 2 + size > len) return;
        if (code == 53 && size >= 1) type = p[i + 2];
        if (size >= 4) {
            if (code == 1) mask = get32(p + i + 2);
            if (code == 3) router = get32(p + i + 2);
            if (code == 6) dns = get32(p + i + 2);
            if (code == 54) server = get32(p + i + 2);
        }
        i += 2 + size;
    }
    if (type == 2 && dhcp_state == 0) {             /* offerta */
        offered_ip = get32(p + 16);
        server_ip = server;
        dhcp_state = 1;
        dhcp_send(3);
    } else if (type == 5 && dhcp_state == 1) {      /* confermato */
        my_ip = get32(p + 16);
        netmask = mask ? mask : 0xFFFFFF00;
        gateway = router;
        dns_server = dns;
        dhcp_state = 2;
        str_copy(text, T("Rete pronta, indirizzo ", "Network ready, address "), 40);
        net_format_ip(text + str_len(text), my_ip);
        app_print(text);
    }
}

/* --- DNS --- */
static void dns_send(const char *name)
{
    u8 q[96];
    int n = 12, label;
    memset(q, 0, sizeof(q));
    put16(q, job.seq);
    put16(q + 2, 0x0100);               /* chiedi la ricorsione */
    put16(q + 4, 1);
    while (*name && n < 80) {
        label = n++;
        while (*name && *name != '.' && n < 80) q[n++] = (u8)*name++;
        q[label] = (u8)(n - label - 1);
        if (*name == '.') name++;
    }
    q[n++] = 0;
    put16(q + n, 1); put16(q + n + 2, 1);       /* tipo A, classe IN */
    send_udp(dns_server, 50000, 53, q, n + 4);
}

/* Salta un nome DNS (etichette o puntatore). -1 se esce dal pacchetto. */
static int skip_name(const u8 *p, int len, int i)
{
    while (i < len) {
        if ((p[i] & 0xC0) == 0xC0) return i + 2 <= len ? i + 2 : -1;
        if (!p[i]) return i + 1;
        i += p[i] + 1;
    }
    return -1;
}

static void ping_begin(u32 ip)
{
    job.ip = ip;
    job.stage = 2;
    job.sent = 0;
    job.start = job.retry = ticks;
}

static void dns_receive(const u8 *p, int len)
{
    int i = 12, q, a;
    if (job.stage != 1 || len < 12 || get16(p) != job.seq || !(p[2] & 0x80)) return;
    q = get16(p + 4);
    a = get16(p + 6);
    while (q--) {
        i = skip_name(p, len, i);
        if (i < 0 || (i += 4) > len) return;
    }
    while (a--) {
        int size;
        i = skip_name(p, len, i);
        if (i < 0 || i + 10 > len) return;
        size = get16(p + i + 8);
        if (i + 10 + size > len) return;
        if (get16(p + i) == 1 && size == 4) {
            char text[64];
            u32 ip = get32(p + i + 10);
            if (job.web) { dns_ip = ip; dns_done = 1; job.stage = 0; }
            else {
                str_copy(text, T("Indirizzo trovato: ", "Address found: "), 32);
                net_format_ip(text + str_len(text), ip);
                app_print(text);
                ping_begin(ip);
            }
            return;
        }
        i += 10 + size;
    }
    if (job.web) dns_done = -1;
    else app_print(T("Nome non trovato", "Name not found"));
    job.stage = 0;
}

/* --- nomi: piu' domande insieme, con una cache che rispetta la durata dei dati ---
   Si chiede al server DNS dato dalla rete; se non risponde o sbaglia si prova
   1.1.1.1 e poi 8.8.8.8. Si aspetta fino a 12 secondi prima di arrendersi. */
#define RES_SLOTS 48
static struct { char name[128]; u32 ip; int state, tries; u16 seq; u64 start, retry, used, expires; } res[RES_SLOTS];   /* state: 0 libero, 1 attesa, 2 trovato, -1 no */
static u16 res_seq = 0x5100;
static const u32 res_public[2] = {0x01010101, 0x08080808};

static u32 res_server(int tries)
{
    int k = tries % 3;
    if (k == 0 && dns_server) return dns_server;
    return res_public[k == 2 ? 1 : 0];
}

static int is_dns_server(u32 ip) { return ip == dns_server || ip == res_public[0] || ip == res_public[1]; }

static void res_send(int i)
{
    u8 q[300];
    const char *name = res[i].name;
    int n = 12, label;
    memset(q, 0, sizeof(q));
    put16(q, res[i].seq);
    put16(q + 2, 0x0100);
    put16(q + 4, 1);
    while (*name && n < 270) {
        label = n++;
        while (*name && *name != '.' && n < 270 && n - label <= 63) q[n++] = (u8)*name++;
        q[label] = (u8)(n - label - 1);
        if (*name == '.') name++;
    }
    q[n++] = 0;
    put16(q + n, 1); put16(q + n + 2, 1);
    send_udp(res_server(res[i].tries), 50001, 53, q, n + 4);
    res[i].tries++;
}

static void res_receive(const u8 *p, int len)
{
    int i = 12, q, a, k, rcode;
    u32 ttl = 0xFFFFFFFF;
    if (len < 12 || !(p[2] & 0x80)) return;
    for (k = 0; k < RES_SLOTS; k++) if (res[k].state == 1 && res[k].seq == get16(p)) break;
    if (k == RES_SLOTS) return;
    rcode = p[3] & 15;
    q = get16(p + 4);
    a = get16(p + 6);
    while (q--) {
        i = skip_name(p, len, i);
        if (i < 0 || (i += 4) > len) { a = 0; break; }
    }
    while (a-- > 0) {
        int size;
        u32 t;
        i = skip_name(p, len, i);
        if (i < 0 || i + 10 > len) break;
        size = get16(p + i + 8);
        if (i + 10 + size > len) break;
        t = get32(p + i + 4);
        if (t < ttl) ttl = t;                   /* anche i CNAME della catena contano */
        if (get16(p + i) == 1 && size == 4) {
            if (ttl < 30) ttl = 30;
            if (ttl > 3600) ttl = 3600;
            res[k].ip = get32(p + i + 10);
            res[k].state = 2;
            res[k].expires = ticks + (u64)ttl * 100;
            return;
        }
        i += 10 + size;
    }
    if (rcode == 3) {                           /* il nome non esiste davvero */
        res[k].state = -1;
        res[k].expires = ticks + 6000;
        return;
    }
    if (res[k].tries < 9) { res[k].retry = ticks + 5; return; }   /* risposta vuota o errore del server: se ne prova un altro */
    res[k].state = -1;
    res[k].expires = ticks + 1500;
}

int net_resolve(const char *name, u32 *ip)
{
    int i, old = 0;
    if (net_parse_ip(name, ip)) return 1;
    for (i = 0; i < RES_SLOTS; i++)
        if (res[i].state && str_eq(res[i].name, name)) {
            if (res[i].state != 1 && ticks >= res[i].expires) { res[i].state = 0; break; }   /* scaduto: si richiede */
            res[i].used = ticks;
            if (res[i].state == 2) { *ip = res[i].ip; return 1; }
            return res[i].state == 1 ? 0 : -1;
        }
    if (!regs || dhcp_state != 2) return 0;
    for (i = 0; i < RES_SLOTS; i++) {
        if (!res[i].state) { old = i; break; }
        if (res[i].state != 1 && (res[old].state == 1 || res[i].used < res[old].used)) old = i;
    }
    if (res[old].state == 1) return 0;                          /* tutte occupate: si riprova dopo */
    str_copy(res[old].name, name, sizeof(res[old].name));
    res[old].state = 1;
    res[old].tries = 0;
    res[old].seq = ++res_seq;
    res[old].start = res[old].used = ticks;
    res[old].retry = ticks + 70;
    res_send(old);
    return 0;
}

static void res_poll(void)
{
    int i;
    for (i = 0; i < RES_SLOTS; i++) {
        if (res[i].state != 1) continue;
        if (ticks - res[i].start > 1200) { res[i].state = -1; res[i].expires = ticks + 1000; }
        else if (ticks >= res[i].retry) { res[i].retry = ticks + 70; res_send(i); }
    }
}

/* --- ricezione --- */
static void icmp_receive(u32 from, const u8 *p, int len)
{
    static u8 reply[1480];
    if (len < 8 || len > 1480 || checksum(p, len)) return;
    if (p[0] == 8) {                            /* qualcuno ci fa ping */
        memcpy(reply, p, len);
        reply[0] = 0;
        put16(reply + 2, 0);
        put16(reply + 2, checksum(reply, len));
        send_ip(from, 1, reply, len);
    } else if (p[0] == 0 && job.stage == 2 && from == job.ip && get16(p + 6) == job.seq) {
        char text[64];
        u64 ms = (ticks - job.start) * 10;
        str_copy(text, T("Risposta da ", "Reply from "), 16);
        net_format_ip(text + str_len(text), from);
        str_copy(text + str_len(text), ms ? " in " : T(" in meno di ", " in under "), 16);
        str_num(text + str_len(text), ms ? ms : 10, 1);
        str_copy(text + str_len(text), " ms", 4);
        app_print(text);
        job.stage = 0;
    }
}

static void ip_receive(const u8 *p, int len)
{
    int head, total;
    u32 from, to;
    if (len < 20 || (p[0] >> 4) != 4) return;
    head = (p[0] & 15) * 4;
    total = get16(p + 2);
    if (head < 20 || total < head || total > len || checksum(p, head)) return;
    if (get16(p + 6) & 0x3FFF) return;          /* frammenti: non gestiti */
    from = get32(p + 12);
    to = get32(p + 16);
    if (dhcp_state == 2 && to != my_ip && to != 0xFFFFFFFF) return;
    p += head;
    len = total - head;
    if (p[-head + 9] == 1) icmp_receive(from, p, len);
    else if (p[-head + 9] == 6) { if (!ws_receive(from, p, len)) web_receive(from, p, len); }
    else if (p[-head + 9] == 17 && len >= 8) {
        int size = get16(p + 4);
        if (size < 8 || size > len) return;
        if (get16(p + 2) == 68) dhcp_receive(p + 8, size - 8);
        else if (get16(p + 2) == 50000 && from == dns_server) dns_receive(p + 8, size - 8);
        else if (get16(p + 2) == 50001 && is_dns_server(from)) res_receive(p + 8, size - 8);
    }
}

static void frame_receive(const u8 *f, int len)
{
    u16 type;
    if (len < 14) return;
    type = get16(f + 12);
    f += 14;
    len -= 14;
    if (type == 0x0800) ip_receive(f, len);
    else if (type == 0x0806 && len >= 28 && get16(f) == 1 && get16(f + 2) == 0x0800 && my_ip) {
        u32 sender = get32(f + 14);
        if (get32(f + 24) != my_ip) return;
        arp_store(sender, f + 8);
        if (get16(f + 6) == 1) arp_send(2, f + 8, sender);
    }
}

/* --- comandi --- */
int net_parse_ip(const char *s, u32 *out)
{
    u32 ip = 0, part, i;
    for (i = 0; i < 4; i++) {
        if (*s < '0' || *s > '9') return 0;
        for (part = 0; *s >= '0' && *s <= '9'; s++)
            if ((part = part * 10 + (*s - '0')) > 255) return 0;
        ip = (ip << 8) | part;
        if (i < 3 && *s++ != '.') return 0;
    }
    *out = ip;
    return !*s;
}

void net_ping(const char *target)
{
    u32 ip;
    if (!regs) { app_print(T("Nessuna scheda di rete supportata", "No supported network card")); return; }
    if (dhcp_state != 2) { app_print(T("La rete non \350 ancora pronta", "The network is not ready yet")); return; }
    if (!*target || str_len(target) > 60) { app_print(T("Uso: ping INDIRIZZO oppure ping nome.com", "Usage: ping ADDRESS or ping name.com")); return; }
    job.seq++;
    job.web = 0;
    if (net_parse_ip(target, &ip)) { ping_begin(ip); return; }
    str_copy(job.name, target, sizeof(job.name));
    job.stage = 1;
    job.sent = 0;
    job.start = job.retry = ticks;
}

void net_send_tcp(u32 dst, const u8 *segment, int len) { send_ip(dst, 6, segment, len); }

static char web_name[128];

void net_dns_start(const char *name) { str_copy(web_name, name, sizeof(web_name)); }

int net_dns_result(u32 *ip)
{
    if (!web_name[0]) return -1;
    return net_resolve(web_name, ip);
}

/* --- avvio e ciclo --- */
void net_init(void)
{
    const PciDevice *dev = 0;
    u32 low, high, bar;
    int i;

    for (i = 0; i < pci_count; i++)
        if (pci_devices[i].vendor == 0x8086 && pci_devices[i].device == 0x100E)
            dev = &pci_devices[i];
    if (!dev) return;
    bar = pci_read(dev, 0x10);
    if (bar & 1) return;
    pci_write(dev, 4, pci_read(dev, 4) | 6);    /* memoria e accesso diretto */
    regs = (volatile u32 *)(u64)(bar & ~15u);

    reg_write(0xD8, 0xFFFFFFFF);                /* niente interrupt */
    reg_read(0xC0);
    reg_write(0x00, reg_read(0x00) | 0x60);     /* collegamento attivo */
    low = reg_read(0x5400);
    high = reg_read(0x5404);
    for (i = 0; i < 4; i++) mac[i] = (u8)(low >> (i * 8));
    mac[4] = (u8)high;
    mac[5] = (u8)(high >> 8);
    for (i = 0; i < 128; i++) reg_write(0x5200 + i * 4, 0);

    for (i = 0; i < RX_COUNT; i++) rx[i].addr = (u64)rx_buf[i];
    reg_write(0x2800, (u32)(u64)rx);
    reg_write(0x2804, (u32)((u64)rx >> 32));
    reg_write(0x2808, sizeof(rx));
    reg_write(0x2810, 0);
    reg_write(0x2818, RX_COUNT - 1);
    reg_write(0x100, 0x04008002);               /* ricevi, broadcast, togli CRC */

    for (i = 0; i < TX_COUNT; i++) { tx[i].addr = (u64)tx_buf[i]; tx[i].status = 1; }
    reg_write(0x3800, (u32)(u64)tx);
    reg_write(0x3804, (u32)((u64)tx >> 32));
    reg_write(0x3808, sizeof(tx));
    reg_write(0x3810, 0);
    reg_write(0x3818, 0);
    reg_write(0x410, 0x0060200A);
    reg_write(0x400, 0x0004010A);               /* trasmetti */
    dhcp_timer = 0;
}

void net_poll(void)
{
    int budget = RX_COUNT;
    if (!regs) return;

    while (budget-- && (rx[rx_next].status & 1)) {
        u16 len = rx[rx_next].len;
        if ((rx[rx_next].status & 2) && !rx[rx_next].errors && len <= BUF_SIZE)
            frame_receive(rx_buf[rx_next], len);
        rx[rx_next].status = 0;
        reg_write(0x2818, rx_next);
        rx_next = (rx_next + 1) % RX_COUNT;
    }

    if (dhcp_state != 2 && ticks >= dhcp_timer) {       /* riprova ogni 3 s */
        dhcp_timer = ticks + 300;
        dhcp_state = 0;
        xid++;
        dhcp_send(1);
    }

    res_poll();
    if (job.stage && ticks - job.start > 400) {
        if (job.web) dns_done = -1;
        else app_print(T("Nessuna risposta", "No reply"));
        job.stage = 0;
    } else if (job.stage && ticks >= job.retry) {
        job.retry = ticks + 100;
        if (job.stage == 1) dns_send(job.name);
        else if (!job.sent) {
            u8 echo[16];
            memset(echo, 0, sizeof(echo));
            echo[0] = 8;
            put16(echo + 4, 0x716C);
            put16(echo + 6, job.seq);
            put16(echo + 2, checksum(echo, sizeof(echo)));
            job.sent = send_ip(job.ip, 1, echo, sizeof(echo));
            /* il cronometro riparte solo quando il ping parte davvero,
               altrimenti senza risposta ARP non scadrebbe mai */
            if (job.sent) job.start = ticks;
            else job.retry = ticks + 5;                 /* aspetta ARP */
        }
    }
}
