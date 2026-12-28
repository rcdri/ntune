#!/usr/bin/env python3
"""ntune.tns opened again while nTune is resident: its screens come at once, however long the key or
the pad is held, without a gap in the music and without Ndless loading anything. Only for this very
build: a copy elsewhere is loaded once, another version says so, other programs and documents open as ever."""
from common import *
t = Test(__doc__); other = os.environ.get('OTHER_BUILD'); took = []; own = []
with t.emu() as (e, s):
    gate = e.peek(HOOK); ndless = e.peek(gate + 52); t.ok(in_front(e, s) and ndless, "nTune is not in front of Ndless's hook"); e.cmd(f'tp {ndless:x} loads 0', f'tp {gate:x} asked 0'); n0 = 0
    loads = lambda: sum(l.startswith('[tp loads') for l in e.out[n0:])
    def until(fact, most=10000):                                # a calculator with many files takes seconds for some of this
        for _ in range(most // 100):
            if fact(): break
            e.wait(100)
    def opened(what, ms=90, pad=False, quick=True, wait=9000):
        """nTune's screens after Enter or a press of the pad for MS; how often Ndless was asked meanwhile"""
        global n0
        n0 = len(e.out); g = e.audio()['gaps']; u, st = s.get('heard_uid'), s.byte('state'); left = s.get('heard_dur') - s.get('heard_pos'); t0 = e.now(); at = None; down = not pad
        if pad: e.finger([(0, 1164, 845), (120 + ms, 1164, 845)], click=[(60, 60 + ms)], wait=False); t0 += 60
        else: e.cmd('hold enter')
        while e.now() - t0 < wait:
            if down and e.now() - t0 >= ms: e.cmd('release enter'); down = False
            if at is None and s.byte('ui_active'): at = e.now() - t0
            if at is not None and e.now() - t0 >= ms: break
            e.wait(10)
        n = loads()
        if not t.ok(at is not None, f'{what}: nTune does not come up', True): return
        t.ok(n == (0 if quick else 1), f'{what}: Ndless loaded {n} programs')
        asked = [float(l.split()[2]) - t0 for l in e.out[n0:] if l.startswith('[tp asked')]              # TI-OS has found the file; the pad counts when it is released
        if quick and t.ok(asked, f'{what}: TI-OS never asked'): took.append(at); own.append(at - asked[0]); t.ok(own[-1] < (100 if t.mhz >= 150 else 200), f'{what}: nTune takes {own[-1]:.0f} ms of the {at:.0f}')
        e.wait(1300); until(lambda: s.byte('state') == st)       # (it looks for new songs first when a computer has been here)
        t.ok(s.byte('ui_active') and s.byte('state') == st and (st != PLAYING or s.get('heard_uid') == u or e.now() - t0 > left), f'{what}: the key that opened nTune did something else', True)
        t.ok(e.audio()['gaps'] == g, f'{what}: a gap in the music')
    for ms in (90, 350, 1200):
        t.ok(open_ntune(e, press=False), 'ntune.tns not found'); opened(f'Enter for {ms} ms', ms); leave(e, s)
    for ms in (90, 300):                                    # (a long press opens nothing in TI-OS)
        t.ok(open_ntune(e, press=False), 'ntune.tns not found'); opened(f'the pad for {ms} ms', ms, pad=True); leave(e, s)
    e.key('5'); go_home(e); e.cmd('plug none'); e.wait(4000); e.cmd('portoff')                     # a computer copies files
    def copy(tns, to): ok = e.put(tns, to); e.wait(1500); [e.wait(250) for _ in range(60) if not received(e.image())]; e.wait(1000); return t.ok(ok and received(e.image()), f'{to}: cannot copy it', True)
    if copy(TNS, '/Examples/ntune.tns'): opened('a copy in another folder', quick=False); leave(e, s)
    def examples():
        e.key('2'); e.wait(1500); e.key('e'); e.wait(700); e.key('right'); e.wait(1200)
        for _ in range(3):
            e.key('n'); e.wait(500)
            if is_ntune(row_now(e)): return True
    if t.ok(examples(), 'the copy is not in the files', True): opened('that copy again'); leave(e, s)
    if other and copy(os.path.join(other, 'ntune.tns'), '/ntune/ntune.tns'):                        # another version over this one
        n0 = len(e.out); e.key('enter'); until(lambda: loads() == 1); e.wait(3500); until(lambda: not received(e.image()) and not is_home(e.image()), 6000); e.wait(500)
        t.ok(loads() == 1 and not s.byte('ui_active') and not is_home(e.image()) and not received(e.image()), 'another version: no message', True); e.key('enter'); e.wait(1500)
        t.ok(go_home(e) and open_ntune(e), 'not found'); e.wait(3000); t.ok(not s.byte('ui_active'), 'another version opens this one', True); e.key('enter'); e.wait(1500); go_home(e)
        if copy(TNS, '/ntune/ntune.tns'): opened('this version again', quick=False); leave(e, s); open_ntune(e, press=False); opened('and once more'); leave(e, s)
    if copy(os.path.join(KIT, 'cachetest.tns'), '/ndless/cachetest.tns'):
        n0 = len(e.out); e.key('enter'); until(lambda: loads() == 1); e.wait(1500); until(lambda: not received(e.image())); e.wait(1500); t.ok(loads() == 1 and not received(e.image()) and not s.byte('ui_active'), 'another program does not start', True); e.key('enter'); e.wait(1500); e.key('enter'); e.wait(500); e.notes.clear()
    go_home(e); n0 = len(e.out); e.key('2'); e.wait(1500); e.key('e'); e.wait(700); e.key('right'); e.wait(900); e.key('down'); e.wait(500); r = row_now(e); e.key('enter'); e.wait(5000); t.ok(loads() == 0 and not row_now(e) and not is_home(e.image()), "a document of TI's does not open", True)
    go_home(e); e.cmd('unplug'); e.wait(1000); e.cmd('plug audio'); e.wait(500); t.ok(open_ntune(e, s=s), 'nTune'); e.wait(1500); e.key('5'); e.wait(2500); t.ok(s.byte('state') == PLAYING and e.audio()['streaming'], 'it does not play on after all that', True)
t.done(f'{len(took)} times {min(took):.0f} to {max(took):.0f} ms from the key to the screen, nTune at most {max(own):.0f} of it' if took else '')
