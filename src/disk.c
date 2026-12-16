/* Disco dati ATA (PIO, canale primario) e file system di Tiglio.
   SPDX-License-Identifier: MIT

   Settore 0: firma di Tiglio. Il disco viene formattato solo se il primo MiB e'
   completamente vuoto: un disco con dentro altro non viene mai toccato.

   Due formati:
   - TFS1 (fino alla 0.13, e sui dischi piccoli): due copie A e B di una tabella
     di 64 file da 2 KB, dal settore 1.
   - TFS2 (dalla 0.14, dischi da almeno 64 MB): cartelle e file grandi. Due copie
     A e B della tabella dei nomi dal settore FS2_LBA; i contenuti stanno in pezzi
     contigui dopo. Un file cambiato si scrive sempre in un posto nuovo e la
     tabella per ultima, sulla copia piu' vecchia: uno spegnimento a meta' lascia
     intatto lo stato di prima.
   I settori 1024-16383 sono delle app installate (apps.c), 16384-81919
   dell'aggiornamento del sistema in arrivo (update.c). */
#include "tiglio.h"

#define IO          0x1F0
#define BLANK_SECS  2048

typedef struct { u32 magic, seq, sum, size; } SlotHeader;
#define SLOT_MAGIC 0x544F4C53u      /* "SLOT" */
#define FS2_MAGIC  0x32534654u      /* "TFS2" */

/* ---- TFS1: com'era fino alla 0.13 ---- */
#define V1_FILES 64
#define V1_OLD_FILES 16
#define V1_NAME 24
#define V1_SIZE 2048
typedef struct { int used; char name[V1_NAME]; int len; char data[V1_SIZE]; } FileV1;
#define V1_BYTES ((u32)sizeof(FileV1) * V1_FILES)
#define V1_SECS  ((V1_BYTES + 511) / 512)

/* ---- TFS2 ---- */
typedef struct {
    char name[FS_NAME];
    u32 kind, len, lba, secs, sum, mtime, res[2];
} Entry;                                        /* 128 byte */
#define T2_BYTES ((u32)sizeof(Entry) * FS_FILES)
#define T2_SECS  ((T2_BYTES + 511) / 512)
#define FS2_LBA  81920u
#define DATA_LBA (FS2_LBA + 2 * (1 + T2_SECS))
#define FS2_MIN_SECS (DATA_LBA + 16384u)        /* almeno 8 MB per i contenuti */

static const char signature[8] = {'T','I','G','L','I','O','F','S'};
static u16 sector[256];
static u32 seq;
static int active;                  /* copia piu' recente */
static u32 disk_secs;               /* settori del disco */
int disk_state = DISK_NONE;
int fs_v2;                          /* 1 = TFS2 */
File fs[FS_FILES];

/* pezzi occupati dalla tabella scritta per ultima: non si toccano finche' non c'e' la nuova */
static u32 kept_lba[FS_FILES], kept_secs[FS_FILES];

/* ---------- ATA ---------- */

static int ata_wait(int need_data)
{
    int n;
    for (n = 0; n < 1000000; n++) {
        u8 s = __inbyte(IO + 7);
        if (s == 0xFF) return 0;            /* nessun disco */
        if (s & 0x80) continue;             /* occupato */
        if (s & 0x21) return 0;             /* errore */
        if (!need_data || (s & 0x08)) return 1;
    }
    return 0;
}

static int ata_command(u32 lba, u8 command)
{
    if (!ata_wait(0)) return 0;
    __outbyte(IO + 6, (u8)(0xE0 | ((lba >> 24) & 0x0F)));
    __outbyte(IO + 2, 1);
    __outbyte(IO + 3, (u8)lba);
    __outbyte(IO + 4, (u8)(lba >> 8));
    __outbyte(IO + 5, (u8)(lba >> 16));
    __outbyte(IO + 7, command);
    __inbyte(0x3F6); __inbyte(0x3F6); __inbyte(0x3F6); __inbyte(0x3F6);
    return 1;
}

static int ata_read(u32 lba, void *out)
{
    u16 *p = out;
    int i;
    if (!ata_command(lba, 0x20) || !ata_wait(1)) return 0;
    for (i = 0; i < 256; i++) p[i] = __inword(IO);
    return 1;
}

