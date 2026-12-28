#!/usr/bin/env python3
"""Ndless r2023's installer does not note that it has run. If its document is still open when its timer fires again it installs Ndless a
second time, and every program in /ndless/startup is started again. nTune must stay silent then, go on working and be in front of
Ndless's hook again; also when another version of it lies there as well: a message box in that moment would crash Ndless."""
from common import *
t = Test(__doc__, start='nd'); other = os.environ.get('OTHER_BUILD'); FOPEN = 0x10423cdc; S = os.path.join(WORK, t.tag + '.snap'); runs = []
def path(l): return b''.join(struct.pack('<I', int(x, 16)) for x in re.findall(r' ([0-9a-f]{8})(?=[ \]])', l.split('task=')[1])).split(b'\0')[0].decode('latin1')
def started(files):
    e = Emu(None, cwd=KIT, mhz=t.mhz, args=['--synaptics'] if t.pad == 'synaptics' else [], log=os.path.join(WORK, 'logs', t.tag + '.log')); t.e = e; e.wait(20000); [(e.key('enter'), e.wait(3000)) for _ in range(3)]
    e.cmd('mkdir /ndless', 'mkdir /ndless/startup')
    for f, name in files: e.put(f, f'/ndless/startup/{name}.tns'); e.wait(500)
    for f in ('ndless_resources.tns', 'ndless_installer_4.5.5-6.2.0-6.4.0.tns'): e.put(os.path.join(KIT, f), '/ndless/' + f); e.wait(2500)
    e.key('enter'); e.wait(3000); e.snap(S); e.quit(); n = 0
    for w in (1600, 1350, 1850, 1100, 1000, 1500):              # when it is pressed decides whether the installer's timer comes first
        if n > 1: break
        e = t.e = Emu(S, cwd=KIT, mhz=t.mhz, log=os.path.join(WORK, 'logs', t.tag + '.log')); e.wait(w); e.cmd(f'tp {FOPEN:x} fopen 16'); n0 = len(e.out); e.key('enter'); e.wait(12000); e.cmd(f'tpoff {FOPEN:x}')
        n = sum('startup/ntune.tns' in path(l) for l in e.out[n0:] if l.startswith('[tp fopen'))
        if n < 2: e.quit()
    runs.append(n); return e
def over(e, s=None):
    for n in e.notes[:5]: t.ok(False, explain(n, s) if s else n)
    e.quit()
e = started([(NDRIVE, 'ndrive'), (TNS, 'ntune')]); s = ntune_syms(e); t.ok(runs[-1] > 1, 'Ndless has started everything only once: the test proves nothing')
t.ok(not s.byte('ui_active') and s.byte('state') == STOPPED and s.get('lib', 4) == 0, 'not silent, or songs from nowhere', True)
e.cmd('rm /ndless/ndless_resources.tns', 'unplug'); e.wait(3000); e.key('esc'); e.wait(800); t.ok(go_home(e), 'no home screen', True); e.wait(1000); t.ok(in_front(e, s), "not in front of Ndless's hook")
e.cmd('mkdir /Music', 'mkdir /ntune'); e.put(os.path.join(MUSIC, 'b1.ogg'), '/Music/b1.ogg.tns'); e.wait(500); e.put(TNS, '/ntune/ntune.tns'); e.wait(1500); e.cmd('unplug'); e.wait(2500); e.key('enter'); e.wait(4000); t.ok(s.byte('ui_active'), 'a copy does not open the one that runs', True); leave(e, s)
open_ntune(e, press=False); e.key('enter'); e.wait(700); t.ok(s.byte('ui_active'), 'not quick the second time', True); e.cmd('plug audio'); e.wait(300); e.key('enter'); e.wait(3500); t.ok(s.get('lib', 4) == 1, 'the new song is not there'); t.ok(s.byte('state') == PLAYING, 'it does not play', True); leave(e, s)
e.key('2'); e.wait(1500); e.key('e'); e.wait(700); e.key('right'); e.wait(900); e.key('down'); e.wait(500); a = e.image(); e.key('enter'); e.wait(5000); t.ok(not row_now(e) and not is_home(e.image()) and s.byte('state') == PLAYING, 'a document of TI-OS does not open', True); over(e, s)
if other:                                                       # the other version comes first
    e = started([(NDRIVE, 'ndrive'), (os.path.join(other, 'ntune.tns'), 'antune'), (TNS, 'ntune')]); e.key('esc'); e.wait(1500); e.key('esc'); e.wait(1500); e.key('esc'); e.wait(1500); t.ok(go_home(e), 'another version there: no home screen', True); over(e)
t.done(f'Ndless started nTune {" and ".join(map(str, runs))} times')
