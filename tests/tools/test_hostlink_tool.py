#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Tests of tools/hostlink.py, and of testos_mon.py's dev-put and dev-get over it, against the host link's
own code (src/core/host/hostlink.c) built with volumes in memory (hl_sim.py). Python 3, standard library only;
($CC, default cc) builds the library, and without one those tests are skipped. The trusted key's calls run
against KeyUnit, a model of them in this file, with no compiler.

    test_hostlink_tool.py
"""
import contextlib
import ctypes
import hashlib
import hmac
import io
import json
import os
import socket
import struct
import sys
import tempfile
import threading
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
TOP = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, os.path.join(TOP, 'tools'))
sys.path.insert(0, HERE)
import hostlink as hl  # noqa: E402
import hl_sim  # noqa: E402
import testos_mon  # noqa: E402

_dir = tempfile.TemporaryDirectory()
try:
    LIB = hl_sim.build(_dir.name)
except Exception:   # noqa: BLE001 - no compiler that builds it: skipped
    LIB = None


@unittest.skipUnless(LIB, 'no C compiler')
class Tool(unittest.TestCase):
    def client(self, **kw):
        self.unit = hl_sim.Unit(LIB, **kw)
        return hl.Client(hl_sim.Port(self.unit))

    def test_hello(self):
        c = self.client(user=True)
        h = c.hello()
        self.assertEqual((h['version'], h['oldest_client'], h['host_link'], h['session']),
                         (3, 1, True, 'none'))
        self.assertEqual(h['info']['bootloader'], '0.9.49+0')
        self.assertEqual(h['info']['device'], 'OP-XY')
        self.assertEqual(h['info']['running_slot'], 2)
        self.assertIn(hl.RUN, h['calls'])
        self.assertEqual(sorted(h['actions']), [1, 2, 3, 4, 5, 6, 7])
        self.assertTrue({hl.RAM_OPEN, hl.RAM_DATA, hl.RAM_END} <= set(h['calls']))
        self.assertTrue(set(range(hl.PSOC_OPEN, hl.PSOC_RESET + 1)) <= set(h['calls']))
        self.assertEqual([(r['name'], r['flags']) for r in h['roots']],
                         [('yaffs2', ['read', 'write', 'open list']), ('os', ['read']), ('user', ['read', 'write'])])
        # without the user drive, two roots
        self.assertEqual([r['name'] for r in self.client().hello()['roots']], ['yaffs2', 'os'])

    def test_off(self):
        c = self.client(on=False)
        self.assertEqual(c.hello(), {'version': 3, 'oldest_client': 1, 'host_link': False})
        with self.assertRaises(hl.HostLinkError) as e:
            c.ls('/yaffs2')
        self.assertEqual(e.exception.status, 1)

    def test_approval(self):
        c = self.client(answer=None)
        with self.assertRaises(hl.HostLinkError) as e:
            c.mkdir('/yaffs2/d')
        self.assertEqual(e.exception.status, 2)
        self.assertIn('hold 1 on the unit', str(e.exception))
        # listing the drive is open; the other roots are not
        self.assertEqual([x['name'] for x in c.ls('/yaffs2')], ['lost+found'])
        with self.assertRaises(hl.HostLinkError):
            c.ls('/os')
        self.assertEqual(c.approve(0.3), 'pending')
        LIB.sim_answer(3)
        self.assertEqual(c.session(), 'refused')
        self.unit.answer = 2
        self.assertEqual(c.approve(1.0), 'approved')
        c.mkdir('/yaffs2/d')
        self.assertEqual([x['name'] for x in c.ls('/os')], ['boot1', 'boot2'])
        c.end()
        self.assertEqual(c.session(), 'none')

    def test_no_hold(self):
        """S-10c.137: Developer mode's item on: approved at once, an install still asking for the hold."""
        c = self.client(answer=None)
        LIB.sim_no_hold(1)
        self.assertEqual(c.approve(0.3), 'approved, no hold')
        self.assertEqual(c.hello()['session'], 'approved, no hold')
        c.mkdir('/yaffs2/d')
        self.unit.put_file('/yaffs2/pkg.bin', b'package')
        with self.assertRaises(hl.HostLinkError) as e:
            c.run(hl.A_INSTALL, 0xFF, '/yaffs2/pkg.bin')
        self.assertEqual(e.exception.status, 2)
        # asked again: the hold
        self.assertEqual(c.approve(0.3), 'pending')
        LIB.sim_answer(2)
        self.assertEqual(c.session(), 'approved')
        self.assertEqual(c.run(hl.A_INSTALL, 0xFF, '/yaffs2/pkg.bin')['state'], 'queued')

    def test_ram_boot(self):
        """S-10c.135, S-10c.136: an image into RAM, checked, then started; no file is written."""
        c = self.client()
        c.approve(1.0)
        img = b'\xad' + bytes((i * 7) & 0xFF for i in range(5000))
        before = sorted(x['name'] for x in c.ls('/yaffs2'))
        seen = []
        c.ram(img, progress=seen.append)
        self.assertEqual(self.unit.ram(), img)
        self.assertEqual(seen[-1], len(img))
        self.assertEqual(sorted(x['name'] for x in c.ls('/yaffs2')), before)
        rec = c.run(hl.A_RAM_START)
        self.assertEqual((rec['state'], rec['action']), ('queued', hl.A_RAM_START))
        self.assertEqual(self.unit.last_run()[0], hl.A_RAM_START)
        # once: a start that comes back has no image to start again
        c.wait(rec, 5.0)
        with self.assertRaises(hl.HostLinkError) as e:
            c.run(hl.A_RAM_START)
        self.assertEqual(e.exception.status, 7)
        # a byte wrong on the way: refused, nothing kept
        LIB.sim_corrupt()
        with self.assertRaises(hl.HostLinkError) as e:
            c.ram(img)
        self.assertEqual(e.exception.status, 11)
        self.assertIsNone(self.unit.ram())
        # the unit's own check of the image: refused with its reason
        with self.assertRaises(SystemExit) as x:
            c.ram(b'not an image')
        self.assertIn('not an LDR stream', str(x.exception))
        # the command line, end to end
        with tempfile.NamedTemporaryFile(suffix='.ldr', delete=False) as f:
            f.write(img)
        try:
            self.assertEqual(hl.command(c, ['ram-boot', f.name]), 0)
        finally:
            os.unlink(f.name)
        self.assertEqual(self.unit.last_run()[0], hl.A_RAM_START)

    def test_access_vectors(self):
        """tests/oracle/S-10c-host-commands/vectors/hostlink_access.json on src/core/host/hostlink.c: each call's
        gate in each session, the trusted one included, APPROVE's outcome with Developer's item on and off, and
        the pass's."""
        with open(os.path.join(TOP, 'tests', 'oracle', 'S-10c-host-commands', 'vectors',
                               'hostlink_access.json')) as f:
            v = json.load(f)
        names = {int(k): n for k, n in v['sessions'].items()}
        codes = {n: k for k, n in names.items()}

        def into(session, no_hold=False):
            self.unit = hl_sim.Unit(LIB, answer=None, jobs=False)
            LIB.sim_no_hold(1 if session == 'approved, no hold' else 0)
            if session == 'trusted':                   # S-10c.139: the key's challenge answered
                LIB.sim_key_set(b'bench key one', 13)
                hl.Client(hl_sim.Port(self.unit)).authenticate('bench key one')
            elif session != 'none':
                self.unit.request(bytes([2, 0]))
                if session != 'approved, no hold':
                    LIB.sim_answer(codes[session])
            LIB.sim_no_hold(1 if no_hold else 0)
            self.assertEqual(names[LIB.sim_session()], session)

        for case in v['access']:
            for psoc in ('gate', 'silent'):            # a PSoC that has greeted, and one that has not
                for session, want in case.get(psoc, {}).items():
                    into(session)
                    LIB.sim_psoc(0, 1 if psoc == 'gate' else 0)
                    reply = self.unit.request(bytes([bytes.fromhex(case['request'])[0], 9]) +
                                              bytes.fromhex(case['request'])[1:])
                    got = {2: 'approval', 3: 'never'}.get(reply[2], 'past')
                    self.assertEqual(got, want, '%s in %s, %s: status %d' % (case['name'], session, psoc, reply[2]))
                    if want == 'past' and 'countdown' in case:
                        self.assertEqual(reply[5], case['countdown'][psoc][session], (case['name'], session, psoc))
        for case in v['approve']:
            into(case['session'], case['no_hold'])
            self.unit.request(bytes([2, 0]))
            self.assertEqual(names[LIB.sim_session()], case['after'], case)
        for case in v['poll']:
            into(case['session'], case['no_hold'])
            self.unit.poll(1)
            self.assertEqual(names[LIB.sim_session()], case['after'], case)

    def test_trusted_key_on_the_core(self):
        """S-10c.138 - S-10c.140 on src/core/host/hostlink.c: an offer only on the Trusted Key screen, saved by
        the person's hold and told by gen; the answer trusts the session, a wrong key counts down, and the
        install needs no hold then."""
        c = self.client(answer=None)
        with self.assertRaises(hl.KeyRefused):
            c.authenticate('bench key one')          # no key yet
        with self.assertRaises(hl.HostLinkError):
            c.key_offer('bench key one')             # the screen is not open
        LIB.sim_key_screen(1)
        buf = ctypes.create_string_buffer(64)
        self.assertTrue(c.offer_key('bench key one', 5.0, every=0,
                                    asked=lambda: (self.assertEqual(LIB.sim_key_offered(buf, 64), 13),
                                                   LIB.sim_key_accept(1))))
        self.assertEqual(buf.raw[:13], b'bench key one')
        # a cancel over the key: not saved, no strike
        self.assertFalse(c.offer_key('bench key two', 5.0, every=0, asked=lambda: LIB.sim_key_accept(0)))
        with self.assertRaises(hl.KeyRefused) as e:
            c.authenticate('bench key two')
        self.assertEqual(e.exception.tries_left, 4)
        self.assertEqual(c.authenticate('bench key one'), 'trusted')
        self.assertEqual(c.session(), 'trusted')
        self.unit.put_file('/yaffs2/p.tfw', b'package')
        c.run(0x01, 0xFF, '/yaffs2/p.tfw')
        self.assertEqual(self.unit.last_run()[0], 0x01)
        # Developer mode off ends it
        LIB.sim_dev_mode(0)
        self.unit.poll(1)
        self.assertEqual(c.session(), 'none')

    def test_files(self):
        c = self.client()
        c.approve(1.0)
        data = bytes((i * 13) & 0xFF for i in range(1000))
        c.put('/yaffs2/sub.bin', data)
        self.assertEqual(self.unit.file('/yaffs2/sub.bin'), data)
        self.assertIsNone(self.unit.file('/yaffs2/sub.bin.wbpart'))
        self.assertEqual(c.stat('/yaffs2/sub.bin'), {'type': 'file', 'size': 1000, 'mtime': 0})
        self.assertEqual(c.get('/yaffs2/sub.bin'), data)
        self.assertEqual(c.get('/yaffs2/sub.bin', 900), data[900:])
        self.assertEqual(c.hash('/yaffs2/sub.bin'), (hashlib.sha256(data).digest(), 1000))
        c.mkdir('/yaffs2/dir')
        c.mv('/yaffs2/sub.bin', '/yaffs2/dir/x.bin')
        self.assertEqual(c.ls('/yaffs2/dir'), [{'type': 'file', 'size': 1000, 'name': 'x.bin'}])
        c.rm('/yaffs2/dir/x.bin')
        c.rm('/yaffs2/dir')
        # a byte that arrives wrong: refused, the old file kept
        c.put('/yaffs2/os.ldr', b'old')
        LIB.sim_corrupt()
        with self.assertRaises(hl.HostLinkError) as e:
            c.put('/yaffs2/os.ldr', data)
        self.assertEqual(e.exception.status, 11)
        self.assertEqual(self.unit.file('/yaffs2/os.ldr'), b'old')
        # the OS copies: read only
        LIB.sim_os(1, b'\x03\x00\x00\x00' + bytes(508) + b'OS', 514)
        self.assertEqual(c.get('/os/boot1'), b'\x03\x00\x00\x00' + bytes(508) + b'OS')
        with self.assertRaises(hl.HostLinkError) as e:
            c.put('/os/boot1', data)
        self.assertEqual(e.exception.status, 14)
        with self.assertRaises(hl.HostLinkError) as e:
            c.get('/yaffs2/../os/boot1')
        self.assertEqual(e.exception.status, 6)

    def test_user_drive(self):
        c = self.client(user=True)
        with self.assertRaises(hl.HostLinkError) as e:
            c.ls('/user')
        self.assertEqual(e.exception.status, 2)     # even a listing needs the approval
        c.approve(1.0)
        data = bytes((i * 31) & 0xFF for i in range(5000))
        c.mkdir('/user/samples')
        c.put('/user/samples/kick.wav', data)
        self.assertEqual(c.ls('/user/samples'), [{'type': 'file', 'size': 5000, 'name': 'kick.wav'}])
        self.assertEqual(c.get('/user/samples/kick.wav'), data)
        self.assertEqual(c.hash('/user/samples/kick.wav'), (hashlib.sha256(data).digest(), 5000))
        self.assertGreater(LIB.sim_user_flushes(), 0)
        # a put over a file replaces it; a byte wrong on the way leaves the old one
        c.put('/user/samples/kick.wav', b'short')
        LIB.sim_corrupt()
        with self.assertRaises(hl.HostLinkError) as e:
            c.put('/user/samples/kick.wav', data)
        self.assertEqual(e.exception.status, 11)
        self.assertEqual(c.get('/user/samples/kick.wav'), b'short')
        self.assertEqual([x['name'] for x in c.ls('/user/samples')], ['kick.wav'])
        # a put cut short: at most its temporary file, which can be removed
        c.call(hl.PUT_OPEN, struct.pack('<I', len(data)) + hashlib.sha256(data).digest()
               + b'/user/half.wav')
        c.call(hl.PUT_DATA, struct.pack('<I', 0) + data[:224])
        self.assertIn('half.wav.wbpart', [x['name'] for x in c.ls('/user')])
        c.rm('/user/half.wav.wbpart')
        c.mv('/user/samples/kick.wav', '/user/kick.wav')
        with self.assertRaises(hl.HostLinkError) as e:
            c.mv('/user/kick.wav', '/yaffs2/kick.wav')
        self.assertEqual(e.exception.status, 6)
        c.rm('/user/kick.wav')
        c.rm('/user/samples')
        self.assertEqual(c.ls('/user'), [])

    def test_user_unreadable(self):
        c = self.client(user=True)
        c.approve(1.0)
        LIB.sim_user(1)     # no volume FatFs reads (exFAT is one)
        with self.assertRaises(hl.HostLinkError) as e:
            c.ls('/user')
        self.assertEqual(e.exception.status, 16)
        self.assertIn('not readable by this build', str(e.exception))

    def test_many_entries(self):
        c = self.client()
        for i in range(40):
            self.unit.put_file('/yaffs2/file-with-a-longer-name-%02d' % i, b'x' * i)
        names = [e['name'] for e in c.ls('/yaffs2')]
        self.assertEqual(len(names), 41)
        self.assertEqual(names[-1], 'file-with-a-longer-name-39')

    def test_resume(self):
        c = self.client()
        c.approve(1.0)
        data = bytes(range(256)) * 4
        digest = hashlib.sha256(data).digest()
        c.call(hl.PUT_OPEN, struct.pack('<I', len(data)) + digest + b'/yaffs2/big')
        c.call(hl.PUT_DATA, struct.pack('<I', 0) + data[:224])
        # the link dropped: the same put again goes on from where the unit stands
        c.put('/yaffs2/big', data)
        self.assertEqual(self.unit.file('/yaffs2/big'), data)

    def test_jobs(self):
        c = self.client()
        c.approve(1.0)
        self.unit.put_file('/yaffs2/pkg.bin', b'package')
        seen = []
        c.on_event = seen.append
        rec = c.run(hl.A_INSTALL, 0x03, '/yaffs2/pkg.bin')
        self.assertEqual((rec['state'], rec['action']), ('queued', hl.A_INSTALL))
        self.assertEqual(self.unit.last_run(), (hl.A_INSTALL, 3, '/yaffs2/pkg.bin'))
        rec = c.wait(rec, 5.0)
        self.assertEqual((rec['state'], rec['text'], rec['percent']), ('done', '[done]', 100))
        self.assertEqual([r['state'] for r in seen], ['running', 'done'])
        LIB.sim_fail_next()
        rec = c.wait(c.run(hl.A_OS_WRITE, None, '/yaffs2/pkg.bin'), 5.0)
        self.assertEqual((rec['state'], rec['error'], rec['text']), ('failed', 15, 'PRODUCT: incorrect sku'))
        with self.assertRaises(hl.HostLinkError) as e:
            c.run(0x10)
        self.assertEqual(e.exception.status, 3)
        with self.assertRaises(hl.HostLinkError) as e:
            c.run(hl.A_INSTALL, 0xFF, '/os/boot1')
        self.assertEqual(e.exception.status, 6)

    def test_psoc_bridge(self):
        c = self.client()
        seen = []
        c.on_psoc = seen.append
        b = hl.PsocBridge(c, every=0, poll=0)
        asked = []
        self.assertEqual(c.session(), 'none')
        with self.assertRaises(hl.HostLinkError) as e:      # a PSoC that has greeted: the hold first
            c.psoc_open()
        self.assertEqual((e.exception.status, c.session()), (2, 'none'))
        rec = b.open(entry=True, wait=5.0, asked=lambda: asked.append(1))
        self.assertEqual((rec['state'], rec['what']), ('open', 'bridge, entry message first'))
        self.assertEqual((asked, c.session()), ([1], 'approved'))
        self.assertNotIn('counting down', [r['state'] for r in seen])
        self.assertEqual(LIB.sim_psoc_state(1), 2)
        packet = bytes([0x01, 0x38, 0x06, 0x00, 0xA5, 0xB2, 0x98, 0x32, 0xBB, 0x3E, 0x00, 0x00, 0x17])
        self.assertEqual(b.exchange(packet, 1.0, n=len(packet)), packet)   # the sim's PSoC sends it back
        data = bytes((i * 11) & 0xFF for i in range(1000))
        b.send(data)
        self.assertEqual(b.recv(1.0, n=1000), data)
        self.assertEqual(b.overruns, 0)
        with self.assertRaises(hl.HostLinkError) as e:      # the rest of the link waits
            c.ls('/yaffs2')
        self.assertEqual(e.exception.status, 10)
        self.assertTrue(b.close())
        self.assertEqual(c.psoc_state()['state'], 'ended')
        self.assertEqual(LIB.sim_psoc_state(2), 1)
        with self.assertRaises(hl.HostLinkError) as e:
            c.psoc_data(b'x')
        self.assertEqual(e.exception.status, 17)
        self.assertIn('not open', str(e.exception))
        self.assertEqual([x['name'] for x in c.ls('/yaffs2')], ['lost+found'])

    def test_psoc_silent(self):
        """A PSoC that has not greeted: no hold asked, the countdown."""
        c = self.client()
        LIB.sim_psoc(0, 0)
        seen, asked = [], []
        c.on_psoc = seen.append
        rec = hl.PsocBridge(c, every=0).open(True, 5.0, asked=lambda: asked.append(1))
        self.assertEqual((rec['state'], c.session(), asked), ('open', 'none', []))
        self.assertIn('counting down', [r['state'] for r in seen])

    def test_psoc_hold(self):
        """The Developer item's session is asked again for the hold; a refusal on the unit opens nothing."""
        c = self.client()
        LIB.sim_no_hold(1)
        self.assertEqual(c.approve(1.0), 'approved, no hold')
        self.assertEqual(hl.PsocBridge(c, every=0).open(True, 5.0, asked=None)['state'], 'open')
        self.assertEqual(c.session(), 'approved')
        c = self.client(answer=3)
        with self.assertRaises(hl.PsocError) as e:
            hl.PsocBridge(c, every=0).open(True, 5.0, asked=None)
        self.assertIn('refused', str(e.exception))
        self.assertEqual(c.psoc_state()['state'], 'none')

    def test_psoc_canceled(self):
        c = self.client()
        LIB.sim_psoc(0, 0)
        rec = c.psoc_open(False)
        self.assertEqual((rec['state'], rec['seconds'], rec['greeted_when_asked']),
                         ('counting down', 15, False))
        LIB.sim_psoc_cancel()
        self.assertEqual(c.psoc_wait(('open', 'canceled'), 5.0, 0)['state'], 'canceled')
        self.assertEqual(LIB.sim_psoc_state(1), 0)
        LIB.sim_psoc_cancel()
        with self.assertRaises(hl.PsocError):
            hl.PsocBridge(c, every=0).open(False, 5.0)

    def test_psoc_reset(self):
        c = self.client()
        self.assertEqual(c.psoc_asked(c.psoc_reset)['what'], 'reset')
        self.assertEqual(c.psoc_wait(('resetting',), 5.0, 0)['state'], 'resetting')
        self.assertEqual(LIB.sim_psoc_state(3), 1)
        self.assertEqual(LIB.sim_psoc_state(1), 0)
        # a PSoC that has not greeted: the request alone, the unit running on, then said not done
        c = self.client()
        LIB.sim_psoc(0, 0)
        self.assertFalse(c.psoc_reset()['greeted_when_asked'])
        rec = c.psoc_wait(('resetting',), 5.0, 0)
        self.assertTrue(rec['reset_alone'])
        self.assertEqual((LIB.sim_psoc_state(4), LIB.sim_psoc_state(3)), (1, 0))
        rec = c.psoc_wait(('ended',), 5.0, 0)
        self.assertTrue(rec['not_reset'])
        self.assertEqual([x['name'] for x in c.ls('/yaffs2')], ['lost+found'])
        c = self.client()
        LIB.sim_psoc(0, 0)
        import contextlib
        import io
        buf = io.StringIO()
        with contextlib.redirect_stdout(buf):
            self.assertEqual(hl.command(c, ['psoc-reset']), 1)
        self.assertIn('did not act on the reset', buf.getvalue())
        self.assertIn('went alone', buf.getvalue())
        self.assertIn('counts down 15 s', buf.getvalue())
        # refused on the unit: nothing counts down
        c = self.client()
        LIB.sim_psoc(15, 0)
        with self.assertRaises(hl.HostLinkError) as e:
            c.psoc_reset()
        self.assertEqual(e.exception.status, 15)
        self.assertEqual(c.psoc_state()['state'], 'none')

    def test_psoc_commands(self):
        import contextlib
        import io
        c = self.client()
        buf = io.StringIO()
        with contextlib.redirect_stdout(buf):
            self.assertEqual(hl.command(c, ['psoc-open', '--no-entry', '5']), 0)
            self.assertEqual(hl.command(c, ['psoc-raw-tx', '01 3b 00 00 c4 ff 17', '0.2']), 0)
            self.assertEqual(hl.command(c, ['psoc-state']), 0)
            self.assertEqual(hl.command(c, ['psoc-close']), 0)
        out = buf.getvalue()
        self.assertIn('hold 1 on the unit', out)
        self.assertNotIn('counts down 15 s', out)
        self.assertIn('01 3b 00 00 c4 ff 17', out)
        self.assertIn('ended', out)
        self.assertIn('the PSoC greeted', out)
        self.assertEqual(LIB.sim_psoc_state(1), 1)

    def test_host_link_off(self):
        c = self.client()
        c.approve(1.0)
        c.set_host_link(False)
        self.assertFalse(c.hello()['host_link'])


