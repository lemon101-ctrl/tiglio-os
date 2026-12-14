/* Allocatore di memoria (primo blocco libero, con fusione dei vicini).
   SPDX-License-Identifier: MIT */
#include "tiglio.h"

typedef struct { u64 size; u64 used; } Block;    /* 16 byte: allineamento */

static u8 *start, *end;

static Block *next_block(Block *b) { return (Block *)((u8 *)(b + 1) + b->size); }

void mem_init(u64 base, u64 size)
{
    Block *b;
    start = (u8 *)base;
    end = start + (size & ~15ULL);
    if (size < 4096) { start = end = 0; return; }
    b = (Block *)start;
    b->size = (u64)(end - start) - sizeof(Block);
    b->used = 0;
}

void *kmalloc(u64 size)
{
    Block *b;
    if (!size || size > (u64)(end - start)) return 0;
    size = (size + 15) & ~15ULL;
    for (b = (Block *)start; (u8 *)b < end; b = next_block(b)) {
        if (b->used || b->size < size) continue;
        if (b->size >= size + sizeof(Block) + 16) {
            Block *rest = (Block *)((u8 *)(b + 1) + size);
            rest->size = b->size - size - sizeof(Block);
            rest->used = 0;
            b->size = size;
        }
        b->used = 1;
        return b + 1;
    }
    return 0;
}

void kfree(void *p)
{
    Block *b, *n;
    if (!p) return;
    ((Block *)p - 1)->used = 0;
    for (b = (Block *)start; (u8 *)b < end; b = next_block(b))
        while (!b->used && (u8 *)(n = next_block(b)) < end && !n->used)
            b->size += sizeof(Block) + n->size;
}

u64 mem_free_bytes(void)
{
    Block *b;
    u64 total = 0;
    for (b = (Block *)start; (u8 *)b < end; b = next_block(b))
        if (!b->used) total += b->size;
    return total;
}
