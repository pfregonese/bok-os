#!/usr/bin/env python3
"""Turns the device's own lettering (kernel/text.c, bold) into site/fonts/bok-pixel.woff2.
Usage: make_font.py <glyph-dump> <out.woff2>    Needs: pip install fonttools brotli"""
import sys
from fontTools.fontBuilder import FontBuilder
from fontTools.pens.ttGlyphPen import TTGlyphPen

PX = 100            # font units per device pixel
ASCENT, DESCENT = 9, 3   # in pixels; capitals are 7 tall


def outline(pixels):
    """Boundary loops of a set of pixels, so no seams show between neighbouring squares."""
    edges = {}
    for x, y in pixels:
        for (ax, ay, bx, by, nx, ny) in ((x, y, x, y + 1, x - 1, y), (x, y + 1, x + 1, y + 1, x, y + 1),
                                         (x + 1, y + 1, x + 1, y, x + 1, y), (x + 1, y, x, y, x, y - 1)):
            if (nx, ny) not in pixels:
                edges.setdefault((ax, ay), []).append((bx, by))
    while edges:
        start = next(iter(edges))
        loop, at, came = [start], start, None
        while True:
            options = edges[at]
            # Where two pixels only touch at a corner, turn right: keeps their loops separate.
            if came and len(options) > 1:
                dx, dy = came
                options.sort(key=lambda p: (p[0] - at[0], p[1] - at[1]) != (dy, -dx))
            nxt = options.pop(0)
            if not options:
                del edges[at]
            came = (nxt[0] - at[0], nxt[1] - at[1])
            at = nxt
            if at == start:
                break
            loop.append(at)
        yield [p for i, p in enumerate(loop)
               if (p[0] - loop[i - 1][0], p[1] - loop[i - 1][1]) !=
                  (loop[(i + 1) % len(loop)][0] - p[0], loop[(i + 1) % len(loop)][1] - p[1])]


# On the device these four are squeezed into 6 pixels, which reads badly at headline sizes.
WIDE = {
    "M": "##....## ###..### ######## ##.##.## ##.##.## ##....## ##....## ........ ........",
    "W": "##....## ##....## ##.##.## ##.##.## ######## ###..### ##....## ........ ........",
    "m": "........ ........ #######. ##.##.## ##.##.## ##.##.## ##.##.## ........ ........",
    "w": "........ ........ ##.##.## ##.##.## ##.##.## ######## .##..##. ........ ........",
}

glyphs, widths, cmap = {}, {}, {}
blank = TTGlyphPen(None)
glyphs[".notdef"], widths[".notdef"] = blank.glyph(), (6 * PX, 0)
for line in open(sys.argv[1]):
    code, advance, *rows = line.split()
    code, advance = int(code), int(advance)
    if chr(code) in WIDE:
        advance, rows = 9, WIDE[chr(code)].split()
    pixels = {(x, 6 - y) for y, row in enumerate(rows) for x, c in enumerate(row) if c == "#"}
    pen = TTGlyphPen(None)
    for loop in outline(pixels):
        pen.moveTo((loop[0][0] * PX, loop[0][1] * PX))
        for x, y in loop[1:]:
            pen.lineTo((x * PX, y * PX))
        pen.closePath()
    name = f"u{code:04X}"
    glyphs[name], cmap[code] = pen.glyph(), name
    widths[name] = (advance * PX, min((x for x, _ in pixels), default=0) * PX)
cmap[0x2019], cmap[0xA0] = cmap[0x27], cmap[0x20]

fb = FontBuilder(10 * PX, isTTF=True)
fb.setupGlyphOrder(list(glyphs))
fb.setupCharacterMap(cmap)
fb.setupGlyf(glyphs)
fb.setupHorizontalMetrics(widths)
fb.setupHorizontalHeader(ascent=ASCENT * PX, descent=-DESCENT * PX)
fb.setupNameTable({"familyName": "Bok Pixel", "styleName": "Regular"})
fb.setupOS2(sTypoAscender=ASCENT * PX, sTypoDescender=-DESCENT * PX, usWinAscent=ASCENT * PX,
            usWinDescent=DESCENT * PX, sCapHeight=7 * PX, sxHeight=5 * PX)
fb.setupPost()
fb.font.flavor = "woff2"
fb.save(sys.argv[2])
print(len(cmap), "characters")
