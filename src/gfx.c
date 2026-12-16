/* Motore grafico: doppio buffer, trasparenze, angoli tondi, ombre morbide,
   testo sfumato e zone cliccabili. Solo numeri interi.
   SPDX-License-Identifier: MIT */
#include "tiglio.h"

#define MAX_PIXELS (1280 * 800)
#define MAX_HITS 400

static u32 screen_back[MAX_PIXELS], wall[MAX_PIXELS];
static u32 *back = screen_back;          /* dove si disegna: lo schermo o un canvas */
static int stride, target_h;

/* Disegna in un buffer (il canvas di una pagina) invece che sullo schermo; buf 0 torna allo schermo. */
void gfx_clip_off(void);
void gfx_target(u32 *buf, int w, int h)
{
    back = buf ? buf : screen_back;
    stride = buf ? w : screen_w;
    target_h = h;
    gfx_clip_off();
}
static u32 *front;
static int pitch, swap_rb, wall_theme = -1;
static int cx0, cy0, cx1, cy1;          /* ritaglio */
int screen_w, screen_h;

void gfx_clip_off(void) { cx0 = cy0 = 0; cx1 = back == screen_back ? screen_w : stride; cy1 = back == screen_back ? screen_h : target_h; }

void gfx_clip(int x, int y, int w, int h)
{
    gfx_clip_off();
    if (x > cx0) cx0 = x;
    if (y > cy0) cy0 = y;
    if (x + w < cx1) cx1 = x + w;
    if (y + h < cy1) cy1 = y + h;
}

void gfx_init(BootInfo *bi)
{
    front = bi->fb;
    pitch = bi->pitch;
    swap_rb = bi->rgb;
    screen_w = bi->width > 1280 ? 1280 : bi->width;
    screen_h = bi->height > 800 ? 800 : bi->height;
    stride = screen_w;
    gfx_clip_off();
}

static u32 mix(u32 d, u32 c, int a)     /* a da 0 a 255 */
{
    u32 k = (u32)(a + (a >> 7)), n = 256 - k;
    return ((((c & 0xff00ff) * k + (d & 0xff00ff) * n) >> 8) & 0xff00ff) |
           ((((c & 0x00ff00) * k + (d & 0x00ff00) * n) >> 8) & 0x00ff00);
}

static void dot(int x, int y, u32 color, int a)
{
    u32 *p;
    if (x < cx0 || y < cy0 || x >= cx1 || y >= cy1 || a <= 0) return;
    p = back + y * stride + x;
    *p = a >= 255 ? color : mix(*p, color, a);
}

static void span(int x, int y, int w, u32 color, int a)
{
    u32 *p;
    int i;
    if (y < cy0 || y >= cy1) return;
    if (x < cx0) { w -= cx0 - x; x = cx0; }
    if (x + w > cx1) w = cx1 - x;
    p = back + y * stride + x;
    if (a >= 255) for (i = 0; i < w; i++) p[i] = color;
    else for (i = 0; i < w; i++) p[i] = mix(p[i], color, a);
}

void gfx_rect(int x, int y, int w, int h, u32 color)
{
    int j;
    for (j = 0; j < h; j++) span(x, y + j, w, color, 255);
}

static u32 isqrt(u32 v)
{
    u32 r = 0, bit = 1u << 30;
    while (bit > v) bit >>= 2;
    while (bit) {
        if (v >= r + bit) { v -= r + bit; r = (r >> 1) + bit; }
        else r >>= 1;
        bit >>= 2;
    }
    return r;
}

