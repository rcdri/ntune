#!/usr/bin/env python3
"""How dependably does the hot corner answer a person? The pointer starts anywhere over
TI-OS; strokes bring it into the corner, looking where it went; then the finger rests
there (never quite still) or is lifted (never quite straight up)."""
from common import *
t = Test(__doc__, mhz=150, n=40); R = t.R; ms = []; slow = 2400 if t.mhz >= 150 else 3500
with t.emu() as (e, s):
    go_home(e)
    for n in range(t.n):
        per, noise = R.choice([10, 16, 20, 25]), R.choice([1, 2, 3, 4, 6, 8]); kw = dict(period=per, noise=noise, rng=R, wait=False)
        how = R.choice(['rest', 'rest', 'lift'])
        e.move_to(R.randint(60, 300), R.randint(40, 220), tries=15); e.wait(300)
        if not e.awake() and t.tap: go_home(e)                  # one of these strokes was a tap to TI-OS, and has opened something
        for strokes in range(12 if t.speed is None or t.speed > 1 else 40):
            x, y = e.tip()
            if x <= 3 and y <= 3 and x * x + y * y <= 16: break
            k = R.uniform(5, 9); dx, dy = -(x + 12) * k, (y + 12) * k               # aimed past the corner
            m = max(abs(dx) / 1500, abs(dy) / 1000, 1); dx /= m; dy /= m
            x0, y0 = 1164 - dx / 2 + R.randint(-150, 150), 845 - dy / 2 + R.randint(-100, 100); d = R.randint(140, 380)
            e.finger([(0, x0, y0), (d, x0 + dx, y0 + dy)], **kw); e.wait(d + per + R.randint(60, 180))
        # there: one more light push into the corner that stays down or is lifted
        if how == 'rest': pts = [(0, 1000, 700), (120, 700, 950), (3700, 700 + R.uniform(-54, 54), 950 + R.uniform(-54, 54))]
        else: pts = [(0, 1000, 700), (120, 700, 950), (300, 700, 950), (330, 700 + R.randint(-25, 25), 950 + R.randint(-25, 25))]
        t0 = e.now(); e.finger(pts, **kw); opened = None; far = 0
        while e.now() - t0 < 3700:
            e.wait(50); x, y = e.tip()
            if s.byte('hud'): opened = e.now() - t0; break
            far = max(far, (x * x + y * y) ** .5)
        if t.ok(opened, f'no panel: {how}, a report every {per} ms, noise {noise}, the arrow crept out to {far:.0f} px'): ms.append(opened)
        t.ok(not opened or opened < slow, f'slow: {opened} ms')
        e.lift()
        if opened: e.key('esc')
        for _ in range(40):                     # nTune may just be opening the next song: a second at 100 MHz
            if not s.byte('hud'): break
            e.wait(50)
        t.ok(not s.byte('hud'), 'Esc does not close it'); e.wait(400)
        if s.byte('hud'): e.key('esc'); e.wait(600)
t.done(f'opened after {min(ms, default=0):.0f} to {max(ms, default=0):.0f} ms')
