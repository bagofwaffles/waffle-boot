#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Host tests of tools/codegen_check.py on objdump listings written here, and
of its exit status through a stand-in objdump. Python 3, standard library only.

    test_codegen_check.py
"""
import contextlib
import io
import os
import stat
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(HERE)), 'tools'))
import codegen_check  # noqa: E402


def listing(*insns, name='_f'):
    """objdump -d's lines of one function, its instructions 2 bytes apart from
    0x1000."""
    return ['00001000 <%s>:' % name] + \
        ['    %x:\t00 00       \t%s;' % (0x1000 + 2 * i, t) for i, t in enumerate(insns)]


# A loop end, at 0x1006, whose branch goes back to 0x1000.
LOOP = ('R1 = [P0++]', 'P2 += -0x1;\t\t/* ( -1) */', 'CC = P2 == 0x0', 'IF !CC JUMP 0x1000 <_f>')


class ShiftAdd(unittest.TestCase):
    def shifts(self, text):
        return codegen_check.findings(listing(text, 'RTS'))[0]

    def test_data_registers(self):
        for n in ('0x1', '0x2', '1', '2'):
            self.assertEqual(self.shifts('R0 = (R0 + R4) << ' + n), [(0x1000, '_f')])

    def test_others(self):
        for t in ('P0 = (P0 + P1) << 0x2', 'P1 = P1 + (P0 << 0x1)', 'R0 = R0 + R4', 'R0 <<= 0x2'):
            self.assertEqual(self.shifts(t), [])


class LostCompare(unittest.TestCase):
    def lost(self, *insns):
        return codegen_check.findings(listing(*insns))[1]

    def test_read_after(self):
        for t in ('R0 = CC', 'IF CC JUMP 0x100c <_f+0xc>', 'IF CC R0 = R1', 'CC &= AZ', 'CC = !CC',
                  'R0 = ROT R0 BY 0x1', '[--SP] = ASTAT'):
            self.assertEqual(self.lost(*LOOP, t, 'RTS', 'RTS'), [(0x1006, '_f')], t)

    def test_read_at_the_top(self):
        self.assertEqual(self.lost('R0 = CC', *LOOP[1:], 'RTS'), [(0x1006, '_f')])

    def test_read_past_a_branch(self):
        self.assertEqual(self.lost(*LOOP, 'JUMP.S 0x100c <_f+0xc>', 'RTS', 'R0 = CC', 'RTS'),
                         [(0x1006, '_f')])

    def test_written_first(self):
        for t in ('CC = R0 == R1', 'CALL (P1)', 'ASTAT = [SP++]'):
            self.assertEqual(self.lost(*LOOP, t, 'R0 = CC', 'RTS'), [], t)

    def test_not_read(self):
        self.assertEqual(self.lost(*LOOP, 'R0 = 0x0 (X)', 'RTS'), [])

    def test_no_decrement(self):
        """A comparison with 0 of its own, which the code after may read."""
        self.assertEqual(self.lost('R1 = [P0++]', 'P2 += 0x1', *LOOP[2:], 'R0 = CC', 'RTS'), [])

    def test_functions_apart(self):
        lines = listing(*LOOP, 'RTS') + listing('R0 = CC', 'RTS', name='_g')
        self.assertEqual(codegen_check.findings(lines), ([], []))


class Main(unittest.TestCase):
    def run_main(self, lines, *flags, status=0):
        with tempfile.TemporaryDirectory() as d:
            text, tool = os.path.join(d, 'text'), os.path.join(d, 'objdump')
            with open(text, 'w') as f:
                f.write('\n'.join(lines) + '\n')
            with open(tool, 'w') as f:
                f.write('#!/bin/sh\ncat "$2"\nexit %d\n' % status)
            os.chmod(tool, stat.S_IRWXU)
            out, err = io.StringIO(), io.StringIO()
            with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
                r = codegen_check.main([*flags, tool, text])
            return r, err.getvalue()

    def test_status(self):
        shift, lost = listing('R0 = (R0 + R4) << 0x2', 'RTS'), listing(*LOOP, 'R0 = CC', 'RTS')
        self.assertEqual(self.run_main(listing(*LOOP, 'RTS')), (0, ''))
        for lines in (shift, lost):
            r, err = self.run_main(lines)
            self.assertEqual(r, 1)
            self.assertIn('_f', err)
        self.assertEqual(self.run_main(shift, '--pinned')[0], 0)
        self.assertEqual(self.run_main(lost, '--pinned')[0], 1)

    def test_nothing_read(self):
        self.assertEqual(self.run_main([])[0], 1)
        self.assertEqual(self.run_main(listing('RTS'), status=1)[0], 1)


if __name__ == '__main__':
    unittest.main()
