/* Tabelle delle pagine. Il kernel vede i primi 4 GB uno a uno, solo in modo
   supervisore. Ogni programma utente ha in piu' due pagine sue (codice in sola
   lettura e stack) a USER_BASE. SPDX-License-Identifier: MIT */
#include "tiglio.h"

#define PRESENT 1
#define WRITE   2
#define USER    4
#define HUGE    0x80

static __declspec(align(4096)) u64 pml4[512];
static __declspec(align(4096)) u64 pdpt[512];
static __declspec(align(4096)) u64 pd[4][512];
u64 kernel_cr3;

void paging_init(void)
{
    u64 i, j;
    for (i = 0; i < 4; i++) {
        for (j = 0; j < 512; j++)
            pd[i][j] = ((i << 30) + (j << 21)) | PRESENT | WRITE | HUGE;
        pdpt[i] = (u64)pd[i] | PRESENT | WRITE;
    }
    pml4[0] = (u64)pdpt | PRESENT | WRITE;
    kernel_cr3 = (u64)pml4;
    __writecr3(kernel_cr3);
}

/* Registri di una scheda sopra i 4 GB (capita nei portatili moderni): si
   vede uno a uno il GB che li contiene, senza cache. Fino a 512 GB. */
int paging_identity(u64 phys)
{
    static __declspec(align(4096)) u64 extra[2][512];
    static int used;
    u64 k = phys >> 30, j;
    if (phys < 0x100000000ULL) return 1;
    if (k >= 512) return 0;
    if (pdpt[k]) return 1;
    if (used == 2) return 0;
    for (j = 0; j < 512; j++) extra[used][j] = ((k << 30) + (j << 21)) | PRESENT | WRITE | HUGE | 0x18;
    pdpt[k] = (u64)extra[used++] | PRESENT | WRITE;
    __writecr3(kernel_cr3);
    return 1;
}

/* Crea lo spazio di un programma: "mem" byte a USER_BASE (con l'immagine
   all'inizio) e lo stack. Ritorna il blocco da liberare con kfree. */
void *user_space_create(const u8 *image, u64 size, u64 mem, u64 *cr3)
{
    void *raw;
    u64 *top, *l3, *l2, *l1, i, count, stack_pages = USER_STACK_SIZE / 4096;
    u8 *base, *data;

    if (mem > 0x800000 || size > mem) return 0;
    count = (mem + 4095) / 4096;
    raw = kmalloc((3 + 5 + count + stack_pages + 1) * 4096);
    if (!raw) return 0;
    base = (u8 *)(((u64)raw + 4095) & ~4095ULL);
    memset(base, 0, (3 + 5 + count + stack_pages) * 4096);
    top = (u64 *)base;
    l3 = (u64 *)(base + 4096);
    l2 = (u64 *)(base + 2 * 4096);
    l1 = (u64 *)(base + 3 * 4096);              /* 5 tabelle: 0-10 MB */
    data = base + 8 * 4096;
    memcpy(data, image, size);

    top[0] = pml4[0];                           /* il kernel, senza bit USER */
    top[(USER_BASE >> 39) & 511] = (u64)l3 | PRESENT | WRITE | USER;
    l3[0] = (u64)l2 | PRESENT | WRITE | USER;
    for (i = 0; i < 5; i++) l2[i] = (u64)(l1 + i * 512) | PRESENT | WRITE | USER;
    for (i = 0; i < count; i++) l1[i] = (u64)(data + i * 4096) | PRESENT | WRITE | USER;
    for (i = 0; i < stack_pages; i++)
        l1[(USER_STACK - USER_BASE) / 4096 + i] = (u64)(data + (count + i) * 4096) | PRESENT | WRITE | USER;
    *cr3 = (u64)top;
    return raw;
}
