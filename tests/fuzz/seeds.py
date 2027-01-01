# SPDX-License-Identifier: GPL-2.0-or-later
"""Write the fuzzers' seed corpora.

    python3 -I tests/fuzz/seeds.py OUTDIR

OUTDIR/<fuzzer>/ receives inputs in each fuzzer's format (tests/fuzz/
fuzz_*.c) made from tests/oracle/: the S-12 volumes from its generator, the
zips and package signatures of S-11, deflate streams, and for the bootloader's
own parsers the requests, messages and transfers of their vectors as steps.
The inputs of past findings, kept in tests/fuzz/regressions/<fuzzer>/, are
copied in as they are.
"""

import hashlib
import io
import json
import os
import struct
import sys
import zipfile
import zlib

TOP = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
SPEC = os.path.join(TOP, 'tests', 'oracle')
REGRESSIONS = os.path.join(TOP, 'tests', 'fuzz', 'regressions')
sys.path.insert(0, SPEC)
sys.path.insert(0, os.path.join(SPEC, 'S-12-filesystems'))

import gen_vectors as s12  # noqa: E402
from conformance.images import p224, tfw  # noqa: E402

FAT_BACKED = 16384 * 512          # fuzz_fatfs.c: BACKED_SECTORS
YAFFS_CHUNKS = 8 * 128            # fuzz_yaffs2.c: CHUNKS


def put(out, name, data):
    os.makedirs(os.path.dirname(os.path.join(out, name)), exist_ok=True)
    with open(os.path.join(out, name), 'wb') as f:
        f.write(data)


def fat_seed(disk):
    """The disk's first sectors, up to the last one written that fuzz_fatfs keeps."""
    last = max((n for n in disk.units if (n + 1) * disk.unit <= FAT_BACKED), default=-1)
    return disk.to_bytes()[:(last + 1) * disk.unit]


def yaffs_seed(img):
    """fuzz_yaffs2's records for every written chunk of a yaffs2 image."""
    out = bytearray()
    for n in sorted(img.units):
        if n >= YAFFS_CHUNKS:
            continue
        chunk = img.units[n]
        data = chunk[:-16].rstrip(b'\0')
        out += struct.pack('<HH', n, len(data)) + data + chunk[-16:]
    return bytes(out)


def vectors(*path):
    with open(os.path.join(SPEC, *path), encoding='utf-8') as f:
        return json.load(f)


# ---- fuzz_hostlink.c: a step is its kind and its fields ----

HL_APPROVE, HL_APPROVED = b'\x02', bytes([9, 0])
HL_ALL_ON, HL_NO_HOLD = bytes([10, 0xE1]), bytes([10, 0xE7])


def hl(request):
    """A request as sent: the vectors leave its tag out."""
    request = request[:1] + b'\x01' + request[1:]
    return bytes([0, len(request)]) + request


def hl_put(path, data):
    return bytes([6, len(path)]) + path + struct.pack('<H', len(data)) + data


