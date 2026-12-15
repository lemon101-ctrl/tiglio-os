/* Audio: driver Intel High Definition Audio (la scheda audio di quasi tutti i
   PC dal 2004). Prepara il codec (convertitore, mixer, uscita su altoparlanti
   e cuffie) e suona 48 kHz, 16 bit, stereo da un buffer circolare in cui
   programmi e sistema mescolano i loro suoni.
   SPDX-License-Identifier: MIT */
#include "tiglio.h"

#define FRAMES   16384                  /* 341 ms nel buffer della scheda */
#define PARTS    4
#define LATENCY  960                    /* 20 ms davanti a cio' che si sente */
#define FORMAT   0x0011                 /* 48 kHz, 16 bit, 2 canali */

static volatile u8 *hda;
static __declspec(align(128)) u32 corb[256];
static __declspec(align(128)) u64 rirb[256];
/* Elenco dei blocchi: 16 byte l'uno (indirizzo, lunghezza, avviso). Un array di
   numeri, perche' align su una struct anonima allineerebbe ogni elemento a 128. */
static __declspec(align(128)) u32 bdl[PARTS * 4];
static __declspec(align(4096)) short ring[FRAMES * 2];
static int corb_wp, rirb_rp, immediate, codec = -1, stream_base, ready;
static int wp, last_play, outputs, dacs, tag = 1;
static u16 vendor_id, device_id;
static u32 codec_id;
static u8 trail[16];                    /* nodi impostati, per il comando audio */
static int trail_n;
static void note(int nid) { if (trail_n < 16) trail[trail_n++] = (u8)nid; }
int audio_volume = 80;                  /* 0-100, dalle Impostazioni */

static u8  r8(int o) { return *(volatile u8 *)(hda + o); }
static u16 r16(int o) { return *(volatile u16 *)(hda + o); }
static u32 r32(int o) { return *(volatile u32 *)(hda + o); }
static void w8(int o, u8 v) { *(volatile u8 *)(hda + o) = v; }
static void w16(int o, u16 v) { *(volatile u16 *)(hda + o) = v; }
static void w32(int o, u32 v) { *(volatile u32 *)(hda + o) = v; }

static void delay_us(int us) { while (us-- > 0) __outbyte(0x80, 0); }   /* ~1 microsecondo a scrittura */

/* Manda un comando al codec e aspetta la risposta; 0xffffffff se non arriva. */
static u32 command(int nid, u32 verb)
{
    u32 c = (u32)codec << 28 | (u32)nid << 20 | (verb & 0xfffff);
    int t;
    if (!immediate) {
        corb_wp = (corb_wp + 1) & 255;
        corb[corb_wp] = c;
        w16(0x48, (u16)corb_wp);
        for (t = 0; t < 20000; t++) {
            if ((r16(0x58) & 255) != rirb_rp) {
                rirb_rp = (rirb_rp + 1) & 255;
                return (u32)rirb[rirb_rp];
            }
            delay_us(1);
        }
        immediate = 1;                  /* le code non rispondono: si prova l'altra strada */
    }
    for (t = 0; t < 2000 && (r16(0x68) & 1); t++) delay_us(1);
    w32(0x60, c);
    w16(0x68, 2);                       /* azzera "risposta valida" */
    w16(0x68, 1);
    for (t = 0; t < 20000; t++) {
        if ((r16(0x68) & 3) == 2) return r32(0x64);
        delay_us(1);
    }
    return 0xffffffff;
}

static u32 param(int nid, int id) { return command(nid, 0xf0000 | id); }

/* ---------- percorso dal convertitore all'uscita ---------- */

static u32 afg_out_amp;
static u8 visited[128];

static void unmute_out(int nid)
{
    u32 caps = param(nid, 0x12), steps;
    if (!caps) caps = afg_out_amp;
    steps = caps & 0x7f;                /* "offset" = 0 dB */
    command(nid, 0x3b000 | steps);
}

static int connection(int nid, int i)
{
    u32 len = param(nid, 0x0e), v;
    if ((int)(len & 0x7f) <= i) return -1;
    if (len & 0x80) {                   /* elenco lungo: 2 voci da 16 bit */
        v = command(nid, 0xf0200 | (i & ~1));
        return (int)((v >> ((i & 1) * 16)) & 0x7fff);
    }
    v = command(nid, 0xf0200 | (i & ~3));
    return (int)((v >> ((i & 3) * 8)) & 0xff);
}

