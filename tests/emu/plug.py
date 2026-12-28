#!/usr/bin/env python3
"""Earphones and a computer taking turns at the port, while nTune plays or is paused, on
its own screen or in the background: the computer always finds the calculator (and
nDrive), and the music always comes back."""
from common import *
t = Test(__doc__, mhz=150, n=20); R = t.R; ST = {0: 'stopped', 1: 'playing', 2: 'paused'}
with t.emu() as (e, s):
    go_home(e)
    def ui(on):
        if bool(s.byte('ui_active')) == on: return
        if on: open_ntune(e, s=s); e.wait(1500)
        else: leave(e, s)
    def want(state):
        ui(True)
        for _ in range(4):
            if s.byte('state') == state: return True
            e.key('5'); e.wait(1500)
        return s.byte('state') == state
    for k in range(t.n):
        st = R.choice([1, 1, 2, 2]); scr = R.random() < .5; g1, g2 = R.choice([30, 100, 300, 1000, 4000]), R.choice([30, 100, 300, 1000, 4000])
        what = R.choice(['computer', 'computer', 'again', 'none'])
        if not t.ok(want(st), f'round {k}: not {ST[st]} but {ST[s.get("state")]}', True): break
        ui(scr); e.wait(R.choice([100, 2500])); e.cmd('plug none'); e.wait(g1)
        tag = f'round {k}: {ST[st]}, {"nTune open" if scr else "in TI-OS"}, {g1} ms, {what}, {g2} ms'
        if what == 'computer':
            e.cmd('portoff'); r = e.cmd('ls /')
            if t.ok('[ls end]' in r and 'ntune' in r, 'the computer does not find the calculator: ' + tag) and t.start != 'music':
                m = Mtp(e); t.ok(m.open() and m.ls(), 'nDrive does not answer: ' + tag); e.cmd('msc unplug', 'msc off')
            e.cmd('unplug'); e.wait(g2)
        elif what == 'none': e.wait(g2 + 3000)
        a0 = e.audio()['packets']; e.cmd('plug audio'); e.wait(g2); ui(True)
        for _ in range(25 if st == PLAYING else 0):             # (after a very short pull it takes nTune 0.3 s to say so)
            if s.byte('state') != PLAYING: break
            e.wait(20)
        if s.byte('state') != PLAYING: e.key('5')
        e.wait(3000); a1 = e.audio()['packets']
        t.ok(a1 - a0 >= 1000, f'no music with the earphones in again ({a1 - a0} ms of it): {tag}', True)
        if e.notes: break
t.done()
