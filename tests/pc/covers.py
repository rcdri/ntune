#!/usr/bin/env python3
"""covers.py COVER_PROGRAM WORKDIR: pictures of many sizes and kinds through nTune's cover code, against Pillow's;
and each given up in the middle at 3 or 40 places."""
import os, shutil, subprocess, sys
import numpy as np
from PIL import Image
prog, work = os.path.abspath(sys.argv[1]), sys.argv[2]; os.makedirs(work, exist_ok=True); bad = 0; psnr = []; N = 132
def reference(im):
    im = im.convert('RGB'); w, h = im.size; s = min(w, h); x, y = (w - s) // 2, (h - s) // 2
    return np.asarray(im.crop((x, y, x + s, y + s)).resize((N, N), Image.BOX)).astype(int)
def check(path, im, what, need=26):
    global bad
    d = os.path.join(work, 'x'); shutil.rmtree(d, ignore_errors=True); os.makedirs(d); shutil.copy(path, d + '/cover' + os.path.splitext(path)[1]); raw = os.path.join(work, 'o.raw')
    r = subprocess.run([prog, str(N), raw, d + '/none.wav', '40' if max(im.size) < 700 else '3'], capture_output=True, text=True)
    if r.returncode or r.stderr.strip() or r.stdout.strip() != '1': print('  FAIL', what, r.stderr[:500] or r.stdout); bad += 1; return
    a = np.fromfile(raw, '<u2').reshape(N, N).astype(int); rgb = np.stack([(a >> 11) * 255 // 31, (a >> 5 & 63) * 255 // 63, (a & 31) * 255 // 31], 2)
    p = 10 * np.log10(255 ** 2 / max(np.mean((rgb - reference(im)) ** 2), 1e-9)); psnr.append(p)
    if p < need: print(f'  FAIL {what}: {p:.1f} dB'); bad += 1
r = np.random.default_rng(3); y, x = np.mgrid[0:1500, 0:1500] / 1500
src = Image.fromarray(np.uint8(np.stack([sum(np.sin(6.3 * (r.uniform(-6, 6) * x + r.uniform(-6, 6) * y) + r.uniform(0, 6)) for _ in range(5)) * 24 + 128 + r.normal(0, 5, x.shape) for _ in range(3)], 2).clip(0, 255)))
f = os.path.join(work, 't.jpg'); g = os.path.join(work, 't.png')
for n in (40, 100, 131, 132, 133, 200, 263, 264, 300, 527, 528, 600, 1000, 1055, 1056, 1057, 1400, 2111, 3000):
    for w, h in ((n, n), (n, int(n * 1.37) + 1), (int(n * 1.21) + 3, n)):
        im = src.resize((w, h), Image.LANCZOS)
        for prog_ in (False, True):
            for sub in (0, 1, 2): im.save(f, quality=90, progressive=prog_, subsampling=sub); check(f, Image.open(f), f'{w}x{h} progressive {prog_} subsampling {sub}')
            im.save(f, quality=90, restart_marker_rows=1, progressive=prog_); check(f, Image.open(f), f'{w}x{h} restart markers, progressive {prog_}')
        im.convert('L').save(f, quality=90); check(f, Image.open(f), f'{w}x{h} grey')
        if n <= 1056: im.save(g); check(g, im, f'{w}x{h} png')
print(f'covers: {len(psnr)} pictures, worst {min(psnr):.1f} dB, {bad} failed'); sys.exit(bool(bad))