static int route(int nid, int depth)
{
    u32 caps, type;
    int i, n;
    if (nid <= 0 || nid >= 128 || depth > 6 || visited[nid]) return 0;
    caps = param(nid, 0x09);
    type = (caps >> 20) & 15;
    command(nid, 0x70500);              /* accesa (D0) */
    if (type == 0) {                    /* convertitore digitale-analogico */
        command(nid, 0x70600 | (u32)tag << 4);      /* flusso, canale 0 */
        note(nid);
        command(nid, 0x20000 | FORMAT);
        if (caps & 4) unmute_out(nid);
        dacs++;
        return 1;
    }
    if (type != 2 && type != 3 && type != 4) return 0;
    visited[nid] = 1;
    n = (int)(param(nid, 0x0e) & 0x7f);
    for (i = 0; i < n && i < 16; i++) {
        int next = connection(nid, i);
        if (next > 0 && route(next, depth + 1)) {
            if (type == 2) {            /* mixer: si apre l'ingresso usato */
                u32 in = param(nid, 0x0d);
                command(nid, 0x37000 | (u32)i << 8 | (in & 0x7f));
            } else command(nid, 0x70100 | (u32)i);
            if (caps & 4) unmute_out(nid);
            visited[nid] = 0;
            return 1;
        }
    }
    visited[nid] = 0;
    return 0;
}

static void setup_codec(void)
{
    u32 nodes = param(0, 0x04);
    int start = (int)((nodes >> 16) & 0xff), count = (int)(nodes & 0xff), f;
    for (f = start; f < start + count; f++) {
        u32 sub, pin;
        int s, n, nid;
        if ((param(f, 0x05) & 0xff) != 1) continue;     /* solo il gruppo audio */
        command(f, 0x70500);
        delay_us(2000);
        afg_out_amp = param(f, 0x12);
        sub = param(f, 0x04);
        s = (int)((sub >> 16) & 0xff);
        n = (int)(sub & 0xff);
        for (nid = s; nid < s + n && nid < 128; nid++) {
            u32 caps = param(nid, 0x09), config, device, link;
            if (((caps >> 20) & 15) != 4) continue;
            pin = param(nid, 0x0c);
            if (!(pin & 0x10)) continue;                /* non puo' fare uscire suono */
            config = command(nid, 0xf1c00);
            link = config >> 30;
            device = (config >> 20) & 15;
            if (link == 1 || (device > 2 && device != 5)) continue;   /* scollegata o non un'uscita audio */
            command(nid, 0x70500);
            memset(visited, 0, sizeof(visited));
            if (!route(nid, 0)) continue;
            command(nid, 0x70700 | (pin & 8 ? 0xc0 : 0x40));         /* uscita accesa (e cuffie) */
            if (pin & 0x10000) command(nid, 0x70c02);                 /* amplificatore esterno */
            if (caps & 4) unmute_out(nid);
            outputs++;
            note(100 + nid);
        }
        return;
    }
}

/* ---------- avvio ---------- */

static int map_registers(const PciDevice *d)
{
    u32 bar = pci_read(d, 0x10);
    u64 phys = bar & ~15u;
    if (bar & 1) return 0;
    if ((bar & 6) == 4) phys |= (u64)pci_read(d, 0x14) << 32;
    if (!phys || !paging_identity(phys)) return 0;
    hda = (volatile u8 *)phys;
    return 1;
}

