#!/usr/bin/env python3
"""The arrow's speed: the same finger strokes, slow to very fast, on a calculator without
nTune, over TI-OS with music playing, on nTune's screens and on the panel. The arrow must
go equally far everywhere, and be there as soon: every write of its place to the display's controller is timed. Where a stroke falls between two of TI-OS's ticks decides some
of its steps, so the same moment of the tick is compared. (Very short strokes are taps to
TI-OS: no movement.)"""
from common import *
t = Test(__doc__, n=14)                                         # moments of a tick
slow = t.real or t.mhz < 396
fine = 3 if t.pad == 'synaptics' or slow else 1                 # there more changes from one moment to the next
late = 5 if t.real else 5 * 396 / t.mhz                       # ms: when nTune's task waits for the storage, TI-OS's timer sends 0.6 s of sound to the port at once, 2.7 ms on a real calculator
round_ = 2 * fine if slow else fine                             # 1.5 ms: TI-OS lets a report wait up to 0.8 ms (150 MHz) while it reads its flash chip
STROKES = [(300, 0, 900), (0, 300, 900), (500, -200, 450), (-600, 300, 300), (450, 250, 120), (-420, 0, 60), (0, -380, 60), (-150, -90, 500), (60, 40, 300), (800, 0, 600),
           (900, 0, 170), (-1000, 500, 210), (0, 800, 160), (700, -600, 190), (-250, -500, 170)]
def go(e, k, j, n=t.n):
    """how far stroke K takes the arrow, begun at moment J of N of a tick; and its way: [(ms, px so far)...]"""
    dx, dy, ms = STROKES[k]; period = 12 if 150 < ms < 220 else (12, 16, 20)[k % 3]
    e.move_to(160, 120, tol=6); e.wait(400); a = e.tip(); n0 = len(e.out); e.cmd('iotrace c0000c10 ffffffff 4000'); delay = e.to_tick() + j * 10.254 / n; t0 = e.now() + delay
    e.stroke(dx, dy, ms=ms, period=period, delay=delay); e.wait(250); b = e.tip(); e.cmd('iotrace 0 0 0'); way = []; far = 0; last = None
    for l in e.out[n0:]:
        if m := re.match(r'\[io\s+([\d.]+) w c0000c10 = ([0-9a-f]+)', l):
            v = int(m[2], 16); x, y = v & 0xffff, v >> 16
            if last: far += ((x - last[0]) ** 2 + (y - last[1]) ** 2) ** .5
            last = x, y; way.append((float(m[1]) - t0, far))
    return (b[0] - a[0], b[1] - a[1]), way
def later(A, B):
    """how many ms later than on way A the arrow passes the same places on way B, at worst"""
    return max([next(q for q, l in B if l >= p) - next(q for q, l in A if l >= p) for p in range(2, int(min(A[-1][1], B[-1][1])), 2)] or [0]) if A and B else 0
lags = []
with t.emu('base', syms=False) as e: e.wait(1000); go_home(e); plain = [[go(e, k, j, t.n * fine) for j in range(t.n * fine)] for k in range(len(STROKES))]
def compare(where, k, j):
    d, way = go(e, k, j); near = [plain[k][(j * fine + i) % (t.n * fine)] for i in sorted(range(-round_, round_ + 1), key=abs)]
    same = [w for (x, y), w in near if abs(d[0] - x) <= 1 and abs(d[1] - y) <= 1]
    if not same and (t.speed or 0) > 2 and all(min(n[0][c] for n in near) <= d[c] <= max(n[0][c] for n in near) for c in (0, 1)): same = [w for _, w in near]      # fast: bigger steps, still more ways between two moments
    # At some moments a report just catches a tick or misses it, and the arrow is 10 ms earlier or later: like that it goes without nTune, too
    if same: lags.append(min((later(w, way) for w in same), key=abs)); t.ok(lags[-1] <= late, f'{where}: stroke {STROKES[k]} is {lags[-1]:.1f} ms behind')
    return t.ok(same, f'{where}: stroke {STROKES[k]} goes {d}, without nTune {sorted(set(n[0] for n in near))}')
with t.emu() as (e, s):
    go_home(e)
    for k in range(len(STROKES)): [compare('over TI-OS, music playing', k, j) for j in t.R.sample(range(t.n), 3)]
    open_ntune(e, s=s); e.wait(2000); e.key('tab'); e.wait(300); t.ok(s.byte('ui_active'), 'nTune is not open')
    for k in range(len(STROKES)): [compare("on nTune's screen", k, j) for j in t.R.sample(range(t.n), 3)]
    leave(e, s)
    for k in range(len(STROKES)):                               # the panel closes when the arrow has been outside for 2 s: a new one for each
        to_corner(e, rest=2600); t.ok(s.byte('hud'), 'no panel'); compare('on the panel', k, t.R.randrange(t.n)); e.key('esc'); e.wait(600)
far = [[(x * x + y * y) ** .5 for (x, y), _ in p] for p in plain]; lags.sort()
t.done('strokes of ' + ', '.join('%d' % max(r) if max(r) - min(r) < 2 else '%d-%d' % (min(r), max(r)) for r in far) + f' px; the arrow is {lags[len(lags) // 2]:.1f} ms later than without nTune, at worst {lags[-1]:.1f}')