def hostlink_seeds(out):
    access = vectors('S-10c-host-commands', 'vectors', 'hostlink_access.json')['access']
    requests = [hl(bytes.fromhex(a['request'])) for a in access]
    held = hl(HL_APPROVE) + HL_APPROVED
    for n, a in enumerate(access):
        name = a['name'].lower().replace(' ', '_').replace('/', '-')
        put(out, 'hostlink/%02d_%s' % (n, name), requests[n] + held + requests[n])
    put(out, 'hostlink/all', held + b''.join(requests))
    put(out, 'hostlink/all_no_hold', HL_NO_HOLD + hl(HL_APPROVE) + b''.join(requests))
    for root in (b'/yaffs2', b'/user'):
        name = root[1:].decode()
        a, b, d = root + b'/a.txt', root + b'/a longer name.txt', root + b'/new'
        put(out, 'hostlink/files_%s' % name, held + hl(b'\x18' + d) + hl_put(a, b'text' * 100) +
            hl_put(a, b'') + hl(b'\x11\0\0' + root) + hl(b'\x12' + struct.pack('<IB', 3, 0) + a) +
            hl(b'\x13' + a) + hl(b'\x19' + a + b'\0' + b) + hl(b'\x10' + b) +
            hl(b'\x19' + b + b'\0' + d + b'/b.txt') + hl(b'\x17' + d) + hl(b'\x17' + d + b'/b.txt') +
            hl(b'\x17' + d))
        # a put left open: a rename beside it, one that fails, the session's end
        half = hl(b'\x14' + struct.pack('<I', 900) + bytes(32) + a) + \
            hl(b'\x15' + struct.pack('<I', 0) + b'x' * 224)
        put(out, 'hostlink/half_%s' % name, held + half + hl(b'\x19' + a + b'\0' + b) + half +
            bytes([15, 0, 8]) + hl(b'\x15' + struct.pack('<I', 224) + b'y' * 10) + half + hl(b'\x03'))
    put(out, 'hostlink/user_long_name', held + hl(b'\x11\0\0/user/tapes') +
        hl(b'\x12' + struct.pack('<IB', 1400, 200) + b'/user/tapes/one with a long name.aif') +
        hl(b'\x19/user/tapes/one with a long name.aif\0/user/tapes/ONEWIT~1.AIF'))
    # paths to refuse, as every kind of call names them
    bad = [b'/yaffs2/..', b'/yaffs2/../os', b'/yaffs2/.', b'/yaffs2/a/../b', b'/yaffs2//a', b'/yaffs2/a/', b'/',
           b'/etc', b'/yaffs2x', b'/yaffs2/a\\b', b'/user/..', b'/user/a:b', b'/yaffs2/' + b'p' * 186]
    put(out, 'hostlink/paths', held + b''.join(
        hl(b'\x18' + p) + hl(b'\x10' + p) + hl(b'\x11\0\0' + p) + hl_put(p, b'x') +
        hl(b'\x19/yaffs2/logs/boot.log\0' + p) for p in bad))
    # listings that fill their replies, from each place
    for root in (b'/yaffs2', b'/user'):
        names = [b'a', b'b' * 100, b'c' * 100, b'dd', b'e' * 180, b'f', b'g']
        put(out, 'hostlink/lists_%s' % root[1:].decode(), held + b''.join(hl(b'\x18' + root + b'/' + n) for n in names) +
            b''.join(hl(b'\x11' + bytes([k, 0]) + root) for k in range(10)))
    image = bytes([7]) + struct.pack('<H', 600) + b'\xAD' * 600
    put(out, 'hostlink/ram', held + image + hl(b'\x20\x07') + bytes([14, 3, 100]) + image +
        bytes([7]) + struct.pack('<H', 5) + b'\xFF' * 5)
    key = bytes([10, 0xE5]) + hl(b'\x07bench key') + bytes([13])
    put(out, 'hostlink/key', key + bytes([8]) + b''.join(requests) + hl(b'\x08') +
        hl(b'\x09' + bytes(32)) * 6 + bytes([8, 13, 8]))
    psoc = bytes([12, 20]) + hl(b'\x31abc') + bytes([12, 255, 12, 255]) + hl(b'\x31') + hl(b'\x32')
    put(out, 'hostlink/psoc', hl(b'\x30\x01') + bytes([11, 90, 11, 90]) + psoc)
    put(out, 'hostlink/psoc_held', bytes([10, 0xE9]) + held + hl(b'\x30\0') + bytes([11, 0]) + psoc +
        hl(b'\x34'))
    put(out, 'hostlink/psoc_reset', hl(b'\x34') + bytes([11, 200, 11, 60, 11, 60, 12, 0x40]))
    put(out, 'hostlink/off', held + hl(b'\x05\x07\0') + hl(b'\0') + hl(b'\x04') + HL_ALL_ON + hl(b'\x04'))


# ---- fuzz_mtp.c: a step is its kind and its fields ----

