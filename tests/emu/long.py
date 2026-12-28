#!/usr/bin/env python3
"""Songs as long as real ones: five minutes of FLAC (33 MB) and of MP3. Anywhere in them TI-OS has to find the place again whenever it
has read something else: no gap while it goes through its folders and opens apps, after seeking, nor from the first song to the second."""
from common import *
t = Test(__doc__, mhz=Real()); R = t.R
with start('nd' if t.start == 'nd' else 'base', t.mhz, t.tag) as e:
    t.e = e; e.wait(1000); e.cmd(*[f'rm /Music/{f}.tns' for f in ('LowTide/a1.mp3', 'LowTide/a2.flac', 'LowTide/a3.opus', 'NightBus/b1.ogg', 'NightBus/b2.mp3', 'exact.wav')])
    t.ok(all(e.put(os.path.join(MUSIC, f), f'/Music/{f}.tns') and [e.wait(600)] for f in ('long.flac', 'long.mp3')), 'the songs do not fit'); e.key('esc'); e.cmd('unplug'); e.wait(3000)
    if t.bad: t.done()
    t.ok(install(e), 'nTune'); e.key('enter'); e.wait(9000); s = t.s = ntune_syms(e); [e.wait(500) for _ in range(60) if s.get('lib', 4) != 2]; t.ok(s.get('lib', 4) == 2, f"{s.get('lib', 4)} songs in the library"); e.wait(3000); e.cmd('plug audio'); e.wait(500); e.key('enter'); e.wait(4000)
    t.ok(s.byte('state') == PLAYING and e.audio()['streaming'], 'it does not play', True); at = lambda: s.get('heard_pos') / 1000
    def gapless(what): a = e.audio(); t.ok(a['gaps'] == gapless.n and a['streaming'], f'{a["gaps"] - gapless.n} gaps, {a["lost_ms"]} ms in all: {what}'); gapless.n = a['gaps']
    gapless.n = e.audio()['gaps']
    for song in ('FLAC', 'MP3'):
        t.ok(e.mem(s.addr('fmt_line'), 4).startswith(song.encode()), f'{song} is not what plays: {e.mem(s.addr("fmt_line"), 30)}')
        for goal in (20, 150, 260):
            if not s.byte('ui_active'): open_ntune(e, s=s); e.wait(800)
            while s.get('tab') != 1: e.key('tab'); e.wait(300)
            for _ in range(max(0, int(goal - at() + 9) // 10)): e.key('6', 60); e.wait(R.choice([60, 250, 600]))          # 10 s each
            e.wait(R.choice([100, 1500])); gapless(f'{song}, seeking to {at():.0f} s'); leave(e, s)
            for _ in range(2):
                how = R.choice(['folders', 'Scratchpad', 'a new document'])
                if how == 'folders': e.key('2'); e.wait(1200); [(e.key(k), e.wait(R.choice([300, 900]))) for k in ('down', 'right', 'down', 'left')]
                elif how == 'Scratchpad': e.key('a'); e.wait(1500); [(e.key(k), e.wait(60)) for k in ('2', 'plus', '3', 'enter')]
                else: e.key('1'); e.wait(1200); e.key('2'); e.wait(2500); e.key('esc')
                go_home(e)
                if how == 'a new document': e.key('1'); e.wait(1500); e.key('tab'); e.wait(400); e.key('enter'); e.wait(1200); e.key('esc'); e.wait(500)
                gapless(f'{song} at {at():.0f} s, TI-OS: {how}')
        if song == 'FLAC':                                      # its end, and on to the next one
            open_ntune(e, s=s); e.wait(800)
            for _ in range(max(0, int(275 - at()) // 10)): e.key('6', 60); e.wait(300)
            for _ in range(80):
                e.wait(500)
                if e.mem(s.addr('fmt_line'), 3) == b'MP3' and at() < 100: break
            e.wait(2000); gapless('from the first song to the second')
    t.ok(e.heap()[0] is None, 'the heap is damaged')
    for n in e.notes[:5]: t.ok(False, explain(n, s))
t.done()
