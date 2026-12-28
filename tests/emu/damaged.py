#!/usr/bin/env python3
"""nTune's own files have come to harm: cut off (a reset while they were written), changed by somebody on a computer, or full of something else. nTune must
start all the same, show its screens, find the songs and play them; and what it writes next is sound again."""
from common import *
t = Test(__doc__, mhz=Real(), n=24, song='light'); R = t.R; done = {}
if t.start not in ('music', 'nd'): sys.exit('only with --start music or nd: nTune is started by hand')
KEYS = 'output volume shuffle repeat buffer match_rate release_s accent art corner_ms theme'.split(); NUMBERS = ['-1', '-2147483648', '2147483647', '99999999999999', '0', '1', '3', '299', '100', '', 'abc', '-7', '%s%n', '5000']
def cut(b): return b[:R.randint(0, len(b))]
def flipped(b):
    b = bytearray(b)
    for _ in range(R.randint(1, 12)): b[R.randrange(len(b))] = R.choice([0, 9, 10, 13, 45, 255, R.randrange(256)])
    return bytes(b)
def junk(b): return R.randbytes(R.choice([0, 1, 100, 5000, 60000]))
def settings(b): return b''.join(f'{k}={R.choice(NUMBERS)}\n'.encode() for k in R.sample(KEYS, R.randint(3, len(KEYS))) if k != 'output')
def state(b):
    q = [l for l in b.split(b'\n') if l.startswith(b'q=')] or [b'q=/documents/Music/exact.wav.tns']
    return b'cur=%s\npos=%s\n' % (R.choice(NUMBERS).encode(), R.choice(NUMBERS).encode()) + b'\n'.join(R.choice([q, q * 500, [b'q=' + bytes(1000)] + q, [b'q=/documents/gone.mp3'] * 30 + q, []])) + R.choice([b'\n', b''])
def library(b):
    lines = b.split(b'\n'); out = [lines[0]]
    for l in lines[1:]:
        f = l.split(b'\t')
        if len(f) > 5 and R.random() < 0.7: f[R.choice([1, 1, 1, 2, 3, 4, 5, 6])] = R.choice(NUMBERS).encode()
        if len(f) > 9 and R.random() < 0.3: f[R.choice([6, 7, 8, 9])] = b'x' * R.choice([95, 96, 200, 1100])
        if R.random() < 0.9: out.append(b'\t'.join(f[:R.choice([99, 99, 99, 4])]))
    return b'\n'.join(out)
def put(e, name, data):
    f = os.path.join(WORK, t.tag + '.own')
    with open(f, 'wb') as g: g.write(data)
    r = e.put(f, f'/ntune/{name}.tns'); os.unlink(f); return r
with t.emu() as (e, s):                                         # what it writes itself
    e.cmd('plug none'); e.wait(2500); open_ntune(e, s=s); e.wait(1500); leave(e, s); e.wait(1500); e.cmd('portoff'); e.wait(300); e.cmd('ls /'); own = {}
    for name in ('settings', 'state', 'library'):
        f = os.path.join(WORK, t.tag + '.own'); t.ok(e.get(f'/ntune/{name}.tns', f), f'there is no {name}'); own[name] = open(f, 'rb').read(); os.unlink(f)
for n in range(t.n):
    how = {name: R.choice([cut, flipped, junk, own_kind, own_kind, own_kind]) for name, own_kind in (('settings', settings), ('state', state), ('library', library))}
    what = f'round {n}, ' + ', '.join(f'{k}: {v.__name__}' for k, v in how.items())
    with t.emu('base' if t.start == 'music' else 'nd', syms=False) as e:
        e.wait(700); t.ok(install(e, unplug=False), 'cannot copy it'); e.key('esc'); e.wait(700)
        for name, f in how.items(): data = f(own[name]); t.ok(put(e, name, data), f'{what}: cannot copy {name}'); done[f.__name__] = done.get(f.__name__, 0) + 1
        e.wait(2500); received(e.image()) and (e.key('esc'), e.wait(700)); e.cmd('unplug'); e.wait(2500); e.key('esc'); e.wait(500)
        t.ok(open_ntune(e), f'{what}: nTune is not there'); e.wait(6000)
        if not t.ok(not e.notes, f'{what}: it does not start', True): continue
        s = t.s = ntune_syms(e); t.ok(s.byte('ui_active') and s.get('lib', 4) >= 6, f'{what}: {s.get("lib", 4)} songs, screen {s.byte("ui_active")}', True)
        for _ in range(30):                                     # all of its screens and settings, but not the silent output
            e.key(harmless(s, R.choice(['doc', 'tab', 'down', 'down', 'up', 'enter', 'esc', 'menu', '9', '6', 'r', 's']))); e.wait(R.choice([60, 250]))
            if e.notes or not s.byte('ui_active'): break
        if not s.byte('ui_active'): open_ntune(e, s=s); e.wait(1000)
        for _ in range(8):                                      # its settings, from top to bottom: each shows what it holds
            if s.get('tab') == 3 and not s.byte('menu'): break
            e.key('doc'); e.wait(300)
        for _ in range(12): e.key('down'); e.wait(120)
        t.ok(not e.notes, f'{what}: its screens', True); leave(e, s); open_ntune(e, s=s); e.wait(1200); e.cmd('plug audio'); e.wait(700); e.key('5'); e.wait(1500)
        for _ in range(12):                                     # the queue may be empty: then the first song in the library
            if s.byte('state') == PLAYING or e.notes: break
            e.key('esc' if s.byte('menu') else 'enter' if s.get('tab') == 0 else 'doc' if s.get('tab') == 3 else 'tab'); e.wait(900)
        a = e.audio(); e.wait(1500); b = e.audio(); t.ok(s.byte('pcfg') or s.byte('state') == PLAYING and b['packets'] - a['packets'] >= 1400, f'{what}: no music, state {s.byte("state")}, {b["packets"] - a["packets"]} packets', True)
        leave(e, s); bad, _ = e.heap(); t.ok(not bad, f'{what}: {bad}')
t.done(', '.join(f'{v} {k}' for k, v in sorted(done.items())))