static int ata_write(u32 lba, const void *in)
{
    const u16 *p = in;
    int i;
    if (!ata_command(lba, 0x30) || !ata_wait(1)) return 0;
    for (i = 0; i < 256; i++) __outword(IO, p[i]);
    return ata_wait(0);
}

static int ata_flush(void)
{
    if (!ata_wait(0)) return 0;
    __outbyte(IO + 7, 0xE7);
    return ata_wait(0);
}

/* quanti settori ha il disco (IDENTIFY), 0 se non si sa */
static u32 ata_size(void)
{
    int i;
    if (!ata_wait(0)) return 0;
    __outbyte(IO + 6, 0xA0);
    __outbyte(IO + 2, 0); __outbyte(IO + 3, 0); __outbyte(IO + 4, 0); __outbyte(IO + 5, 0);
    __outbyte(IO + 7, 0xEC);
    if (__inbyte(IO + 7) == 0 || !ata_wait(1)) return 0;
    for (i = 0; i < 256; i++) sector[i] = __inword(IO);
    return (u32)sector[60] | (u32)sector[61] << 16;
}

int disk_read(u32 lba, void *out) { return ata_read(lba, out); }
int disk_write(u32 lba, const void *in) { return ata_write(lba, in) && ata_flush(); }
int disk_write_fast(u32 lba, const void *in) { return disk_state == DISK_OK && ata_write(lba, in); }   /* poi disk_flush */
int disk_flush(void) { return ata_flush(); }
u32 disk_sectors(void) { return disk_secs; }

static u32 checksum(const u8 *p, u32 n)
{
    u32 h = 2166136261u;            /* FNV-1a */
    while (n--) h = (h ^ *p++) * 16777619u;
    return h;
}

/* ---------- file in memoria ---------- */

static int ensure_cap(File *f, int cap)
{
    char *d;
    if (cap > FS_MAX + 1) return 0;
    if (f->data && f->cap >= cap) return 1;
    if (cap < FS_SIZE) cap = FS_SIZE;
    if (f->cap && cap < f->cap * 3 / 2) cap = f->cap * 3 / 2;
    if (cap > FS_MAX + 1) cap = FS_MAX + 1;
    d = kmalloc((u64)cap);
    if (!d) return 0;
    memset(d, 0, (u64)cap);
    if (f->data) { memcpy(d, f->data, (u64)f->len); kfree(f->data); }
    f->data = d;
    f->cap = cap;
    return 1;
}

/* legge dal disco il contenuto di un file TFS2 */
static int load_data(File *f)
{
    u32 i, n;
    if (f->loaded) return 1;
    if (!ensure_cap(f, f->len + 1)) return 0;
    n = ((u32)f->len + 511) / 512;
    for (i = 0; i < n; i++) {
        if (!ata_read(f->lba + i, sector)) return 0;
        memcpy(f->data + i * 512, sector, (u64)((u32)f->len - i * 512 < 512 ? (u32)f->len - i * 512 : 512));
    }
    f->data[f->len] = 0;
    f->loaded = 1;
    return 1;
}

static void clean_path(const char *in, char *out)
{
    int o = 0;
    while (*in == '/') in++;
    while (*in && o < FS_NAME - 1) {
        if (*in == '/' && (in[1] == '/' || in[1] == 0)) { in++; continue; }
        out[o++] = *in++;
    }
    out[o] = 0;
}

static File *find_raw(const char *name)
{
    int i;
    for (i = 0; i < FS_FILES; i++)
        if (fs[i].used && str_eq(fs[i].name, name)) return &fs[i];
    return 0;
}

File *fs_find(const char *name)
{
    char p[FS_NAME];
    File *f;
    clean_path(name, p);
    f = find_raw(p);
    if (!f || f->dir) return f;
    if (!load_data(f)) return 0;
    if (f->cap < FS_SIZE) ensure_cap(f, FS_SIZE);   /* i vecchi comandi scrivono fino a FS_SIZE */
    return f;
}

static File *new_entry(const char *p, int dir)
{
    int i;
    for (i = 0; i < FS_FILES; i++)
        if (!fs[i].used) {
            File *f = &fs[i];
            memset(f, 0, sizeof(*f));
            str_copy(f->name, p, FS_NAME);
            f->used = 1;
            f->dir = (u8)dir;
            f->loaded = 1;
            f->mtime = clock_now();
            if (!dir && !ensure_cap(f, FS_SIZE)) { f->used = 0; return 0; }
            return f;
        }
    return 0;
}

