# RAGANA's splash for the firmware, from the approved mockup's code (FM-1/ragana/tools/splash.py, 2026-12-01): Laimas slotina (Laima's broom) surfacing from water through a dot raster,
# the wordmark RaGaNA on top (rune-like monoline letters, Strega's rhythm of tall and low letters), under the
# symbol "BY NUBO.INSTRUMENTS" (NUBO. in gold) and "V.XX". 1-bit (bone on black) but the gold NUBO., no frame.
# 240x240 device pixels, no anti-aliasing (shapes drawn at x4, then thresholded).
#   python -I tools/gen_splash.py   (from the repo's root; writes firmware/gen/m2k_splash.h)
import math, os, sys
from PIL import Image, ImageDraw, ImageFont

W = H = 240
SS = 4
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FONT = os.path.join(ROOT, "assets", "fonts", "mono2k-pixel", "mono2k-font.otf")

BLACK, BONE, GOLD = 0, 1, 2
PAL = {BLACK: (0, 0, 0), BONE: (232, 224, 204), GOLD: (212, 167, 44)}
BAYER4 = [[0, 8, 2, 10], [12, 4, 14, 6], [3, 11, 1, 9], [15, 7, 13, 5]]


def mask_from(draw_fn):
    big = Image.new("L", (W * SS, H * SS), 0)
    draw_fn(ImageDraw.Draw(big))
    px = big.resize((W, H), Image.BOX).load()
    return [[px[x, y] >= 128 for x in range(W)] for y in range(H)]


def stroke(d, pts, w, fill=255):
    s = [(x * SS, y * SS) for x, y in pts]
    d.line(s, fill=fill, width=int(w * SS))
    r = w * SS / 2
    for x, y in s:
        d.ellipse([x - r, y - r, x + r, y + r], fill=fill)


# ---- the wordmark: monoline, round caps, angular; tall R G N A, low a (Strega's "Stre9A" rhythm), our own glyphs
LH, ST, XH = 26, 3.6, 0.42
WID = {"R": 18, "a": 17, "G": 19, "N": 18, "A": 21}


def glyph(ch, ox, oy):
    lw = WID[ch]
    x0, y0, x1, y1 = ox, oy, ox + lw, oy + LH
    yx, ym = oy + LH * XH, oy + LH * 0.5
    if ch == "R":
        return [[(x0, y1), (x0, y0), (x1, y0), (x1, y0 + 4), (x0 + 2, ym + 1)], [(x0 + 2, ym + 1), (x1, y1)]]
    if ch == "a":                # a low open wedge (Strega's e is a wedge too)
        return [[(x1, yx), (x0, y1), (x1, y1), (x1, yx)]]
    if ch == "G":                # hooked, open at the top right, the spur turned in
        return [[(x1 - 1, y0 + 3), (x1 - 4, y0), (x0, y0), (x0, y1), (x1, y1), (x1, ym), (x0 + 7, ym)]]
    if ch == "N":
        return [[(x0, y1), (x0, y0), (x1, y1), (x1, y0 + 1)]]
    if ch == "A":                # no bar: a tick off the right leg instead
        return [[(x0, y1), (x0 + lw * 0.55, y0), (x1, y1)], [(x0 + lw * 0.78, ym + 3), (x0 + lw * 0.42, ym + 6)]]


def wordmark(d, word, cy):
    gap = 5
    ox = (W - (sum(WID[c] for c in word) + (len(word) - 1) * gap)) / 2
    for ch in word:
        for pl in glyph(ch, ox, cy - LH / 2):
            stroke(d, pl, ST)
        ox += WID[ch] + gap


# ---- the symbol: Laimas slotina, a stem and chevrons rising from it (the witch's broom too); flip -1: reflection
def slotina(d, cx, cy, r, flip=1):
    stroke(d, [(cx, cy - flip * r), (cx, cy + flip * r)], 4.4)
    n = 4
    for i in range(n):
        y = cy - flip * r * 0.75 + flip * i * (r * 1.55 / (n - 1))
        wdt = r * (0.42 + 0.17 * i)
        stroke(d, [(cx - wdt, y - flip * wdt * 0.8), (cx, y), (cx + wdt, y - flip * wdt * 0.8)], 4.4)


