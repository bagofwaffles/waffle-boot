#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Writes src/core/display/font_inter.c, the smooth faces of the boot menu (waffle/ui/fonts.h), from the
glyph files under src/third_party/inter/ that tools/ttf2gray.py wrote, and Inter's copyright notice and license
(src/third_party/inter/LICENSE.txt) as its lines, which every copy of the image carries.

    python3 -I -B tools/gray2c.py                    # check src/core/display/font_inter.c is current
    python3 -I -B tools/gray2c.py --write            # rewrite it
    python3 -I -B tools/gray2c.py --front [--write]  # the same for the front's copy, src/front/display/font.c

Run from anywhere. Standard library only. Each face keeps 0x20..0x7E: per glyph its advance and the tight box
of its ink, and the box's pixels, two to a byte (the left one in the high nibble), row by row, each glyph
starting on a byte. A face's line box is its hinted ascent and descent (the file's line): base is the baseline's
row from the box's top, height its rows; cap is the height of H. A few glyphs reach past it, such as |."""
import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = os.path.join(ROOT, 'src', 'third_party', 'inter')
OUT = os.path.join(ROOT, 'src', 'core', 'display', 'font_inter.c')
FRONT_OUT = os.path.join(ROOT, 'src', 'front', 'display', 'font.c')
FIRST, LAST = 0x20, 0x7E
# (C name, glyph file, what it is): the Normal text size's faces in enum ui_face's order, then the Small
# size's, then the Large size's that Normal does not have (its bold body is Normal's title, its bold small
# Normal's bold body: src/core/ui/gfx.c's table).
FACES = [
    ('ui_inter_body', 'inter-medium-16.txt', 'Inter Medium 16 px'),
    ('ui_inter_body_bold', 'inter-bold-16.txt', 'Inter Bold 16 px'),
    ('ui_inter_small', 'inter-regular-14.txt', 'Inter Regular 14 px'),
    ('ui_inter_small_bold', 'inter-bold-14.txt', 'Inter Bold 14 px'),
    ('ui_inter_title', 'inter-bold-18.txt', 'Inter Bold 18 px'),
    ('ui_inter_s_body', 'inter-medium-15.txt', 'Inter Medium 15 px'),
    ('ui_inter_s_body_bold', 'inter-bold-15.txt', 'Inter Bold 15 px'),
    ('ui_inter_s_small', 'inter-regular-13.txt', 'Inter Regular 13 px'),
    ('ui_inter_s_small_bold', 'inter-bold-13.txt', 'Inter Bold 13 px'),
    ('ui_inter_s_title', 'inter-bold-17.txt', 'Inter Bold 17 px'),
    ('ui_inter_l_body', 'inter-medium-18.txt', 'Inter Medium 18 px'),
    ('ui_inter_l_small', 'inter-regular-16.txt', 'Inter Regular 16 px'),
    ('ui_inter_l_title', 'inter-bold-20.txt', 'Inter Bold 20 px'),
]
# The front's own copies of the Large size's body and bold small (src/front/display/font.h).
FRONT_FACES = [
    ('fr_font_body', 'inter-medium-18.txt', 'Inter Medium 18 px'),
    ('fr_font_small', 'inter-bold-16.txt', 'Inter Bold 16 px'),
]


def fail(path, n, why):
    sys.exit('gray2c: %s:%d: %s' % (os.path.relpath(path, ROOT), n, why))


def read(path):
    """(ascent, descent), {code: (advance, width, height, x, y, [rows of 0..15])} from a glyph file."""
    with open(path, encoding='ascii') as f:
        lines = f.read().splitlines()
    out = {}
    line = None
    i = 0
    while i < len(lines):
        p = lines[i].split()
        i += 1
        if not p or p[0].startswith('#') or p[0] == 'size':
            continue
        if p[0] == 'line' and len(p) == 3:
            line = (int(p[1]), int(p[2]))
            continue
        if p[0] != 'glyph' or len(p) != 7:
            fail(path, i, 'not a glyph line')
        code = int(p[1], 16)
        adv, w, h, x, y = (int(v) for v in p[2:])
        rows = []
        for _ in range(h):
            if i >= len(lines) or len(lines[i]) != w:
                fail(path, i + 1, 'a row of %d hex digits expected' % w)
            rows.append([int(c, 16) for c in lines[i]])
            i += 1
        if not (FIRST <= code <= LAST) or code in out:
            fail(path, i, 'glyph 0x%02X out of range or repeated' % code)
        if not (0 <= adv < 256 and 0 <= w < 64 and 0 <= h < 256 and -128 <= x < 128 and -128 <= y < 128):
            fail(path, i, 'glyph 0x%02X does not fit its fields' % code)
        out[code] = (adv, w, h, x, y, rows)
    missing = [c for c in range(FIRST, LAST + 1) if c not in out]
    if missing:
        sys.exit('gray2c: %s has no glyph for %s' % (path, ', '.join('0x%02X' % c for c in missing)))
    if line is None or not (0 < line[0] < 64 and 0 <= line[1] < 64):
        sys.exit('gray2c: %s has no line' % path)
    return line, out