/* crea le cartelle che mancano sopra a p */
static void make_parents(const char *p)
{
    char part[FS_NAME];
    int i;
    for (i = 0; p[i]; i++)
        if (p[i] == '/') {
            memcpy(part, p, (u64)i);
            part[i] = 0;
            if (!find_raw(part)) new_entry(part, 1);
        }
}

File *fs_create(const char *name)
{
    char p[FS_NAME];
    File *f;
    clean_path(name, p);
    if (!p[0]) return 0;
    f = fs_find(p);
    if (f) return f->dir ? 0 : f;
    if (!fs_v2) {                                   /* disco piccolo: come prima */
        int i, n = 0;
        for (i = 0; p[i]; i++) if (p[i] == '/') return 0;
        if (str_len(p) >= V1_NAME) return 0;
        for (i = 0; i < FS_FILES; i++) if (fs[i].used) n++;
        if (n >= V1_FILES) return 0;
    }
    make_parents(p);
    return new_entry(p, 0);
}

int fs_write(File *f, const void *data, int len)
{
    if (!f || f->dir || len < 0 || len > FS_MAX) return 0;
    if (!fs_v2 && len >= V1_SIZE) return 0;
    if (!ensure_cap(f, len + 1)) return 0;
    if (data != f->data) memmove(f->data, data, (u64)len);
    f->len = len;
    f->data[len] = 0;
    f->mtime = clock_now();
    return 1;
}

int fs_save_file(const char *name, const void *data, int len)
{
    return fs_write(fs_create(name), data, len);
}

int fs_mkdir(const char *name)
{
    char p[FS_NAME];
    File *f;
    if (!fs_v2) return 0;
    clean_path(name, p);
    if (!p[0]) return 0;
    if ((f = find_raw(p))) return f->dir;
    make_parents(p);
    return new_entry(p, 1) != 0;
}

/* p e' dentro la cartella dir (a qualsiasi profondita') */
static int under(const char *p, const char *dir)
{
    int n = str_len(dir);
    if (!n) return 1;
    return !memcmp(p, dir, (u64)n) && p[n] == '/';
}

int fs_remove(const char *name)
{
    char p[FS_NAME];
    int i, n = 0;
    clean_path(name, p);
    if (!p[0]) return 0;
    for (i = 0; i < FS_FILES; i++)
        if (fs[i].used && (str_eq(fs[i].name, p) || under(fs[i].name, p))) {
            if (fs[i].data) kfree(fs[i].data);
            memset(&fs[i], 0, sizeof(File));
            n++;
        }
    return n;
}

int fs_rename(const char *from, const char *to)
{
    char a[FS_NAME], b[FS_NAME];
    int i, la;
    clean_path(from, a);
    clean_path(to, b);
    la = str_len(a);
    if (!a[0] || !b[0] || find_raw(b) || !find_raw(a) || under(b, a)) return 0;
    if (!fs_v2) { for (i = 0; b[i]; i++) if (b[i] == '/') return 0; if (str_len(b) >= V1_NAME) return 0; }
    for (i = 0; i < FS_FILES; i++)
        if (fs[i].used && (str_eq(fs[i].name, a) || under(fs[i].name, a))) {
            char rest[FS_NAME];
            str_copy(rest, fs[i].name + la, FS_NAME);
            if (str_len(b) + str_len(rest) >= FS_NAME) return 0;
            str_copy(fs[i].name, b, FS_NAME);
            str_copy(fs[i].name + str_len(b), rest, FS_NAME - str_len(b));
        }
    make_parents(b);
    return 1;
}

int fs_copy(const char *from, const char *to)
{
    File *a = fs_find(from), *b;
    if (!a || a->dir) return 0;
    b = fs_create(to);
    if (!b || b == a) return 0;
    a = fs_find(from);                      /* fs_create puo' aver spostato nulla, ma si rilegge */
    return fs_write(b, a->data, a->len);
}

/* nome senza cartella */
const char *fs_base(const char *path)
{
    const char *b = path;
    for (; *path; path++) if (*path == '/') b = path + 1;
    return b;
}