# ---- the small type: the owner's pixel font at its native 8 px, x2 by nearest neighbour, glyph by glyph cropped
# to its ink a design pixel apart (as gen_font.py sets type); span: the characters to mark (gold)
def text_mask(s, cy, scale=2, span=None):
    f = ImageFont.truetype(FONT, 8)
    cols, rows, tag = [], 12, []
    for i, ch in enumerate(s):
        on = span is not None and span[0] <= i < span[1]
        if ch == " ":
            cols += [[0] * rows] * 3
            tag += [on] * 3
            continue
        g = Image.new("L", (12, rows), 0)
        ImageDraw.Draw(g).text((2, 1), ch, font=f, fill=255)
        g = g.point(lambda v: 255 if v >= 128 else 0)
        bb = g.getbbox()
        gp = g.load()
        for x in range(bb[0], bb[2]):
            cols.append([gp[x, y] for y in range(rows)])
            tag.append(on)
        cols.append([0] * rows)
        tag.append(on)
    cols.pop()
    tag.pop()
    im = Image.new("L", (len(cols), rows), 0)
    ip = im.load()
    for x, c in enumerate(cols):
        for y, v in enumerate(c):
            ip[x, y] = v
    bb = im.getbbox()
    im = im.crop(bb)
    tag = tag[bb[0]:bb[2]]
    im = im.resize((im.width * scale, im.height * scale), Image.NEAREST)
    m = [[False] * W for _ in range(H)]
    g = [[False] * W for _ in range(H)]
    ox, oy = (W - im.width) // 2, cy - im.height // 2
    px = im.load()
    for y in range(im.height):
        for x in range(im.width):
            if px[x, y] and 0 <= ox + x < W and 0 <= oy + y < H:
                m[oy + y][ox + x] = True
                g[oy + y][ox + x] = tag[x // scale]
    return m, g



# ---- the firmware's parts: what stays (the wordmark, the line under, the version; NUBO. gold), the symbol and its
# reflection as masks with each row's raster level at full emergence (the firmware scales them and draws the ripples)
CX, CY, R = 120, 100, 38
WATER = CY + R + 8
sym = mask_from(lambda d: slotina(d, CX, CY, R))
refl = mask_from(lambda d: slotina(d, CX, 2 * WATER - CY, R, -1))
word = mask_from(lambda d: wordmark(d, "RaGaNA", 34))
by, by_gold = text_mask("BY NUBO.INSTRUMENTS", 192, span=(3, 8))
top, bot = CY - R, WATER


def bits(rows):
    out = []
    for r in rows:
        for b in range(0, W, 8):
            v = 0
            for k in range(8):
                v = v << 1 | (1 if r[b + k] else 0)
            out.append(v)
    return out


still = [[word[y][x] or by[y][x] for x in range(W)] for y in range(H)]
y0s = min(y for y in range(H) if any(still[y])); y1s = max(y for y in range(H) if any(still[y])) + 1
g0 = min(y for y in range(H) if any(by_gold[y])); g1 = max(y for y in range(H) if any(by_gold[y])) + 1
s0 = min(y for y in range(WATER) if any(sym[y])); s1 = WATER
r0 = WATER + 3; r1 = 176
lv_sym = []
for y in range(s0, s1):
    t = (y - top) / (bot - top)
    lv_sym.append(16 if t < 0.62 else int(3 + 13 * (1 - (t - 0.62) / 0.38) ** 1.2))
lv_ref = [max(0, int(11 * (1 - (y - WATER) / (R * 0.9)))) if (y // 4) % 3 != 2 else 0 for y in range(r0, r1)]


def arr(name, data):
    lines = []
    for i in range(0, len(data), 24):
        lines.append("    " + ",".join("0x%02x" % v for v in data[i:i + 24]) + ",")
    return "static const uint8_t %s[%d] = {\n%s\n};\n" % (name, len(data), "\n".join(lines))


o = ["/* generated by tools/gen_splash.py: do not edit. RAGANA's splash (the approved mockup's): the still parts, the",
     " * gold, Laimas slotina and its reflection, each a band of rows 240 wide (30 bytes a row), and the raster's level",
     " * a row (of 16) at full emergence */",
     "#define SPL_STILL_Y0 %d\n#define SPL_STILL_Y1 %d\n#define SPL_GOLD_Y0 %d\n#define SPL_GOLD_Y1 %d" % (y0s, y1s, g0, g1),
     "#define SPL_SYM_Y0 %d\n#define SPL_SYM_Y1 %d\n#define SPL_REF_Y0 %d\n#define SPL_REF_Y1 %d\n#define SPL_WATER %d" % (s0, s1, r0, r1, WATER),
     arr("SPL_STILL", bits(still[y0s:y1s])), arr("SPL_GOLD", bits(by_gold[g0:g1])), arr("SPL_SYM", bits(sym[s0:s1])),
     arr("SPL_REF", bits(refl[r0:r1])), arr("SPL_SYM_LV", lv_sym), arr("SPL_REF_LV", lv_ref)]
open(os.path.join(ROOT, "firmware", "gen", "m2k_splash.h"), "w", encoding="utf-8", newline="\n").write("\n".join(o))
print("splash: still %d..%d, gold %d..%d, symbol %d..%d, reflection %d..%d" % (y0s, y1s, g0, g1, s0, s1, r0, r1))
