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

/* ---------- testo ----------
   I testi sono in UTF-8; un byte che non forma UTF-8 valido vale come Latin-1 (i vecchi testi del sistema).
   Lettere oltre il Latin-1: prima i glifi Noto di ogni font, poi GNU Unifont (16 pixel, ingrandito).
   Arabo ed ebraico: le lettere arabe prendono la forma giusta e i pezzi da destra a sinistra si girano. */

static const Glyph *glyph_of(const Font *f, char c)
{
    u8 u = (u8)c;
    return &f->glyphs[u < 32 ? '?' - 32 : u - 32];
}

u32 utf8_get(const char **ps)
{
    const u8 *s = (const u8 *)*ps;
    u32 c = s[0], v;
    int n = c >= 0xC2 && c < 0xE0 ? 1 : c >= 0xE0 && c < 0xF0 ? 2 : c >= 0xF0 && c <= 0xF4 ? 3 : 0, i;
    if (n) {
        v = c & (n == 1 ? 0x1F : n == 2 ? 0x0F : 0x07);
        for (i = 1; i <= n && (s[i] & 0xC0) == 0x80; i++) v = v << 6 | (s[i] & 63);
        if (i > n && !(n == 2 && v < 0x800) && !(n == 3 && (v < 0x10000 || v > 0x10FFFF)) && !(v >= 0xD800 && v < 0xE000)) {
            *ps += n + 1;
            return v;
        }
    }
    *ps += c ? 1 : 0;
    return c;
}

int utf8_put(u32 c, char *out)
{
    if (c < 0x80) { out[0] = (char)c; return 1; }
    if (c < 0x800) { out[0] = (char)(0xC0 | c >> 6); out[1] = (char)(0x80 | (c & 63)); return 2; }
    if (c < 0x10000) { out[0] = (char)(0xE0 | c >> 12); out[1] = (char)(0x80 | (c >> 6 & 63)); out[2] = (char)(0x80 | (c & 63)); return 3; }
    out[0] = (char)(0xF0 | c >> 18); out[1] = (char)(0x80 | (c >> 12 & 63)); out[2] = (char)(0x80 | (c >> 6 & 63)); out[3] = (char)(0x80 | (c & 63));
    return 4;
}

