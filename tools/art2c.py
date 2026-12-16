"""Prepara font sfumati, icone e puntatori di Tiglio OS (serve Pillow).
Le icone sono disegnate qui, 4 volte piu' grandi e poi ridotte.
SPDX-License-Identifier: MIT"""
import gzip
import pathlib
import sys

from PIL import Image, ImageDraw, ImageFont

FONTS = [("NotoSans-Regular.ttf", 13), ("NotoSans-Regular.ttf", 15), ("NotoSans-Bold.ttf", 14),
         ("NotoSans-Bold.ttf", 20), ("NotoSans-Bold.ttf", 34), ("DejaVuSansMono.ttf", 15),
         ("NotoSans-Italic.ttf", 15), ("NotoSerif-Regular.ttf", 22), ("NotoSerif-Regular.ttf", 29)]
STORE_APPS = ["bounce", "catch", "counter", "dice", "dodge", "fireworks", "guess", "pong",
              "reaction", "sketch", "stopwatch", "trail"]
SIZES = [56, 44, 24]
# lettere e simboli oltre il Latin-1 disegnati dai font Noto/DejaVu a ogni misura;
# tutto il resto (CJK, arabo, ebraico, devanagari, thai...) viene da GNU Unifont
EXTRA = [(0x0100, 0x024F), (0x0259, 0x0259), (0x02BB, 0x02DD), (0x0300, 0x036F), (0x0370, 0x03FF), (0x0400, 0x04FF),
         (0x1E00, 0x1EFF), (0x2010, 0x205E), (0x20A0, 0x20C0), (0x2100, 0x2122), (0x2126, 0x2126), (0x2153, 0x215E),
         (0x2190, 0x2199), (0x2202, 0x2202), (0x2206, 0x2206), (0x220F, 0x2212), (0x2215, 0x2215), (0x2219, 0x221A),
         (0x221E, 0x221E), (0x222B, 0x222B), (0x2248, 0x2248), (0x2260, 0x2265), (0x25A0, 0x25A1), (0x25AA, 0x25AB),
         (0x25B2, 0x25B2), (0x25BA, 0x25BA), (0x25BC, 0x25BC), (0x25C4, 0x25C4), (0x25CA, 0x25CB), (0x25CF, 0x25CF),
         (0x2713, 0x2713), (0xFB01, 0xFB02), (0xFFFD, 0xFFFD)]
S = 224                     # tela di disegno delle icone
W = (255, 255, 255, 255)


