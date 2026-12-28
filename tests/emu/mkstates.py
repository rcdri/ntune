#!/usr/bin/env python3
"""The states the tests start from, as snapshots in $NTUNE_WORK:
  base        the kit's calculator with some music on it
  nd          and nDrive resident (it starts from /ndless/startup, so usually first)
  play_music  nTune resident and playing, alone
  play_nd     the same, started after nDrive
  play_ntnd   the same, started before nDrive
  play_used   a calculator in daily use: started cold, 200 documents, 85 of its 92 MB taken; nTheme (if there is one), nDrive and
              nTune are started by Ndless itself, from /ndless/startup
  play_dark   the same with all that nTheme can do (dark mode, orange, a wallpaper, glass, a title) and with Ndless's persistent loader:
              the calculator has been restarted, and Ndless has installed itself
  light_...   the same five with a WAV file on repeat, which takes the emulator a third of the time (made with them)
run_all.py makes those that it needs. By hand, after every build: mkstates.py [state...]; with NTUNE_PAD=synaptics for a calculator with the older touchpad."""
from common import *
import subprocess
SONGS = (('a1.mp3', 'LowTide/'), ('a2.flac', 'LowTide/'), ('a3.opus', 'LowTide/'), ('b1.ogg', 'NightBus/'), ('b2.mp3', 'NightBus/'), ('exact.wav', ''))
KITSNAP = os.path.join(KIT, 'calc', 'ndless_inst.snap'); PERSISTENT = 'persistent_6.2.0-6.4.0.tns'
def calculator():
    if PAD != 'synaptics': return KITSNAP
    from newcalc import new_calculator
    made('calc', lambda: print('new calculator:', new_calculator(state_file('calc'), True) or 'ok', flush=True)); return state_file('calc')

def make_base():
    with Emu(calculator(), cwd=KIT, log=os.path.join(WORK, 'logs', 'mk_base.log')) as e:
        e.wait(1500); e.cmd('mkdir /Music', 'mkdir /Music/LowTide', 'mkdir /Music/NightBus', 'mkdir /ntune')
        ok = all([e.put(os.path.join(MUSIC, f), f'/Music/{d}{f}.tns') and [e.wait(600)] for f, d in SONGS])
        e.cmd(*[f'rm /ndless/{f}' for f in INSTALLER])         # with these a stress test would sooner or later uninstall Ndless, which restarts the calculator
        e.key('esc'); e.wait(500); e.cmd('unplug'); e.wait(4000)
        return ok and e.snap(state_file('base')) and not e.notes

def add_ndrive(e):
    ok = e.put(NDRIVE, '/ndless/ndrive.tns'); e.wait(1500); e.cmd('unplug'); e.wait(3000)
    e.key('enter'); e.wait(9000); e.key('enter'); e.wait(2000); e.key('on'); e.wait(2000)
    return ok
def make_nd():
    with start('base', log='mk_nd') as e:
        e.wait(1000); ok = add_ndrive(e) and e.snap(state_file('nd')) and not e.notes
        with open(state_file('nd') + '.build', 'w') as f: f.write(build_id())
        return ok

def make_filled():
    R = random.Random(5); f = os.path.join(WORK, 'filler' + PAD)
    with Emu(None, cwd=KIT, args=['--synaptics'] if PAD == 'synaptics' else [], log=os.path.join(WORK, 'logs', 'mk_filled.log')) as e:
        e.wait(20000); [(e.key('enter'), e.wait(3000)) for _ in range(3)]
        e.cmd('mkdir /ndless', 'mkdir /ndless/startup', 'mkdir /Music', 'mkdir /Music/LowTide', 'mkdir /Music/NightBus', 'mkdir /ntune')
        ok = all([e.put(os.path.join(MUSIC, g), f'/Music/{d}{g}.tns') and [e.wait(300)] for g, d in SONGS])
        for k in range(8):
            e.cmd(f'mkdir /Folder{k}')
            for j in range(25):
                with open(f, 'wb') as g: g.write(R.randbytes(R.choice([700, 3000, 9000, 30000, 120000]) if j else 6300000))
                ok = e.put(f, f'/Folder{k}/doc{j}.tns') and ok; e.wait(60)
        os.unlink(f); return ok and e.snap(state_file('filled')) and not e.notes