/* figli diretti di dir ("" = la cartella principale): cartelle prima, poi in ordine di nome */
int fs_list(const char *dir, int *out, int max)
{
    char d[FS_NAME];
    int i, n = 0, j, nd;
    clean_path(dir, d);
    nd = str_len(d);
    for (i = 0; i < FS_FILES && n < max; i++) {
        const char *p = fs[i].name;
        if (!fs[i].used) continue;
        if (nd) { if (!under(p, d)) continue; p += nd + 1; }
        for (j = 0; p[j] && p[j] != '/'; j++) ;
        if (p[j]) continue;                         /* piu' in basso */
        out[n++] = i;
    }
    for (i = 1; i < n; i++)                         /* in ordine */
        for (j = i; j > 0; j--) {
            File *x = &fs[out[j - 1]], *y = &fs[out[j]];
            int swap = x->dir != y->dir ? y->dir : 0;
            if (x->dir == y->dir) {
                const char *s = fs_base(x->name), *t = fs_base(y->name);
                while (*s && lower(*s) == lower(*t)) { s++; t++; }
                swap = lower(*s) > lower(*t);
            }
            if (!swap) break;
            { int k = out[j]; out[j] = out[j - 1]; out[j - 1] = k; }
        }
    return n;
}

u64 fs_used_bytes(void)
{
    u64 n = 0;
    int i;
    for (i = 0; i < FS_FILES; i++) if (fs[i].used) n += (u64)fs[i].len;
    return n;
}

u64 fs_total_bytes(void)
{
    if (!fs_v2) return (u64)V1_FILES * V1_SIZE;
    return (u64)(disk_secs - DATA_LBA) * 512;
}

/* ---------- TFS1 ---------- */

static u8 *v1_table;                /* V1_SECS settori */

static u32 v1_slot_lba(int slot, u32 secs) { return 1 + slot * (1 + secs); }

static int v1_load_slot(int slot, SlotHeader *out, u32 files)
{
    u32 i, bytes = files * (u32)sizeof(FileV1), secs = (bytes + 511) / 512;
    if (!ata_read(v1_slot_lba(slot, secs), sector)) return 0;
    *out = *(SlotHeader *)sector;
    if (out->magic != SLOT_MAGIC || out->size != bytes) return 0;
    for (i = 0; i < secs; i++)
        if (!ata_read(v1_slot_lba(slot, secs) + 1 + i, v1_table + i * 512)) return 0;
    return checksum(v1_table, bytes) == out->sum;
}

/* carica la tabella TFS1 in fs[]; ritorna 1 se c'era */
static int v1_load(void)
{
    SlotHeader h;
    u32 best_seq = 0, files = V1_FILES;
    int i, slot, best = -1;
    for (;;) {
        for (slot = 0; slot < 2; slot++)
            if (v1_load_slot(slot, &h, files) && (best < 0 || h.seq > best_seq)) { best = slot; best_seq = h.seq; }
        if (best >= 0 || files == V1_OLD_FILES) break;
        files = V1_OLD_FILES;                   /* disco di una versione fino alla 0.7 */
    }
    if (best < 0 || !v1_load_slot(best, &h, files)) return 0;
    for (i = 0; i < (int)files; i++) {
        FileV1 *v = (FileV1 *)v1_table + i;
        File *f;
        if (!v->used) continue;
        v->name[V1_NAME - 1] = 0;
        v->data[V1_SIZE - 1] = 0;
        if (v->len < 0 || v->len >= V1_SIZE) v->len = str_len(v->data);
        f = new_entry(v->name, 0);
        if (f) fs_write(f, v->data, v->len);
    }
    /* un disco con la tabella da 16 si riscrive prima nella seconda copia, che sta oltre la vecchia */
    active = files == V1_OLD_FILES ? 0 : best;
    seq = best_seq;
    return 1;
}

static int v1_save(void)
{
    SlotHeader *h = (SlotHeader *)sector;
    int slot = !active, i, n = 0;
    u32 k;
    memset(v1_table, 0, V1_SECS * 512);
    for (i = 0; i < FS_FILES && n < V1_FILES; i++) {
        FileV1 *v = (FileV1 *)v1_table + n;
        if (!fs[i].used || fs[i].dir || str_len(fs[i].name) >= V1_NAME || fs[i].len >= V1_SIZE) continue;
        if (!load_data(&fs[i])) continue;
        v->used = 1;
        str_copy(v->name, fs[i].name, V1_NAME);
        v->len = fs[i].len;
        memcpy(v->data, fs[i].data, (u64)fs[i].len);
        n++;
    }
    for (k = 0; k < V1_SECS; k++)
        if (!ata_write(v1_slot_lba(slot, V1_SECS) + 1 + k, v1_table + k * 512)) return 0;
    if (!ata_flush()) return 0;
    memset(sector, 0, sizeof(sector));
    h->magic = SLOT_MAGIC;
    h->seq = seq + 1;
    h->size = V1_BYTES;
    h->sum = checksum(v1_table, V1_BYTES);
    if (!ata_write(v1_slot_lba(slot, V1_SECS), sector) || !ata_flush()) return 0;
    seq++;
    active = slot;
    return 1;
}

