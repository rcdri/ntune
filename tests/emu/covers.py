#!/usr/bin/env python3
"""Album covers of many sizes and kinds: each shows, how long decoding takes, the music
never stops for it, and TI-OS's file browser underneath does not come through."""
from common import *
import numpy as np, subprocess
from PIL import Image
t = Test(__doc__, start='music')
KINDS = [('b300', 'jpg'), ('b600', 'jpg'), ('b1000', 'jpg'), ('b1400', 'jpg'), ('b3000', 'jpg'), ('p600', 'jpg'), ('p1400', 'jpg'), ('p3000', 'jpg'), ('g800', 'jpg'), ('n600', 'png'), ('n1400', 'png')]
def picture(n, seed):
    r = np.random.default_rng(seed); y, x = np.mgrid[0:n, 0:n] / n; a = np.zeros((n, n, 3))
    for c in range(3):
        for _ in range(5): f = r.uniform(1, 9, 2); a[..., c] += np.sin(6.28 * (f[0] * x + f[1] * y) + r.uniform(0, 6))
    a += r.normal(0, .25, a.shape); return Image.fromarray(np.uint8(np.clip(a * 24 + 128, 0, 255)))
def make():
    """the base state with one short song per cover"""
    d = os.path.join(WORK, 'covers'); os.makedirs(d, exist_ok=True)
    with start('base', log='mk_covers') as e:
        e.wait(1000)
        for f in ('exact.wav',): e.cmd(f'rm /Music/{f}.tns')
        for x in ('LowTide/a1.mp3', 'LowTide/a2.flac', 'LowTide/a3.opus', 'NightBus/b1.ogg', 'NightBus/b2.mp3'): e.cmd(f'rm /Music/{x}.tns')
        for k, (n, ext) in enumerate(KINDS):
            im = picture(int(n[1:]), k); f = os.path.join(d, f'{n}.{ext}')
            if ext == 'png': im.save(f)
            else: (im.convert('L') if n[0] == 'g' else im).save(f, quality=90, progressive=n[0] == 'p')
            m = os.path.join(d, n + '.mp3')
            subprocess.run(['ffmpeg', '-v', 'error', '-y', '-f', 'lavfi', '-i', 'sine=f=440:r=44100:d=30', '-metadata', f'title={k:02d} {n}', '-metadata', f'album=Album {n}',
                            '-metadata', 'artist=Test', '-b:a', '64k', m], check=True)
            e.cmd(f'mkdir /Music/{n}')
            if not (e.put(m, f'/Music/{n}/{n}.mp3.tns') and e.put(f, f'/Music/{n}/cover.{ext}.tns')): raise Exception('copying failed')
        e.wait(1500); e.key('esc'); e.wait(500); e.cmd('unplug'); e.wait(3000); e.snap(state_file('covers'))
made('covers', make)
with t.emu('covers', syms=False) as e:
    install(e); e.key('enter'); e.wait(12000); s = ntune_syms(e); leave(e, s); open_ntune(e, s=s); e.wait(3000); e.cmd('plug audio'); e.wait(500)
    e.cmd(f"tp {s.addr('art_decode'):x} art 0"); shown = []; ret = None; times = {}
    bar = lambda: np.asarray(e.image().crop((4, 5, 290, 20))).astype(int); ref = None; foreign = 0      # the title bar of Now Playing
    e.key('enter'); n0 = 0
    for k, (n, ext) in enumerate(KINDS):
        if k: e.key('9')
        got = None
        for _ in range(int(120 * 396 / t.mhz)):
            e.wait(50); foreign += ref is not None and np.mean(np.abs(bar() - ref).max(axis=2) > 40) > .2
            L = [re.match(r'\[tp (\w+) ([\d.]+) r0=(\w+).*?lr=(\w+)', l) for l in e.out[n0:] if l.startswith('[tp art')]
            if L and not ret: ret = L[0][4]; e.cmd(f'tp {ret} artend 0')
            ends = [m for m in L if m[1] == 'artend']; begins = [m for m in L if m[1] == 'art']
            if ends and begins and float(ends[-1][2]) > float(begins[-1][2]): got = float(ends[-1][2]) - float(begins[-1][2]); break
            if k == 0 and L and _ > 40: got = 0; break               # the first one ended before its end was watched
        for _ in range(8): e.wait(50); foreign += ref is not None and np.mean(np.abs(bar() - ref).max(axis=2) > 40) > .2
        n0 = len(e.out); ref = bar() if ref is None else ref
        want = np.asarray(Image.open(os.path.join(WORK, 'covers', f'{n}.{ext}')).convert('RGB').resize((132, 132), Image.BOX)).astype(int)
        im = e.image(); have = np.asarray(im.crop((8, 30, 140, 162))).astype(int); err = float(np.abs(want - have).mean())
        times[n] = got; t.ok(got is not None and err < 14, f'{n}.{ext}: {"never decoded" if got is None else f"shown wrong (off by {err:.0f} of 255)"}', True)
    t.say('decoding, ms:', ', '.join(f'{k} {v:.0f}' for k, v in times.items() if v))
    t.ok(not foreign, f'TI-OS\'s own picture was on the screen for {foreign * 50} ms')
    a = e.audio(); t.ok(a['gaps'] == 0, f'{a["gaps"]} gaps in the music'); t.ok(s.byte('state') == PLAYING, 'it stopped playing')
t.done()
