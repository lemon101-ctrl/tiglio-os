/* Aggiornamenti automatici. Ogni tanto si legge update.txt dall'ultima
   versione pubblicata su GitHub; se e' piu' nuova si scaricano i pezzi del
   sistema (640 KB l'uno, ognuno con la sua impronta SHA-256), si scrivono sul
   disco dati dal settore UPD_LBA + 1 e alla fine si controlla l'impronta del
   tutto. Solo allora l'intestazione dice "pronto": al prossimo avvio boot.c
   carica la versione nuova, e se non parte per tre volte torna a quella di
   prima. Nessun dato viene inviato: si scaricano solo file pubblici.
   SPDX-License-Identifier: MIT */
#include "tiglio.h"

#define BASE "https://github.com/lemon101-ctrl/tiglio-os/releases/"
#define PARTS_MAX 64

enum { U_IDLE, U_MANIFEST, U_PART, U_WAITPART, U_WRITE, U_DONE, U_FAILED };
static int state, part, parts, size, number, written, write_at, write_len, manual;
static char version[16], sha_all[65], part_sha[PARTS_MAX][65], tag[24];
static u8 *chunk;
static u64 next_check = 3000;             /* 30 secondi dopo l'accensione */
static char status[96];

static void set_status(const char *it, const char *en) { str_copy(status, T(it, en), sizeof(status)); }

static int read_header(UpdateHeader *h)
{
    static u8 sec[512];
    if (disk_state != DISK_OK || !disk_read(UPD_LBA, sec)) return 0;
    memcpy(h, sec, sizeof(*h));
    return !memcmp(h->magic, "TIGUPD01", 8);
}

static int write_header(const UpdateHeader *h)
{
    static u8 sec[512];
    memset(sec, 0, sizeof(sec));
    memcpy(sec, h, sizeof(*h));
    return disk_write(UPD_LBA, sec);
}

/* All'avvio: se sta girando la versione appena installata, l'aggiornamento e' riuscito. */
void update_boot_check(void)
{
    UpdateHeader h;
    if (!read_header(&h) || (h.state != 1 && h.state != 2)) return;
    if ((int)h.number == TIGLIO_VERSION_NUM) {         /* sta girando la versione del disco dati: e' partita bene */
        int fresh = h.state == 1;
        h.state = 2;
        h.attempts = 0;
        write_header(&h);
        if (fresh) notify(T("Tiglio OS aggiornato", "Tiglio OS updated"), T("Ora stai usando la versione " TIGLIO_VERSION, "You are now on version " TIGLIO_VERSION));
    } else if ((int)h.number > TIGLIO_VERSION_NUM && h.attempts >= 3) {
        h.state = 3;
        write_header(&h);
        notify(T("Aggiornamento non riuscito", "Update failed"), T("La versione nuova non partiva: resta quella di prima", "The new version would not start: kept the old one"));
    }
}

static int number_of(const char *v)       /* "0.15" -> 15, "1.2" -> 1002 */
{
    int a = 0, b = 0;
    while (*v >= '0' && *v <= '9') a = a * 10 + *v++ - '0';
    if (*v == '.') v++;
    while (*v >= '0' && *v <= '9') b = b * 10 + *v++ - '0';
    return a * 1000 + b;
}

static const char *field(const char *text, int len, const char *key, char *out, int max)
{
    int i, k = str_len(key);
    for (i = 0; i + k < len; i++)
        if ((i == 0 || text[i - 1] == '\n') && !memcmp(text + i, key, (u64)k) && text[i + k] == ' ') {
            int n = 0;
            i += k + 1;
            while (i < len && text[i] != '\n' && text[i] != '\r' && n < max - 1) out[n++] = text[i++];
            out[n] = 0;
            return out;
        }
    out[0] = 0;
    return 0;
}

static void fail(const char *it, const char *en)
{
    state = U_FAILED;
    set_status(it, en);
    if (manual) notify(T("Aggiornamenti", "Updates"), status);
    manual = 0;
    next_check = ticks + 100 * 60 * 60 * 6;
}