/* segni che stanno sopra o sotto la lettera prima (accenti combinati, vocali arabe ed ebraiche...) */
static int is_mark(u32 c)
{
    static const u16 r[][2] = {
        {0x0300, 0x036F}, {0x0483, 0x0489}, {0x0591, 0x05BD}, {0x05BF, 0x05BF}, {0x05C1, 0x05C2}, {0x05C4, 0x05C5},
        {0x05C7, 0x05C7}, {0x0610, 0x061A}, {0x064B, 0x065F}, {0x0670, 0x0670}, {0x06D6, 0x06DC}, {0x06DF, 0x06E4},
        {0x06E7, 0x06E8}, {0x06EA, 0x06ED}, {0x0900, 0x0902}, {0x093A, 0x093A}, {0x093C, 0x093C}, {0x0941, 0x0948},
        {0x094D, 0x094D}, {0x0951, 0x0957}, {0x0962, 0x0963}, {0x0981, 0x0981}, {0x09BC, 0x09BC}, {0x09C1, 0x09C4},
        {0x09CD, 0x09CD}, {0x0A01, 0x0A02}, {0x0A3C, 0x0A3C}, {0x0A41, 0x0A51}, {0x0A70, 0x0A71}, {0x0B01, 0x0B01},
        {0x0B3C, 0x0B3C}, {0x0BC0, 0x0BC0}, {0x0BCD, 0x0BCD}, {0x0C3E, 0x0C40}, {0x0C46, 0x0C56}, {0x0CBC, 0x0CBC},
        {0x0D41, 0x0D44}, {0x0D4D, 0x0D4D}, {0x0E31, 0x0E31}, {0x0E34, 0x0E3A}, {0x0E47, 0x0E4E}, {0x0EB1, 0x0EB1},
        {0x0EB4, 0x0EBC}, {0x0EC8, 0x0ECD}, {0x0F71, 0x0F84}, {0x102D, 0x1030}, {0x1032, 0x1037}, {0x1039, 0x103A},
        {0x17B4, 0x17D3}, {0x1AB0, 0x1AFF}, {0x1DC0, 0x1DFF}, {0x20D0, 0x20FF}, {0x302A, 0x302D}, {0x3099, 0x309A},
        {0xFE20, 0xFE2F}};
    int i;
    if (c < 0x300) return 0;
    for (i = 0; i < (int)(sizeof(r) / sizeof(r[0])); i++) if (c >= r[i][0] && c <= r[i][1]) return 1;
    return 0;
}
/* caratteri di formato: non si vedono */
static int is_hidden(u32 c)
{
    return (c >= 0x200B && c <= 0x200F) || (c >= 0x202A && c <= 0x202E) || (c >= 0x2060 && c <= 0x2064) ||
           (c >= 0xFE00 && c <= 0xFE0F) || c == 0xFEFF || c == 0xAD || (c >= 0x2066 && c <= 0x2069);
}
static int is_rtl(u32 c)
{
    return (c >= 0x0590 && c <= 0x08FF) || (c >= 0xFB1D && c <= 0xFDFF) || (c >= 0xFE70 && c <= 0xFEFF) || (c >= 0x10800 && c <= 0x10FFF);
}
static int is_ltr(u32 c)                                   /* lettere e cifre "forti" che non sono da destra a sinistra */
{
    if (is_rtl(c) || is_mark(c)) return 0;
    if ((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')) return 1;
    if (c < 0xC0) return 0;
    if (c >= 0x2000 && c <= 0x2BFF) return 0;               /* punteggiatura, simboli, frecce */
    if (c >= 0x3000 && c <= 0x303F) return 0;
    return c != 0xD7 && c != 0xF7;
}

static const Glyph *xglyph(const Font *f, u32 c)
{
    int lo = 0, hi = f->xcount - 1;
    if (c > 0xFFFF) return 0;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        if (f->xcp[mid] == c) return &f->xglyphs[mid];
        if (f->xcp[mid] < c) lo = mid + 1; else hi = mid - 1;
    }
    return 0;
}
/* glifo di Unifont: indice o -1 */
static int uglyph(u32 c)
{
    int lo = 0, hi = unifont_count - 1;
    if (c > 0xFFFF) return -1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        if (unifont_cp[mid] == c) return mid;
        if (unifont_cp[mid] < c) lo = mid + 1; else hi = mid - 1;
    }
    return -1;
}
/* Unifont va alla misura del font: 14 righe sopra la linea di base. Fino a 1,3 volte resta a misura naturale
   (un font a pixel ingrandito di poco si rompe); oltre si ingrandisce. In 256esimi. */
static int uscale(const Font *f)
{
    int s = f->ascent * 256 / 14;
    return s < 340 ? 256 : s;
}
/* indiano: ogni lettera e' larga quanto il suo disegno (la linea in alto si unisce alla lettera dopo) */
static int trim_script(u32 c) { return c >= 0x0900 && c <= 0x0DFF; }
static int uni_ink(int u, int *left)
{
    const u8 *b = unifont_bits + unifont_off[u];
    int w = unifont_off[u + 1] - unifont_off[u] == 32 ? 16 : 8, bpr = w / 8, j, i;
    u32 cols = 0;
    for (j = 0; j < 16; j++) cols |= bpr == 2 ? (u32)(b[j * 2] << 8 | b[j * 2 + 1]) : b[j];
    if (!cols) { *left = 0; return w; }
    for (i = 0; !(cols & (1u << (w - 1 - i))); i++) ;
    *left = i;
    for (j = w - 1; !(cols & (1u << (w - 1 - j))); j--) ;
    return j - i + 1;
}
/* larghezza (in pixel del glifo, non ingrandita) e colonna da cui si parte */
static int uni_box(u32 c, int u, int *left)
{
    int w = unifont_off[u + 1] - unifont_off[u] == 32 ? 16 : 8;
    *left = 0;
    if (trim_script(c) && !is_mark(c)) {
        int iw = uni_ink(u, left);
        return iw + (c < 0x0A80 ? 0 : 1);
    }
    return w;
}

