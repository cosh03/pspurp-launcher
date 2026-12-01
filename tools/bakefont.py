#!/usr/bin/env python3
"""Bakes the launcher's bitmap font atlas (8-bit alpha) + anti-aliased discs into src/font_data.h.

Usage: bakefont.py out.h FONT.ttf:SIZE[:NAME[:ascii]] [...]

Pixel theme (see ~/psp-easyrpg/pspurp-theme): every glyph is thresholded to 1-bit (no anti-aliasing), so
pixel fonts stay crisp at their design size. ":ascii" bakes only U+0020-U+007E for that face (wordmark).
The button icons are drawn as 1-bit pixel art with the LAST face's font for the START label.
Current build (tools/bakefont.sh):
  T=~/psp-easyrpg/pspurp-theme/fonts
  bakefont.py src/font_data.h $T/PixelOperator-Bold.ttf:16:L $T/PixelOperator.ttf:16:M $T/PixelOperator.ttf:16:S \
      $T/PixelOperator-Bold.ttf:32:T $T/PressStart2P-Regular.ttf:8:D $T/PressStart2P-Regular.ttf:16:W:ascii \
      $T/PixelOperator8.ttf:8:I

Each face covers Latin-1 (32..255) plus a few extras (dashes, quotes, ellipsis, bullet, arrows).
Discs (radius 2..16) are used for rounded rectangles. Runs on the PC (Pillow), never on the PSP.
"""
import sys
from PIL import Image, ImageDraw, ImageFont

EXTRAS = [0x2013, 0x2014, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2026, 0x2039, 0x203A]
CODEPOINTS = list(range(32, 256)) + EXTRAS
DISCS = list(range(2, 17))
ATLAS_W = 512


