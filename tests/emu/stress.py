#!/usr/bin/env python3
"""Random use of the calculator with nTune (and nDrive) resident for -n seconds: strokes,
presses, keys, the corner, the panel's buttons, opening nTune, TI-OS's apps, plugging the
earphones, a computer and a charger in and out, files copied and deleted, the calculator
switched off for a moment or a day. After every step nothing may have crashed or restarted; every 45 s TI-OS and nTune's task must be at work and the
heap sound. SNAP_AT=ms saves a snapshot then; EMU_REC=file records every command."""
from common import *
t = Test(__doc__, mhz=0, n=600); R = t.R; t.mhz = t.mhz or R.choice([100, 150, 150, 200, 300, 396]); t.tag = f'stress_{t.start}_{t.mhz}_{t.seed}'
KEYS = 'esc enter tab menu up down left right 5 4 6 7 9 plus minus doc on del a b m s r 2 8 0 space ctrl shift ret'.split()
class Stop(Exception): pass
acts = []; port = 'audio'; checks = 0; res = None; gaps = 0; bad_gaps = []; stopped = {}; was = PLAYING; napped = 0; rested = {}; lost = 0
with t.emu() as (e, s):
    def note(x): acts.append(f'{e.now() / 1000:.1f} {x}'); e.cmd('echo # ' + x)
    def check(where):
        if e.notes: raise Stop(where)
    def listen(after):                                          # what has this step done to the music?
        global gaps, was
        a, st = e.audio(), s.byte('state')
        if a['gaps'] > gaps:
            if len(bad_gaps) < 3 and (at := re.findall(r'\[bench ([\d.]+) ms: audio gap', ''.join(e.out[-3000:]))): t.why(f'a gap in the music; the last steps: {acts[-8:]}', float(at[-1]))
            bad_gaps.append(f'{a["gaps"] - gaps} at {e.now() / 1000:.0f} s after {after}'); gaps = a['gaps']
        if was == PLAYING != st: stopped[after] = stopped.get(after, 0) + 1
        was = st
    def stroke():
        dx, dy, ms = R.randint(-2000, 2000), R.randint(-1400, 1400), R.choice([60, 120, 200, 350, 600]); note(f'stroke {dx} {dy} {ms}')
        e.stroke(dx, dy, ms=ms, period=R.choice([10, 12, 16, 20, 25]), rest=R.choice([0, 0, 0, 300]))
    def corner():
        note('corner'); to_corner(e, tries=5)
        if R.random() < 0.3: e.wait(R.choice([200, 1000, 1900, 2050, 2600, 4000])); return
        how, what = rest(e, s); note(f'rested: {how}, {what}'); rested.setdefault(how, []).append(what)
        if how == 'MISSED': t.why(f'the arrow rested in the corner and no panel came: {what}; the last steps: {acts[-8:]}', ms=9500); shot = os.path.join(WORK, 'pics', f'{t.tag}_missed{len(rested[how])}.png'); e.shot(shot); note(shot)
    def press():
        x, y = R.choice([(1164, 845)] * 5 + [(2250, 845), (80, 845), (1164, 1620), (1164, 70), (2250, 1620)]); ms = R.choice([40, 100, 100, 900]); quick = R.random() < 0.25; note(f'press {x} {y}' + ' and away' * quick)
        if quick: e.finger([(0, x, y), (60 + ms, x, y)], click=[(60, 9999)])            # button and finger go in the same report: TI-OS goes on believing in the finger
        else: e.press(x, y, ms)
    def point(): x, y = R.randint(0, 319), R.randint(0, 239); note(f'point {x} {y}'); e.move_to(x, y, tries=6)
    def button():
        x, y = R.choice([(30, 56), (60, 56), (96, 56), (132, 56), (162, 56), (198, 56), (226, 56), (14, 83), (180, 83), (100, 83), (280, 200), (150, 2)]); note(f'button {x} {y}'); e.move_to(x, y, tries=8); press()
    def key(): k = R.choice(KEYS); note('key ' + k); e.key(k, R.choice([60, 120, 120, 500]))
    def chord(): k = R.choice(['esc', 'tab', 'menu', 'up', 'down', 'doc', 'on', 'w', 'i']); note('ctrl ' + k); e.chord('ctrl', k)
    def burst(): note('burst'); [e.cmd('key %s 40' % R.choice(KEYS), 'wait 60') for _ in range(R.randint(3, 10))]
    def pause(): ms = R.choice([50, 300, 1000, 3000, 8000, 15000]); note(f'wait {ms}'); e.wait(ms)
    def open_it():                                              # a stray Del and Enter may have deleted nTune's file, or its folder: then a computer puts it back
        global port, lost
        lost = 0 if open_ntune(e, s=s) else lost + 1
        if lost < 3: return not lost
        e.cmd('plug none'); e.wait(2000); e.cmd('portoff'); e.wait(300); e.cmd('mkdir /ntune'); note(f'nTune put back: {install(e)}'); e.key('esc'); e.wait(700)
        port = 'audio'; e.cmd('plug audio'); e.wait(1000); lost = 0; return open_ntune(e, s=s)
    def opening(): note('open nTune %s' % open_it()); e.wait(R.choice([200, 1000, 3000]))
    def play(): note('5'); e.key('5'); e.wait(1200)
    def app(): note('app'); e.key('on'); e.wait(1000); e.key(R.choice('ab')); e.wait(R.choice([300, 2000]))
    def plug():
        global port
        port = 'none' if port == 'audio' else 'audio'; note('plug ' + port); e.cmd('plug ' + port); e.wait(R.choice([100, 800, 3000]))
    def computer():
        global port
        note('computer'); e.cmd('plug none'); e.wait(R.choice([300, 2000])); e.cmd('portoff'); e.wait(300); e.cmd('ls /')
        if t.start != 'music' and R.random() < 0.8:
            m = Mtp(e); note('mtp open %s' % m.open()); docs = (m.ls() or {}).get('documents'); mus = (m.ls(docs[0]) or {}).get('Music') if docs else None
            if mus and R.random() < 0.7:
                blob = open(os.path.join(MUSIC, 'b1.ogg'), 'rb').read()[:R.choice([1000, 70000, 400000])]; f = f'up{R.randint(0, 5)}.ogg'; note('mtp up %x' % m.upload(mus[0], f, blob))
                if R.random() < 0.6 and f in (l := m.ls(mus[0]) or {}): note('mtp del %x' % m.delete(l[f][0]))
            e.cmd('msc unplug', 'msc off')
        e.cmd('unplug'); e.wait(R.choice([200, 3000])); port = R.choice(['none', 'audio']); note('then ' + port); e.cmd('plug ' + port); e.wait(500)
    def cable():                                                # a charger, or a computer that only looks, or that goes to sleep
        global port
        kind = R.choice(['charger', 'computer', 'suspend']); note('cable ' + kind); e.cmd('plug none'); e.wait(R.choice([50, 300, 2000])); e.cmd('portoff', 'cable ' + ('charger' if kind == 'charger' else 'computer')); e.wait(R.choice([50, 300, 3000])); key()
        if kind == 'suspend': e.cmd('cable suspend'); e.wait(R.choice([100, 2000, 6000])); key(); e.cmd('cable resume')
        e.wait(R.choice([50, 300, 3000, 9000])); e.cmd('cable out'); e.wait(R.choice([50, 300, 3000])); port = R.choice(['none', 'audio']); note('then ' + port); e.cmd('plug ' + port); e.wait(500)
    def nap():                                                  # with music only the display goes off, else the processor too
        global napped
        note('nap'); e.switch_off(); e.wait(R.choice([400, 1500, 5000]))
        if e.asleep(): h = R.choice([0, 0, 1, 11, 30]); note(f'asleep for {h} h'); t0 = e.now(); e.wait(h * 3600000); napped += e.now() - t0
        e.key('on'); e.wait(R.choice([1000, 3000]))
    def usb_again():                                            # a stray key has chosen Settings > Output: Silent
        leave(e, s); open_it(); e.wait(2500); SET = 3; sel = SET * 6 * 16 + 8       # tab, and stacks[SET][0].sel
        for _ in range(30):
            if not s.byte('ui_active'): open_it(); e.wait(2500)
            if s.get('tab') != SET: e.key('doc')
            elif s.get('depth', 4 * SET): e.key('esc')
            elif s.get('stacks', sel): e.key('up')
            else: e.key('enter')
            e.wait(300)
            if not s.byte('pcfg'): break
        note(f'silent output: {s.byte("pcfg")} now'); check('silent output')
    steps, weights = zip((stroke, 10), (corner, 9), (press, 8), (point, 5), (button, 9), (key, 14), (chord, 2), (burst, 4), (pause, 6), (opening, 5), (play, 5), (app, 2), (plug, 2), (computer, 1), (cable, 1), (nap, 2))
    def health():
        global checks, port
        checks += 1
        e.wait(1500)
        for _ in range(9):                                      # TI-OS can be busy for many seconds at 100 MHz (a changed file list), and stands
            if not e.display_on(): note('wake up'); e.key('on'); e.wait(3000)                  # Ctrl+On, or idle for long. While TI-OS goes to sleep (0.7 s) it does not hear On
            h = e.hits({'get_event': 0x102ffea8, 'task_sleep': 0x104299ac}, 3500); check('health')      # still while nTune looks for earphones that are not there
            if h['get_event'] and h['task_sleep'] >= 50: break
        if not h['get_event']: raise Stop('the GUI task no longer reads events')
        if h['task_sleep'] < 50: raise Stop('nTune\'s task has stopped')
        bad, n = e.heap()
        if bad: raise Stop(bad)
        if s.byte('pcfg'): usb_again()
        if port != 'audio' and R.random() < 0.7: port = 'audio'; note('plug audio'); e.cmd('plug audio'); e.wait(1000)
        if s.byte('state') != PLAYING and port == 'audio':       # something always plays again sooner or later
            if not s.byte('ui_active'): open_it(); e.wait(2500)
            for k in ('5', 'esc', 'esc', 'esc', 'tab', 'enter'):
                if s.byte('state') == PLAYING: break
                e.key(k); e.wait(1500)
            check('playing again'); note(f'playing again: state {s.get("state")}')
    try:
        last = 0; at = float(os.environ.get('SNAP_AT', 0))
        while e.now() - napped < t.n * 1000:
            if at and e.now() >= at: e.snap(state_file(t.tag)); note('snapshot'); at = 0
            f = R.choices(steps, weights)[0]; f(); check(f.__name__); listen(acts[-1].split(' ', 1)[1])
            if R.random() < 0.5: e.wait(R.choice([20, 100, 400])); check('after ' + f.__name__)
            if e.now() - last > 45000: last = e.now(); health(); listen('health')
    except Stop as x: res = str(x)
    a = e.audio(); t.ok(not res and not e.notes, f'{res} after {e.now() / 1000:.0f} s; last: {acts[-12:]}', True)
    t.ok(t.mhz < 100 or not bad_gaps, f'gaps: {bad_gaps}'); t.virtual -= napped / 1000; came = rested.get('ok', []); t.ok(not rested.get('MISSED'), f'the arrow rested in the corner and no panel came: {rested.get("MISSED")}')
t.done(f'{t.n} s, {len(acts)} steps, {checks} health checks, {napped / 3600000:.0f} h asleep, {len(came)} rests in the corner, a panel after {min(came, default=0)} to {max(came, default=0)} ms, {a["packets"] / 1000:.0f} s of music, {a["gaps"]} gaps{" " + str(bad_gaps) if bad_gaps else ""}')

