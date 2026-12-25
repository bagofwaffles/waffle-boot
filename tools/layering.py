#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""The layering of src/, checked on its includes and declarations.

    layering.py [TOP]

Three layers and the test OS, by where a file lives:

  core    src/core/ and the headers in src/include/waffle/'s topic
          folders (all but board/, drivers/ and testos/):
          hardware-independent, behind ops structs
  board   src/board/ and src/include/waffle/board/;
          src/include/waffle/testos.h, which declares the board's test-OS
          hooks; and the test OS's headers in src/include/waffle/testos/,
          which a driver may not include either
  driver  src/drivers/ and src/include/waffle/drivers/
  testos  src/testos/: the test OS's own code (wiki/Test-OS.md)

and the neutral headers of NEUTRAL, which every layer may include and
which include no header of the three layers or of the test OS.

The core includes no board, driver or test OS file, and a driver includes no
core or board header. The board and the test OS may include anything. An
include is resolved as the compiler does, against the including file's
directory (quoted only), then src/include, then src; one that resolves to
none of them (a system or vendored header) is not checked. src/front/ has its own check (tools/front_image.py
boundary), src/stub/ is linked alone (src/stub/stub.ld), and src/glue/ and src/third_party/ are
not checked.

A core or driver source declares no function or object of another file
itself, since that would cross a layer with no include to show it: DECLARED
lists the names that no header gives.

ALLOWED lists the crossings that remain, each with its reason; one that no
longer occurs fails too, as does a name of DECLARED, so that the lists only
shrink. Exit status 1 on a failure.

