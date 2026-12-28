#!/usr/bin/env python3
"""TI-OS's standby, after TI-OS's own time for it (3 minutes; with a light song it is set to 30 s): while music plays only the display goes
off, On brings back what was there, the corner works; earphones pulled out with the
display off, a paused session running out, Ctrl+On everywhere, the pad touched with the
display off. And all that when nTune does not hear of it from TI-OS, because an event callback of
another program has TI-OS's event task just then (nDrive's "Document Received")."""
from common import *
t = Test(__doc__)
def soon(e):
    if t.song == 'light': e.poke(0x113ea3ac, 3000)              # TI-OS's standby time, in 1/100 s
def st(e, s): return ('display on' if e.display_on() else 'display off', s.byte('state'), bool(s.byte('ui_active')))
def until_off(e, limit=260):
    for _ in range(limit * 2):
        e.wait(500)
        if not e.display_on(): return True
    return False
def heard(e, ms): a = e.audio()['packets']; e.wait(ms); return e.audio()['packets'] - a
with t.emu() as (e, s):                                         # in the background
    soon(e)
    go_home(e); t.ok(until_off(e), 'TI-OS does not go into standby'); e.wait(10000)
    t.ok(heard(e, 20000) >= 19990, 'the music stops with the display off')
    e.key('on'); e.wait(2500); t.ok(e.display_on() and s.byte('state') == PLAYING, f'after On: {st(e, s)}', True)
    e.stroke(300, 200); to_corner(e, rest=2600); t.ok(s.byte('hud'), 'the corner does not work after On', True); e.key('esc'); e.wait(500)
    t.ok(until_off(e), 'no second standby'); e.cmd('plug none'); e.wait(8000); t.ok(not s.byte('output_open'), 'earphones out with the display off: the port is still held')
    e.wait(20000); e.key('on'); e.wait(3000); e.cmd('plug audio'); e.wait(500); open_ntune(e, s=s); e.wait(2000); e.key('5'); e.wait(3500)
    t.ok(s.byte('state') == PLAYING and heard(e, 1000) > 900, f'playing again: {st(e, s)}', True)
with t.emu() as (e, s):                                         # from nTune's own screen
    soon(e)
    open_ntune(e, s=s); e.wait(1500); e.key('tab'); e.wait(300); before = s.get('tab')
    t.ok(until_off(e), "no standby from nTune's screen"); t.ok(heard(e, 15000) >= 14990, "the music stops with the display off (nTune's screen)")
    e.key('on'); e.wait(2700); t.ok(st(e, s) == ('display on', PLAYING, True) and s.get('tab') == before, f'On does not bring nTune back: {st(e, s)}', True)
    e.key('5'); e.wait(500); t.ok(s.byte('state') == PAUSED, 'the first key after On is lost')
    t.ok(until_off(e), 'no standby while paused')
    for _ in range(80):
        e.wait(10000)
        if not s.byte('output_open'): break
    t.ok(not s.byte('output_open'), 'paused for 13 min: the port is still held'); e.wait(8000); e.key('on'); e.wait(3000)
    if not s.byte('ui_active'): open_ntune(e, s=s); e.wait(2000)
    e.key('5'); e.wait(3500); t.ok(s.byte('state') == PLAYING and heard(e, 1000) > 900, f'playing after that: {st(e, s)}', True)
    for r in range(2):
        e.switch_off(); e.wait(3000); t.ok(not e.display_on(), 'Ctrl+On on nTune\'s screen does nothing', True); e.wait(3000)
        e.key('on'); e.wait(2700); t.ok(st(e, s) == ('display on', PLAYING, True), f'and On: {st(e, s)}', True)
    e.key('on'); e.wait(1500); t.ok(not s.byte('ui_active'), 'On does not leave nTune', True)
    e.switch_off(); e.wait(3000); t.ok(not e.display_on(), 'Ctrl+On in TI-OS'); e.key('on'); e.wait(2700); t.ok(st(e, s) == ('display on', PLAYING, False), f'and On: {st(e, s)}', True)
    to_corner(e, rest=2600); t.ok(s.byte('hud'), 'no panel'); e.switch_off(); e.wait(3000); t.ok(not e.display_on(), 'Ctrl+On in the panel', True); e.key('on'); e.wait(2700)
    t.ok(e.display_on() and s.byte('state') == PLAYING, f'and On: {st(e, s)}', True); t.ok(e.audio()['gaps'] == 0, 'gaps in the music')
