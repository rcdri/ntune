#!/usr/bin/env python3
"""nDrive's other mode, a USB drive, with nTune resident (--start nd or ntnd: who was first). The computer reads the whole drive, copies songs
onto it and deletes one, while somebody uses the pointer, the panel, nTune's screens and TI-OS. The file system stays clean, the songs
arrive on the calculator whole, and nTune finds and plays them. When the computer deletes many files at once nDrive asks, but not on top of a
dialog or a menu of TI-OS (the calculator restarted then). In every other round there is little memory, or hardly any: what the computer writes
goes to a scratch file then, and TI-OS keeps the last megabyte. Needs mtools and dosfstools."""
from usbdrive import *
import common
t = Test(__doc__, mhz=Real(), n=4, song='light'); R = t.R; IMG = os.path.join(WORK, t.tag + '.disk'); did = {}; silent = []; rereads = 0
with t.emu(drive_state(t.start)) as (e, s):
    D = Drive(e, IMG); mt = D.mt
    def corner(): to_corner(e, tries=4); how, what = rest(e, s); t.ok(how != 'MISSED', f'no panel: {what}', True); k = 'panels' if how == 'ok' else what; did[k] = did.get(k, 0) + 1; e.key('esc'); e.wait(400)
    def screens(): did['screens'] = did.get('screens', 0) + bool(open_ntune(e, s=s)); [(e.key(harmless(s, R.choice(['tab', 'down', 'enter', 'esc', 'right']))), e.wait(R.choice([80, 300]))) for _ in range(4)]; leave(e, s)
    def strokes(): [(e.move_to(R.randint(5, 315), R.randint(5, 235), tries=3), e.wait(R.choice([20, 200]))) for _ in range(3)]
    def scratchpad(): go_home(e); e.key('a'); e.wait(700); [(e.key(k), e.wait(60)) for k in ('2', 'plus', '3', 'enter')]; e.wait(300)
    def dialog():                                               # TI-OS's, with its list open for as long as nDrive waits before it saves
        go_home(e); [(e.key(k), e.wait(1200)) for k in '51']; e.press(); e.wait(R.choice([1000, 3500, 6000])); [(e.key('esc'), e.wait(700)) for _ in range(2)]; did['dialogs'] = did.get('dialogs', 0) + 1
    def fresh(what):
        """has the medium changed (nTune has saved something, a song has come over TI's link)? Then a computer reads it again before it writes"""
        global rereads
        r = e.cmd('msc tur')
        if '700006' in r: rereads += 1; t.ok(D.read(int(re.findall(r'\[msc sectors (\d+)\]', r)[-1])), f'{what}: reading it again'); t.ok(D.clean(), f'{what}: fsck.fat finds faults')
        D.keep()
    def write(what):
        """the changed sectors go to the calculator while it is used; then nDrive has some seconds to save them"""
        n0 = len(e.out); e.cmd('msc silence'); e.meanwhile(True); D.ranges('write', D.changed()); t0 = e.now()
        while e.busy() and e.now() - t0 < 120000: f = R.choice([corner, screens, strokes, scratchpad, dialog]); e.cmd(f'echo # {what}: {f.__name__}'); f()
        e.meanwhile(False); e.cmd('busy'); silent.append(int(re.search(r'silence (\d+) ms', e.cmd('msc silence'))[1])); t.ok(any('0 failures' in l for l in e.out[n0:]), f'{what}: the computer could not write', True); t.ok(silent[-1] < 5000, f'{what}: no answer for {silent[-1]} ms')
        R.choice([corner, strokes, scratchpad, dialog, dialog])(); e.wait(9000)
    def question(im): return accent(im.getpixel((207, 160))) != accent(im.getpixel((262, 160))) and common.dialog(im, ((10, 100), (150, 180), (312, 160)))     # Delete or Keep is selected
    def small_files(how, answer):
        """the computer deletes 24 files while HOW is open: the question comes when it is closed"""
        what = f'24 files deleted, {how}, {answer}'; fresh(what); mt('mdeltree', '::/Many'); go_home(e); e.cmd('echo # ' + what)
        if how in ('list', 'dialog'): [(e.key(k), e.wait(1200)) for k in '51']; how == 'list' and (e.press(), e.wait(1200))
        if how == 'menu': e.key('a'); e.wait(2500); e.key('menu'); e.wait(900)
        D.ranges('write', D.changed()); early = False
        if how != 'nothing':
            for _ in range(24): e.wait(250); early |= question(e.image())
            t.ok(not early and not e.notes, f'{what}: the question on top of it', True); [(e.key('esc'), e.wait(400)) for _ in range(2 if how == 'list' else 1)]
        for _ in range(40):
            if question(e.image()): break
            e.wait(250)
        if not t.ok(question(e.image()) and not e.notes, f'{what}: no question', True): return
        if answer == 'Keep': e.key('tab'); e.wait(300)
        e.key('enter'); e.wait(7000); k = e.cmd('ls /Many').count('.tns'); t.ok(k == (24 if answer == 'Keep' else 0) and not e.notes, f'{what}: {k} files on the calculator', True); e.key('esc'); e.wait(700)
    n = s.get('lib', 4); t.ok('ntune/' in e.cmd('ls /'), 'the computer does not find the calculator'); 
    if t.ok(D.attach(), 'no drive', True):
        t.ok(D.read(), 'reading the drive'); t.ok(D.clean(), 'fsck.fat finds faults'); t.ok('LowTide' in mt('mdir', '::/Music').stdout, 'no songs on the drive')
        with open(os.path.join(MUSIC, 'b1.ogg'), 'rb') as f: song = f.read()
        for k in range(t.n):
            name, what = f'drive{k}.ogg.tns', f'round {k}'; f = os.path.join(WORK, t.tag + '.song'); fresh(what); open(f, 'wb').write(song + bytes(k)); t.ok(mt('mcopy', f, f'::/Music/{name}').returncode == 0, 'mcopy')
            if k % 2: left = e.take((600000, 2200000)[k // 2 % 2]); e.wait(1500); close_boxes(e); what += f', {left} bytes of memory'
            write(what)
            if k % 2: t.ok(e.free_blocks()[0] > min(left, 1200000) - 300000 and not e.notes, f'{what}: {e.free_blocks()[0]} left', True); e.give(); e.wait(1000); close_boxes(e)
            t.ok(e.get(f'/Music/{name}', f + '.back') and open(f + '.back', 'rb').read() == song + bytes(k), f'{what}: the song is not on the calculator', True); [os.path.exists(x) and os.unlink(x) for x in (f, f + '.back')]
            for _ in range(3): e.key('esc'); e.wait(500)
            go_home(e)
            if e.notes: break
        fresh('deleting'); mt('mdel', '::/Music/drive0.ogg.tns'); write('deleting'); [(e.key('esc'), e.wait(800)) for _ in range(3)]; go_home(e); t.ok('drive0' not in (x := e.cmd('ls /Music')) and 'drive1' in x, 'the deleted song is still there', True); t.ok(D.clean(), 'fsck.fat finds faults at the end')
        fresh('24 files'); mt('mmd', '::/Many'); f = os.path.join(WORK, t.tag + '.small')
        for k in range(24): open(f, 'wb').write(R.randbytes(1000 + k)); mt('mcopy', f, f'::/Many/small{k}.tns')
        os.unlink(f); write('24 files'); [(e.key('esc'), e.wait(800)) for _ in range(3)]; k = e.cmd('ls /Many').count('.tns')
        if t.ok(k == 24 and not e.notes, f'{k} of 24 files have arrived', True): how = R.sample(['list', 'dialog', 'menu', 'nothing'], 3); small_files(how[0], 'Keep'); e.notes or small_files(how[1], 'Keep'); e.notes or small_files(how[2], 'Delete')
    e.cmd('msc unplug', 'msc off', 'unplug'); e.wait(3000); bad, _ = e.heap(); t.ok(not bad, bad); go_home(e); open_ntune(e, s=s); e.wait(4000); t.ok(s.get('lib', 4) == n + t.n - 1, f'nTune has {s.get("lib", 4)} songs instead of {n + t.n - 1}', True)
    e.cmd('plug audio'); e.wait(900); e.key('5'); e.wait(3000); a = e.audio(); e.wait(2000); b = e.audio(); t.ok(s.byte('state') == PLAYING and b['packets'] - a['packets'] >= 1990 and b['gaps'] == a['gaps'], 'no music at the end', True); leave(e, s); to_corner(e, rest=2600); t.ok(s.byte('hud'), 'no panel at the end', True)
D.done()
t.done(f'the computer waits {max(silent, default=0)} ms at most, and has read the drive again {rereads} times; meanwhile: ' + ', '.join(f'{v} {k}' for k, v in sorted(did.items())))