def name(c):
    ch = chr(c)
    if ch == '\\':
        return 'backslash'
    return "'%s'" % ch


def face(cname, fname, what, pre='ui', font='ui_gray_font'):
    (base, descent), g = read(os.path.join(SRC, fname))
    height = base + descent
    cap = -g[ord('H')][4]
    bits, table = [], []
    for c in range(FIRST, LAST + 1):
        adv, w, h, x, y, rows = g[c]
        nib = [v for r in rows for v in r]
        if len(nib) % 2:
            nib.append(0)
        table.append('\t{ %4d, %2d, %2d, %2d, %2d, %3d },\t/* %s */' % (len(bits), adv, w, h, x, y, name(c)))
        bits.extend(nib[k] << 4 | nib[k + 1] for k in range(0, len(nib), 2))
    if len(bits) > 0xFFFF:
        sys.exit('gray2c: %s needs more than 64 KiB' % fname)
    out = ['', '/* %s (src/third_party/inter/%s) */' % (what, fname),
           'static const uint8_t %s_bits[%d] = {' % (cname, len(bits))]
    for k in range(0, len(bits), 16):
        out.append('\t' + ' '.join('0x%02X,' % b for b in bits[k:k + 16]))
    out += ['};', '',
            'static const struct %s_glyph %s_glyphs[%s_GLYPH_COUNT] = {' % (pre, cname, pre.upper()),
            '\t/* bits, advance, width, height, x, y */']
    out += table
    out += ['};', '',
            'const struct %s %s = {' % (font, cname),
            '\t%s_glyphs, %s_bits, %d, %d, %d' % (cname, cname, height, base, cap),
            '};']
    return out


def c_string(s):
    """s as a C string literal."""
    return '"' + s.replace('\\', '\\\\').replace('"', '\\"') + '"'


def license_lines():
    """The license's lines (C strings), and a NULL at the end."""
    with open(os.path.join(SRC, 'LICENSE.txt'), encoding='ascii') as f:
        lines = f.read().splitlines()
    return (['', '/* Inter\'s copyright notice and license, a line each. */',
             'const char *const ui_inter_license[] = {'] +
            ['\t%s,' % c_string(x) for x in lines] + ['\tNULL', '};'])


def source():
    out = ['/* SPDX-License-Identifier: OFL-1.1 */',
           '/*',
           ' * The boot menu\'s smooth faces: Inter 4.1, Copyright (c) 2016 The Inter Project',
           ' * Authors, SIL Open Font License 1.1 (src/third_party/inter/LICENSE.txt).',
           ' * Generated by tools/gray2c.py from the glyph files of src/third_party/inter/;',
           ' * do not edit. Coverage is 4-bit, two pixels a byte, the left one high.',
           ' */',
           '#include "waffle/ui/fonts.h"',
           '',
           '#include <stddef.h>']
    for f in FACES:
        out += face(*f)
    out += license_lines()
    return '\n'.join(out) + '\n'


def front_source():
    """The front's own copies. The license is in the image that carries them (source())."""
    out = ['/* SPDX-License-Identifier: OFL-1.1 */',
           '/*',
           ' * The front\'s smooth faces: Inter 4.1, Copyright (c) 2016 The Inter Project',
           ' * Authors, SIL Open Font License 1.1 (src/third_party/inter/LICENSE.txt).',
           ' * Generated by tools/gray2c.py --front from the glyph files of',
           ' * src/third_party/inter/; do not edit. The same tables as the boot menu\'s',
           ' * (src/core/display/font_inter.c).',
           ' */',
           '#include "front/display/font.h"']
    for f in FRONT_FACES:
        out += face(*f, 'fr', 'fr_font')
    return '\n'.join(out) + '\n'


def main(argv):
    front = '--front' in argv
    argv = [a for a in argv if a != '--front']
    path = FRONT_OUT if front else OUT
    text = front_source() if front else source()
    if argv == ['--write']:
        with open(path, 'w', encoding='ascii', newline='\n') as f:
            f.write(text)
        return 0
    if argv:
        print(__doc__, file=sys.stderr)
        return 2
    try:
        with open(path, encoding='ascii') as f:
            same = f.read() == text
    except OSError:
        same = False
    if not same:
        print('gray2c: %s is stale; run tools/gray2c.py%s --write' %
              (os.path.relpath(path, ROOT), ' --front' if front else ''), file=sys.stderr)
        return 1
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
