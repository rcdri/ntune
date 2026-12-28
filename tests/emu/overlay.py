#!/usr/bin/env python3
"""What nTune paints over TI-OS's picture (the line at the top, the ring in the corner, its panel, its screens) is whole on the display, and so is what TI-OS paints there afterwards. A DMA takes the picture to the
display, and what is still in the processor's cache stays behind: with nTune 1.3.10 the line and the ring had gaps of 16 pixels for a tenth of a second, again and again. The emulator does the same at the speed of
the real processor, and counts such pieces: there must be none, wherever the user is."""
from common import *
from walk import Walk
t = Test(__doc__, mhz=Real(), n=16, song='light'); pictures = 0
if t.mhz != Real(): sys.exit('only at the speed of the real processor (--mhz real)')
def pieces(e):
    """since the last time: pictures that were copied to the display, and pieces of 32 bytes in them that were old"""
    m = re.search(r'pictures to the display (\d+), \d+ of them with (\d+) old', e.cmd('cpu')); return int(m[1]), int(m[2])
with t.emu() as (e, s):
    def whole(what):
        global pictures
        n, old = pieces(e); pictures += n; t.ok(n and not old, f'{what}: {old} old pieces on the display, in {n} pictures' if n else f'{what}: nothing reached the display', True)
    leave(e, s); go_home(e); e.wait(1500); pieces(e); seen = set(); gaps = 0
    for _ in range(180):                                        # the line, 60 times a second: one colour up to where the song is, another one after that
        e.wait(1000 / 60); im = e.image(); row = [im.getpixel((x, 0)) for x in range(320)]; n = next((x for x in range(320) if row[x] != row[0]), 320); gaps += len(set(row[n:])) > 1; seen.add(row[0])
    t.ok(not gaps and len(seen) == 1, f'the line at the top has gaps in {gaps} of 180 pictures', True); whole('the line')
    for k in range(3):
        e.wake(); e.move_to(200, 120); e.wait(600); whole('the pointer moves'); to_corner(e, rest=0)
        for _ in range(60):
            if s.byte('hud'): break
            e.wait(50)
        t.ok(s.byte('hud'), 'no panel', True); whole('the ring'); e.key(t.R.choice(['plus', 'minus', '6'])); e.wait(1500); whole('the panel'); e.key('esc'); e.wait(1500); whole('the panel has closed')
    open_ntune(e, s=s); e.wait(1500); [(e.key(k), e.wait(400)) for k in ('1', 'down', 'down', 'tab', 'tab')]; whole("nTune's screens"); leave(e, s); e.wait(1500); whole("nTune's screens have closed"); w = Walk(e, t.R)
    for n in range(t.n):
        way = w.go(1); e.wait(800); whole(f'{n}, {way}')
        if not t.ok(not e.notes, f'{n}, {way}: a crash'): break
t.done(f'{pictures} pictures')