class KeyUnit:
    """The unit's side of S-10c.138 - S-10c.140 as a Client's transport: the key calls, SESSION, APPROVE,
    PSOC_OPEN, and any other call served in an approved session (status 2 outside one). accept_after
    KEY_CHALLENGE polls answer an offer on the unit: 'accept', 'cancel', or None to leave it showing."""

    def __init__(self, key=None, screen=True, outcome='accept', accept_after=3, gen=0):
        self.key, self.screen, self.outcome, self.accept_after = key, screen, outcome, accept_after
        self.gen = gen          # changes on every save or forget
        self.offered, self.challenge, self.wrong, self.session, self.polls = None, None, 0, 0, 0
        self.made = 0
        self.requests, self.pending, self.rx, self.seq = [], bytearray(), bytearray(), 0

    def write(self, data):
        self.rx += data
        while b'\0' in self.rx:
            wire, _, rest = bytes(self.rx).partition(b'\0')
            self.rx = bytearray(rest)
            got = testos_mon.unframe(wire)
            if got and got[0] == hl.ID:
                p = got[1]
                self.requests.append(p[0])
                st, d = self.serve(p[0], p[2:])
                self.seq = (self.seq + 1) & 0xFF
                self.pending += testos_mon.frame(bytes([p[0], p[1], st]) + bytes(d), self.seq, ident=hl.ID,
                                                 route=0x12)

    def read(self, timeout):
        out, self.pending = bytes(self.pending), bytearray()
        return out

    def serve(self, op, a):
        if op == hl.SESSION:
            return 0, [self.session]
        if op == hl.APPROVE:
            return 0, [self.session if self.session == 6 else 1]
        if op == hl.KEY_OFFER:
            if not 8 <= len(a) <= 32 or any(c < 0x20 or c > 0x7E for c in a):
                return 4, b''
            if not self.screen or self.offered is not None:
                return 15, b''
            self.offered = bytes(a)
            return 0, b''
        if op == hl.KEY_CHALLENGE:
            if self.offered is not None:
                self.polls += 1
                if self.outcome and self.polls >= self.accept_after:
                    if self.outcome == 'accept':
                        self.key, self.gen = self.offered, (self.gen + 1) & 0xFF
                        self.session = 0 if self.session == 6 else self.session
                    self.offered = None
                if self.offered is not None:
                    return 0, [2, self.gen]
            if self.wrong >= 5:
                return 0, [3, self.gen]
            if self.key is None:
                return 0, [0, self.gen]
            self.made += 1
            self.challenge = hashlib.sha256(b'challenge %d' % self.made).digest()[:16]
            return 0, [1, self.gen] + list(self.challenge)
        if op == hl.KEY_ANSWER:
            if len(a) != 32:
                return 4, b''
            if self.challenge is None:
                return 7, b''
            ch, self.challenge = self.challenge, None
            if hmac.compare_digest(bytes(a), hmac.new(self.key, b'WBHL-KEY1' + ch, hashlib.sha256).digest()):
                self.session = 6
                return 0, [6]
            self.wrong += 1
            return 15, [max(0, 5 - self.wrong)]
        if op == hl.PSOC_OPEN:
            return 0, struct.pack('<BBBBIH', 2 if self.session == 6 else 1, 1, 0 if self.session == 6 else 15,
                                  1, 0, 0)
        return (0, b'') if self.session in (2, 5, 6) else (2, b'')


