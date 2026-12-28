#!/usr/bin/env python3
"""How long seeking and skipping take, in every format and far into a song; seeking to the
very end, where the next song is needed at once."""
from common import *
t = Test(__doc__, start='music')
with t.emu() as (e, s):
    open_ntune(e, s=s); e.wait(2500); limit = 396 / t.mhz
    entry = [k for k in s.s if k.startswith('start_entry_locked')][0]
    e.cmd(f'tp {s.addr("ua_start"):x} start 0', f'tp {s.addr(entry):x} entry 0')
    def run(k):
        r = e.cmd(f'key {k} 60', 'wait 2500'); a = re.search(r'tp entry ([\d.]+)', r); b = re.search(r'tp start ([\d.]+)', r)
        return float(b[1]) - float(a[1]) if a and b else 9999
    pos = lambda: s.get('heard_pos'); e.key('7'); e.wait(2500)     # from the beginning of the first song
    for n in range(6):                                      # the queue has six songs; after the last there is no next
        f = e.mem(s.addr('fmt_line'), 40).split(b'\0')[0].decode('latin1'); d = [run(k) for k in '6466644']       # to 0:45 and back: far from the start
        q = run('9') if n < 5 else 0
        t.say(f'{f:34s} seeking', ', '.join('%.0f' % x for x in d), 'ms, next track %.0f ms' % q)
        t.ok(max(d) < 450 * limit and q < 1000 * limit, f'{f}: too slow')
    # into the last seconds, again and again: the next song must be there in time
    e.key('7'); e.wait(2500); e.key('7'); e.wait(2500); g = e.audio()['gaps']; last = 0
    for n in range(14):
        dur = s.get('heard_dur'); left = [900, 700, 500, 300, 200, 120, 60, 1500, 1900, 2100, 400, 30, 1000, 250][n]
        e.poke(s.addr('heard_pos'), dur - left - 10000); e.key('6', 60); e.wait(700); last += pos() > dur - 3000 or pos() < 3000; e.wait(2600)       # +10 s from there
    a = e.audio(); t.ok(a['gaps'] == g, f'{a["gaps"] - g} gaps ({a["lost_ms"]} ms) after seeking to the end'); t.ok(last >= 12, f'only {last} of 14 seeks went to the end')
t.done()
