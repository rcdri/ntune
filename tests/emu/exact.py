#!/usr/bin/env python3
"""Bit-exact: a WAV file in which every sample can be told from every other plays for 85 s
while TI-OS and nTune are used; the earphones must get every sample, unchanged but for the
volume, once and in order."""
from common import *
import numpy as np
t = Test(__doc__, mhz=150); f = os.path.join(WORK, 'logs', t.tag + '.pcm')
def compare(gain, total=44100 * 90):
    """exact.wav: left = (i * 73) % 60000 - 30000, right = (i // 64) % 60000 - 30000"""
    d = np.fromfile(f, '<i2').reshape(-1, 2).astype(np.int64); i = np.arange(total, dtype=np.int64)
    L, R = (((i * 73) % 60000 - 30000) * gain) >> 15, (((i // 64) % 60000 - 30000) * gain) >> 15
    first = [k for k in np.nonzero(L[:total - 64] == d[0, 0])[0] if np.array_equal(L[k:k + 64], d[:64, 0]) and np.array_equal(R[k:k + 64], d[:64, 1])]
    if not first: return 0, None
    n = min(len(d), total - first[0]); return n, int(np.count_nonzero((d[:n, 0] != L[first[0]:first[0] + n]) | (d[:n, 1] != R[first[0]:first[0] + n])))
with t.emu() as (e, s):
    open_ntune(e, s=s); e.wait(2000)
    for _ in range(6):
        if e.mem(s.addr('fmt_line'), 3) == b'WAV': break
        u = s.get('heard_uid'); e.key('9')
        for _ in range(100):                            # TI-OS can take more than a second to find a file
            if s.get('heard_uid') != u: break
            e.wait(50)
        e.wait(300)
    e.wait(1500); t.ok(e.mem(s.addr('fmt_line'), 3) == b'WAV', 'exact.wav not found'); e.cmd(f'audio file {f}'); t0 = e.now()
    e.key('tab'); e.key('down'); e.key('down'); e.wait(500); e.key('doc'); e.wait(500); leave(e, s)
    while e.now() - t0 < 60000:
        w = t.R.choice(['corner', 'app', 'files', 'open', 'move'])
        if w == 'corner': to_corner(e, rest=2600); e.wait(500); e.key('esc'); e.wait(500)
        elif w == 'app': e.key('a'); e.wait(1500); e.key('5'); e.key('plus'); e.key('6'); e.key('enter'); e.wait(500); go_home(e)
        elif w == 'files': e.key('2'); e.wait(2500); e.key('down'); go_home(e)
        elif w == 'open': open_ntune(e, s=s); e.wait(1500); leave(e, s)
        else: e.move_to(t.R.randint(20, 300), t.R.randint(20, 220))
    while e.now() - t0 < 80000: e.wait(1000)
    e.cmd('audio close'); t.ok(e.audio()['gaps'] == 0, f'{e.audio()["gaps"]} gaps')
    n, wrong = compare(s.int('gain_q15')); t.ok(n > 44100 * 75, f'only {n} samples recognized'); t.ok(wrong == 0, f'{wrong} of {n} samples are wrong')
os.unlink(f)
t.done(f'{n} samples')
