"""What nTune and TI-OS were doing just before a moment: the emulator goes back to a copy of itself that it has put aside, does the
same once more and looks at everything every few milliseconds. The tests call it at their first failures (common.py, Test.ok);
by hand, in a session with park: print('\n'.join(why.before(e, s, e.now(), 2000)))"""
import re
VARS = ('state', 'hold', 'locked', 'pumping', 'task_busy', 'gave_way', 'deep', 'leaving', 'unwatched', 'ui_active', 'corner_fired', 'os_asleep')
BUSY = ('task_busy', 'pumping')                                  # they change all the time
CORNER = ('blocked', 'resting', 'been', 'arrow', 'finger')       # the first bytes of nTune's Corner
def before(e, s, T, ms=3000, every=20, trace=()):
    """lines about the MS ms before T: a line whenever something changes, and who had the processor in between. TRACE: functions of nTune to watch, too"""
    now = e.now(); names = [n for n in VARS if n in s.s]; at = {n: s.addr(n) for n in names}
    if 'corner' in s.s: at |= {n: s.addr('corner') + k for k, n in enumerate(CORNER)}; names += CORNER
    ex = [f'at {int(T - ms)} tp {s.addr(f):x} {f}' for f in trace if f in s.s]
    for x in range(int(T - ms), int(T) + 2 * every, every):
        ex += [f'at {x} {c}' for c in [f'echo %{x}'] + [f'peek {a & ~3:x} 1' for a in [s.addr(n) for n in ('r_wr', 'r_rd', 'rescues', 'task_iters')] + [at[n] for n in names]] + ['mmio c0000018 1', 'who']]
    began, r = e.back(now - T + ms + 300, ex + ['who'])
    if began is None: return ['no copy of the emulator is old enough']
    rows = []; cur = None
    for l in r.split('\n'):
        if m := re.match(r'%(\d+)$', l): cur = [int(m[1]), [], '']; rows.append(cur)
        elif cur and (m := re.match(r'\[(?:peek|mmio) [0-9a-f]+: ([0-9a-f]+)\]', l)) and len(cur[1]) < 5 + len(names): cur[1].append(int(m[1], 16))
        elif cur and (m := re.match(r'\[who .*?: (.*)\]', l)): cur[2] = m[1]
        elif cur and (m := re.match(r'\[(?:bench|tp|CACHE|usb|power).*|# .*|.*(?:crash|CRASH).*', l)): rows.append([cur[0], None, l])
    out = [f'the {ms / 1000:.1f} s before {T / 1000:.3f} s; ms from there']; last = None; who = {}; n = 0
    def shares():
        if who: out.append(' ' * 10 + 'processor: ' + ', '.join(f'{k} {v / max(1, n):.0f} %' for k, v in sorted(who.items(), key=lambda q: -q[1])[:4] if v >= n)); who.clear()
    for t, v, w in rows:
        if v is None or len(v) < 5 + len(names):
            if v is None: shares(); n = 0; out.append(f'{t - T:8.0f}  {w[:200]}')
            continue
        flags = {k: v[4 + i] >> 8 * (at[k] & 3) & 0xff for i, k in enumerate(names)}; flags['display'] = int(v[4 + len(names)] & 0x801 == 0x801)
        state = (v[2], *[x for k, x in flags.items() if k not in BUSY])
        for m in re.finditer(r'(\S[^%]*?) ([\d.]+)%', w): who[m[1].strip()] = who.get(m[1].strip(), 0) + float(m[2])
        n += 1
        if state != last or n >= 10:
            shares(); n = 0; out.append(f'{t - T:8.0f}  {((v[0] - v[1]) & 0xffffffff) / 44.1:.0f} ms decoded, rescues {v[2]}, rounds {v[3]}: ' + ' '.join(f'{k}={x}' if k == 'state' else k for k, x in flags.items() if x or k == 'state') + ('' if flags['display'] else ' DARK'))
        last = state
    return out
