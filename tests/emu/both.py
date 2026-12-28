#!/usr/bin/env python3
"""TI's software and a file manager at the same time: while TI's link carries files to the calculator or from it, the computer lists folders, copies and deletes
through nDrive's MTP device, or writes to its USB drive. Everything arrives whole, both answer, and TI-OS goes on. nTune is paused, its screens and its panel open meanwhile."""
from common import *
import hashlib, shutil
t = Test(__doc__, mhz=Real(), n=8, song='light'); R = t.R; did = {}; md5 = lambda b: hashlib.md5(b or b'').hexdigest(); f = os.path.join(WORK, t.tag + '.file')
if t.start == 'music': sys.exit('needs nDrive')
class Beside(Mtp):
    """MTP while another transfer runs: nothing waits for it by itself then"""
    def until(self, there):
        t0 = self.e.now()
        while not there() and self.e.now() - t0 < 40000: self.e.wait(10)
    def _out(self, d):
        p = f'{self.w}{self.e.n}.out'; n = len(self.e.out)
        with open(p, 'wb') as g: g.write(d)
        self.e.cmd('msc out ' + p); self.until(lambda: any('[mtp out' in l for l in self.e.out[n:])); self.e.spend(p)
    def _in(self):
        p = self.w + '.in'
        if os.path.exists(p): os.unlink(p)
        self.e.cmd('msc in ' + p); self.until(lambda: os.path.exists(p))
        if not os.path.exists(p): return b''
        with open(p, 'rb') as g: d = g.read()
        os.unlink(p); return d
def ti_link(e, way, name, data):
    """TI's link begins to carry DATA, the file NAME: what tells later whether it has arrived"""
    with open(f, 'wb') as g: g.write(data)
    e.meanwhile(False)
    if way == 'get': t.ok(e.put(f, '/Music/' + name), 'the first copy'); e.wait(300)
    e.meanwhile(True)
    n = len(e.out); e.cmd(f'put "{f}" "/Music/{name}"' if way == 'put' else f'get "/Music/{name}" "{f}.back"')
    return lambda: any('[usb done 100' in l for l in e.out[n:])
def ti_done(e, way, name, data, done, where):
    t0 = e.now()
    while not done() and e.now() - t0 < 60000: e.wait(100)
    t.ok(done(), f"{where}: TI's link has not finished", True); e.meanwhile(False); e.cmd('busy')
    if way == 'put': e.wait(500); t.ok(e.get('/Music/' + name, f + '.back'), f'{where}: and back')
    back = open(f + '.back', 'rb').read() if os.path.exists(f + '.back') else b''; t.ok(back == data, f"{where}: TI's link gives {len(back)} bytes, not the same", True); os.path.exists(f + '.back') and os.unlink(f + '.back')
def use_it(e, s):
    k = R.choice(['nothing', 'nothing', 'panel', 'screens']); did[k] = did.get(k, 0) + 1
    if k == 'panel': go_home(e); to_corner(e, tries=4); how, what = rest(e, s); t.ok(how != 'MISSED', f'no panel: {what}', True); e.key('esc'); e.wait(300)
    if k == 'screens': open_ntune(e, s=s); e.wait(300); e.key('tab'); e.wait(300); leave(e, s)
