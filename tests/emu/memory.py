#!/usr/bin/env python3
"""A game or a large document has nearly all of TI-OS's memory: less and less is left, at last nothing (Emu.take). The music goes on, or nTune is paused
at the next song, which Play then starts; the panel and nTune's screens open; the library and the queue are still there, also when a computer
has copied new music just then; what it copies arrives whole. With the memory back everything is as before, and none of it has got lost.
(TI-OS says "Low Memory" when it has less than 1 MB. Its own apps are left alone: the Scratchpad restarts the calculator when it finds less than
200 KB, and with nothing at all TI-OS crashes in its own boxes.)"""
from common import *
LEVELS = 3000000, 1200000, 700000, 400000, 200000, 90000, 20000, 0
t = Test(__doc__, mhz=Real(), n=len(LEVELS)); R = t.R; did = {}; frees = []
def count(k): did[k] = did.get(k, 0) + 1
with t.emu('play_' + t.start) as (e, s):
    n0 = s.get('lib', 4); new = 0; song = open(os.path.join(MUSIC, 'b2.mp3'), 'rb').read()
    queue = lambda: s.get('qn')
    def goes_on(where):
        """playing, or paused at a song that is in the queue"""
        st = s.byte('state'); t.ok(st in (PLAYING, PAUSED) and s.get('heard_uid') and queue() >= q0, f'{where}: state {st}, song {s.get("heard_uid")}, {queue()} of {q0} songs in the queue', True); count({PLAYING: 'played on', PAUSED: 'paused'}.get(st, st)); return st
    def boxes(): did['boxes'] = did.get('boxes', 0) + close_boxes(e)        # TI-OS's warning, and the news of what the computer has copied
    def next_song(where):
        """the last seconds of a song: nTune's task opens the next one, behind TI-OS"""
        if s.byte('state') != PLAYING: return
        uid = s.get('heard_uid')
        for _ in range(60):
            e.wait(500)
            if s.get('heard_uid') != uid or s.byte('state') != PLAYING: break
        else: t.ok(False, f'{where}: the song does not end, {s.get("heard_pos")} of {s.get("heard_dur")} ms')
        e.wait(1500); goes_on(f'{where}: the next song')
    def corner(where):
        to_corner(e); how, what = rest(e, s); t.ok(how == 'ok', f'{where}: no panel, {what}', True)
        for _ in range(R.randint(0, 2)): e.key(R.choice(['6', '4', '5', '5', 'right', 'enter'])); e.wait(R.choice([200, 1500]))
        e.key('esc'); e.wait(600); count('panel')
    def screens(where):
        t.ok(open_ntune(e, s=s), f'{where}: nTune does not open', True); e.wait(1500)
        for _ in range(R.randint(3, 7)): e.key(harmless(s, R.choice(['tab', 'tab', 'down', 'enter', '9', '7', '6', 'esc', 'menu']))); e.wait(R.choice([100, 400, 1500]))
        leave(e, s); count('screens'); t.ok(s.get('lib', 4) in (n0 + new, n0), f'{where}: {s.get("lib", 4)} songs in the library instead of {n0 + new}', True)
    def computer(where):
        """copies a new song"""
        global new
        e.cmd('plug none'); e.wait(1500); e.cmd('portoff', 'ls /'); m = Mtp(e)
        if not t.ok(m.open(), f'{where}: nDrive does not answer', True): return
        mus = m.ls(m.ls()['documents'][0])['Music'][0]; f = f'low{new}.mp3'; r = m.upload(mus, f, song); L = m.ls(mus) or {}
        if t.ok(r == 0x2001 and f in L and m.download(L[f][0]) == song, f'{where}: the copy has not arrived whole ({r:x})', True): new += 1
        e.cmd('msc unplug', 'msc off'); e.wait(300); e.cmd('unplug'); e.wait(2500); count('copied')
    q0 = queue(); t.ok(open_ntune(e, s=s), 'nTune does not open'); e.wait(500)
    while s.byte('pcfg', REPEAT) != 1: e.key('r'); e.wait(400)          # all songs, again and again
    for k in range(t.n):
        level = LEVELS[k % len(LEVELS)]; where = f'{level} bytes left'
        if not s.byte('ui_active'): open_ntune(e, s=s); e.wait(500)
        for _ in range(12):                                     # to the last seconds of a song
            if s.get('heard_dur') - s.get('heard_pos') < 18000: break
            e.key('6'); e.wait(700)
        leave(e, s); e.take(level); e.cmd(f'echo # {where}'); e.wait(1500); boxes(); next_song(where)
        for f in R.sample([corner, screens] + ([computer] if t.start != 'music' else []), 2) if level else [corner]:
            boxes(); f(where); boxes(); go_home(e); t.ok(not e.notes, f'{where}: {f.__name__}'); goes_on(f'{where}: {f.__name__}')
            if e.notes: break
        if e.notes: break
        e.give(); e.cmd('echo # memory again', 'plug audio'); e.wait(1000); boxes(); t.ok(open_ntune(e, s=s), f'after {where}: nTune does not open', True); e.wait(5000); t.ok(s.get('lib', 4) == n0 + new or s.byte('state') == PLAYING, f'after {where}: {s.get("lib", 4)} songs instead of {n0 + new}', True)
        if s.byte('state') != PLAYING: e.key('5'); e.wait(3000)
        a = e.audio(); e.wait(2000); b = e.audio(); t.ok(s.byte('state') == PLAYING and b['packets'] - a['packets'] >= 1990 and b['gaps'] == a['gaps'], f'after {where}: no music (state {s.byte("state")}, {b["packets"] - a["packets"]} packets in 2 s)', True)
        bad, _ = e.heap(); t.ok(not bad, f'after {where}: {bad}'); frees.append(e.free_blocks()[0])
        if e.notes: break
    t.ok(frees[-1] > frees[0] - 600000, f'memory has got lost: {frees}')
    leave(e, s); corner('at the end')
t.done(', '.join(f'{v} {k}' for k, v in sorted(did.items(), key=str)) + f'; free at the end of each round: {[f // 1000 for f in frees]} KB')
