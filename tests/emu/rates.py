#!/usr/bin/env python3
"""Songs of 44.1 and 48 kHz one after the other: the earphones are switched to each one's own rate, and get every sample of it, unchanged but for the
volume. One of 96 kHz, which they do not have, is resampled without an interruption, and with Settings > Match rate off everything stays at one rate."""
from common import *
import numpy as np, shutil, wave
t = Test(__doc__, mhz=Real()); SEC = 6; MATCH = 16; f = os.path.join(WORK, 'logs', t.tag + '.pcm')
SONGS = {'r1': 44100, 'r2': 48000, 'r3': 44100, 'r4': 96000, 'r5': 48000}
def pattern(k, n):
    """song K: left counts fast, right counts slowly; no two places in no two songs look alike for 64 samples"""
    i = np.arange(n, dtype=np.int64); return np.stack([(i * (73 + 2 * k)) % 60000 - 30000, (i // 64 + 6000 * k) % 60000 - 30000], 1)
def song(k, rate):
    if rate <= 48000: return pattern(k, rate * SEC)
    return np.repeat(np.round(12000 * np.sin(2 * np.pi * 997 * np.arange(rate * SEC) / rate))[:, None], 2, 1)          # a tone, to be heard at the same pitch
OWN = f[:-4] + '_songs'; os.makedirs(OWN, exist_ok=True)       # (not with the others: a file must not change while another test copies it)
for k, (n, rate) in enumerate(SONGS.items()):
    with wave.open(os.path.join(OWN, n + '.wav'), 'wb') as w: w.setparams((2, 2, rate, 0, 'NONE', '')); w.writeframes(song(k, rate).astype('<i2').tobytes())
def find(d, k, rate, gain):
    """where song K is in what was heard, and how many of its samples from there on are right"""
    p = (pattern(k, rate * SEC) * gain) >> 15; at = [x for x in np.nonzero((d[:-64, 0] == p[0, 0]) & (d[:-64, 1] == p[0, 1]))[0] if np.array_equal(d[x:x + 64], p[:64])]
    if not at: return None, 0
    n = min(len(d) - at[0], len(p)); same = np.all(d[at[0]:at[0] + n] == p[:n], 1); return int(at[0]), n if same.all() else int(np.argmin(same))
with start('nd' if t.start == 'nd' else 'base', t.mhz, t.tag) as e:
    t.e = e; e.wait(1000); e.cmd(*[f'rm /Music/{f}.tns' for f in ('LowTide/a1.mp3', 'LowTide/a2.flac', 'LowTide/a3.opus', 'NightBus/b1.ogg', 'NightBus/b2.mp3', 'exact.wav')])
    t.ok(all(e.put(os.path.join(OWN, n + '.wav'), f'/Music/{n}.wav.tns') and [e.wait(600)] for n in SONGS), 'the songs do not fit'); e.key('esc'); e.cmd('unplug'); e.wait(3000)
    t.ok(install(e), 'nTune'); e.key('enter'); e.wait(9000); s = t.s = ntune_syms(e); [e.wait(500) for _ in range(60) if s.get('lib', 4) != 5]; t.ok(s.get('lib', 4) == 5, f"{s.get('lib', 4)} songs in the library"); e.wait(2000); e.cmd('plug audio'); e.wait(500)
    for match in (1, 0):
        a = s.addr('pcfg') + MATCH; e.poke(a & ~3, e.peek(a & ~3) & ~(255 << 8 * (a & 3)) | match << 8 * (a & 3))
        while s.get('tab') != 0: e.key('tab'); e.wait(300)
        for _ in range(9):
            if not s.get('stacks', 8): break
            e.key('up'); e.wait(200)
        b = e.audio(); one = b['rate']; e.cmd(f'audio file {f}'); e.key('enter'); e.wait(1500); heard = []; last = None
        for _ in range(130 * SEC):
            r = e.audio()['rate'], re.sub(r'[^ -~]+', '-', e.mem(s.addr('fmt_line'), 60).split(b'\0')[0].decode('utf8', 'replace')).split(' - ')[-1]
            if r == last and (not heard or heard[-1] != r): heard.append(r)            # (not what shows for a moment while they are being switched)
            last = r
            if s.get('heard_uid') == s.get('lib', 4) * (2 - match) and s.get('heard_pos') > SEC * 1000 - 700 or s.byte('state') != PLAYING: break
            e.wait(50)
        e.wait(1200); e.cmd('audio close'); c = e.audio(); d = np.fromfile(f, '<i2').reshape(-1, 2).astype(np.int64); gain = s.int('gain_q15'); starts = c['starts'] - b['starts']; e.key('5') if s.byte('state') == PLAYING else 0; e.wait(1000)
        t.ok(c['bad'] == b['bad'] and c['gaps'] == b['gaps'], f'{c["bad"] - b["bad"]} packets of a wrong size, {c["gaps"] - b["gaps"]} gaps')
        if match: t.ok(heard == [(44100, '44.1 kHz'), (48000, '48 kHz'), (44100, '44.1 kHz'), (44100, '96 kHz > 44.1 kHz'), (48000, '48 kHz')] and starts == 4, f'the rates of the five songs: {heard}, the sound started {starts} times')
        else: t.ok({h[0] for h in heard} == {one} and starts == 1, f'not to be matched, but: {heard}, the sound started {starts} times')
        end = 0
        for k, (n, rate) in enumerate(SONGS.items()):
            if rate > 48000:                                    # as long as it should be, at the same pitch and as loud
                at = 44100 if match else one; p = d[end + 4410:end + at * (SEC - 1), 0]; z = np.nonzero((p[:-1] < 0) & (p[1:] >= 0))[0]; hz = (len(z) - 1) * at / max(1, z[-1] - z[0]) if len(z) > 1 else 0
                t.ok(abs(hz - 997) < 1.5 and abs(np.abs(p).max() - (12000 * gain >> 15)) < 12000 * gain / 32768 * 0.03, f'{n}, resampled: {hz:.1f} Hz instead of 997, {np.abs(p).max()} instead of {12000 * gain >> 15}'); end += at * SEC
            elif match or rate == one:
                at, same = find(d, k, rate, gain); t.ok(at is not None and same >= rate * SEC - (rate if n == 'r5' else 0), f'{n}: {same} of {rate * SEC} samples are right, from {at} on'); end = (at or 0) + rate * SEC
            else: end += one * SEC
    t.ok(e.heap()[0] is None, 'the heap is damaged')
    for n in e.notes[:5]: t.ok(False, explain(n, s))
os.unlink(f); shutil.rmtree(OWN)
t.done(f'{sum(SONGS.values()) * SEC} samples')
