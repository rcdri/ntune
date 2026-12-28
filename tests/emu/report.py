#!/usr/bin/env python3
"""The report (Settings > Diagnostics > S): it can be saved while music plays, without a gap; it holds what
the finger and the pointer did; and replay.py finds the same way for the pointer again."""
from common import *
import replay
t = Test(__doc__); f = os.path.join(WORK, t.tag + '.txt')
def fetch(e):
    """the file, over nDrive's own connection if that is there"""
    e.cmd('plug none'); e.wait(3500); e.cmd('portoff', 'ls /')
    if t.start == 'music': return e.get('/ntune/report.txt.tns', f)
    m = Mtp(e); at = ALL
    if not m.open(): return False
    for name in ('documents', 'ntune', 'report.txt.tns'):
        x = (m.ls(at) or {}).get(name)
        if not x: return False
        at = x[0]
    with open(f, 'wb') as o: o.write(m.download(at) or b'')
    e.cmd('msc unplug', 'msc off'); return True
with t.emu() as (e, s):
    go_home(e); path = []
    for k in range(t.n or 14):
        dx, dy = t.R.randint(-900, 900), t.R.randint(-700, 700); path.append(e.tip()); e.stroke(dx, dy, ms=t.R.choice([90, 160, 250, 500, 900]), rest=t.R.choice([0, 0, 300]), noise=t.R.choice([0, 3]), rng=t.R); e.wait(t.R.choice([200, 700, 2500]))
    to_corner(e, rest=2600); t.ok(s.byte('hud'), 'no panel'); e.key('esc'); e.wait(500); e.stroke(500, -300); e.wait(700); end = e.tip()
    open_ntune(e, s=s); e.wait(1500); e.key('doc'); e.wait(500)
    for _ in range(9): e.key('down', 60); e.wait(100)
    e.key('enter'); e.wait(700); g = e.audio()['gaps']; e.key('s', 60)
    for _ in range(30):                                         # it reads some of the song, wherever that lies
        e.wait(100)
        if b'Saved' in e.mem(s.addr('toast_msg'), 40): break
    t.ok(b'Saved' in e.mem(s.addr('toast_msg'), 40), 'nothing says that it is saved', True); e.wait(3000)
    a = e.audio(); t.ok(a['gaps'] == g and s.byte('state') == PLAYING, f'{a["gaps"] - g} gaps while the report is saved')
    leave(e, s); t.ok(fetch(e), 'the report is not there')
text, M, T = replay.read(f); t.ok('nTune report 1' in text and 'HOT CORNER' in text and len(M) >= 10, 'text or measurements are missing')
t.ok(end in [x[3:5] for x in T] and sum(p in [x[3:5] for x in T] for p in path) >= len(path) - 1, 'places of the pointer are missing')
t.ok(any(x[5] & replay.REST for x in T), 'the rest in the corner is missing')
if t.real: t.ok(abs(M['clock'] / 2535 - 1) < .05 and 1500 < M['line'] < 2300, f'measured {M}: not the speed that the emulator has')
S = [S for S in replay.strokes(T) if not S[0][5] & (replay.OURS | replay.ASLEEP) and S[0][3] < 320]; t.ok(len(S) >= 3, f'only {len(S)} movements'); worst = way = there = here = 0
with t.emu() as (e, s):
    go_home(e)
    unseen = lambda S: any(b[5] & a[5] & replay.TOUCH and b[6] - a[6] > 3 and b[1:3] != a[1:3] for a, b in zip(S, S[1:]))      # nTune's task was reading
    for x in [x for x in S if not unseen(x)][:6]:
        e.move_to(x[0][3], x[0][4], tol=0); e.wait(200)
        if not x[0][5] & replay.SHOWN:
            for _ in range(40):
                if not e.awake(): break
                e.wait(500)
        W = replay.play(e, x); d = replay.apart(W); off = max(abs(W[-1][1][k] - W[-1][2][k]) for k in (0, 1)); worst = max(worst, off); way = max(way, max(d)); there += replay.distance(W, 1); here += replay.distance(W, 2)
        step = max((abs(b[1][0] - a[1][0]) + abs(b[1][1] - a[1][1]) for a, b in zip(W, W[1:])), default=0)      # TI-OS moves the pointer at its own ticks: a quick stroke in a few leaps
        t.ok(off <= max(20, step / 2) and max(d) < 40, f'the same finger moves the pointer from {x[0][3:5]} to {W[-1][2]}, not to {W[-1][1]}; {max(d):.0f} px off the way')
t.ok(abs(here / there - 1) < .06, f'replayed the pointer goes {here:.0f} px, not {there:.0f}')
t.done(f'{len(T)} entries, {len(S)} movements; replayed the pointer goes {here:.0f} px instead of {there:.0f}, ends at most {worst} px off')