int ui_cp_width(u32 c, int font)
{
    const Font *f = &fonts[font];
    const Glyph *g;
    int u, left;
    if (c < 256) return glyph_of(f, (char)c)->advance;
    if (is_hidden(c)) return 0;
    if ((g = xglyph(f, c))) return g->advance;
    if (is_mark(c)) return 0;
    if ((u = uglyph(c)) >= 0) return (uni_box(c, u, &left) * uscale(f) + 128) >> 8;
    if ((g = xglyph(f, 0xFFFD))) return g->advance;
    return glyph_of(f, '?')->advance;
}
int ui_char_width(char c, int font) { return glyph_of(&fonts[font], c)->advance; }
int ui_height(int font) { return fonts[font].line; }
int ui_ascent(int font) { return fonts[font].ascent; }

static void draw_glyph(const Font *f, const Glyph *g, int x, int y, u32 color)
{
    const u8 *p = f->pixels + g->offset;
    int i, j;
    for (j = 0; j < g->h; j++)
        for (i = 0; i < g->w; i++)
            dot(x + g->x + i, y + g->y + j, color, p[j * g->w + i]);
}
/* glifo Unifont con la cella che parte da x (colonna 0 del glifo) */
static void draw_uni(const Font *f, int u, int x, int y, u32 color)
{
    const u8 *b = unifont_bits + unifont_off[u];
    int w = unifont_off[u + 1] - unifont_off[u] == 32 ? 16 : 8, bpr = w / 8, s = uscale(f), top, i, j, tw, th;
    if (s == 256) {
        top = y + f->ascent - 14;
        for (j = 0; j < 16; j++)
            for (i = 0; i < w; i++)
                if (b[j * bpr + i / 8] & (0x80 >> (i & 7))) dot(x + i, top + j, color, 255);
        return;
    }
    tw = (w * s + 128) >> 8;
    th = (16 * s + 128) >> 8;
    top = y + f->ascent - ((14 * s + 128) >> 8);
    for (j = 0; j < th; j++)
        for (i = 0; i < tw; i++) {
            /* 4 campioni per pixel; basta un campione pieno perche' il tratto resti unito */
            int k, hits = 0;
            for (k = 0; k < 4; k++) {
                int sx = ((i * 2 + (k & 1)) * 256 + 128) / (s * 2), sy = ((j * 2 + (k >> 1)) * 256 + 128) / (s * 2);
                if (sx < w && sy < 16 && (b[sy * bpr + sx / 8] & (0x80 >> (sx & 7)))) hits++;
            }
            if (hits) dot(x + i, top + j, color, hits >= 2 ? 255 : 170);
        }
}

