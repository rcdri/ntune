#!/usr/bin/env python3
"""A slow computer: in the middle of copying it stops sending and reading for up to four seconds, again and again (its disk is busy, somebody looks at another
program). Every file arrives as it was, through nDrive's MTP device and its USB drive, and TI-OS goes on afterwards."""
from common import *
import hashlib, shutil
t = Test(__doc__, mhz=Real(), n=8, song='light'); R = t.R; md5 = lambda b: hashlib.md5(b or b'').hexdigest(); breaks = longest = 0
if t.start == 'music': sys.exit('needs nDrive')
def with_breaks(e):
    global breaks, longest
    while e.busy():
        e.wait(R.choice([10, 50, 200, 700]))
        if e.busy() and R.random() < 0.7: ms = R.choice([20, 100, 400, 1500, 4000]); e.cmd(f'msc pause {ms}'); e.wait(ms); breaks += 1; longest = max(longest, ms)
with t.emu() as (e, s):
    e.cmd('plug none'); e.wait(1500); e.cmd('portoff'); e.wait(300); e.cmd('ls /'); m = Mtp(e); t.ok(m.open(), 'nDrive does not answer'); music = m.ls(m.ls()['documents'][0])['Music'][0]; wav = m.ls(music)['exact.wav.tns'][0]; want = md5(m.download(wav))
    for n in range(t.n):
        data = R.randbytes(R.choice([5000, 300000, 2500000]) + R.randrange(600)); m.begin_upload(music, 'slow.tns', data); with_breaks(e); rc, _ = m.end(); t.ok(rc == 0x2001, f'round {n}: copying gives {rc:x}', True)
        h = m.ls(music)['slow.tns']; t.ok(h[1] == len(data), f'round {n}: {h[1]} of {len(data)} bytes'); m.begin_download(h[0]); with_breaks(e); rc, back = m.end(); t.ok(rc == 0x2001 and md5(back) == md5(data), f'round {n}: another file comes back, {rc:x}, {len(back or b"")} of {len(data)} bytes', True)
        t.ok(m.delete(h[0]) == 0x2001, f'round {n}: deleting'); t.ok(not e.notes, f'round {n}: {e.notes[:1]}')
        if e.notes: break
    m.begin_download(wav); with_breaks(e); rc, back = m.end(); t.ok(md5(back) == want, 'the long file comes back changed'); e.cmd('msc unplug', 'msc off', 'unplug'); e.wait(2500); close_boxes(e); bad, _ = e.heap(); t.ok(not bad and not e.notes and e.hits({'g': 0x102ffea8}, 1500)['g'], f'at the end: {bad or e.notes[:1]}', True)
if t.start in ('nd', 'ntnd') and shutil.which('mcopy') and shutil.which('fsck.fat'):
    from usbdrive import Drive, drive_state
    with t.emu(drive_state(t.start)) as (e, s):
        D = Drive(e, os.path.join(WORK, t.tag + '.disk')); f = os.path.join(WORK, t.tag + '.copy'); e.cmd('ls /'); t.ok(D.attach() and D.read() and D.clean(), 'no drive', True)
        with open(D.img, 'rb') as g: first = g.read(24000 * 512)
        for n in range(t.n // 2):
            data = R.randbytes(R.choice([200000, 1500000]))
            with open(f, 'wb') as g: g.write(data)
            D.keep(); t.ok(D.mt('mcopy', '-o', f, f'::/Music/slow{n}.tns').returncode == 0, 'mcopy'); e.meanwhile(True); D.ranges('write', D.changed()); with_breaks(e); e.meanwhile(False); e.wait(6000); close_boxes(e)
            t.ok(e.get(f'/Music/slow{n}.tns', f) and md5(open(f, 'rb').read()) == md5(data), f'drive, round {n}: the file is not as it was written', True); back = D.img + '.back'; t.ok(D.attach() and D.read() and D.clean(), f'drive, round {n}: reading it all', True); shutil.copy(D.img, back)      # (after ten quiet seconds nDrive has made the drive anew)
            e.meanwhile(True); D.ranges('read', range(2048, 24000)); with_breaks(e); e.meanwhile(False)
            with open(D.img, 'rb') as g, open(back, 'rb') as h: t.ok(g.read(24000 * 512) == h.read(24000 * 512), f'drive, round {n}: reading gives something else', True)
            os.unlink(back); t.ok(not e.notes, f'drive, round {n}: {e.notes[:1]}')
            if e.notes: break
        D.done()
        if os.path.exists(f): os.unlink(f)
t.done(f'{breaks} breaks, the longest {longest} ms')
