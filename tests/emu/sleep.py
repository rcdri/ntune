#!/usr/bin/env python3
"""TI-OS's deep sleep, where the processor stops, with nTune (and nDrive) resident. Its clock wakes the calculator after ten minutes, to
save an open document (if it has gone to sleep by itself), and once a day, to look at the battery: nTune must keep still then, and it goes to sleep again. A computer's cable
and a charger's wake it too. After On the pointer, the corner and the music work, each time. After two days TI-OS switches the calculator
off altogether, and Ndless is gone: the place in the song has been saved, although nTune's screen has not been open."""
from common import *
t = Test(__doc__, start='used', mhz=Real(), song='light'); slept = 0; DAY = 86400
def until_asleep(e, limit):
    """the seconds until the processor stops"""
    for k in range(limit * 2):
        if e.asleep(): return k / 2 + .1
        e.wait(500)
    return 0
def rings(e, s, what):
    """the clock's alarm wakes it: dark and still, and back to sleep"""
    global slept; n = e.alarm(); e.wait((n - 2) * 1000); t.ok(n > 2 and e.asleep(), f'{what}: not asleep until the alarm'); up = 0
    for _ in range(120):
        e.wait(100)
        if e.asleep():
            if up: break
        else: up += 1; busy = [v for v in ('output_open', 'ui_active', 'hud') if s.byte(v)]; t.ok(not busy and s.byte('state') == PAUSED and ' vbus 1 ' not in e.cmd('otg'), f'{what}: nTune does something: {busy}')
    slept += n; t.ok(3 <= up <= 60 and e.asleep(), f'{what}: awake for {up * 100} ms'); return n
def well(e, s, what):
    """On: everything works. Then it is paused in the panel, and nothing is in the port"""
    e.key('on'); e.wait(2500); t.ok(e.display_on(), f'{what}: On does not wake it', True); answer(e); t.ok(go_home(e) or answer(e) and go_home(e), f'{what}: no home screen', True)
    t.ok(e.move_to(210, 110), f'{what}: the pointer does not move', True); e.cmd('plug audio'); e.wait(400); to_corner(e, rest=2600); t.ok(s.byte('hud'), f'{what}: no panel in the corner', True); e.key('5'); e.wait(2500)
    a = e.audio(); e.wait(2000); b = e.audio(); t.ok(s.byte('state') == PLAYING and b['packets'] - a['packets'] >= 1990 and b['gaps'] == a['gaps'], f'{what}: no music: {s.byte("state")} {a} {b}', True); pause(e, s); unplug(e)
def answer(e):
    if asks_to_save(e.image()): e.key('tab'); e.wait(300); e.key('enter'); e.wait(1200)          # No
    return True
def pause(e, s):
    if not s.byte('hud'): to_corner(e, rest=2600); t.ok(s.byte('hud'), 'no panel', True)
    e.key('5'); e.wait(600); e.key('esc'); e.wait(700); t.ok(s.byte('state') == PAUSED, 'not paused', True)
def unplug(e): e.cmd('plug none'); e.wait(1500); e.cmd('portoff')
def document(e): go_home(e); e.key('1'); e.wait(2500); answer(e); e.wait(1500); e.key('enter'); e.wait(3000); [(e.key(k), e.wait(150)) for k in ('2', 'plus', '3', 'enter')]; e.wait(1500)       # new, and not saved
with t.emu() as (e, s):
    go_home(e); pause(e, s); document(e); e.switch_off(); e.wait(4000); t.ok(not e.display_on() and not e.asleep(), 'paused, with the port still nTune\'s: it must not sleep yet')
    n = until_asleep(e, 1000); t.ok(n > 500 and ' vbus 1 ' not in e.cmd('otg'), f'it sleeps after {n} s'); n = rings(e, s, 'the battery'); t.ok(DAY - 60 <= n <= DAY, f'that alarm after {n} s'); well(e, s, 'after a day')
    document(e); n = until_asleep(e, 250); t.ok(150 < n < 190, f'left alone, without earphones, it sleeps after {n} s'); n = rings(e, s, 'the document'); t.ok(590 <= n <= 600, f'that alarm after {n} s'); e.wait(60000); well(e, s, 'after the document')
    e.switch_off(); t.ok(until_asleep(e, 10), 'it does not sleep'); e.wait(20000); names = e.cmd('ls /'); e.wait(1000); t.ok(not e.asleep() and e.display_on() and 'ntune/' in names, 'a computer does not wake it', True)
    if t.start != 'music': m = Mtp(e); t.ok(m.open() and 'documents' in (m.ls() or {}), 'nDrive does not answer after that', True); e.cmd('msc off')
    e.cmd('unplug'); e.wait(1500); e.switch_off(); t.ok(until_asleep(e, 10), 'after the computer it does not sleep', True); e.wait(20000); e.cmd('cable charger'); e.wait(8000); t.ok(not e.asleep(), 'a charger does not wake it'); e.cmd('cable out'); e.wait(1500)
    if not e.asleep(): e.switch_off(); t.ok(until_asleep(e, 200), 'after the charger it does not sleep', True)
    e.wait(5000); well(e, s, 'after a charger'); e.cmd('plug audio'); e.wait(400); to_corner(e, rest=2600); e.key('5'); e.wait(2500); e.key('esc'); e.wait(700); e.switch_off(); e.wait(6000); t.ok(s.byte('state') == PLAYING and not e.display_on(), 'no music with the display off')
    e.cmd('plug none'); n = until_asleep(e, 10); was = s.get('heard_pos'); e.cmd('portoff'); t.ok(n, 'the earphones come out with the display off: it does not sleep'); rings(e, s, 'the battery'); e.wait(DAY * 1000 + 30000); slept += DAY; n0 = len(e.out)
    e.key('on'); e.wait(25000); t.ok(e.display_on() and go_home(e) and any('OS Loader Time' in l for l in e.out[n0:]) and in_front(e, s) is False, 'after two days it does not start again', True)
    p = os.path.join(WORK, t.tag + '.state'); t.ok(e.get('/ntune/state.tns', p), 'nothing saved'); x = open(p).read(); at = int(re.search(r'pos=(\d+)', x)[1]); t.ok(abs(at - was) < 100 and 'q=' in x, f'saved: {at} ms, was {was}'); os.unlink(p)
t.done(f'asleep for {slept / 3600:.0f} h')
