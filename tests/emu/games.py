#!/usr/bin/env python3
"""Other Ndless programs while nTune plays, or is paused with the earphones in: games stop everything else on the calculator, for as long as they run. Some borrow
TI-OS's tick timer (msleep), some take the timer that nTune uses and leave it stopped or at another speed, some need all the memory, and some have
sound of their own through the same earphones, and may not put the port back. Afterwards the music goes on by itself (or with Play, if it was
paused), the corner opens and the arrow is as fast as before, no memory is lost, and a computer finds the calculator and nDrive.
If nTune is paused a game with sound gets the port. The programs: game/ (prebuilt with nTune 1.3.11's USB code)."""
from common import *
t = Test(__doc__, mhz=Real(), song='light'); R = t.R; HERE_ = os.path.join(HERE, 'game'); SECS = 4
GAMES = [('g1', 'a game'), ('g2', 'msleep'), ('g3', 'SDL'), ('g4', 'interrupts on'), ('g5', 'all the memory'), ('g6', 'the timer stopped'), ('g7', 'the timer faster'), ('g8', "TI-OS's box"), ('g9', 'the touchpad'), ('u1', 'sound of its own'), ('u2', 'sound of its own, port left as it is'), ('u3', 'sound of its own by force')]
silent = []
with t.emu() as (e, s):
    e.cmd('plug none', f'device earpods {t.seed % 2}'); e.wait(1500); e.cmd('portoff', 'mkdir /AAA')               # with an odd seed they do not tell which setting they are at
    for g, _ in GAMES: t.ok(e.put(os.path.join(HERE_, 'usbgame.tns' if g[0] == 'u' else 'game.tns'), f'/AAA/{g}_{SECS}.tns'), f'{g} cannot be copied'); e.wait(700)
    e.cmd('unplug'); e.wait(3000); close_boxes(e); go_home(e); e.cmd('plug audio'); e.wait(1000)
    def stroke():
        """how far the arrow goes with one and the same stroke, over TI-OS"""
        go_home(e); e.move_to(160, 120, tol=6); e.wait(400); a = e.tip(); e.stroke(300, 150, ms=300, delay=e.to_tick()); e.wait(300); b = e.tip(); return b[0] - a[0], b[1] - a[1]
    def play(want):
        open_ntune(e, s=s); e.wait(600)
        for _ in range(3):
            if s.byte('state') == want: break
            e.key('5'); e.wait(2500)
        leave(e, s); return s.byte('state') == want
    def heard(ms): a = e.audio(); e.wait(ms); b = e.audio(); return b['packets'] - a['packets']
    def open_file(k):
        """the folder AAA is the first one; Right opens it, or goes to its first file if it is open"""
        go_home(e); e.key('2'); e.wait(2500)
        for _ in range(20):
            if row_now(e): break
            e.wait(500)
        [(e.key('up'), e.wait(120)) for _ in range(24)]; e.key('down'); e.wait(700); y = row_now(e); e.key('right'); e.wait(1500); r = row_now(e)
        for _ in range(k + (r is None or y is None or r[0] == y[0])): e.key('down'); e.wait(300)
        e.key('enter')
    t.ok(play(PLAYING), 'it does not play'); far = stroke(); free = None
    jobs = [(k, PLAYING) for k in range(len(GAMES))] + [(k, PAUSED) for k in (0, 5, 9, 10, 11)]
    for k, was in jobs:
        g, what = GAMES[k]; where = f'{what}, nTune {"plays" if was == PLAYING else "is paused"}'; e.cmd(f'echo # {where}')
        if not t.ok(play(was), f'before {where}: state {s.byte("state")}', True): break
        open_file(k); e.wait(1200); im = e.image()
        for _ in range(12):                                     # Ndless reads it from the storage
            im = e.image()
            if not is_home(im) and (selected_row(im) is None or g == 'g8' and e.peek(0x113c66d0)): break
            e.wait(250)
        else: t.ok(False, f'{where}: it does not start', True); continue
        e.wait(1500)
        if g[0] == 'u': c = e.image().getpixel((100, 100)); sound = c[1] > 200 and c[0] < 80; t.ok(sound == (was == PAUSED or g == 'u3'), f'{where}: the game has {"" if sound else "no "}sound', True)
        if g == 'g9': e.stroke(300, 200, ms=600)               # with a finger on it
        if g == 'g8': e.key('enter'); e.wait(1000)
        else:
            for _ in range(80):                                 # until it has ended
                e.wait(100); im = e.image()
                if selected_row(im): break
            else: t.ok(False, f'{where}: it does not end', True)
        t1 = e.now(); a = e.audio()['packets']
        if was == PLAYING:
            for _ in range(60):
                if e.audio()['packets'] > a: break
                e.wait(50)
            silent.append(round(e.now() - t1)); e.wait(500); h = heard(2000); t.ok(s.byte('state') == PLAYING and h >= 1990, f'{where}: afterwards state {s.byte("state")}, {h} packets in 2 s', True)
        else: t.ok(s.byte('state') == PAUSED, f'{where}: afterwards state {s.byte("state")}')
        m = s.get('ms_now'); n = e.now(); e.wait(3000); m = s.get('ms_now') - m; n = e.now() - n; t.ok(abs(m - n) < 200, f"{where}: {n:.0f} ms are {m} by nTune's clock")
        go_home(e); to_corner(e); how, x = rest(e, s); t.ok(how == 'ok', f'{where}: no panel, {x}', True); e.key('esc'); e.wait(700); d = stroke(); t.ok(d == far, f'{where}: the arrow goes {d}, before {far}')
        bad, _ = e.heap(); t.ok(not bad and not e.notes, f'{where}: {bad or e.notes[:1]}')
        if e.notes: break
        if was == PAUSED: t.ok(play(PLAYING) and heard(1000) >= 990, f'{where}: it does not play any more', True)
        elif free is None or g == 'u2': free = e.free_blocks()[0]                         # (that one has kept some itself)
        else: t.ok(e.free_blocks()[0] > free - 400000, f'{where}: {free - e.free_blocks()[0]} bytes of memory are gone')
    play(PAUSED); e.cmd('plug none'); e.wait(3500); e.cmd('portoff'); e.wait(500); t.ok('Music' in e.cmd('ls /'), 'a computer does not find the calculator')
    if t.start != 'music': m = Mtp(e); t.ok(m.open() and m.upload(m.ls(m.ls()['documents'][0])['Music'][0], 'x.tns', bytes(5000)) == 0x2001, 'nDrive does not answer')
t.done(f'the music is back {min(silent, default=0)} to {max(silent, default=0)} ms after the end of a program')
