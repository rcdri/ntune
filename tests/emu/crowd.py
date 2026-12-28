#!/usr/bin/env python3
"""300 songs with Japanese names in one folder, copied by a computer through nDrive: as an MTP device, and with mtools and dosfstools there also as a USB
drive. All of them arrive, the computer gets its lists soon, and as long as the cable stays in TI-OS answers its keys and the corner works
(nDrive before December 25 looked at every file again and again: 5.6 s of every 5.7 s nothing else went on)."""
from common import *
import shutil
t = Test(__doc__, mhz=Real(), n=300, song='light'); R = t.R; slow = []
if t.start == 'music': sys.exit('only with nDrive: --start nd or ntnd')
name = lambda k: f'{"東方幻想郷風神録紅魔館妖夢霊夢"[k % 15]}{"あいうえおかきくけこさしすせそ"[k // 15 % 15]}曲名{chr(0x4e00 + k * 7)}第{k}.mp3.tns'
def answers(e, s, where, n=8):
    """how soon TI-OS does what a key says, again and again; and the corner"""
    for k in range(n):
        go_home(e); e.wait(R.randrange(200, 3000)); a = e.image().crop((0, 40, 320, 170)).tobytes(); t0 = e.now(); e.key('a', 60)
        while e.image().crop((0, 40, 320, 170)).tobytes() == a and e.now() - t0 < 15000: e.wait(50)
        slow.append(round(e.now() - t0)); e.wait(300)
    ms = sorted(slow[-n:]); t.ok(ms[n // 2] < 1500 and ms[-1] < 6000, f'{where}: TI-OS answers a key after {slow[-n:]} ms')
    if not s: return
    go_home(e); to_corner(e); how, x = rest(e, s, 15000); t.ok(how == 'ok', f'{where}: no panel, {x}', True); e.key('esc'); e.wait(500)
with t.emu() as (e, s):
    e.cmd('plug none'); e.wait(1500); e.cmd('portoff'); e.wait(300); e.cmd('ls /'); m = Mtp(e); t.ok(m.open(), 'nDrive does not answer'); music = m.ls(m.ls()['documents'][0])['Music'][0]
    info = struct.pack('<IHHIHIIIIIIIHII', 0x10001, 0x3001, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0) + m.pstr('曲') + b'\0\0\0'; rc, p, _ = m.op(0x100c, (0x10001, music), data=info); t.ok(rc == 0x2001, f'no folder: {rc:x}'); folder = p[2]
    bad = [k for k in range(t.n) if m.upload(folder, name(k), b'x%d' % k) != 0x2001]; t.ok(not bad, f'not copied: {bad[:5]}')
    t0 = e.now(); rc, _, d = m.op(0x1007, (0x10001, 0, folder), data_in=True); took = e.now() - t0; n = struct.unpack_from('<I', d)[0] if d else 0; t.ok(n == t.n and took < 3000, f'the list of the folder: {n} files after {took:.0f} ms')
    h = struct.unpack_from('<I', d, 4 + 4 * (n // 2))[0]; i = m.op(0x1008, (h,), data_in=True)[2]; t.ok(struct.unpack_from('<I', i, 8)[0] == len(m.download(h) or b''), 'another size than the file has')
    e.wait(4000); close_boxes(e); answers(e, s, 'MTP'); L = m.ls(folder) if t.n > 200 else {}; gone = [m.delete(L[name(k)][0]) for k in range(200, t.n)]; t.ok(set(gone) <= {0x2001} and m.delete(folder) == 0x2001 and '曲' not in m.ls(music), f'the folder cannot be deleted {set(gone)}')          # (50 ms each, and this computer waits 15 s)
    bad, _ = e.heap(); t.ok(not bad and not e.notes, bad or e.notes[:1])
if t.start in ('nd', 'ntnd') and shutil.which('mcopy') and shutil.which('fsck.fat'):
    from usbdrive import Drive, drive_state
    with t.emu(drive_state(t.start)) as (e, s):
        D = Drive(e, os.path.join(WORK, t.tag + '.disk')); src = os.path.join(WORK, t.tag + '.many'); shutil.rmtree(src, ignore_errors=True); os.makedirs(src + '/曲')
        for k in range(t.n):
            with open(f'{src}/曲/{name(k)}', 'wb') as f: f.write(b'x%d' % k)
        e.cmd('ls /'); t.ok(D.attach() and D.read() and D.clean(), 'no drive', True); D.keep(); t.ok(D.mt('mcopy', '-s', src + '/曲', '::/Music/').returncode == 0, 'mcopy'); D.ranges('write', D.changed()); t0 = e.now(); n = 0
        while n < t.n and e.now() - t0 < 200000 and not e.notes: e.wait(1000); n = e.cmd('ls /Music/曲').count('.tns')
        t.ok(n == t.n, f'{n} files on the calculator, {e.now() - t0:.0f} ms later'); e.wait(4000); close_boxes(e); answers(e, s, 'drive')
        f = src + '/new'; open(f, 'wb').write(b'new'); e.cmd('ls /'); e.put(f, '/Music/new.tns'); r = ''
        for _ in range(4):                                      # (it asks seldom: as long as a computer is busy with the drive nDrive changes nothing)
            e.wait(12000); r = e.cmd('msc tur')
            if '700006' in r: break
        t.ok('700006' in r, 'the computer does not hear of a new file'); close_boxes(e); D.read(int(re.findall(r'\[msc sectors (\d+)\]', r)[-1]) if '[msc sectors' in r else 0); t.ok(D.clean() and 'new.tns' in D.mt('mdir', '-b', '::/Music').stdout and D.mt('mdir', '-b', '::/Music/曲').stdout.count('.tns') == t.n, 'the drive afterwards'); bad, _ = e.heap(); t.ok(not bad and not e.notes, bad or e.notes[:1]); D.done(); shutil.rmtree(src)
t.done(f'TI-OS answers after {sorted(slow)[len(slow) // 2]} ms, {max(slow)} at most')
