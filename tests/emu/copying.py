#!/usr/bin/env python3
"""A computer copies songs to the calculator and from it, through nDrive and through TI's own software, while somebody uses it: the pointer,
the corner and the panel, nTune's screens, TI-OS's apps, its file browser and settings, the display off and on. Every file must arrive
whole, whoever was started first, and nothing may crash. With the earphones in again the music plays."""
from common import *
t = Test(__doc__, mhz=Real(), n=12, song='light'); R = t.R; did = {}; slow = 0
with t.emu() as (e, s):
    def corner(): to_corner(e, tries=4); how, what = rest(e, s); t.ok(how != 'MISSED', f'no panel: {what}', True); k = 'panels' if how == 'ok' else what; did[k] = did.get(k, 0) + 1; e.wait(R.choice([100, 900])); e.key(R.choice(['esc', '5', 'plus'])); e.wait(300); e.key('esc'); e.wait(400)
    def screens():
        did['screens'] = did.get('screens', 0) + bool(open_ntune(e, s=s))
        for _ in range(R.randint(2, 6)): e.key(harmless(s, R.choice(['tab', 'down', 'enter', 'esc', '5', '9', 'menu', 'right']))); e.wait(R.choice([80, 300]))
        leave(e, s)
    def strokes(): [(e.move_to(R.randint(5, 315), R.randint(5, 235), tries=3), e.wait(R.choice([20, 200]))) for _ in range(3)]
    def scratchpad(): go_home(e); e.key('a'); e.wait(700); [(e.key(k), e.wait(60)) for k in ('2', 'plus', '3', 'enter')]; e.wait(300)
    def browser(): go_home(e); e.key('2'); e.wait(R.choice([300, 1500])); [(e.key('down'), e.wait(120)) for _ in range(3)]
    def settings(): go_home(e); e.key('5'); e.wait(700); e.key('esc'); e.wait(300)
    def dark(): e.switch_off(); e.wait(R.choice([700, 2500])); e.key('on'); e.wait(1500)
    def busy_with(what):
        """use the calculator until the computer is done"""
        k = 0; t0 = e.now()
        while e.busy() and e.now() - t0 < 120000: f = R.choice([corner, corner, screens, strokes, scratchpad, browser, settings, dark]); did[f.__name__] = did.get(f.__name__, 0) + 1; e.cmd(f'echo # {what}: {f.__name__}'); f(); k += 1
        return t.ok(not e.busy(), f'{what}: not done after two minutes', True)
    go_home(e); to_corner(e, rest=2600); e.key('5'); e.wait(600); e.key('esc'); e.wait(700); t.ok(s.byte('state') == PAUSED, 'not paused', True); e.cmd('plug none'); e.wait(1500); e.cmd('portoff')
    t.ok('ntune/' in e.cmd('ls /'), 'the computer does not find the calculator'); m = mus = None
    if t.start != 'music': m = Mtp(e); t.ok(m.open(), 'nDrive does not answer'); mus = m.ls(m.ls()['documents'][0])['Music'][0]
    for k in range(t.n):
        way = ('up', 'put', 'down', 'get')[k % 4] if m else ('put', 'get')[k % 2]; data = R.randbytes(R.choice([300000, 1500000, 3000000])); name = f'copy{k}.ogg.tns'; what = f'round {k}, {way}, {len(data)} bytes'; f = os.path.join(WORK, t.tag + '.file'); back = b''
        with open(f, 'wb') as g: g.write(data)
        if way == 'up': t.ok(m.begin_upload(mus, name, data) == 0x2001, what + ': refused'); busy_with(what); r = m.end()[0]; t.ok(r == 0x2001, f'{what}: nDrive says {r:x}'); back = m.download(m.ls(mus)[name][0])
        elif way == 'down': t.ok(m.upload(mus, name, data) == 0x2001, what + ': the first copy'); m.begin_download(m.ls(mus)[name][0]); busy_with(what); r, back = m.end(); t.ok(r == 0x2001, f'{what}: nDrive says {r:x}')
        else:
            if way == 'get': t.ok(e.put(f, '/Music/' + name), what + ': the first copy'); e.wait(500)
            n0 = len(e.out); e.meanwhile(True); e.cmd(f'put "{f}" "/Music/{name}"' if way == 'put' else f'get "/Music/{name}" "{f}.back"'); busy_with(what); e.meanwhile(False); e.cmd('busy'); t.ok(any('[usb done 100' in l for l in e.out[n0:]), f'{what}: the TI link failed', True)
            if way == 'put': e.wait(300); t.ok(e.get('/Music/' + name, f + '.back'), what + ': and back')
            if os.path.exists(f + '.back'):
                with open(f + '.back', 'rb') as g: back = g.read()
                os.unlink(f + '.back')
        t.ok(back == data, f'{what}: {len(back or b"")} bytes, not the same'); os.unlink(f); e.cmd(f'rm "/Music/{name}"'); e.wait(500)
        if e.notes: break
    if m and not e.notes:                                        # the display comes back with "Document Received" on it: with an nDrive from before December 25 nTune does not hear that from TI-OS
        go_home(e); e.wait(300); t.ok(m.upload(mus, 'box.ogg.tns', R.randbytes(300000)) == 0x2001, 'a copy before the box'); m.begin_download(m.ls(mus)['box.ogg.tns'][0]); e.switch_off(); e.wait(2500); e.key('on'); e.wait(1500)
        t.ok(e.display_on() and (received(e.image()) or s.get('root') and e.peek(s.get('root') + 720) >> 8 & 1), "nDrive's message is not there: this proves nothing", True); e.key('esc'); e.wait(700); to_corner(e); how, what = rest(e, s); t.ok(how == 'ok' or what == 'the panel is open', f"after nDrive's message: {how}, {what}", True)       # (it may come while the arrow is still being pushed there)
        e.key('esc'); e.wait(600); t.ok(m.end()[0] == 0x2001, 'the copy with the display off')
    if m: e.cmd('msc unplug', 'msc off')
    e.cmd('unplug'); e.wait(2000); e.key('esc'); e.wait(500); bad, n = e.heap(); t.ok(not bad, bad); h = e.hits({'get_event': 0x102ffea8, 'task_sleep': 0x104299ac}, 3000); t.ok(h['get_event'] and h['task_sleep'] >= 50, f'somebody has stopped: {h}'); leave(e, s)
    e.cmd('plug audio'); e.wait(900); to_corner(e, rest=2600); t.ok(s.byte('hud'), 'no panel at the end', True); e.key('5'); e.wait(3000); a = e.audio(); e.wait(2000); b = e.audio(); t.ok(s.byte('state') == PLAYING and b['packets'] - a['packets'] >= 1990 and b['gaps'] == a['gaps'], 'no music at the end', True)
t.done('meanwhile: ' + ', '.join(f'{v} {k}' for k, v in sorted(did.items())))
