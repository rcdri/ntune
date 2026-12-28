#!/usr/bin/env python3
"""The battery runs empty while nTune holds the port. After a minute below 3.4 V TI-OS switches the calculator off, whatever is said to
power it: by then the music must have paused, with its place written down, and the port's 5 V must be off. On the way down TI-OS changes its
symbol and warns, and the music plays on. With music in TI-OS, on nTune's screen, with the display off, and paused. Charged again, a
calculator in daily use (--start used, dark) starts cold, and nTune goes on where it was."""
from common import *
t = Test(__doc__, start='used', song='light'); off_after, before = [], []; flash = os.path.join(WORK, f'{t.tag}.img')
def volts(e): return ' vbus 1 ' in e.cmd('otg')
def asleep(e): return '[power asleep' in e.cmd('power')
def warned(im): return dialog(im, ((60, 150), (250, 160), (200, 58))) and accent(im.getpixel((140, 168)))      # "Critical Battery"
state = None
if t.start == 'dark':                                           # Ndless comes by itself there, if its resources are in place: a computer copies them first
    with t.emu() as (e, s):
        go_home(e); to_corner(e, rest=2600); e.key('5'); e.wait(500); e.key('esc'); e.wait(700); e.cmd('plug none'); e.wait(1500); e.cmd('portoff'); t.ok(e.put(os.path.join(KIT, INSTALLER[0]), '/ndless/' + INSTALLER[0]), 'copying'); e.wait(1500)
        e.cmd('unplug'); e.wait(1500); e.key('esc'); e.wait(800); go_home(e); e.cmd('plug audio'); e.wait(500); to_corner(e, rest=2600); e.key('5'); e.wait(2500); e.key('esc'); e.wait(700); state = t.tag; t.ok(s.byte('state') == PLAYING and e.snap(state_file(state)), 'it does not play again', True)
for where in ("nTune's screen", 'display off', 'paused', 'TI-OS'):
    with t.emu(state) as (e, s):
        if where == "nTune's screen": open_ntune(e, s=s); e.wait(1500)
        else: go_home(e)
        if where == 'paused': to_corner(e, rest=2600); e.key('5'); e.wait(500); e.key('esc'); e.wait(700); t.ok(s.byte('state') == PAUSED and volts(e), 'not paused')
        if where == 'display off': e.switch_off(); e.wait(3500); t.ok(not e.display_on() and s.byte('state') == PLAYING, 'no music with the display off')
        for mv in (3620, 3480) if where == 'TI-OS' else ():     # 10%, 2%
            e.cmd(f'battery {mv}'); a = e.audio(); e.wait(20000); b = e.audio(); t.ok(b['packets'] - a['packets'] > 19900 and b['gaps'] == a['gaps'], f'music at {mv} mV: {a} {b}'); to_corner(e, rest=2600); t.ok(s.byte('hud'), f'no panel at {mv} mV', True); e.key('esc'); e.wait(700)
        e.cmd('battery 3370'); t0 = e.now(); quiet = None; saw = False
        while not asleep(e) and e.now() - t0 < 130000:
            e.wait(250)
            if e.display_on() and int(e.now()) // 250 % 8 == 0: saw = saw or warned(e.image())
            if quiet is None and not volts(e): quiet = e.now(); t.ok(s.byte('state') == PAUSED and not s.byte('output_open'), f'{where}: the port is off, but {s.byte("state")}'); pos = s.get('heard_pos')
        t1 = e.now()
        if not t.ok(asleep(e), f'{where}: TI-OS does not switch it off', True) or not t.ok(quiet, f'{where}: the 5 V are still on when the calculator goes off'): continue
        off_after.append(round((t1 - t0) / 1000)); before.append(round((t1 - quiet) / 1000)); t.ok(t1 - quiet > (600 if where == 'display off' else 8000), f'{where}: the port is given back only {t1 - quiet:.0f} ms before that')      # (with the display off that is all TI-OS has waited for: it goes to sleep)
        if where != 'display off': t.ok(saw, f'{where}: TI-OS\'s warning does not come up')
        t.ok('ok' in e.cmd(f'saveflash {flash}'), 'flash')
    if t.start not in ('used', 'dark') or where == 'paused': continue
    e, s, _ = t.cold_start(flash); t.ok(s.byte('state') != PLAYING and s.get('heard_pos') == pos, f'{where}: after the start at {s.get("heard_pos")} ms instead of {pos}')
    e.cmd('plug audio'); e.wait(400); open_ntune(e, s=s); e.wait(1500); e.key('5'); e.wait(3000); a = e.audio(); e.wait(2000); t.ok(s.byte('state') == PLAYING and e.audio()['packets'] - a['packets'] >= 1990, f'{where}: it does not play again: state {s.byte("state")}', True)
    for n in e.notes[:5]: t.ok(False, explain(n, s))
    e.quit()
for f in (flash, flash + '.snap') + ((state_file(state),) if state else ()):
    if os.path.exists(f): os.unlink(f)
t.done(f'switched off after {", ".join(map(str, off_after))} s, the port given back {", ".join(map(str, before))} s before')