Python 3, standard library only.
"""
import os
import re
import sys

TOP = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
INCLUDE = re.compile(r'^[ \t]*#[ \t]*include[ \t]*([<"])([^>"\n]*)[>"]', re.M)
SUFFIXES = ('.c', '.h', '.S', '.inc')
COMMENT = re.compile(r'/\*.*?\*/|//[^\n]*|"(?:\\.|[^"\\\n])*"', re.S)
# A prototype at the start of a line, and an extern at any indentation.
PROTOTYPE = re.compile(r'^(?!static\b|typedef\b|return\b|extern\b|else\b)[A-Za-z_][\w \t*]*?\b(\w+)[ \t]*'
                       r'\([^;{}()]*(?:\([^;{}()]*\)[^;{}()]*)*\)[^;{}]*;', re.M)
EXTERN = re.compile(r'^[ \t]*extern\b([^;]*);', re.M)

# (including file, included file), both from the top.
ALLOWED = {
    # The TinyUSB class adapter's state holds the USB driver's struct.
    ('src/include/waffle/usb/device.h', 'src/include/waffle/drivers/bf70x/usb.h'),
    # The panel driver's adapter fills the core's S-13c bus struct.
    ('src/include/waffle/drivers/bf70x/display.h', 'src/include/waffle/display/panel.h'),
    # The test OS's hooks, until the test OS leaves the core.
    ('src/drivers/bf70x/spi.c', 'src/include/waffle/testos.h'),
    ('src/include/waffle/boot/flow.h', 'src/include/waffle/testos.h'),
    ('src/include/waffle/bridge/slave.h', 'src/include/waffle/testos.h'),
    ('src/core/psoc/psoc.c', 'src/include/waffle/testos.h'),
    ('src/core/bridge/records.c', 'src/include/waffle/testos.h'),
    ('src/core/bridge/master.c', 'src/include/waffle/testos.h'),
    ('src/core/display/panel.c', 'src/include/waffle/testos.h'),
}

# (declaring source, name): declarations with no header to take them from.
DECLARED = {
    # yaffs2's own, which its headers leave out.
    ('src/core/fs/checkpoint.c', 'yaffs_remove_device'),
    ('src/core/fs/yaffs.c', 'yaffs_remove_device'),
    # The linker script's.
    ('src/drivers/bf70x/start_bf703.c', 'wb_bss_start'),
    ('src/drivers/bf70x/start_bf703.c', 'wb_bss_end'),
    ('src/drivers/bf70x/start_bf703.c', 'wb_l1_bss_start'),
    ('src/drivers/bf70x/start_bf703.c', 'wb_l1_bss_end'),
}

# Headers for every layer: the shared byte and string helpers, and the
# 64-bit division without the compiler's.
NEUTRAL = ('src/include/waffle/util/bytes.h', 'src/include/waffle/util/div64.h')

# What each layer may not include.
FORBIDDEN = {'core': ('board', 'driver', 'testos'), 'driver': ('core', 'board'),
             'neutral': ('core', 'board', 'driver', 'testos')}


def layer(rel):
    """The layer of a path from the top, or None outside the layers."""
    d, name = os.path.split(rel)
    if rel in NEUTRAL:
        return 'neutral'
    if rel == 'src/include/waffle/testos.h':
        return 'board'
    if within(d, 'src/board', 'src/include/waffle/board', 'src/include/waffle/testos'):
        return 'board'
    if within(d, 'src/drivers', 'src/include/waffle/drivers'):
        return 'driver'
    if within(d, 'src/testos'):
        return 'testos'
    if within(d, 'src/core', 'src/include/waffle'):
        return 'core'
    return None


def within(d, *roots):
    """Whether directory d is one of roots or below one."""
    return any(d == r or d.startswith(r + '/') for r in roots)


def resolve(inc, path, quoted, top):
    """The file an include names, from the top, or None outside the tree."""
    bases = ([os.path.dirname(path)] if quoted else []) + [os.path.join(top, 'src', 'include'),
                                                           os.path.join(top, 'src')]
    for b in bases:
        cand = os.path.normpath(os.path.join(b, inc))
        if os.path.isfile(cand):
            return os.path.relpath(cand, top).replace(os.sep, '/')
    return None


def crossings(top=TOP):
    """[(file, included file, file's layer, included layer)] across layers."""
    out = []
    for root, dirs, files in os.walk(os.path.join(top, 'src')):
        dirs.sort()
        for name in sorted(files):
            if not name.endswith(SUFFIXES):
                continue
            path = os.path.join(root, name)
            rel = os.path.relpath(path, top).replace(os.sep, '/')
            mine = layer(rel)
            if mine not in FORBIDDEN:
                continue
            with open(path, errors='replace') as f:
                text = f.read()
            for m in INCLUDE.finditer(text):
                hit = resolve(m.group(2), path, m.group(1) == '"', top)
                theirs = layer(hit) if hit else None
                if theirs in FORBIDDEN[mine]:
                    out.append((rel, hit, mine, theirs))
    return out


def declarations(top=TOP):
    """[(source, name)] a core or driver source declares and does not define."""
    out = []
    for root, dirs, files in os.walk(os.path.join(top, 'src')):
        dirs.sort()
        for name in sorted(files):
            path = os.path.join(root, name)
            rel = os.path.relpath(path, top).replace(os.sep, '/')
            if not name.endswith('.c') or layer(rel) not in ('core', 'driver'):
                continue
            with open(path, errors='replace') as f:
                text = COMMENT.sub(' ', f.read())
            names = [m.group(1) for m in PROTOTYPE.finditer(text)]
            for m in EXTERN.finditer(text):
                names += [re.findall(r'\w+', re.split(r'[\[(]', d)[0])[-1]
                          for d in re.sub(r'\([^()]*\)', '()', m.group(1)).split(',')]
            out += [(rel, n) for n in names
                    if not re.search(r'^\w[\w \t*]*\b%s[ \t]*\([^;{}]*\)\s*\{' % n, text, re.M)]
    return out


def failures(top=TOP, allowed=None, declared=None):
    allowed = ALLOWED if allowed is None else allowed
    declared = DECLARED if declared is None else declared
    found = crossings(top)
    bad = ['%s (%s) includes %s (%s)' % (f, fl, i, il)
           for f, i, fl, il in found if (f, i) not in allowed]
    seen = set(c[:2] for c in found)
    bad += ['%s no longer includes %s: remove it from ALLOWED' % a
            for a in sorted(allowed) if a not in seen]
    own = set(declarations(top))
    bad += ['%s declares %s itself: include its header' % d for d in sorted(own - set(declared))]
    bad += ['%s no longer declares %s: remove it from DECLARED' % d for d in sorted(set(declared) - own)]
    return bad


def main(argv):
    top = argv[0] if argv else TOP
    bad = failures(top)
    if bad:
        sys.stderr.write('layering: a layer is crossed:\n  ' + '\n  '.join(bad) + '\n')
        return 1
    print('layering ok (%d allowed, %d declared)' % (len(ALLOWED), len(DECLARED)))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
