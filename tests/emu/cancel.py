#!/usr/bin/env python3
"""A copy is cancelled on the computer, at any moment, to the calculator or from it: through nDrive's MTP device, with the request that Windows and libmtp send
for it or without, and in the middle of a command to its USB drive, after which computers reset the port. What the computer asks for next is answered soon and
rightly, no piece of a file stays behind, the other files are as they were, and TI-OS goes on."""
from common import *
import hashlib, shutil
t = Test(__doc__, mhz=Real(), n=16, song='light'); R = t.R; did = {}; took = []; md5 = lambda b: hashlib.md5(b or b'').hexdigest()
if t.start == 'music': sys.exit('needs nDrive')
def alive(e, where):
    h = e.hits({'get_event': 0x102ffea8}, 1500); t.ok(h['get_event'], f'{where}: TI-OS stands still', True); bad, _ = e.heap(); t.ok(not bad and not e.notes, f'{where}: {bad or e.notes[:1]}')
with t.emu() as (e, s):
    e.cmd('plug none'); e.wait(1500); e.cmd('portoff'); e.wait(300); e.cmd('ls /'); m = Mtp(e); t.ok(m.open(), 'nDrive does not answer'); music = m.ls(m.ls()['documents'][0])['Music'][0]; L = m.ls(music); wav = L['exact.wav.tns']; want = md5(m.download(wav[0])); names = set(L)
    for n in range(t.n):
        way, tell, ms, pause = R.choice(['up', 'down']), R.random() < 0.6, R.choice([0, 5, 30, 100, 300, 1000, 2500]), R.choice([0, 0, 20, 300, 2000, 7000]); where = f'round {n}, {way}, cancelled after {ms} ms{", told so" if tell else ""}, {pause} ms pause'
        name, data = f'new{n}.tns', R.randbytes(R.choice([700, 40000, 3000000]) + R.randrange(600))
        if way == 'up': m.begin_upload(music, name, data)
        else: m.begin_download(wav[0])
        e.wait(ms); busy = e.busy(); e.cmd('msc cancel'); e.meanwhile(False); did[way] = did.get(way, 0) + busy
        if tell: e.cmd('msc ctrl 21 64 0 1 6')
        e.wait(pause); m.tid += R.choice([0, 0, 1]); t0 = e.now(); L = m.ls(music); took.append(e.now() - t0)
        if not t.ok(L is not None and names <= set(L), f'{where}: the next command gives {sorted(L) if L else L}', True): break
        t.ok(took[-1] < 3000, f'{where}: {took[-1]:.0f} ms until the next answer'); t.ok(name not in L or L[name][1] == len(data) and not busy, f'{where}: a piece of the file is there, {L.get(name)} of {len(data)} bytes')
        if n % 4 == 3:
            t.ok(m.upload(music, 'whole.tns', data) == 0x2001 and md5(m.download(m.ls(music)['whole.tns'][0])) == md5(data), f'{where}: a whole file does not arrive as it was', True); t.ok(m.delete(m.ls(music)['whole.tns'][0]) == 0x2001, f'{where}: deleting'); t.ok(md5(m.download(wav[0])) == want, f'{where}: another file has changed')
        alive(e, where)
        if e.notes: break
    e.cmd('msc unplug', 'msc off', 'unplug'); e.wait(2500); close_boxes(e); alive(e, 'at the end')
if t.start in ('nd', 'ntnd') and shutil.which('mcopy') and shutil.which('fsck.fat'):
    from usbdrive import Drive, drive_state
    with t.emu(drive_state(t.start)) as (e, s):
        D = Drive(e, os.path.join(WORK, t.tag + '.disk')); f = os.path.join(WORK, t.tag + '.copy'); e.cmd('ls /')
        if t.ok(D.attach() and D.read() and D.clean(), 'no drive', True):
            with open(D.img, 'rb') as g: first = md5(g.read())
            for n in range(t.n // 2):
                way, ms = R.choice(['read', 'write']), R.choice([0, 3, 30, 300, 1500]); where = f'drive, round {n}, {way}, cancelled after {ms} ms'; data = R.randbytes(1200000); did['drive, ' + way] = did.get('drive, ' + way, 0) + 1
                if way == 'write':
                    with open(f, 'wb') as g: g.write(data)
                    D.keep(); t.ok(D.mt('mcopy', '-o', f, '::/Music/new.tns').returncode == 0, 'mcopy'); c = D.changed(); e.meanwhile(True); D.ranges('write', c)
                else: e.meanwhile(True); D.ranges('read', range(4096, 24000))
                e.wait(ms); e.cmd('msc cancel'); e.meanwhile(False); e.wait(R.choice([0, 100, 1000])); r = e.cmd('msc portreset')
                if not t.ok('[msc enumerated]' in r, f'{where}: the calculator does not come back', True): break
                t.ok('status=1' not in r, f'{where}: after a mere reset of the port the computer hears that the medium has changed, and gives its copy up')
                if way == 'write':                                  # the computer tries once more
                    e.wait(300); t0 = e.now(); t.ok('0 failures' in D.ranges('write', c), f'{where}: writing again', True); e.wait(6000); got = e.get('/Music/new.tns', f) and md5(open(f, 'rb').read()); t.ok(got == md5(data), f'{where}: the file is not as it was written', True)
                D.attach(); t.ok(D.read() and D.clean(), f'{where}: reading it all', True); t.ok(D.mt('mcopy', '-n', '-o', '::/Music/exact.wav.tns', f).returncode == 0 and md5(open(f, 'rb').read()) == want, f'{where}: another file has changed', True); alive(e, where)
                if e.notes: break
        D.done()
        if os.path.exists(f): os.unlink(f)
t.done(f'{", ".join(f"{v} {k}" for k, v in sorted(did.items()))}; the next answer after {min(took):.0f} to {max(took):.0f} ms')
