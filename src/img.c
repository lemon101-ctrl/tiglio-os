/* Immagini delle pagine web: PNG, JPEG e GIF con stb_image (pubblico dominio).
   SPDX-License-Identifier: MIT */
#include <stddef.h>

typedef unsigned int u32;
typedef unsigned long long u64;
void *kmalloc(u64 size);
void kfree(void *p);
void *memcpy(void *d, const void *s, size_t n);
void *memset(void *d, int c, size_t n);
int  abs(int v);
int  memcmp(const void *a, const void *b, size_t n);
int  strcmp(const char *a, const char *b);
int  strncmp(const char *a, const char *b, size_t n);
unsigned long _lrotl(unsigned long value, int shift);
#pragma intrinsic(abs, memcmp, strcmp, _lrotl)

static void *grow(void *p, size_t old, size_t size)
{
    void *q = kmalloc(size);
    if (q && p) memcpy(q, p, old < size ? old : size);
    if (q) kfree(p);
    return q;
}

#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_STATIC
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_ONLY_GIF
#define STBI_NO_STDIO
#define STBI_NO_LINEAR
#define STBI_NO_HDR
#define STBI_NO_SIMD
#define STBI_NO_THREAD_LOCALS
#define STBI_NO_FAILURE_STRINGS
#define STBI_MAX_DIMENSIONS 4096
#define STBI_ASSERT(x)
#define STBI_MALLOC(n) kmalloc(n)
#define STBI_REALLOC_SIZED(p, o, n) grow(p, o, n)
#define STBI_FREE(p) kfree(p)
#include "../third_party/stb/stb_image.h"

/* Decodifica e rimpicciolisce entro max_w x max_h. Pixel 0xAARRGGBB, da
   liberare con kfree; 0 se l'immagine non si puo' leggere. */
u32 *img_load(const unsigned char *data, int len, int max_w, int max_h, int *out_w, int *out_h)
{
    int w, h, n, x, y, dw, dh;
    unsigned char *rgba;
    u32 *out;

    if (!stbi_info_from_memory(data, len, &w, &h, &n) || (long long)w * h > 3000000) return 0;
    rgba = stbi_load_from_memory(data, len, &w, &h, &n, 4);
    if (!rgba) return 0;
    dw = w; dh = h;
    if (*out_w > 0 && *out_w < dw) { dh = dh * *out_w / dw; dw = *out_w; }     /* misura chiesta dalla pagina */
    if (dw > max_w) { dh = dh * max_w / dw; dw = max_w; }
    if (dh > max_h) { dw = dw * max_h / dh; dh = max_h; }
    if (dw < 1) dw = 1;
    if (dh < 1) dh = 1;
    out = kmalloc((u64)dw * dh * 4);
    if (out)
        for (y = 0; y < dh; y++)
            for (x = 0; x < dw; x++) {          /* media dei punti originali */
                int x0 = x * w / dw, x1 = (x + 1) * w / dw, y0 = y * h / dh, y1 = (y + 1) * h / dh, i, j;
                u32 r = 0, g = 0, b = 0, a = 0, count = 0;
                if (x1 <= x0) x1 = x0 + 1;
                if (y1 <= y0) y1 = y0 + 1;
                for (j = y0; j < y1; j++)
                    for (i = x0; i < x1; i++, count++) {
                        const unsigned char *p = rgba + ((size_t)j * w + i) * 4;
                        r += p[0]; g += p[1]; b += p[2]; a += p[3];
                    }
                out[y * dw + x] = ((a / count) << 24) | ((r / count) << 16) | ((g / count) << 8) | (b / count);
            }
    stbi_image_free(rgba);
    *out_w = dw;
    *out_h = dh;
    return out;
}

/* Pagine compresse (Content-Encoding: gzip o deflate): lo stesso decompressore dei PNG.
   Ritorna i byte scritti in out, -1 se i dati sono rovinati o non ci stanno. */
int inflate_body(const unsigned char *in, int n, unsigned char *out, int max, int zlib_header)
{
    stbi__zbuf a;
    int ok, got;
    a.zbuffer = (stbi_uc *)in;
    a.zbuffer_end = (stbi_uc *)in + n;
    ok = stbi__do_zlib(&a, (char *)out, max, 0, zlib_header);
    got = (int)(a.zout - a.zout_start);
    if (ok) return got;
    return zlib_header < 0 ? -1 : -2 - got;     /* scaricamento interrotto: -2 - quanto si e' potuto leggere */
}
