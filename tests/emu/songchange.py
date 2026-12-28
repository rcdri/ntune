#!/usr/bin/env python3
"""The next song is opened while the last one still plays, which takes TI-OS up to a second
of processor time. The screen must not stand still for it, and the music must not stop
when TI-OS computes at full load meanwhile."""
from common import *
t = Test(__doc__, n=3); limit = 500 if t.real else 120 * 396 / min(t.mhz, 396) + 110; ms = []
def to_the_end(e, s, left=26000 if t.real else 16000):
    """near the end of the song, but with time enough to have the usual 5 s decoded before it"""
    for _ in range(12):
        if s.get('heard_dur') - s.get('heard_pos') < left: return True
        e.key('6'); e.wait(500)
with t.emu() as (e, s):
    open_ntune(e, s=s); e.wait(2500); e.key('tab'); e.wait(500); frame = s.addr('note_activity')
    for n in range(t.n):                                    # nTune's own screen: how long can a frame take?
        to_the_end(e, s); e.wait(1500); u = s.get('heard_uid'); e.cmd(f'tpq {frame:x} frame'); e.wait(300); e.cmd('tpclear'); gap = 0
        for _ in range(70):
            e.wait(500); gap = max(gap, float(re.search(r'max gap ([\d.]+)', e.cmd('tpstat'))[1]))
            if s.get('heard_uid') != u: break
        e.cmd('tpoff'); ms.append(gap); t.ok(s.get('heard_uid') != u, 'no next song', True); t.ok(gap < limit, f'the screen stands still for {gap:.0f} ms')
    for _ in range(4): e.key('7'); e.wait(1200)             # two songs back: the queue must not end meanwhile
    to_the_end(e, s); leave(e, s); e.key('a'); e.wait(2500)   # TI-OS at full load: the product of two primes of 16 digits
    for k in ['f', 'a', 'c', 't', 'o', 'r', 'pleft', *'1000000000000037', 'mult', *'1000000000000091', 'pright']: e.key(k, 60)
    e.key('enter'); t0 = e.now(); u = s.int('dec_uid'); g = e.hits({'get_event': 0x102ffea8}, 3000)['get_event']; t.ok(g < 3, f'TI-OS is not busy ({g} events read): the test proves nothing', True)
    for _ in range(100):                                    # one of the songs lasts 90 s
        e.wait(2000)
        if s.int('dec_uid') != u and e.now() > t0 + 80000: break
    g = e.hits({'get_event': 0x102ffea8}, 2000)['get_event']; t.ok(g < 3, 'TI-OS was not busy all the time', True)
    t.ok(s.int('dec_uid') != u, 'no song change under full load'); a = e.audio(); t.ok(a['gaps'] == 0 and a['streaming'], f'{a["gaps"]} gaps, {a["lost_ms"]} ms lost')
t.done('longest frame at each song change, ms: ' + ', '.join('%.0f' % x for x in ms))