KEY = 'waffle-key-0001'
# HMAC-SHA256 under KEY over "WBHL-KEY1" and the bytes 00 to 0F
KEY_MAC = 'bbe01dbc86c136dd3169830876009a46546aed4caa39bb01fc1437de1bb03731'


class TrustedKey(unittest.TestCase):
    """S-10c.138 - S-10c.140 from the tool's side."""

    def run_quiet(self, fn, *a):
        buf = io.StringIO()
        with contextlib.redirect_stdout(buf):
            rc = fn(*a)
        return rc, buf.getvalue()

    def test_mac_layout(self):
        ch = bytes(range(16))
        want = hmac.new(KEY.encode(), b'WBHL-KEY1' + ch, hashlib.sha256).digest()
        self.assertEqual(want.hex(), KEY_MAC)
        self.assertEqual(hl.key_mac(KEY, ch), want)
        self.assertEqual(hl.key_mac(KEY.encode(), ch), want)
        self.assertEqual(len(want), 32)
        for bad in ('short', 'x' * 33, 'tab\there-key', 'caf\u00e9-key-01'):
            with self.assertRaises(SystemExit):
                hl.key_bytes(bad)
        self.assertEqual(hl.key_bytes(' ' * 8 + '~' * 24), b' ' * 8 + b'~' * 24)

    def test_session_name(self):
        self.assertEqual(hl.SESSIONS[6], 'trusted')
        self.assertIn('trusted', hl.APPROVED)
        u = KeyUnit(key=KEY.encode())
        c = hl.Client(u)
        self.assertEqual(c.authenticate(KEY), 'trusted')
        rc, out = self.run_quiet(hl.command, c, ['session'])
        self.assertEqual((rc, out), (0, 'trusted\n'))
        # APPROVE in a trusted session: 6 at once, no screen
        self.assertEqual(c.approve(0.3), 'trusted')
        info = bytes(14) + struct.pack('<H', 0x0100) + bytes(8)
        self.assertTrue(hl.info_record(info)['trusted_key'])
        self.assertFalse(hl.info_record(bytes(24))['trusted_key'])

    def test_offer_saved(self):
        u = KeyUnit(accept_after=3)
        c = hl.Client(u)
        self.assertTrue(c.offer_key(KEY, 5.0, every=0))
        self.assertEqual(u.key, KEY.encode())
        # the gen read first, then the offer, then polls while it shows; no answer is sent
        self.assertEqual(u.requests, [hl.KEY_CHALLENGE, hl.KEY_OFFER] + [hl.KEY_CHALLENGE] * 3)
        # a key set before, the gen wrapping: saved all the same
        u = KeyUnit(key=b'the-older-key', gen=255)
        self.assertTrue(hl.Client(u).offer_key(KEY, 5.0, every=0))
        self.assertEqual((u.key, u.gen, u.wrong), (KEY.encode(), 0, 0))
        # the command line, without printing the key
        u = KeyUnit()
        rc, out = self.run_quiet(hl.command, hl.Client(u), ['key-offer', KEY, '5'])
        self.assertEqual(rc, 0)
        self.assertIn('key saved', out)
        self.assertNotIn(KEY, out)
        self.assertNotIn(hl.KEY_ANSWER, u.requests)

    def test_offer_canceled(self):
        self.assertFalse(hl.Client(KeyUnit(outcome='cancel')).offer_key(KEY, 5.0, every=0))
        # canceled over a key set before: the gen alone tells, so no strike
        u = KeyUnit(key=b'the-older-key', outcome='cancel', gen=7)
        self.assertFalse(hl.Client(u).offer_key(KEY, 5.0, every=0))
        self.assertEqual((u.key, u.wrong, u.gen), (b'the-older-key', 0, 7))
        self.assertNotIn(hl.KEY_ANSWER, u.requests)
        # no answer on the unit within the wait
        with self.assertRaises(hl.KeyRefused) as e:
            hl.Client(KeyUnit(outcome=None)).offer_key(KEY, 0.05, every=0)
        self.assertEqual(e.exception.state, 'offered')
        rc, out = self.run_quiet(hl.command, hl.Client(KeyUnit(outcome='cancel')), ['key-offer', KEY, '5'])
        self.assertEqual(rc, 1)
        self.assertIn('not saved: canceled on the unit', out)

    def test_offer_refused(self):
        u = KeyUnit(screen=False)
        with self.assertRaises(SystemExit) as e:
            hl.command(hl.Client(u), ['key-offer', KEY])
        self.assertIn('7 Trusted key', str(e.exception))
        self.assertNotIn(KEY, str(e.exception))
        self.assertEqual(u.requests, [hl.KEY_CHALLENGE, hl.KEY_OFFER])
        with self.assertRaises(SystemExit):     # checked before anything is sent
            hl.Client(u).key_offer('short')
        self.assertEqual(u.requests, [hl.KEY_CHALLENGE, hl.KEY_OFFER])

    def test_auth(self):
        u = KeyUnit(key=KEY.encode())
        c = hl.Client(u)
        with self.assertRaises(hl.HostLinkError) as e:
            c.mkdir('/yaffs2/d')
        self.assertEqual(e.exception.status, 2)
        c.key = KEY
        rc, out = self.run_quiet(hl.command, c, ['auth'])
        self.assertEqual((rc, out), (0, 'trusted\n'))
        self.assertEqual(u.requests[-2:], [hl.KEY_CHALLENGE, hl.KEY_ANSWER])
        c.mkdir('/yaffs2/d')
        # no key stored: refused before any answer
        c = hl.Client(KeyUnit())
        with self.assertRaises(hl.KeyRefused) as e:
            c.authenticate(KEY)
        self.assertEqual(e.exception.state, 'none')

    def test_auth_refused(self):
        u = KeyUnit(key=KEY.encode())
        c = hl.Client(u)
        for left in (4, 3, 2, 1, 0):
            with self.assertRaises(hl.KeyRefused) as e:
                c.authenticate('not-the-key')
            self.assertEqual(e.exception.tries_left, left)
        self.assertIn('locked until restart', str(e.exception))
        # locked: no challenge, the right key too
        with self.assertRaises(hl.KeyRefused) as e:
            c.authenticate(KEY)
        self.assertEqual(e.exception.state, 'locked')
        self.assertEqual(u.session, 0)
        # a challenge is used up by any answer
        u = KeyUnit(key=KEY.encode())
        c = hl.Client(u)
        state, gen, ch = c.key_challenge()
        self.assertEqual((state, gen, len(ch)), ('ready', 0, 16))
        with self.assertRaises(hl.KeyRefused):
            c.answer('not-the-key', ch)
        with self.assertRaises(hl.HostLinkError) as e:
            c.answer(KEY, ch)
        self.assertEqual(e.exception.status, 7)

    def test_key_option(self):
        def main(argv, unit, env=None):
            old = os.environ.pop('WB_HOST_KEY', None)
            if env:
                os.environ['WB_HOST_KEY'] = env
            try:
                return self.run_quiet(hl.main, ['hostlink.py'] + argv, lambda port: hl.Client(unit))
            finally:
                os.environ.pop('WB_HOST_KEY', None)
                if old is not None:
                    os.environ['WB_HOST_KEY'] = old

        u = KeyUnit(key=KEY.encode())
        self.assertEqual(main(['--key', KEY, 'mkdir', '/yaffs2/d'], u)[0], 0)
        self.assertEqual(u.requests, [hl.KEY_CHALLENGE, hl.KEY_ANSWER, hl.MKDIR])
        u = KeyUnit(key=KEY.encode())
        self.assertEqual(main(['--port', '/dev/null', 'mkdir', '/yaffs2/d'], u, env=KEY)[0], 0)
        self.assertEqual(u.requests, [hl.KEY_CHALLENGE, hl.KEY_ANSWER, hl.MKDIR])
        # --key wins over the environment
        u = KeyUnit(key=KEY.encode())
        self.assertEqual(main(['--key', KEY, 'session'], u, env='another-key')[1], 'trusted\n')
        # a wrong key stops the tool before the command
        u = KeyUnit(key=KEY.encode())
        rc, out = main(['mkdir', '/yaffs2/d'], u, env='another-key')
        self.assertEqual(rc, 1)
        self.assertIn('4 tries left', out)
        self.assertNotIn('another-key', out)
        self.assertEqual(u.requests, [hl.KEY_CHALLENGE, hl.KEY_ANSWER])
        # auth and key-offer take the key themselves: one answer, no answer before the offer
        u = KeyUnit(key=KEY.encode())
        self.assertEqual(main(['auth'], u, env=KEY), (0, 'trusted\n'))
        self.assertEqual(u.requests, [hl.KEY_CHALLENGE, hl.KEY_ANSWER])
        u = KeyUnit(accept_after=1)
        self.assertEqual(main(['key-offer'], u, env=KEY)[0], 0)
        self.assertEqual(u.requests[:2], [hl.KEY_CHALLENGE, hl.KEY_OFFER])
        self.assertEqual(u.key, KEY.encode())

    def test_psoc_without_countdown(self):
        u = KeyUnit(key=KEY.encode())
        c = hl.Client(u)
        c.authenticate(KEY)
        rc, out = self.run_quiet(hl.command, c, ['psoc-open', '5'])
        self.assertEqual(rc, 0)
        self.assertNotIn('counts down', out)
        self.assertIn('open', out)


