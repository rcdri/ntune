#!/usr/bin/env python3
"""anywhere.py with nDrive's USB drive: a computer copies, replaces, renames, moves and deletes files on it, some or nearly all of them, while TI-OS is wherever random
keys and presses have led, so that nDrive saves them there, says so or asks. The cable comes and goes, also before everything is saved. Nothing may crash or hang, the drive stays
sound, a file that nobody has touched stays as it is, and afterwards nTune, its corner and nDrive work as before."""
from common import *
from walk import Walk
import hashlib, shutil
t = Test(__doc__, mhz=Real(), n=30, song='light'); R = t.R; did = {}
if t.start not in ('nd', 'ntnd') or not shutil.which('mcopy') or not shutil.which('fsck.fat'): sys.exit('needs nDrive, mtools and dosfstools')
from usbdrive import Drive, drive_state
def count(k): did[k] = did.get(k, 0) + 1
with t.emu(drive_state(t.start)) as (e, s):
    w = Walk(e, R); D = Drive(e, os.path.join(WORK, t.tag + '.disk')); f = os.path.join(WORK, t.tag + '.copy'); SONG = open(os.path.join(MUSIC, 'b1.ogg'), 'rb').read(); connected = False
    def md5(name): return hashlib.md5(open(f, 'rb').read()).hexdigest() if D.mt('mcopy', '-n', '-o', f'::/Music/{name}', f).returncode == 0 else None
    def as_before(folders):
        """the random keys have found nDrive's options, and it is another device now (or shows other FOLDERS): back to what it was"""
        if not (D.mt('mdir', '-b', '::/documents').returncode == 0 and D.mt('mdir', '-b', '::/Music').returncode if folders else ndrive_is(e) == 'mtp'): return False
        count('other options'); ndrive_options(e, s, True, True); return True
    def look(where):
        """the computer reads the drive, again if it has changed meanwhile"""
        for k in range(12):                                     # ("becoming ready" while nDrive asks something, or saves)
            if received(e.image()) or k > 6: e.key(R.choice(['esc', 'enter'])); e.wait(500)
            if as_before(False): continue
            if D.attach() and D.read() and not as_before(True): break
            e.wait(1500)
        else: return t.ok(False, f'{where}: the drive cannot be read', True)
        return t.ok(D.clean(), f'{where}: fsck.fat finds faults: {D.faults[-300:]}', True)
    def connect(where): e.cmd('plug none'); e.wait(R.choice([300, 1500])); e.cmd('portoff'); e.wait(300); e.cmd('ls /'); return look(where)
    def answer():
        k = R.choice(['Open', 'Go To', 'OK', 'Esc', 'left alone']); count(k); e.cmd('echo # answer ' + k)
        if k in ('Go To', 'OK'): e.key('tab'); e.wait(200)
        if k == 'OK': e.key('tab'); e.wait(200)
        if k != 'left alone': e.key('esc' if k == 'Esc' else 'enter'); e.wait(R.choice([300, 1500, 4000]))
    def files(at): return [x for x in D.mt('mdir', '-/', '-b', at).stdout.splitlines() if x.strip()]
    def operation():
        """one thing that somebody does with the files on the computer: is the medium still the one he knows?"""
        D.keep(); op = R.choice(['copy', 'copy', 'copy', 'replace', 'rename', 'move', 'folder', 'delete', 'delete folder', 'delete much']); count(op); e.cmd('echo # ' + op); D.mt('mmd', '::/Stuff') if not files('::/Stuff') else None
        mine = [x for x in files('::/Stuff') if not x.endswith('/')]; dirs = [x for x in files('::/Stuff') if x.endswith('/')]; there = R.choice(dirs + ['::/Stuff/', '::/Music/']); one = R.choice(mine) if mine else None
        if op in ('copy', 'replace') or not one and op in ('rename', 'move', 'delete'):
            data = SONG[:R.choice([1000, 70000, 400000])] if R.random() < 0.5 else R.randbytes(R.choice([0, 1, 511, 4096, 200000, 900000]))
            with open(f, 'wb') as g: g.write(data)
            D.mt('mcopy', '-o', f, one if op == 'replace' and one else f'{there}new{R.randint(0, 9)}.{R.choice(["tns", "ogg.tns"])}')
        elif op == 'rename': D.mt('mren', one, f'renamed{R.randint(0, 9)}.tns')
        elif op == 'move': D.mt('mmove', one, there)
        elif op == 'folder': D.mt('mmd', f'{there}folder{R.randint(0, 5)}')
        elif op == 'delete': D.mt('mdel', one)
        elif op == 'delete folder' and dirs: D.mt('mdeltree', R.choice(dirs).rstrip('/'))
        elif op == 'delete much': [D.mt('mdeltree', f'::/{x}') for x in ('Examples', 'MyLib', 'MyWidgets', 'PyLib')]          # nDrive asks first
        c = D.changed()
        if not c: return True
        if R.random() < 0.3:                                    # somebody uses the calculator meanwhile
            count('meanwhile'); n = len(e.out); e.meanwhile(True); D.ranges('write', c); t0 = e.now()
            while e.busy() and e.now() - t0 < 60000 and not e.notes: w.go(1); received(e.image()) and R.random() < 0.5 and answer()
            e.meanwhile(False); e.cmd('busy'); r = ''.join(e.out[n:])
        else: r = D.ranges('write', c)
        return ' 0 failures' in r
    def calm(where):
        """back to the home screen: is everything at work?"""
        for _ in range(16):
            if s.byte('ui_active'): leave(e, s)
            if not e.display_on(): e.key('on'); e.wait(2500)
            if is_home(e.image()): break
            e.key(R.choice(['esc', 'esc', 'enter'])); e.wait(700); e.key('on'); e.wait(1500)
        if not t.ok(is_home(e.image()) or received(e.image()), f'{where}: TI-OS does not go home', True): return False
        for _ in range(3): e.wait(2500); close_boxes(e); e.key('esc'); e.wait(400)
        go_home(e); to_corner(e); how, what = rest(e, s); t.ok(how != 'MISSED', f'{where}: no panel, {what}', True); count('panels' if how == 'ok' else what); e.key('esc'); e.wait(700)
        bad, _ = e.heap(); return t.ok(not bad and not e.notes, f'{where}: {bad}')
    connected = connect('at first'); want = md5('exact.wav.tns')
    for n in range(t.n):
        way = w.go(3); where = f'round {n}, {way}'
        if e.notes: break
        if not connected and not (connected := connect(where)): break
        for _ in range(R.randint(1, 3)):
            if not operation(): count('the drive had changed'); connected = look(where)
            if e.notes or not connected: break
        if e.notes or not connected: break
        e.wait(R.choice([0, 300, 1700, 2500, 5000]))
        if received(e.image()): answer()
        if R.random() < 0.3: e.chord('ctrl', 'u'); e.wait(900); count('Ctrl+U'); R.random() < 0.7 and (e.key('esc'), e.wait(400))
        if R.random() < 0.4: w.go(2)
        if R.random() < 0.4: e.cmd('msc unplug', 'msc off', 'unplug'); e.wait(R.choice([100, 1000, 3000, 6000])); connected = False; count('unplugged')
        if received(e.image()): answer()
        if s.byte('ui_active') and R.random() < 0.7: leave(e, s)
        if n % 6 == 5:
            if e.notes or not calm(where): break
            connected = connect(where); t.ok(connected and md5('exact.wav.tns') == want, f'{where}: a file that nobody has touched has changed', True)
            if not connected: break
    if t.ok(not e.notes, f'after {where}: {e.notes[:1]}'): e.cmd('msc unplug', 'msc off', 'unplug'); e.wait(3000); calm('at the end')
    D.done(); os.path.exists(f) and os.unlink(f)
t.done(', '.join(f'{v} {k}' for k, v in sorted(did.items())))
