#!/usr/bin/env python3
"""The earphones are not in the calculator but in a USB hub, as in a dock or an adapter with more than one socket: a high-speed one, which passes
full-speed sound on in pieces, and a full-speed one. They play, go on after a pause, and nTune notices when they are pulled out of the hub, also
while it pauses. A hub with nothing in it, or with nothing that has sound, says so. (Needs a kit from December 28 on: fbctl's "hub".)"""
from common import *
t = Test(__doc__, mhz=Real(), song='light'); done = 0
WAYS = [('earpods', 1, ''), ('dongle', 3, ''), ('headset', 4, ''), ('mono', 2, ''), ('fixed', 1, ''), ('hidac', 2, ''), ('earpods', 4, 'full'), ('headset', 1, 'full')]
with t.emu() as (e, s):
    error = lambda: ntune_log(e, s).split('---- ntune usb open ----')[-1]
    def panel(where):
        to_corner(e); how, x = rest(e, s); return t.ok(how == 'ok' or x == 'the panel is open', f'{where}: no panel, {x}', True)
    def sound(where, ms=1500):
        a = e.audio(); e.wait(ms); b = e.audio(); n = b['packets'] - a['packets']
        return t.ok(n > ms - 60 and b['bad'] == a['bad'], f'{where}: {n} packets in {ms} ms, {b["bad"] - a["bad"]} wrong; {error()[-500:]}', True)
    def until(state, most):
        t0 = e.now()
        while s.byte('state') != state and e.now() - t0 < most: e.wait(100)
        return e.now() - t0
    panel('at first')
    for name, port, kind in WAYS:
        where = f'{name} at port {port} of a {kind or "high-speed"} hub'
        e.cmd('plug none'); e.wait(900); e.cmd('audio clear', f'device {name}', f'hub {port} {kind}', 'plug audio'); e.wait(500)
        e.key('5'); took = until(PLAYING, 9000); e.wait(800)
        if not sound(where): break
        e.key('5'); e.wait(700); e.key('5'); e.wait(600); sound(where + ', after a pause')
        e.key('5'); e.wait(3500); e.key('5'); e.wait(900); sound(where + ', after a long one')
        t.ok('iso frame' not in error() and 'LOST' not in error(), f'{where}: {error()[-400:]}')
        if done % 2:
            e.cmd('hub out'); ms = until(PAUSED, 6000); t.ok(ms < 2600, f'{where}: pulled out of the hub, noticed after {ms:.0f} ms', True)
        else:
            e.key('5'); e.wait(1500); t.ok(s.byte('output_open') == 1, f'{where}: let go of too early'); e.cmd('hub out'); e.wait(3500)
            t.ok(s.byte('output_open') == 0, f'{where}: pulled out of the hub while it pauses: not noticed', True)
        e.wait(1000); e.cmd('hub in'); e.wait(600); e.key('5'); until(PLAYING, 9000); e.wait(800); sound(where + ', back in the hub')
        e.key('5'); e.wait(700); done += 1; print(f'  {where}: plays after {took:.0f} ms', flush=True)
        bad, _ = e.heap(); t.ok(not bad and not e.notes, f'{where}: {bad or e.notes[:1]}')
    for name, out, text in (('stick', False, 'has a usable audio output'), ('earpods', True, 'usable audio output'), ('mute', False, 'usable audio output')):
        e.cmd('plug none'); e.wait(900); e.cmd(f'device {name}', 'hub 2', *(['hub out'] if out else []), 'plug audio'); e.wait(500); n = len(ntune_log(e, s).split('---- ntune usb open ----')); panel(name); e.key('5'); e.wait(9000)
        t.ok(s.byte('state') == PAUSED and len(ntune_log(e, s).split('---- ntune usb open ----')) > n and text in error(), f'{name} {out}: {error()[-400:]}', True)
    e.cmd('plug none', 'hub 0'); e.wait(900); e.cmd('audio clear', 'device earpods', 'plug audio'); e.wait(500); panel('last'); e.key('5'); until(PLAYING, 9000); e.wait(800); sound('the EarPods without a hub, afterwards')
t.done(f'{done} ways through a hub')