/* Rettangolo con angoli tondi, sfumatura verticale e trasparenza. */
static void round_fill(int x, int y, int w, int h, int r, u32 top, u32 bottom, int a)
{
    int i, j;
    if (w <= 0 || h <= 0) return;
    if (r > w / 2) r = w / 2;
    if (r > h / 2) r = h / 2;
    for (j = 0; j < h; j++) {
        u32 color = top == bottom ? top : mix(top, bottom, h > 1 ? j * 255 / (h - 1) : 0);
        int edge = j < r ? r - j : j >= h - r ? j - (h - r) + 1 : 0;
        if (!edge) { span(x, y + j, w, color, a); continue; }
        span(x + r, y + j, w - 2 * r, color, a);
        for (i = 0; i < r; i++) {
            int dx = (r - i) * 256 - 128, dy = edge * 256 - 128;
            int cover = r * 256 - (int)isqrt((u32)(dx * dx + dy * dy)) + 128;
            if (cover <= 0) continue;
            if (cover > 256) cover = 256;
            dot(x + i, y + j, color, a * cover >> 8);
            dot(x + w - 1 - i, y + j, color, a * cover >> 8);
        }
    }
}

void gfx_round(int x, int y, int w, int h, int r, u32 color, int a) { round_fill(x, y, w, h, r, color, color, a); }
void gfx_grad(int x, int y, int w, int h, int r, u32 top, u32 bottom) { round_fill(x, y, w, h, r, top, bottom, 255); }

/* Ombra sfocata attorno a un rettangolo tondo. */
void gfx_shadow(int x, int y, int w, int h, int r, int spread, int strength)
{
    int i, j;
    for (j = -spread; j < h + spread; j++) {
        int inner = j >= r && j < h - r;
        int dy = j < r ? r - j : j >= h - r ? j - (h - r - 1) : 0;
        for (i = -spread; i < w + spread; i++) {
            int dx, d, k;
            if (inner && i == r) i = w - r;             /* l'interno e' coperto */
            dx = i < r ? r - i : i >= w - r ? i - (w - r - 1) : 0;
            d = (int)isqrt((u32)(dx * dx + dy * dy)) - r;
            if (d >= spread) continue;
            k = d < 0 ? 256 : (spread - d) * 256 / spread;
            dot(x + i, y + j, 0, strength * ((k * k) >> 8) >> 8);
        }
    }
}

/* ---------- testo ---------- */

static const Glyph *glyph_of(const Font *f, char c)
{
    u8 u = (u8)c;
    return &f->glyphs[u < 32 ? '?' - 32 : u - 32];
}

int ui_char_width(char c, int font) { return glyph_of(&fonts[font], c)->advance; }
int ui_height(int font) { return fonts[font].line; }

int ui_width(const char *s, int font)
{
    int n = 0;
    for (; *s; s++) n += ui_char_width(*s, font);
    return n;
}

int ui_char(int x, int y, char c, u32 color, int font)
{
    const Font *f = &fonts[font];
    const Glyph *g = glyph_of(f, c);
    const u8 *p = f->pixels + g->offset;
    int i, j;
    for (j = 0; j < g->h; j++)
        for (i = 0; i < g->w; i++)
            dot(x + g->x + i, y + g->y + j, color, p[j * g->w + i]);
    return g->advance;
}

int ui_text(int x, int y, const char *s, u32 color, int font)
{
    int from = x;
    for (; *s; s++) x += ui_char(x, y, *s, color, font);
    return x - from;
}

/* Testo tagliato con i puntini se piu' largo di "max". */
void ui_fit(int x, int y, const char *s, u32 color, int font, int max)
{
    int from = x, dots = 3 * ui_char_width('.', font);
    if (ui_width(s, font) <= max) { ui_text(x, y, s, color, font); return; }
    for (; *s && x - from + ui_char_width(*s, font) + dots <= max; s++) x += ui_char(x, y, *s, color, font);
    ui_text(x, y, "...", color, font);
}

void ui_center(int x, int y, int w, const char *s, u32 color, int font)
{
    ui_text(x + (w - ui_width(s, font)) / 2, y, s, color, font);
}

/* ---------- immagini ---------- */

static const int icon_side[3] = {56, 44, 24};

