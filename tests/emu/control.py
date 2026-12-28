#!/usr/bin/env python3
"""What a computer may ask on the control pipe, sense and nonsense: descriptors, whole and in part, status, features, other configurations, what drivers for
cameras and drives ask, and anything at all. TI-OS's USB stack answers, with nDrive in the middle (it adds its interface to the descriptors, for the MTP device
and, with --start nd or ntnd, for the drive). Never more may come than was asked for, the descriptors must fit together, and nDrive and TI's link must
work afterwards."""
from common import *
import shutil
t = Test(__doc__, mhz=396, n=600, song='light'); R = t.R; asked = answered = 0
if t.start == 'music': sys.exit('needs nDrive')
def request():
    kind = R.random()
    if kind < 0.35: return 0x80, 6, R.choice([0x100, 0x200, 0x200, 0x201, 0x202, 0x300, 0x301, 0x302, 0x303, 0x310, 0x310, 0x311, 0x3ee, 0x600, 0x700, 0x701, 0xf00, 0x2100, 0x2200, R.randrange(65536)]), R.choice([0, 0x409, 0x409, R.randrange(65536)]), R.choice([0, 1, 2, 3, 4, 5, 8, 9, 18, 31, 32, 61, 62, 63, 64, 65, 85, 255, 256, 4096, 65535])
    if kind < 0.55: return R.choice([0x80, 0x81, 0x82]), R.choice([0, 0, 8, 10]), 0, R.choice([0, 1, 2, 3, 0x81, 0x82, 0x83, 0x84, 2, 1, 0xff]), R.choice([0, 1, 2, 2, 64])
    if kind < 0.70: return 2, R.choice([1, 1, 3]), R.choice([0, 0, 1]), R.choice([0, 1, 2, 3, 0x81, 0x82, 0x83, 0x84]), 0
    if kind < 0.80: return R.choice([0xa1, 0x21, 0xc0, 0x41, 0xc1]), R.choice([0xfe, 0xff, 0x64, 0x65, 0x66, 0x67, 1, 4]), R.choice([0, 1]), R.choice([0, 1, 2, 4, 5]), R.choice([0, 1, 6, 64, 255])
    if kind < 0.86: return 1, 11, R.choice([0, 0, 1]), R.choice([0, 1, 2]), 0
    if kind < 0.90: return 0, 9, R.choice([0, 1, 2, 3, 255]), 0, 0
    return R.randrange(256), R.randrange(256), R.randrange(65536), R.randrange(65536), R.randrange(65536)
def session(e, mtp):
    global asked, answered
    from usbdrive import Drive
    def connect(where):
        e.cmd('msc unplug', 'msc off', 'unplug', 'plug none'); e.wait(1500); e.cmd('portoff'); e.wait(300); r = e.cmd('ls /'); t.ok('Music' in r or 'documents' in r, f'{where}: TI\'s link does not answer', True)
        if mtp: m = Mtp(e); t.ok(m.open() and 'documents' in (m.ls() or {}), f'{where}: the MTP device does not answer', True)
        else: t.ok(Drive(e, os.path.join(WORK, t.tag + '.disk')).attach(), f'{where}: the drive does not answer', True)
    connect('at first'); last = []
    for n in range(t.n):
        q = request()
        if q[0] & 0x60 == 0 and q[1] in (3, 5) and (q[1] == 5 or q[2] == 2): continue         # another address, and the electrical tests: they end the connection
        last = last[-9:] + ['%x %x %x %x %x' % q]; r = e.cmd('msc ctrl ' + last[-1]); m = re.search(r'\[ctrl st=(\d) len=(\d+) (\w*)\]', r); asked += 1
        if not t.ok(m, f'no end of {last[-1]}: {r[-200:]}', True): break
        d = bytes.fromhex(m[3]); good = m[1] == '0' and q[0] & 0x80; answered += m[1] == '0'
        t.ok(int(m[2]) <= q[4], f'{last[-1]}: {m[2]} bytes'); t.ok(m[1] != '2' or q[4] and not q[0] & 0x80 or q[:2] == (0x82, 10), f'{last[-1]}: no answer', True)       # (TI-OS has none for the last)
        if good and q[:2] == (0x80, 6) and q[2] >> 8 == 2 and len(d) >= 4:
            total = d[2] | d[3] << 8; want = 62 if mtp else 58; t.ok(total == want and len(d) == min(total, q[4]), f'{last[-1]}: {d.hex()}')
            if len(d) == total:
                at = parts = ends = 0
                while at < total and d[at] >= 2: parts += d[at + 1] == 4; ends += d[at + 1] == 5; at += d[at]
                t.ok(at == total and parts == d[4] == 2 and ends == (5 if mtp else 4), f'{last[-1]}: {d.hex()}')
        if e.notes: t.ok(False, f'{e.notes[:1]} after {last}', True); break
        if n % 50 == 49 or q[:2] == (0, 9): connect(f'after {last}')
        if n % 200 == 199: bad, _ = e.heap(); t.ok(not bad, f'after {last}: {bad}')
    e.cmd('msc unplug', 'msc off', 'unplug'); e.wait(2500); close_boxes(e); e.cmd('plug audio'); e.wait(1000); a = e.audio()['packets']; e.key('on'); e.wait(1000); to_corner(e); how, what = rest(e, ntune_syms(e)); t.ok(how == 'ok', f'at the end: no panel, {what}', True)
    e.key('5'); e.wait(2500); t.ok(e.audio()['packets'] - a > 900 and not e.notes, f'at the end: no music, {e.notes[:1]}', True)
with t.emu() as (e, s): session(e, True)
if t.start in ('nd', 'ntnd') and shutil.which('mcopy') and shutil.which('fsck.fat'):
    from usbdrive import drive_state
    with t.emu(drive_state(t.start)) as (e, s): session(e, False)
t.done(f'{asked} requests, {answered} of them granted')