MTP_CODES = [0x1001, 0x1002, 0x1003, 0x1004, 0x1005, 0x1006, 0x1007, 0x1008, 0x1009, 0x100B, 0x100C,
             0x100D, 0x100E, 0x1014, 0x1015, 0x1016, 0x1019, 0x101B, 0x9801, 0x9802, 0x9803, 0x9804,
             0x9805, 0x9810, 0x9811, 0x95C2]          # fuzz_mtp.c: codes


def mtp_param(v):
    """A parameter in param()'s form: a handle below 0xC0 is itself."""
    return bytes([v]) if 0 <= v < 0xC0 else b'\xC7' + struct.pack('<I', v & 0xFFFFFFFF)


def mtp_op(code, params=(), data=b''):
    shape = len(params) | 31 << 3
    if code in MTP_CODES:
        head = bytes([7, MTP_CODES.index(code), shape])
    else:
        head = bytes([7, 0xF0, shape]) + struct.pack('<H', code)
    return head + b''.join(mtp_param(p) for p in params) + struct.pack('<H', len(data)) + data


def mtp_string(text):
    return bytes([len(text)]) + text.encode('latin-1')


def mtp_send(name, size, parent=0xFFFFFFFF, folder=False, extra=None):
    shape = 1 | (2 if folder else 0) | (4 if extra is not None else 0)
    return bytes([1, shape]) + struct.pack('<H', size) + mtp_param(parent) + mtp_string(name) + \
        mtp_string('') + mtp_string('20250102T030405') + (bytes([extra]) if extra is not None else b'')


def mtp_rename(handle, name):
    return b'\x02' + mtp_param(handle) + mtp_string(name)


def mtp_seeds(out):
    sweep = []
    for case in vectors('S-10b-mtp', 'vectors', 'transcripts.json')['session_open_close']:
        sweep.append(mtp_op(case['op'], case['args']))
    put(out, 'mtp/session', b'\0\xFF' + b''.join(sweep))
    every = b''.join(mtp_op(c, (1, 0, 0)) for c in MTP_CODES)
    for shape in range(16):
        put(out, 'mtp/every_%02d' % shape, bytes([shape, 40]) + every)
    store, top = 0x00010001, 0xFFFFFFFF
    reads = mtp_op(0x1007, (store, 0, top)) + mtp_op(0x1008, (4,)) + mtp_op(0x1009, (4,)) + \
        mtp_op(0x1009, (3,)) + mtp_op(0x101B, (4, 100, 300)) + mtp_op(0x9805, (top, 0, top, 0, 0)) + \
        mtp_op(0x9805, (2, 0, 0xDC07, 0, 1)) + mtp_op(0x9803, (4, 0xDC07)) + \
        mtp_op(0x9802, (0xDC07, 0x3000)) + mtp_op(0x1014, (0x5011,)) + mtp_op(0x1015, (0x5011,))
    writes = mtp_send('new.bin', 700) + mtp_send('made', 0, folder=True) + mtp_send('in.wav', 5000, 2) + \
        mtp_send('same.bin', 9, extra=3) + mtp_rename(4, 'renamed.txt') + \
        mtp_op(0x1019, (4, store, 2)) + mtp_op(0x1019, (2, store, 7)) + mtp_op(0x100B, (2,)) + \
        mtp_op(0x9804, (3, 0xDC09), b'\x10' + '20240229T235959\0'.encode('utf-16-le')) + \
        mtp_op(0x1016, (0x5011,), b'\x10' + '20260102T030405\0'.encode('utf-16-le'))
    put(out, 'mtp/props', b'\0\xFF' + b''.join(
        mtp_op(op, (code, 0x3001)) for op in (0x1014, 0x1015, 0x1016, 0x9802) for code in (0x5001, 0x5011, 0x5002)) +
        b''.join(mtp_op(0x9802, (0xDC00 + k, 0x3000)) for k in (1, 2, 3, 4, 5, 7, 8, 9, 0x0B, 0x41, 0x44)) +
        b''.join(mtp_op(op, (1, 0x00010001, 0)) for op in (0x100B, 0x1019)) + mtp_rename(1, 'found'))
    for shape in (0, 2, 4, 8):
        put(out, 'mtp/reads_%d' % shape, bytes([shape, 60]) + reads)
        put(out, 'mtp/writes_%d' % shape, bytes([shape, 60]) + writes + reads)
    put(out, 'mtp/failures', b'\0\x40' + b''.join(
        bytes([5, k, k & 1]) + step for k in range(6)
        for step in (mtp_send('f%d.bin' % k, 9000), mtp_op(0x100B, (2,)), mtp_rename(4, 'r%d' % k))))
    names = [chr(65 + k) * 90 for k in range(4)]
    put(out, 'mtp/names', b'\x02\x20' + b''.join(mtp_send(n, 1) for n in names) +
        b''.join(mtp_rename(4, n[:k * 7 + 1]) for k, n in enumerate(names * 3)))
    put(out, 'mtp/deep', b'\x08\xFF' + mtp_op(0x1019, (4, 0x00010001, 15)) +
        mtp_op(0x1019, (5, 0x00010001, 2)) + mtp_rename(5, 'd' * 250) + mtp_send('x' * 255, 3, 12))
    # a folder into one beneath it, and into itself; /a is 2, the chain of folders 4 and up
    put(out, 'mtp/beneath', b'\x08\xFF' + b''.join(mtp_op(0x1019, (a, store, b))
                                                 for a in range(1, 10) for b in range(1, 10)) + reads)
    # a file cut short: by a Cancel, by a bus reset
    info = mtp_send('cut.bin', 600)
    half = struct.pack('<IHHI', 612, 2, 0x100D, 9) + b'z' * 500
    command = struct.pack('<IHHI', 12, 1, 0x100D, 9)
    for end, what in ((b'\x03\x01', 'cancel'), (b'\x04\x01', 'reset')):
        put(out, 'mtp/cut_%s' % what, b'\0\xFF' + info + b'\0' + struct.pack('<H', len(command)) + command +
            b'\0' + struct.pack('<H', len(half)) + half + end + reads)
    for case in vectors('S-10b-mtp', 'vectors', 'writes.json')['scripts']:
        steps = b''
        for s in case['steps']:
            params = [p if isinstance(p, int) else 2 for p in s['params']]
            data = bytes.fromhex(s['data']) if isinstance(s.get('data'), str) else \
                bytes(min(s['data']['len'], 600)) if s.get('data') else b''
            step = mtp_op(s['op'], params, data)
            if len(steps) + len(step) < 2000:       # long inputs make every run slow
                steps += step
        put(out, 'mtp/script_%s' % case['name'], b'\0\xFF' + steps)