static void fetch_part(void);

static void got_part(int ok, u8 *data, int len)
{
    char sum[65];
    int expect = part < parts - 1 ? 655360 : size - 655360 * (parts - 1);
    if (!ok || len != expect) { fail("Scaricamento dell'aggiornamento interrotto", "Update download interrupted"); return; }
    sha256_hex(data, len, sum);
    if (!str_eq(sum, part_sha[part])) { fail("Un pezzo dell'aggiornamento non torna: scartato", "An update piece did not match: discarded"); return; }
    if (!chunk) chunk = kmalloc(655360 + 512);
    if (!chunk) { fail("Memoria esaurita", "Out of memory"); return; }
    memcpy(chunk, data, (u64)len);
    memset(chunk + len, 0, 512);
    sha256_add(chunk, len);
    write_len = len;
    write_at = 0;
    state = U_WRITE;
}

static void fetch_part(void)
{
    char url[160], num[8];
    str_copy(url, BASE "download/", 160);
    str_copy(url + str_len(url), tag, 24);
    str_copy(url + str_len(url), "/BOOTX64.part", 16);
    str_num(num, (u64)part, 2);
    str_copy(url + str_len(url), num, 8);
    state = web_fetch(url, got_part) ? U_PART : U_WAITPART;    /* rete occupata: si riprova dopo */
}

static void got_manifest(int ok, u8 *data, int len)
{
    char buf[80], key[12];
    int i;
    UpdateHeader h;
    if (!ok) { fail("Non riesco a controllare gli aggiornamenti", "Cannot check for updates"); return; }
    if (!field((const char *)data, len, "tiglio-update", buf, sizeof(buf)) || !field((const char *)data, len, "version", version, sizeof(version))) {
        fail("Risposta degli aggiornamenti non valida", "Invalid update answer");
        return;
    }
    number = number_of(version);
    field((const char *)data, len, "size", buf, sizeof(buf));
    for (size = 0, i = 0; buf[i] >= '0' && buf[i] <= '9'; i++) size = size * 10 + buf[i] - '0';
    field((const char *)data, len, "sha256", sha_all, sizeof(sha_all));
    field((const char *)data, len, "parts", buf, sizeof(buf));
    for (parts = 0, i = 0; buf[i] >= '0' && buf[i] <= '9'; i++) parts = parts * 10 + buf[i] - '0';
    str_copy(tag, "v", 2);
    str_copy(tag + 1, version, 20);
    if (number <= TIGLIO_VERSION_NUM) {
        state = U_IDLE;
        set_status("Tiglio OS e' aggiornato", "Tiglio OS is up to date");
        if (manual) notify(T("Aggiornamenti", "Updates"), status);
        manual = 0;
        next_check = ticks + 100 * 60 * 60 * 6;
        return;
    }
    if (read_header(&h) && h.number == (u32)number && (h.state == 1 || h.state == 2 || h.state == 3)) {   /* gia' pronto, installato o scartato */
        state = U_IDLE;
        if (h.state != 3) set_status("Aggiornamento pronto: riavvia per installarlo", "Update ready: restart to install it");
        next_check = ticks + 100 * 60 * 60 * 6;
        return;
    }
    if (size <= 0 || size > (int)UPD_MAX_SECS * 512 || parts <= 0 || parts > PARTS_MAX || parts != (size + 655359) / 655360 || str_len(sha_all) != 64) {
        fail("Aggiornamento non valido", "Invalid update");
        return;
    }
    if (disk_state != DISK_OK || disk_sectors() < UPD_LBA + 1 + (u32)(size + 511) / 512) {
        fail("Per aggiornare serve il disco dati da 512 MB", "Updating needs the 512 MB data disk");
        return;
    }
    for (i = 0; i < parts; i++) {
        str_copy(key, "part", 5);
        str_num(key + 4, (u64)i, 2);
        if (!field((const char *)data, len, key, part_sha[i], 65) || str_len(part_sha[i]) != 64) { fail("Aggiornamento non valido", "Invalid update"); return; }
    }
    memset(&h, 0, sizeof(h));                        /* si scrive sopra: prima si toglie il "pronto" */
    memcpy(h.magic, "TIGUPD01", 8);
    write_header(&h);
    sha256_start();
    part = 0;
    written = 0;
    notify(T("Aggiornamento disponibile", "Update available"), T("Scarico Tiglio OS in sottofondo", "Downloading Tiglio OS in the background"));
    fetch_part();
}

