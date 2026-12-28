#!/usr/bin/env python3
"""Long files of every kind for seek.c. mkseek.py FOLDER"""
import numpy as np, os, subprocess, sys
if len(sys.argv) != 2 or sys.argv[1].startswith('-'): sys.exit(__doc__)
D = sys.argv[1]; os.makedirs(D, exist_ok=True); rng = np.random.default_rng(5)
def sound(sec, rate, ch):
    """loud and soft, tones and noise, and silence: the size of the frames varies as in music"""
    n = sec * rate; t = np.arange(n) / rate; e = np.interp(t, np.arange(0, sec + 7, 7), rng.uniform(0, 1, len(np.arange(0, sec + 7, 7))) ** 2); e[int(n * .4):int(n * .45)] = 0
    x = [(np.sin(2 * np.pi * (220 + 60 * k) * t + 3 * np.sin(t)) * .4 + rng.normal(0, .15, n) * np.interp(t, np.arange(0, sec + 3, 3), rng.uniform(0, 1, len(np.arange(0, sec + 3, 3))))) * e for k in range(ch)]
    return np.stack(x, 1).clip(-1, 1).astype('<f4')
def make(name, sec, rate, ch, *args):
    p = os.path.join(D, name); subprocess.run(['ffmpeg', '-v', 'error', '-y', '-f', 'f32le', '-ar', str(rate), '-ac', str(ch), '-i', '-', *args, p], input=sound(sec, rate, ch).tobytes(), check=True); return p
a = make('cd.flac', 240, 44100, 2, '-sample_fmt', 's16'); make('hires.flac', 90, 96000, 2, '-sample_fmt', 's32', '-bits_per_raw_sample', '24'); make('dxd.flac', 40, 192000, 2, '-sample_fmt', 's32', '-bits_per_raw_sample', '24')
make('mono.flac', 300, 22050, 1, '-sample_fmt', 's16'); make('small.flac', 120, 48000, 2, '-sample_fmt', 's16', '-frame_size', '256'); make('six.flac', 40, 48000, 6, '-sample_fmt', 's16')
make('a.wav', 60, 44100, 2); make('a.mp3', 300, 44100, 2, '-c:a', 'libmp3lame', '-q:a', '3'); make('a.ogg', 300, 44100, 2, '-c:a', 'libvorbis', '-q:a', '5'); make('a.opus', 300, 48000, 2, '-c:a', 'libopus', '-b:a', '128k')
# the same as cd.flac, but its frames count samples instead of frames (what encoders with a variable block size write)
b = open(a, 'rb').read(); at = 4; block = int.from_bytes(b[8:10], 'big')
while not b[at] & 0x80: at += 4 + int.from_bytes(b[at + 1:at + 4], 'big')
at += 4 + int.from_bytes(b[at + 1:at + 4], 'big')
def crc8(x):
    c = 0
    for v in x:
        c ^= v
        for _ in range(8): c = (c << 1 ^ 7) & 255 if c & 128 else c << 1
    return c
def coded(v):
    if v < 128: return bytes([v])
    n = next(k for k in range(2, 8) if v < 1 << (5 * k + 1)); r = []
    for _ in range(n - 1): r.insert(0, 128 | v & 63); v >>= 6
    return bytes([(0xff00 >> n) & 255 | v] + r)
def head(i):
    """(length of the header, number in it) if there is one at I"""
    if b[i] != 255 or b[i + 1] != 0xf8: return None
    k = next((k for k in range(8) if not b[i + 4] & 128 >> k), 8)
    if k in (1, 8): return None
    v = b[i + 4] & 127 >> k; e = i + 5
    for _ in range(max(0, k - 1)): v = v << 6 | b[e] & 63; e += 1
    e += {6: 1, 7: 2}.get(b[i + 2] >> 4, 0) + {12: 1, 13: 2, 14: 2}.get(b[i + 2] & 15, 0)
    return (e + 1 - i, v) if crc8(b[i:e]) == b[e] else None
out = [b[:at]]; i = at; n = 0
while i < len(b):
    ln, v = head(i); assert v == n; k = b.find(b'\xff\xf8', i + ln)
    while k >= 0 and (head(k) or (0, -1))[1] != n + 1: k = b.find(b'\xff\xf8', k + 1)
    if k < 0: k = len(b)
    num = len(coded(n)); h = b'\xff\xf9' + b[i + 2:i + 4] + coded(n * block) + b[i + 4 + num:i + ln - 1]
    out.append(h + bytes([crc8(h)]) + b[i + ln:k]); i = k; n += 1
open(os.path.join(D, 'variable.flac'), 'wb').write(b''.join(out))
# an ID3 tag in front of FLAC, as some taggers write it
tag = b''.join(k + len(v).to_bytes(4, 'big') + b'\0\0' + v for k, v in ((b'TIT2', b'\3A title\0'), (b'TPE1', b'\3Somebody, somebody else\0'), (b'TXXX', b'\3x\0' + b'fLaC\xff\xf8' * 900)))
open(os.path.join(D, 'id3.flac'), 'wb').write(b'ID3\4\0\0' + bytes([len(tag) >> 21 & 127, len(tag) >> 14 & 127, len(tag) >> 7 & 127, len(tag) & 127]) + tag + open(os.path.join(D, 'mono.flac'), 'rb').read())