with t.emu() as (e, s):                                         # the pad touched with the display off (a pocket)
    soon(e)
    for r in range(3):
        go_home(e); e.switch_off(); e.wait([3500, 400, 3500][r])
        if r == 1: e.key('5'); e.wait(3000)                     # a key while it is still falling asleep
        t.ok(not e.display_on(), 'Ctrl+On in TI-OS', True)
        for _ in range(3): to_corner(e, rest=2600); t.ok(not s.byte('hud') and not s.byte('ui_active'), 'the corner opens the panel with the display off'); e.stroke(900, 500, ms=250); e.wait(300)
        if r == 2: to_corner(e)                                 # the arrow is still there when the display comes back
        e.key('on'); e.wait(2700); t.ok(st(e, s) == ('display on', PLAYING, False), f'and On: {st(e, s)}', True)
        e.stroke(700, 400, ms=250); e.wait(200); to_corner(e, rest=2600); t.ok(s.byte('hud'), 'the corner does not work after On', True); e.key('esc'); e.wait(700)
    a = e.audio(); t.ok(a['gaps'] == 0, f'{a["gaps"]} gaps ({a["lost_ms"]} ms) in the music')
with t.emu() as (e, s):                                         # keys pressed with the display off: TI-OS gets them, nTune must not come up in the dark and take them
    soon(e)
    for r in range(3):
        open_ntune(e, s=s); e.wait(1500); t.ok(s.byte('ui_active'), 'nTune does not open', True); track = e.mem(s.addr('fmt_line'), 40); e.switch_off(); e.wait([3500, 6000, 12000][r])
        t.ok(not e.display_on() and not s.byte('ui_active'), "Ctrl+On on nTune's screen", True)
        for k in t.R.sample(['5', '9', '7', 'tab', 'esc', 'a', 'minus', 'menu', 'space', 'r'], 6):
            e.key(k); e.wait(t.R.choice([100, 700])); t.ok(e.display_on() or not s.byte('ui_active'), f'the key {k} opens nTune with the display off', True)
        e.press(); e.wait(300); t.ok(not e.display_on() and not s.byte('ui_active'), 'a press of the pad opens nTune with the display off', True)
        t.ok(s.byte('state') == PLAYING and s.byte('deep') and (t.song != 'light' or e.mem(s.addr('fmt_line'), 40) == track), f'keys in the dark change the music: {st(e, s)}', True)
        e.key('on'); e.wait(3500); t.ok(st(e, s) == ('display on', PLAYING, True), f'and On: {st(e, s)}', True); leave(e, s)
    a = e.audio(); t.ok(a['gaps'] == 0, f'{a["gaps"]} gaps ({a["lost_ms"]} ms) in the music')
with t.emu() as (e, s):                                         # On again while TI-OS is still going to sleep: it hears that, or not, or only half
    for d in t.R.sample(range(0, 2000, 50), 9):
        open_ntune(e, s=s); e.wait(1500); t.ok(s.byte('ui_active'), 'nTune does not open', True); e.switch_off(); e.wait(d); e.key('on'); e.wait(4000)
        for k in ('', 'a'):
            if k: e.key(k); e.wait(700)
            t.ok(e.display_on() == bool(s.byte('ui_active')) and s.byte('state') == PLAYING, f'On {d} ms after Ctrl+On{", then " + k if k else ""}: {st(e, s)}', True)
        if not e.display_on(): e.key('on'); e.wait(3500)
        t.ok(st(e, s) == ('display on', PLAYING, True), f'On {d} ms after Ctrl+On, and once more: {st(e, s)}', True); leave(e, s)
with t.emu() as (e, s):                                         # nTune does not hear that TI-OS goes to sleep, or that it is awake
    for screens, deaf in ((0, 'On'), (1, 'On'), (0, 'off'), (1, 'off'), (0, 'both'), (1, 'both')):
        what = f'{"nTune" if screens else "TI-OS"} on the screen, "{deaf}" not heard'
        if screens: open_ntune(e, s=s); e.wait(1500); t.ok(s.byte('ui_active'), 'nTune does not open', True)
        else: go_home(e)
        e.switch_off()
        if deaf != 'On':
            for _ in range(100):
                if not s.byte('ui_active'): break
                e.wait(10)
            in_hook(e, s, True)
        e.wait(3500); t.ok(not e.display_on(), f'{what}: the display is on', True)
        if deaf == 'off': in_hook(e, s, False)
        if deaf != 'both': to_corner(e, rest=2600); t.ok(s.byte('os_asleep') and not s.byte('hud') and not s.byte('corner_fired'), f'{what}: the corner works with the display off')
        if deaf == 'On': in_hook(e, s, True)
        e.key('on'); e.wait(1500); in_hook(e, s, False); e.wait(1500); t.ok(st(e, s) == ('display on', PLAYING, bool(screens)) and not s.byte('os_asleep'), f'{what}: after On {st(e, s)}, asleep: {s.byte("os_asleep")}', True)
        if screens: leave(e, s); e.wait(500)
        e.stroke(700, 400, ms=250); e.wait(200); to_corner(e, rest=2600); t.ok(s.byte('hud'), f'{what}: the corner does not work after On', True); e.key('esc'); e.wait(700)
    a = e.audio(); t.ok(a['gaps'] == 0, f'{a["gaps"]} gaps ({a["lost_ms"]} ms) in the music')
t.done()
