#!/usr/bin/env python3
"""The queue is changed in the last seconds of a song, when the next one has been decoded already: what the queue says is what comes, and without a gap.
(tests/pc/queue.c does the same thousands of times, with songs and earphones that are not real.)"""
from common import *
t = Test(__doc__, mhz=200, n=8, song='heavy')
with t.emu() as (e, s):
    def queue(): p, n = s.get('q'), s.int('qn'); return [struct.unpack('<iII', e.mem(p + 12 * i, 12)) for i in range(n)]
    def left(): return s.int('heard_dur') - s.int('heard_pos')
    open_ntune(e, s=s); e.wait(1500); done = {}
    for k in range(t.n):
        while s.byte('pcfg', REPEAT) != 1: e.key('r'); e.wait(300)          # all, so that there is always a next one
        while s.get('tab') != 2: e.key('tab'); e.wait(500)
        for _ in range(12):                                                 # to its last seconds
            if left() < 14000: break
            e.key('6'); e.wait(400)
        at = t.R.choice([4200, 3000, 1800, 700]); [e.wait(50) for _ in range(300) if left() > at]
        Q = queue(); cur = s.get('heard_uid'); i = [x[1] for x in Q].index(cur); how = t.R.choice(['remove', 'shuffle', 'repeat one'])
        if how == 'shuffle': e.key('s')
        elif how == 'repeat one': e.key('r')
        elif how == 'remove' and len(Q) > 3:
            e.key('del')
        else: e.key('s')
        e.wait(120); Q2 = queue(); u = [x[1] for x in Q2]
        if cur not in u or s.get('heard_uid') != cur: continue              # that was the current one
        r = s.byte('pcfg', REPEAT); want = cur if r == 2 else u[(u.index(cur) + 1) % len(u)]; before = left()
        for _ in range(200):
            e.wait(50); now = s.get('heard_uid')
            if now != cur or left() > before + 1000: break
        t.ok(s.get('heard_uid') == want, f'{how}, {at} ms before the end: song {s.get("heard_uid")} came, not {want}'); done[how] = done.get(how, 0) + 1
        t.ok(s.byte('state') == PLAYING, f'{how}: it does not play')
    a = e.audio(); t.ok(a['gaps'] == 0, f'{a["gaps"]} gaps in the music')
t.done(', '.join(f'{v} {k}' for k, v in sorted(done.items())))