/* ---------- TFS2 ---------- */

static Entry *table2;               /* T2_SECS settori */

static u32 t2_slot_lba(int slot) { return FS2_LBA + slot * (1 + T2_SECS); }

static int t2_load_slot(int slot, SlotHeader *out)
{
    u32 i;
    if (!ata_read(t2_slot_lba(slot), sector)) return 0;
    *out = *(SlotHeader *)sector;
    if (out->magic != FS2_MAGIC || out->size != T2_BYTES) return 0;
    for (i = 0; i < T2_SECS; i++)
        if (!ata_read(t2_slot_lba(slot) + 1 + i, (u8 *)table2 + i * 512)) return 0;
    return checksum((u8 *)table2, T2_BYTES) == out->sum;
}

static int v2_load(void)
{
    SlotHeader h;
    u32 best_seq = 0;
    int i, slot, best = -1;
    for (slot = 0; slot < 2; slot++)
        if (t2_load_slot(slot, &h) && (best < 0 || h.seq > best_seq)) { best = slot; best_seq = h.seq; }
    if (best < 0 || !t2_load_slot(best, &h)) return 0;
    for (i = 0; i < FS_FILES; i++) {
        Entry *e = &table2[i];
        File *f = &fs[i];
        memset(f, 0, sizeof(*f));
        kept_lba[i] = kept_secs[i] = 0;
        if (!e->kind) continue;
        e->name[FS_NAME - 1] = 0;
        if (!e->name[0] || e->len > FS_MAX || (e->kind == 1 && (e->lba < DATA_LBA || e->lba + e->secs > disk_secs))) continue;
        str_copy(f->name, e->name, FS_NAME);
        f->used = 1;
        f->dir = e->kind == 2;
        f->len = f->dir ? 0 : (int)e->len;
        f->lba = e->lba;
        f->secs = e->secs;
        f->sum = e->sum;
        f->mtime = e->mtime;
        f->loaded = f->dir || !f->len;
        if (!f->dir && !f->len) ensure_cap(f, FS_SIZE);
        if (!f->dir) { kept_lba[i] = e->lba; kept_secs[i] = e->secs; }
    }
    active = best;
    seq = best_seq;
    return 1;
}

static int overlaps(u32 lba, u32 n, u32 a, u32 b) { return b && lba < a + b && a < lba + n; }

/* un posto libero di n settori: non usato ne' dalla tabella in memoria ne' da quella sul disco */
static u32 find_space(u32 n)
{
    u32 at = DATA_LBA;
    int i, moved = 1;
    while (moved) {
        moved = 0;
        if (at + n > disk_secs) return 0;
        for (i = 0; i < FS_FILES; i++) {
            if (fs[i].used && !fs[i].dir && fs[i].lba && overlaps(at, n, fs[i].lba, fs[i].secs)) { at = fs[i].lba + fs[i].secs; moved = 1; }
            if (overlaps(at, n, kept_lba[i], kept_secs[i])) { at = kept_lba[i] + kept_secs[i]; moved = 1; }
        }
    }
    return at;
}

