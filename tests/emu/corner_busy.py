#!/usr/bin/env python3
"""The corner while TI-OS computes. After a second its clock stands in for the pointer, and no
panel can open before it is done. But the time in the corner counts, whether the finger stays
there or not: the panel is there as soon as TI-OS is free again. Unless the finger has taken the arrow
away in the meantime: then nothing opens by itself later on. And if TI-OS's event task happens to
be in nTune's own hook when the time is up, it does not hear nTune's call: it must be called again."""
from common import *
t = Test(__doc__, n=4); R = t.R; ms = []
KEYS = {'(': 'pleft', ')': 'pright', '*': 'mult'}
with t.emu() as (e, s):
    go_home(e); e.key('a'); e.wait(2500)
    for n in range(t.n):
        to_corner(e); how = ('rest', 'lift', 'leave')[n % 3]; clock = 0; opens = s.get('corner', 16)
        for k in 'factor(' + R.choice(['30000000001*30000000013', '40000000003*40000000031']) + ')': e.key(KEYS.get(k, k), 60)
        e.wait(300); e.cmd('tpq 102ffea8 get_event', 'tpclear'); e.key('enter', 60); e.wait(R.randint(100, 800))
        e.finger([(0, 1000, 600), (120, 600, 950), ({'rest': 9000, 'lift': 300, 'leave': 2400}[how], 600, 950)], noise=R.choice([1, 3, 6]), rng=R, wait=False)
        def asked(): return int(re.search(r'get_event hits (\d+)', e.cmd('tpstat'))[1])
        t0 = e.now(); hits = 0; quiet = t0; free = opened = gone = None
        if how == 'leave':
            e.wait(2650); hits = asked(); t.ok(s.byte('corner_fired') and s.get('corner', 16) == opens + 1 and not s.byte('hud'), 'the time in the corner is not up, or TI-OS is not busy: this proves nothing', True)
            e.stroke(R.randint(700, 1000), -R.randint(400, 700), ms=200); e.wait(300); gone = e.now(); t.ok(asked() == hits, 'TI-OS was free before the arrow had left: this proves nothing', True); quiet = t0
            t.ok(not s.byte('corner_fired') and s.get('corner', 16) == opens, f'the arrow has gone to {e.tip()}, and the panel would still come', True)
        while e.now() - t0 < 60000 and not opened and not (gone and free and e.now() - free > 2500):
            e.wait(50); h = asked(); clock |= e.peek(0x1148d1fc) == 7
            if h != hits:
                if not free and e.now() - quiet > 1000: free = e.now()
                hits = h; quiet = e.now()
            if s.byte('hud'): opened = e.now()
        e.cmd('tpoff')
        if not t.ok(free and free - t0 > 2300 and clock, 'TI-OS was not busy for long enough: this proves nothing', True): break
        if gone: t.ok(not opened, 'the panel came although the arrow had left'); to_corner(e); e.finger([(0, 1000, 600), (120, 600, 950), (2300, 600, 950)]); e.wait(200); t.ok(s.byte('hud'), 'the corner does not work any more after that', True)
        else: t.ok(opened, f'no panel ({how})', True) and (ms.append(opened - free), t.ok(ms[-1] < 500, f'{how}: the panel came {ms[-1]:.0f} ms after TI-OS was free again, {opened - t0:.0f} ms after the touch'))
        e.lift(); e.key('esc'); e.wait(700); t.ok(not s.byte('hud'), 'Esc does not close it'); e.wait(2500); t.ok(not s.byte('hud'), 'it came back by itself', True)
    go_home(e); called = []
    for n in range(2 * t.n):
        e.move_to(200, 100); e.wait(R.randint(100, 1100)); to_corner(e); e.finger([(0, 1000, 600), (120, 600, 950), (5000, 600, 950)], wait=False); e.wait(1500)
        if not t.ok(not s.byte('corner_fired') and not s.byte('hud'), 'too late: this proves nothing'): break
        in_hook(e, s, True)
        for _ in range(100):
            if s.byte('corner_fired'): break
            e.wait(10)
        e.wait(30); t.ok(s.byte('corner_fired') and not s.byte('hud'), 'the time in the corner is not up'); in_hook(e, s, False); t0 = e.now()
        while not s.byte('ui_active') and e.now() - t0 < 1500: e.wait(10)
        called.append(e.now() - t0); t.ok(called[-1] <= 60, f'the call was not heard: nTune comes {called[-1]:.0f} ms later')
        while not s.byte('hud') and e.now() - t0 < 1500: e.wait(10)          # (its task may just be opening the next song)
        t.ok(e.now() - t0 <= 500, f'the panel comes {e.now() - t0:.0f} ms later'); e.lift(); e.key('esc'); e.wait(600)
    a = e.audio(); t.ok(a['gaps'] == 0 or t.mhz < 150, f'{a["gaps"]} gaps in the music')
t.done(f'the panel came {min(ms, default=0):.0f} to {max(ms, default=0):.0f} ms after TI-OS was free; a call unheard is heard {min(called, default=0):.0f} to {max(called, default=0):.0f} ms after that')
