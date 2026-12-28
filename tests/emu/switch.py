#!/usr/bin/env python3
"""In the middle of a copy somebody presses Ctrl+U on the calculator and changes nDrive's options: MTP device or USB drive, everything or My Documents. If something
has changed nDrive disconnects and is another device; else the copy goes on. No piece of a file stays behind, the other files are as they were, the computer finds the new
device, and nTune's corner works."""
from common import *
import hashlib, shutil
t = Test(__doc__, mhz=Real(), n=8, song='light'); R = t.R; did = {}; md5 = lambda b: hashlib.md5(b or b'').hexdigest(); f = os.path.join(WORK, t.tag + '.copy')
if t.start == 'music' or not shutil.which('mcopy') or not shutil.which('fsck.fat'): sys.exit('needs nDrive, mtools and dosfstools')
from usbdrive import Drive
def count(k): did[k] = did.get(k, 0) + 1
def status(im):
    """is nDrive's first box up? It is wider than TI-OS's own"""
    return dialog(im, ((100, 206), (298, 30), (160, 198), (30, 206)))
with t.emu() as (e, s):
    root = s.get('root') + 720; nested = lambda: e.peek(root) >> 8 & 1; D = Drive(e, os.path.join(WORK, t.tag + '.disk')); want = None
    def device():
        """plugs the cable in again: 'mtp' or 'drive', and is it all of the calculator that shows?"""
        e.cmd('msc unplug', 'msc off', 'unplug', 'plug none'); e.wait(1500); e.cmd('portoff'); e.wait(300); r = e.cmd('ls /'); t.ok('Music' in r or 'documents' in r, "TI's link does not answer", True)
        return ndrive_is(e) or 'nothing'
    def music(m): top = m.ls(); return m.ls((m.ls(top['documents'][0]) if 'documents' in top else top)['Music'][0]), (m.ls(top['documents'][0]) if 'documents' in top else top)['Music'][0]
    for n in range(t.n):
        kind = device(); way = R.choice(['up', 'down']); where = f'round {n}, {kind}, {way}'; count(kind); name, data = f'mode{n}.tns', R.randbytes(R.choice([300000, 3000000 if t.start != 'used' else 600000]))
        if not t.ok(kind != 'nothing', f'{where}: no nDrive', True): break
        if kind == 'mtp':
            m = Mtp(e); t.ok(m.open(), f'{where}: nDrive does not answer', True); L, folder = music(m); want = want or md5(m.download(L['exact.wav.tns'][0]))
            if way == 'up': m.begin_upload(folder, name, data)
            else: m.begin_download(L['exact.wav.tns'][0])
        else:
            t.ok(D.attach() and D.read() and D.clean(), f'{where}: reading the drive', True); at = '::/documents/Music' if D.mt('mdir', '-b', '::/documents').returncode == 0 else '::/Music'
            with open(f, 'wb') as g: g.write(data)
            D.keep(); t.ok(D.mt('mcopy', '-o', f, f'{at}/{name}').returncode == 0, 'mcopy'); e.meanwhile(True); D.ranges(*(('write', D.changed()) if way == 'up' else ('read', range(2048, 40000))))
        e.wait(R.choice([0, 30, 300, 1000, 2500])); before = e.busy(); go_home(e) if R.random() < 0.3 else None; k = 0
        while not status(e.image()) and k < 9:                           # ("Document Received" can be first, if the copy is done)
            k += 1; close_boxes(e); e.chord('ctrl', 'u')
            for _ in range(15):
                if status(e.image()): break
                e.wait(200)
        e.wait(700)
        if not t.ok(status(e.image()), f"{where}: nDrive's dialog does not come", True): break
        e.key('tab'); e.wait(300); e.key('enter'); e.wait(1000)
        for k in range(2): [e.key('tab') for _ in range(R.randint(0, 1))]; e.wait(300); e.key('enter'); e.wait(1200)
        for _ in range(60):
            if not nested(): break
            e.wait(500)
        t.ok(not nested(), f'{where}: the options stay open', True); gone = 'msc device detached' in ''.join(e.out[-400:]); count('changed' if gone else 'not changed'); t0 = e.now()
        while not gone and e.busy() and e.now() - t0 < 60000: e.wait(200)
        done = not e.busy(); e.cmd('msc cancel'); e.meanwhile(False); e.wait(R.choice([0, 1000, 4000])); close_boxes(e); go_home(e); to_corner(e); how, what = rest(e, s); t.ok(how != 'MISSED', f'{where}: afterwards no panel, {how}, {what}', True); e.key('esc'); e.wait(600)
        kind = device()
        if not t.ok(kind != 'nothing' and not e.notes, f'{where}: afterwards no nDrive, {e.notes[:1]}', True): break
        if kind == 'mtp': m = Mtp(e); t.ok(m.open(), f'{where}: the new device does not answer', True); L, folder = music(m); size = L.get(name, (0, None))[1]; wav = md5(m.download(L['exact.wav.tns'][0])) if n % 3 == 0 or way == 'down' else want
        else:
            t.ok(D.attach() and D.read() and D.clean(), f'{where}: reading the new drive', True); at = '::/documents/Music' if D.mt('mdir', '-b', '::/documents').returncode == 0 else '::/Music'
            has = lambda x: open(f, 'rb').read() if D.mt('mcopy', '-n', '-o', f'{at}/{x}', f).returncode == 0 else None; back = has(name); size = None if back is None else len(back); wav = md5(has('exact.wav.tns')); want = want or wav
        t.ok(size in (None, len(data)) and (size or not (done and way == 'up' and not gone)), f'{where}, then {kind}: of the file {size} of {len(data)} bytes are there{", and the copy was done" if done else ""}', True); t.ok(wav == want, f'{where}, then {kind}: another file has changed', True)
        e.cmd('msc unplug', 'msc off', 'unplug'); e.wait(2500); close_boxes(e); bad, _ = e.heap(); t.ok(not bad and not e.notes and e.hits({'g': 0x102ffea8}, 1500)['g'], f'{where}: {bad or e.notes[:1]}', True)
        if e.notes: break
    D.done(); os.path.exists(f) and os.unlink(f)
t.done(', '.join(f'{v} {k}' for k, v in sorted(did.items())))
