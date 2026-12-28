#!/usr/bin/env python3
"""On an OS version it does not know nTune cannot stay resident. It then runs alone, with a
pointer of its own: it must play, move that pointer, open the panel, and leave a TI-OS
that works. (Ndless is told a wrong start address of get_event here.)"""
from common import *
t = Test(__doc__, start='music')
with t.emu('base', syms=False) as e:
    e.wait(1000); go_home(e); t.ok(e.peek(0x10000020) == 0x1042a600, 'another OS than this test is for'); e.poke(0x10000020, 0x1042a604)
    install(e); e.key('enter'); e.wait(6000); s = ntune_syms(e); t.ok(s.byte('standalone'), 'it is resident', True)
    e.stroke(500, 100); e.wait(200); x, y = s.get('pcx'), s.get('pcy'); t.ok((x, y) != (160, 120) and s.byte('pshown'), f'its pointer does not move: {(x, y)}', True)
    e.cmd('plug audio'); e.wait(300); e.key('enter'); e.wait(5000); t.ok(s.byte('state') == PLAYING and e.audio()['streaming'], f'no music (state {s.get("state")})', True)
    for _ in range(6): e.finger([(0, 1700, 500), (250, 900, 1200)])
    e.finger([(0, 900, 700), (150, 600, 950), (2600, 600, 950)]); t.ok(s.byte('hud'), f'no panel, pointer at {(s.get("pcx"), s.get("pcy"))}', True); e.key('esc'); e.wait(500)
    for want in (PAUSED, PLAYING): e.key('5'); e.wait(1500); t.ok(s.byte('state') == want, f'5: state {s.get("state")}, not {want}', True)
    t.ok(e.audio()['gaps'] == 0, 'gaps in the music')
    for _ in range(4):
        if is_home(e.image()): break
        e.key('esc'); e.wait(900)
    e.wait(3000); t.ok(go_home(e), 'it does not leave', True); e.poke(0x10000020, 0x1042a600)
    e.key('a'); e.wait(2500); a = e.image(); e.key('7'); e.wait(600); t.ok(a.tobytes() != e.image().tobytes(), 'TI-OS does not take keys afterwards', True)
    e.cmd('plug none', 'portoff'); t.ok('[ls end]' in e.cmd('ls /'), 'a computer does not find the calculator afterwards'); h, n = e.heap(); t.ok(not h, h)
t.done()
