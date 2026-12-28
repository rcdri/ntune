#!/usr/bin/env python3
"""What else a calculator's port meets: a charger, a computer with TI's software or without it, one that goes to sleep and wakes. nTune is
paused, on its own screen, in the background or with its panel open, and Play is pressed while the cable is in, at any moment: nTune must
say so and leave the port alone, the computer finds the calculator and nDrive all the same, and with the earphones in again the music plays."""
from common import *
t = Test(__doc__, mhz=Real(), n=24, song='light'); R = t.R; plays = 0
def drives(e): return ' vbus 1 ' in e.cmd('otg')
def asks(e, s, what):
    """Play, wherever nTune is"""
    if not s.byte('ui_active') and not s.byte('hud'): to_corner(e, rest=2600)
    if not t.ok(s.byte('ui_active') or s.byte('hud'), f'no panel: {what}', True): return
    e.key('5'); e.wait(R.choice([300, 1500])); t.ok(s.byte('state') != PLAYING and not drives(e) and not s.byte('output_open'), f'nTune takes the port: state {s.byte("state")}, {what}', True)
    if s.byte('hud'): e.key('esc'); e.wait(500)
with t.emu() as (e, s):
    go_home(e); to_corner(e, rest=2600); e.key('5'); e.wait(600); e.key('esc'); e.wait(700); t.ok(s.byte('state') == PAUSED, 'not paused', True)
    for k in range(t.n):
        kind = ('charger', 'computer', 'silent', 'sleeps')[k % 4]; where = R.choice(['TI-OS', 'panel', 'screen']); g1, g2, g3 = (R.choice([30, 100, 300, 700, 2000, 5000]) for _ in range(3)); what = f'round {k}: {kind}, {where}, {g1}, {g2}, {g3} ms'
        if where == 'screen': open_ntune(e, s=s); e.wait(1200)
        elif s.byte('ui_active'): leave(e, s)
        e.cmd('plug none'); e.wait(g1)
        if where == 'panel': to_corner(e, rest=2600)
        e.cmd('portoff', 'cable ' + ('charger' if kind == 'charger' else 'computer')); e.wait(g2); asks(e, s, what)
        if kind == 'sleeps': e.cmd('cable suspend'); e.wait(g3); asks(e, s, what); e.cmd('cable resume'); e.wait(g3)
        if kind != 'charger':
            r = e.cmd('ls /'); t.ok('ntune/' in r, f'the computer does not find the calculator, {what}', True)
            if t.start != 'music': m = Mtp(e); t.ok(m.open() and m.ls(), f'nDrive does not answer, {what}', True); asks(e, s, what); e.cmd('msc off')
        else: e.wait(g3)
        e.cmd('unplug', 'cable out'); e.wait(g3); a = e.audio()['packets']; e.cmd('plug audio'); e.wait(900)
        if not s.byte('ui_active') and not s.byte('hud'): to_corner(e, rest=2600)
        if s.byte('state') != PLAYING: e.key('5')               # (it plays already if the last Play came while the port was just being given back)
        e.wait(3000); n = e.audio()['packets'] - a; plays += t.ok(s.byte('state') == PLAYING and n >= 1500, f'no music with the earphones in again: {n} ms of it, {what}', True)
        if s.byte('hud') or s.byte('ui_active'): e.key('5'); e.wait(500)
        else: to_corner(e, rest=2600); e.key('5'); e.wait(500)
        if s.byte('hud'): e.key('esc'); e.wait(500)
        if e.notes: break
    t.ok(go_home(e) and e.move_to(200, 100) and s.byte('state') == PAUSED, 'at the end', True)
t.done(f'the music came back {plays} times')
