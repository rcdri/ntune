#!/usr/bin/env python3
"""TI's own software works on the calculator's files (its link lists, sends, fetches, deletes, makes and removes folders) while nTune's screens or its panel are open, or while they are opening or closing. Everything is
answered soon. For a file that is fetched TI-OS has to say something first: nTune's screens make way for that and come back a few seconds later, unless the user does something else by then. The music
plays on, or stays as it was. (nTune 1.3.10 kept TI-OS from answering for as long as its screens were open.)"""
from common import *
t = Test(__doc__, mhz=Real(), n=16, song='light'); R = t.R; f = os.path.join(WORK, t.tag + '.file'); slowest = 0; back = 0
with t.emu() as (e, s):
    leave(e, s); e.cmd('plug none'); e.wait(1500); e.cmd('portoff'); e.wait(300); t.ok('Music' in e.cmd('ls /'), "TI's link does not answer"); song = os.urandom(30000)
    def link(what, *a):
        """how long it took; None: it did not work"""
        global slowest
        t0 = e.now(); r = e.cmd(' '.join((what,) + a)); ms = round(e.now() - t0); ok = '[ls end]' in r if what == 'ls' else '[usb done 100' in r; slowest = max(slowest, ms) if ok else slowest; return ms if ok else None
    def done():
        """away with TI-OS's own messages: Document Sent, Received, Deleted, one for each file"""
        quiet = 0
        for _ in range(40):                                     # (they come one after the other, the next a moment after the one before)
            up = not s.byte('ui_active') and e.peek(0x113c66d0); quiet = 0 if up else quiet + 1
            if quiet == 6: break
            up and e.key('esc'); e.wait(250)
    for n in range(t.n):
        how = ['open', 'panel', 'browser', 'open'][n % 4] if n < 4 else R.choice(['open', 'open', 'open', 'panel', 'browser', 'home', 'opening', 'closing']); where = f'{n}, {how}'
        if how in ('open', 'closing'): t.ok(open_ntune(e, s=s), f'{where}: nTune does not open', True); e.wait(R.choice([300, 1500]))
        elif how == 'panel': to_corner(e, rest=2600); t.ok(s.byte('hud'), f'{where}: no panel', True)
        elif how == 'browser': e.key('2'); e.wait(2500)
        if how == 'opening': t.ok(open_ntune(e), f'{where}: nTune is not there', True); e.wait(R.choice([0, 50, 200, 600]))
        if how == 'closing': e.key('esc', 30); e.wait(R.choice([0, 30, 100]))
        up = s.byte('ui_active') and not s.byte('hud'); open(f, 'wb').write(song[:R.choice([100, 9000, 30000])]); jobs = R.sample(['put', 'get', 'ls', 'folder', 'get'], R.randint(1, 4)) if n >= 4 else ['get']
        for j in jobs:
            if j == 'put': ms = link('put', f, f'/ntune/x{n}.tns'); got = ms is not None and link('rm', f'/ntune/x{n}.tns') is not None
            elif j == 'folder': ms = link('mkdir', f'/ntune/d{n}'); got = ms is not None and link('rmdir', f'/ntune/d{n}') is not None
            elif j == 'ls': ms = link('ls', '/ntune'); got = ms is not None
            else: ms = link('get', '/ntune/settings.tns', f + '.back'); got = ms is not None and open(f + '.back', 'rb').read(7) == b'output='
            t.ok(got and ms < 7000, f'{where}: {j} takes {ms} ms' if got else f'{where}: {j} does not work', True)
        if up and jobs[-1] == 'get' and how == 'open' and set(jobs) <= {'get', 'ls'}:
            if n < 4 or R.random() < 0.6:                       # they come back
                for _ in range(24):
                    if s.byte('ui_active'): break
                    e.wait(250)
                t.ok(s.byte('ui_active'), f"{where}: nTune's screens do not come back", True); back += 1; e.wait(700); h = e.image(); e.key('tab'); e.wait(500); t.ok(e.image().tobytes() != h.tobytes(), f'{where}: they do not take a key', True)
            else: e.wait(500); e.key('2'); e.wait(5000); t.ok(not s.byte('ui_active'), f"{where}: nTune's screens come while the user is at something else", True)
        done(); leave(e, s); done(); go_home(e); t.ok(is_home(e.image()) and not e.notes, f'{where}: afterwards TI-OS is not at home', True); bad, _ = e.heap(); t.ok(not bad, bad)
        if e.notes: break
    e.cmd('unplug', 'plug none'); e.wait(2500); to_corner(e); how, what = rest(e, s); t.ok(how == 'ok', f'the corner afterwards: {how}, {what}', True)
[os.path.exists(x) and os.unlink(x) for x in (f, f + '.back')]
t.done(f'the longest took {slowest} ms, the screens came back {back} times')
