#!/usr/bin/env python3
"""Starting to play at every moment of TI-OS's 1.5 s round of looks at the port (its USB
driver switches the controller off for 75 ms in each)."""
from common import *
t = Test(__doc__, n=40); ms = []
with t.emu() as (e, s):
    go_home(e); e.cmd('plug none'); e.wait(2500); open_ntune(e, s=s); e.wait(1500); e.cmd('plug audio'); e.wait(500)
    for k in range(t.n):
        ph = k * 1600 // t.n
        if not t.ok(any('USB controller power off' in e.cmd('wait 10') for _ in range(400)), 'TI-OS no longer looks at the port'): break
        e.wait(ph); t0 = e.now(); r = e.cmd('key 5 60')
        for _ in range(120):
            if 'audio starts' in r: break
            r += e.cmd('wait 20')
        d = e.now() - t0; e.wait(2500)
        for _ in range(40):                             # it may be between two songs just now
            if e.audio()['streaming'] and s.byte('state') == PLAYING: break
            e.wait(50)
        if t.ok('audio starts' in r and s.byte('state') == PLAYING and e.audio()['streaming'], f'{ph} ms after TI-OS switched it off: no connection', True): ms.append(d)
        e.cmd('plug none'); e.wait(1500); e.cmd('plug audio'); e.wait(300)
        if e.notes: break
t.done(f'{len(ms)} connections, {min(ms, default=0):.0f} to {max(ms, default=0):.0f} ms from key to sound')
