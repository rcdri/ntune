#!/usr/bin/env python3
"""nTune in /ndless/startup: it starts silently, shows nothing, and opens, plays and answers
the corner later; also after an nDrive that started the same way."""
from common import *
t = Test(__doc__)
def startup_flag(e):
    """Ndless's own "running the startup programs" byte: what nl_isstartup() (4th extension call) returns"""
    a = 0x11400000; d = e.mem(a, 0x1c00000); at = lambda x: struct.unpack_from('<I', d, x - a)[0] if a <= x < a + len(d) - 4 and not x & 3 else 0; f = -4
    while (f := d.find(bytes.fromhex('04309fe50000d3e51eff2fe1'), f + 4)) >= 0:                    # return that byte;
        k = -4
        while (k := d.find(struct.pack('<I', a + f), k + 4)) >= 0:                                  # a table with this function, and 8 further one that returns a word
            g = at(a + k + 32)
            if not k & 3 and at(g) == 0xe59f3004 and at(g + 4) == 0xe5930000: return at(a + f + 12)
    raise Exception('Ndless not recognized')
for nd in (False, True) if NDRIVE else (False,):
    with t.emu('base', syms=False) as e:
        e.wait(700); go_home(e); f = startup_flag(e); flag = lambda on: e.poke(f & ~3, e.peek(f & ~3) & ~(0xff << 8 * (f & 3)) | on << 8 * (f & 3))
        flag(1)
        if nd: e.put(NDRIVE, '/ndless/ndrive.tns'); e.wait(1500); e.cmd('unplug'); e.wait(2500); e.key('enter'); e.wait(6000)
        t.ok(install(e), 'cannot copy ntune.tns'); e.key('enter'); e.wait(5000); s = ntune_syms(e); flag(0); tag = 'after nDrive: ' if nd else ''
        t.ok(not s.byte('ui_active') and s.byte('state') == STOPPED and s.get('lib', 4) == 6, tag + 'not silent, or no library', True)
        t.ok(go_home(e), tag + 'TI-OS does not go on', True); to_corner(e, rest=2600); t.ok(not s.byte('hud'), tag + 'a panel with nothing loaded', True)
        e.cmd('plug audio'); e.wait(300); t.ok(open_ntune(e, s=s), tag + 'not found'); e.wait(2500); t.ok(s.byte('ui_active'), tag + 'does not open', True)
        e.key('enter'); e.wait(4000); t.ok(s.byte('state') == PLAYING, tag + 'does not play', True); leave(e, s); to_corner(e, rest=2600); t.ok(s.byte('hud'), tag + 'no panel while playing', True)
t.done()
