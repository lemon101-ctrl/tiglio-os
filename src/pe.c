/* Converte un programma Windows .exe (x86-64) in un .tig: carica le sezioni
   come farebbe Windows, sposta gli indirizzi a USER_BASE e collega le funzioni
   di Windows a quelle di winstub.asm. Funziona solo con i programmi che usano
   le poche funzioni tradotte; per gli altri dice quali mancano.
   SPDX-License-Identifier: MIT */
#include "tiglio.h"
#include "winstub.h"

#define MAX_IMAGE (6 * 1024 * 1024)
#define HEAP      (2 * 1024 * 1024)

static u16 rd16(const u8 *p) { return (u16)(p[0] | p[1] << 8); }
static u32 rd32(const u8 *p) { return (u32)p[0] | (u32)p[1] << 8 | (u32)p[2] << 16 | (u32)p[3] << 24; }
static u64 rd64(const u8 *p) { return rd32(p) | (u64)rd32(p + 4) << 32; }
static void wr32(u8 *p, u32 v) { p[0] = (u8)v; p[1] = (u8)(v >> 8); p[2] = (u8)(v >> 16); p[3] = (u8)(v >> 24); }
static void wr64(u8 *p, u64 v) { wr32(p, (u32)v); wr32(p + 4, (u32)(v >> 32)); }

static const struct { const char *name; int offset; } known[] = {
    {"ExitProcess", WS_EXITPROCESS}, {"GetStdHandle", WS_GETSTDHANDLE}, {"WriteFile", WS_WRITEFILE},
    {"WriteConsoleA", WS_WRITEFILE}, {"ReadFile", WS_READFILE}, {"ReadConsoleA", WS_READFILE},
    {"Sleep", WS_SLEEP}, {"GetTickCount", WS_GETTICKCOUNT}, {"GetTickCount64", WS_GETTICKCOUNT},
    {"GetModuleHandleA", WS_GETMODULEHANDLE}, {"GetModuleHandleW", WS_GETMODULEHANDLE},
    {"GetCommandLineA", WS_GETCOMMANDLINE}, {"GetCommandLineW", WS_GETCOMMANDLINE},
    {"GetProcessHeap", WS_GETPROCESSHEAP}, {"HeapAlloc", WS_HEAPALLOC}, {"HeapFree", WS_HEAPFREE},
    {"HeapReAlloc", WS_HEAPREALLOC}, {"VirtualAlloc", WS_VIRTUALALLOC}, {"VirtualFree", WS_VIRTUALFREE},
    {"GetLastError", WS_GETLASTERROR}, {"SetLastError", WS_SETLASTERROR}, {"MessageBoxA", WS_MESSAGEBOXA},
    {"lstrlenA", WS_LSTRLENA}, {"SetConsoleTitleA", WS_RETURNTRUE}, {"FlushFileBuffers", WS_RETURNTRUE},
    {"SetConsoleOutputCP", WS_RETURNTRUE}, {"FreeConsole", WS_RETURNTRUE}, {"AllocConsole", WS_RETURNTRUE}
};

static int lookup(const char *name)
{
    int i;
    for (i = 0; i < (int)(sizeof(known) / sizeof(known[0])); i++)
        if (str_eq(known[i].name, name)) return known[i].offset;
    return -1;
}

static void add(char *report, int max, const char *s)
{
    int n = str_len(report);
    str_copy(report + n, s, max - n);
}

/* Ritorna la lunghezza del .tig in *out (da liberare con kfree), 0 se non si
   puo' convertire; in report il motivo, in una riga corta. */