static void finish(void)
{
    char sum[65];
    UpdateHeader h;
    sha256_finish_hex(sum);
    if (!str_eq(sum, sha_all)) { fail("L'aggiornamento non torna: scartato", "The update did not match: discarded"); return; }
    memset(&h, 0, sizeof(h));
    memcpy(h.magic, "TIGUPD01", 8);
    h.number = (u32)number;
    h.size = (u32)size;
    h.state = 1;
    str_copy(h.version, version, 16);
    str_copy(h.sha, sha_all, 65);
    if (!write_header(&h)) { fail("Errore del disco", "Disk error"); return; }
    state = U_DONE;
    set_status("Aggiornamento pronto: riavvia per installarlo", "Update ready: restart to install it");
    notify(T("Aggiornamento pronto", "Update ready"), T("Si installa da solo al prossimo riavvio", "It installs itself at the next restart"));
    if (chunk) { kfree(chunk); chunk = 0; }
}

void update_check_now(void)
{
    if (state == U_PART || state == U_WRITE || state == U_MANIFEST) return;
    manual = 1;
    next_check = 0;
    state = U_IDLE;
}

void update_poll(void)
{
    if (state == U_WRITE) {                          /* 256 settori per volta: il desktop resta fluido */
        int k;
        for (k = 0; k < 256 && write_at < write_len; k++, write_at += 512)
            if (!disk_write_fast(UPD_LBA + 1 + (u32)(written + write_at) / 512, chunk + write_at)) { fail("Errore del disco", "Disk error"); return; }
        if (write_at < write_len) return;
        disk_flush();
        written += write_len;
        part++;
        if (part == parts) finish();
        else fetch_part();
        return;
    }
    if (state == U_WAITPART) { if (!web_fetch_busy()) fetch_part(); return; }
    if (state == U_FAILED && ticks >= next_check) state = U_IDLE;
    if (state != U_IDLE || (!auto_update && !manual) || ticks < next_check || !net_ip() || web_fetch_busy()) return;
    if (web_fetch(BASE "latest/download/update.txt", got_manifest)) {
        state = U_MANIFEST;
        set_status("Controllo gli aggiornamenti\342\200\246", "Checking for updates\342\200\246");
    }
}

/* Nella barra in alto, solo mentre scarica. */
const char *update_state_text(void)
{
    static char t[48];
    if (state != U_PART && state != U_WRITE && state != U_WAITPART) return "";
    str_copy(t, T("Aggiorno a ", "Updating to "), 16);
    str_copy(t + str_len(t), version, 16);
    return t;
}

int update_progress(void)
{
    int got = written + (state == U_PART ? web_fetch_bytes() : state == U_WRITE ? write_at : 0);
    return size > 0 ? (int)((long long)got * 1000 / size) : 0;
}

const char *update_status_line(void)
{
    if (state == U_PART || state == U_WRITE || state == U_WAITPART) {
        static char t[64];
        str_copy(t, update_state_text(), 32);
        str_copy(t + str_len(t), ": ", 3);
        str_num(t + str_len(t), (u64)(update_progress() / 10), 1);
        str_copy(t + str_len(t), "%", 2);
        return t;
    }
    if (status[0]) return status;
    return T("Tiglio OS " TIGLIO_VERSION, "Tiglio OS " TIGLIO_VERSION);
}