def start_used(e, dark=False):
    if dark:
        from PIL import Image
        w, c = os.path.join(WORK, 'wall.png'), os.path.join(WORK, 'theme.cfg'); Image.merge('RGB', [Image.linear_gradient('L').rotate(a).resize((480, 320)) for a in (0, 90, 180)]).save(w)
        with open(c, 'w') as f: f.write('theme=dark\naccent=orange\nwallpaper=on\nwallpaper_file=wall.png.tns\nwallpaper_scale=fill\nglass=on\ntitle=nTune test\n')
        e.cmd('mkdir /ndless/wallpapers'); e.put(w, '/ndless/wallpapers/wall.png.tns'); e.wait(800); e.put(c, '/ndless/theme.cfg.tns'); e.wait(800)
    ok = all([e.put(f, to) and [e.wait(800)] for f, to in ((NTHEME, '/ndless/startup/nTheme.tns'), (NDRIVE, '/ndless/startup/ndrive.tns'), (TNS, '/ndless/startup/ntune.tns'), (TNS, '/ntune/ntune.tns')) if f])
    for f, to in zip(INSTALLER if not dark else (INSTALLER[0], PERSISTENT), (INSTALLER[0], INSTALLER[1] if not dark else 'persistent.tns')): ok = e.put(os.path.join(KIT, f), '/ndless/' + to) and ok; e.wait(2500)
    if dark: e.key('enter'); e.wait(30000); f = state_file('dark') + '.img'; e.cmd('unplug'); e.wait(3000); return ok and 'ok' in e.cmd(f'saveflash {f}')
    ok = open_installer(e) and ok; e.key('enter'); e.wait(22000); e.cmd(*[f'rm /ndless/{f}' for f in INSTALLER], 'unplug'); e.wait(3000); e.key('esc'); e.wait(1000); e.key('on'); e.wait(1500); return ok and is_home(e.image())

def need(name):
    """what several states start from is made once, by one process at a time"""
    with open(os.path.join(WORK, 'music.lock'), 'w') as f:
        fcntl.flock(f, fcntl.LOCK_EX)
        if not os.path.exists(os.path.join(MUSIC, 'long.mp3')): subprocess.run([sys.executable, os.path.join(HERE, 'mkmusic.py'), MUSIC], check=True)
    if name == 'nd': need('base')
    made(name, lambda: {'base': make_base, 'nd': make_nd, 'filled': make_filled}[name]() or sys.exit(name + ' FAILED'))

def make_dark():
    """Ndless with its persistent loader, then a restart: it installs itself and starts everything"""
    f = state_file('dark') + '.img'                             # (it stays: the snapshots from here on hold only what has changed since)
    with start('filled', log='mk_dark') as e: e.wait(1000); ok = start_used(e, True) and not e.notes
    with Emu(None, cwd=KIT, args=['--flash', f] + (['--synaptics'] if PAD == 'synaptics' else []), log=os.path.join(WORK, 'logs', 'mk_dark2.log')) as e:
        ok = wait_installed(e) and ok; e.cmd(f'rm /ndless/{INSTALLER[0]}', 'unplug'); e.wait(3000); e.key('esc'); e.wait(1000); e.key('on'); e.wait(2000); return ok and is_home(e.image()) and e.snap(state_file('dark')) and not e.notes

def make_play(which):
    used = which in ('used', 'dark')
    need('nd' if which == 'nd' else 'filled' if used else 'base')
    if which == 'dark' and not make_dark(): return False
    with start({'nd': 'nd', 'dark': 'dark'}.get(which, 'filled' if used else 'base'), 396 if used else 150, 'mk_play_' + which) as e:
        e.wait(1000)
        if used: ok = (which == 'dark' or start_used(e)) and open_ntune(e); e.wait(3000)
        else: ok = install(e); e.key('enter'); e.wait(9000)
        if which == 'ntnd':
            leave(e); ok = add_ndrive(e) and open_ntune(e) and ok; e.wait(3000)
        s = ntune_syms(e)
        e.cmd('plug audio'); e.wait(500); e.key('enter'); e.wait(4000); leave(e)
        ok = ok and s.byte('state') == PLAYING and e.audio()['gaps'] == 0
        for x in ('play_', 'light_'):
            with open(state_file(x + which) + '.build', 'w') as f: f.write(build_id())
        ok = ok and e.snap(state_file('play_' + which))
        open_ntune(e, s=s); e.wait(1500)                        # and with the WAV file, again and again
        for _ in range(6):
            if e.mem(s.addr('fmt_line'), 3) == b'WAV': break
            e.key('9'); e.wait(2500)
        for _ in range(3):
            if s.byte('pcfg', REPEAT) == 2: break
            e.key('r'); e.wait(400)
        leave(e, s); e.wait(3000)
        return ok and e.mem(s.addr('fmt_line'), 3) == b'WAV' and s.byte('pcfg', REPEAT) == 2 and s.byte('state') == PLAYING and e.audio()['gaps'] == 0 and e.snap(state_file('light_' + which)) and not e.notes

if __name__ == '__main__':
    want = sys.argv[1:] or (['base', 'nd', 'play_music'] + (['play_nd', 'play_ntnd', 'play_used'] if NDRIVE else []) + (['play_dark'] if NDRIVE and NTHEME else []))
    if not set(want) <= {'base', 'nd', 'play_music', 'play_nd', 'play_ntnd', 'play_used', 'play_dark'}: sys.exit(__doc__)
    for w in want:
        if w in ('base', 'nd'): need(w); ok = True
        else: ok = make_play(w[5:])
        print(w, 'ok' if ok else 'FAILED', flush=True)
        if not ok: sys.exit(1)
