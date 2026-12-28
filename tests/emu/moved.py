#!/usr/bin/env python3
"""A computer moves songs to other folders, or throws them away, while one of them is paused. In the corner panel, and in nTune's own screens, Play goes on with
the song where it is now, from where it was; one that is gone makes room for the next in the queue; with none left there is no music, and nothing else happens."""
from common import *
t = Test(__doc__, mhz=Real(), n=2, song='light'); R = t.R; took = []
def queue(e, s):
    """the songs in the queue, which of them is the current one, and how far it has got"""
    n, uid, tr = s.get('qn'), s.get('heard_uid'), s.get('lib'); q = [e.peek(s.get('q') + 12 * i, 2) for i in range(n)]
    return [e.mem(e.peek(tr + 60 * a), 300).split(b'\0')[0].decode() for a, _ in q], next((i for i, (_, u) in enumerate(q) if u == uid), None), s.get('heard_pos')
with t.emu() as (e, s):
    def computer(what):
        go_home(e); e.cmd('plug none'); e.wait(1500); e.cmd('portoff'); e.wait(300); e.cmd('ls /'); m = Mtp(e)
        t.ok(m.open(), 'nDrive does not answer', True); m.docs = m.ls(m.ls()['documents'][0]); what(m); e.cmd('msc unplug', 'msc off', 'unplug'); e.wait(2500); close_boxes(e)
    def handle(m, path):
        at = m.docs
        for x in path.split('/')[2:-1]: at = m.ls(at[x][0])
        return at[path.split('/')[-1]][0]
    def play(where, panel):
        """Play: in the panel, or in nTune; how long until there is music"""
        e.cmd('plug audio'); e.wait(1000)
        if panel: to_corner(e); how, what = rest(e, s); t.ok(how == 'ok', f'{where}: no panel, {what}', True)
        else: t.ok(open_ntune(e, s=s), f'{where}: nTune does not open', True); e.wait(500)
        a = e.audio()['packets']; t0 = e.now(); e.key('5')
        while e.now() - t0 < 8000 and e.audio()['packets'] - a < 30: e.wait(100)
        if e.now() - t0 < 8000: took.append(e.now() - t0)
        e.wait(2000)
    def quiet(where):
        if s.byte('state') == PLAYING: e.key('5'); e.wait(400)
        leave(e, s); bad, _ = e.heap(); t.ok(not bad and not e.notes, f'{where}: {bad or e.notes[:1]}')
    for n in range(t.n):
        for panel in (True, False):
            how = f'round {n}, {"the panel" if panel else "nTune"}'; open_ntune(e, s=s); e.wait(500); q0, cur, pos = queue(e, s)
            if not n: t.ok(cur is not None and len(q0) > 3, f'{how}: no queue to begin with, {q0} {cur}')
            if cur is None or len(q0) < 3: break
            leave(e, s)
            def move(m):
                to = m.mkdir(m.docs['Music'][0], f'far{n}{int(panel)}')
                for x in {cur, R.randrange(len(q0))}: t.ok((rc := m.move(handle(m, q0[x]), to)) == 0x2001, f'{how}: moving gives {rc:x}')
            computer(move); play(f'{how}, moved', panel); q1, c1, p1 = queue(e, s); names = lambda q: [x.split('/')[-1] for x in q]
            t.ok(names(q1) == names(q0) and c1 == cur, f'{how}: the queue was {names(q0)} at {cur}, now it is {names(q1)} at {c1}', True)
            t.ok(s.byte('state') == PLAYING and pos <= p1 < pos + 6000, f'{how}: the song has moved: state {s.byte("state")}, at {p1} ms, before {pos} ms', True); t.ok('/far' in q1[c1 or 0], f'{how}: it plays {q1[c1 or 0]}'); quiet(f'{how}, moved')
            q0, cur, pos = queue(e, s); computer(lambda m: t.ok(m.delete(handle(m, q0[cur])) == 0x2001, f'{how}: deleting')); play(f'{how}, deleted', panel); q1, c1, p1 = queue(e, s); want = q0[:cur] + q0[cur + 1:]
            t.ok(q1 == want, f'{how}: a song deleted: the queue was {names(q0)}, now it is {names(q1)}', True)
            if cur < len(want): t.ok(s.byte('state') == PLAYING and c1 == cur and p1 < 6000, f'{how}: a song deleted, and not the next one plays: state {s.byte("state")}, {c1}, at {p1} ms', True)
            quiet(f'{how}, deleted')
    q0, cur, pos = queue(e, s)
    def all_of_them(m):
        for x in q0: m.delete(handle(m, x))
    computer(all_of_them); play('all deleted', True); q1, c1, p1 = queue(e, s); t.ok(not q1 and s.byte('state') != PLAYING, f'all of the queue deleted: state {s.byte("state")}, {q1}', True); quiet('all deleted')
    n = s.get('lib', 4); t.ok(open_ntune(e, s=s), 'nTune does not open at the end'); e.wait(1500); t.ok(not e.notes, f'at the end: {e.notes[:1]}'); t.ok(s.get('lib', 4) == n, f'the library had {n} songs after Play, and has {s.get("lib", 4)} now')
t.done(f'music after {min(took):.0f} to {max(took):.0f} ms')