def make_icons(fontpath):
    """PSP button glyphs as 1-bit pixel art (13x13): cross, triangle, circle, square, and a START
    plate (34x11) with the label in the pixel font."""
    P = [
        ['1.........1', '11.......11', '.11.....11.', '..11...11..', '...11.11...', '....111....',
         '...11.11...', '..11...11..', '.11.....11.', '11.......11', '1.........1'],
        ['.....1.....', '....111....', '....1.1....', '...11.11...', '...1...1...', '..11...11..',
         '..1.....1..', '.11.....11.', '.1.......1.', '11111111111', '11111111111'],
        ['...11111...', '..1111111..', '.11.....11.', '11.......11', '11.......11', '11.......11',
         '11.......11', '11.......11', '.11.....11.', '..1111111..', '...11111...'],
        ['11111111111', '11111111111', '11.......11', '11.......11', '11.......11', '11.......11',
         '11.......11', '11.......11', '11.......11', '11111111111', '11111111111'],
    ]
    out = []
    for rows in P:
        im = Image.new('L', (13, 13), 0)
        for y, r in enumerate(rows):
            for x, c in enumerate(r):
                if c == '1':
                    im.putpixel((x + 1, y + 1), 255)
        out.append(im)
    im = Image.new('L', (34, 11), 0)
    d = ImageDraw.Draw(im)
    d.rectangle((1, 0, 32, 0), fill=255); d.rectangle((1, 10, 32, 10), fill=255)
    d.rectangle((0, 1, 0, 9), fill=255); d.rectangle((33, 1, 33, 9), fill=255)
    f = ImageFont.truetype(fontpath, 8, layout_engine=ImageFont.Layout.BASIC)
    d.fontmode = '1'
    tw = f.getlength('START')
    d.text(((34 - tw) // 2, 9), 'START', font=f, fill=255, anchor='ls')
    out.append(im)
    return out


def main():
    out = sys.argv[1]
    specs = sys.argv[2:]
    faces = []
    for spec in specs:
        parts = spec.split(':')
        path, size = parts[0], int(parts[1])
        name = parts[2] if len(parts) > 2 else f'F{size}'
        ascii_only = len(parts) > 3 and parts[3] == 'ascii'
        font = ImageFont.truetype(path, size, layout_engine=ImageFont.Layout.BASIC)
        asc, desc = font.getmetrics()
        glyphs = []
        for cp in CODEPOINTS:
            ch = chr(cp)
            adv = font.getlength(ch)
            box = font.getbbox(ch, anchor='ls')  # relative to baseline
            if ascii_only and cp > 126:
                glyphs.append((cp, None, 0, 0, 0))
                continue
            if box[2] <= box[0] or box[3] <= box[1] or cp == 32 or 127 <= cp < 160:
                glyphs.append((cp, None, 0, 0, adv))
                continue
            w, h = box[2] - box[0], box[3] - box[1]
            img = Image.new('L', (w, h), 0)
            dr = ImageDraw.Draw(img)
            dr.fontmode = '1'   # 1-bit: pixel fonts at their design size, no anti-aliasing
            dr.text((-box[0], -box[1]), ch, font=font, fill=255, anchor='ls')
            glyphs.append((cp, img, box[0], box[1], adv))
        faces.append(dict(name=name, size=size, asc=asc, desc=desc, glyphs=glyphs))

    # shelf packing
    items = []
    for fi, f in enumerate(faces):
        for gi, g in enumerate(f['glyphs']):
            if g[1] is not None:
                items.append(('g', fi, gi, g[1]))
    discs = []
    for r in DISCS:
        s = 2 * r
        big = Image.new('L', (s * 8, s * 8), 0)
        ImageDraw.Draw(big).ellipse((0, 0, s * 8 - 1, s * 8 - 1), fill=255)
        discs.append(big.resize((s, s), Image.LANCZOS))
        items.append(('d', 0, len(discs) - 1, discs[-1]))
    icons = make_icons(specs[-1].split(':')[0])
    for i, im in enumerate(icons):
        items.append(('i', 0, i, im))
    items.sort(key=lambda it: -it[3].size[1])
    x = y = shelf = 0
    pos = {}
    for it in items:
        w, h = it[3].size
        if x + w + 1 > ATLAS_W:
            x, y, shelf = 0, y + shelf + 1, 0
        pos[(it[0], it[1], it[2])] = (x, y)
        x += w + 1
        shelf = max(shelf, h)
    height = y + shelf + 1
    th = 1
    while th < height:
        th *= 2
    if th > 512:
        sys.exit(f'atlas too tall: {height}')
    atlas = Image.new('L', (ATLAS_W, th), 0)
    for it in items:
        atlas.paste(it[3], pos[(it[0], it[1], it[2])])

    o = []
    o.append('/* generated by tools/bakefont.py - do not edit */')
    o.append('#ifndef PSPURP_FONT_DATA_H\n#define PSPURP_FONT_DATA_H')
    o.append(f'#define FONT_ATLAS_W {ATLAS_W}\n#define FONT_ATLAS_H {th}\n#define FONT_GLYPHS {len(CODEPOINTS)}')
    o.append(f'#define FONT_FACES {len(faces)}')
    for i, f in enumerate(faces):
        o.append(f'#define FACE_{f["name"]} {i}')
    o.append('typedef struct { unsigned short x, y; unsigned char w, h; signed char ox, oy; unsigned short adv8; } FontGlyph;')
    o.append('typedef struct { int size, ascent, descent; FontGlyph g[FONT_GLYPHS]; } FontFace;')
    o.append('typedef struct { unsigned short x, y, d; } FontDisc;')
    o.append('static const unsigned short font_extras[] = {' + ','.join(str(c) for c in EXTRAS) + '};')
    o.append(f'#define FONT_EXTRAS {len(EXTRAS)}')
    o.append('static const FontFace font_faces[FONT_FACES] = {')
    for fi, f in enumerate(faces):
        gl = []
        for gi, g in enumerate(f['glyphs']):
            adv8 = int(round(g[4] * 8))
            if g[1] is None:
                gl.append(f'{{0,0,0,0,0,0,{adv8}}}')
            else:
                px, py = pos[('g', fi, gi)]
                gl.append(f'{{{px},{py},{g[1].size[0]},{g[1].size[1]},{g[2]},{g[3]},{adv8}}}')
        o.append(f' {{{f["size"]},{f["asc"]},{f["desc"]},{{')
        for k in range(0, len(gl), 8):
            o.append('  ' + ','.join(gl[k:k + 8]) + ',')
        o.append(' }},')
    o.append('};')
    o.append(f'#define FONT_DISCS {len(DISCS)}\n#define FONT_DISC_MIN {DISCS[0]}')
    o.append('static const FontDisc font_discs[FONT_DISCS] = {' +
             ','.join(f'{{{pos[("d", 0, i)][0]},{pos[("d", 0, i)][1]},{2 * r}}}' for i, r in enumerate(DISCS)) + '};')
    o.append('typedef struct { unsigned short x, y, w, h; } FontIcon;')
    o.append('enum { ICON_CROSS, ICON_TRIANGLE, ICON_CIRCLE, ICON_SQUARE, ICON_START, ICON_COUNT };')
    o.append('static const FontIcon font_icons[ICON_COUNT] = {' +
             ','.join(f'{{{pos[("i", 0, i)][0]},{pos[("i", 0, i)][1]},{im.size[0]},{im.size[1]}}}' for i, im in enumerate(icons)) + '};')
    data = atlas.tobytes()
    o.append(f'static const unsigned char font_atlas[{len(data)}] __attribute__((aligned(16))) = {{')
    for k in range(0, len(data), 32):
        o.append(','.join(str(b) for b in data[k:k + 32]) + ',')
    o.append('};\n#endif')
    open(out, 'w').write('\n'.join(o) + '\n')
    print(f'{out}: {len(faces)} faces, atlas {ATLAS_W}x{th} ({height} used)')


if __name__ == '__main__':
    main()
