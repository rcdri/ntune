#!/usr/bin/env python3
"""The calculator is switched off and starts again, with nTune (nTheme and nDrive) in /ndless/startup: Ndless is
installed again and starts them, quickly and silently. The list of songs, the queue and the place in the song are back.
Songs that a computer has copied, deleted or moved before that are noticed as soon as it matters."""
from common import *
t = Test(__doc__, start='used'); itself = t.start == 'dark'       # (its persistent loader does that)
flash = os.path.join(WORK, f'{t.tag}.img'); took = []
def started(before=lambda e: None): e, s, n = t.cold_start(flash, before); took.append(n); return e, s
def over(e):
    for n in e.notes[:5]: t.ok(False, n)
    e.quit()
tracks = lambda s: s.get('lib', 4)
with t.emu() as (e, s):
    open_ntune(e, s=s); e.wait(2500); e.key('9'); e.wait(4000); e.key('5'); e.wait(1000); was = s.get('heard_uid'), s.get('heard_pos'), s.get('heard_dur'); n0 = tracks(s); t.ok(s.byte('state') == PAUSED, 'not paused')
    leave(e, s); e.cmd('plug none'); e.wait(4000); e.cmd('portoff')
    if itself: e.put(os.path.join(KIT, INSTALLER[0]), '/ndless/' + INSTALLER[0]); e.wait(1500)
    e.cmd(f'saveflash {flash}')
e, s = started(); quick = took[-1]                              # nothing has changed
t.ok(tracks(s) == n0 and s.byte('state') == PAUSED and not s.byte('ui_active'), f'{tracks(s)} songs, state {s.get("state")}', True)
t.ok(s.get('heard_dur') == was[2] and abs(s.get('heard_pos') - was[1]) < 1500, f'another place: {s.get("heard_pos")} of {s.get("heard_dur")}, was {was[1:]}')
e.cmd('plug audio'); e.wait(500); to_corner(e, rest=2600); t.ok(s.byte('hud'), 'no panel in the corner', True); e.key('5'); e.wait(2500); t.ok(s.byte('state') == PLAYING and e.audio()['streaming'], 'it does not play from the corner', True)
e.key('esc'); e.wait(500); t0 = e.now(); open_ntune(e, s=s); e.wait(300); t.ok(s.byte('ui_active') and tracks(s) == n0, 'nTune', True); over(e)
if itself: os.unlink(flash); t.done('Ndless with everything %.1f s after the start' % took[0])
def changed(e): t.ok(e.put(os.path.join(MUSIC, 'b1.ogg'), '/Folder2/new.ogg.tns'), 'copying'); e.wait(800); e.cmd('rm /Music/LowTide/a2.flac.tns'); e.wait(800)
def looked(e, s, path):
    """nTune has gone through the folders again: PATH is in its list"""
    for _ in range(40):
        e.wait(500)
        if s.byte('state') != STOPPED and re.search(r'1[0-3][0-9a-f]{6}', e.cmd(f'find {path}')): return True
    return False
e, s = started(changed); t.ok(tracks(s) == n0, f'{tracks(s)} songs at the start'); open_ntune(e, s=s)                # one more, one less
t.ok(looked(e, s, 'Folder2/new.ogg.tns') and tracks(s) == n0 and s.byte('ui_active'), f'{tracks(s)} songs after a look at the folders', True); over(e)
def moved(e): e.cmd('rm /Music/NightBus/b1.ogg.tns', 'rm /Music/NightBus/b2.mp3.tns'); e.wait(800); t.ok(all([e.put(os.path.join(MUSIC, f), f'/Folder1/{f}.tns') and [e.wait(800)] for f in ('b1.ogg', 'b2.mp3')]), 'copying')
e, s = started(moved); e.cmd('plug audio'); e.wait(300); open_ntune(e, s=s); e.wait(3000); t.ok(tracks(s) == n0, 'songs')
for _ in range(2): e.key('9'); e.wait(1500)                     # the free space is as before: only a song that is not there tells
if s.byte('state') == PLAYING: leave(e, s); to_corner(e, rest=2600); e.key('5'); e.wait(500); e.key('esc'); e.wait(500); open_ntune(e, s=s)
t.ok(looked(e, s, 'Folder1/b1.ogg.tns') and tracks(s) == n0, f'the moved songs are not in the list: {tracks(s)} songs', True)
while s.get('tab') != 0: e.key('tab'); e.wait(300)              # Library, the first song: one of them
e.key('enter'); e.wait(3500); t.ok(s.byte('state') == PLAYING and s.get('heard_dur') == 60000 and e.audio()['streaming'], f'a moved song does not play: state {s.get("state")}', True); over(e)
os.unlink(flash); os.unlink(flash + '.snap')
t.done('Ndless with everything took %s s' % ', '.join('%.1f' % x for x in took))
