#!/usr/bin/env python3
"""The cable comes out in the middle of a copy, to the calculator or from it, over TI's own link or nDrive's (its MTP device, and with --start nd or
ntnd also its USB drive), and sometimes the earphones go in at once. Nothing may crash; no piece of a file stays behind and no other file changes; the corner and
the music work, and the next time the cable goes in the calculator answers. On the drive songs are also moved to other folders, and only some of that arrives:
none may be lost (nDrive before December 25 deleted them then)."""
from common import *
import hashlib, shutil
t = Test(__doc__, mhz=Real(), n=9, song='light'); R = t.R; did = {}; nd = t.start != 'music'; f = os.path.join(WORK, t.tag + '.copy')
def count(k): did[k] = did.get(k, 0) + 1
def out(e):
    """the cable is out; the earphones may be next"""
    e.cmd('msc unplug', 'msc off', 'unplug', 'plug none')
    if R.random() < 0.35: e.wait(R.choice([50, 400])); e.cmd('plug audio'); count('earphones at once')
    e.wait(1000); e.meanwhile(False); e.wait(2500); [(e.key('esc'), e.wait(400)) for _ in range(3)]
def works(e, s, where):
    """the corner, and the music through the earphones"""
    go_home(e); e.cmd('plug audio'); e.wait(1000); to_corner(e); how, what = rest(e, s); t.ok(how == 'ok' or what == 'the panel is open', f'{where}: no panel, {what}', True); a = e.audio()['packets']
    if s.byte('state') != PLAYING:
        e.key('5')                                                              # (songs that were moved are looked for first)
        for _ in range(60):
            if e.audio()['packets'] - a > 50: break
            e.wait(100)
        e.wait(2000)
    b = e.audio()['packets']; t.ok(s.byte('state') == PLAYING and b - a > 900, f'{where}: no music, state {s.byte("state")}, {b - a} packets', True); e.key('5'); e.wait(400); e.key('esc'); e.wait(700); bad, _ = e.heap(); t.ok(not bad and not e.notes, f'{where}: {bad or e.notes[:1]}')
with t.emu() as (e, s):
    def connect(where):
        e.cmd('plug none'); e.wait(R.choice([100, 1500])); e.cmd('portoff'); e.wait(300); r = e.cmd('ls /'); m = Mtp(e) if nd else None
        for _ in range(6):
            if not nd and 'Music' in r: return True
            if nd and m.open(): return m
            e.wait(1000); r = nd or e.cmd('ls /')
        t.ok(False, f'{where}: the calculator does not answer', True)
    music = lambda m: m.ls(m.ls()['documents'][0])['Music'][0]
    for n in range(t.n):
        name, data = f'pulled{n}.ogg.tns', R.randbytes(R.choice([300000, 3000000])); way = R.choice(['up', 'up', 'down', 'put'] if nd else ['put', 'put', 'get']); go_home(e); m = connect(f'round {n}')
        if not m: break
        if way == 'up': m.begin_upload(music(m), name, data)
        elif way == 'down': m.begin_download(m.ls(music(m))['exact.wav.tns'][0])
        elif way == 'put':
            with open(f, 'wb') as g: g.write(data)
            e.meanwhile(True); e.cmd(f'put "{f}" "/Music/{name}"')
        else: e.meanwhile(True); e.cmd(f'get /Music/exact.wav.tns {f}')
        e.wait(R.choice([0, 20, 100, 300, 700, 1500, 3000])); where = f'round {n}, {way}{"" if e.busy() else " (done)"}'; count(way); out(e); works(e, s, where)
        if e.notes: break
        m = connect(f'after {where}')
        if not m: break
        if nd: size = m.ls(music(m)).get(name, (0, None))[1]; t.ok(size in (None, len(data)), f'{where}: a piece of the file is there, {size} of {len(data)} bytes')
        else: t.ok(name not in (r := e.cmd('ls /Music')) or str(len(data)) in r, f'{where}: a piece of the file is there')
        e.cmd('msc unplug', 'msc off', 'unplug'); e.wait(2500); [(e.key('esc'), e.wait(400)) for _ in range(2)]