with t.emu() as (e, s):
    if s.byte('state') == PLAYING: go_home(e); to_corner(e, rest=2600); e.key('5'); e.wait(600); e.key('esc'); e.wait(700)
    e.cmd('plug none'); e.wait(1500); e.cmd('portoff'); e.wait(300); e.cmd('ls /'); m = Beside(e); t.ok(m.open(), 'nDrive does not answer'); music = m.ls(m.ls()['documents'][0])['Music'][0]
    for n in range(t.n):
        way = R.choice(['put', 'get']); data, mine = R.randbytes(R.choice([300000, 1500000, 3000000])), R.randbytes(R.choice([2000, 300000, 1500000])); where = f'round {n}, {way}'; done = ti_link(e, way, f'link{n}.tns', data); e.wait(R.choice([0, 30, 300])); k = 0
        while not done() and k < 6:
            k += 1; what = R.choice(['list', 'up', 'up']); did[what] = did.get(what, 0) + 1
            if what == 'list': l = m.ls(music); t.ok(l and 'exact.wav.tns' in l, f'{where}: the list: {l and list(l)}', True)
            else:
                rc = m.upload(music, 'mine.tns', mine); t.ok(rc == 0x2001, f'{where}: copying gives {rc:x}', True); h = (m.ls(music) or {}).get('mine.tns'); back = h and m.download(h[0]); t.ok(back == mine, f'{where}: nDrive gives {len(back or b"")} of {len(mine)} bytes', True); t.ok(h and m.delete(h[0]) == 0x2001, f'{where}: deleting')
            use_it(e, s)
            if e.notes: break
        did['at once'] = did.get('at once', 0) + (k > 1 or not done()); ti_done(e, way, f'link{n}.tns', data, done, where); e.cmd(f'rm "/Music/link{n}.tns"'); e.wait(700); close_boxes(e)
        if not t.ok(not e.notes, f'{where}: {e.notes[:1]}', True): break
    e.meanwhile(False); e.cmd('msc unplug', 'msc off', 'unplug'); e.wait(2500); close_boxes(e); bad, _ = e.heap(); t.ok(not bad and e.hits({'g': 0x102ffea8}, 1500)['g'], f'at the end: {bad}', True)
if t.start in ('nd', 'ntnd') and shutil.which('mcopy') and shutil.which('fsck.fat'):
    from usbdrive import Drive, drive_state
    with t.emu(drive_state(t.start)) as (e, s):
        D = Drive(e, os.path.join(WORK, t.tag + '.disk')); own = f + '.own'; e.cmd('ls /'); t.ok(D.attach() and D.read() and D.clean(), 'no drive', True)
        def look(where): D.attach(); a = D.read(); t.ok(a and D.clean(), f'{where}: reading it all: {a} {D.faults[-300:]}', True)
        def copy_it(mine, name):
            with open(own, 'wb') as g: g.write(mine)
            D.keep(); t.ok(D.mt('mcopy', '-o', own, f'::/Music/{name}').returncode == 0, 'mcopy'); o = len(e.out); D.ranges('write', D.changed()); t0 = e.now()
            while not (w := [l for l in e.out[o:] if '[msc writemap done' in l]) and e.now() - t0 < 60000: e.wait(50)
            t.ok(w, f'{where}: writing has not finished', True); return bool(w) and ' 0 failures' in w[0]
        for n in range(t.n // 2):
            way = R.choice(['put', 'get']); data, mine = R.randbytes(R.choice([300000, 1500000])), R.randbytes(R.choice([200000, 1500000])); where = f'drive, round {n}, {way}'
            look(where); done = ti_link(e, way, f'link{n}.tns', data); did['drive'] = did.get('drive', 0) + 1; good = copy_it(mine, f'own{n}.tns'); ti_done(e, way, f'link{n}.tns', data, done, where)
            if not good:                                        # the computer has heard that the medium has changed: it looks at it again and begins anew
                did['drive, made anew meanwhile'] = did.get('drive, made anew meanwhile', 0) + 1; e.wait(9000); close_boxes(e); look(where); t.ok(copy_it(mine, f'own{n}.tns'), f'{where}: the second attempt', True)
            e.wait(9000); close_boxes(e); t.ok(e.get(f'/Music/own{n}.tns', own) and open(own, 'rb').read() == mine, f'{where}: the file on the drive is not as it was written', True); t.ok(e.get(f'/Music/link{n}.tns', own) and open(own, 'rb').read() == data, f"{where}: the file of TI's link has changed", True)
            if not t.ok(not e.notes, f'{where}: {e.notes[:1]}', True): break
        D.done(); os.path.exists(own) and os.unlink(own)
os.path.exists(f) and os.unlink(f)
t.done(', '.join(f'{v} {k}' for k, v in sorted(did.items())))