void gfx_icon(int id, int x, int y, int size)
{
    int n = icon_side[size], i, j;
    const u32 *p = icon_art[size] + (u64)id * n * n;
    for (j = 0; j < n; j++)
        for (i = 0; i < n; i++) {
            u32 c = p[j * n + i];
            dot(x + i, y + j, c & 0xffffff, (int)(c >> 24));
        }
}

void gfx_glyph(int id, int x, int y, u32 color)
{
    const u8 *p = glyph_art + id * 256;
    int i, j;
    for (j = 0; j < 16; j++)
        for (i = 0; i < 16; i++) dot(x + i, y + j, color, p[j * 16 + i]);
}

void gfx_pointer(int style, int x, int y)
{
    static const u32 fill[4] = {0xffffff, 0x111318, 0xfbbf24, 0xffffff};
    int big = style == 3 ? 2 : 0, n = big ? 34 : 24, i, j, layer;
    for (layer = 0; layer < 2; layer++) {
        const u8 *p = cursor_art[big + layer];
        u32 color = layer ? fill[style] : style == 1 ? 0xffffff : 0x111318;
        for (j = 0; j < n; j++)
            for (i = 0; i < n; i++) dot(x - 2 + i, y - 2 + j, color, p[j * n + i]);
    }
}

/* Immagine con trasparenza e immagine piena. */
void gfx_image(int x, int y, int w, int h, const u32 *p)
{
    int i, j;
    for (j = 0; j < h; j++) {
        if (y + j < cy0 || y + j >= cy1) continue;
        for (i = 0; i < w; i++) {
            u32 c = p[j * w + i];
            dot(x + i, y + j, c & 0xffffff, (int)(c >> 24));
        }
    }
}

/* Immagine portata a w x h (punto piu' vicino), solo la parte visibile. */
void gfx_image_scaled(int x, int y, int w, int h, const u32 *p, int sw, int sh)
{
    int i, j, i0 = 0, i1 = w, j0 = 0, j1 = h;
    if (w <= 0 || h <= 0 || sw <= 0 || sh <= 0) return;
    if (x + i0 < cx0) i0 = cx0 - x;
    if (x + i1 > cx1) i1 = cx1 - x;
    if (y + j0 < cy0) j0 = cy0 - y;
    if (y + j1 > cy1) j1 = cy1 - y;
    for (j = j0; j < j1; j++) {
        const u32 *row = p + (int)((long long)j * sh / h) * sw;
        for (i = i0; i < i1; i++) {
            u32 c = row[(int)((long long)i * sw / w)];
            dot(x + i, y + j, c & 0xffffff, (int)(c >> 24));
        }
    }
}

void gfx_copy(int x, int y, int w, int h, const u32 *p)
{
    int i, j;
    for (j = 0; j < h; j++)
        for (i = 0; i < w; i++) dot(x + i, y + j, p[j * w + i] & 0xffffff, 255);
}

/* Sfondo: sfumatura diagonale con tre aloni di luce, calcolata una volta. */
void gfx_wallpaper(int theme)
{
    static const u32 colors[4][5] = {
        {0x0b3b36, 0x05161f, 0x1fbf8f, 0x2563eb, 0xa3e635},
        {0x14245c, 0x070b1c, 0x3b82f6, 0x8b5cf6, 0x22d3ee},
        {0x3b1452, 0x10061c, 0xc026d3, 0xf43f5e, 0x6366f1},
        {0x343a46, 0x101216, 0x64748b, 0x94a3b8, 0x475569}};
    static const int blob[3][4] = {{1020, 130, 620, 150}, {230, 720, 560, 135}, {760, 640, 420, 70}};
    int x, y, k;
    if (theme != wall_theme) {
        for (y = 0; y < screen_h; y++)
            for (x = 0; x < screen_w; x++) {
                u32 c = mix(colors[theme][0], colors[theme][1], (x + 2 * y) * 255 / (screen_w + 2 * screen_h));
                for (k = 0; k < 3; k++) {
                    int dx = x - blob[k][0], dy = y - blob[k][1], r = blob[k][2];
                    int d = (int)isqrt((u32)(dx * dx + dy * dy));
                    if (d < r) {
                        int t = (r - d) * 256 / r;
                        t = (t * t >> 8) * (768 - 2 * t) >> 8;          /* bordo morbido */
                        c = mix(c, colors[theme][2 + k], (blob[k][3] * t >> 8) + ((x * 7 + y * 13) % 3));
                    }
                }
                wall[y * screen_w + x] = c;
            }
        wall_theme = theme;
    }
    memcpy(screen_back, wall, (u64)screen_w * screen_h * 4);
}

