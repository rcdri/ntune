#!/usr/bin/env python3
"""The panel once more: the pointer still sits in the corner, asleep (TI-OS hides it 6 s
after the last touch) or awake (in Geometry it never sleeps), perhaps a few pixels off.
TI-OS shows a hidden pointer again only for a quick stroke; the older pad wants it quicker still.
And a finger that is back in the corner while the panel, or nTune, is only just closing counts like any other;
one that has been there all the time does not. Nor does one that TI-OS only believes to be there: when an arrow key (the
pad's edge) is let go so quickly that button and finger are gone in the same report, its state says "a finger" until the next one."""
from common import *
t = Test(__doc__, start='music', mhz=150, n=6); R = t.R; k = 3 if t.pad == 'synaptics' else 1
with t.emu() as (e, s):
    for app in ('home', 'Geometry'):
        go_home(e)
        if app == 'Geometry': e.key('1'); e.wait(3000); e.key('3'); e.wait(6000)
        to_corner(e); e.wait(300)
        for n in range(t.n):
            for how in ('push and rest', 'push and lift', 'wiggle and rest'):
                e.key('esc'); e.wait(7000)
                if app == 'home': t.ok(not e.awake(), 'the pointer should be asleep')
                per, noise = R.choice([10, 16, 20, 25]), R.choice([1, 2, 3, 4, 6, 8]); x, y = (R.randint(700, 1700), R.randint(500, 1200)) if k == 1 else (R.randint(1000, 1900), R.randint(300, 900))
                far = lambda: R.uniform(-40, 40)
                pts = {'push and rest': [(0, x, y), (150, x - 300 * k, y + 250 * k), (3600, x - 300 * k + far(), y + 250 * k + far())],
                       'push and lift': [(0, x, y), (150, x - 300 * k, y + 250 * k), (170, x - 310 * k, y + 255 * k)],
                       'wiggle and rest': [(0, x, y), (120, x + 120, y - 60), (300, x - 200 * k, y + 150 * k), (3600, x - 200 * k, y + 150 * k)]}[how]
                a = e.tip(); t0 = e.now(); e.finger(pts, period=per, noise=noise, rng=R, wait=False); hit = None
                while not hit and e.now() - t0 < 3600: e.wait(50); hit = s.byte('hud')
                t.ok(hit, f'{app}: no panel: {how} from {a}, a report every {per} ms, noise {noise}')
                e.lift(); e.key('esc'); e.wait(500)
                # sometimes the arrow is left where the finger's creep took it, else back into the corner
                if ((e.tip()[0] - 1) ** 2 + (e.tip()[1] - 2) ** 2) ** .5 > 13 or R.random() < .5: to_corner(e); e.wait(300)          # (from 14 px on it has left the corner)
    go_home(e); PUSH = [(0, 1000, 600), (120, 600, 950)]; took = []; ghosts = 0; g0 = s.get('ghosts')
    for n in range(10 * t.n):
        where, gap = ('panel', 'screens', 'held', 'panel')[n % 4], 10 * R.randint(-5, 35)
        if where == 'screens': open_ntune(e, s=s); e.wait(1200); to_corner(e); e.lift(); e.wait(40)
        else:
            to_corner(e); e.finger(PUSH + [(9000, 600, 950)], wait=False); e.wait(2300); t.ok(s.byte('hud'), 'no panel', True)
            if where == 'panel': e.cmd('tpclear'); e.finger([(0, 600, 950), (20, 600, 950)]); e.wait(300)
        ghost = where != 'held' and R.random() < 0.4
        ghosts += ghost
        if ghost: e.finger([(0, 2250, 845), (140, 2250, 845)], click=[(40, 9999)]); e.wait(1200); t.ok(e.peek(0x1144dcbc) and not e.peek(0x1144e1e4) & 255, 'TI-OS does not believe in a finger')
        t.ok(max(e.tip()) < 12, f'the arrow is not in the corner: {e.tip()}'); k = 'on' if where == 'screens' else 'esc'; e.cmd('hold ' + k); e.wait(60 + min(gap, 0)); gap < 0 or (e.cmd('release ' + k), e.wait(gap)); t0 = e.now(); shut = opened = None
        if where != 'held': e.finger(PUSH + [(3600, 600, 950)], wait=False)
        if gap < 0: e.wait(-gap); e.cmd('release ' + k)
        while e.now() - t0 < 3500 and not opened:
            e.wait(10)
            if not shut: shut = not s.byte('ui_active') and e.now()
            elif s.byte('hud'): opened = e.now()
        if where == 'held': t.ok(shut and not opened, 'the finger has been there all the time, and the panel has come again')
        elif t.ok(opened, f'the {where} closed, and {60 + gap} ms after the key the finger is back in the corner{", after a quick arrow key" * ghost}: no panel', True): took.append(opened - t0)
        e.cmd('tpclear'); e.lift(); e.key('esc'); e.wait(600)
        if s.byte('ui_active'): leave(e, s)
    t.ok(s.get('ghosts') - g0 >= ghosts, f'{ghosts} fingers that TI-OS only believed in, and nTune has noticed {s.get("ghosts") - g0}')
t.done(f'back in the corner while nTune closes {len(took)} times, {ghosts} after a quick arrow key: a panel {min(took, default=0):.0f} to {max(took, default=0):.0f} ms later')
