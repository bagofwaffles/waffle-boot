# SPDX-License-Identifier: GPL-2.0-or-later
"""S-03 model: the eMMC header parser, load rule and write rule, used to generate and check the vectors.
It models boot partition contents and the eMMC operations a bootloader issues; the user area is not modeled.
"""
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '..', 'conformance'))
from images import aes, emmc  # noqa: E402
from images.crc import crc32  # noqa: E402

SECTOR = 512
GROUP = 0x400                  # sectors per erase group (S-03.001)
OS_MAX = 0x800000              # S-03.042
WRITE_MIN = 10000              # S-03.051: length + 512 >= 10000
USER, BP1, BP2 = 0, 1, 2


# ---- the header and the eMMC (S-03.021-S-03.027), from images.emmc ----

n_sectors = emmc.n_sectors
pack_header = emmc.pack_header


def parse_header(b):
    """The reader's view of a header (emmc.parse_header): mode 'plain', 'encrypted' (format 2 or 3 with a
    nonzero encrypted byte: not loaded, S-03.048) or 'refused' (`format` above 3: fails the load, S-03.023,
    S-03.042)."""
    h = emmc.parse_header(b)
    if h['mode'] == 'open':
        h['mode'] = 'refused'
    return h


# ---- the stored form of an encrypted image (S-03.076) ----

SEALED_PIECE = 0x10000


def sealed_offsets(format, n):
    """The offsets of the region's n bytes that go through the cipher, in order: the rest is plaintext."""
    if format == 3:
        return [o for o in range(n) if o % 8 < 4]
    if format == 2:
        return [o for o in range(n) if o % SEALED_PIECE < 128]
    raise ValueError('format %d' % format)


