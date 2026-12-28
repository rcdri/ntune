#!/usr/bin/env python3
"""replay.py REPORT: compare a real calculator with the emulated one, from the file that nTune saves with
Settings > Diagnostics > S (ntune/report.txt).

Speed: the loops nTune ran there against the same ones here ("--real"), and what fbctl's "cpu" and
"flash" settings would have to be for the difference.
Pointer: every movement of the finger in the report is played back here, report by report, on TI-OS's home
screen with the same pointer speed. TI-OS's pointer must take the same way."""
import os, re, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from common import *
TOUCH, PRESS, SHOWN, REST, OFF, OURS, ASLEEP, LATE = (1 << k for k in range(8))

def read(path):
    """-> (text before the trace, {loop: us}, [(ms, x, y, px, py, flags, reports)]), the last counted from the start"""
    with open(path, encoding='latin1') as f: text, _, tail = f.read().partition('TRACE:')
    m = re.search(r'MEASURED us:(.*)', text); T = []; now = reports = 0
    for l in tail.split('\n')[1:]:
        v = [int(x) for x in l.split()]
        if len(v) == 7: now += v[0]; reports += v[1]; T.append((now, *v[2:], reports))
    return text, {k: int(v) for k, v in re.findall(r'(\w+)=(\d+)', m[1])} if m else {}, T

def strokes(T, pause=1500):
    """The trace in pieces that begin with the finger coming down after a while without one"""
    out = []; cur = []; up_since = -10 ** 9
    for e in T:
        if e[5] & TOUCH and e[0] - up_since > pause and (not cur or not cur[-1][5] & TOUCH):
            if any(x[5] & TOUCH for x in cur): out.append(cur)
            cur = [x for x in cur[-1:]]                     # how things were before
        if cur and cur[-1][5] & TOUCH and not e[5] & TOUCH: up_since = e[0]
        cur.append(e)
    if any(x[5] & TOUCH for x in cur): out.append(cur)
    return out

def reports(S):
    """The pad's reports of one piece: [(ms, x, y, touched, pressed)]. Each was seen up to 10 ms after it came. They
    come at a steady pace while a finger is there; one that brings nothing new shows only in TI-OS's count of them,
    which now and then counts one twice."""
    A = [x for x in S if x[0] >= next(y[0] for y in S if y[5] & TOUCH)]; L = []; what = lambda x: (x[1], x[2], x[5] & (TOUCH | PRESS))
    for x in A:
        if not L or x[6] != L[-1][6] or what(x) != what(L[-1]): L.append(x)
    steady = sorted((b[0] - a[0]) / (b[6] - a[6]) for a, b in zip(L, L[8:]) if a[5] & b[5] & TOUCH and 8 <= b[6] - a[6] < 12)
    pace = min((16.0, 12.5, 10.0, 20.0), key=lambda p: abs(p - steady[len(steady) // 2])) if steady else 16.0
    out = []; at = L[0][0]
    for a, b in zip([None] + L, L):
        if a is not None:
            n = max(1, min(b[6] - a[6], int((b[0] - a[0] + 10.25) / pace + .2)))
            if not a[5] & TOUCH: at = b[0]                  # a new touch: at its own time
            else:
                for q in range(1, n):                       # not seen: nobody looked (LATE), or nothing was new
                    f = q / n if b[5] & LATE and b[5] & TOUCH else 0
                    out.append((at + q * pace, round(a[1] + f * (b[1] - a[1])), round(a[2] + f * (b[2] - a[2])), True, bool(a[5] & PRESS)))
                at += n * pace
                if not -4 <= b[0] - at <= 16: at = b[0] - 5
        out.append((at, b[1], b[2], bool(b[5] & TOUCH), bool(b[5] & PRESS)))
    return out

def play(e, S, look=None):
    """One piece: the finger as it was, seen every 10 ms there. -> where TI-OS's pointer was there and is here:
    [(ms, there, here, flags)], for every moment of the piece"""
    t0 = next(x[0] for x in S if x[5] & TOUCH); W = []; k = 0
    cmds = [f'pq {round((t - t0) * 1000) + 2000} {x if on else 0} {y if on else 0} {int(on)} {int(p)}' for t, x, y, on, p in reports(S)]
    e.cmd(*cmds, 'pstart'); begin = e.now()
    end = S[-1][0] - t0 + 60; P = [(x[0] - t0, x[3], x[4], x[5]) for x in S if x[0] >= t0]
    while e.now() - begin < end:
        e.wait(10); t = e.now() - begin - 6
        while k + 1 < len(P) and P[k + 1][0] <= t: k += 1
        W.append((round(t), (P[k][1], P[k][2]), tuple(e.tip()), P[k][3]))
        if look: look()
    return W

def apart(W, slack=40):
    """px from every point of the way there to the way here, as a line, within SLACK ms: the two were not seen
    in the same moments"""
    out = []
    for t, a, _, _ in W:
        L = [w[2] for w in W if abs(w[0] - t) <= slack]; best = 1e9
        for (x0, y0), (x1, y1) in zip(L, L[1:] or L):
            dx, dy = x1 - x0, y1 - y0; q = dx * dx + dy * dy
            f = max(0, min(1, ((a[0] - x0) * dx + (a[1] - y0) * dy) / q)) if q else 0
            best = min(best, ((x0 + f * dx - a[0]) ** 2 + (y0 + f * dy - a[1]) ** 2) ** .5)
        out.append(best)
    return out

def distance(W, k):
    """px that the pointer went, there (k = 1) or here (2)"""
    return sum(((b[k][0] - a[k][0]) ** 2 + (b[k][1] - a[k][1]) ** 2) ** .5 for a, b in zip(W, W[1:]))

def main():
    path = sys.argv.pop(1) if len(sys.argv) > 1 and not sys.argv[1].startswith('-') else None
    if not path: sys.exit(__doc__)
    t = Test(__doc__, start='nd', mhz=speed('real')); text, M, T = read(path); print(re.search(r'nTune [\d.]+\n', text)[0].strip(), '| pad, speed, tapping:', re.search(r'PAD: (.*)', text)[1])
    if M and os.path.exists(os.path.join(HERE, 'measured.txt')):
        _, H, _ = read(os.path.join(HERE, 'measured.txt')); print('  speed, us:', ', '.join(f'{k} {v} there, {H[k]} here' for k, v in M.items() if k in H))
    worst = n = there = here = 0
    with t.emu() as (e, s):
        go_home(e)
        for S in strokes(T):
            if S[0][5] & (OURS | ASLEEP) or S[0][3] > 319: continue
            e.move_to(S[0][3], S[0][4], tol=0); e.wait(200)
            if not S[0][5] & SHOWN:                         # it was hidden: let TI-OS hide it
                for _ in range(40):
                    if not e.awake(): break
                    e.wait(500)
            W = play(e, S); d = apart(W); end = max(abs(W[-1][1][k] - W[-1][2][k]) for k in (0, 1)); n += 1; worst = max(worst, end); there += distance(W, 1); here += distance(W, 2)
            print(f'  {S[0][0] / 1000:8.1f} s: {len(S):4d} reports, from {S[0][3:5]} to {W[-1][1]} there and {W[-1][2]} here, at most {max(d):.0f} px off its way')
    print(f'{n} movements, the ends at most {worst} px apart; the pointer went {there:.0f} px there and {here:.0f} px here')
    print('TI-OS decides at its own ticks, which cannot be matched: 20 px at the end of a piece and 5 % of the distance mean nothing')
if __name__ == '__main__': main()
