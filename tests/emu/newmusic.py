#!/usr/bin/env python3
"""A computer copies and deletes songs through nDrive while nTune is resident and paused:
the next time nTune opens the library is right, and the paused song's own file can go."""
from common import *
t = Test(__doc__)
with t.emu() as (e, s):
    leave(e, s); tracks = lambda: s.get('lib', 4); n0 = tracks()
    def computer(work):
        e.cmd('plug none'); e.wait(1200); e.cmd('portoff', 'ls /'); m = Mtp(e); t.ok(m.open(), 'nDrive does not answer')
        top = m.ls(); docs = m.ls(top['documents'][0]); work(m, docs['Music'][0]); e.cmd('msc unplug', 'msc off'); e.wait(300); e.cmd('unplug'); e.wait(3500); close_boxes(e)
    def look():
        e.key('esc'); e.wait(600); t.ok(open_ntune(e, s=s), 'nTune not found'); e.wait(4500); n = tracks(); leave(e, s); return n
    song = open(os.path.join(MUSIC, 'b2.mp3'), 'rb').read()
    def add(m, mus):
        for f, d in (('new1.mp3', song), ('new2.mp3.tns', song[:900000])): t.ok(m.upload(mus, f, d) == 0x2001, f'{f} cannot be copied')
    computer(add); n = look(); t.ok(n == n0 + 2, f'two songs copied: {n} tracks, before {n0}')
    n = look(); t.ok(n == n0 + 2, f'nothing new: {n} tracks')
    def rm(m, mus):
        l = m.ls(mus); a = [h for f, (h, _, _) in l.items() if f.startswith('new1')]; t.ok(a and m.delete(a[0]) == 0x2001, 'a new song cannot be deleted')
        nb = m.ls(l['NightBus'][0]); b = [h for f, (h, _, _) in nb.items() if f.startswith('b1')]; t.ok(b and m.delete(b[0]) == 0x2001, 'the paused song cannot be deleted')
    computer(rm); n = look(); t.ok(n == n0, f'one of them and the paused song deleted: {n} tracks')
    e.cmd('plug audio'); e.wait(300); open_ntune(e, s=s); e.wait(2500)
    if s.byte('state') != PLAYING: e.key('5'); e.wait(1500)
    if s.byte('state') != PLAYING: e.key('tab'); e.key('tab'); e.key('tab'); e.key('enter'); e.wait(3000)
    a = e.audio()['packets']; e.wait(2000); t.ok(e.audio()['packets'] - a > 1500, f'no music afterwards (state {s.get("state")})', True)
t.done()