# ---- fuzz_msc.c ----

def msc_command(cdb, shape=0, when=0, what=0, length=b'\xFF'):
    """A command step: its shape, the event in its data phase, its CDB and expected length."""
    return bytes([3, shape, when, what]) + cdb + (length if shape >> 1 & 3 or cdb[0] not in
                                                  (0x08, 0x0A, 0x28, 0x2A, 0xA8, 0xAA) else b'')


def msc_rw(op, lba, blocks):
    return struct.pack('>BBIBHB', op, 0, lba, 0, blocks, 0)


def msc_seeds(out):
    steps = []
    for n, case in enumerate(vectors('S-10a-usb-msc', 'vectors', 'scsi.json')['offered']):
        cdb = bytes.fromhex(case['cdb'])
        if cdb[0] in (0x28, 0x2A, 0x2F):
            cdb = cdb[:2] + b'\0\0' + cdb[4:]      # a smaller disk
        steps.append(msc_command(cdb))
        put(out, 'msc/%02d' % n, b'\1' + steps[0] + steps[-1] * 2)
    put(out, 'msc/all', b'\1' + b''.join(steps))
    ready, write, read = steps[0], msc_rw(0x2A, 5, 24), msc_rw(0x28, 5, 24)
    put(out, 'msc/write_read', b'\0' + ready + msc_command(write) + msc_command(read) +
        msc_command(msc_rw(0x2A, 127, 1)) + msc_command(msc_rw(0x28, 0, 128)))
    put(out, 'msc/ends', b'\0' + ready + b''.join(
        msc_command(msc_rw(op, lba, n))
        for op in (0x28, 0x2A, 0x2F) for lba, n in ((127, 1), (127, 2), (128, 0), (128, 1), (0, 129), (0xFFFFFFFF, 1))))
    for name, what in (('offer', 0), ('scan', 2), ('own_write', 3), ('bad_disk', 4), ('bus_reset', 6),
                       ('recovery', 7)):
        put(out, 'msc/during_%s' % name, b'\0' + ready + msc_command(write, 0, 2, what) +
            bytes([1, 0]) + ready + msc_command(read, 0, 2, what) + ready + msc_command(read))
    put(out, 'msc/ends_early', b'\0' + ready + msc_command(write, 0, 2, 0xE0) + msc_command(read) +
        msc_command(write, 0, 1, 0xC0))
    # BOT 1.0 6.7: each direction and length against the command's own
    cases = [msc_command(c, shape, 0, 0, struct.pack('<H', length))
             for c in (bytes(6), write, read, b'\x12\0\0\0\x24\0', b'\x15\0\0\0\x10\0')
             for shape in (2, 3) for length in (0, 512, 100, 24 * 512, 30 * 512)]
    for k in range(0, len(cases), 10):
        put(out, 'msc/cases_%d' % k, b'\0' + ready + b''.join(cases[k:k + 10]))
    bad = bytes([0]) + struct.pack('<H', 31) + b'USBX' + bytes(27)
    put(out, 'msc/refused', b'\0' + ready + bad + b'\0' + ready + bad + b'\1' + bytes([2, 0, 0xFF]) +
        bytes([2, 3, 0xFE]) + ready)
    put(out, 'msc/short_cdb', b'\0' + ready + msc_command(read, 8 | 6 << 4))


