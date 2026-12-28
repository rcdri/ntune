#!/usr/bin/env python3
"""The panel over every TI-OS app: opened from the corner, closed by its timeout, by Esc
and by a press outside. The picture must then be what it was, with one arrow, and the
app must take keys again."""
from common import *
from PIL import ImageChops
t = Test(__doc__)
def diff(a, b, skip=()):
    """how many pixels differ, without the progress line and the places in SKIP"""
    a, b = a.copy(), b.copy()
    for r in [(0, 0, 320, 1)] + list(skip): a.paste((0, 0, 0), r); b.paste((0, 0, 0), r)
    d = ImageChops.difference(a, b).convert('L').point(lambda v: 255 if v > 24 else 0)
    return d.histogram()[255], d.getbbox()
def settle(e):
    """TI-OS hides its arrow after 6 s, but not in every app"""
    for _ in range(16):
        if not e.awake(): break
        e.wait(500)
    e.wait(700)
def picture(e): return [(e.image(), e.wait(300))[0] for _ in range(5)]             # with a text cursor and without
def arrow(e): x, y = e.tip(); return [(x - 3, y - 4, x + 14, y + 20)]              # asleep too: after its clock TI-OS leaves an arrow standing
apps = [('home', None), ('Calculator', '1'), ('Graphs', '2'), ('Geometry', '3'), ('Lists', '4'), ('Data', '5'), ('Notes', '6'), ('Vernier', '7'),
        ('My Documents', 'browse'), ('Scratchpad', 'scratch'), ('a dialog', 'dialog')]
with t.emu() as (e, s):
    first = True
    for name, k in apps:
        go_home(e)
        if k and k.isdigit():
            e.key('1'); e.wait(1800)
            if not first: e.key('tab'); e.wait(400); e.key('enter'); e.wait(2500)       # do not save the last one
            first = False; e.key(k); e.wait(6000)
        elif k == 'browse': e.key('2'); e.wait(3000)
        elif k == 'scratch': e.key('a'); e.wait(3000); e.key('3'); e.key('plus'); e.key('4'); e.wait(500)
        elif k == 'dialog' and t.start == 'dark': e.key('5'); e.wait(1200); e.key('4'); e.wait(2500)         # Status: Ndless's persistent loader does not let TI-OS ask whether to save
        elif k == 'dialog': e.key('1'); e.wait(2500)
        for how in ('its timeout', 'Esc', 'a press outside'):
            settle(e); before = picture(e); skip = arrow(e)
            to_corner(e, rest=2600)
            if not t.ok(s.byte('hud'), f'{name}: the corner does not open the panel', True): break
            if how == 'its timeout': e.wait(10500)
            elif how == 'Esc': e.key('esc'); e.wait(700)
            else:
                for _ in range(8):
                    if e.tip()[0] > 270 or e.tip()[1] > 160: break
                    e.finger([(0, 900, 1000), (120, 1500, 600)], period=10); e.wait(60)
                e.press(); e.wait(900)
            t.ok(not s.byte('hud') and not s.byte('ui_active'), f'{name}: {how} does not close it', True)
            settle(e); after = picture(e); n, box = min(diff(x, y, skip + arrow(e)) for x in before for y in after)
            if not t.ok(n <= 12, f'{name}: {n} pixels differ after {how}, in {box}'): t.pics += [before[0], after[0]]
        a = e.image()
        if k in ('1', 'scratch'): e.key('7'); e.wait(700)
        elif k == 'dialog': e.key('esc'); e.wait(900)
        elif k and k.isdigit(): e.key('menu'); e.wait(900)
        else: e.key('down'); e.wait(500)
        t.ok(diff(a, e.image())[0] >= 20, f'{name}: no answer to a key', True)
        if k and k.isdigit() and k != '1': e.key('esc'); e.wait(500)
    a = e.audio(); t.ok(a['gaps'] == 0, f'{a["gaps"]} gaps in the music')
t.done()