void audio_init(void)
{
    const PciDevice *d = 0;
    int i, t;
    u16 states;
    for (i = 0; i < pci_count; i++)
        if (pci_devices[i].class_id == 4 && pci_devices[i].subclass == 3) { d = &pci_devices[i]; break; }
    if (!d) return;
    vendor_id = d->vendor;
    device_id = d->device;
    pci_write(d, 0x04, pci_read(d, 0x04) | 6);           /* memoria e DMA */
    if (d->vendor == 0x8086) pci_write(d, 0x44, pci_read(d, 0x44) & ~7u);
    if (!map_registers(d)) return;

    w32(0x08, r32(0x08) & ~1u);                          /* reset del controller */
    for (t = 0; t < 1000 && (r32(0x08) & 1); t++) delay_us(10);
    delay_us(200);
    w32(0x08, r32(0x08) | 1);
    for (t = 0; t < 1000 && !(r32(0x08) & 1); t++) delay_us(10);
    if (!(r32(0x08) & 1)) return;
    delay_us(2000);                                      /* i codec si presentano */
    states = r16(0x0e);
    for (i = 0; i < 15; i++) if (states & (1 << i)) { codec = i; break; }
    if (codec < 0) return;

    w8(0x4c, 0);                                         /* code dei comandi */
    w8(0x5c, 0);
    delay_us(100);
    if (r8(0x4e) & 0x40) w8(0x4e, 2);
    if (r8(0x5e) & 0x40) w8(0x5e, 2);
    w32(0x40, (u32)(u64)corb);
    w32(0x44, (u32)((u64)corb >> 32));
    w16(0x4a, 0x8000);
    for (t = 0; t < 1000 && !(r16(0x4a) & 0x8000); t++) delay_us(1);
    w16(0x4a, 0);
    for (t = 0; t < 1000 && (r16(0x4a) & 0x8000); t++) delay_us(1);
    w16(0x48, 0);
    corb_wp = 0;
    w32(0x50, (u32)(u64)rirb);
    w32(0x54, (u32)((u64)rirb >> 32));
    w16(0x58, 0x8000);
    w16(0x5a, 1);
    rirb_rp = 0;
    w8(0x4c, 2);
    w8(0x5c, 2);
    delay_us(100);
    if ((r8(0x4e) & 3) != 2 || (r8(0x5e) & 3) != 2) immediate = 1;

    {   /* il primo flusso di uscita viene dopo quelli d'ingresso; la sua etichetta
           e' il suo numero (VirtualBox li confonde, l'hardware vero accetta 1-15) */
        u16 caps = r16(0x00);
        int in_streams = (caps >> 8) & 15, out_streams = (caps >> 12) & 15;
        if (!out_streams) return;
        stream_base = 0x80 + 0x20 * in_streams;
        tag = in_streams ? in_streams : 1;
    }
    codec_id = param(0, 0x00);
    if (codec_id == 0xffffffff || !codec_id) return;
    setup_codec();
    if (!outputs) return;

    w8(stream_base, 0);
    w8(stream_base, 1);                                  /* reset del flusso */
    for (t = 0; t < 1000 && !(r8(stream_base) & 1); t++) delay_us(1);
    w8(stream_base, 0);
    for (t = 0; t < 1000 && (r8(stream_base) & 1); t++) delay_us(1);
    memset(ring, 0, sizeof(ring));
    for (i = 0; i < PARTS; i++) {
        u64 at = (u64)ring + (u64)i * sizeof(ring) / PARTS;
        bdl[i * 4] = (u32)at;
        bdl[i * 4 + 1] = (u32)(at >> 32);
        bdl[i * 4 + 2] = sizeof(ring) / PARTS;
        bdl[i * 4 + 3] = 1;                 /* fine blocco: serve ad alcune schede */
    }
    w32(stream_base + 0x08, sizeof(ring));
    w16(stream_base + 0x0c, PARTS - 1);                  /* ultimo blocco */
    w16(stream_base + 0x12, FORMAT);
    w32(stream_base + 0x18, (u32)(u64)bdl);
    w32(stream_base + 0x1c, (u32)((u64)bdl >> 32));
    w8(stream_base + 3, 0x1c);                           /* azzera gli stati */
    w32(stream_base, (u32)tag << 20 | 2);                /* etichetta e via, in una scrittura */
    wp = LATENCY;
    ready = 1;
}

/* ---------- mixer ---------- */

static int play_position(void) { return (int)((r32(stream_base + 4) / 4) % FRAMES); }

/* Dal timer: cancella cio' che e' gia' stato suonato, cosi' non si ripete. */
void audio_tick(void)
{
    int play, n;
    if (!ready) return;
    play = play_position();
    n = (play - last_play + FRAMES) % FRAMES;
    while (n--) {
        ring[last_play * 2] = ring[last_play * 2 + 1] = 0;
        last_play = (last_play + 1) % FRAMES;
    }
    if ((wp - play + FRAMES) % FRAMES > FRAMES - 2048)   /* chi scrive e' rimasto indietro */
        wp = (play + LATENCY) % FRAMES;
}

int audio_ready(void) { return ready; }

