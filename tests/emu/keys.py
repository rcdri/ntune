#!/usr/bin/env python3
"""Every key nTune uses, one after the other: each is seen exactly once, also while nTune
is busy, a held edge of the pad repeats without counting as new presses."""
from common import *
t = Test(__doc__, mhz=150)
KEYS = 'up down left right enter ret esc tab menu del plus minus 2 4 5 6 7 8 9 click on space doc shift punct'.split() + [chr(97 + i) for i in range(26)]
OTHER = 'on esc click up down left right shift enter ret menu doc punct 5 7 9 4 6 del'.split()
with t.emu() as (e, s):
    t.ok(open_ntune(e, s=s), 'nTune not found'); e.wait(2500)
    first, was, now = min(s.s['kdown'], s.s['kprev']), 0 if s.s['kprev'] < s.s['kdown'] else 52, 0 if s.s['kdown'] < s.s['kprev'] else 52          # two arrays, one behind the other
    t.ok(abs(s.s['kdown'] - s.s['kprev']) == 52, 'the key arrays have changed: adapt this test')
    e.cmd(f"tp {s.addr('note_activity'):x} keys 26 {s.addr('kdown') + first - s.s['kdown']:x}")                 # once a frame: the keys before and now
    def edges(steps):
        """steps: (commands, ms). The presses nTune's loop saw meanwhile, in order"""
        out = []
        for m in re.finditer(r'\[tp keys .*? task=gui ([0-9a-f ]+)\]', ''.join(e.cmd(*c, f'wait {ms}') for c, ms in steps)):
            b = b''.join(struct.pack('<I', int(w, 16)) for w in m[1].split())
            out += [KEYS[i] for i in range(51) if b[now + i] and not b[was + i]]
        return out
    def tap(k, ms=60): return [([f'hold {k}'], ms), ([f'release {k}'], 120)]
    def seen(what, got, want): t.ok(got == want, f'{what}: seen {got}')
    e.key('tab'); e.wait(300)
    for k in [n for n in KEYS if n not in OTHER]: seen(k, edges(tap(k)), [k])
    for k in ('esc', 'doc', 'doc', 'punct', 'esc', 'menu', 'esc'): seen(k, edges(tap(k)), [k])
    seen('shift+tab', sorted(edges([(['hold shift'], 80)] + tap('tab') + [(['release shift'], 100)])), ['shift', 'tab'])
    if s.get('tab'): 
        for _ in range(4):                                  # to the library: there Left and Right are quick
            if not s.get('tab'): break
            e.key('tab'); e.wait(300)
    for k, x, y in (('up', 1164, 1620), ('down', 1164, 70), ('left', 80, 845), ('right', 2250, 845)):
        e.wait(1500); e.finger([(0, x, y), (300, x, y)], click=[(100, 200)], wait=False); seen('pad ' + k, edges([((), 420)]), [k])
    e.wait(1500); e.finger([(0, 1164, 70), (2300, 1164, 70)], click=[(100, 2200)], wait=False); seen('pad down, held', edges([((), 2500)]), ['down'])
    # nTune gives the port back after the earphones have come out (up to 0.8 s): what is typed meanwhile comes after that
    if s.byte('state') != PLAYING: e.key('5'); e.wait(2500)
    e.cmd('plug none'); e.wait(20); want = ['s', 's', 'r', 'plus', 'plus', 'plus', 'minus', 'a', 'b']
    seen('while busy', edges([x for k in want for x in (([f'hold {k}'], 40), ([f'release {k}'], 30))] + [((), 1500)]), want)
t.done()
