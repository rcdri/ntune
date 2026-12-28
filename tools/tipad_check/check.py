#!/usr/bin/env python3
"""check.py [STEP_US]: nTune's copy of TI-OS's touchpad pipeline (src/tipad.c) against
TI-OS's own pointer.

sessions/cap and sessions/syn hold finger strokes recorded in Firebird (CX II, OS
6.4.0.74) on a CapTIvate and on a Synaptics touchpad. NAME.cmds is the emulator
script (finger positions over time; "lcdreg c10" marks where TI-OS's pointer was
read from the LCD controller's cursor register; "poke" lines set the speed tables
for the Slow/Fast sessions), NAME.json the pointer positions read there.

TI-OS's 10.254 ms tick lands anywhere relative to a recording, so each session is
replayed at every tick phase (STEP_US apart, default 128): a session matches at a
phase when the copy puts the pointer on the same pixel as TI-OS at every read.
sessions/cap_s and sessions/syn_s are the strokes S1-S3 nTune itself was run with
(recorded from the snapshot with Ndless and nTune, so at another tick phase).

Build the replayer first: cc -O2 -o replay replay.c ../../src/tipad.c"""
import json, os, subprocess, sys

HERE = os.path.dirname(os.path.abspath(__file__))
TICK = 10254
SPEED = {('cap', 'slow'): 0, ('cap', 'fastspd'): 4, ('syn', 'sslow'): 0, ('syn', 'sfastspd'): 4}


def schedule_cap(path):
    """CapTIvate: one report per glide (fbctl runs in 10 ms slices: reports in the same
    slice reach TI-OS as one, the last)"""
    t, ev = 0, []
    for line in open(path):
        w = line.split()
        if not w: continue
        if w[0] == 'wait': t += 10 * ((int(w[1]) + 9) // 10)
        elif w[0] == 'glide': ev.append(['R', t, int(w[1]), int(w[2]), 1])
        elif w[0] == 'lift': ev.append(['R', t, 0, 0, 0])
        elif w[0] == 'lcdreg': ev.append(['S', t])
    out = []
    for i, e in enumerate(ev):
        if e[0] == 'R':
            nxt = [f for f in ev[i + 1:] if f[0] == 'R']
            if nxt and nxt[0][1] == e[1] and (nxt[0][4] == 1 or e[4] == 0): continue
        out.append(e)
    return out


def schedule_syn(path):
    """Synaptics: as TI-OS's driver reads Firebird's model: one report per interrupt,
    velocity = sum of trunc((new - old) / 4) since the last read, proximity 0x2F"""
    t, raw, contact, x, y, relx, rely = 0, [], False, 0, 0, 0, 0
    for line in open(path):
        w = line.split()
        if not w: continue
        if w[0] == 'wait': t += 10 * ((int(w[1]) + 9) // 10)
        elif w[0] == 'glide':
            nx, ny = int(w[1]), int(w[2])
            if contact: relx += int((nx - x) / 4); rely += int((ny - y) / 4)
            else: relx = rely = 0
            x, y, contact = nx, ny, True
            raw.append(['Q', t, x, y, 1, relx, rely])
        elif w[0] == 'lift':
            contact = False
            raw.append(['Q', t, x, y, 0, relx, rely])
        elif w[0] == 'lcdreg': raw.append(['S', t])
    out, lx, ly = [], 0, 0
    for i, e in enumerate(raw):
        if e[0] == 'Q':
            if any(f[0] == 'Q' and f[1] == e[1] for f in raw[i + 1:]): continue
            rx, ry = e[5] - lx, e[6] - ly
            lx, ly = e[5], e[6]
            if e[4] == 0: lx = ly = 0
            out.append(['Q', e[1], e[2], e[3], e[4], rx, ry, 1, 0x2F if e[4] else 0])
        else: out.append(e)
    return out


def run(ev, phase, speed, syn):
    inp = f"P {phase} {speed} {syn}\n" + ''.join(' '.join(map(str, e)) + '\n' for e in ev)
    r = subprocess.run([os.path.join(HERE, 'replay')], input=inp, capture_output=True, text=True).stdout
    return [tuple(map(int, l.split()[:2])) for l in r.split('\n') if l.strip()]


def span(ph):
    """a set of tick phases as a range, wrapping round the tick"""
    v = sorted(ph)
    gaps = [((v[(i + 1) % len(v)] - v[i]) % TICK, i) for i in range(len(v))]
    g, i = max(gaps)
    return f"{v[(i + 1) % len(v)]}..{v[i]} us" if len(v) > 1 else f"{v[0]} us"


def lagged(sim, meas):
    """equal but for reads where TI-OS's screen showed a move one read late"""
    if len(sim) != len(meas): return False
    for i, (a, b) in enumerate(zip(sim, meas)):
        if a != b and not (i > 0 and b == sim[i - 1] and i + 1 < len(meas) and meas[i + 1] == sim[i + 1]): return False
    return True


def main():
    step = int(sys.argv[1]) if len(sys.argv) > 1 else 128
    nph = len(range(0, TICK, step))
    for group in ('cap', 'cap_s', 'syn', 'syn_s'):
        pad = group[:3]
        d = os.path.join(HERE, 'sessions', group)
        names = sorted(f[:-5] for f in os.listdir(d) if f.endswith('.cmds'))
        common, exact, late = None, 0, 0
        print(f"== {'CapTIvate' if pad == 'cap' else 'Synaptics'} pad, {group}: {len(names)} sessions")
        for n in names:
            ev = (schedule_cap if pad == 'cap' else schedule_syn)(os.path.join(d, n + '.cmds'))
            meas = [tuple(p[:2]) for p in json.load(open(os.path.join(d, n + '.json')))]
            ok, lag = set(), set()
            for ph in range(0, TICK, step):
                sim = run(ev, ph, SPEED.get((pad, n), 2), int(pad == 'syn'))
                if sim == meas: ok.add(ph)
                elif lagged(sim, meas): lag.add(ph)
            exact += bool(ok)
            late += bool(lag) and not ok
            both = ok | lag
            common = both if common is None else common & both
            note = f", {len(lag)} more with TI-OS's screen a read late" if lag else ""
            print(f"  {n:10s} exact at {len(ok):3d} of {nph} phases{note}")
        print(f"  {exact} of {len(names)} exact at some phase, {late} more with the screen a read late;"
              f" tick phases where all of them match: {len(common)} ({span(common)})" if common else
              f"  {exact} of {len(names)} exact at some phase, {late} more with the screen a read late; no phase where all match")


if __name__ == '__main__':
    main()
