#!/usr/bin/env python3
"""The title and the time on the screen never go back: they are read every 20 ms while songs are
skipped, sought through and end by themselves. After a key they may only change to what it asks
for, once, and then run on."""
from common import *
t = Test(__doc__, start='music', n=24)
with t.emu() as (e, s):
    open_ntune(e, s=s); e.wait(3000); now = lambda: (s.get('heard_uid'), s.get('heard_pos'))
    def watch(ms):
        L = [now()]; end = e.now() + ms
        while e.now() < end: e.wait(20); L.append(now())
        return L
    for n in range(t.n):
        e.wait(t.R.randint(200, 2500)); k = t.R.choice('9764'); u, p = now()
        if k == '4' and p < 12000 or k == '6' and p > s.get('heard_dur') - 15000: k = '9'
        if k == '9' and u >= 5: k = '7'                      # not off the end of the queue
        e.key(k, 60); L = watch(3000 if t.real else 1500); jumps = [(a, b) for a, b in zip(L, L[1:]) if a[0] != b[0] or not a[1] <= b[1] <= a[1] + 600]
        t.ok(len(jumps) <= 1, f'key {k} at song {u}, {p / 1000:.1f} s: ' + ', '.join(f'song {a[0]} {a[1] / 1000:.1f} s -> song {b[0]} {b[1] / 1000:.1f} s' for a, b in jumps))
    e.key('7'); e.wait(1500); u = now()[0]                  # the end of a song: one change, to the beginning of the next
    for _ in range(12):
        if s.get('heard_dur') - s.get('heard_pos') < 22000: break
        e.key('6'); e.wait(600)
    L = watch(24000); jumps = [(a, b) for a, b in zip(L, L[1:]) if a[0] != b[0] or not a[1] <= b[1] <= a[1] + 1000]
    t.ok(len(jumps) == 1 and jumps[0][1][1] < 400, f'at the end of a song: {jumps}')
t.done()
