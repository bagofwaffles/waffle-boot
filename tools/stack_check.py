#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Hold an image's stack against the deepest chain of direct calls in its code.

    stack_check.py OBJDUMP IMAGE.elf --section .stack

A function's frame is what its instructions push (LINK, [--SP] and SP += -n),
each counted once, so assembly and libgcc count as compiled code does. The
calls and jumps with a fixed target give the chains; functions that call each
other in a circle count once each. What the code cannot show is a call through
a pointer, how often a circle runs, and an interrupt: each starts a chain of
its own on top of the one it is in. The stack therefore has to hold ROUNDS of
the deepest chain.

Exit status 1 when it does not, when a frame is larger than FRAME_LIMIT, or
when a function moves SP in a way that is not counted. Python 3, standard
library only.
"""
import argparse
import bisect
import os
import re
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import codegen_check  # noqa: E402
import elf32  # noqa: E402

ROUNDS = 8
FRAME_LIMIT = 2048
# Assembly that leaves its caller's stack for another one.
SWITCHES = {'_opxy_handover_enter'}

REGS = re.compile(r'\[--SP\] = \((?:R7:(\d))?(?:, )?(?:P5:(\d))?\)')
FIXED = re.compile(r'(?:CALL|JUMP(?:\.\w+)?|IF !?CC JUMP) 0x([0-9a-f]+)')


def pushed(part):
    """The bytes one instruction takes off SP, or None when that is not known."""
    m = re.match(r'LINK 0x([0-9a-f]+)', part)
    if m:
        return 8 + int(m.group(1), 16)          # RETS and FP, then the frame
    m = REGS.match(part)
    if m:
        return 4 * sum(top - int(low) for top, low in zip((8, 6), m.groups()) if low)
    if part.startswith('[--SP] ='):
        return 4
    m = re.match(r'SP \+= (-?)0x([0-9a-f]+)', part)
    if m:
        return int(m.group(2), 16) if m.group(1) else 0
    if re.match(r'SP\.[LH] = ', part):          # a stack of its own
        return 0
    return None if re.match(r'SP\b[^=]*=', part) else 0


class Code:
    """The functions of objdump -d's lines: names, frames, and who calls whom."""
    def __init__(self, lines):
        found = sorted((insns[0][0], name, insns)
                       for name, insns in codegen_check.functions(lines) if insns)
        starts = [a for a, _, _ in found]
        self.names = [name for _, name, _ in found]
        self.frames, self.calls, self.odd = [], [], []
        for i, (_, name, insns) in enumerate(found):
            frame, calls = 0, set()
            for at, text in insns:
                for part in (p.strip() for p in re.split(r'\|\||;', text)):
                    n = pushed(part)
                    if n is None and name not in SWITCHES:
                        self.odd.append((at, name))
                    frame += n or 0
                    m = FIXED.match(part)
                    if m:
                        j = bisect.bisect_right(starts, int(m.group(1), 16)) - 1
                        if j >= 0 and j != i:
                            calls.add(j)
            self.frames.append(frame)
            self.calls.append(calls)

    def circles(self):
        """Each function's group, as a list of members: itself and the functions it
        calls in a circle with. A group comes after every group it calls (Tarjan)."""
        index, low, group, groups, open_ = {}, {}, {}, [], []
        for root in range(len(self.names)):
            if root in index:
                continue
            index[root] = low[root] = len(index)
            open_.append(root)
            work = [(root, iter(self.calls[root]))]
            while work:
                v, rest = work[-1]
                w = next(rest, None)
                if w is None:
                    work.pop()
                    if work:
                        low[work[-1][0]] = min(low[work[-1][0]], low[v])
                    if low[v] == index[v]:
                        at = open_.index(v)
                        for m in open_[at:]:
                            group[m] = len(groups)
                        groups.append(open_[at:])
                        del open_[at:]
                elif w not in index:
                    index[w] = low[w] = len(index)
                    open_.append(w)
                    work.append((w, iter(self.calls[w])))
                elif w not in group:
                    low[v] = min(low[v], index[w])
        return groups, group

    def deepest(self):
        """(bytes, [names]) of the chain of direct calls that takes the most."""
        groups, group = self.circles()
        depth, below = [], []
        for g, members in enumerate(groups):
            called = {group[w] for v in members for w in self.calls[v]} - {g}
            best = max(called, key=lambda c: (depth[c], c), default=None)
            below.append(best)
            depth.append(sum(self.frames[v] for v in members) +
                         (depth[best] if best is not None else 0))
        g = max(range(len(groups)), key=lambda c: depth[c], default=None)
        total, names = (depth[g] if g is not None else 0), []
        while g is not None:
            names.append('+'.join(self.names[v] for v in groups[g]))
            g = below[g]
        return total, names


def failures(code, stack):
    """[what is wrong] for a stack of that many bytes."""
    bad = ['0x%08x %s: SP moves in a way that is not counted' % o for o in code.odd]
    bad += ['%s: a frame of %d bytes, over %d' % (name, n, FRAME_LIMIT)
            for name, n in zip(code.names, code.frames) if n > FRAME_LIMIT]
    total, names = code.deepest()
    if ROUNDS * total > stack:
        bad.append('%d times the deepest chain of calls, %d bytes, is over the stack\'s %d: %s'
                   % (ROUNDS, total, stack, ' > '.join(names)))
    return bad


def main(argv):
    p = argparse.ArgumentParser(description='Hold a stack against the code\'s deepest chain of calls.')
    p.add_argument('objdump')
    p.add_argument('elf')
    p.add_argument('--section', required=True, help='the section that is the stack')
    a = p.parse_args(argv)
    r = subprocess.run([a.objdump, '-d', a.elf], capture_output=True, text=True)
    if r.returncode != 0:
        sys.stderr.write('stack_check: %s -d %s failed:\n%s' % (a.objdump, a.elf, r.stderr))
        return 1
    section = elf32.read(a.elf).section(a.section)
    if section is None or section.size == 0:
        sys.stderr.write('stack_check: %s: no section %s\n' % (a.elf, a.section))
        return 1
    code = Code(r.stdout.splitlines())
    if not code.names:
        sys.stderr.write('stack_check: %s: no code found\n' % a.elf)
        return 1
    bad = failures(code, section.size)
    for line in bad:
        sys.stderr.write('stack_check: %s: %s\n' % (a.elf, line))
    if bad:
        return 1
    total, names = code.deepest()
    print('stack_check: %s: %d functions, the deepest chain of direct calls %d bytes (%s ... %s), '
          '%d times that within %d'
          % (a.elf, len(code.names), total, names[0], names[-1], ROUNDS, section.size))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
