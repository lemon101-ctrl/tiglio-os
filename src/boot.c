/* Bootloader UEFI: prende lo schermo e la mappa di memoria, poi lascia il
   firmware e passa il controllo al kernel. SPDX-License-Identifier: MIT */
#include "tiglio.h"

typedef u64 Status;
typedef struct { u64 sig; u32 rev, size, crc, res; } TableHeader;
typedef struct { u32 a; u16 b, c; u8 d[8]; } Guid;

typedef struct {
    u32 version, width, height, format, masks[4], pitch;
} GopInfo;
typedef struct {
    u32 max_mode, mode;
    GopInfo *info;
    u64 info_size;
    u64 fb_base, fb_size;
} GopMode;
typedef struct Gop {
    Status (*query)(struct Gop *, u32, u64 *, GopInfo **);
    Status (*set)(struct Gop *, u32);
    void *blt;
    GopMode *mode;
} Gop;

typedef struct {
    TableHeader hdr;
    void *fn[44];
} BootServices;
typedef struct {
    TableHeader hdr;
    void *fn[14];
} RuntimeServices;
typedef struct {
    TableHeader hdr;
    void *vendor;
    u64 revision;
    void *con_in_h, *con_in, *con_out_h, *con_out, *err_h, *err;
    RuntimeServices *runtime;
    BootServices *boot;
} SystemTable;

typedef Status (*GetMemoryMapFn)(u64 *, void *, u64 *, u64 *, u32 *);
typedef Status (*ExitBootFn)(void *, u64);
typedef Status (*LocateFn)(Guid *, void *, void **);
typedef Status (*WatchdogFn)(u64, u64, u64, void *);

static u8 map[64 * 1024];
static BootInfo info;

/* ---------- aggiornamento in attesa sul disco dati ----------
   Se sul disco dati c'e' una versione piu' nuova, scaricata e controllata dal
   sistema (update.c), la si carica al posto di questa. Prima si conta il
   tentativo: se la versione nuova non riesce ad avviarsi tre volte, si resta
   su questa. */
typedef struct {
    u32 media_id;
    u8 removable, present, logical, read_only, write_caching;
    u32 block_size, io_align;
    u64 last_block;
} BlockMedia;
typedef struct BlockIo {
    u64 revision;
    BlockMedia *media;
    Status (*reset)(struct BlockIo *, u8);
    Status (*read)(struct BlockIo *, u32, u64, u64, void *);
    Status (*write)(struct BlockIo *, u32, u64, u64, void *);
    Status (*flush)(struct BlockIo *);
} BlockIo;
typedef Status (*LocateBufferFn)(u32, Guid *, void *, u64 *, void ***);
typedef Status (*HandleProtocolFn)(void *, Guid *, void **);
typedef Status (*AllocPoolFn)(u32, u64, void **);
typedef Status (*LoadImageFn)(u8, void *, void *, void *, u64, void **);
typedef Status (*StartImageFn)(void *, u64 *, u16 **);

static int same(const u8 *a, const char *b, int n) { while (n--) if (*a++ != (u8)*b++) return 0; return 1; }


