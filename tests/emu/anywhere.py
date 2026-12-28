#!/usr/bin/env python3
"""A computer works on the calculator's files through nDrive while TI-OS is wherever random keys and presses have led: songs, documents, programs and junk
are copied, replaced, renamed, moved and deleted, also the open document, the folder on the screen and the song that is to play next. The cable comes and
goes, and nDrive's messages are answered with Open, Go To, OK or Esc, or left alone. Nothing may crash or hang, a copy must arrive whole, and afterwards
nTune, its corner and nDrive work as before."""
from common import *
from walk import Walk
t = Test(__doc__, mhz=Real(), n=40, song='light'); R = t.R; did = {}; silent = 0
if t.start == 'music': sys.exit('there is no nDrive on this calculator')
class Host(Mtp):
    def folder(self, parent, name): return self.op(0x100c, (STORAGE, parent), data=struct.pack('<IHHIHIIIIIIIHII', STORAGE, 0x3001, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0) + self.pstr(name) + b'\0\0\0')[0]
    def rename(self, h, name): return self.op(0x9804, (h, 0xdc07), data=self.pstr(name))[0]
    def move(self, h, parent): return self.op(0x1019, (h, STORAGE, parent))[0]
from mtp import STORAGE
import struct
def count(k): did[k] = did.get(k, 0) + 1
with t.emu() as (e, s):
    w = Walk(e, R); h = None; docs = {}
    def connect():
        e.cmd('plug none'); e.wait(R.choice([300, 1500])); e.cmd('portoff'); e.wait(300); e.cmd('ls /'); x = Host(e)
        for _ in range(8):                                      # TI-OS may be busy with what it has been asked for
            opened = ndrive_is(e) == 'mtp' and x.open()
            if ndrive_is(e) == 'drive' or opened and 'documents' not in (x.ls() or ['documents']): count('other options'); ndrive_options(e, s, False, False); x = Host(e); continue            # (the random keys have found nDrive's)
            if opened: return x
            e.wait(1500)
    def unplug(): e.cmd('msc unplug', 'msc off', 'unplug'); e.wait(R.choice([100, 1000, 3000])); count('unplugged')
    def answer():
        k = R.choice(['Open', 'Open', 'Go To', 'OK', 'Esc', 'left alone']); count(k); e.cmd('echo # answer ' + k)
        if k in ('Go To', 'OK'): e.key('tab'); e.wait(200)
        if k == 'OK': e.key('tab'); e.wait(200)
        if k != 'left alone': e.key('esc' if k == 'Esc' else 'enter'); e.wait(R.choice([300, 1500, 4000]))
    def operation():
        """one thing that somebody does with the files on the computer"""
        global silent
        top = h.ls(); d = top and h.ls(top['documents'][0]) if top else None
        if not d: silent += 1; return
        stuff = d['Stuff'][0] if 'Stuff' in d else (h.folder(d and top['documents'][0], 'Stuff'), h.ls(top['documents'][0]).get('Stuff', (None,))[0])[1]
        if stuff is None: silent += 1; return
        mus = d['Music'][0] if 'Music' in d else stuff; where = R.choice([stuff, stuff, mus]); L = h.ls(where) or {}; files = [k for k, v in L.items() if not v[2]]; folders = [k for k, v in L.items() if v[2]]
        op = R.choice(['copy', 'copy', 'copy', 'copy', 'replace', 'rename', 'move', 'folder', 'delete', 'delete', 'delete folder']); f = R.choice(files) if files else None; e.cmd(f'echo # {op} {f}'); r = 0x2001
        if op in ('copy', 'replace'):
            kind = R.choice(['document', 'document', 'song', 'program', 'junk']); data = {'document': R.choice(DOCS), 'song': SONG[:R.choice([1000, 70000, 400000])], 'program': PROGRAM, 'junk': R.randbytes(R.choice([0, 1, 511, 512, 5000, 200000]))}[kind]
            name = f if op == 'replace' and f else f'{kind}{R.randint(0, 6)}.' + {'song': 'ogg'}.get(kind, 'tns')
            if name in L: h.delete(L[name][0])                  # (that is how a computer replaces a file)
            if R.random() < 0.35:                               # somebody uses the calculator meanwhile
                data = SONG[:R.choice([800000, 1500000])] if kind == 'song' else data * (1 + 600000 // max(len(data), 1)) if kind == 'junk' else data; r = h.begin_upload(where, name, data); count('meanwhile'); t0 = e.now()
                if r == 0x2001:
                    while e.busy() and e.now() - t0 < 60000 and not e.notes: w.go(1); received(e.image()) and R.random() < 0.5 and answer()
                    r = h.end()[0]
            else: r = h.upload(where, name, data)
            count(kind)
            if r == 0x2001: x = (h.ls(where) or {}).get(name); t.ok(x and h.download(x[0]) == data, f'{name}, {len(data)} bytes, has not arrived whole', True)
        elif op == 'folder': r = h.folder(where, f'folder{R.randint(0, 3)}'); count(op)
        elif op == 'delete folder' and folders and where == stuff: r = h.delete(L[R.choice(folders)][0]); count(op)
        elif f and op == 'rename': r = h.rename(L[f][0], f'renamed{R.randint(0, 9)}.' + f.rsplit('.', 1)[-1]); count(op)
        elif f and op == 'move': r = h.move(L[f][0], stuff if where == mus else (L[R.choice(folders)][0] if folders else mus)); count(op)
        elif f and op == 'delete': r = h.delete(L[f][0]); count(op)
        if r == 0: silent += 1
    def calm(where):
        """back to the home screen: is everything at work?"""
        for _ in range(12):                                     # (the home key does not close a dialog)
            if s.byte('ui_active'): leave(e, s)
            if not e.display_on(): e.key('on'); e.wait(2500)
            if is_home(e.image()): break
            e.key('esc'); e.wait(700); e.key('on'); e.wait(1200)
        if not t.ok(is_home(e.image()) or received(e.image()), f'{where}: TI-OS does not go home', True): return False
        if received(e.image()): e.key('esc'); e.wait(700)
        e.wait(2500); received(e.image()) and (e.key('esc'), e.wait(700)); to_corner(e); how, what = rest(e, s); t.ok(how != 'MISSED', f'{where}: no panel, {what}', True); count('panels' if how == 'ok' else what); e.key('esc'); e.wait(700)
        bad, _ = e.heap(); return t.ok(not bad and not e.notes, f'{where}: {bad}')
    SONG = open(os.path.join(MUSIC, 'b1.ogg'), 'rb').read(); PROGRAM = open(TNS, 'rb').read(); h = connect()
    if t.ok(h, 'nDrive does not answer', True):
        x = h.ls(h.ls()['documents'][0]); DOCS = [h.download(h.ls(x[d][0])[f + '.tns'][0]) for d, f in (('Examples', 'Getting Started'), ('MyLib', 'linalg'), ('MyLib', 'numtheory'), ('MyWidgets', 'stopwatch'), ('PyLib', 'ti_hub'))]     # TI's own
        for n in range(t.n):
            way = w.go(3); where = f'round {n}, {way}'
            if e.notes: break
            if not h:
                h = connect(); e.cmd('echo # connected')
                if e.notes or not t.ok(h, f'{where}: nDrive does not answer', True): break
            for _ in range(R.randint(1, 3)): operation()
            for _ in range(R.choice([0, 2, 6, 14])): e.wait(250)
            if received(e.image()): answer()
            if R.random() < 0.3: e.chord('ctrl', 'u'); e.wait(900); count('Ctrl+U'); R.random() < 0.7 and (e.key('esc'), e.wait(400))
            if R.random() < 0.4: w.go(2)
            if R.random() < 0.4: unplug(); h = None
            if received(e.image()): answer()
            if s.byte('ui_active') and R.random() < 0.7: leave(e, s)
            if e.notes or n % 5 == 4 and not calm(where): break
        if h: unplug()
    t.ok(not e.notes, f'after {where}') if h or did else None; h and calm('at the end')
t.done(f'the computer had no answer {silent} times; ' + ', '.join(f'{v} {k}' for k, v in sorted(did.items())))
