#!/usr/bin/env python3
"""The user works in TI-OS's file list while a computer copies files through nDrive (as MTP device, and every third time as USB drive): he types a name (Rename, New Folder) and goes on typing, or
has just finished it, when TI-OS works for a moment with the list it has; he has cut or copied a folder, or a file, and not pasted it yet; he is asked whether to delete it; or holds it with the pointer.
Nothing crashes, his name is what he typed, nothing that he has cut is lost, and nDrive's "Document Received" comes in the end. (The nDrive before made the list anew under him: what had been cut, and was in
TI-OS's memory only, was gone, a name ended early, and in the moment after a name TI-OS crashed.)"""
from common import *
import shutil
t = Test(__doc__, mhz=Real(), n=18, song='light'); R = t.R
if t.start == 'music': sys.exit('there is no nDrive on this calculator')
drive = t.start in ('nd', 'ntnd') and shutil.which('mcopy') and shutil.which('fsck.fat')
if drive: from usbdrive import Drive, drive_state
WHAT = ['rename', 'new folder', 'cut', 'done: rename', 'copy', 'done: new folder', 'delete', 'hold', 'cut a file']
def tree(e, at='', depth=0):
    """all that TI's own link lists: name -> size, -1 for a folder"""
    out = {}
    for l in e.cmd(f'ls {at or "/"}').splitlines():
        if not l.startswith('  ') or ' ' in l.strip().rsplit(' ', 1)[0]: continue               # (the emulator's commands take no name with a space in it)
        name, size = l.split(); p = f'{at}/{name.rstrip("/")}'; out[p] = -1 if name.endswith('/') else int(size)
        if out[p] < 0 and depth < 3: out.update(tree(e, p, depth + 1))
    return out
def songs(T, name): return [(p, tuple(sorted(T[q] for q in T if q.startswith(p + '/')))) for p in T if T[p] < 0 and p.endswith('/' + name)]
for n in range(t.n):
    what = WHAT[n % len(WHAT)]; usb = drive and n % 3 == 2; where = f'{n}: {what}, {"USB drive" if usb else "MTP"}'
    with t.emu(drive_state(t.start) if usb else None) as (e, s):
        leave(e, s); e.cmd('plug none'); e.wait(1500); e.cmd('portoff'); e.wait(300); T0 = tree(e); size = R.choice([3000, 20000, 200000]); data = os.urandom(size)
        if usb:
            D = Drive(e, os.path.join(WORK, t.tag + '.disk')); f = os.path.join(WORK, t.tag + '.file'); open(f, 'wb').write(data)
            if not t.ok(D.attach() and D.read(), f'{where}: the drive is not there', True): continue
            D.keep()
            def arrive(): t.ok(D.mt('mcopy', '-n', '-o', f, '::/Music/came.ogg').returncode == 0 and '0 failures' in D.ranges('write', D.changed()), f'{where}: the drive takes no file')
        else:
            m = Mtp(e)
            if not t.ok(m.open(), f'{where}: nDrive does not answer', True): continue
            mus = m.ls(m.ls()['documents'][0])['Music'][0]
            def arrive(): t.ok(m.upload(mus, 'came.ogg', data) == 0x2001, f'{where}: the file does not arrive')
        e.key('2'); e.wait(2500); e.key('m'); e.wait(500); e.key('right'); e.wait(900); e.key('down'); e.wait(400); came = 0; act = what.split(': ')[-1]           # the folder NightBus, in Music
        def box():
            """is the message there? Then away with it"""
            if not received(e.image()): return 0
            e.key('esc'); e.wait(700); return 1
        if act == 'cut a file': e.key('right'); e.wait(900); e.key('down'); e.wait(400)
        if act in ('rename', 'new folder'):
            e.key('menu'); e.wait(700); e.key('2' if act == 'rename' else '1'); e.wait(900)
            if what == act:                                     # while he types
                e.key('q'); e.wait(200); arrive(); e.wait(R.choice([2500, 4500])); t.ok(not received(e.image()), f'{where}: a message on top of the name he types', True); e.key('z'); e.wait(300)
            else:                                               # when he has just finished; nDrive waits 1.2 s (MTP), 1.5 s (drive) after the last thing the computer has done
                e.key('q'); e.wait(200); e.key('z'); e.wait(300); arrive(); e.wait(R.randint(0, 1700))
            e.key('enter')
        elif act == 'delete': e.key('del'); e.wait(900); arrive(); e.wait(3500); t.ok(not received(e.image()), f'{where}: a message on top of the question', True); e.key('enter'); e.wait(900); e.key('left'); e.wait(300); e.key('enter')
        elif act == 'hold': e.wake(); e.move_to(60, 163); e.wait(200); e.finger([(0, 1164, 845), (1500, 1164, 845)], click=[(60, 1500)], lift=False); arrive(); e.wait(3500); e.finger([(0, 1164, 845), (200, 1164, 700)], click=[(0, 100)])
        else:
            e.chord('ctrl', 'menu'); e.wait(900); e.key('4' if act == 'copy' else '3'); e.wait(1500); arrive(); e.wait(3500); came += box(); [(e.key('up'), e.wait(250)) for _ in range(R.choice([0, 1, 7]))]
            e.chord('ctrl', 'menu'); e.wait(900); e.key('5'); e.wait(1500)
        for _ in range(24):                                     # the message comes in the end
            e.wait(250); came += box()
            if came: break
        if not t.ok(not e.notes, f'{where}: a crash', True): continue
        t.ok(came, f'{where}: no "Document Received"', True); e.wait(3000); came += box()
        for _ in range(8):
            if e.peek(0x113c66d0): e.key('esc'); e.wait(700)    # (TI-OS asks whether to replace what is there: not that)
        T1 = tree(e)
        if usb: D.done()
        p = '/Music/'; got = T1.get(p + 'came.ogg', T1.get(p + 'came.ogg.tns')); t.ok(got == size, f'{where}: the file that has been copied is not there: {got} of {size}')
        if act == 'rename': t.ok(p + 'qz' in T1 and p + 'NightBus' not in T1, f'{where}: the folder has another name: {[x for x in T1 if x.startswith(p) and x.count("/") == 2]}', True)
        elif act == 'new folder': t.ok(any(x.endswith('/qz') for x in T1), f'{where}: his folder is not there: {[x for x in T1 if T1[x] < 0]}', True)
        elif act == 'delete': t.ok(p + 'NightBus' not in T1, f'{where}: it is still there', True)
        elif act != 'cut a file':
            a, b = songs(T0, 'NightBus')[0][1], [x[1] for x in songs(T1, 'NightBus')]; t.ok(a in b, f'{where}: the folder is not what it was: {b}, not {a}', True)
        left = lambda T: sorted(x for q, x in T.items() if x > 0 and 'NspireLogs' not in q and 'came.ogg' not in q); a, b = left(T0), left(T1)
        for x in b: x in a and a.remove(x)
        t.ok(not a or act == 'delete' and len(a) == 2, f'{where}: files are gone, of {a} bytes', True)
        go_home(e); close_boxes(e); go_home(e); t.ok(not e.notes and is_home(e.image()), f'{where}: TI-OS does not go home', True); bad, k = e.heap(); t.ok(not bad, bad)
t.done(f'{t.n} files')