if os.path.exists(f): os.unlink(f)
if t.start in ('nd', 'ntnd') and shutil.which('mcopy') and shutil.which('fsck.fat'):
    from usbdrive import Drive, drive_state
    with t.emu(drive_state(t.start)) as (e, s):
        D = Drive(e, os.path.join(WORK, t.tag + '.disk')); whole = lambda name: hashlib.md5(open(f, 'rb').read()).hexdigest() if D.mt('mcopy', '-n', '-o', f'::/Music/{name}', f).returncode == 0 else None; songs = 'LowTide/a1.mp3.tns', 'LowTide/a2.flac.tns', 'NightBus/b1.ogg.tns'; was = None
        for n in range(t.n // 2 + 1):
            e.cmd('plug none'); e.wait(R.choice([100, 1500])); e.cmd('portoff'); e.wait(300); e.cmd('ls /'); where = f'drive, round {n}'
            if not t.ok(D.attach(), f'{where}: no drive', True): break
            t.ok(D.read(), f'{where}: reading the drive'); t.ok(D.clean(), f'{where}: fsck.fat finds faults: {D.faults[-300:]}'); now = [whole(x) for x in songs]; was = was or now; t.ok(now == was and None not in now, f'{where}: the other songs have changed')
            D.keep(); data = R.randbytes(R.choice([200000, 1500000]))
            with open(f, 'wb') as g: g.write(data)
            t.ok(D.mt('mcopy', f, f'::/Music/new{n}.tns').returncode == 0, 'mcopy'); e.meanwhile(True); D.ranges('write', D.changed()); late = R.random() < 0.5
            if late: e.meanwhile(False); e.cmd('busy')             # it has written everything, and nDrive is about to save it, or at it
            e.wait(R.choice([0, 50, 300, 1000, 2500, 4000])); busy = e.busy(); count('drive, everything written' if late or not busy else 'drive, writing'); out(e); works(e, s, where)
            if e.notes: break
        else:
            e.cmd('plug none'); e.wait(1500); e.cmd('portoff'); e.wait(300); e.cmd('ls /')
            if t.ok(D.attach(), 'at the end: no drive', True): t.ok(D.read() and D.clean(), 'at the end: fsck.fat finds faults'); now = [whole(x) for x in songs]; t.ok(now == was, 'at the end: the other songs have changed'); t.say(D.mt('mdir', '::/Music').stdout.replace('\n', ' | ')[-700:])
            # songs and folders are moved, and only a part of that has arrived when the cable comes out: whatever the drive shows then, no song may be lost
            hashes = lambda: {hashlib.md5(open(f, 'rb').read()).hexdigest() for x in D.mt('mdir', '-/', '-b', '::/Music').stdout.splitlines() if x.strip() and not x.endswith('/') and D.mt('mcopy', '-n', '-o', x, f).returncode == 0}
            all_of_them = hashes()
            for n in range(t.n // 2 + 1):
                where = f'moving, round {n}'; D.keep(); here = [x for x in D.mt('mdir', '-/', '-b', '::/Music').stdout.splitlines() if x.strip()]; k = f'::/Music/m{n}'; D.mt('mmd', k)
                for x in R.sample([x for x in here if not x.endswith('/')], 3): D.mt('mmove', x, k + '/')
                if R.random() < 0.5 and (old := [x for x in here if x.endswith('/')]): D.mt('mmove', R.choice(old).rstrip('/'), k + '/')
                c = D.changed(); R.shuffle(c); part = c[:R.randrange(1, len(c) + 1)]; D.ranges('write', part); did['moved, in part'] = did.get('moved, in part', 0) + (len(part) < len(c)); e.wait(R.choice([0, 500, 3000, 8000])); out(e); works(e, s, where); e.cmd('plug none'); e.wait(1500); e.cmd('portoff'); e.wait(300); e.cmd('ls /')
                if not t.ok(D.attach(), f'{where}: no drive', True): break
                t.ok(D.read(), f'{where}: reading the drive'); t.ok(D.clean(), f'{where}: fsck.fat finds faults: {D.faults[-300:]}'); now = hashes(); t.ok(all_of_them <= now, f'{where}, {len(part)} of {len(c)} sectors: {len(all_of_them - now)} songs are lost', True)
                if e.notes or not all_of_them <= now: break
        D.done()
    if os.path.exists(f): os.unlink(f)
t.done(', '.join(f'{v} {k}' for k, v in sorted(did.items())))
