"""nDrive's other mode, a USB drive, as a computer sees it: what drive.py and pulled.py share. Needs mtools and dosfstools."""
from common import *
from mkstates import add_ndrive
import shutil, subprocess
if not shutil.which('mcopy') or not shutil.which('fsck.fat'): sys.exit('needs mtools and dosfstools')
def drive_state(which):
    """the name of a state with nDrive in that mode, nTune before it (ntnd) or after it (nd): the settings are there first, then the two programs"""
    name = 'drive_' + which; cfg = os.path.join(WORK, name + '.cfg')
    def make():
        with open(cfg, 'w') as f: f.write('notify=on\nmode=drive\nroot=documents\n')
        with start('base', 150, 'mk_' + name) as e:
            e.wait(1000); ok = e.put(cfg, '/ndless/ndrive.cfg.tns'); e.wait(1000)
            if which == 'nd': ok = add_ndrive(e) and ok
            ok = install(e) and ok; e.key('enter'); e.wait(9000); s = ntune_syms(e); leave(e, s)
            if which == 'ntnd': ok = add_ndrive(e) and ok
            e.cmd('unplug'); e.wait(2000); open_ntune(e, s=s); e.wait(1500); e.cmd('plug audio'); e.wait(500); e.key('enter'); e.wait(3000); e.key('5'); e.wait(600); ok = ok and s.byte('state') == PAUSED; leave(e, s); e.cmd('plug none'); e.wait(1500); e.cmd('portoff'); os.unlink(cfg)
            with open(state_file(name) + '.build', 'w') as f: f.write(build_id())
            ok and not e.notes and e.snap(state_file(name)) or sys.exit(f'no such calculator: {ok} {e.notes[:2]}')
    made(name, make); return name
class Drive:
    """what the computer has of the drive is in the file IMG, and in IMG.before what it was when it was read, or last written"""
    def __init__(self, e, img): self.e, self.img, self.total = e, img, 0
    def attach(self):
        """a computer finds it: its size in sectors, or 0"""
        r = self.e.cmd('msc attach2'); m = re.findall(r'\[msc sectors (\d+)\]', r); self.total = int(m[-1]) if m and '[msc enumerated]' in r else 0; return self.total
    def mt(self, cmd, *args): return subprocess.run([cmd, '-i', self.img + '@@1048576', *args], capture_output=True, text=True, env={**os.environ, 'MTOOLS_SKIP_CHECK': '1'})
    def ranges(self, how, secs):
        out = []
        for x in sorted(secs):
            if out and sum(out[-1]) == x: out[-1][1] += 1
            else: out.append([x, 1])
        img, m = self.img, self.img + '.map'
        if how == 'write':                                      # files of their own, with only what is written in them: when the emulator goes back in time the computer does the same once more
            img = f'{self.img}.w{self.e.n}'; m = img + '.map'
            with open(self.img, 'rb') as f, open(img, 'wb') as g:
                for a, n in out: f.seek(a * 512); g.seek(a * 512); g.write(f.read(n * 512))
        with open(m, 'w') as f: f.writelines(f'{a} {n}\n' for a, n in out)
        r = self.e.cmd(f'msc {how}map {m} {img}')
        if how == 'write': self.e.spend(img); self.e.spend(m)
        return r
    def read(self, total=0):
        """what a computer reads of it: the boot sector, the FATs, the root folder, every cluster in use"""
        self.total = total or self.total
        with open(self.img, 'wb') as f: f.truncate(self.total * 512)
        ok = '0 failures' in self.ranges('read', [0, 2048])
        with open(self.img, 'rb') as f: f.seek(2048 * 512); b = f.read(512)
        per = b[13]; rsvd, nfat, roots, _, size = struct.unpack_from('<HBHHxH', b, 14); first = 2048 + rsvd + nfat * size + roots * 32 // 512
        ok = '0 failures' in self.ranges('read', range(2048, first)) and ok
        with open(self.img, 'rb') as f: f.seek((2048 + rsvd) * 512); fat = f.read(size * 512)
        return '0 failures' in self.ranges('read', [first + (c - 2) * per + k for c in range(2, len(fat) // 2) if struct.unpack_from('<H', fat, 2 * c)[0] not in (0, 0xfff7) for k in range(per)]) and ok
    def clean(self):
        """has fsck.fat nothing to say?"""
        with open(self.img, 'rb') as f, open(self.img + '.part', 'wb') as g: f.seek(1 << 20); shutil.copyfileobj(f, g)
        r = subprocess.run(['fsck.fat', '-n', self.img + '.part'], capture_output=True, text=True); os.unlink(self.img + '.part'); self.faults = r.stdout if r.returncode else ''; return r.returncode == 0
    def keep(self): shutil.copy(self.img, self.img + '.before')
    def changed(self):
        """the sectors that have been changed since keep()"""
        with open(self.img + '.before', 'rb') as f: a = f.read()
        with open(self.img, 'rb') as f: b = f.read()
        return [k for k in range(len(a) // 512) if a[k * 512:k * 512 + 512] != b[k * 512:k * 512 + 512]]
    def done(self): [os.path.exists(self.img + x) and os.unlink(self.img + x) for x in ('', '.before', '.map', '.part')]
