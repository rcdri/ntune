#!/usr/bin/env python3
"""The panel over whatever is on the screen: TI-OS is taken somewhere at random (apps, menus, dialogs, page sorter, half-typed sums, the file browser), the
arrow rests in the corner until the panel opens, and it is closed: by its timeout, by Esc, by leaving it, by a press outside. TI-OS's picture must
then be what it was, whatever that is, with one arrow; and the panel must come on time, or there must be a reason why it cannot."""
from common import *
from walk import Walk
from PIL import ImageChops
t = Test(__doc__, n=60, song='light'); R = t.R; seen = {}; why = {}; late = []
LINE = (0, 0, 320, 1)                                           # the song's progress
def diff(a, b, skip):
    a, b = a.copy(), b.copy()
    for r in skip: a.paste((0, 0, 0), r); b.paste((0, 0, 0), r)
    d = ImageChops.difference(a, b).convert('L').point(lambda v: 255 if v > 24 else 0); return d.histogram()[255], d.getbbox()
def alike(A, B, skip): return min((diff(x, y, skip) for x in A for y in B), key=lambda r: r[0])
with t.emu() as (e, s):
    def arrow(): x, y = e.tip(); return (x - 45, y - 45, x + 80, y + 45)                       # with what TI-OS writes next to it
    def pictures(at):
        """with the arrow always in the same place, and TI-OS at rest; a text cursor blinks"""
        e.move_to(at[0] - 40, at[1] - 30, tries=6); ok = e.move_to(*at, tries=10); a = e.image()
        for _ in range(40):
            e.wait(700); b = e.image(); h = e.hits({'get_event': 0x102ffea8}, 300)['get_event']
            if h and e.peek(0x1148d1fc) != 7 and diff(a, b, [LINE])[0] < 300: break
            a = b
        e.wait(1500); return ok, [(e.image(), e.wait(280))[0] for _ in range(5)]
    w = Walk(e, R)
    for n in range(t.n):
        did = w.go(4)
        if s.byte('ui_active'): leave(e, s)                     # a press on ntune.tns in the file browser
        if not e.display_on(): e.key('on'); e.wait(2500)
        e.lift(); at = R.choice([(300, 60), (200, 215), (310, 160), (150, 170)]); ok, before = pictures(at); skip = [LINE, arrow()]
        if not ok: why['TI-OS shows no arrow'] = why.get('TI-OS shows no arrow', 0) + 1; continue
        to_corner(e); how, what = rest(e, s); e.cmd(f'echo # {did}: {how} {what}')
        if how != 'ok':
            if not t.ok(how != 'MISSED', f'{did}: no panel, {what}'): t.pics += [before[0], e.image()]
            why[what] = why.get(what, 0) + 1; continue
        late.append(what); e.lift(); how = R.choice(['its timeout', 'Esc', 'leaving it', 'a press outside', 'Esc']); seen[how] = seen.get(how, 0) + 1
        if how == 'its timeout': e.wait(10600)
        elif how == 'Esc': e.wait(R.choice([20, 300, 900])); e.key('esc'); e.wait(800)
        else:
            e.move_to(R.randint(265, 310), R.randint(110, 230), tries=8)
            if how == 'leaving it': e.wait(2600)
            else: e.press(); e.wait(900)
        if not t.ok(not s.byte('hud') and not s.byte('ui_active'), f'{did}: {how} does not close it', True): break
        ok, after = pictures(at); skip.append(arrow()); k, box = alike(before, after, skip)
        if k > 12: after = pictures(at)[1]; k, box = min((k, box), alike(before, after, skip), key=lambda r: r[0])       # (TI-OS's tooltips come and go)
        if not t.ok(k <= 12, f'{did}: {k} pixels differ after {how}, in {box}'): t.pics += [before[0], after[0]]
        if e.notes: break
    bad, k = e.heap(); t.ok(not bad, bad); a = e.audio(); t.ok(a['gaps'] == 0, f'{a["gaps"]} gaps in the music')
t.done(f'{len(late)} panels after {min(late, default=0)} to {max(late, default=0)} ms, closed by ' + ', '.join(f'{k} ({v})' for k, v in seen.items()) + '; no panel: ' + ', '.join(f'{k} ({v})' for k, v in why.items()))
