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

/* Crea lo spazio di un programma. Ritorna il blocco da liberare con kfree. */
void *user_space_create(const u8 *code, u64 size, u64 *cr3)
{
    void *raw;
    u64 *top, *l3, *l2, *l1;
    u8 *pages, *text, *stack;

    if (size > 4096) return 0;
    raw = kmalloc(7 * 4096);
    if (!raw) return 0;
    pages = (u8 *)(((u64)raw + 4095) & ~4095ULL);
    memset(pages, 0, 6 * 4096);
    top = (u64 *)pages;
    l3 = (u64 *)(pages + 4096);
    l2 = (u64 *)(pages + 2 * 4096);
    l1 = (u64 *)(pages + 3 * 4096);
    text = pages + 4 * 4096;
    stack = pages + 5 * 4096;
    memcpy(text, code, size);

    top[0] = pml4[0];                           /* il kernel, senza bit USER */
    top[(USER_BASE >> 39) & 511] = (u64)l3 | PRESENT | WRITE | USER;
    l3[0] = (u64)l2 | PRESENT | WRITE | USER;
    l2[0] = (u64)l1 | PRESENT | WRITE | USER;
    l1[0] = (u64)text | PRESENT | USER;
    l1[1] = (u64)stack | PRESENT | WRITE | USER;
    *cr3 = (u64)top;
    return raw;
}