def tile(top, bottom):
    """Quadrato molto arrotondato con sfumatura verticale e un filo di luce."""
    grad = Image.new("RGBA", (S, S))
    d = ImageDraw.Draw(grad)
    for y in range(S):
        d.line([(0, y), (S, y)], tuple(a + (b - a) * y // (S - 1) for a, b in zip(top, bottom)) + (255,))
    mask = Image.new("L", (S, S), 0)
    ImageDraw.Draw(mask).rounded_rectangle([4, 4, S - 5, S - 5], 52, fill=255)
    out = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    out.paste(grad, (0, 0), mask)
    light = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    ImageDraw.Draw(light).rounded_rectangle([4, 4, S - 5, S - 5], 52, outline=(255, 255, 255, 60), width=4)
    return Image.alpha_composite(out, light)


def line(d, points, width, color=W):
    d.line(points, color, width, joint="curve")
    for x, y in (points[0], points[-1]):
        d.ellipse([x - width / 2, y - width / 2, x + width / 2, y + width / 2], color)


def dot(d, x, y, r, color=W):
    d.ellipse([x - r, y - r, x + r, y + r], color)


def box(d, a, b, c, e, r, color=W):
    d.rounded_rectangle([a, b, c, e], r, fill=color)


def terminal(d):
    line(d, [(56, 74), (98, 112), (56, 150)], 18)
    line(d, [(114, 156), (170, 156)], 18, (110, 231, 183, 255))


def notes(d):
    box(d, 58, 40, 166, 184, 18)
    for y, x in ((80, 144), (108, 144), (136, 122)):
        line(d, [(80, y), (x, y)], 11, (245, 158, 11, 255))


def paint(d):
    d.ellipse([40, 44, 184, 180], W)
    d.ellipse([122, 126, 170, 170], (190, 24, 93, 255))
    for x, y, c in ((76, 90, (239, 68, 68)), (112, 70, (245, 158, 11)), (148, 90, (34, 197, 94)), (78, 132, (59, 130, 246))):
        dot(d, x, y, 15, c + (255,))


def info(d):
    dot(d, 112, 66, 17)
    box(d, 96, 96, 128, 174, 16)


def files(d):
    box(d, 42, 58, 112, 100, 14, (255, 255, 255, 190))
    box(d, 42, 76, 182, 170, 18)


def settings(d):
    import math
    for i in range(8):
        a = math.pi * i / 4
        line(d, [(112 + 46 * math.cos(a), 112 + 46 * math.sin(a)), (112 + 70 * math.cos(a), 112 + 70 * math.sin(a))], 26)
    dot(d, 112, 112, 56)
    dot(d, 112, 112, 24, (75, 85, 99, 255))


def web(d):
    for box_ in ([44, 44, 180, 180], [82, 44, 142, 180]):
        d.ellipse(box_, outline=W, width=11)
    line(d, [(50, 112), (174, 112)], 11)
    for y in (78, 146):
        line(d, [(62, y), (162, y)], 9)


def code(d):
    line(d, [(82, 72), (44, 112), (82, 152)], 17)
    line(d, [(142, 72), (180, 112), (142, 152)], 17)
    line(d, [(126, 62), (98, 162)], 15)


def store(d):
    d.arc([78, 36, 146, 116], 180, 360, W, 14)
    line(d, [(85, 74), (85, 92)], 14)
    line(d, [(139, 74), (139, 92)], 14)
    box(d, 50, 76, 174, 180, 22)
    line(d, [(86, 126), (106, 146), (140, 108)], 14, (16, 150, 105, 255))


def bounce(d):
    dot(d, 138, 84, 32)
    for x, y, r in ((60, 160, 9), (78, 126, 12), (100, 102, 16)):
        dot(d, x, y, r, (255, 255, 255, 170))
    line(d, [(46, 184), (178, 184)], 10)


def catch(d):
    d.polygon([(52, 122), (172, 122), (154, 178), (70, 178)], W)
    dot(d, 112, 64, 22)
    line(d, [(46, 118), (178, 118)], 12)


def counter(d):
    box(d, 46, 46, 178, 178, 30)
    c = (79, 70, 229, 255)
    line(d, [(82, 112), (142, 112)], 17, c)
    line(d, [(112, 82), (112, 142)], 17, c)


def dice(d):
    box(d, 44, 44, 180, 180, 32)
    for x, y in ((78, 78), (146, 78), (112, 112), (78, 146), (146, 146)):
        dot(d, x, y, 13, (225, 29, 72, 255))


def dodge(d):
    d.polygon([(112, 40), (174, 66), (164, 140), (112, 186), (60, 140), (50, 66)], W)
    line(d, [(90, 110), (108, 130), (140, 90)], 14, (234, 88, 12, 255))


def fireworks(d):
    import math
    for i in range(10):
        a = math.pi * i / 5
        line(d, [(112 + 30 * math.cos(a), 112 + 30 * math.sin(a)), (112 + 70 * math.cos(a), 112 + 70 * math.sin(a))], 10)
        dot(d, 112 + 82 * math.cos(a + .3), 112 + 82 * math.sin(a + .3), 6)
    dot(d, 112, 112, 12)


def guess(d):
    f = ImageFont.truetype(str(FONT_DIR / "NotoSans-Bold.ttf"), 150)
    d.text((112, 110), "?", W, font=f, anchor="mm")


def pong(d):
    box(d, 46, 62, 68, 162, 11)
    box(d, 156, 62, 178, 162, 11)
    dot(d, 112, 98, 17)


def reaction(d):
    d.polygon([(124, 32), (60, 124), (106, 124), (96, 192), (166, 92), (118, 92)], W)


def sketch(d):
    d.polygon([(54, 170), (68, 124), (140, 52), (172, 84), (100, 156)], W)
    line(d, [(122, 70), (154, 102)], 8, (8, 145, 178, 255))
    line(d, [(110, 182), (176, 182)], 10)


def stopwatch(d):
    d.ellipse([48, 56, 176, 184], outline=W, width=15)
    line(d, [(112, 36), (112, 54)], 18)
    line(d, [(112, 120), (112, 86)], 13)
    line(d, [(112, 120), (138, 132)], 13)


def trail(d):
    line(d, [(48, 170), (48, 116), (110, 116), (110, 62), (168, 62)], 22)
    dot(d, 170, 62, 21, (253, 224, 71, 255))


def calc(d):
    box(d, 56, 36, 168, 188, 22)
    box(d, 74, 54, 150, 84, 8, (30, 64, 175, 255))
    for y in (114, 140, 166):
        for x in (84, 112, 140):
            dot(d, x, y, 9, (30, 64, 175, 255))


def canvas(d):
    box(d, 40, 50, 184, 174, 16)
    d.polygon([(56, 158), (96, 104), (122, 140), (142, 118), (170, 158)], (5, 150, 105, 255))
    dot(d, 140, 86, 17, (245, 158, 11, 255))


def snake(d):
    line(d, [(52, 160), (112, 160), (112, 100), (164, 100), (164, 62)], 30)
    dot(d, 164, 60, 24)
    dot(d, 156, 56, 5, (21, 94, 57, 255))
    dot(d, 174, 56, 5, (21, 94, 57, 255))


def pairs(d):
    box(d, 40, 46, 106, 138, 12, (255, 255, 255, 170))
    box(d, 108, 80, 182, 182, 12)
    dot(d, 145, 131, 22, (219, 39, 119, 255))


def music(d):
    line(d, [(96, 60), (96, 150)], 14)
    line(d, [(156, 46), (156, 136)], 14)
    d.polygon([(89, 52), (163, 38), (163, 70), (89, 84)], W)
    dot(d, 78, 154, 26)
    dot(d, 138, 140, 26)


def publish(d):
    d.ellipse([44, 44, 180, 180], outline=W, width=13)
    line(d, [(86, 138), (140, 84)], 15)
    line(d, [(102, 84), (140, 84), (140, 122)], 15)


ICONS = [(terminal, (55, 65, 81), (17, 24, 39)), (notes, (253, 224, 71), (245, 158, 11)),
         (paint, (244, 114, 182), (190, 24, 93)), (info, (96, 165, 250), (37, 99, 235)),
         (files, (56, 189, 248), (2, 132, 199)), (settings, (156, 163, 175), (75, 85, 99)),
         (web, (45, 212, 191), (13, 116, 144)), (code, (167, 139, 250), (91, 33, 182)),
         (store, (52, 211, 153), (4, 120, 87)),
         (bounce, (251, 146, 60), (194, 65, 12)), (catch, (74, 222, 128), (21, 128, 61)),
         (counter, (129, 140, 248), (67, 56, 202)), (dice, (251, 113, 133), (190, 18, 60)),
         (dodge, (253, 186, 116), (234, 88, 12)), (fireworks, (99, 102, 241), (30, 27, 75)),
         (guess, (192, 132, 252), (126, 34, 206)), (pong, (71, 85, 105), (15, 23, 42)),
         (reaction, (250, 204, 21), (202, 138, 4)), (sketch, (34, 211, 238), (8, 145, 178)),
         (stopwatch, (248, 113, 113), (185, 28, 28)), (trail, (163, 230, 53), (63, 98, 18)),
         (calc, (96, 165, 250), (30, 64, 175)), (canvas, (52, 211, 153), (4, 120, 87)),
         (snake, (74, 222, 128), (21, 94, 57)), (pairs, (244, 114, 182), (157, 23, 77)),
         (music, (167, 139, 250), (109, 40, 217)), (publish, (244, 114, 182), (190, 24, 93))]


def leaf_points(cx, cy, size):
    """Contorno di una foglia di tiglio: cuore largo con la punta in alto."""
    import math
    pts = []
    for i in range(181):
        t = math.pi * 2 * i / 180
        # cardioide schiacciata: base a cuore, punta allungata
        x = 16 * math.sin(t) ** 3
        y = 13 * math.cos(t) - 5 * math.cos(2 * t) - 2 * math.cos(3 * t) - math.cos(4 * t)
        pts.append((cx + x * size / 34, cy + y * size / 34 - size * 0.06))
    return pts


def logo(size):
    """Il marchio di Tiglio: foglia chiara su una piastrella verde, con le venature."""
    big = 512
    im = tile((52, 211, 153), (6, 95, 70)).resize((big, big), Image.LANCZOS)
    d = ImageDraw.Draw(im)
    pts = leaf_points(big / 2, big / 2 + 8, big * 0.62)
    d.polygon(pts, (246, 250, 244, 255))
    green = (12, 107, 71, 255)
    line(d, [(big / 2, big * 0.20), (big / 2, big * 0.66)], 16, green)
    line(d, [(big / 2, big * 0.66), (big / 2 + big * 0.03, big * 0.84)], 16, (246, 250, 244, 255))
    for k, (y0, dx, dy) in enumerate([(0.36, 0.11, -0.07), (0.47, 0.17, -0.09), (0.58, 0.19, -0.08)]):
        for sgn in (-1, 1):
            line(d, [(big / 2, big * y0), (big / 2 + sgn * big * dx, big * (y0 + dy))], 13, green)
    return im.resize((size, size), Image.LANCZOS)


def glyphs():
    """Piccoli simboli dei comandi (sola trasparenza, 16x16)."""
    def close(d):
        line(d, [(18, 18), (46, 46)], 7)
        line(d, [(46, 18), (18, 46)], 7)

    def back(d):
        line(d, [(38, 14), (20, 32), (38, 50)], 7)

    def forward(d):
        line(d, [(26, 14), (44, 32), (26, 50)], 7)

    def reload(d):
        d.arc([12, 12, 52, 52], 30, 320, W, 7)
        d.polygon([(38, 6), (58, 20), (36, 28)], W)

    def lock(d):
        d.arc([20, 8, 44, 40], 180, 360, W, 7)
        box(d, 14, 28, 50, 56, 7)

    def plus(d):
        line(d, [(32, 14), (32, 50)], 7)
        line(d, [(14, 32), (50, 32)], 7)

    def search(d):
        d.ellipse([10, 10, 42, 42], outline=W, width=7)
        line(d, [(38, 38), (54, 54)], 8)

    def trash(d):
        line(d, [(14, 18), (50, 18)], 6)
        box(d, 20, 22, 44, 56, 5)
        line(d, [(26, 10), (38, 10)], 6)

    def folder(d):
        box(d, 6, 16, 58, 54, 6)
        box(d, 6, 10, 28, 20, 4)

    def file(d):
        d.polygon([(14, 6), (40, 6), (52, 18), (52, 58), (14, 58)], W)

    def play(d):
        d.polygon([(18, 10), (54, 32), (18, 54)], W)

    def up(d):
        line(d, [(14, 34), (32, 16), (50, 34)], 7)
        line(d, [(32, 18), (32, 52)], 7)

    def pencil(d):
        line(d, [(14, 50), (46, 18)], 10)
        d.polygon([(8, 56), (12, 44), (20, 52)], W)

    def brush(d):
        line(d, [(22, 42), (50, 14)], 8)
        dot(d, 16, 48, 10)

    def eraser(d):
        d.polygon([(8, 40), (34, 14), (56, 36), (30, 60)], W)

    def seg(d):
        line(d, [(12, 52), (52, 12)], 7)

    def rect(d):
        d.rectangle([10, 14, 54, 50], outline=W, width=7)

    def ellipse(d):
        d.ellipse([8, 12, 56, 52], outline=W, width=7)

    def bucket(d):
        d.polygon([(10, 30), (30, 10), (50, 30), (30, 50)], W)
        dot(d, 52, 48, 7)

    def book(d):
        box(d, 8, 10, 30, 54, 4)
        box(d, 34, 10, 56, 54, 4)

    def save(d):
        box(d, 8, 8, 56, 56, 6)
        box(d, 18, 12, 44, 24, 2, (0, 0, 0, 0))
        box(d, 16, 34, 48, 52, 3, (0, 0, 0, 0))

    def minus(d):
        line(d, [(14, 32), (50, 32)], 7)

    def square(d):
        d.rectangle([14, 14, 50, 50], outline=W, width=7)

    def stop(d):
        box(d, 14, 14, 50, 50, 5)

    def gear(d):
        import math
        for i in range(8):
            a = math.pi * i / 4
            line(d, [(32 + 14 * math.cos(a), 32 + 14 * math.sin(a)), (32 + 26 * math.cos(a), 32 + 26 * math.sin(a))], 9)
        d.ellipse([14, 14, 50, 50], outline=W, width=8)

    def check(d):
        line(d, [(12, 34), (26, 48), (52, 18)], 8)

    def home(d):
        d.polygon([(32, 6), (60, 30), (52, 30), (52, 58), (12, 58), (12, 30), (4, 30)], W)
        box(d, 26, 38, 38, 58, 3, (0, 0, 0, 0))

    for draw in (close, back, forward, reload, lock, plus, search, trash, folder, file, play, up, pencil, brush,
                 eraser, seg, rect, ellipse, bucket, book, save, minus, square, stop, gear, check, home):
        im = Image.new("RGBA", (64, 64), (0, 0, 0, 0))
        draw(ImageDraw.Draw(im))
        yield im.resize((16, 16), Image.LANCZOS).getchannel("A").tobytes()


def cursors():
    shape = [(0, 0), (0, 17), (4.2, 13.4), (6.8, 19.4), (10, 18), (7.4, 12.2), (12.6, 12.2)]
    for size in (24, 34):
        k = size / 22 * 4
        points = [(8 + x * k, 8 + y * k) for x, y in shape]
        edge = Image.new("L", (size * 4, size * 4), 0)
        ImageDraw.Draw(edge).line(points + points[:2], 255, int(2.6 * k), joint="curve")
        ImageDraw.Draw(edge).polygon(points, 255)
        fill = Image.new("L", (size * 4, size * 4), 0)
        ImageDraw.Draw(fill).polygon(points, 255)
        for im in (edge, fill):
            yield size, im.resize((size, size), Image.LANCZOS).tobytes()


def array(kind, name, values, fmt="%d", per=24):
    rows = [",".join(fmt % v for v in values[i:i + per]) for i in range(0, len(values), per)]
    return "static const %s %s[] = {\n%s};\n" % (kind, name, ",\n".join(rows))


def unifont(path):
    """GNU Unifont (.hex): punti di codice ordinati, inizio di ogni glifo, bit (8x16 o 16x16)."""
    cps, offs, bits = [], [], bytearray()
    for line in gzip.open(path, "rt", encoding="ascii"):
        code, _, hexa = line.strip().partition(":")
        cp = int(code, 16)
        if 0xE000 <= cp <= 0xF8FF or cp < 0x20 or 0x7F <= cp < 0xA0:      # uso privato e controlli: niente
            continue
        cps.append(cp)
        offs.append(len(bits))
        bits += bytes.fromhex(hexa)
    offs.append(len(bits))
    return cps, offs, bits


def main(font_dir, out_path):
    global FONT_DIR
    FONT_DIR = pathlib.Path(font_dir)
    out = ['/* Generato da tools/art2c.py */\n#include "tiglio.h"\n']
    fonts = []
    for n, (name, size) in enumerate(FONTS):
        font = ImageFont.truetype(str(FONT_DIR / name), size)
        ascent, descent = font.getmetrics()
        pixels, table = bytearray(), []
        for code_ in range(32, 256):
            ch = chr(code_) if not 127 <= code_ < 160 else "?"
            left, top, right, bottom = font.getbbox(ch)
            w, h = max(0, right - left), max(0, bottom - top)
            table.append("{%d,%d,%d,%d,%d,%d}" % (len(pixels), w, h, left, top, round(font.getlength(ch))))
            if w and h:
                im = Image.new("L", (w, h), 0)
                ImageDraw.Draw(im).text((-left, -top), ch, 255, font=font)
                pixels += im.tobytes()
        # glifi in piu': solo quelli che il font ha davvero (non il quadratino di "manca")
        missing = bytes(font.getmask("\uE000")), font.getbbox("\uE000")
        xcps, xtable = [], []
        for a, b in EXTRA:
            for cp in range(a, b + 1):
                ch = chr(cp)
                if (bytes(font.getmask(ch)), font.getbbox(ch)) == missing:
                    continue
                left, top, right, bottom = font.getbbox(ch)
                w, h = max(0, right - left), max(0, bottom - top)
                xcps.append(cp)
                xtable.append("{%d,%d,%d,%d,%d,%d}" % (len(pixels), w, h, left, top, round(font.getlength(ch))))
                if w and h:
                    im = Image.new("L", (w, h), 0)
                    ImageDraw.Draw(im).text((-left, -top), ch, 255, font=font)
                    pixels += im.tobytes()
        out.append(array("u8", "pix%d" % n, list(pixels), per=32))
        out.append("static const Glyph gl%d[224] = {%s};\n" % (n, ",\n".join(table)))
        out.append(array("u16", "xcp%d" % n, xcps))
        out.append("static const Glyph xgl%d[%d] = {%s};\n" % (n, len(xtable), ",\n".join(xtable)))
        fonts.append("{gl%d, pix%d, %d, xcp%d, xgl%d, %d, %d}" % (n, n, ascent + descent, n, n, len(xcps), ascent))
    out.append("const Font fonts[] = {%s};\n" % ", ".join(fonts))
    cps, offs, bits = unifont(FONT_DIR / "unifont-16.0.04.hex.gz")
    out.append(array("u16", "uni_cp", cps, per=32))
    out.append(array("u32", "uni_off", offs, per=24))
    out.append(array("u8", "uni_bits", list(bits), per=48))
    out.append("const u16 *const unifont_cp = uni_cp;\nconst u32 *const unifont_off = uni_off;\n"
               "const u8 *const unifont_bits = uni_bits;\nconst int unifont_count = %d;\n" % len(cps))

    images = []
    for draw, top, bottom in ICONS:
        im = tile(top, bottom)
        art = Image.new("RGBA", (S, S), (0, 0, 0, 0))
        draw(ImageDraw.Draw(art))
        images.append(Image.alpha_composite(im, art))
    for k, size in enumerate(SIZES):
        data = []
        for im in images:
            small = im.resize((size, size), Image.LANCZOS)
            data += [(a << 24) | (r << 16) | (g << 8) | b for r, g, b, a in small.getdata()]
        out.append(array("u32", "ic%d" % size, data, "0x%x", 12))
    out.append("const u32 *const icon_art[3] = {%s};\n" % ", ".join("ic%d" % s for s in SIZES))

    data = []
    for size in (128, 24):
        small = logo(size)
        data += [(a << 24) | (r << 16) | (g << 8) | b for r, g, b, a in small.getdata()]
    out.append(array("u32", "logo_px", data, "0x%x", 12))
    out.append("const u32 *const logo_art[2] = {logo_px, logo_px + 128 * 128};\n")
    logo(256).save(pathlib.Path(out_path).with_name("logo.png"))

    out.append(array("u8", "gly", list(b"".join(glyphs())), per=32))
    out.append("const u8 *const glyph_art = gly;\n")
    for i, (size, data) in enumerate(cursors()):
        out.append(array("u8", "cur%d" % i, list(data), per=32))
    out.append("const u8 *const cursor_art[4] = {cur0, cur1, cur2, cur3};\n")
    pathlib.Path(out_path).write_text("".join(out), encoding="ascii", newline="\n")
    print("Grafica: %d font, %d icone, %d glifi Unifont" % (len(FONTS), len(images), len(cps)))


if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2])
