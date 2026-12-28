#!/usr/bin/env python3
"""The calculator's storage is full, to the last byte. nTune plays, the corner works, and what it has saved before is still good after a restart. A
computer hears from nDrive that there is no room, and nothing half-copied stays behind; as soon as it has deleted something it can copy
again, on the USB drive (with mtools and dosfstools) also in one go."""
from common import *
import shutil
t = Test(__doc__, mhz=Real(), song='light', start='used'); R = t.R; f = os.path.join(WORK, t.tag + '.fill')
if t.start == 'music': sys.exit('only with nDrive')
def fill(e, sizes=(3000000, 1000000, 300000, 100000, 30000, 10000, 3000, 1000, 100)):
    """a computer copies files over TI's link until not even 100 bytes fit; the last answer, and how many there are"""
    e.cmd('mkdir /Fill'); k = 0; r = ''
    for size in sizes:
        for _ in range(60):
            with open(f, 'wb') as g: g.write(R.randbytes(size))
            r = e.cmd(f'put "{f}" "/Fill/f{k}.tns"')
            if '[usb done 100' not in r: e.wait(600); close_boxes(e); full_box(e); break
            k += 1; e.wait(60)
    os.unlink(f); return k
def full_box(e):                                                # TI-OS's own: "Receiver does not have enough storage space"
    if any(accent(e.image().getpixel((x, 155))) for x in (138, 182)): e.key('enter'); e.wait(700)
def plays(e, s, where):
    e.cmd('plug none'); e.wait(1500); e.cmd('plug audio'); e.wait(700); go_home(e); to_corner(e); how, x = rest(e, s, 15000); t.ok(how == 'ok', f'{where}: no panel, {x}', True); a = e.audio()['packets']
    if s.byte('state') != PLAYING: e.key('5'); e.wait(2500)
    n = e.audio()['packets'] - a; t.ok(s.byte('state') == PLAYING and n > 900, f'{where}: no music, state {s.byte("state")}, {n} packets', True); e.key('5'); e.wait(400); e.key('esc'); e.wait(700)
def computer(e): e.cmd('plug none'); e.wait(1500); e.cmd('portoff'); e.wait(300); return e.cmd('ls /')
with t.emu() as (e, s):
    computer(e); n = fill(e); t.ok(n > 3, f'only {n} files fit'); m = Mtp(e); t.ok(m.open(), 'nDrive does not answer'); room = struct.unpack_from('<Q', m.op(0x1005, (0x10001,), data_in=True)[2], 14)[0]; t.ok(room < 5000, f'{room} bytes are free'); docs = m.ls()['documents'][0]; L = m.ls(docs); music = L['Music'][0]; was = {k: v[1] for k, v in m.ls(music).items()}
    for size in (1, 5000, 3000000): rc = m.upload(music, f'new{size}.tns', R.randbytes(size)); t.ok(rc == 0x200c, f'{size} bytes copied to a full calculator: {rc:x}')
    now = {k: v[1] for k, v in m.ls(music).items()}; t.ok(now == was, f'in the folder: {now}, before {was}'); e.cmd('msc unplug', 'msc off', 'unplug'); e.wait(2500); close_boxes(e)
    plays(e, s, 'full'); open_ntune(e, s=s); [(e.key(harmless(s, R.choice(['doc', 'tab', 'down', 'up', 'enter', 'right', '9', 'r', 's']))), e.wait(250)) for _ in range(20)]; leave(e, s); e.wait(12000); songs = s.get('lib', 4); t.ok(not e.notes, e.notes[:1])
    computer(e); m = Mtp(e); m.open(); docs = m.ls()['documents'][0]; L = m.ls(docs); fillers = m.ls(L['Fill'][0]); t.ok(m.delete(fillers['f0.tns'][0]) == 0x2001 and m.upload(L['Music'][0], 'new.tns', R.randbytes(2500000)) == 0x2001, 'there is room again, but nothing can be copied'); t.ok(m.delete(m.ls(L['Music'][0])['new.tns'][0]) == 0x2001, 'cannot delete'); e.cmd('msc unplug', 'msc off'); e.cmd('ls /'); fill(e)
    e.cmd('unplug'); e.wait(2500); close_boxes(e); bad, _ = e.heap(); t.ok(not bad and not e.notes, bad or e.notes[:1]); img = os.path.join(WORK, t.tag + '.img'); t.ok('ok' in e.cmd(f'saveflash {img}'), 'saveflash')
if t.start in ('used', 'dark'):                                 # these start by themselves
    e, s, took = t.cold_start(img); t.s = s; t.ok(s.get('lib', 4) == songs, f'after the restart {s.get("lib", 4)} songs, {songs} before'); plays(e, s, 'full, after a restart'); t.ok(not e.notes, e.notes[:1]); e.quit()
for x in (img, img + '.snap'): os.path.exists(x) and os.unlink(x)
if shutil.which('mcopy') and shutil.which('fsck.fat'):
    from usbdrive import Drive, drive_state
    with t.emu(drive_state('nd')) as (e, s):
        D = Drive(e, os.path.join(WORK, t.tag + '.disk')); computer(e); fill(e); e.wait(3000); t.ok(D.attach() and D.read() and D.clean(), 'no drive', True); new = os.path.join(WORK, t.tag + '.new'); data = R.randbytes(1200000); open(new, 'wb').write(data)
        t.ok(D.mt('mcopy', new, '::/Music/new.tns').returncode != 0, 'the drive of a full calculator has room'); t.ok(D.read(), 'cannot read it again'); D.keep()
        t.ok(D.mt('mdel', '::/Fill/f0.tns').returncode == 0 and D.mt('mcopy', new, '::/Music/new.tns').returncode == 0, 'mtools'); n0 = len(e.out); D.ranges('write', D.changed()); e.wait(12000); t.ok(any('0 failures' in l for l in e.out[n0:]), 'the computer could not write'); t.pics.append(e.image())
        for _ in range(3): e.key('esc'); e.wait(700)
        e.cmd('ls /'); back = new + '.back'; t.ok(e.get('/Music/new.tns', back) and open(back, 'rb').read() == data and 'f0.tns' not in e.cmd('ls /Fill'), 'one file deleted, a smaller one copied: it is not there', True); [os.path.exists(x) and os.unlink(x) for x in (new, back)]; bad, _ = e.heap(); t.ok(not bad and not e.notes, bad or e.notes[:1]); D.done()
t.done(f'{n} files to fill it')
