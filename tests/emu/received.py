#!/usr/bin/env python3
"""A computer copies files through nDrive, and sometimes deletes them again, while the calculator shows a dialog of TI-OS, perhaps with its list open, a
menu, nTune's screens or its panel. nDrive's "Document Received" waits until all that is closed, and TI-OS stays where it was. (The nDrive of November did
not wait, and opened the file browser: the calculator restarted when the dialog or the page sorter's menu was closed.)"""
from common import *
t = Test(__doc__, n=11, song='light'); R = t.R; told = 0; WHERE = ['list', 'dialog', 'menu', 'home', 'nTune', 'panel', 'sorter', 'handheld', 'app', 'browser', 'list']
if t.start == 'music': sys.exit('there is no nDrive on this calculator')
def view(e): return e.peek(e.peek(e.peek(0x113c66cc) + 0x6e4) + 0x1c) & 255           # 0 home, 1 document, 2 Scratchpad, 3 page sorter, 4 browser
with t.emu() as (e, s):
    for n in range(t.n):
        where = WHERE[n % len(WHERE)]; gone = R.random() < 0.3; dialog = where in ('list', 'dialog', 'handheld'); e.cmd('plug none'); e.wait(R.choice([600, 2000])); go_home(e)
        if where in ('list', 'dialog'): e.key('5'); e.wait(900); e.key('1'); e.wait(2500)
        if where == 'list': e.press(); e.wait(1200)
        if where == 'handheld': e.key('5'); e.wait(900); e.key('3'); e.wait(2500); e.press(); e.wait(1200)
        if where == 'menu': e.key('5'); e.wait(900)
        if where == 'app': e.key('a'); e.wait(2500)
        if where == 'browser': e.key('2'); e.wait(6000)
        if where == 'sorter':                                   # a new document's page sorter, with its menu open
            e.key('1'); e.wait(1800)
            if asks_to_save(e.image()): e.key('tab'); e.wait(400); e.key('enter'); e.wait(2500)
            e.key('1'); e.wait(5000); e.chord('ctrl', 'up'); e.wait(2000); e.key('menu'); e.wait(1200)
        if where == 'nTune': t.ok(open_ntune(e, s=s), 'nTune does not open'); e.wait(800)
        if where == 'panel': to_corner(e, rest=2600); t.ok(s.byte('hud'), 'no panel')
        v = view(e); e.cmd('portoff'); e.wait(300); e.cmd('ls /'); m = Mtp(e)
        if not t.ok(m.open() and not e.notes, f'{where}: nDrive does not answer', True): break
        mus = m.ls(m.ls()['documents'][0])['Music'][0]; f = f'new{n}.ogg'
        t.ok(m.upload(mus, f, os.urandom(R.choice([3000, 70000, 300000]))) == 0x2001, f'{where}: the file does not arrive', True)
        if gone: t.ok(m.delete(m.ls(mus)[f][0]) == 0x2001, f'{where}: it cannot be deleted')
        e.cmd('msc unplug', 'msc off', 'unplug', 'plug none'); early = False
        for _ in range(R.choice([8, 16, 30])): e.wait(250); early |= (dialog or where in ('menu', 'sorter')) and received(e.image())
        t.ok(not e.notes and not early, f'{where}: "Document Received" on top of a dialog of TI-OS', True)
        if received(e.image()): pass                            # (it has come already: the panel closes by itself after a while)
        elif where == 'panel': s.byte('hud') and (e.key('esc'), e.wait(500))   # (an Esc after it closed by itself would wait for the message)
        elif s.byte('ui_active'): leave(e, s)
        elif dialog or where in ('menu', 'sorter'):             # the list first, then the dialog (one Esc more would be for the message)
            for _ in range(1 if where in ('dialog', 'menu', 'sorter') else 2): received(e.image()) or (e.key('esc'), e.wait(700))
        came = False
        for _ in range(40):                                     # (on a full calculator TI-OS looks at its folders for some seconds first)
            if came := received(e.image()): break
            e.wait(250)
        told += came; t.ok((came or gone) and not e.notes, f'{where}: a file has been copied, and "Document Received" does not come', True); e.key('esc'); e.wait(900)
        if received(e.image()): e.key('esc'); e.wait(700)
        if where != 'nTune': t.ok(view(e) == v, f'{where}: TI-OS shows view {view(e)}, it was {v}', True)
        go_home(e); to_corner(e); how, what = rest(e, s); t.ok(how == 'ok', f'{where}, then the corner: {how}, {what}', True); e.key('esc'); e.wait(700)
    if not e.notes: bad, k = e.heap(); t.ok(not bad, bad)
t.done(f'{t.n} files, announced {told} times')
