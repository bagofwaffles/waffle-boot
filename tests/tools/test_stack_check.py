#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Host tests of tools/stack_check.py on objdump listings written here, and
of its exit status through a stand-in objdump. Python 3, standard library only.

    test_stack_check.py
"""
import contextlib
import io
import os
import stat
import struct
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(HERE)), 'tools'))
import stack_check  # noqa: E402


def listing(**functions):
    """objdump -d's lines of functions 0x100 apart from 0x1000, in the order
    given; '@name' in an instruction is that function's address."""
    at = {name: 0x1000 + 0x100 * i for i, name in enumerate(functions)}
    out = []
    for name, insns in functions.items():
        out.append('%08x <_%s>:' % (at[name], name))
        for i, text in enumerate(insns):
            if '@' in text:
                for other, a in at.items():
                    text = text.replace('@' + other, '0x%x <_%s>' % (a, other))
            out.append('    %x:\t00 00       \t%s;' % (at[name] + 2 * i, text))
    return out


def deepest(**functions):
    return stack_check.Code(listing(**functions)).deepest()


class Frames(unittest.TestCase):
    def test_pushed(self):
        for text, n in (('LINK 0x0', 8), ('LINK 0x10', 24), ('[--SP] = (R7:4, P5:3)', 28),
                        ('[--SP] = (R7:7)', 4), ('[--SP] = (P5:4)', 8), ('[--SP] = RETS', 4),
                        ('SP += -0xc', 12), ('SP += 0xc', 0), ('SP.L = 0x7a40', 0), ('UNLINK', 0),
                        ('(R7:4, P5:3) = [SP++]', 0), ('R0 = [SP + 0x8]', 0), ('[SP + 0x8] = R0', 0)):
            self.assertEqual(stack_check.pushed(text), n, text)

    def test_not_counted(self):
        for text in ('SP = P1', 'SP = R1', 'SP -= P1', 'SP = SP + P1', 'SP += P1'):
            code = stack_check.Code(listing(f=[text, 'RTS']))
            self.assertEqual(code.odd, [(0x1000, '_f')], text)
            self.assertIn('not counted', stack_check.failures(code, 1 << 20)[0])

    def test_the_switch_of_stacks(self):
        self.assertEqual(stack_check.Code(listing(opxy_handover_enter=['SP = R1'])).odd, [])

    def test_two_in_one_instruction(self):
        self.assertEqual(deepest(f=['[--SP] = R0 || R1 = [P0]', '[--SP] = R1'])[0], 8)


class Chains(unittest.TestCase):
    def test_longest_of_two(self):
        self.assertEqual(deepest(a=['LINK 0x0', 'CALL @b', 'CALL @c'], b=['LINK 0x8'],
                                 c=['LINK 0x4', 'CALL @d'], d=['LINK 0x10']),
                         (8 + 12 + 24, ['_a', '_c', '_d']))

    def test_tail_calls(self):
        for jump in ('JUMP.L @b', 'JUMP.S @b', 'IF CC JUMP @b', 'IF !CC JUMP @b (BP)'):
            self.assertEqual(deepest(a=['LINK 0x0', jump], b=['LINK 0x0'])[0], 16, jump)

    def test_a_branch_inside_is_no_call(self):
        self.assertEqual(deepest(a=['LINK 0x0', 'JUMP.S 0x1000 <_a>']), (8, ['_a']))

    def test_a_circle_counts_once(self):
        total, names = deepest(a=['LINK 0x0', 'CALL @b'], b=['LINK 0x8', 'CALL @c'],
                               c=['LINK 0x10', 'CALL @b', 'CALL @d'], d=['LINK 0x0'])
        self.assertEqual(total, 8 + 16 + 24 + 8)
        self.assertEqual([set(n.split('+')) for n in names], [{'_a'}, {'_b', '_c'}, {'_d'}])

    def test_a_long_chain(self):
        n = 3000
        functions = {'f%d' % i: ['LINK 0x0', 'CALL 0x%x' % (0x1000 + 0x100 * (i + 1))] for i in range(n)}
        functions['f%d' % n] = ['RTS']
        self.assertEqual(deepest(**functions)[0], 8 * n)


class Limits(unittest.TestCase):
    def test_the_stack(self):
        code = stack_check.Code(listing(a=['LINK 0x18', 'CALL @b'], b=['LINK 0x18']))
        self.assertEqual(stack_check.failures(code, 64 * stack_check.ROUNDS), [])
        bad = stack_check.failures(code, 64 * stack_check.ROUNDS - 1)
        self.assertEqual(len(bad), 1)
        self.assertIn('_a > _b', bad[0])

    def test_a_frame(self):
        self.assertEqual(stack_check.failures(stack_check.Code(listing(a=['LINK 0x7f8'])), 1 << 20), [])
        self.assertIn('_a: a frame of 2052 bytes', stack_check.failures(
            stack_check.Code(listing(a=['LINK 0x7fc'])), 1 << 20)[0])


def elf(section, size):
    """An ELF32 file with one section without contents."""
    names = b'\0' + section.encode() + b'\0.shstrtab\0'
    head = struct.pack('<4sBBBB8xHHIIIIIHHHHHH', b'\x7fELF', 1, 1, 1, 0, 2, 106, 1, 0, 0,
                       52 + len(names), 0, 52, 32, 0, 40, 3, 2)
    return head + names + bytes(40) + \
        struct.pack('<10I', 1, 8, 3, 0x1000, 0, size, 0, 0, 1, 0) + \
        struct.pack('<10I', 2 + len(section), 3, 0, 0, 52, len(names), 0, 0, 1, 0)


class Main(unittest.TestCase):
    def run_main(self, lines, size=1 << 16, section='.stack', code=0):
        with tempfile.TemporaryDirectory() as d:
            text, tool, image = (os.path.join(d, n) for n in ('text', 'objdump', 'image.elf'))
            with open(text, 'w') as f:
                f.write('\n'.join(lines) + '\n')
            with open(tool, 'w') as f:
                f.write('#!/bin/sh\ncat "%s"\nexit %d\n' % (text, code))
            os.chmod(tool, os.stat(tool).st_mode | stat.S_IXUSR)
            with open(image, 'wb') as f:
                f.write(elf('.stack', size))
            err = io.StringIO()
            with contextlib.redirect_stderr(err), contextlib.redirect_stdout(io.StringIO()):
                rc = stack_check.main([tool, image, '--section', section])
            return rc, err.getvalue()

    def test_status(self):
        good = listing(a=['LINK 0x100'])
        self.assertEqual(self.run_main(good), (0, ''))
        for args, text in ((dict(lines=good, size=0x100), 'over the stack'),
                           (dict(lines=good, size=0), 'no section'),
                           (dict(lines=good, section='.other'), 'no section'),
                           (dict(lines=good, code=1), 'failed'),
                           (dict(lines=['nothing']), 'no code found')):
            rc, err = self.run_main(**args)
            self.assertEqual(rc, 1, text)
            self.assertIn(text, err)


if __name__ == '__main__':
    unittest.main()
