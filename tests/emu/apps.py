#!/usr/bin/env python3
"""A song has just been started, skipped to or sought in, so that hardly anything is decoded, and at once
TI-OS opens an app, a document or a folder, which takes the processor and the storage: no gap may follow."""
from common import *
t = Test(__doc__, n=36); R = t.R; low = []; worst = {}
FIRST = {'next': '9', 'previous': '7', '+10 s': '6', '-10 s': '4', 'a song from the list': None}
THEN = {'Scratchpad': 'a', 'its graphs': 'b', 'My Documents': '2', 'Current document': '4', 'Settings': '5'} | {f'a new document, {n}': f'1{k}' for k, n in enumerate(('Calculator', 'Graphs', 'Geometry', 'Lists', 'Data', 'Notes'), 1)}
with t.emu() as (e, s):
    t.ok(open_ntune(e, s=s), 'nTune'); e.wait(2500); g = 0; a = e.audio()
    while s.get('tab') != 1: e.key('tab'); e.wait(400)
    e.key('r'); e.wait(300); t.ok(s.byte('pcfg', REPEAT) == 1, 'the queue does not repeat')
    for n in range(t.n):
        f, x = R.choice(list(FIRST)), R.choice(list(THEN)); w = R.choice([60, 300, 700, 1500])
        if not s.byte('ui_active'): open_ntune(e, s=s); e.wait(1200)
        if s.byte('state') != PLAYING: e.key('5'); e.wait(2500)
        if FIRST[f]: e.key(FIRST[f])
        else:                                                   # Library, one of its songs
            for _ in range(5):
                if s.get('tab') == 0 and not s.get('depth'): break
                e.key('esc' if s.get('tab') == 0 else 'tab'); e.wait(300)
            [(e.key('down'), e.wait(120)) for _ in range(R.randint(1, 4))]; e.key('enter')
        e.wait(w); e.key('on'); e.wait(150); [(e.key(k), e.wait(500)) for k in THEN[x]]; least = 9e9
        for _ in range(50): least = min(least, (s.get('r_wr') - s.get('r_rd')) & 0xffffffff); e.wait(100)
        a = e.audio(); least /= 44.1; low.append(least); worst[x] = min(worst.get(x, 9e9), least); what = f'{f}, {w} ms later {x}'
        t.ok(a['gaps'] == g, f'{a["gaps"] - g} gaps, {a["lost_ms"]} ms in all: {what}'); g = a['gaps']
        t.ok(s.byte('state') == PLAYING and a['streaming'], f'it stopped playing: {what}', True)
        if THEN[x][0] == '1': e.key('esc'); go_home(e); e.key('1'); e.wait(1500); e.key('tab'); e.wait(400); e.key('enter'); e.wait(1200); e.key('esc'); e.wait(500)        # throw the document away
        elif x == 'Settings': e.key('esc'); e.wait(400)
t.done(f'at least {min(low):.0f} ms were decoded; ' + ', '.join(f'{k} {v:.0f}' for k, v in sorted(worst.items(), key=lambda p: p[1])[:4]))
