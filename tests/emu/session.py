#!/usr/bin/env python3
"""What nTune remembers over a restart of the calculator (queue, song, position, volume),
and the files of nTune 1.x before this version: settings it no longer has, a library
without the new fields."""
from common import *
t = Test(__doc__, start='music'); d = os.path.join(WORK, 'logs'); FILES = ('library.tns', 'settings.tns', 'state.tns')
with t.emu() as (e, s):
    open_ntune(e, s=s); e.wait(1500); e.key('9'); e.wait(800); e.key('s'); e.wait(300)
    for _ in range(3): e.key('6'); e.wait(400)
    for _ in range(4): e.key('minus'); e.wait(150)
    e.wait(1000); e.key('5'); e.wait(500); leave(e, s); e.cmd('plug none', 'portoff'); e.wait(3000)
    for f in FILES: t.ok(e.get('/ntune/' + f, os.path.join(d, 'ses_' + f)), f'{f} was not saved')
text = open(os.path.join(d, 'ses_state.tns')).read(); pos = int(re.search(r'pos=(\d+)', text)[1]); vol = int(re.search(r'volume=(\d+)', open(os.path.join(d, 'ses_settings.tns')).read())[1])
t.ok(30000 < pos < 40000, f'saved position {pos} ms'); t.ok(vol < 60, f'saved volume {vol}')
def restart(files):
    """the calculator as after a restart: these files, nothing resident"""
    e = start('base', t.mhz, t.tag + '_2'); e.wait(1000); e.cmd('mkdir /ntune')
    for f, p in files: e.put(p, '/ntune/' + f); e.wait(1200); e.key('esc'); e.wait(500)
    install(e); e.key('enter'); e.wait(6000); return e, ntune_syms(e)
t.e, s = e, _ = restart([(f, os.path.join(d, 'ses_' + f)) for f in FILES])
t.ok(s.byte('state') == PAUSED and s.get('pcfg', [i for i in range(0, 32, 4) if s.get('pcfg', i) == vol][0] if vol in [s.get('pcfg', i) for i in range(0, 32, 4)] else 0) == vol, f'not paused in the song (state {s.get("state")}) or another volume', True)
e.cmd('plug audio'); e.wait(300); e.key('5'); e.wait(3000); p = s.get('heard_pos'); t.ok(s.byte('state') == PLAYING, 'it does not go on', True); t.ok(pos <= p < pos + 6000 or p < 6000, f'it goes on at {p} ms, not {pos}')
for n in e.notes: t.ok(False, n)
e.quit()
old = os.path.join(d, 'old_settings.tns'); open(old, 'w').write('output=0\nvolume=52\nshuffle=0\nrepeat=0\nbuffer=250\nmatch_rate=1\nrelease_s=600\naccent=0\nart=1\ncorner_ms=2000\npointer_speed=0\npad_us=0\ntheme=tide\n')
junk = os.path.join(d, 'junk.tns'); open(junk, 'wb').write(bytes(t.R.getrandbits(8) for _ in range(5000)))
for what, files in (('settings of an older nTune', [('settings.tns', old)]), ('damaged files', [(f, junk) for f in FILES])):
    t.e, s = e, _ = restart(files); t.ok(s.byte('ui_active') and s.get('lib', 4) == 6, f'{what}: {s.get("lib", 4)} tracks', True)
    e.cmd('plug audio'); e.wait(300); e.key('enter'); e.wait(3000); t.ok(s.byte('state') == PLAYING, f'{what}: it does not play', True)
    for n in e.notes: t.ok(False, n)
    e.quit()
t.done()