/* ---------- zone cliccabili, registrate mentre si disegna ---------- */

typedef struct { short x, y, w, h; int owner, code; } Hit;
static Hit hits[MAX_HITS];
static int hit_count, hit_owner;

void ui_hits_reset(void) { hit_count = 0; }
void ui_hits_owner(int owner) { hit_owner = owner; }

void ui_hit(int x, int y, int w, int h, int code)
{
    Hit *z;
    if (x < cx0) { w -= cx0 - x; x = cx0; }
    if (y < cy0) { h -= cy0 - y; y = cy0; }
    if (x + w > cx1) w = cx1 - x;
    if (y + h > cy1) h = cy1 - y;
    if (w <= 0 || h <= 0 || hit_count == MAX_HITS) return;
    z = &hits[hit_count++];
    z->x = (short)x; z->y = (short)y; z->w = (short)w; z->h = (short)h;
    z->owner = hit_owner; z->code = code;
}

int ui_hit_at(int owner, int x, int y)
{
    int i;
    for (i = hit_count - 1; i >= 0; i--)
        if (hits[i].owner == owner && x >= hits[i].x && x < hits[i].x + hits[i].w &&
            y >= hits[i].y && y < hits[i].y + hits[i].h) return hits[i].code;
    return 0;
}

int ui_hover(int x, int y, int w, int h)
{
    return mouse_x >= x && mouse_x < x + w && mouse_y >= y && mouse_y < y + h &&
           mouse_x >= cx0 && mouse_x < cx1 && mouse_y >= cy0 && mouse_y < cy1;
}

/* Pulsante a pillola: stile 0 principale, 1 tenue, 2 pericolo, 3 spento. */
u32 ui_accent = 0x178a5e;

void ui_button(int x, int y, int w, int h, const char *label, int style, int code)
{
    static const u32 face[4] = {0x178a5e, 0xeef0f2, 0xfdecec, 0xf3f4f6};
    static const u32 over[4] = {0x1ea372, 0xe1e5e9, 0xfbdada, 0xf3f4f6};
    static const u32 ink[4] = {0xffffff, 0x1b1f24, 0xc53030, 0xa0a6b0};
    u32 f = style ? face[style] : ui_accent, o = style ? over[style] : mix(ui_accent, 0xffffff, 40);
    gfx_round(x, y, w, h, h / 2, style != 3 && ui_hover(x, y, w, h) ? o : f, 255);
    ui_center(x, y + (h - ui_height(F_BOLD)) / 2, w, label, ink[style], F_BOLD);
    if (code && style != 3) ui_hit(x, y, w, h, code);
}

/* ---------- uscita ---------- */

void gfx_flip(void)
{
    int i, j;
    for (j = 0; j < screen_h; j++) {
        u32 *src = screen_back + j * screen_w, *dst = front + j * pitch;
        if (!swap_rb) memcpy(dst, src, (u64)screen_w * 4);
        else
            for (i = 0; i < screen_w; i++) {
                u32 c = src[i];
                dst[i] = (c & 0x00ff00) | ((c >> 16) & 0xff) | ((c & 0xff) << 16);
            }
    }
}
