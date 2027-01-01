#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Tests of the order tools/regen.py runs the generators in. Python 3, standard library only.

    test_regen.py
"""
import contextlib
import io
import json
import os
import re
import shutil
import sys
import tempfile
import unittest

TOP = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(TOP, 'tools'))
import regen  # noqa: E402

ORACLE = os.path.join(TOP, 'tests', 'oracle')
S18 = 'tests/oracle/S-18-devices/gen_vectors.py'
# The generators that read S-18's vectors and take well under a second.
READERS = ('tests/oracle/S-10a-usb-msc/gen_vectors.py', 'tests/oracle/S-10c-host-commands/gen_vectors.py')

# In place of S-18's generator: the same, with its vectors half written for a while.
SLOW = '''import glob, os, runpy, time
here = os.path.dirname(os.path.abspath(__file__))
for path in glob.glob(os.path.join(here, 'vectors', '*.json')):
    open(path, 'w').close()
time.sleep(0.5)
runpy.run_path(os.path.join(here, 'real.py'), run_name='__main__')
'''


def directory(script):
    return script.split('/')[2]


class Order(unittest.TestCase):
    def lists(self):
        return [getattr(regen, name, []) for name in ('FIRST', 'GENERATORS')]

    def test_a_reader_waits_for_the_vectors_it_reads(self):
        """S-18's vectors are empty while its generator runs, and its profile then has a new value: a
        reader that does not wait for it fails, or writes its vectors from the old profile."""
        root = tempfile.mkdtemp()
        self.addCleanup(shutil.rmtree, root)
        shutil.copytree(ORACLE, os.path.join(root, 'tests', 'oracle'))
        here = os.path.join(root, 'tests', 'oracle', 'S-18-devices')
        with open(os.path.join(here, 'gen_vectors.py'), encoding='utf-8') as f:
            text = f.read()
        changed = text.replace("'device.ramdisk_blocks', 454656, 260096)", "'device.ramdisk_blocks', 454656, 260080)")
        self.assertNotEqual(changed, text)
        with open(os.path.join(here, 'real.py'), 'w', encoding='utf-8') as f:
            f.write(changed)
        with open(os.path.join(here, 'gen_vectors.py'), 'w', encoding='utf-8') as f:
            f.write(SLOW)

        keep = (S18,) + READERS
        for name, was in zip(('FIRST', 'GENERATORS'), self.lists()):
            self.addCleanup(setattr, regen, name, was)
            setattr(regen, name, [g for g in was if g[0] in keep])
        self.assertEqual(sorted(g[0] for part in self.lists() for g in part), sorted(keep))
        errors = io.StringIO()
        with contextlib.redirect_stderr(errors):
            passed = regen.run_all(root)
        self.assertTrue(passed, errors.getvalue())
        with open(os.path.join(root, 'tests', 'oracle', 'S-10a-usb-msc', 'vectors', 'scsi_1f.json'),
                  encoding='utf-8') as f:
            vectors = f.read()
        # the OP-1F's RAM disk in READ CAPACITY: its last block, 260,079
        self.assertIn('"data_in": "0003f7ef00000200"', vectors)
        self.assertNotIn('"data_in": "0003f7ff00000200"', vectors)

    def test_who_reads_another_directory_s_vectors(self):
        """Every oracle directory whose vectors another directory's Python files name has its generators
        in FIRST."""
        scripts = {g[0] for part in self.lists() for g in part}
        first = {directory(g[0]) for g in self.lists()[0]}
        read = {}
        for d in sorted({directory(s) for s in scripts}):
            for name in sorted(os.listdir(os.path.join(ORACLE, d))):
                if name.endswith('.py'):
                    with open(os.path.join(ORACLE, d, name), encoding='utf-8') as f:
                        for other in re.findall(r"'(S-\w+(?:-\w+)*)',\s*'vectors'", f.read()):
                            if other != d:
                                read.setdefault(other, set()).add(d)
        self.assertIn('S-18-devices', read)
        self.assertEqual({k: v for k, v in read.items() if k not in first}, {})


if __name__ == '__main__':
    unittest.main()
