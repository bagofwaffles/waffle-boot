#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Rasterizes a TrueType face at one pixel size into the plain-text glyph file that tools/gray2c.py reads.

    python3 -I -B tools/ttf2gray.py FONT.ttf SIZE NAME OUT.txt

FONT.ttf is read through Pillow (FreeType) alone, with its default hinting and Pillow's basic layout (no
kerning, no shaping). SIZE is the em size in pixels; NAME names the face in the file's header (for example
"Inter 4.1 Medium"). Needs Pillow; run it by hand after changing a face or a size, then tools/gray2c.py
--write.

The file holds the glyphs 0x20..0x7E. Each starts with a line

    glyph <code> <advance> <width> <height> <x> <y>

the advance in whole pixels, the box of the glyph's ink, x its left edge from the pen and y its top row
from the baseline (negative above it), then <height> rows of <width> hex digits, each a pixel's coverage
from 0 (clear) to f (full). A glyph with no ink has an empty box. Before the glyphs, "line <ascent>
<descent>" gives the face's hinted ascent and descent in pixels, its line box. Lines starting with # are
comments."""
import sys

FIRST, LAST = 0x20, 0x7E


def rasterize(path, size):
    """(ascent, descent), [(code, advance, width, height, x, y, rows)] for FIRST..LAST; rows as lists of
    0..15."""
    from PIL import Image, ImageDraw, ImageFont

    font = ImageFont.truetype(path, size, layout_engine=ImageFont.Layout.BASIC)
    ascent, descent = font.getmetrics()
    pad = 4 * size
    out = []
    for code in range(FIRST, LAST + 1):
        ch = chr(code)
        adv = font.getlength(ch)
        if adv != int(adv):
            sys.exit('ttf2gray: %r advances %s pixels, not a whole number' % (ch, adv))
        im = Image.new('L', (3 * pad, 3 * pad), 0)
        ImageDraw.Draw(im).text((pad, 2 * pad), ch, font=font, fill=255, anchor='ls')
        box = im.getbbox()
        rows = []
        if box is None:
            w = h = x = y = 0
        else:
            x0, y0, x1, y1 = box
            w, h, x, y = x1 - x0, y1 - y0, x0 - pad, y0 - 2 * pad
            px = im.load()
            rows = [[(px[i, j] * 15 + 127) // 255 for i in range(x0, x1)] for j in range(y0, y1)]
            # Coverage below half a step is dropped; trim the rows and columns it leaves empty.
            while rows and not any(rows[0]):
                rows.pop(0)
                y += 1
            while rows and not any(rows[-1]):
                rows.pop()
            while rows and not any(r[0] for r in rows):
                rows = [r[1:] for r in rows]
                x += 1
            while rows and not any(r[-1] for r in rows):
                rows = [r[:-1] for r in rows]
            h = len(rows)
            w = len(rows[0]) if rows else 0
            if not rows:
                x = y = 0
        out.append((code, int(adv), w, h, x, y, rows))
    return (ascent, descent), out


def text(name, size, raster):
    from PIL import __version__ as pil_version
    from PIL import features

    (ascent, descent), glyphs = raster
    lines = ['# SPDX-License-Identifier: OFL-1.1',
             '# %s at %d px: 4-bit coverage of 0x%02X..0x%02X (LICENSE.txt).' % (name, size, FIRST, LAST),
             '# Written by tools/ttf2gray.py with Pillow %s and FreeType %s: default hinting, basic layout.'
             % (pil_version, features.version('freetype2')),
             '# glyph <code> <advance> <width> <height> <x> <y>, then <height> rows of <width> hex digits.',
             'size %d' % size, 'line %d %d' % (ascent, descent)]
    for code, adv, w, h, x, y, rows in glyphs:
        lines.append('glyph 0x%02X %d %d %d %d %d' % (code, adv, w, h, x, y))
        lines.extend(''.join('%x' % v for v in r) for r in rows)
    return '\n'.join(lines) + '\n'


def main(argv):
    if len(argv) != 5:
        print(__doc__, file=sys.stderr)
        return 2
    path, size, name, out = argv[1], int(argv[2]), argv[3], argv[4]
    data = text(name, size, rasterize(path, size))
    with open(out, 'w', encoding='ascii', newline='\n') as f:
        f.write(data)
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv))