static void try_update(void *image, SystemTable *st)
{
    Guid block_guid = {0x964e5b21, 0x6459, 0x11d2, {0x8e,0x39,0x00,0xa0,0xc9,0x69,0x72,0x3b}};
    void **handles = 0, *loaded = 0;
    u64 count = 0, i;
    u8 *sector = 0, *data = 0;
    if (((AllocPoolFn)st->boot->fn[5])(2, 4096, (void **)&sector) || !sector) return;
    if (((LocateBufferFn)st->boot->fn[36])(2, &block_guid, 0, &count, &handles) || !handles) return;
    for (i = 0; i < count; i++) {
        BlockIo *b = 0;
        UpdateHeader *h = (UpdateHeader *)sector;
        u32 secs, k;
        if (((HandleProtocolFn)st->boot->fn[16])(handles[i], &block_guid, (void **)&b) || !b || !b->media) continue;
        if (b->media->logical || !b->media->present || b->media->block_size != 512 || b->media->last_block < UPD_LBA + 2) continue;
        if (b->read(b, b->media->media_id, UPD_LBA, 512, sector) || !same(sector, "TIGUPD01", 8)) continue;   /* il disco dati */
        /* 1 = appena scaricata, 2 = gia' partita bene: si carica in tutti e due i casi; il sistema
           azzera i tentativi a ogni avvio riuscito, quindi tre avvii falliti di fila riportano a questa */
        if ((h->state != 1 && h->state != 2) || (int)h->number <= TIGLIO_VERSION_NUM || h->attempts >= 3 || !h->size || h->size > UPD_MAX_SECS * 512) return;
        secs = (h->size + 511) / 512;
        if (b->media->last_block < UPD_LBA + secs) return;
        h->attempts++;                                      /* il tentativo conta anche se si blocca */
        if (b->media->read_only || b->write(b, b->media->media_id, UPD_LBA, 512, sector)) return;
        if (b->flush) b->flush(b);
        if (((AllocPoolFn)st->boot->fn[5])(2, (u64)secs * 512, (void **)&data) || !data) return;
        for (k = 0; k < secs; k += 64) {                    /* 32 KB per volta */
            u32 n = secs - k < 64 ? secs - k : 64;
            if (b->read(b, b->media->media_id, UPD_LBA + 1 + k, (u64)n * 512, data + (u64)k * 512)) return;
        }
        if (data[0] != 'M' || data[1] != 'Z') return;
        {
            char sum[65];
            int j;
            sha256_hex(data, (int)h->size, sum);                /* uguale a quella scaricata e controllata */
            for (j = 0; j < 64; j++) if (sum[j] != h->sha[j]) return;
        }
        if (((LoadImageFn)st->boot->fn[22])(0, image, 0, data, h->size, &loaded) || !loaded) return;
        ((StartImageFn)st->boot->fn[23])(loaded, 0, 0);    /* non torna, se tutto va bene */
        return;
    }
}

Status efi_main(void *image, SystemTable *st)
{
    Guid gop_guid = {0x9042a9de, 0x23dc, 0x4a38, {0x96,0xfb,0x7a,0xde,0xd0,0x80,0x51,0x6a}};
    Gop *gop = 0;
    u32 i, best, best_area = 0;
    u64 size, key, desc, off;
    u32 ver;
    int attempt;

    ((WatchdogFn)st->boot->fn[29])(0, 0, 0, 0);
    try_update(image, st);
    if (((LocateFn)st->boot->fn[37])(&gop_guid, 0, (void **)&gop) || !gop)
        return 1;

    /* la modalita' piu' grande entro 1280x800, con 32 bit per pixel */
    best = gop->mode->mode;
    for (i = 0; i < gop->mode->max_mode; i++) {
        GopInfo *m;
        u64 msize;
        if (gop->query(gop, i, &msize, &m)) continue;
        if (m->format > 1 || m->width > 1280 || m->height > 800) continue;
        if (m->width * m->height > best_area) { best_area = m->width * m->height; best = i; }
    }
    gop->set(gop, best);

    info.fb = (u32 *)gop->mode->fb_base;
    info.width = gop->mode->info->width;
    info.height = gop->mode->info->height;
    info.pitch = gop->mode->info->pitch;
    info.rgb = gop->mode->info->format == 0;
    info.reset_system = st->runtime->fn[10];

    for (attempt = 0; attempt < 3; attempt++) {
        size = sizeof(map);
        if (((GetMemoryMapFn)st->boot->fn[4])(&size, map, &key, &desc, &ver))
            return 1;
        if (!((ExitBootFn)st->boot->fn[26])(image, key))
            break;
    }
    if (attempt == 3) return 1;

    info.ram_bytes = 0;
    info.heap_base = info.heap_size = 0;
    for (off = 0; off < size; off += desc) {
        u32 type = *(u32 *)(map + off);
        u64 phys = *(u64 *)(map + off + 8);
        u64 pages = *(u64 *)(map + off + 24);
        if ((type >= 1 && type <= 4) || type == 7) info.ram_bytes += pages * 4096;
        /* solo memoria convenzionale: stack e tabelle del firmware restano fuori */
        if (type == 7 && phys >= 0x100000 && pages * 4096 > info.heap_size) {
            info.heap_base = phys;
            info.heap_size = pages * 4096;
        }
    }

    kernel_main(&info);
    return 0;
}
