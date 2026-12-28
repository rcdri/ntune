#!/usr/bin/env python3
"""Skipping and seeking on Now Playing through WAV and FLAC files whose covers are files of their
own: song and cover are far apart in the storage, which costs TI-OS 0.13 s for each change
between them, and right after a skip only 0.2 s of music are decoded. No gap may follow."""
from common import *
import numpy as np, subprocess
from PIL import Image
t = Test(__doc__, start='music', n=60)
def make():
    """the base state with other music: noise (the largest FLAC files there are), 1000 x 1000 covers"""
    d = os.path.join(WORK, 'heavy'); os.makedirs(d, exist_ok=True); r = np.random.default_rng(3)
    with start('base', log='mk_heavy') as e:
        e.wait(1000)
        for x in ('LowTide/a1.mp3', 'LowTide/a2.flac', 'LowTide/a3.opus', 'NightBus/b1.ogg', 'NightBus/b2.mp3', 'exact.wav'): e.cmd(f'rm /Music/{x}.tns')
        for k in range(6):
            c, f = f'{d}/c{k}.jpg', f'{d}/h{k}.' + ('wav', 'flac')[k % 2]; e.cmd(f'mkdir /Music/H{k}')
            Image.fromarray(np.uint8(np.clip(r.normal(128, 40, (40, 40, 3)), 0, 255))).resize((1000, 1000), Image.BICUBIC).save(c, quality=92)
            subprocess.run(['ffmpeg', '-v', 'error', '-y', '-f', 'lavfi', '-i', f'anoisesrc=d=14:c=pink:r=44100:a=0.6:seed={k}', '-ac', '2', '-metadata', f'title=Heavy {k}', f], check=True)
            if not (e.put(c, f'/Music/H{k}/cover.jpg.tns') and e.put(f, f'/Music/H{k}/h{k}.{f[-4:].strip(".")}.tns')): raise Exception('copying failed')
        e.wait(1500); e.key('esc'); e.wait(500); e.cmd('unplug'); e.wait(3000); e.snap(state_file('heavy'))
made('heavy', make)
with t.emu('heavy', syms=False) as e:
    install(e); e.key('enter'); e.wait(9000 * 396 / t.mhz); s = ntune_syms(e); e.cmd('plug audio'); e.wait(500); e.key('enter'); e.wait(4000)
    e.key('r'); e.wait(300); g = low = 0
    for n in range(t.n):
        k = t.R.choice('9979664'); e.key(k); w = t.R.choice([400, 900, 2500, 3500]); e.wait(300); low += (s.get('r_wr') - s.get('r_rd')) / 44.1 < 300; e.wait(w); a = e.audio()
        t.ok(a['gaps'] == g, f'{a["gaps"] - g} gaps after key {k}, {a["lost_ms"]} ms lost so far'); g = a['gaps']
    t.ok(s.byte('state') == PLAYING and a['streaming'], 'it stopped playing')
t.done(f'little was decoded {low} times')
