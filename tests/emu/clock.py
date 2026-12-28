#!/usr/bin/env python3
"""Somebody sets the calculator's clock (TI's software on a computer can): seconds, hours, years, forwards and back, while music plays, while it is paused, while
the panel is open and while a computer is connected. The music goes on without a gap, nTune's own time does not jump, the corner stays as
quick as before, and nDrive goes on, too. (Needs a kit from December 25 on: fbctl's "rtc set".)"""
from common import *
t = Test(__doc__, mhz=Real(), song='light', n=10); R = t.R; JUMPS = [1, 2, 5, 9, 30, 59, 61, 600, 1200, 3600, 86400, 31536000 * 8]
with t.emu() as (e, s):
    if 'unknown' in e.cmd('rtc set +0'): sys.exit('this fbctl has no "rtc set"')
    go_home(e)
    for _ in range(3):
        if s.byte('state') == PLAYING: break
        to_corner(e); rest(e, s); e.key('5'); e.wait(2500); e.key('esc'); e.wait(600)
    t.ok(s.byte('state') == PLAYING, 'it does not play', True); e.wait(8000)
    for n in range(t.n):
        by = R.choice(JUMPS) * R.choice([1, 1, -1]); how = R.choice(['music', 'panel', 'screens', 'display off']); where = f'clock set by {by:+d} s, {how}'; e.cmd(f'echo # {where}'); g = e.audio()['gaps']
        if how == 'panel': to_corner(e); rest(e, s)
        if how == 'screens': open_ntune(e, s=s); e.wait(500)
        if how == 'display off': e.chord('ctrl', 'on'); e.wait(3000)
        m, v, a = s.get('ms_now'), e.now(), e.audio()['packets']; e.cmd(f'rtc set {by:+d}'); e.wait(9000); m, v, a = s.get('ms_now') - m, e.now() - v, e.audio()['packets'] - a
        t.ok(abs(m - v) < 200, f"{where}: {v:.0f} ms are {m} by nTune's clock"); t.ok(s.byte('state') == PLAYING and e.audio()['gaps'] == g and a > 8900, f'{where}: state {s.byte("state")}, {a} packets in 9 s, {e.audio()["gaps"] - g} gaps', True)
        if how == 'display off': e.key('on'); e.wait(2500); t.ok(e.display_on(), f'{where}: the display stays off')
        leave(e, s) if how == 'screens' else (e.key('esc'), e.wait(700)); go_home(e); to_corner(e); how2, x = rest(e, s); t.ok(how2 == 'ok' and x < 3500, f'{where}: the panel afterwards: {how2}, {x}', True); e.key('esc'); e.wait(700)
        if not t.ok(not e.notes, f'{where}: {e.notes[:1]}'): break
    # Seven weeks without a restart: nTune's own clock begins again at 0. Just before that, during it and afterwards everything takes the time it always does
    if s.byte('state') == PLAYING:
        e.poke(s.addr('ms_now'), 2 ** 32 - 25000); e.wait(3000); g = e.audio()
        for n in range(5):
            where = f'its clock at {s.get("ms_now")} ms'; go_home(e); to_corner(e); how, x = rest(e, s); t.ok(how == 'ok' and x < 3500, f'{where}: the panel: {how}, {x}', True); e.key('plus'); e.wait(300); shown = s.get('vol_until'); e.wait(1500)
            t0 = e.now()
            while s.byte('ui_active') and e.now() - t0 < 14000: e.wait(100)
            t.ok(e.now() - t0 < 12000, f'{where}: the panel stays open', True)
        open_ntune(e, s=s); e.wait(500); e.key('plus'); e.wait(2500); t.ok(not s.get('vol_until') and not s.get('toast_until'), f'after that: something stays on the screen, {s.get("vol_until")} {s.get("toast_until")} at {s.get("ms_now")}', True); leave(e, s)
        b = e.audio(); t.ok(s.get('ms_now') < 200000 and s.byte('state') == PLAYING and b['gaps'] == g['gaps'], f'after that: clock {s.get("ms_now")}, state {s.byte("state")}, {b["gaps"] - g["gaps"]} gaps', True)
    if t.start != 'music':
        e.cmd('plug none'); e.wait(3500); e.cmd('portoff'); e.wait(500); e.cmd('ls /'); m = Mtp(e); t.ok(m.open(), 'nDrive does not answer'); music = m.ls(m.ls()['documents'][0])['Music'][0]
        for by in (-86400, 3600, -5, 700): data = R.randbytes(300000); m.begin_upload(music, f'c{by}.tns', data); e.wait(60); e.cmd(f'rtc set {by:+d}'); rc, _ = m.end(); t.ok(rc == 0x2001 and m.download(m.ls(music)[f'c{by}.tns'][0]) == data, f'a copy while the clock is set by {by:+d} s: {rc:x}')
    bad, _ = e.heap(); t.ok(not bad and not e.notes, bad or e.notes[:1])
t.done()