def sealed(region, format, key, iv, encrypt, restart=False):
    """The region (whole sectors) encrypted or decrypted. One chain over all of it, or with restart one
    that starts again at every 64 KiB."""
    cbc = aes.cbc_encrypt if encrypt else aes.cbc_decrypt
    out = bytearray(region)
    offs = sealed_offsets(format, len(region))
    for piece in sorted({o // SEALED_PIECE for o in offs}) if restart else [None]:
        part = offs if piece is None else [o for o in offs if o // SEALED_PIECE == piece]
        for o, b in zip(part, cbc(key, iv, bytes(region[o] for o in part))):
            out[o] = b
    return bytes(out)


def ldr_header(flags_and_code, target, count, argument):
    h = bytearray(struct.pack('<IIII', 0xAD000000 | flags_and_code, target, count, argument))
    for b in bytes(h):
        h[2] ^= b
    return bytes(h)


def ldr_end(img, at):
    """Where the stream that goes on at `at` ends, past its FINAL block; None when it does not."""
    while at + 16 <= len(img):
        h = img[at:at + 16]
        code, _target, count, _argument = struct.unpack('<IIII', h)
        x = 0
        for b in h:
            x ^= b
        if h[3] != 0xAD or x or code & 15 != 4:
            return None
        at += 16 + (0 if code & 0x100 else count)
        if at > len(img):
            return None
        if code & 0x8000 and not code & 0x1000:
            return at
    return None


def open_sealed(region, format, key, length, crc):
    """(image, restarted) of an encrypted region without the chain's first vector, or None. A vector of
    zeros spoils the first 16 joined bytes alone; the image's first two headers, which hold them, are made
    again, and the header's CRC says which way was right."""
    raw = sealed(region, format, key, bytes(16), False)
    if format == 2:
        heads = [ldr_header(0x5004, 0x11A00000, 0, length - 16)]
    else:
        t1, a1, t2, a2 = (struct.unpack_from('<I', raw, o)[0] for o in (4, 12, 20, 28))
        thirds = [o for o in range(32, length - 15, 4) if ldr_end(raw[:length], o) is not None][:16]
        heads = [ldr_header(0x5004, t1, 0, a1) + ldr_header(0x0004, t2, o - 32, a2) for o in thirds]
    for head in heads:
        img = head + raw[len(head):]
        if crc32(img[:length]) == crc:
            return img[:length], False
        if len(region) > SEALED_PIECE:
            first = sealed_offsets(format, 1024)[:16]
            iv = bytes(raw[o] ^ img[o] for o in first)
            img = head + sealed(region, format, key, iv, False, True)[len(head):]
            if crc32(img[:length]) == crc:
                return img[:length], True
    return None


Emmc = emmc.Emmc                 # Emmc(B): BP1/BP2 bytearrays of B bytes; an erase zeroes one erase group


# ---- the load rule (S-03.040-S-03.048) ----

LOAD_FAILS = ('select1', 'read_header1', 'select2', 'read_header2', 'read_image', 'select0')


def load(device, fallback=False, fail=()):
    """Returns {'outcome': 'BP1'|'BP2'|'no_os', 'reason', 'selects', 'header_reads', 'extent', 'image'}.
    A header marked encrypted fails the load (S-03.048). `fail` names injected operation failures, each
    after its retries (S-03.010): see LOAD_FAILS. fallback=True tries BP2 after a failed active BP1."""
    selects, header_reads = [], []

    def finish(outcome, reason, extent=None, image=None):
        selects.append(USER)
        if 'select0' in fail:                       # S-03.046
            outcome, reason, image = 'no_os', 'select0_error', None
        return {'outcome': outcome, 'reason': reason, 'selects': selects, 'header_reads': header_reads,
                'extent': extent, 'image': image}

    def try_part(part):
        h = parse_header(device.read(part, 0, 1))
        n = n_sectors(h['length'])
        if h['length'] == 0:
            return None, 'zero_length', None
        if h['length'] > OS_MAX:
            return None, 'too_long', None
        if SECTOR * (n + 1) > device.B:
            return None, 'past_partition', None
        if h['mode'] == 'refused':                  # S-03.042: format above 3
            return None, 'format', None
        if h['mode'] == 'encrypted':                # S-03.042, S-03.048: no image read
            return None, 'encrypted', None
        if 'read_image' in fail:
            return None, 'read_error', None
        img = device.read(part, 1, n)[:h['length']]
        if crc32(img) != h['crc']:
            return None, 'crc_mismatch', (1, n)
        return img, '', (1, n)

    selects.append(BP1)
    if 'select1' in fail:
        return finish('no_os', 'select_error')
    header_reads.append(BP1)
    if 'read_header1' in fail:
        return finish('no_os', 'read_error')
    if parse_header(device.read(BP1, 0, 1))['active']:
        order = [BP1, BP2] if fallback else [BP1]
    else:
        order = [BP2]
    reason = 'no_active'
    for part in order:
        if part == BP2:
            selects.append(BP2)
            if 'select2' in fail:
                return finish('no_os', 'select_error')
            header_reads.append(BP2)
            if 'read_header2' in fail:
                return finish('no_os', 'read_error')
            if not parse_header(device.read(BP2, 0, 1))['active']:
                continue
        img, why, extent = try_part(part)
        if img is not None:
            return finish('BP%d' % part, '', extent, img)
        reason = why
    return finish('no_os', reason)


# ---- the write rule (S-03.050-S-03.067), from images.emmc.write_os ----
# order 'two_step' (S-03.055): the target's header is written with the active byte 0, read back, rewritten
# with the active byte 1 and read back; the other partition's active byte is then rewritten, and the
# partition erased, if at all, after that. order 'previous' selects profile 'factory' (one header write,
# the other partition's group 0 erased), the control case of the tear check (S-03.067).

acceptable = emmc.acceptable
last_writable_sector = emmc.last_writable_sector
WRITE_FAILS = emmc.WRITE_FAILS
DEACTIVATIONS = emmc.DEACTIVATIONS    # S-03.058: the rewrite alone
ORDERS = {'two_step': 'two_step', 'previous': 'factory'}


def write(device, image, corrupt_sector=None, corrupt_header=None, deactivate='rewrite', cut_after=None,
          fail=None, order='two_step', tear=None):
    """The OS writer (S-03.050-S-03.067): emmc.write_os with order 'two_step' or 'previous', storing
    plaintext only (S-03.033). Returns emmc.write_os's (result, ops, target)."""
    return emmc.write_os(device, image, corrupt_sector=corrupt_sector,
                         corrupt_header=corrupt_header, deactivate=deactivate, cut_after=cut_after,
                         fail=fail, profile=ORDERS[order], tear=tear)


# ---- torn operations (S-03.067): the byte-granular tear model ----

HEADER_FIELDS = 0x0E          # bytes 0x00-0x0D decide a load (S-03.026)


def tear_variants(before, after):
    """Representative byte-granular tears of one operation's range (each byte old or new): the active
    byte (offset 0x0C of a header sector at range offset 0) and the other header fields land
    independently, each all old, all new, or (fields) half and half; the rest of the range all old, all
    new, or its first half new. Returns a list of byte strings, each a possible stored result."""
    if before == after:
        return [after]
    hb, ha = before[:SECTOR], after[:SECTOR]
    diff = [i for i in range(HEADER_FIELDS) if hb[i] != ha[i] and i != 0x0C]

    def fields(choice):
        h = bytearray(hb)
        for i in range(SECTOR):
            if i == 0x0C or i in diff:
                continue
            h[i] = ha[i] if choice != 'old' else hb[i]   # reserved bytes: follow the fields' choice
        for k, i in enumerate(diff):
            new = choice == 'new' or (choice == 'half' and k < (len(diff) + 1) // 2)
            h[i] = ha[i] if new else hb[i]
        return h

    field_choices = ['old', 'new'] + (['half'] if len(diff) >= 2 else [])
    active_choices = [hb[0x0C], ha[0x0C]] if hb[0x0C] != ha[0x0C] else [ha[0x0C]]
    rest_b, rest_a = before[SECTOR:], after[SECTOR:]
    half = (len(rest_a) // SECTOR // 2) * SECTOR
    rests = [rest_b, rest_a] if rest_b != rest_a else [rest_a]
    if rest_b != rest_a and half:
        rests.append(rest_a[:half] + rest_b[half:])
    out = []
    for fc in field_choices:
        for av in active_choices:
            h = fields(fc)
            h[0x0C] = av
            for r in rests:
                v = bytes(h) + r
                if v not in out:
                    out.append(v)
    return out


def torn_outcomes(start_device, image, old, k, **kw):
    """The boot outcomes ('old', 'new', 'none', 'other') over the tear variants of the k-th erase/write of
    the write of `image` on a copy of `start_device`, and the op itself."""
    probe = start_device.copy()
    seen = {}

    def capture(device, part, a, before, after):
        seen['args'] = (part, a, before, after)

    res, ops, _ = write(probe, image, tear=(k, capture), **kw)
    assert res == 'cut', res
    part, a, before, after = seen['args']
    outcomes, outcomes_fb = set(), set()
    for v in tear_variants(before, after):
        c = probe.copy()
        c.boot[part][a:a + len(v)] = v
        outcomes.add(boots(c, old, image))
        outcomes_fb.add(boots(c, old, image, fallback=True))
    return sorted(outcomes), sorted(outcomes_fb), ops[-1]


def boots(device, old, new, fallback=False):
    """'old', 'new' or 'none': which image the eMMC boots as it stands."""
    r = load(device, fallback)
    if r['outcome'] == 'no_os':
        return 'none'
    if new is not None and r['image'] == new:
        return 'new'
    if old is not None and r['image'] == old:
        return 'old'
    return 'other'


# ---- the OP-1F (S-03.012, S-03.013, S-03.001) ----

def select_1f(cur, n):
    """S-03.012: the CMD6 value a select of partition n issues on an EXT_CSD[179] that reads cur, or None when
    bits 2-0 already equal n (no command)."""
    if cur & 0x07 == n:
        return None
    return (cur & 0xF8) | n


def select_1f_after_fail(read_ok, cur, n):
    """S-03.012: the select after a failed switch of the byte. The value is not known, so it reads EXT_CSD
    first; a read that fails fails the select with no CMD6 (nothing written blind). Returns
    (ok, cmd6): cmd6 is the value select_1f() gives on what was read, or None."""
    if not read_ok:
        return False, None
    return True, select_1f(cur, n)


def power_off_limit_ms(ext_csd_247):
    """S-03.013: the notification's CMD13 polls last at most EXT_CSD[247] x 10 ms, 255 x 10 ms when the byte
    is 0 (not defined); at least one CMD13 is sent whatever the bound."""
    return 10 * (ext_csd_247 if ext_csd_247 != 0 else 0xFF)


UNUSED_FIRST = 0x480000         # S-03.075: without fat-region, nothing from here on


def user_access_ok_1f(first, count):
    """S-03.075 without fat-region: a read, write or erase of count user-area sectors from first, on any
    path (a host's or a developer's raw request included); refused requests send nothing."""
    return count != 0 and first + count - 1 < UNUSED_FIRST


def emmc_supported(sectors, group, opt_write, at_least=False, count=0x1CF8000):
    """S-03.001: exactly count sectors, or with at_least count or more."""
    ok = sectors >= count if at_least else sectors == count
    return ok and group == GROUP and opt_write != 0 and 8 % opt_write == 0
