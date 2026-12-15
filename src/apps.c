/* Magazzino delle app installate (file grandi), sul disco dati oltre la
   tabella dei file. Settori 1024-1025: elenco. Dal settore 2048: un posto da
   256 KB per app. SPDX-License-Identifier: MIT */
#include "tiglio.h"

#define DIR_LBA   1024
#define DATA_LBA  2048
#define SLOT_SECS 512
#define MAGIC     0x53505041u       /* "APPS" */

typedef struct { u32 magic, count; AppEntry entry[APP_SLOTS]; } Directory;

static u8 raw[1024];
static Directory *dir = (Directory *)raw;
static u8 *cache[APP_SLOTS];

void apps_init(void)
{
    int i;
    if (disk_state == DISK_OK && disk_read(DIR_LBA, raw) && disk_read(DIR_LBA + 1, raw + 512) && dir->magic == MAGIC) {
        for (i = 0; i < APP_SLOTS; i++) {
            dir->entry[i].name[sizeof(dir->entry[i].name) - 1] = 0;
            dir->entry[i].version[sizeof(dir->entry[i].version) - 1] = 0;
            if (dir->entry[i].len > APP_MAX) dir->entry[i].name[0] = 0;
        }
        return;
    }
    memset(raw, 0, sizeof(raw));
    dir->magic = MAGIC;
}

static void save_directory(void)
{
    if (disk_state != DISK_OK) return;
    disk_write(DIR_LBA, raw);
    disk_write(DIR_LBA + 1, raw + 512);
}

const AppEntry *apps_entry(int slot) { return dir->entry[slot].name[0] ? &dir->entry[slot] : 0; }

int apps_find(const char *name)
{
    int i;
    for (i = 0; i < APP_SLOTS; i++)
        if (dir->entry[i].name[0] && str_eq(dir->entry[i].name, name)) return i;
    return -1;
}

/* Il contenuto dell'app in memoria (letto dal disco la prima volta). */
const u8 *apps_data(int slot, int *len)
{
    u32 i, secs = (dir->entry[slot].len + 511) / 512;
    *len = (int)dir->entry[slot].len;
    if (cache[slot]) return cache[slot];
    if (disk_state != DISK_OK) return 0;
    cache[slot] = kmalloc(secs * 512 + 512);
    if (!cache[slot]) return 0;
    for (i = 0; i < secs; i++)
        if (!disk_read(DATA_LBA + slot * SLOT_SECS + i, cache[slot] + i * 512)) {
            kfree(cache[slot]);
            cache[slot] = 0;
            return 0;
        }
    cache[slot][*len] = 0;
    return cache[slot];
}

void apps_remove(const char *name)
{
    int slot = apps_find(name);
    if (slot < 0) return;
    dir->entry[slot].name[0] = 0;
    kfree(cache[slot]);
    cache[slot] = 0;
    save_directory();
}

/* Scrive o sostituisce un'app. Ritorna 0 se non c'e' posto. */
int apps_install(const char *name, const char *version, const u8 *data, int len)
{
    int slot = apps_find(name);
    u32 i, secs = (u32)(len + 511) / 512;
    u8 *copy;
    if (len <= 0 || len > APP_MAX) return 0;
    if (slot < 0)
        for (slot = 0; slot < APP_SLOTS && dir->entry[slot].name[0]; slot++) ;
    if (slot == APP_SLOTS) return 0;
    copy = kmalloc(secs * 512 + 512);
    if (!copy) return 0;
    memset(copy, 0, secs * 512 + 512);
    memcpy(copy, data, len);
    if (disk_state == DISK_OK)
        for (i = 0; i < secs; i++)
            if (!disk_write(DATA_LBA + slot * SLOT_SECS + i, copy + i * 512)) { kfree(copy); return 0; }
    kfree(cache[slot]);
    cache[slot] = copy;
    str_copy(dir->entry[slot].name, name, sizeof(dir->entry[slot].name));
    str_copy(dir->entry[slot].version, version, sizeof(dir->entry[slot].version));
    dir->entry[slot].len = (u32)len;
    save_directory();
    return 1;
}
