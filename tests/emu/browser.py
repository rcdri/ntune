#!/usr/bin/env python3
"""The user puts his songs in order in TI-OS's own file browser while nTune plays them: folders are renamed, moved into others and deleted, also the one that the
song is playing from. The music goes on (TI-OS leaves a file alone that is open); skipping in the panel finds the songs where they are now, leaves out those that
are gone, and nTune's list of songs is right the next time it opens."""
from common import *
t = Test(__doc__, mhz=Real(), n=6); R = t.R; did = {}; pics = 0
SONGS = re.compile(r'\.(mp3|flac|ogg|opus|wav|m4a|aac)(\.tns)?$', re.I)
with t.emu() as (e, s):
    def files(at='/'):                                          # {folder: its songs}, as a computer sees them. '/' is My Documents there
        out = {}; r = e.cmd(f'ls "{at}"'); here = re.findall(r'^  (.+?)(/?) (\d+)$', r, re.M); out[at] = sorted(n for n, d, _ in here if not d and SONGS.search(n))
        for n, d, _ in here:
            if d and n not in ('ntune', 'ndless', 'MyLib', 'MyWidgets', 'PyLib'): out.update(files(at.rstrip('/') + '/' + n))
        return out
    def look():
        e.cmd('plug none'); e.wait(1500); e.cmd('portoff'); e.wait(300); e.cmd('ls /'); f = files(); e.cmd('unplug'); e.wait(2000); close_boxes(e); return {k: v for k, v in f.items() if v}
    def to_folder(k):                                           # opens Music and goes to the K-th of what is in it
        leave(e, s); e.key('2'); e.wait(2500); e.key('m'); e.wait(500)
        for _ in range(4): e.key('left'); e.wait(400)           # everything closed
        e.key('right'); e.wait(900); e.key('m'); e.wait(500); e.key('right'); e.wait(900)
        for _ in range(k): e.key('down'); e.wait(300)            # the first one is selected when Music opens
    def music(where, ms=3000):
        a = e.audio(); e.wait(ms); b = e.audio(); t.ok(b['packets'] - a['packets'] > ms * 0.9, f'{where}: no music, state {s.byte("state")}, {b["packets"] - a["packets"]} packets', True)
    def play():
        e.cmd('plug audio'); e.wait(1000)
        if s.byte('state') != PLAYING: open_ntune(e, s=s); e.wait(500); e.key('5'); e.wait(3000); leave(e, s)
    was = look(); play()
    for n in range(t.n):
        folders = sorted(k for k in was if k.startswith('/Music/') and k.count('/') == 2)
        if not folders: break
        k = R.randrange(len(folders)); what = R.choice(['rename', 'rename', 'move', 'delete'] if n else ['rename', 'move']); where = f'round {n}, {what} {folders[k]}'; did[what] = did.get(what, 0) + 1; play(); to_folder(k)
        if what == 'rename': e.key('menu'); e.wait(900); e.key('2'); e.wait(900); [(e.key(c), e.wait(150)) for c in 'new' + 'abcdefgh'[n]]; e.key('enter')
        elif what == 'delete': e.key('del'); e.wait(900); e.key('enter'); e.wait(900); e.key('tab'); e.wait(300); e.key('enter')
        else:                                                   # cut, up to Examples, paste
            e.chord('ctrl', 'menu'); e.wait(900); e.key('3'); e.wait(900)
            for _ in range(k + 2): e.key('up'); e.wait(300)
            e.chord('ctrl', 'menu'); e.wait(900); e.key('5')
        e.wait(2500); music(where); e.shot(os.path.join(WORK, 'pics', f'{t.tag}_{pics}.png')); pics += 1; e.key('esc'); e.wait(400)
        for _ in range(R.randrange(1, 5)):                      # skipping, in the panel
            go_home(e); to_corner(e); how, x = rest(e, s); t.ok(how == 'ok' or x == 'the panel is open', f'{where}: no panel, {x}', True); e.key(R.choice(['9', '9', '7'])); e.wait(R.choice([300, 4000]))
        e.key('esc'); e.wait(600); bad, _ = e.heap(); t.ok(not bad and not e.notes, f'{where}: {bad or e.notes[:1]}', True)
        if e.notes: break
        if s.byte('state') == PLAYING: e.key('on'); e.wait(500); open_ntune(e, s=s); e.wait(500); e.key('5'); e.wait(500); leave(e, s)       # the list is read again only while nothing plays
        now = look(); e.cmd('plug audio'); e.wait(1000); songs = sum(map(len, now.values())); open_ntune(e, s=s); e.wait(4000); t.ok(s.get('lib', 4) == songs, f'{where}: nTune knows {s.get("lib", 4)} songs, there are {songs}: {now}', True); leave(e, s)
        t.ok(now != was, f'{where}: nothing has changed, {now}') if what == 'rename' else None; was = now
        if not songs: break
t.done(', '.join(f'{v} {k}' for k, v in sorted(did.items())))