/* disegna un carattere; *org: dove comincia la cella della lettera prima (i segni ci vanno sopra) */
static int draw_cp(int x, int y, u32 c, u32 color, int font, int *org)
{
    const Font *f = &fonts[font];
    const Glyph *g;
    int u;
    if (c < 256) { g = glyph_of(f, (char)c); draw_glyph(f, g, x, y, color); *org = x; return g->advance; }
    if (is_hidden(c)) return 0;
    if ((g = xglyph(f, c))) { draw_glyph(f, g, x, y, color); if (g->advance) *org = x; return g->advance; }
    if ((u = uglyph(c)) >= 0) {
        int left, w, sc = uscale(f);
        if (is_mark(c)) { draw_uni(f, u, *org, y, color); return 0; }
        w = uni_box(c, u, &left);
        *org = x - ((left * sc + 128) >> 8);
        draw_uni(f, u, *org, y, color);
        if (trim_script(c) && c < 0x0A80) {             /* la linea in alto arriva fino all'inizio del disegno */
            const u8 *b = unifont_bits + unifont_off[u];
            int gw = unifont_off[u + 1] - unifont_off[u] == 32 ? 16 : 8, row = gw == 16 ? (b[6] << 8 | b[7]) : b[3], first, k, ty;
            if (row) {
                for (first = 0; !(row & (1 << (gw - 1 - first))); first++) ;
                ty = y + f->ascent - ((11 * sc + 128) >> 8);
                for (k = (left * sc + 128) >> 8; k < (first * sc + 128) >> 8; k++) {
                    int t;
                    for (t = 0; t < (sc + 128) >> 8; t++) dot(*org + k, ty + t, color, 255);
                }
            }
        }
        return (w * sc + 128) >> 8;
    }
    if (is_mark(c)) return 0;
    *org = x;
    if ((g = xglyph(f, 0xFFFD))) { draw_glyph(f, g, x, y, color); return g->advance; }
    g = glyph_of(f, '?');
    draw_glyph(f, g, x, y, color);
    return g->advance;
}

int ui_char(int x, int y, char c, u32 color, int font) { int o = x; return draw_cp(x, y, (u8)c, color, font, &o); }

/* ---- forme delle lettere arabe ---- */
/* per 0x0621..0x064A: isolata, finale, iniziale, mediana (0 = non c'e'); tipo: 0 non si unisce, 1 solo a destra, 2 da tutte e due */
static const u16 arabic_forms[42][4] = {
    {0xFE80, 0, 0, 0}, {0xFE81, 0xFE82, 0, 0}, {0xFE83, 0xFE84, 0, 0}, {0xFE85, 0xFE86, 0, 0}, {0xFE87, 0xFE88, 0, 0},
    {0xFE89, 0xFE8A, 0xFE8B, 0xFE8C}, {0xFE8D, 0xFE8E, 0, 0}, {0xFE8F, 0xFE90, 0xFE91, 0xFE92}, {0xFE93, 0xFE94, 0, 0},
    {0xFE95, 0xFE96, 0xFE97, 0xFE98}, {0xFE99, 0xFE9A, 0xFE9B, 0xFE9C}, {0xFE9D, 0xFE9E, 0xFE9F, 0xFEA0},
    {0xFEA1, 0xFEA2, 0xFEA3, 0xFEA4}, {0xFEA5, 0xFEA6, 0xFEA7, 0xFEA8}, {0xFEA9, 0xFEAA, 0, 0}, {0xFEAB, 0xFEAC, 0, 0},
    {0xFEAD, 0xFEAE, 0, 0}, {0xFEAF, 0xFEB0, 0, 0}, {0xFEB1, 0xFEB2, 0xFEB3, 0xFEB4}, {0xFEB5, 0xFEB6, 0xFEB7, 0xFEB8},
    {0xFEB9, 0xFEBA, 0xFEBB, 0xFEBC}, {0xFEBD, 0xFEBE, 0xFEBF, 0xFEC0}, {0xFEC1, 0xFEC2, 0xFEC3, 0xFEC4},
    {0xFEC5, 0xFEC6, 0xFEC7, 0xFEC8}, {0xFEC9, 0xFECA, 0xFECB, 0xFECC}, {0xFECD, 0xFECE, 0xFECF, 0xFED0},
    {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0},                       /* 063B..063F */
    {0x0640, 0x0640, 0x0640, 0x0640},                                                          /* tatweel */
    {0xFED1, 0xFED2, 0xFED3, 0xFED4}, {0xFED5, 0xFED6, 0xFED7, 0xFED8}, {0xFED9, 0xFEDA, 0xFEDB, 0xFEDC},
    {0xFEDD, 0xFEDE, 0xFEDF, 0xFEE0}, {0xFEE1, 0xFEE2, 0xFEE3, 0xFEE4}, {0xFEE5, 0xFEE6, 0xFEE7, 0xFEE8},
    {0xFEE9, 0xFEEA, 0xFEEB, 0xFEEC}, {0xFEED, 0xFEEE, 0, 0}, {0xFEEF, 0xFEF0, 0, 0}, {0xFEF1, 0xFEF2, 0xFEF3, 0xFEF4}};
