"""What nTune's emulator tests share: where things are, the states they start from,
opening nTune, going to the corner, and telling what failed.

Environment:
  NSPIRE_EMU   the emu directory of the nspire-kit (fbctl, emu.py, calc/); default ~/nspire/emu
  NTUNE_BUILD  the build to test (ntune.tns and ntune.elf); default ../../build
  NDRIVE       ndrive.tns, for the tests with nDrive
  NTHEME       nTheme.tns: the calculator in daily use (--start used) has it too
  NTUNE_WORK   snapshots, logs and pictures; default /tmp/ntune-tests
  NTUNE_PAD    captivate (default) or synaptics: the calculator's touchpad, see --pad"""
import argparse, fcntl, hashlib, inspect, os, random, re, struct, sys, time
HERE = os.path.dirname(os.path.abspath(__file__))
KIT = os.environ.get('NSPIRE_EMU', os.path.expanduser('~/nspire/emu'))
sys.path.insert(0, KIT)
if not os.path.exists(os.path.join(KIT, 'emu.py')): sys.exit(f'no emu.py in {KIT}: install the nspire-kit, or set NSPIRE_EMU to its emu directory')
from emu import *
from mtp import Mtp, ALL
from newcalc import open_installer
import why
WORK = os.environ.get('NTUNE_WORK', '/tmp/ntune-tests')
BUILD = os.path.abspath(os.environ.get('NTUNE_BUILD', os.path.join(HERE, '..', '..', 'build')))
NDRIVE, NTHEME = os.environ.get('NDRIVE'), os.environ.get('NTHEME')
TNS, ELF = os.path.join(BUILD, 'ntune.tns'), os.path.join(BUILD, 'ntune.elf')
for d in ('', 'logs', 'pics', 'music'): os.makedirs(os.path.join(WORK, d), exist_ok=True)
MUSIC = os.path.join(WORK, 'music')
STOPPED, PLAYING, PAUSED = 0, 1, 2
INSTALLER = 'ndless_resources.tns', 'ndless_installer_4.5.5-6.2.0-6.4.0.tns'

PAD = os.environ.get('NTUNE_PAD', 'captivate')
def state_file(name): return os.path.join(WORK, name + ('_syn' if PAD == 'synaptics' else '') + '.snap')
def made(name, make):
    """a state only one test needs: made when it is not there, or has another build of nTune or nDrive in it, by one process at a time"""
    p = state_file(name)
    with open(p + '.lock', 'w') as f:
        fcntl.flock(f, fcntl.LOCK_EX)
        if os.path.exists(p) and os.path.exists(p + '.build') and open(p + '.build').read() != build_id(): os.unlink(p)
        if not os.path.exists(p): make()
class Real(int):
    """--mhz real: a calculator with its caches and storage as measured, about as fast as this many simple MHz"""
    def __new__(cls): return int.__new__(cls, 200)
    def __format__(self, f): return 'real'
    __str__ = __repr__ = lambda self: 'real'
def speed(s): return Real() if s == 'real' else int(s)
def build_id():
    """nTune, nDrive and nTheme: a state has all of them in it"""
    h = hashlib.md5()
    for p in (TNS, NDRIVE, NTHEME):
        if p and os.path.exists(p):
            with open(p, 'rb') as f: h.update(f.read())
    return h.hexdigest()
CAN_PARK = 'park' in inspect.signature(Emu.__init__).parameters          # copies to go back to, see why.py: the kit has them since December 24
def start(name, mhz=396, log='run'):
    made_with = state_file(name) + '.build'                     # they are in the snapshot: not another nTune than its .elf here
    if os.path.exists(made_with) and open(made_with).read() != build_id(): sys.exit(f'{name}: that state has another build of nTune, nDrive or nTheme in it, make it again: mkstates.py')
    real = isinstance(mhz, Real); return Emu(state_file(name), cwd=KIT, mhz=None if real else mhz, real=real, log=os.path.join(WORK, 'logs', log + '.log'), **({'park': 5} if CAN_PARK else {}))

