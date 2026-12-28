#!/usr/bin/env python3
"""Something else than the EarPods is plugged in and Play pressed: a USB-C headphone adapter, other headsets, a converter, a memory stick, a keyboard, a hub, a phone,
a device that never answers, and N that are damaged in their descriptors and in the way they answer. nTune plays through them or says what is
wrong, within seconds; nothing crashes, TI-OS does not stand still for long and no memory is lost. The EarPods play after each of them, and a
computer finds the calculator. (Needs a kit from December 25 on: fbctl's "device".)"""
from common import *
t = Test(__doc__, mhz=Real(), song='light', n=40); R = t.R; PLAY = 'dongle hidac headset fixed range mono endless'.split(); NOT = 'stick keyboard hub phone mute'.split(); played = refused = slow = 0
with t.emu() as (e, s):
    error = lambda: ntune_log(e, s).split('---- ntune usb open ----')[-1]
    def panel(where):
        to_corner(e); how, x = rest(e, s); return t.ok(how == 'ok' or x == 'the panel is open', f'{where}: no panel, {x}', True)
    def press(where, most):
        """Play; (ms until sound comes or nTune has given up, packets in the second after that)"""
        a = e.audio()['packets']; t0 = e.now(); m0 = s.get('ms_now'); e.key('5'); n = 0
        while e.now() - t0 < most:
            e.wait(100); n = e.audio()['packets'] - a
            if n > 0 or any(int(x) >= m0 for x in re.findall(r'\[ *(\d+)\] (?:FAILED|LOST)', ntune_log(e, s))): break
        took = e.now() - t0; e.wait(1000); return took, e.audio()['packets'] - a - n
    panel('at first'); e.key('esc'); e.wait(500); free = None
    for k, name in enumerate(PLAY + NOT + ['odd'] * t.n):
        seed = t.seed * 1000 + k; where = name if name != 'odd' else f'odd {seed}'; e.cmd(f'echo # {where}', 'plug none'); e.wait(R.choice([100, 900, 1500])); e.cmd(f'device {name} {seed}', 'plug audio'); e.wait(R.choice([0, 300, 700])); go_home(e)
        if not panel(where): break
        took, n = press(where, 20000); slow = max(slow, took); st = s.byte('state')
        if name in PLAY: t.ok(st == PLAYING and n > 950, f'{where}: state {st}, {n} packets in a second', True); t.ok(e.audio()['bad'] == 0, f'{where}: {e.audio()["bad"]} wrong packets')
        elif name in NOT: t.ok(st == PAUSED and 'FAILED' in error(), f'{where}: state {st}, {error()[-300:]}', True)
        else: t.ok((st == PLAYING and n > 900) or st == PAUSED, f'{where}: state {st}, {n} packets, {error()[-300:]}', True)
        played += st == PLAYING; refused += st != PLAYING
        if R.random() < 0.5 and st == PLAYING: e.key('5'); e.wait(600)
        e.key('esc'); e.wait(500); e.cmd('plug none'); e.wait(R.choice([200, 1500])); e.cmd('audio clear', 'device earpods %d' % R.randrange(2), 'plug audio'); e.wait(R.choice([0, 400]))
        if not panel(f'after {where}'): break
        if s.byte('state') == PLAYING: e.key('5'); e.wait(500)
        took, n = press(where, 8000); t.ok(s.byte('state') == PLAYING and n > 950 and e.audio()['bad'] == 0, f'the EarPods after {where}: state {s.byte("state")}, {n} packets, {error()[-300:]}', True)
        e.key('5'); e.wait(500); e.key('esc'); e.wait(500); bad, _ = e.heap(); f = e.free_blocks()[0]; free = free or f
        t.ok(not bad and not e.notes, f'{where}: {bad or e.notes[:1]}'); t.ok(f > free - 60000, f'{where}: {free - f} bytes of memory are gone')
        if e.notes: break
        if k % 9 == 8: e.cmd('plug none'); e.wait(3500); e.cmd('portoff'); e.wait(500); t.ok('Music' in e.cmd('ls /'), f'after {where} a computer does not find the calculator', True); e.cmd('unplug'); e.wait(2500); close_boxes(e)
t.done(f'{played} play, {refused} do not; {slow:.0f} ms at most until one or the other')
