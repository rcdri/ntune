#!/usr/bin/env python3
"""A pause right after a start, a skip or a seek leaves next to nothing decoded; then Play. No gap may follow, however
soon or late the pause and Play come, and whatever TI-OS has read meanwhile: it has to find the place in the song again then."""
from common import *
t = Test(__doc__, n=40); R = t.R; low = []
with t.emu() as (e, s):
    def until(state):                                           # (a skip takes a moment, and the key waits for it)
        for _ in range(150):
            if s.byte('state') == state: return True
            e.wait(10)
        return False
    t.ok(open_ntune(e, s=s), 'nTune'); e.wait(2500); g = e.audio()['gaps']
    while s.get('tab') != 1: e.key('tab'); e.wait(400)
    e.key('r'); e.wait(300); t.ok(s.byte('pcfg', REPEAT) == 1, 'the queue does not repeat')
    if s.byte('state') != PLAYING: e.key('5'); e.wait(3000)
    for n in range(t.n):
        first = R.choice(['9', '9', '7', '6', '6', '4', '5 5']); w = R.choice([60, 150, 300, 500, 800, 1100, 1400, 1700, 2000, 2300, 2600, 3000]); p = R.choice([60, 200, 600, 2000, 6000])
        if first == '5 5': e.key('5'); until(PAUSED); e.wait(300); e.key('5'); until(PLAYING)
        else: e.key(first)
        e.wait(w); e.key('5'); paused = until(PAUSED); e.wait(p); also = R.choice(['', '', 'a seek', "TI-OS's folders", "a seek and TI-OS's folders"])
        if 'seek' in also: e.key(R.choice('46')); e.wait(R.choice([100, 600]))
        if 'folders' in also: leave(e, s); e.key('2'); e.wait(R.choice([700, 2500])); open_ntune(e, s=s); e.wait(R.choice([300, 1500]))
        had = ((s.get('r_wr') - s.get('r_rd')) & 0xffffffff) / 44.1
        e.key('5'); again = until(PLAYING); e.wait(3000); a = e.audio(); what = f'{first}, {w} ms later the pause, {p} ms later {also + ", " if also else ""}Play with {had:.0f} ms decoded'
        t.ok(paused, f'it does not pause: {what}'); t.ok(a['gaps'] == g, f'{a["gaps"] - g} gaps, {a["lost_ms"]} ms in all: {what}'); g = a['gaps']
        t.ok(again and a['streaming'], f'it does not play: {what}', True); low.append(had)
        e.wait(R.choice([0, 300, 3000]))
t.done(f'{sum(h < 500 for h in low)} times less than 0.5 s was decoded at Play')