# ---- fuzz_link.c: a step's first byte is its link (0 to 4) and 5 times its kind ----

def link_bytes(link, data):
    return b''.join(bytes([link, len(data[i:i + 255])]) + data[i:i + 255] for i in range(0, len(data), 255))


def link_frame(link, route, ident, payload):
    return bytes([link + 10, route, 7, ident, len(payload)]) + payload


def link_seeds(out):
    frames = b''
    for case in vectors('S-06-framing', 'vectors', 'receive.json')['vectors']:
        wire = bytes.fromhex(case['wire'])
        frames += link_bytes(1, wire)
        put(out, 'link/%s' % case['name'], b'\0' + link_bytes(1, wire) + link_frame(1, 0x21, 1, b'after'))
    put(out, 'link/all', b'\0' + frames[:3000])
    # the shortest frames with no delimiter, the first one's last byte with eight whole ones after it
    short = bytes.fromhex('0241020102a8')
    put(out, 'link/no_delimiters', b'\x1F' + link_bytes(1, short[:5]) + link_bytes(1, short[5:] + short * 8) +
        link_bytes(1, short * 12))
    put(out, 'link/long_partial', b'\0' + link_bytes(1, b'\xFF\x21\x07\x7C\xF9' + b'z' * 240) +
        link_frame(1, 0x21, 1, b'after') + link_bytes(1, b'\xFF\x24' + b'z' * 250) + link_frame(1, 0x21, 1, b'after'))
    put(out, 'link/paced', b'\x1F' + bytes([35 + 1, 3, 255]) + frames[:3000] + bytes([41, 1, 41, 0]) * 8)
    for link in range(5):
        put(out, 'link/routes_%d' % link, b'\0' + b''.join(
            link_frame(link, 0x20 | dst, 0x7C, bytes(dst)) for dst in range(16)) +
            bytes([35 + link, 7, 2]) + link_frame(link, 0x25, 1, b'no room'))
    longest = bytes(range(249))
    put(out, 'link/longest', b'\x80' + link_frame(1, 0x24, 0x7C, longest) + link_frame(0, 0x21, 1, longest))
    put(out, 'link/requests', b'\0' + b''.join(bytes([20 + 2, b, 3]) + b'abc' for b in range(1, 12)) +
        bytes([45, 9, 2]) + b'hi' + bytes([20 + 2, 200, 0]))
    put(out, 'link/raw', b'\0' + link_bytes(1, b'\x09\x21\x07') + bytes([26, 1, 9]) +
        link_bytes(1, b'raw\0bytes') + bytes([26, 1, 4, 26, 0, 0, 31, 1]) + link_frame(1, 0x21, 1, b'framed'))


