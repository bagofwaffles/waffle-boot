#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Check that an image's code has none of two faults of the unpatched GCC.

    codegen_check.py [--pinned] OBJDUMP IMAGE.elf...

The faults, which tools/toolchain/gcc-bfin-codegen.patch removes:

- "Dreg = (Dreg + Dreg) << 1" and "<< 2" saturate on the core, while the C
  code GCC makes them from wraps. The pointer register form wraps and is
  allowed.
- A counted loop that ends in a decrement, "CC = Reg == 0" and a branch
  overwrites CC. A comparison from before it that is read after the branch
  gives the counter's result.

--pinned: code built with -mpinned-codegen (the frozen front): its adds with
shift are counted, not refused; it is still refused for a CC read.

Exit status 1 with each place listed. Python 3, standard library only.
"""
import argparse
import re
import subprocess
import sys

FUNCTION = re.compile(r'^[0-9a-f]+ <(.+)>:$')
INSN = re.compile(r'^\s*([0-9a-f]+):\t[0-9a-f ]+\t(.*)$')
SHIFT_ADD = re.compile(r'\bR[0-7] = \(R[0-7] \+ R[0-7]\) << (0x)?[12]\b')
TARGET = re.compile(r'\bJUMP(?:\.\w+)?\s+0x([0-9a-f]+)', re.I)
COMMENT = re.compile(r'/\*.*?\*/')
# How far a loop's compare stands before its branch, and its decrement before
# the compare, with what the scheduler puts between them.
NEAR = 5


def functions(lines):
    """[(name, [(address, text)])] of objdump -d's lines."""
    out = []
    for line in lines:
        m = FUNCTION.match(line)
        if m:
            out.append((m.group(1), []))
            continue
        m = INSN.match(line)
        if m and out:
            out[-1][1].append((int(m.group(1), 16), COMMENT.sub('', m.group(2)).strip()))
    return out


def cc_use(text):
    """(reads CC, writes CC) of an instruction; one not known reads it."""
    read = write = False
    for part in re.split(r'\|\||;', text):
        part = part.strip()
        if re.search(r'\bROT\b', part):
            read = write = True
        elif re.match(r'(TESTSET|CALL)\b', part):
            write = True
        elif 'ASTAT' in part:
            if re.search(r'=\s*ASTAT\b', part):
                read = True
            else:
                write = True
        elif re.search(r'\bCC\b', part):
            m = re.match(r'CC\s*([|&^]?)=\s*(.*)', part)
            if m is None:
                read = True
            else:
                write = True
                read = read or m.group(1) != '' or re.search(r'\bCC\b', m.group(2)) is not None
    return read, write


def lost_compares(insns):
    """The addresses of the loop ends after which CC is read."""
    n = len(insns)
    at = {a: i for i, (a, _) in enumerate(insns)}
    use = [cc_use(t) for _, t in insns]
    after = []
    for i, (_, t) in enumerate(insns):
        m = TARGET.search(t)
        s = [at[int(m.group(1), 16)]] if m and int(m.group(1), 16) in at else []
        if not re.match(r'(JUMP|RTS|RTI|RTX|RTN|RTE)\b', t) and i + 1 < n:
            s.append(i + 1)
        after.append(s)
    live = [False] * n
    changed = True
    while changed:
        changed = False
        for i in range(n - 1, -1, -1):
            v = use[i][0] or (not use[i][1] and any(live[j] for j in after[i]))
            if v != live[i]:
                live[i] = v
                changed = True
    out = []
    for i, (a, t) in enumerate(insns):
        if not re.match(r'IF !?CC JUMP', t):
            continue
        k = next((k for k in range(i - 1, max(-1, i - 1 - NEAR), -1) if use[k][1]), None)
        m = re.match(r'CC = (\w+) == 0(x0)?\b', insns[k][1]) if k is not None else None
        if m is None:
            continue
        down = re.compile(r'\b%s \+= -(0x)?1\b' % m.group(1))
        if any(down.search(insns[q][1]) for q in range(max(0, k - NEAR), k)) and \
                any(live[j] for j in after[i]):
            out.append(a)
    return out


def findings(lines):
    """([shift adds], [lost compares]), each (address, function)."""
    shifts, lost = [], []
    for name, insns in functions(lines):
        shifts += [(a, name) for a, t in insns if SHIFT_ADD.search(t)]
        lost += [(a, name) for a in lost_compares(insns)]
    return shifts, lost


def main(argv):
    p = argparse.ArgumentParser(description='Check an image for two code generation faults.')
    p.add_argument('--pinned', action='store_true', help='code built with -mpinned-codegen')
    p.add_argument('objdump')
    p.add_argument('elf', nargs='+')
    a = p.parse_args(argv)
    bad = 0
    for elf in a.elf:
        r = subprocess.run([a.objdump, '-d', elf], capture_output=True, text=True)
        if r.returncode != 0:
            sys.stderr.write('codegen_check: %s -d %s failed:\n%s' % (a.objdump, elf, r.stderr))
            return 1
        lines = r.stdout.splitlines()
        if not any(insns for _, insns in functions(lines)):
            sys.stderr.write('codegen_check: %s: no code found\n' % elf)
            return 1
        shifts, lost = findings(lines)
        for what, found in (('an add with shift that saturates', [] if a.pinned else shifts),
                            ("a comparison lost at a loop's end", lost)):
            for at, name in found:
                sys.stderr.write('codegen_check: %s: 0x%08x %s: %s\n' % (elf, at, name, what))
                bad += 1
        print('codegen_check: %s: %d adds with shift, %d lost comparisons'
              % (elf, len(shifts), len(lost)))
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
