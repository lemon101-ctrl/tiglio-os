/* HTTPS: collega Tiglio a BearSSL (di Thomas Pornin, licenza MIT, in
   third_party/bearssl). Qui ci sono solo l'ora, i numeri casuali e i buffer.
   SPDX-License-Identifier: MIT */
#include "bearssl.h"
#include "tiglio.h"

void __cpuid(int info[4], int leaf);
int _rdrand64_step(unsigned __int64 *value);
unsigned __int64 __rdtsc(void);
#pragma intrinsic(__cpuid, _rdrand64_step, __rdtsc)

extern const br_x509_trust_anchor trust_anchors[];
extern const unsigned trust_anchor_count;

static br_ssl_client_context client;
static br_x509_minimal_context x509;
static unsigned char buffer[BR_SSL_BUFSIZE_BIDI];

static int cmos(int reg)
{
    __outbyte(0x70, (u8)reg);
    return __inbyte(0x71);
}

/* Data e ora dell'orologio del PC: servono a controllare i certificati. */
static void set_time_for(br_x509_minimal_context *xc)
{
    int r[6], i, b, wait = 100000;
    long long y, m, era, yoe, doy, days;

    while (wait-- && (cmos(0x0A) & 0x80)) ;
    r[0] = cmos(0); r[1] = cmos(2); r[2] = cmos(4) & 0x7F;
    r[3] = cmos(7); r[4] = cmos(8); r[5] = cmos(9);
    b = cmos(0x0B);
    if (!(b & 4))
        for (i = 0; i < 6; i++) r[i] = (r[i] & 15) + (r[i] >> 4) * 10;

    y = 2000 + r[5];
    m = r[4];
    if (m <= 2) y--;
    era = y / 400;
    yoe = y - era * 400;
    doy = (153 * (m > 2 ? m - 3 : m + 9) + 2) / 5 + r[3] - 1;
    days = era * 146097 + yoe * 365 + yoe / 4 - yoe / 100 + doy + 60;    /* dal 1/1/0000 */
    br_x509_minimal_set_time(xc, (uint32_t)days, (uint32_t)(r[2] * 3600 + r[1] * 60 + r[0]));
}
static void set_time(void) { set_time_for(&x509); }

/* semi casuali per una connessione: 0 se il processore non ha un generatore */
static int get_seed(unsigned __int64 seed[5])
{
    int info[4], i, tries;
    __cpuid(info, 1);
    if (!(info[2] & (1 << 30))) return 0;
    for (i = 0; i < 4; i++) {
        for (tries = 0; tries < 20 && !_rdrand64_step(&seed[i]); tries++) ;
        if (tries == 20) return 0;
    }
    seed[4] = __rdtsc();
    return 1;
}

/* 0 se il processore non ha un generatore casuale: meglio niente HTTPS. */
int tls_start(const char *host)
{
    unsigned __int64 seed[5];
    int info[4], i, tries;

    __cpuid(info, 1);
    if (!(info[2] & (1 << 30))) return 0;
    for (i = 0; i < 4; i++) {
        for (tries = 0; tries < 20 && !_rdrand64_step(&seed[i]); tries++) ;
        if (tries == 20) return 0;
    }
    seed[4] = __rdtsc();

    br_ssl_client_init_full(&client, &x509, trust_anchors, trust_anchor_count);
    set_time();
    br_ssl_engine_set_buffer(&client.eng, buffer, sizeof(buffer), 1);
    br_ssl_engine_inject_entropy(&client.eng, seed, sizeof(seed));
    return br_ssl_client_reset(&client, host, 0);
}

int tls_state(void)
{
    unsigned s = br_ssl_engine_current_state(&client.eng);
    int r = 0;
    if (s & BR_SSL_CLOSED) r |= TLS_CLOSED;
    if (s & BR_SSL_SENDREC) r |= TLS_TO_NET;
    if (s & BR_SSL_RECVREC) r |= TLS_FROM_NET;
    if (s & BR_SSL_SENDAPP) r |= TLS_TO_APP;
    if (s & BR_SSL_RECVAPP) r |= TLS_FROM_APP;
    return r;
}

/* which e' uno dei quattro versi qui sopra. */
u8 *tls_buffer(int which, int *len)
{
    size_t n = 0;
    unsigned char *p = which == TLS_TO_NET ? br_ssl_engine_sendrec_buf(&client.eng, &n)
                     : which == TLS_FROM_NET ? br_ssl_engine_recvrec_buf(&client.eng, &n)
                     : which == TLS_TO_APP ? br_ssl_engine_sendapp_buf(&client.eng, &n)
                     : br_ssl_engine_recvapp_buf(&client.eng, &n);
    *len = (int)n;
    return p;
}

void tls_done(int which, int n)
{
    if (which == TLS_TO_NET) br_ssl_engine_sendrec_ack(&client.eng, n);
    else if (which == TLS_FROM_NET) br_ssl_engine_recvrec_ack(&client.eng, n);
    else if (which == TLS_TO_APP) br_ssl_engine_sendapp_ack(&client.eng, n);
    else br_ssl_engine_recvapp_ack(&client.eng, n);
}

void tls_flush(void) { br_ssl_engine_flush(&client.eng, 0); }
int tls_error(void) { return br_ssl_engine_last_error(&client.eng); }

