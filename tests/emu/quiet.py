#!/usr/bin/env python3
"""While nTune plays nothing of TI-OS's writes to the USB controller, switches its power or
the charger; afterwards TI-OS's USB driver is back at its normal looks at the port. (After
a computer has been there TI-OS leaves them out, with nTune or without.)"""
from common import *
t = Test(__doc__, n=2)
with t.emu() as (e, s):
    go_home(e)
    pins = [f'tp {s.addr(n):x} {n} 0' for n in ('chg_pin17', 'chg_pin16', 'chg_pin4')]
    def look(ms):
        """what TI-OS does in the next ms: writes to the controller, power cycles, charger calls, notifications"""
        r = e.cmd(*pins, 'tp 100fb928 publish 0', 'iotrace B0000000 FFFFF000 20000 10000000 FF000000', f'wait {ms}', 'iotrace 0 0 0', 'tpoff')
        return (len(re.findall(r'^\[io [\d.]+ w', r, re.M)), len(re.findall(r'USB controller power off', r)), len(re.findall(r'tp chg_', r)),
                [x for x in re.findall(r'tp publish [\d.]+ r0=(\w+)', r) if x != '110007'])
    def playing():
        l = look(8000); t.ok(s.byte('state') == PLAYING and l == (0, 0, 0, []), f'while playing (state {s.get("state")}): {l}')
    playing()
    for k in range(t.n):
        e.cmd('plug none'); e.wait(2500); l = look(8000); t.ok((4 <= l[1] <= 7 or k) and l[2] == 0, f'after the earphones: {l}')
        e.cmd('portoff'); t.ok('[ls end]' in e.cmd('ls /'), 'a computer does not find the calculator'); e.wait(3000); e.cmd('unplug'); e.wait(1000)
        e.cmd('plug audio'); e.wait(300 + 370 * k); open_ntune(e, s=s); e.wait(1500)
        if s.byte('state') != PLAYING: e.key('5')
        e.wait(1500); playing(); leave(e, s)
    t.ok(e.audio()['gaps'] == 0, 'gaps in the music')
t.done()