# ---------------------------------------------------------------- nTune in memory
def ntune_syms(e, elf=ELF):
    """opening nTune again loads a second copy that only calls the first: take the one that is set up"""
    def ok(ready):
        def check(s, b, ram):
            a, r = b + s.s['own'] - RAM0, b + s.s['ready'] - RAM0                   # nLayer's HubApp: + 4 the program's id
            return 0 <= min(a, r) and max(a, r) < len(ram) - 8 and struct.unpack_from('<I', ram, a + 4)[0] == 0x6e54756e and (not ready or ram[r] == 1)
        return check
    try: return Syms(e, elf, '---- ntune usb open ----', ok(True))
    except Exception: return Syms(e, elf, '---- ntune usb open ----', ok(False))
REPEAT = 9                                                      # pcfg.repeat: 0 off, 1 all, 2 one
def ntune_log(e, s): return e.mem(s.addr('logbuf'), 24576).split(b'\0')[0].decode('latin1')

# ---------------------------------------------------------------- finding one's way in TI-OS
# in TI's colours and in those that nTheme can choose
ACCENTS = (32, 121, 205), (211, 47, 47), (247, 130, 27), (242, 183, 5), (46, 158, 68), (126, 87, 194), (224, 85, 154)
def like(p, c, far=26): return all(abs(a - b) < far for a, b in zip(p[:3], c))
def accent(p): return any(like(p, c) for c in ACCENTS)
def is_home(im):
    """three of its icons, one after the other: the chosen one is larger, and moves the others"""
    x = 100
    for c in ((0, 165, 156), (197, 76, 156), (148, 202, 32)):
        while x < 310 and not like(im.getpixel((x, 174)), c, 12): x += 1
    return x < 310
def dialog(im, points):
    """is one plain area there, as light or as dark as TI-OS's dialogs are?"""
    c = [im.getpixel(p)[:3] for p in points]; return (min(c[0]) > 240 or like(c[0], (24, 28, 24), 10)) and all(like(x, c[0], 8) for x in c)
def go_home(e):
    for _ in range(4):
        if is_home(e.image()): return True
        e.key('on'); e.wait(1200)
    return is_home(e.image())