/* Impronta SHA-256 in esadecimale, per controllare cio' che si scarica. */
/* SHA-256 a pezzi, per i file troppo grandi per stare in memoria tutti insieme (aggiornamenti). */
static br_sha256_context big_sha;
void sha256_start(void) { br_sha256_init(&big_sha); }
void sha256_add(const void *data, int len) { br_sha256_update(&big_sha, data, (size_t)len); }
void sha256_finish_hex(char *out)
{
    u8 h[32];
    int i;
    br_sha256_out(&big_sha, h);
    for (i = 0; i < 32; i++) { out[i * 2] = "0123456789abcdef"[h[i] >> 4]; out[i * 2 + 1] = "0123456789abcdef"[h[i] & 15]; }
    out[64] = 0;
}

void sha256_hex(const void *data, int len, char *out)
{
    br_sha256_context c;
    unsigned char sum[32];
    int i;
    br_sha256_init(&c);
    br_sha256_update(&c, data, (size_t)len);
    br_sha256_out(&c, sum);
    for (i = 0; i < 32; i++) {
        out[i * 2] = "0123456789abcdef"[sum[i] >> 4];
        out[i * 2 + 1] = "0123456789abcdef"[sum[i] & 15];
    }
    out[64] = 0;
}

/* Byte casuali per crypto.getRandomValues: dal processore, se puo'. */
void tls_random(u8 *out, int n)
{
    static unsigned __int64 mix = 0x9E3779B97F4A7C15ull;
    int info[4], has, i;
    __cpuid(info, 1);
    has = (info[2] & (1 << 30)) != 0;
    for (i = 0; i < n; i++) {
        unsigned __int64 v = 0;
        int tries;
        if (!(i & 7)) {
            for (tries = 0; has && tries < 20 && !_rdrand64_step(&v); tries++) ;
            mix ^= v ^ __rdtsc();
            mix ^= mix << 13; mix ^= mix >> 7; mix ^= mix << 17;
        }
        out[i] = (u8)(mix >> ((i & 7) * 8));
    }
}

/* ---------- altre connessioni cifrate (WebSocket): ognuna ha il suo motore ---------- */
typedef struct {
    br_ssl_client_context client;
    br_x509_minimal_context x509;
    unsigned char buffer[BR_SSL_BUFSIZE_BIDI];
} TlsBox;

void *tlsx_new(const char *host)
{
    unsigned __int64 seed[5];
    TlsBox *b;
    if (!get_seed(seed)) return 0;
    b = kmalloc(sizeof(TlsBox));
    if (!b) return 0;
    memset(b, 0, sizeof(TlsBox));
    br_ssl_client_init_full(&b->client, &b->x509, trust_anchors, trust_anchor_count);
    set_time_for(&b->x509);
    br_ssl_engine_set_buffer(&b->client.eng, b->buffer, sizeof(b->buffer), 1);
    br_ssl_engine_inject_entropy(&b->client.eng, seed, sizeof(seed));
    if (!br_ssl_client_reset(&b->client, host, 0)) { kfree(b); return 0; }
    return b;
}
void tlsx_free(void *t) { kfree(t); }
int tlsx_state(void *t)
{
    unsigned s = br_ssl_engine_current_state(&((TlsBox *)t)->client.eng);
    int r = 0;
    if (s & BR_SSL_CLOSED) r |= TLS_CLOSED;
    if (s & BR_SSL_SENDREC) r |= TLS_TO_NET;
    if (s & BR_SSL_RECVREC) r |= TLS_FROM_NET;
    if (s & BR_SSL_SENDAPP) r |= TLS_TO_APP;
    if (s & BR_SSL_RECVAPP) r |= TLS_FROM_APP;
    return r;
}
u8 *tlsx_buffer(void *t, int which, int *len)
{
    br_ssl_engine_context *e = &((TlsBox *)t)->client.eng;
    size_t n = 0;
    unsigned char *p = which == TLS_TO_NET ? br_ssl_engine_sendrec_buf(e, &n)
                     : which == TLS_FROM_NET ? br_ssl_engine_recvrec_buf(e, &n)
                     : which == TLS_TO_APP ? br_ssl_engine_sendapp_buf(e, &n)
                     : br_ssl_engine_recvapp_buf(e, &n);
    *len = (int)n;
    return p;
}
void tlsx_done(void *t, int which, int n)
{
    br_ssl_engine_context *e = &((TlsBox *)t)->client.eng;
    if (which == TLS_TO_NET) br_ssl_engine_sendrec_ack(e, n);
    else if (which == TLS_FROM_NET) br_ssl_engine_recvrec_ack(e, n);
    else if (which == TLS_TO_APP) br_ssl_engine_sendapp_ack(e, n);
    else br_ssl_engine_recvapp_ack(e, n);
}
void tlsx_flush(void *t) { br_ssl_engine_flush(&((TlsBox *)t)->client.eng, 0); }
int tlsx_error(void *t) { return br_ssl_engine_last_error(&((TlsBox *)t)->client.eng); }

void sha1_raw(const void *data, int len, u8 out[20])
{
    br_sha1_context c;
    br_sha1_init(&c);
    br_sha1_update(&c, data, (size_t)len);
    br_sha1_out(&c, out);
}