/* lettere persiane e urdu piu' comuni */
static const u16 arabic_more[][5] = {
    {0x067E, 0xFB56, 0xFB57, 0xFB58, 0xFB59}, {0x0686, 0xFB7A, 0xFB7B, 0xFB7C, 0xFB7D}, {0x0698, 0xFB8A, 0xFB8B, 0, 0},
    {0x06A9, 0xFB8E, 0xFB8F, 0xFB90, 0xFB91}, {0x06AF, 0xFB92, 0xFB93, 0xFB94, 0xFB95}, {0x06CC, 0xFBFC, 0xFBFD, 0xFBFE, 0xFBFF},
    {0x06BE, 0xFBAA, 0xFBAB, 0xFBAC, 0xFBAD}, {0x06C1, 0xFBA6, 0xFBA7, 0xFBA8, 0xFBA9}, {0x06BA, 0xFB9E, 0xFB9F, 0, 0},
    {0x0679, 0xFB66, 0xFB67, 0xFB68, 0xFB69}, {0x0688, 0xFB88, 0xFB89, 0, 0}, {0x0691, 0xFB8C, 0xFB8D, 0, 0},
    {0x06D2, 0xFBAE, 0xFBAF, 0, 0}};
static const u16 *forms_of(u32 c)
{
    int i;
    if (c >= 0x0621 && c <= 0x064A) return arabic_forms[c - 0x0621][0] ? arabic_forms[c - 0x0621] : 0;
    for (i = 0; i < (int)(sizeof(arabic_more) / sizeof(arabic_more[0])); i++) if (arabic_more[i][0] == c) return &arabic_more[i][1];
    return 0;
}
static int joins_next(u32 c) { const u16 *f = forms_of(c); return f && f[2]; }     /* si attacca alla lettera dopo */
static int joins_prev(u32 c) { const u16 *f = forms_of(c); return f && f[1]; }     /* si attacca a quella prima */

static void shape_arabic(u32 *c, int n)
{
    int i;
    for (i = 0; i < n; i++) {
        const u16 *f = forms_of(c[i]);
        int p, q, before, after;
        if (!f || c[i] == 0x0640) continue;
        for (p = i - 1; p >= 0 && is_mark(c[p]); p--) ;
        for (q = i + 1; q < n && is_mark(c[q]); q++) ;
        before = p >= 0 && joins_next(c[p]) && f[1];
        after = q < n && joins_prev(c[q]) && f[2];
        if (c[i] == 0x0644 && q < n && (c[q] == 0x0622 || c[q] == 0x0623 || c[q] == 0x0625 || c[q] == 0x0627)) {
            static const u16 la[4][2] = {{0xFEF5, 0xFEF6}, {0xFEF7, 0xFEF8}, {0xFEF9, 0xFEFA}, {0xFEFB, 0xFEFC}};
            int k = c[q] == 0x0622 ? 0 : c[q] == 0x0623 ? 1 : c[q] == 0x0625 ? 2 : 3;
            c[i] = la[k][before ? 1 : 0];
            c[q] = 0x200B;                                          /* l'alef e' gia' nella legatura */
            continue;
        }
        c[i] = before && after ? f[3] : before ? f[1] : after ? f[2] : f[0];
    }
}