@unittest.skipUnless(LIB, 'no C compiler')
class DevPut(unittest.TestCase):
    """testos_mon.py's dev-put and dev-get, by the host link on the monitor's port."""

    def setUp(self):
        self.unit = hl_sim.Unit(LIB)
        a, self.b = socket.socketpair()
        self.mon = type('Mon', (), {'fd': a.fileno()})()
        self.keep = a
        self.t = threading.Thread(target=self.serve, daemon=True)
        self.t.start()

    def tearDown(self):
        self.keep.close()
        self.b.close()

    def serve(self):
        try:
            while True:
                d = self.b.recv(4096)
                if not d:
                    return
                self.b.sendall(self.unit.feed(d))
        except OSError:
            return

    def test_put_and_get(self):
        with tempfile.NamedTemporaryFile(delete=False) as f:
            f.write(b'an os image' * 50)
        try:
            self.assertEqual(testos_mon.host_file(self.mon, 'dev-put', [f.name]), 0)
            self.assertEqual(self.unit.file('/yaffs2/os.ldr'), b'an os image' * 50)
            self.assertEqual(testos_mon.host_file(self.mon, 'dev-get', []), 0)
            self.assertEqual(testos_mon.host_file(self.mon, 'dev-put', [f.name, '--as', 'x.ldr']), 0)
            self.assertIsNotNone(self.unit.file('/yaffs2/x.ldr'))
        finally:
            os.unlink(f.name)

    def test_refused(self):
        self.unit.answer = 3
        with self.assertRaises(SystemExit):
            testos_mon.host_file(self.mon, 'dev-get', [])


if __name__ == '__main__':
    unittest.main()