def selected_row(im):
    """the highlighted row of TI-OS's file list: (y, x where the name starts, the name's shape)"""
    px = im.load(); rows = [y for y in range(42, 240) if all(accent(px[x, y]) for x in (200, 210, 220, 226))]
    if len(rows) < 10: return None
    y0, y1 = rows[0], rows[-1]; bg = px[215, (y0 + y1) // 2]; half = sum(255 - c for c in bg[:3]) * 200 // 407
    ink = [[sum(abs(a - b) for a, b in zip(px[x, y][:3], bg[:3])) > half for x in range(31, 150)] for y in range(y0, y1 + 1)]
    cols = [i for i in range(len(ink[0])) if any(r[i] for r in ink)]; lines = [j for j, r in enumerate(ink) if any(r)]
    if not cols: return None
    return y0, 31 + cols[0], tuple(''.join('#' if v else '.' for v in ink[j][cols[0]:cols[-1] + 1]) for j in range(lines[0], lines[-1] + 1))
NAME = tuple(open(os.path.join(HERE, 'ntune_row.txt')).read().split())          # "ntune" as TI-OS writes it
def is_ntune(row):
    if not row or len(row[2]) != len(NAME) or len(row[2][0]) != len(NAME[0]): return False
    return sum(a != b for r, s in zip(row[2], NAME) for a, b in zip(r, s)) < 12
def row_now(e):
    im = e.image(); return None if is_home(im) else selected_row(im)
def asks_to_save(im):
    """is TI-OS's "Do you want to save 'Unsaved Document'?" up, with Yes selected? It comes before any program opens"""
    return all(accent(im.getpixel(p)) for p in ((125, 142), (165, 156))) and dialog(im, ((60, 150), (180, 150), (200, 80)))
def open_ntune(e, press=True, s=None):
    """from anywhere in TI-OS: home, Browse, the ntune folder, ntune.tns; False if it was not found.
    With S, nTune's variables, it returns when nTune's screen is up."""
    if not go_home(e): return False
    e.key('2')
    for _ in range(60):                                 # TI-OS reads its folders: half a second, or many at 100 MHz
        e.wait(250)
        if row_now(e): break
    e.wait(400)
    for k in range(16):
        close_boxes(e)                                          # a computer has just been here, or there is little memory
        if k == 5: e.move_to(160, 12)                           # the arrow may lie on the name
        r = row_now(e)
        if is_ntune(r):
            if r[1] >= 35:                              # the file in the folder
                if press: e.key('enter')
                if press and s:
                    for i in range(600):
                        if s.byte('ui_active'): break
                        e.wait(20)
                        if i % 25 == 24 and asks_to_save(e.image()): e.key('tab'); e.wait(300); e.key('enter')         # No
                return True
            e.key('right'); e.wait(700)                 # the folder: this opens it if it is closed
        e.key('n')
        for _ in range(12):
            e.wait(250)
            if row_now(e) != r: break
        else: e.key('down'); e.wait(500)                # letters only search the level of the selected entry, and "My Documents" is alone on its own
    return False
def received(im):
    """is TI-OS's "Document Received" up? (Open, Go To or OK is selected)"""
    return sum(accent(im.getpixel((x, 150))) for x in (82, 138, 194)) == 1 and dialog(im, ((79, 72), (242, 72), (242, 168), (200, 100)))
def sent(im):
    """is TI-OS's "Document Sent" or "Document Deleted" up, with its OK? They come when TI's own link has done that"""
    return accent(im.getpixel((160, 146))) and dialog(im, ((120, 155), (200, 155), (120, 170), (200, 170), (160, 171)))
def warned(im):
    """is TI-OS's "Low Memory" up? None: yes, but its OK is not selected. (TI-OS does not have it in its count of open boxes, 0x113c66d0)"""
    if not dialog(im, ((22, 188), (296, 188), (296, 52), (240, 172), (120, 172))): return False
    frame, inside = [im.getpixel((x, 176)) for x in (135, 184)], [im.getpixel((x, 176)) for x in (140, 180)]
    return True if all(map(accent, inside)) else None if like(*frame, 3) and not like(frame[0], inside[0], 30) and like(*inside, 3) else False
def close_boxes(e):
    """those that come up by themselves; how many there were"""
    for n in range(4):
        im = e.image()
        if received(im) or sent(im): e.key('esc')
        elif (w := warned(im)) is not False: w or (e.key('tab'), e.wait(300)); e.key('enter')
        else: return n
        e.wait(700)
    return n
def ndrive_is(e):
    """what a computer finds: nDrive's 'mtp' or 'drive', or None"""
    m = re.search(r'\[ctrl st=0 len=\d+ (\w+)\]', e.cmd('msc ctrl 80 6 200 0 ff')); return ('drive' if '080650' in m[1] else 'mtp' if '060101' in m[1] else None) if m else None
def ndrive_options(e, s, drive, docs):
    """in its box (Ctrl+U, Options): USB drive or MTP device, My Documents or the whole calculator. The cable is put in again"""
    e.display_on() or (e.key('on'), e.wait(2500)); [(e.key('esc'), e.wait(500)) for _ in range(4)]; leave(e, s); close_boxes(e); e.chord('ctrl', 'u'); e.wait(1500)
    for second in (True, drive, docs): second and (e.key('tab'), e.wait(300)); e.key('enter'); e.wait(1200)
    e.wait(3000); e.cmd('msc unplug', 'msc off', 'unplug', 'plug none'); e.wait(1500); e.cmd('portoff'); e.wait(300); e.cmd('ls /')
def install(e, tns=TNS, unplug=True):
    """copy it like a computer does; "Document Received" is up afterwards, Open selected"""
    ok = e.put(tns, '/ntune/ntune.tns')
    for _ in range(80):
        e.wait(250)
        if received(e.image()): break
    else: ok = False
    e.wait(1000)
    if unplug: e.cmd('unplug'); e.wait(3000)
    return ok
def installed(im): return sum(1 for y in range(208, 236, 2) for x in range(60, 260, 2) if (p := im.getpixel((x, y)))[1] > 150 and p[0] < 110 and p[2] < 110) > 20
def wait_installed(e, most=60):
    """until Ndless says so, on the home screen or in its installer's document; then TI-OS gets some more time"""
    for _ in range(most * 10):
        e.wait(100)
        if installed(e.image()): e.wait(2500); return True
    return False
HOOK = 0x100281b0
def in_front(e, s):
    """does TI-OS ask nTune first when a document is to be opened that is not one of its own?"""
    return e.peek(HOOK) - s.addr('reopen_gates') in (0, 64, 128, 192)
def harmless(s, k):
    """K, a random key for nTune's screens, but no Enter in its settings: that can choose the silent output"""
    return 'down' if k in ('enter', 'right') and s.get('tab') == 3 else k
def leave(e, s=None):
    """out of nTune, to TI-OS's home screen"""
    for _ in range(6):
        if s and not s.byte('ui_active'): break
        e.key('esc'); e.wait(500)
    return go_home(e)
def in_hook(e, s, yes):
    """as if another program of nLayer's had the screen: nTune is not called then. Hub.screens"""
    if yes != getattr(e, 'other_screen', False): a = s.get('hub') + 28; e.poke(a, e.peek(a) + (1 if yes else -1)); e.other_screen = yes
def nested(e, s):
    """is somebody's event callback still running (nDrive's, with a dialog open, or nTune's screens)? Hub.depth"""
    return e.peek(s.get('hub') + 24) > 0

def to_corner(e, rest=0, tries=12):
    """push the pointer into the corner; REST: then let the finger lie there that long"""
    for _ in range(tries):
        x, y = e.tip()
        if x * x + y * y <= 9: break
        e.wake(); x, y = e.tip()
        e.finger([(0, 1700, 500), (320, 1700 - min(1500, 250 + x * 9), 500 + min(1100, 250 + y * 9))])
    if rest: e.finger([(0, 1000, 600), (120, 600, 950), (rest, 600, 950)])     # a push quick enough to wake a hidden pointer, on both pads
    return e.tip()

def rest(e, s, longest=9000):
    """The arrow is in the corner. A finger comes to rest there, and stays until the panel opens or has to be given up: ('ok', ms) after which it did;
    ('no', why) it could not, and nobody would expect it; ('MISSED', what) it should have come: the time (2 s) counts from when the arrow, or TI-OS's clock
    instead of it, shows there; the panel then opens as soon as TI-OS has time for it, that is when it asks for its next event"""
    dwell, t0 = s.get('ucfg', 8), e.now(); start = seen = due = own = first = loop = None; alive = turns = 0; x, y = e.tip(); log = []; why = ''
    if s.byte('hud'): return 'no', 'the panel is open'
    if x > 5 or y > 6: return 'no', 'the arrow is not there'
    if not s.get('heard_uid'): return 'no', 'nothing is loaded'
    def asked():                                                # how often has TI-OS asked for an event, or nTune's own loop come round?
        return turns if own else int(re.search(r'get_event hits (\d+)', e.cmd('tpstat'))[1])
    e.cmd('tpq 102ffea8 get_event'); e.finger([(0, 1000, 600), (120, 600, 950), (longest, 600, 950)], wait=False)
    while e.now() - t0 < longest:
        e.wait(10); now = e.now()
        if s.byte('hud'): break
        if not e.display_on(): why = 'the display is off'; due = None; break
        clock, other = e.peek(0x1148d1fc) == 7, e.peek(s.get('hub') + 28) > 0 and not s.byte('ui_active')
        if e.peek(0x1140a698) or clock and e.peek(0x113c4a90 + 8) and e.peek(0x113c4a90 + 12): seen = now; start = start or now
        elif start and now - seen > 500: start = None
        if not start: why = 'no pointer there'
        if s.byte('ui_active') != own: own = s.byte('ui_active'); due = None; first = own if first is None else first
        if own:
            other = s.byte('corner_fired')                      # nTune has been called; TI-OS still paints the window underneath
            if not first and not other and not s.byte('hud'): why = "nTune's screens have come back after the standby"; due = None; break
            if s.get('now') != loop: turns += 1; loop = s.get('now'); alive = now
            if s.byte('menu') or not other and now - alive > 400: start = None; why = "nTune's menu, or it is looking for earphones"
        if clock or other: why = 'TI-OS computes' if clock else "another program's screen"
        if not log or log[-1][1:] != (bool(start), clock, other): log.append((round(now - t0), bool(start), clock, other))
        if not start or now < start + dwell + 100 or clock or other: due = None
        elif not due: due = now, asked()
        elif asked() > due[1] + 3 and now > due[0] + (300 if own or not s.byte('os_asleep') else 6000): break         # (TI-OS has said that it goes to sleep: does it?)
        elif now > due[0] + 300: why = 'nTune is busy' if own else 'TI-OS is busy'
    else: due = None
    e.cmd('tpoff', 'tpclear'); e.finger([(0, 600, 950), (20, 600, 950)])
    if s.byte('hud'): return 'ok', round(now - (start or now))
    return ('MISSED', f'{round(now - start)} ms in the corner, (ms, pointer, clock, other program): {log[-6:]}') if due else ('no', why)

# ---------------------------------------------------------------- a test
class Test:
    """t = Test(__doc__, mhz=150): the usual options. t.ok() for every fact, t.done() at the end."""
    def __init__(self, doc, start='nd', mhz=396, seed=1, n=0, song='heavy'):
        global PAD
        p = argparse.ArgumentParser(description=doc, formatter_class=argparse.RawDescriptionHelpFormatter)
        p.add_argument('--start', default=start, choices=['music', 'nd', 'ntnd', 'used', 'dark'], help='nTune alone, after nDrive, before nDrive, or on a calculator in daily use, also with nTheme\'s dark mode (mkstates.py)')
        p.add_argument('--mhz', type=speed, default=mhz, help='the processor\'s speed, or "real": as measured on a calculator'); p.add_argument('--seed', type=int, default=seed); p.add_argument('-n', type=int, default=n, help='rounds')
        p.add_argument('--pad', default=PAD, choices=['captivate', 'synaptics'], help='the touchpad: of CX IIs from hardware revision AK, or of earlier ones')
        p.add_argument('--song', default=song, choices=['light', 'heavy'], help='what plays: a WAV file on repeat (three times as fast to emulate), or the queue from its first song, Vorbis')
        p.add_argument('--speed', type=int, choices=range(5), help="TI-OS's setting for the pointer: 0 slow, 2 normal, 4 fast"); p.add_argument('--tap', action='store_true', help='its "Enable tap-to-click", too')
        a = p.parse_args(); self.speed, self.tap = a.speed, a.tap; self.song = a.song; self.pad = PAD = a.pad; syn = '_syn' if PAD == 'synaptics' else ''
        self.start, self.mhz, self.seed, self.n = a.start, a.mhz, a.seed, a.n; self.real = isinstance(a.mhz, Real)
        self.name = os.path.basename(sys.argv[0])[:-3]; self.tag = f'{self.name}_{a.start}_{a.mhz}_{a.seed}{syn}{"" if a.speed is None else f"_speed{a.speed}"}{"_tap" if a.tap else ""}{"_light" if a.song == "light" else ""}'
        self.R = random.Random(a.seed); self.checks = self.bad = self.virtual = 0; self.pics = []; self.t0 = time.time(); self.text = []; self.explained = False
    def emu(self, state=None, syms=True):
        """with t.emu() as (e, s): nTune resident and playing (or STATE), its variables in s"""
        t = self
        class Run:
            def __enter__(r):
                r.e = start(state or ('light_' if t.song == 'light' else 'play_') + t.start, t.mhz, t.tag); r.t0 = r.e.now(); r.e.wait(300)
                if t.speed is not None: r.e.poke(0x113c4a70, r.e.peek(0x113c4a70) & ~0xffff | t.speed)                  # (osptr.c, OS_TOUCH_PARAMS)
                if t.tap: r.e.poke(0x113c4a78, r.e.peek(0x113c4a78) | 1)
                r.s = t.s = ntune_syms(r.e) if syms else None
                t.e = r.e
                return (r.e, r.s) if syms else r.e
            def __exit__(r, kind, x, tb):
                if kind is Ended: print('  ', str(x)[-600:])
                try: t.virtual += (r.e.now() - r.t0) / 1000
                except Exception: pass                          # the emulator is gone
                for n in r.e.notes[:5]: t.ok(False, explain(n, r.s) if r.s else n)
                r.e.quit()
        return Run()
    def cold_start(self, flash, before=lambda e: None):
        """the calculator in daily use is switched on with what its flash chip holds (saveflash): (e, s, seconds until Ndless has started
        everything). BEFORE(e): what a computer does before Ndless is there. With --start dark Ndless comes by itself."""
        t = self; real = isinstance(t.mhz, Real); log = lambda x: os.path.join(WORK, 'logs', t.tag + x + '.log')
        cold = lambda **k: Emu(None, cwd=KIT, args=['--flash', flash] + (['--synaptics'] if t.pad == 'synaptics' else []), log=log('_cold'), **k)
        if t.start == 'dark':
            e = t.e = cold(real=real, mhz=None if real else t.mhz); t.ok(wait_installed(e), 'Ndless does not come by itself', True); took = (e.now() - 2500) / 1000
            e.cmd(f'rm /ndless/{INSTALLER[0]}', 'unplug'); e.wait(3000); e.key('esc'); e.wait(1000); go_home(e); return e, ntune_syms(e), took
        e = t.e = cold(); e.wait(25000); go_home(e); before(e); [(e.put(os.path.join(KIT, f), '/ndless/' + f), e.wait(2500)) for f in INSTALLER]; t.ok(open_installer(e), "Ndless's installer does not open", True); e.snap(flash + '.snap'); n = list(e.notes); e.quit()
        e = Emu(flash + '.snap', cwd=KIT, mhz=None if real else t.mhz, real=real, log=log('_cold2')); t.e = e; e.notes += n; t0 = e.now(); e.key('enter')
        t.ok(wait_installed(e), 'Ndless does not say that it is installed', True); took = (e.now() - t0 - 2500) / 1000
        e.cmd(*[f'rm /ndless/{f}' for f in INSTALLER], 'unplug'); e.wait(3000); e.key('esc'); e.wait(1000); go_home(e); return e, ntune_syms(e), took
    def ok(self, fact, what, picture=False):
        self.checks += 1
        if not fact:
            self.bad += 1; print('   FAIL:', what, flush=True)
            if picture: self.pics.append(self.e.image())
            if self.bad <= 3: self.why(what)
        return bool(fact)
    def why(self, what, T=None, ms=4000):
        """the last seconds before T (now) into a file of their own: what led to it"""
        e, s = getattr(self, 'e', None), getattr(self, 's', None)
        if not (e and s and getattr(e, 'parks', None)): return
        try: lines = why.before(e, s, T or e.now(), ms)
        except Exception as x: lines = [f'{type(x).__name__}: {x}'[:300]]
        f = os.path.join(WORK, 'logs', self.tag + '_why.txt')
        with open(f, 'a' if self.explained else 'w') as g: g.write(f'==== {what}\n' + '\n'.join(lines) + '\n')
        if not self.explained: print('   what led to it:', f, flush=True)
        self.explained = True
    def say(self, *x): print('  ', *x, flush=True)
    def done(self, summary=''):
        if self.pics: print('   pictures:', sheet(self.pics[:24], os.path.join(WORK, 'pics', self.tag + '.png')))
        print(f'{"FAIL" if self.bad else "ok  "} {self.name:16s} {self.start:5s} {"real speed" if self.real else "%3d MHz" % self.mhz}{" Syn" if PAD == "synaptics" else ""}: {self.checks - self.bad} of {self.checks} checks' + (f'; {summary}' if summary else '') + f' ({time.time() - self.t0:.0f} s{" for %.0f s" % self.virtual if self.virtual else ""}{", light" if self.song == "light" else ""})', flush=True)
        sys.exit(1 if self.bad else 0)
