#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Run the oracle's vector generators (tests/oracle/S-*/): their vectors are tracked. FIRST's vectors
are read by other generators, so those run before the rest, which run all at once: no other generator reads
or writes what another writes. The unit tests' vector headers are not tracked: the Makefile builds them
under the build directory from tests/vectors/*/gen_*.py.

    python3 -I -B tools/regen.py          # rewrite the generated files
    python3 -I -B tools/regen.py --check  # fail if a tracked generated file would change

--check runs the generators on a copy of the tracked files of tests/ and tools/ (every file under
them when there is no git, as in a CI copy) in a temporary directory, and compares the copy with the tree:
a file changed or removed, or a new file, is reported and fails the check. It also fails when a header the
tests' generators write is tracked again. The tree itself is not touched. Run from the repository root.

SOURCES are generated sources under src/: each tool checks its own output, and rewrites it with --write,
which plain regen.py passes and --check leaves out."""
import concurrent.futures
import filecmp
import os
import shutil
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

# (script, arguments that make it write). FIRST ends before GENERATORS start: its vectors are the input of
# some of them. Within a list, order does not matter.
FIRST = [
    ('tests/oracle/S-18-devices/gen_vectors.py', []),
]
GENERATORS = [
    ('tests/oracle/S-02-spi-flash/gen_vectors.py', []),
    ('tests/oracle/S-03-emmc/gen_vectors.py', []),
    ('tests/oracle/S-04-records/gen_vectors_1f.py', []),
    ('tests/oracle/S-05-os-handoff/make_vectors.py', []),
    ('tests/oracle/S-05-os-handoff/gen_landing_1f.py', []),
    ('tests/oracle/S-06-framing/gen_vectors.py', ['--write']),
    ('tests/oracle/S-07-psoc/gen_s07.py', ['--write']),
    ('tests/oracle/S-08-nordic/gen_vectors.py', []),
    ('tests/oracle/S-09-bridge/make_vectors.py', []),
    ('tests/oracle/S-10a-usb-msc/gen_vectors.py', []),
    ('tests/oracle/S-10b-mtp/gen_vectors.py', []),
    ('tests/oracle/S-10c-host-commands/gen_vectors.py', ['--write']),
    ('tests/oracle/S-10c-host-commands/gen_hostlink.py', ['--write']),
    ('tests/oracle/S-11-packages/gen_vectors.py', []),
    ('tests/oracle/S-12-filesystems/gen_vectors.py', []),
    ('tests/oracle/S-13b-buses-and-pins/gen_vectors.py', []),
    ('tests/oracle/S-13c-display/gen_vectors.py', []),
    ('tests/oracle/S-14-logging/gen_vectors.py', ['--write']),
    ('tests/oracle/S-15-menus/gen_vectors.py', []),
    ('tests/oracle/S-17-revisions/gen_vectors.py', []),
]

# Generated sources under src/: (script, arguments that make it write).
SOURCES = [
    ('tools/gray2c.py', ['--write']),
    ('tools/gray2c.py', ['--front', '--write']),
]

COPIED = ('tests', 'tools')
# Never tracked; written by tests/conformance/coverage.py, which tools/conformance.sh runs alongside --check.
UNTRACKED = {os.path.join('tests', 'conformance', 'COVERAGE.md')}


def run_one(root, script, args):
    return subprocess.run([sys.executable, '-I', '-B', script] + args, cwd=root,
                          stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)


def run_all(root):
    """Run every generator with root as the working directory; False if one fails. A list whose vectors
    others read has to pass before they run."""
    with concurrent.futures.ThreadPoolExecutor(os.cpu_count() or 1) as pool:
        for generators in (FIRST, GENERATORS):
            results = list(pool.map(lambda g: run_one(root, *g), generators))
            failed = [(g[0], r) for g, r in zip(generators, results) if r.returncode != 0]
            for script, r in failed:
                print('regen: %s failed:\n%s' % (script, r.stdout), file=sys.stderr)
            if failed:
                return False
    return True


def tracked_test_headers(files):
    """The C headers under tests/ that a generator wrote (its banner's second line says so): the build
    makes these, so none may be tracked."""
    found = []
    for rel in files:
        if not (rel.startswith('tests/') and rel.endswith('.h')):
            continue
        try:
            with open(os.path.join(ROOT, rel), encoding='utf-8', errors='replace') as f:
                f.readline()
                if f.readline().startswith('/* Generated'):
                    found.append(rel)
        except OSError:
            pass
    return found


def tracked(root):
    """The tracked files of COPIED; every file under them in a tree without git (a CI copy)."""
    try:
        r = subprocess.run(['git', 'ls-files', '-z', '--'] + list(COPIED), cwd=root,
                           stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
    except OSError:
        r = None
    if r is None or r.returncode != 0:
        return sorted(files_under(root))
    return [p for p in r.stdout.decode('utf-8', 'surrogateescape').split('\0') if p]


def files_under(root):
    found = set()
    for top in COPIED:
        for d, dirs, names in os.walk(os.path.join(root, top)):
            dirs[:] = [x for x in dirs if x != '__pycache__']
            for n in names:
                found.add(os.path.relpath(os.path.join(d, n), root))
    return found - UNTRACKED


def sources(write):
    """Run the source generators on the tree, writing or checking; False if one fails."""
    ok = True
    for script, args in SOURCES:
        r = run_one(ROOT, script, args if write else [a for a in args if a != '--write'])
        if r.returncode != 0:
            print('regen: %s: %s' % (script, r.stdout.strip() or 'failed'), file=sys.stderr)
            ok = False
    return ok


def check():
    if not sources(False):
        print('regen: generated sources are stale; run make regen and commit the result', file=sys.stderr)
        return 1
    files = tracked(ROOT)
    stray = tracked_test_headers(files)
    for rel in stray:
        print('regen: tracked, but the build generates it: %s' % rel)
    if stray:
        print('regen: remove it with git rm; the Makefile writes the tests\' headers under the build '
              'directory', file=sys.stderr)
        return 1
    with tempfile.TemporaryDirectory(prefix='wb-regen-') as tmp:
        for rel in files:
            src = os.path.join(ROOT, rel)
            if os.path.islink(src) or not os.path.isfile(src):
                continue
            dst = os.path.join(tmp, rel)
            os.makedirs(os.path.dirname(dst), exist_ok=True)
            shutil.copy2(src, dst)
        before = files_under(tmp)
        if not run_all(tmp):
            return 1
        after = files_under(tmp)
        changed = sorted(rel for rel in before & after
                         if not filecmp.cmp(os.path.join(ROOT, rel), os.path.join(tmp, rel), shallow=False))
        gone = sorted(before - after)
        new = sorted(after - before)
    for label, rels in (('would change', changed), ('would be removed', gone), ('would be created', new)):
        for rel in rels:
            print('regen: %s: %s' % (label, rel))
    if changed or gone or new:
        print('regen: generated files are stale; run make regen and commit the result', file=sys.stderr)
        return 1
    print('regen: %d generators, every generated file current' % (len(FIRST) + len(GENERATORS) + len(SOURCES)))
    return 0


def main(argv):
    if argv == ['--check']:
        return check()
    if argv:
        print(__doc__, file=sys.stderr)
        return 2
    if not run_all(ROOT) or not sources(True):
        return 1
    print('regen: %d generators run' % (len(FIRST) + len(GENERATORS) + len(SOURCES)))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
