#!/usr/bin/env python3
"""This build is copied to a calculator on which another one is resident, and opened: a
message says what to do, nothing else happens. OTHER_BUILD: the directory of that other
build (ntune.tns)."""
from common import *
from PIL import ImageChops
other = os.environ.get('OTHER_BUILD'); t = Test(__doc__)
if not other: print('ok   version: skipped, no OTHER_BUILD'); sys.exit(0)
changed = lambda a, b: ImageChops.difference(a, b).convert('L').point(lambda v: 255 if v > 24 else 0).histogram()[255]
with t.emu('base' if t.start == 'music' else 'nd', syms=False) as e:
    e.wait(700); install(e, os.path.join(other, 'ntune.tns')); e.key('enter'); e.wait(9000)
    e.cmd('plug audio'); e.wait(500); e.key('enter'); e.wait(3000); e.key('5'); e.wait(500)
    for _ in range(3): e.key('esc'); e.wait(500)
    go_home(e); e.cmd('plug none'); e.wait(4000); e.cmd('portoff'); t.ok(install(e), 'cannot copy it')
    for how in ('from the message', 'from the files'):
        if how == 'from the message': e.key('enter')
        else: t.ok(open_ntune(e), 'not found in the files')
        e.wait(4000); a = e.image(); e.key('enter'); e.wait(1500); b = e.image()
        if not t.ok(changed(a, b) > 2500, f'no message, opened {how} ({changed(a, b)} pixels)'): t.pics += [a, b]
        t.ok(go_home(e), 'TI-OS does not go on', True)
t.done()