static int v2_save(void)
{
    SlotHeader *h = (SlotHeader *)sector;
    int slot = !active, i;
    u32 k;
    /* 1. i contenuti cambiati, in un posto nuovo */
    for (i = 0; i < FS_FILES; i++) {
        File *f = &fs[i];
        u32 sum, n, at;
        if (!f->used || f->dir || !f->loaded) continue;
        sum = checksum((const u8 *)f->data, (u32)f->len) ^ (u32)f->len;
        if (f->lba && sum == f->sum) continue;
        n = ((u32)f->len + 511) / 512;
        if (!n) n = 1;
        f->lba = 0;                                 /* il posto vecchio resta a quella sul disco */
        at = find_space(n);
        if (!at) return 0;
        for (k = 0; k < n; k++) {
            u32 part = (u32)f->len - k * 512;
            memset(sector, 0, sizeof(sector));
            if (k * 512 < (u32)f->len) memcpy(sector, f->data + k * 512, (u64)(part < 512 ? part : 512));
            if (!ata_write(at + k, sector)) return 0;
        }
        f->lba = at;
        f->secs = n;
        f->sum = sum;
    }
    if (!ata_flush()) return 0;
    /* 2. la tabella, nella copia piu' vecchia */
    memset(table2, 0, T2_SECS * 512);
    for (i = 0; i < FS_FILES; i++) {
        File *f = &fs[i];
        Entry *e = &table2[i];
        if (!f->used) continue;
        str_copy(e->name, f->name, FS_NAME);
        e->kind = f->dir ? 2 : 1;
        e->len = f->dir ? 0 : (u32)f->len;
        e->lba = f->dir ? 0 : f->lba;
        e->secs = f->dir ? 0 : f->secs;
        e->sum = f->sum;
        e->mtime = f->mtime;
    }
    for (k = 0; k < T2_SECS; k++)
        if (!ata_write(t2_slot_lba(slot) + 1 + k, (u8 *)table2 + k * 512)) return 0;
    if (!ata_flush()) return 0;
    memset(sector, 0, sizeof(sector));
    h->magic = FS2_MAGIC;
    h->seq = seq + 1;
    h->size = T2_BYTES;
    h->sum = checksum((u8 *)table2, T2_BYTES);
    if (!ata_write(t2_slot_lba(slot), sector) || !ata_flush()) return 0;
    seq++;
    active = slot;
    for (i = 0; i < FS_FILES; i++) {            /* ora la tabella sul disco e' questa */
        kept_lba[i] = fs[i].used && !fs[i].dir ? fs[i].lba : 0;
        kept_secs[i] = fs[i].used && !fs[i].dir ? fs[i].secs : 0;
    }
    return 1;
}

int disk_save(void)
{
    if (disk_state != DISK_OK) return 0;
    if (fs_v2 ? v2_save() : v1_save()) return 1;
    disk_state = DISK_ERROR;
    return 0;
}

static int disk_is_blank(void)
{
    u32 lba;
    int i;
    for (lba = 0; lba < BLANK_SECS; lba++) {
        if (!ata_read(lba, sector)) return 0;
        for (i = 0; i < 256; i++)
            if (sector[i]) return 0;
    }
    return 1;
}

static void default_folders(void)
{
    static const char *const it[6] = {"Documenti", "Immagini", "Musica", "Progetti", "Download", "Sistema"};
    int i;
    for (i = 0; i < 6; i++) fs_mkdir(it[i]);
}

/* Legge i file dal disco. Ritorna 1 se li ha caricati. Serve kmalloc. */
int disk_init(void)
{
    int i;
    memset(fs, 0, sizeof(fs));
    v1_table = kmalloc(V1_SECS * 512);
    table2 = kmalloc(T2_SECS * 512);
    if (!v1_table || !table2) return 0;

    __outbyte(0x3F6, 0x02);                 /* niente interrupt: si usa il polling */
    __outbyte(IO + 6, 0xE0);
    if (!ata_read(0, sector)) return 0;
    for (i = 0; i < 8; i++)
        if (((u8 *)sector)[i] != (u8)signature[i]) break;
    if (i < 8) {
        if (!disk_is_blank()) { disk_state = DISK_FOREIGN; return 0; }
        memset(sector, 0, sizeof(sector));
        memcpy(sector, signature, 8);
        if (!ata_write(0, sector) || !ata_flush()) return 0;
        disk_state = DISK_OK;
        disk_secs = ata_size();
        fs_v2 = disk_secs >= FS2_MIN_SECS;
        if (fs_v2) default_folders();
        return 0;
    }
    disk_state = DISK_OK;
    disk_secs = ata_size();
    if (disk_secs >= FS2_MIN_SECS && v2_load()) { fs_v2 = 1; return 1; }
    i = v1_load();
    if (disk_secs >= FS2_MIN_SECS) {        /* disco grande: si passa a TFS2, la vecchia tabella resta li' */
        fs_v2 = 1;
        active = 1;                         /* si scrive per prima la copia A */
        seq = 0;
        default_folders();
        if (!v2_save()) { fs_v2 = 0; return i; }
        return 1;
    }
    return i;
}
