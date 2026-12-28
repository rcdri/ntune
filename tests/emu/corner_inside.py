#!/usr/bin/env python3
"""The corner on nTune's own screens: the panel opens with the pointer on Play, a press
pauses and one more plays, Esc closes the panel and not nTune, and it stays closed."""
from common import *
t = Test(__doc__, n=3)
with t.emu() as (e, s):
    t.ok(open_ntune(e, s=s), 'nTune not found'); e.wait(2000); t.ok(s.byte('ui_active'), 'its screen is not up')
    for n in range(t.n):
        e.stroke(400, -300, ms=120); e.wait(200); t.ok(e.awake(), 'no pointer after a stroke')
        to_corner(e); e.finger([(0, 1000, 600), (120, 600, 950), (2600, 600, 950)], noise=6, rng=t.R)
        t.ok(s.byte('hud'), 'no panel', True); x, y = e.tip(); t.ok(80 <= x <= 112 and 40 <= y <= 72, f'the pointer is not on Play but at {(x, y)}', True)
        for want in (PAUSED, PLAYING):
            e.press(); e.wait(400); t.ok(s.byte('state') == want, f'a press: state {s.get("state")}, not {want}', True)
        e.key('esc'); e.wait(400); t.ok(not s.byte('hud') and s.byte('ui_active'), 'after Esc', True)
        e.wait(3000); t.ok(not s.byte('hud'), 'it came back by itself', True)
    a = e.audio(); t.ok(a['gaps'] == 0, f'{a["gaps"]} gaps in the music')
t.done()