/* gira un pezzo da destra a sinistra tenendo i segni dopo la loro lettera */
static void reverse_run(u32 *c, int a, int b)
{
    int i, j;
    for (i = a, j = b - 1; i < j; i++, j--) { u32 t = c[i]; c[i] = c[j]; c[j] = t; }
    for (i = a; i < b; i++) {                                       /* ora i segni stanno prima della lettera: si rimettono dopo */
        if (!is_mark(c[i])) continue;
        for (j = i; j < b && is_mark(c[j]); j++) ;
        if (j < b) {
            u32 base = c[j];
            int k;
            for (k = j; k > i; k--) c[k] = c[k - 1];
            c[i] = base;
        }
        i = j;
    }
    for (i = a; i < b; i++) {                                       /* parentesi a specchio */
        u32 m = c[i];
        c[i] = m == '(' ? ')' : m == ')' ? '(' : m == '[' ? ']' : m == ']' ? '[' : m == '{' ? '}' : m == '}' ? '{' :
               m == '<' ? '>' : m == '>' ? '<' : m == 0xAB ? 0xBB : m == 0xBB ? 0xAB : m;
    }
}

/* vocali indiane che si scrivono prima della consonante (es. la "i" in devanagari): vanno davanti al gruppo */
static int prebase(u32 c)
{
    return c == 0x093F || c == 0x09BF || c == 0x09C7 || c == 0x09C8 || c == 0x0A3F || c == 0x0ABF || c == 0x0B47 ||
           (c >= 0x0BC6 && c <= 0x0BC8) || (c >= 0x0D46 && c <= 0x0D48) || c == 0x0DD9 || c == 0x0DDA || c == 0x0DDB;
}
static int consonant(u32 c)
{
    u32 o = c & 0x7F;
    return c >= 0x0900 && c <= 0x0DFF && o >= 0x15 && o <= 0x39;
}
static int virama(u32 c) { return c >= 0x0900 && c <= 0x0DFF && ((c & 0x7F) == 0x4D || c == 0x0DCA); }
static void indic_reorder(u32 *c, int n)
{
    int i, j;
    for (i = 1; i < n; i++) {
        if (!prebase(c[i])) continue;
        j = i - 1;
        while (j > 0 && (c[j] & 0x7F) == 0x3C && c[j] >= 0x0900) j--;            /* nukta */
        if (!consonant(c[j])) continue;
        while (j >= 2 && virama(c[j - 1]) && consonant(c[j - 2])) j -= 2;       /* gruppo di consonanti */
        {
            u32 v = c[i];
            int k;
            for (k = i; k > j; k--) c[k] = c[k - 1];
            c[j] = v;
        }
    }
}

/* testo -> caratteri nell'ordine in cui si vedono (al massimo VIS_MAX per volta); end 0: fino allo zero */
#define VIS_MAX 1024
static int visual(const char **ps, const char *end, u32 *out)
{
    const char *s = *ps;
    int k = 0, i, rtl = 0, arabic = 0, base = -1;
    while ((end ? s < end : *s) && k < VIS_MAX) {
        u32 c = utf8_get(&s);
        if (!c) break;
        if (is_rtl(c)) { rtl = 1; if (c >= 0x0600 && c <= 0x06FF) arabic = 1; }
        out[k++] = c;
    }
    *ps = s;
    indic_reorder(out, k);
    if (!rtl) return k;
    if (arabic) shape_arabic(out, k);
    for (i = 0; i < k && base < 0; i++) if (is_rtl(out[i])) base = 1; else if (is_ltr(out[i])) base = 0;
    if (base == 1) {                                                /* testo da destra: tutto girato, i pezzi latini rimessi dritti */
        int a;
        reverse_run(out, 0, k);
        for (i = 0; i < k; ) {
            if (!is_ltr(out[i])) { i++; continue; }
            a = i;
            while (i < k && !is_rtl(out[i])) i++;
            while (i > a && !is_ltr(out[i - 1])) i--;
            reverse_run(out, a, i);
            {                                                       /* reverse_run ha messo le parentesi a specchio: si rimettono */
                int m;
                for (m = a; m < i; m++) {
                    u32 x = out[m];
                    out[m] = x == '(' ? ')' : x == ')' ? '(' : x == '[' ? ']' : x == ']' ? '[' : x == '{' ? '}' : x == '}' ? '{' :
                             x == '<' ? '>' : x == '>' ? '<' : x == 0xAB ? 0xBB : x == 0xBB ? 0xAB : x;
                }
            }
            if (i == a) i++;
        }
    } else {                                                        /* testo da sinistra con pezzi da destra */
        for (i = 0; i < k; ) {
            int a;
            if (!is_rtl(out[i])) { i++; continue; }
            a = i;
            while (i < k && !is_ltr(out[i])) i++;
            while (i > a && !is_rtl(out[i - 1]) && !is_mark(out[i - 1])) i--;
            reverse_run(out, a, i);
            if (i == a) i++;
        }
    }
    return k;
}