int pe_convert(const u8 *pe, int len, u8 **out, char *report, int max)
{
    const u8 *fh, *opt, *sec;
    u8 *tig, *img;
    u32 lfanew, nsec, optsize, entry, size_image, headers, imp_rva, rel_rva, rel_size, i, ndir;
    u64 base, delta;
    int stub, total, missing = 0, mem;

    *out = 0;
    report[0] = 0;
    if (len < 256 || pe[0] != 'M' || pe[1] != 'Z') { add(report, max, T("Non e' un .exe", "Not an .exe")); return 0; }
    lfanew = rd32(pe + 0x3c);
    if (lfanew > (u32)len - 264 || pe[lfanew] != 'P' || pe[lfanew + 1] != 'E' || pe[lfanew + 2] || pe[lfanew + 3]) {
        add(report, max, T("Intestazione .exe non valida", "Invalid .exe header"));
        return 0;
    }
    fh = pe + lfanew + 4;
    opt = fh + 20;
    if (rd16(fh) != 0x8664 || rd16(opt) != 0x20b) {
        add(report, max, T("Serve un .exe a 64 bit (x86-64)", "Needs a 64-bit (x86-64) .exe"));
        return 0;
    }
    nsec = rd16(fh + 2);
    optsize = rd16(fh + 16);
    entry = rd32(opt + 16);
    base = rd64(opt + 24);
    size_image = rd32(opt + 56);
    headers = rd32(opt + 60);
    ndir = rd32(opt + 108);
    imp_rva = ndir > 1 ? rd32(opt + 112 + 8) : 0;
    rel_rva = ndir > 5 ? rd32(opt + 112 + 40) : 0;
    rel_size = ndir > 5 ? rd32(opt + 112 + 44) : 0;
    sec = opt + optsize;
    if (rd16(opt + 68) == 1) { add(report, max, T("E' un driver, non un programma", "It is a driver, not a program")); return 0; }
    if (size_image > MAX_IMAGE || !size_image || entry >= size_image || headers > size_image ||
        (u32)(sec - pe) + nsec * 40 > (u32)len) {
        add(report, max, T("Programma troppo grande o rovinato", "Program too big or damaged"));
        return 0;
    }

    stub = (int)((size_image + 15) & ~15u);
    total = stub + (int)sizeof(ws_code);
    mem = total + HEAP;
    if (mem > 0x800000) mem = 0x800000;
    if (total + 16 > APP_MAX) {
        add(report, max, T("Il programma convertito supera 255 KB", "The converted program is over 255 KB"));
        return 0;
    }
    tig = kmalloc((u64)total + 16);
    if (!tig) { add(report, max, T("Memoria esaurita", "Out of memory")); return 0; }
    memset(tig, 0, (u64)total + 16);
    img = tig + 16;

    memcpy(img, pe, headers < (u32)len ? headers : (u32)len);
    for (i = 0; i < nsec; i++) {
        const u8 *s = sec + i * 40;
        u32 va = rd32(s + 12), raw = rd32(s + 16), ptr = rd32(s + 20), vsize = rd32(s + 8);
        if (raw > vsize && vsize) raw = vsize;
        if (!raw) continue;
        if (ptr > (u32)len || raw > (u32)len - ptr || va > size_image || raw > size_image - va) {
            add(report, max, T("Sezione rovinata", "Damaged section"));
            kfree(tig);
            return 0;
        }
        memcpy(img + va, pe + ptr, raw);
    }

    /* indirizzi assoluti: il programma ora vive a USER_BASE */
    delta = USER_BASE - base;
    if (delta) {
        u32 at = rel_rva, end = rel_rva + rel_size;
        if (rd16(fh + 18) & 1) {                /* IMAGE_FILE_RELOCS_STRIPPED */
            add(report, max, T("Il programma non si puo' spostare (manca .reloc)", "The program cannot be moved (no .reloc)"));
            kfree(tig);
            return 0;
        }
        while (at + 8 <= end && end <= size_image) {
            u32 page = rd32(img + at), block = rd32(img + at + 4), k;
            if (block < 8 || at + block > end) break;
            for (k = 8; k + 2 <= block; k += 2) {
                u16 e = rd16(img + at + k);
                u32 where = page + (e & 0xfff);
                if ((e >> 12) == 0) continue;
                if ((e >> 12) != 10 || where + 8 > size_image) {
                    add(report, max, T("Spostamento non supportato", "Unsupported relocation"));
                    kfree(tig);
                    return 0;
                }
                wr64(img + where, rd64(img + where) + delta);
            }
            at += block;
        }
    }

    /* funzioni di Windows */
    if (imp_rva) {
        u32 d;
        for (d = imp_rva; d + 20 <= size_image && rd32(img + d + 12); d += 20) {
            u32 names = rd32(img + d) ? rd32(img + d) : rd32(img + d + 16), slots = rd32(img + d + 16), k;
            for (k = 0; names + k * 8 + 8 <= size_image && slots + k * 8 + 8 <= size_image; k++) {
                u64 thunk = rd64(img + names + k * 8);
                const char *fn;
                int off;
                if (!thunk) break;
                if (thunk >> 63 || (u32)thunk + 2 >= size_image) { missing++; continue; }
                fn = (const char *)img + (u32)thunk + 2;
                off = lookup(fn);
                if (off < 0) {
                    if (missing < 3) {
                        add(report, max, missing ? ", " : T("Mancano: ", "Missing: "));
                        add(report, max, fn);
                    }
                    missing++;
                    continue;
                }
                wr64(img + slots + k * 8, USER_BASE + stub + off);
            }
        }
    }
    if (missing) {
        char num[12];
        if (missing > 3) {
            add(report, max, T(" e altre ", " and "));
            str_num(num, missing - 3, 1);
            add(report, max, num);
            add(report, max, T(" funzioni di Windows", " more Windows functions"));
        }
        kfree(tig);
        return 0;
    }

    memcpy(img + stub, ws_code, sizeof(ws_code));
    wr64(img + stub + WS_REAL, USER_BASE + entry);
    wr64(img + stub + WS_HEAP, USER_BASE + total);
    wr64(img + stub + WS_HEAP_END, USER_BASE + mem);
    tig[0] = 'T'; tig[1] = 'I'; tig[2] = 'G'; tig[3] = '2';
    wr32(tig + 4, (u32)total);
    wr32(tig + 8, (u32)mem);
    wr32(tig + 12, (u32)(stub + WS_ENTRY));
    *out = tig;
    add(report, max, T("Convertito", "Converted"));
    return total + 16;
}
