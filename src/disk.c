/* Disco dati ATA (PIO, canale primario) e salvataggio del file system.
   SPDX-License-Identifier: MIT

   Settore 0: firma di Tiglio. Poi due copie (A e B) della tabella dei file:
   si scrive sempre sulla piu' vecchia e l'intestazione per ultima, cosi' uno
   spegnimento a meta' lascia intatta la copia precedente.

   Il disco viene formattato solo se il primo MiB e' completamente vuoto:
   un disco con dentro altro non viene mai toccato. */
#include "tiglio.h"

#define IO          0x1F0
#define TABLE_BYTES ((u32)sizeof(fs))
#define TABLE_SECS  ((TABLE_BYTES + 511) / 512)
#define SLOT_SECS   (1 + TABLE_SECS)
#define BLANK_SECS  2048

typedef struct { u32 magic, seq, sum, size; } SlotHeader;
#define SLOT_MAGIC 0x544F4C53u      /* "SLOT" */

static const char signature[8] = {'T','I','G','L','I','O','F','S'};
static u16 sector[256];
static u8 table[((sizeof(File) * FS_FILES + 511) / 512) * 512];
static u32 seq;
static int active;                  /* copia piu' recente */
int disk_state = DISK_NONE;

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

int disk_read(u32 lba, void *out) { return ata_read(lba, out); }
int disk_write(u32 lba, const void *in) { return ata_write(lba, in) && ata_flush(); }

static u32 checksum(const u8 *p, u32 n)
{
    u32 h = 2166136261u;            /* FNV-1a */
    while (n--) h = (h ^ *p++) * 16777619u;
    return h;
}

static u32 slot_lba(int slot) { return 1 + slot * SLOT_SECS; }

int disk_save(void)
{
    SlotHeader *h = (SlotHeader *)sector;
    int slot = !active;
    u32 i;

    if (disk_state != DISK_OK) return 0;
    memset(table, 0, sizeof(table));
    memcpy(table, fs, TABLE_BYTES);
    for (i = 0; i < TABLE_SECS; i++)
        if (!ata_write(slot_lba(slot) + 1 + i, table + i * 512)) goto failed;
    if (!ata_flush()) goto failed;

    memset(sector, 0, sizeof(sector));
    h->magic = SLOT_MAGIC;
    h->seq = seq + 1;
    h->size = TABLE_BYTES;
    h->sum = checksum(table, TABLE_BYTES);
    if (!ata_write(slot_lba(slot), sector) || !ata_flush()) goto failed;
    seq++;
    active = slot;
    return 1;
failed:
    disk_state = DISK_ERROR;
    return 0;
}

/* files: quanti file aveva la tabella quando fu scritta. */
static int load_slot(int slot, SlotHeader *out, u32 files)
{
    u32 i, bytes = files * (u32)sizeof(File), secs = (bytes + 511) / 512;
    if (!ata_read(1 + slot * (1 + secs), sector)) return 0;
    *out = *(SlotHeader *)sector;
    if (out->magic != SLOT_MAGIC || out->size != bytes) return 0;
    for (i = 0; i < secs; i++)
        if (!ata_read(1 + slot * (1 + secs) + 1 + i, table + i * 512)) return 0;
    return checksum(table, bytes) == out->sum;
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

/* Legge i file dal disco. Ritorna 1 se li ha caricati. */
int disk_init(void)
{
    SlotHeader h;
    u32 best_seq = 0;
    int i, slot, best = -1;

    __outbyte(0x3F6, 0x02);                 /* niente interrupt: si usa il polling */
    __outbyte(IO + 6, 0xE0);
    if (!ata_read(0, sector)) return 0;

    for (i = 0; i < 8; i++)
        if (((u8 *)sector)[i] != (u8)signature[i]) break;
    if (i < 8) {
        if (!disk_is_blank()) { disk_state = DISK_FOREIGN; return 0; }
        memset(sector, 0, sizeof(sector));
        memcpy(sector, signature, 8);
        if (ata_write(0, sector) && ata_flush()) disk_state = DISK_OK;
        return 0;
    }

    disk_state = DISK_OK;
    {
        u32 files = FS_FILES;
        for (;;) {
            for (slot = 0; slot < 2; slot++)
                if (load_slot(slot, &h, files) && (best < 0 || h.seq > best_seq)) {
                    best = slot;
                    best_seq = h.seq;
                }
            if (best >= 0 || files == FS_OLD_FILES) break;
            files = FS_OLD_FILES;               /* disco di una versione precedente */
        }
        if (best < 0 || !load_slot(best, &h, files)) return 0;
        memcpy(fs, table, files * sizeof(File));
        /* un disco vecchio si riscrive prima nella seconda copia, che sta
           oltre la vecchia tabella: un'interruzione non perde nulla */
        if (files == FS_OLD_FILES) best = 0;
    }
    for (i = 0; i < FS_FILES; i++) {        /* non fidarsi del contenuto */
        fs[i].name[FS_NAME - 1] = 0;
        fs[i].data[FS_SIZE - 1] = 0;
        if (fs[i].len < 0 || fs[i].len >= FS_SIZE) fs[i].len = str_len(fs[i].data);
    }
    active = best;
    seq = best_seq;
    return 1;
}