/* Per il comando audio: dove sta suonando la scheda e lo stato del flusso. */
void audio_debug(char *out)
{
    char n[16];
    out[0] = 0;
    if (!ready) return;
    str_copy(out, "LPIB ", 6);
    str_num(n, r32(stream_base + 4), 1);
    str_copy(out + str_len(out), n, 16);
    str_copy(out + str_len(out), "  CTL ", 7);
    str_num(n, r32(stream_base) & 0xffffff, 1);
    str_copy(out + str_len(out), n, 16);
    str_copy(out + str_len(out), "  LVI ", 7);
    str_num(n, r16(stream_base + 0x0c), 1);
    str_copy(out + str_len(out), n, 16);
    str_copy(out + str_len(out), immediate ? " imm" : " corb", 6);
    {
        int i;
        for (i = 0; i < trail_n && str_len(out) < 52; i++) {
            str_copy(out + str_len(out), " ", 2);
            str_num(n, trail[i], 1);
            str_copy(out + str_len(out), n, 4);
        }
    }
}

/* Frame che si possono ancora scrivere (fino a circa 300 ms avanti). */
int audio_space(void)
{
    int ahead;
    if (!ready) return -1;
    audio_tick();
    ahead = (wp - play_position() + FRAMES) % FRAMES;
    return ahead > FRAMES - 2048 ? 0 : FRAMES - 2048 - ahead;
}

static void mix_at(int at, const short *frames, int count)
{
    int i, k, v;
    for (i = 0; i < count; i++) {
        int p = ((at + i) % FRAMES) * 2;
        for (k = 0; k < 2; k++) {
            v = ring[p + k] + frames[i * 2 + k] * audio_volume / 100;
            ring[p + k] = (short)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
        }
    }
}

/* Aggiunge suono stereo (sinistro, destro, ...) dopo cio' che e' gia' in coda. */
int audio_write(const short *frames, int count)
{
    int space = audio_space();
    if (space <= 0) return 0;
    if (count > space) count = space;
    mix_at(wp, frames, count);
    wp = (wp + count) % FRAMES;
    return count;
}

/* Suono di sistema: si mescola subito, sopra a quello dei programmi. */
void audio_effect(const short *frames, int count)
{
    if (!ready) return;
    if (count > FRAMES / 2) count = FRAMES / 2;
    mix_at((play_position() + LATENCY) % FRAMES, frames, count);
}

/* Descrizione per hw e Impostazioni. */
void audio_text(char *out)
{
    static const char hex[] = "0123456789abcdef";
    int i;
    if (!hda && !vendor_id) { str_copy(out, T("Audio: nessuna scheda HD Audio", "Audio: no HD Audio card"), 60); return; }
    str_copy(out, "Audio: HD Audio ", 20);
    for (i = 3; i >= 0; i--) out[str_len(out) + 1] = 0, out[str_len(out)] = hex[(vendor_id >> (i * 4)) & 15];
    str_copy(out + str_len(out), ":", 2);
    for (i = 3; i >= 0; i--) out[str_len(out) + 1] = 0, out[str_len(out)] = hex[(device_id >> (i * 4)) & 15];
    if (ready) {
        str_copy(out + str_len(out), T(", pronto", ", ready"), 12);
    } else if (codec < 0) str_copy(out + str_len(out), T(", nessun codec", ", no codec"), 16);
    else str_copy(out + str_len(out), T(", uscita non trovata", ", no output found"), 22);
}

/* ---------- suoni del sistema ---------- */

static short chime[48000 * 2 * 16 / 100];  /* 0,16 s: due note */

static int sine(u32 phase)                /* -32767..32767, approssimazione di Bhaskara */
{
    int x = (int)(phase >> 16), half = x >= 32768;
    long long q;
    if (half) x -= 32768;
    q = (long long)x * (32768 - x);
    x = (int)(16 * q * 32767 / (5LL * 32768 * 32768 - 4 * q));
    return half ? -x : x;
}

void audio_chime(void)
{
    static int made;
    if (!ready) return;
    if (!made) {
        int i, n = (int)(sizeof(chime) / 4);
        u32 a = 0, b = 0;
        for (i = 0; i < n; i++) {
            int env = i < 240 ? i * 100 / 240 : 100 * (n - i) / (n - 240);
            int second = i > n * 45 / 100;
            int v;
            a += 78741067u;                      /* 880 Hz: f * 2^32 / 48000 */
            b += 105137220u;                     /* 1175 Hz */
            v = (second ? sine(b) : sine(a)) * env / 100 / 5;
            chime[i * 2] = chime[i * 2 + 1] = (short)v;
        }
        made = 1;
    }
    audio_effect(chime, (int)(sizeof(chime) / 4));
}
