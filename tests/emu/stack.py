#!/usr/bin/env python3
"""Stacks in the worst cases. The display timer's callbacks (nTune's and nDrive's) run on
TI-OS's system timer stack, 1 KB in all: how much is left while it draws the corner's
ring, opens the panel, keeps the music going in place of nTune's stuck tasks, and when
the earphones come out right then? And every task's own stack."""
from common import *
t = Test(__doc__); LO, HI, TOP, PAT = 0xa40021fc, 0xa40025f0, 0xa40024c0, 0xa5a5a5a5; worst = 9999
def paint(): e.cmd(*[f'poke {a:x} {PAT:x}' for a in range(LO, TOP, 4)])
def check(what):
    global worst
    w = struct.unpack('<%dI' % ((HI - LO) // 4), e.mem(LO, HI - LO)); n = next(i for i, v in enumerate(w) if v != PAT) * 4
    worst = min(worst, n); t.ok(n >= 400, f'{what}: only {n} bytes of {HI - LO} left on the timer stack'); paint()
with t.emu() as (e, s):
    go_home(e); paint(); e.wait(3000); check('playing')
    to_corner(e, rest=1200); check('the ring'); e.wait(2000); e.key('esc'); e.wait(800)
    k = s.addr('idle_hook'); f = e.peek(k); e.poke(k, 0)                # nTune's task no longer looks at the corner
    for _ in range(2): e.finger([(0, 700, 1300), (200, 1700, 500)])
    e.wait(300); paint(); to_corner(e, rest=2600); t.ok(s.byte('hud'), 'the display timer does not open the panel'); check('the timer opens the panel'); e.key('esc'); e.wait(800); e.poke(k, f)
    h = s.addr('hold'); b = 1 << (8 * (h & 3)); e.poke(h & ~3, e.peek(h & ~3) + b)     # nTune's task no longer feeds the earphones
    r = s.get('rescues'); e.wait(1500); t.ok(s.get('rescues') > r + 10 and e.audio()['gaps'] == 0, 'the second task does not keep the music going'); check('the second task feeds the earphones')
    F = s.addr('feeder'); at = [F + 4 * k for k, w in enumerate(e.peek(F, 40)) if w == 0xe3a00004]; t.ok(len(at) == 1, 'feeder() looks different: ostask_sleep(4)?')
    def naps(w): e.poke(at[0], w); e.cmd(f'tp {F:x} feeder', f'tpoff {F:x}')                # (so that the emulator reads the code anew)
    naps(0xe3a00eff); e.wait(200)                               # nor does the second one: it sleeps for 40 s at a time
    r = s.get('rescues'); e.wait(1500); t.ok(5 < s.get('rescues') - r < 20 and e.audio()['gaps'] == 0, 'the timer does not keep the music going'); check('the timer feeds the earphones')
    e.cmd('plug none'); lost = False
    for _ in range(10): e.wait(50); lost |= bool(s.byte('lost_flag')) or s.byte('state') != PLAYING             # noticed at once; the port may be back with TI-OS after 0.4 s
    t.ok(lost, 'the timer does not notice that they are out'); check('earphones out right then')
    naps(0xe3a00004); e.poke(h & ~3, e.peek(h & ~3) - b); e.wait(1500); check('the port is given back'); t.ok(not s.byte('output_open') and 'LOST:' in ntune_log(e, s), 'the port is not given back, or the log does not tell')
    if t.start != 'music':
        e.cmd('portoff', 'ls /'); m = Mtp(e); t.ok(m.open() and m.ls(), 'nDrive does not answer'); d = os.urandom(300000)
        m.upload(ALL, 'stack.bin.tns', d); g = (m.ls() or {}).get('stack.bin.tns'); t.ok(g and m.download(g[0]) == d, 'a file comes back different'); check('a computer copies files'); e.cmd('msc unplug', 'msc off')
    for name, (state, free, calls) in e.tasks().items(): t.ok(free >= 400, f'task {name}: {free} bytes of stack left')
t.done(f'at least {worst} of {HI - LO} bytes left on the timer stack')
