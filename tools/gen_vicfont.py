"""Make a web font (WOFF) from the VIC-20 character ROM, for the PETSCII UI
theme: every set pixel of the 8x8 glyphs becomes a square, so the font
renders crisply at multiples of 8 px. Personal build only (the ROM comes
from orig/rom); the output goes to build/gen and is never committed.

Usage: python3 tools/gen_vicfont.py CHARROM OUT.woff
"""
import sys

from fontTools.fontBuilder import FontBuilder
from fontTools.pens.ttGlyphPen import TTGlyphPen

UPM = 1024
PX = UPM // 8


def screen_code(cp):
    """Screen code (upper-case/graphics set) for a Unicode code point, or None."""
    if 0x40 <= cp <= 0x5F:
        return cp - 0x40
    if 0x20 <= cp <= 0x3F:
        return cp
    if 0x61 <= cp <= 0x7A:            # lower case shows as upper case
        return cp - 0x60
    return {0x2190: 31, 0x2191: 30, 0xA3: 28, 0x3C0: 94, 0x2588: 160}.get(cp)


def glyph(rom, code):
    pen = TTGlyphPen(None)
    rows = rom[code * 8:code * 8 + 8]
    for r, bits in enumerate(rows):
        x = 0
        while x < 8:
            if bits & (0x80 >> x):
                x0 = x
                while x < 8 and bits & (0x80 >> x):
                    x += 1
                top, bot = (8 - r) * PX, (7 - r) * PX
                pen.moveTo((x0 * PX, bot))
                pen.lineTo((x0 * PX, top))
                pen.lineTo((x * PX, top))
                pen.lineTo((x * PX, bot))
                pen.closePath()
            else:
                x += 1
    return pen.glyph()


def main(src, out):
    rom = open(src, "rb").read()[:2048]
    cmap, glyphs, metrics = {}, {".notdef": TTGlyphPen(None).glyph()}, {".notdef": (UPM, 0)}
    cps = list(range(0x20, 0x7B)) + [0x2190, 0x2191, 0xA3, 0x3C0, 0x2588]
    for cp in cps:
        code = screen_code(cp)
        if code is None:
            continue
        name = f"sc{code:03d}"
        if name not in glyphs:
            glyphs[name] = glyph(rom, code)
            metrics[name] = (UPM, 0)
        cmap[cp] = name
    fb = FontBuilder(UPM, isTTF=True)
    fb.setupGlyphOrder(list(glyphs))
    fb.setupCharacterMap(cmap)
    fb.setupGlyf(glyphs)
    fb.setupHorizontalMetrics(metrics)
    fb.setupHorizontalHeader(ascent=UPM, descent=0)
    fb.setupNameTable({"familyName": "VIC Chargen", "styleName": "Regular"})
    fb.setupOS2(sTypoAscender=UPM, sTypoDescender=0, usWinAscent=UPM, usWinDescent=0)
    fb.setupPost()
    fb.font.flavor = "woff"
    fb.save(out)
    print(f"{out}: {len(glyphs) - 1} glyphs")


if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2])