# ---- fuzz_hostcmd.c ----

def cmd_frame(link, route, ident, payload):
    return bytes([0, link, route, ident, len(payload)]) + payload


def cmd_te(cmd, payload, flags=0x60):
    return bytes([2, flags, cmd, len(payload)]) + payload


def hostcmd_seeds(out):
    links = {'cdc': 0, 'midi': 1, 'psoc': 2, 'nordic': 3}
    for name in ('commands.json', 'coprocessor.json'):
        for case in vectors('S-10c-host-commands', 'vectors', name).get('vectors', []):
            frames = [f for s in case.get('script', {}).get('steps', []) for f in s.get('inject', [])]
            link, steps = links.get(case.get('link'), 0), b''
            for f in frames:
                route, ident, data = int(f['route'], 16), int(f['id'], 16), bytes.fromhex(f['payload'])
                steps += cmd_frame(link, route, ident, data)
                if link == 1:
                    steps += bytes([4, route, ident, len(data)]) + data
            if steps:
                put(out, 'hostcmd/%s_%s' % (case.get('link'), case['name']), b'\0' + steps[:3000])
    for case in vectors('S-10c-host-commands', 'vectors', 'sysex.json')['vectors']:
        steps = b''
        for s in case['steps']:
            if 'host' in s:
                m = bytes.fromhex(s['host'])[:1199]
                steps += b'\x06' + struct.pack('<H', len(m)) + m
        put(out, 'hostcmd/sysex_%s' % case['name'], b'\0' + steps[:3000])
    for case in vectors('S-10c-host-commands', 'vectors', 'usbmidi.json')['receive']:
        packets = bytes.fromhex(case['packets'])[:1020]
        put(out, 'hostcmd/usb_%s' % case['name'], b'\0' + bytes([5, len(packets) // 4]) + packets)
    begin = bytes.fromhex('020001000200030004000008400000000fa0')
    dfu = cmd_te(3, b'\1') + cmd_te(3, begin) + cmd_te(3, b'\3\0' + b'data' * 30) + \
        cmd_te(3, b'\3\1' + b'more' * 30) + cmd_te(3, b'\4') + cmd_te(3, b'\5')
    upload = cmd_frame(0, 0x21, 0x0D, begin) + cmd_frame(0, 0x21, 0x0D, b'\3' + b'data' * 30) + \
        cmd_frame(0, 0x21, 0x0D, b'\5')
    for n in range(0, 32, 5):
        put(out, 'hostcmd/ends_%d' % n, b'\0' + bytes([8, 0, n]) + dfu + upload)
    for gate in (1, 3, 5, 0x20, 0x40, 0x80):
        put(out, 'hostcmd/switch_%02x' % gate, bytes([gate & 1]) + dfu[:60] + bytes([8, gate, 0]) + dfu + upload +
            cmd_frame(0, 0x21, 0x0D, b'\x19') + cmd_te(1, b'') + cmd_te(2, bytes(242)))
    # the consent, or the option, gone between a transfer's messages
    for name, steps in (('dfu', [cmd_te(3, begin), cmd_te(3, b'\3\0data'), cmd_te(3, b'\4'), cmd_te(3, b'\5')]),
                        ('upload', [cmd_frame(0, 0x21, 0x0D, p) for p in (begin, b'\3data', b'\5', b'\x18')]),
                        ('metadata', [cmd_frame(0, 0x21, 7, b'\xCA\xFE\xBA\xBE'),
                                      cmd_frame(0, 0x21, 0x0B, b'serial:AB123456;sku_variant:5;factory:2')])):
        for at in range(len(steps)):
            for gate in (1, 8):
                put(out, 'hostcmd/gone_%s_%d_%d' % (name, at, gate), b'\0' + b''.join(steps[:at]) +
                    bytes([8, gate, 0]) + steps[at] + bytes([8, 0, 0]) + b''.join(steps[at:]))
    head = b'\xF0\0\x20\x76\x21\x66'
    for n in (584, 585, 586, 1100):
        m = head + bytes([2]) * n + b'\xF7'
        put(out, 'hostcmd/carrier_%d' % n, b'\0\6' + struct.pack('<H', len(m)) + m)
    put(out, 'hostcmd/long', b'\0' + cmd_te(3, begin) + bytes([7, 0x60]) + struct.pack('<H', 90) + b'\3\0ab' +
        bytes([7, 0x60]) + struct.pack('<H', 99) + b'\3\1ab')
    put(out, 'hostcmd/progress', b'\0' + bytes([9, 20]) + struct.pack('<I', 300) + b'[a label of 20 byte]' +
        bytes([9, 0]))


# ---- fuzz_package.c ----

def package_seeds(out):
    ks = tfw.test_key_set()
    file, in_place, mended, option, command = 1, 4, 8 | 16 | 32, 64, 128
    for name, unit in (('packages.json', 4 | 8), ('packages_1f.json', 1 | 4 | 8)):
        for case in vectors('S-11-packages', 'vectors', name)['cases']:
            with open(os.path.join(SPEC, 'S-11-packages', 'vectors', case['file']), 'rb') as f:
                data = f.read()
            sw = (file if case['form'] == 'file' else 0) | (option if case['unit']['option'] else 0) | \
                (command if case['link'] == 'cdc' else 0)
            keys = b''
            at = 0x84 if case['form'] == 'file' else 0x44
            if data[at:at + 1] in (b'\0', b'\1'):
                keys = ks.k1 if data[at] else ks.k0
            have = unit | (2 if keys else 0)
            put(out, 'package/%s%s' % ('1f_' if unit & 1 else '', case['case']),
                bytes([sw, have]) + keys + data)
            if case['expect']['reason'] is None:
                put(out, 'package/%sin_place_%s' % ('1f_' if unit & 1 else '', case['case']),
                    bytes([sw | in_place | mended, have]) + keys + data)
    for case in vectors('S-11-packages', 'vectors', 'zips.json')['cases']:
        zipped = bytes.fromhex(case['zip_hex'])
        if len(zipped) < 8192:
            put(out, 'package/zip_%s' % case['case'], b'\2\0' + zipped)
    put(out, 'package/zip_full', b'\2\x80' + zipped[:8192])
    # extra fields longer than the reader's own room, with and without a zip64 record at the end
    for name, last in (('long_extra', 0x7777), ('long_extra_zip64', 1)):
        b = io.BytesIO()
        with zipfile.ZipFile(b, 'w') as z:
            for member in ('firmware/firmware.version', 'firmware/blackfin/content/' + 'n' * 240):
                info = zipfile.ZipInfo(member, (1980, 1, 1, 0, 0, 0))
                info.extra = struct.pack('<HH', 0x7776, 1500) + bytes(1500) + struct.pack('<HH', last, 4) + bytes(4)
                z.writestr(info, b'1.0.0+0')
        put(out, 'package/zip_%s' % name, b'\2\0' + b.getvalue())


# ---- fuzz_recovery.c ----

def recovery_seeds(out):
    running_flag, trial, select, force = 1, 2, 4, 0x80
    write = {name: bytes([2, image, flags]) for name, image, flags in (
        ('plain', 1, 0), ('same', 0, 0), ('front', 2, 0), ('no_image', 3, 0), ('running', 1, running_flag),
        ('trial', 2, trial), ('select', 1, select), ('forced', 2, force), ('forced_running', 1, force | running_flag))}
    acts = {'act%d_%02x' % (a, f): bytes([5, a, f, 200]) for a in range(5) for f in (0, force)}
    for shape in range(0, 32):
        put(out, 'recovery/unit_%02d' % shape, bytes([shape]) + bytes([1, 1, 0, 1, 2, 0]) + write['plain'] +
            bytes([1, 2, 0]) + write['running'])
    for shape in (0, 2, 3, 6, 9, 12, 24, 25):
        for name, step in list(write.items()) + list(acts.items()):
            put(out, 'recovery/%s_%02d' % (name, shape), bytes([shape]) + step + bytes([1, 2, 0]) + step)
    for shape in (0, 1, 2, 3):
        # a write of the other slot that fails at its nth operation, then the running slot's
        for n in (1, 3, 8, 20, 40, 60):
            put(out, 'recovery/fails_%d_%d' % (shape, n), bytes([shape, 9, n << 1]) + write['plain'] +
                write['running'] + bytes([9, n << 1]) + write['running'] + write['plain'])
    put(out, 'recovery/stopped', b'\0' + bytes([2, 0x81, 0, 3, 8, 1, 2, 0x81, 0, 3, 8, 0]) + write['plain'])
    put(out, 'recovery/restart', b'\0' + bytes([1, 6, 0, 1, 6, 1, 0, 11, 9, 7, 9]) + write['plain'])
    put(out, 'recovery/raw', b'\0\0' + struct.pack('<H', 40) + b'WR\1\1\0\0' + bytes(34) + write['plain'])


def main():
    if len(sys.argv) != 2:
        sys.exit('usage: seeds.py OUTDIR')
    out = sys.argv[1]

    put(out, 'fatfs/fresh', fat_seed(s12.fresh_volume().build()))
    put(out, 'fatfs/populated', fat_seed(s12.populated_volume()[1]))
    for case in s12.HOST_CASES:
        put(out, 'fatfs/host_%s' % case['kind'], fat_seed(s12.host_volume(case)))

    for case in s12.YAFFS_CASES:
        img, _ = s12.yaffs_image(case)
        put(out, 'yaffs2/%s' % case['name'], yaffs_seed(img))
    put(out, 'yaffs2/trust', yaffs_seed(s12.trust_image(s12.yp())[0]))

    samples = [b'', b'hello, world\n' * 9, bytes(range(256)) * 40]
    for i, data in enumerate(samples):
        for mode, wbits in enumerate((-15, 15, 31)):
            c = zlib.compressobj(6, zlib.DEFLATED, wbits)
            put(out, 'inflate/%d_%d' % (i, mode), bytes([mode]) + c.compress(data) + c.flush())

    with open(os.path.join(SPEC, 'S-11-packages', 'vectors', 'zips.json')) as f:
        for case in json.load(f)['cases']:
            put(out, 'unzip/%s' % case['case'], bytes.fromhex(case['zip_hex']))

    ks = tfw.test_key_set()
    q0 = p224.pub_bytes(ks.q0)
    with open(os.path.join(SPEC, 'S-11-packages', 'vectors', 'packages.json')) as f:
        for case in json.load(f)['cases'][:20]:
            with open(os.path.join(SPEC, 'S-11-packages', 'vectors', case['file']), 'rb') as g:
                data = g.read()
            mofs = 0x80 if case['form'] == 'file' else 0x40
            mb = data[mofs:mofs + 0x300]
            if len(mb) < 0x300:
                continue
            seed = q0 + mb[0x14:0x30] + mb[0x34:0x50] + tfw.signed_digest(mb)
            put(out, 'p224/%s' % case['case'], seed)
    put(out, 'p224/abc', q0 + bytes(56) + hashlib.sha256(b'abc').digest())

    hostlink_seeds(out)
    hostcmd_seeds(out)
    mtp_seeds(out)
    msc_seeds(out)
    link_seeds(out)
    package_seeds(out)
    recovery_seeds(out)

    for fuzzer in sorted(os.listdir(REGRESSIONS)):
        for name in sorted(os.listdir(os.path.join(REGRESSIONS, fuzzer))):
            with open(os.path.join(REGRESSIONS, fuzzer, name), 'rb') as f:
                put(out, '%s/regression_%s' % (fuzzer, name), f.read())


if __name__ == '__main__':
    main()