int ui_width_n(const char *s, int n, int font)
{
    u32 v[VIS_MAX];
    const char *end = n < 0 ? 0 : s + n;
    int k, i, w = 0;
    do {
        k = visual(&s, end, v);
        for (i = 0; i < k; i++) w += ui_cp_width(v[i], font);
    } while (k == VIS_MAX);
    return w;
}
int ui_width(const char *s, int font) { return ui_width_n(s, -1, font); }

int ui_text(int x, int y, const char *s, u32 color, int font)
{
    u32 v[VIS_MAX];
    int from = x, k, i, org = x;
    do {
        k = visual(&s, 0, v);
        for (i = 0; i < k; i++) x += draw_cp(x, y, v[i], color, font, &org);
    } while (k == VIS_MAX);
    return x - from;
}

/* Testo tagliato con i puntini se piu' largo di "max". */
void ui_fit(int x, int y, const char *s, u32 color, int font, int max)
{
    u32 v[VIS_MAX];
    int dots = 3 * ui_char_width('.', font), from = x, k, i, org = x;
    if (ui_width(s, font) <= max) { ui_text(x, y, s, color, font); return; }
    k = visual(&s, 0, v);
    for (i = 0; i < k && x - from + ui_cp_width(v[i], font) + dots <= max; i++) x += draw_cp(x, y, v[i], color, font, &org);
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
static int image_alpha = 255;               /* trasparenza in piu' per le immagini (dissolvenze) */
void gfx_alpha(int a) { image_alpha = a < 0 ? 0 : a > 255 ? 255 : a; }

void gfx_image(int x, int y, int w, int h, const u32 *p)
{
    int i, j;
    for (j = 0; j < h; j++) {
        if (y + j < cy0 || y + j >= cy1) continue;
        for (i = 0; i < w; i++) {
            u32 c = p[j * w + i];
            dot(x + i, y + j, c & 0xffffff, (int)(c >> 24) * image_alpha / 255);
        }
    }
}

/* Rettangolo tondo con sfumatura da sinistra a destra (barre di avanzamento). */
void gfx_hgrad(int x, int y, int w, int h, int r, u32 left, u32 right, int a)
{
    int i, j;
    if (w <= 0 || h <= 0) return;
    if (r > w / 2) r = w / 2;
    if (r > h / 2) r = h / 2;
    for (i = 0; i < w; i++) {
        u32 color = mix(left, right, w > 1 ? i * 255 / (w - 1) : 0);
        int ex = i < r ? r - i : i >= w - r ? i - (w - r) + 1 : 0;
        for (j = 0; j < h; j++) {
            int ey = j < r ? r - j : j >= h - r ? j - (h - r) + 1 : 0, cover = 256;
            if (ex && ey) {
                int dx = ex * 256 - 128, dy = ey * 256 - 128;
                cover = r * 256 - (int)isqrt((u32)(dx * dx + dy * dy)) + 128;
                if (cover <= 0) continue;
                if (cover > 256) cover = 256;
            }
            dot(x + i, y + j, color, a * cover >> 8);
        }
    }
}

/* Alone di luce rotondo che sfuma verso i bordi. */
void gfx_glow(int cx, int cy, int radius, u32 color, int strength)
{
    int i, j, r2 = radius * radius;
    if (radius <= 0) return;
    for (j = -radius; j < radius; j++) {
        if (cy + j < cy0 || cy + j >= cy1) continue;
        for (i = -radius; i < radius; i++) {
            int d = i * i + j * j, k;
            if (d >= r2) continue;
            k = 255 - d * 255 / r2;
            dot(cx + i, cy + j, color, strength * (k * k >> 8) >> 8);
        }
    }
}

/* Il marchio di Tiglio: 0 = 128 punti, 1 = 24; size piu' grande o piu' piccolo: scalato. */
void gfx_logo(int x, int y, int size)
{
    if (size == 128) gfx_image(x, y, 128, 128, logo_art[0]);
    else if (size == 24) gfx_image(x, y, 24, 24, logo_art[1]);
    else gfx_image_smooth(x, y, size, size, logo_art[0], 128, 128);
}

/* Immagine scalata con la media dei punti (piu' morbida del punto piu' vicino). */
void gfx_image_smooth(int x, int y, int w, int h, const u32 *p, int sw, int sh)
{
    int i, j;
    if (w <= 0 || h <= 0) return;
    for (j = 0; j < h; j++) {
        int sy0 = j * sh / h, sy1 = (j + 1) * sh / h;
        if (y + j < cy0 || y + j >= cy1) continue;
        if (sy1 <= sy0) sy1 = sy0 + 1;
        for (i = 0; i < w; i++) {
            int sx0 = i * sw / w, sx1 = (i + 1) * sw / w, a = 0, r = 0, g = 0, b = 0, n = 0, u, v;
            if (sx1 <= sx0) sx1 = sx0 + 1;
            for (v = sy0; v < sy1; v++)
                for (u = sx0; u < sx1; u++) {
                    u32 c = p[v * sw + u];
                    int al = (int)(c >> 24);
                    a += al; r += (int)(c >> 16 & 255) * al; g += (int)(c >> 8 & 255) * al; b += (int)(c & 255) * al; n++;
                }
            if (!a) continue;
            dot(x + i, y + j, (u32)(r / a) << 16 | (u32)(g / a) << 8 | (u32)(b / a), a / n * image_alpha / 255);
        }
    }
}

/* Barra di avanzamento: verde che va verso l'oro, con un riflesso che scorre.
   value da 0 a 1000; -1 = non si sa quanto manca (scorre e basta). */
void ui_progress(int x, int y, int w, int h, int value, u32 track)
{
    int fill, shine, sw = w / 4 > 30 ? w / 4 : 30, i;
    gfx_round(x, y, w, h, h / 2, track, track >> 24 ? (int)(track >> 24) : 255);
    if (value < 0) {                                    /* un pezzo che va avanti e indietro */
        int seg = w / 3, pos = (int)(ticks * 3 % (u64)(2 * (w - seg)));
        if (pos > w - seg) pos = 2 * (w - seg) - pos;
        gfx_hgrad(x + pos, y, seg, h, h / 2, 0x2bb583, 0xe8c872, 255);
        return;
    }
    if (value > 1000) value = 1000;
    fill = (int)((long long)w * value / 1000);
    if (fill < h) fill = value > 0 ? h : 0;
    if (!fill) return;
    gfx_hgrad(x, y, fill, h, h / 2, 0x2bb583, mix(0x2bb583, 0xe8c872, fill * 255 / w), 255);
    shine = (int)(ticks * 4 % (u64)(fill + sw)) - sw;  /* il riflesso, solo sulla parte piena */
    for (i = 0; i < sw; i++) {
        int k = i < sw / 2 ? i * 2 * 255 / sw : (sw - i) * 2 * 255 / sw, j, px = shine + i;
        if (px < h / 2 || px >= fill - h / 2) continue;
        for (j = 1; j < h - 1; j++) dot(x + px, y + j, 0xffffff, k * 110 >> 8);
    }
}

/* Testo con le lettere distanziate (titoli). */
int ui_text_spaced(int x, int y, const char *s, u32 color, int font, int gap)
{
    int from = x;
    char one[2] = {0, 0};
    for (; *s; s++) { one[0] = *s; x += ui_text(x, y, one, color, font) + gap; }
    return x - from - gap;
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
