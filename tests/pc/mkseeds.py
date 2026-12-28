#!/usr/bin/env python3
"""mkseeds.py DIR: short, sound files of every kind nTune reads, for fuzz.c to damage."""
import os, subprocess, sys
import numpy as np
from PIL import Image
d = sys.argv[1]; os.makedirs(d, exist_ok=True); p = lambda f: os.path.join(d, f)
def ff(out, *a, src='sine=f=440:r=44100:d=2', pre=()): subprocess.run(['ffmpeg', '-v', 'error', '-y', '-f', 'lavfi', '-i', src, *pre, *a, '-metadata', 'title=Tïtle', '-metadata', 'artist=Artist', '-metadata', 'album=Album', p(out)], check=True)
def pic(n, seed):
    r = np.random.default_rng(seed); y, x = np.mgrid[0:n, 0:n] / n
    return Image.fromarray(np.uint8(np.stack([np.sin(6.3 * (r.uniform(1, 5) * x + r.uniform(1, 5) * y)) * 100 + 128 + r.normal(0, 8, (n, n)) for _ in range(3)], 2).clip(0, 255)))
im = pic(200, 1); im.save(p('b.jpg'), quality=85); im.save(p('p.jpg'), quality=85, progressive=True); im.convert('L').save(p('g.jpg')); im.convert('CMYK').save(p('c.jpg'))
im.save(p('r.jpg'), restart_marker_rows=1); im.save(p('rp.jpg'), restart_marker_rows=1, progressive=True); big = pic(1200, 2); big.save(p('big.jpg'), quality=80); big.save(p('bigp.jpg'), quality=80, progressive=True)
im.save(p('s.png')); im.convert('P').save(p('pal.png')); im.convert('1').save(p('one.png')); im.convert('RGBA').save(p('a.png'))
ff('cbr.mp3', '-b:a', '128k'); ff('vbr.mp3', '-q:a', '4'); ff('low.mp3', '-b:a', '32k', '-ar', '22050', '-ac', '1')
art = ('-i', p('b.jpg')); cov = ('-map', '0:a', '-map', '1:v', '-c:v', 'copy', '-disposition:v', 'attached_pic')
ff('art.mp3', *cov, '-b:a', '128k', '-id3v2_version', '3', pre=art); ff('art.flac', *cov, pre=art)
ff('x.flac'); ff('long.flac', '-ac', '1', src='anoisesrc=d=10:c=pink:r=22050:a=0.5'); ff('hi.flac', '-sample_fmt', 's32', '-ar', '96000'); ff('w.wav'); ff('w24.wav', '-c:a', 'pcm_s24le'); ff('v.ogg', '-c:a', 'libvorbis'); ff('o.opus', '-c:a', 'libopus', src='sine=f=440:r=48000:d=2')
