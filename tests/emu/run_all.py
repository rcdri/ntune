#!/usr/bin/env python3
"""Every test in the plan below, two (or -j N) at a time, the longest first.
  run_all.py              what has not passed yet with exactly these files (nTune, nDrive, the emulator, the test itself)
  run_all.py --quick      only the lines with a star, shorter: a few minutes
  run_all.py --again      also what has passed before        --long    and hours of (emulated) random use
  run_all.py --matrix     and every test on every kind of calculator: finds what depends on who was started first
  run_all.py corner plug  only these tests                   --list    only say what would run"""
import fcntl, hashlib, json, os, re, shutil, subprocess, sys, threading, time
from concurrent.futures import ThreadPoolExecutor
HERE = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, HERE)
# "real": as fast as a CX II-T was measured to be; 100 to 200: slower than any; a light song costs the emulator least
PLAN = """
  * corner         nd    real -n 40
    corner         ntnd  real -n 40 --song light --seed 2
    corner         music 100  -n 40 --seed 3
    corner         used  real -n 40 --song light --seed 4
    corner         nd    real -n 40 --song light --pad synaptics
    corner         ntnd  real -n 40 --song light --pad synaptics --seed 2
    corner         nd    real -n 40 --song light --seed 5 --speed 4 --tap
    corner         ntnd  real -n 40 --song light --seed 6 --speed 0
  * corner_again   nd    real -n 6 --song light
    corner_again   ntnd  150  -n 6 --seed 2
    corner_again   nd    real -n 6 --song light --pad synaptics
  * corner_inside  ntnd  real -n 3 --song light
    corner_inside  music 150  -n 3 --seed 2
    corner_inside  dark  real -n 3 --song light
    corner_inside  ntnd  real -n 3 --song light --pad synaptics
  * corner_busy    nd    real -n 4
    corner_busy    ntnd  real -n 3 --song light --seed 2
  * pointer        nd    real -n 14
    pointer        ntnd  150  -n 14 --song light --seed 2
    pointer        dark  real -n 14 --song light --seed 3
    pointer        nd    real -n 14 --song light --pad synaptics
    pointer        nd    real -n 14 --song light --seed 5 --speed 4
    pointer        ntnd  real -n 14 --song light --seed 6 --speed 0
  * panel          nd    real
    panel          ntnd  real --song light --seed 2
    panel          dark  real --song light --seed 3
    panel          nd    real --song light --pad synaptics
  * screen         nd    real -n 40
    screen         dark  real -n 40 --seed 2
  * keys           nd    real
    keys           music 150  --seed 2
    keys           ntnd  real --pad synaptics
  * plug           nd    real -n 30 --song light
    plug           ntnd  real -n 30 --song light --seed 2
    plug           music 150  -n 30 --song light --seed 3
    plug           used  real -n 20 --song light --seed 4
  * cables         nd    real -n 24
    cables         ntnd  real -n 24 --seed 78
    cables         used  real -n 24 --seed 2
    cables         music real -n 24 --seed 3
  * copying        ntnd  real
    copying        nd    real --seed 2
    copying        used  real --seed 3
    copying        music real --seed 4
  * drive          ntnd  real
    drive          nd    real --seed 2
  * pulled         nd    real -n 9
    pulled         ntnd  real -n 9 --seed 2
    pulled         music real -n 9 --seed 3
  * cancel         nd    real -n 16
    cancel         ntnd  real -n 16 --seed 2
    cancel         dark  real -n 16 --seed 3
  * slow           nd    real -n 8
    slow           ntnd  real -n 8 --seed 2
  * control        nd    396  -n 600
    control        ntnd  real -n 600 --seed 2
  * both           nd    real -n 8
    both           ntnd  real -n 8 --seed 2
    both           used  real -n 8 --seed 3
  * switch         nd    real -n 8
    switch         ntnd  real -n 12 --seed 2
    switch         used  real -n 8 --seed 3
  * moved          nd    real
    moved          ntnd  real --seed 2
    moved          used  real --seed 3
  * browser        nd    real
    browser        used  real --seed 2
    browser        music real --seed 3
  * crowd          nd    real -n 240
    crowd          ntnd  real -n 300 --seed 2
  * full           used  real
    full           dark  real --seed 2
  * memory         nd    real
    memory         ntnd  real --seed 2
    memory         music real --seed 3
  * games          nd    real
    games          ntnd  real --seed 2
    games          used  real --seed 3
    games          dark  real --seed 4
    games          music real --seed 5
  * devices        nd    real -n 45
    devices        used  real -n 40 --seed 2
    devices        music real -n 40 --seed 3
  * hub            nd    real
    hub            music real --seed 2
  * clock          nd    real -n 15
    clock          ntnd  real -n 15 --seed 2
    clock          music real -n 15 --seed 3
  * received       nd    real
    received       ntnd  real --seed 2
    received       dark  real --seed 3
  * anywhere       nd    real -n 40
    anywhere       ntnd  real -n 40 --seed 2
    anywhere       used  real -n 40 --seed 3
    anywhere       dark  real -n 40 --seed 4
  * anydrive       nd    real -n 30
    anydrive       ntnd  real -n 30 --seed 2
  * editing        nd    real
    editing        ntnd  real --seed 2
    editing        used  real --seed 3
  * overlay        nd    real
    overlay        ntnd  real --seed 2
    overlay        used  real --seed 3
    overlay        dark  real --seed 4
    overlay        music real --seed 5
  * tilink         nd    real
    tilink         ntnd  real --seed 2
    tilink         music real --seed 3
    tilink         dark  real --seed 4
  * dialog         nd    real
    dialog         ntnd  real --seed 2
    dialog         dark  real --seed 3
  * connect        nd    real -n 40 --song light
    connect        ntnd  150  -n 40 --song light
    connect        dark  real -n 20 --song light
    quiet          nd    real -n 2 --song light
    quiet          ntnd  real -n 2 --song light
  * songchange     music real -n 3
    songchange     nd    150  -n 3
  * forward        nd    real
    forward        ntnd  real --seed 2
  * seek           music real
    seek           used  real
  * covers         music real
  * skip           music real -n 60
    skip           music 200  -n 60 --seed 2
  * resume         used  real -n 60
    resume         dark  150  -n 60 --seed 2
  * long           nd    real
    long           music 150  --seed 2
  * rates          nd    real
    rates          music 150
  * exact          nd    real
    exact          ntnd  150  --seed 2
    exact          music real --seed 3
  * apps           nd    real -n 24
    apps           ntnd  100  -n 24 --seed 2
    apps           used  real -n 24 --seed 3
  * session        music real
  * damaged        nd    real -n 24
    damaged        music 150  -n 24 --seed 2
    standby        nd    396
  * standby        ntnd  real --song light
    standby        music real --song light
    standby        dark  real --song light
    standby        nd    real --song light --pad synaptics
    standby        used  100  --song light --seed 2
  * sleep          nd    real
    sleep          ntnd  real
    sleep          used  real
    sleep          dark  real
    sleep          music real
    sleep          nd    real --pad synaptics
    battery        nd    150
    battery        ntnd  real
  * battery        used  real
  * queue          nd    real -n 10
  * stack          nd    real
    stack          ntnd  150
    stack          music real --song light
    stack          used  real
  * startup        nd    real
  * twice          nd    396
    alone          music real
  * reopen         nd    real
    reopen         ntnd  100  --seed 2
    reopen         music real --song light --seed 3
    reopen         used  real
  * restart        used  real
    restart        dark  real
  * report         nd    real --song light
    report         ntnd  real --pad synaptics --seed 2
  * newmusic       nd    real
  * version        nd    real
  * stress         nd    real -n 600 --seed 1000
    stress         ntnd  real -n 600 --seed 1001
    stress         music 150  -n 600 --seed 1002
    stress         ntnd  100  -n 600 --seed 1003
    stress         nd    real -n 600 --seed 1004 --pad synaptics
  * stress         used  real -n 600 --seed 1005
    stress         dark  real -n 600 --seed 1006
    stress         used  100  -n 600 --seed 1007
"""
flags = {a for a in sys.argv[1:] if a.startswith('--')}; names = [a for k, a in enumerate(sys.argv[1:], 1) if not a.startswith('-') and sys.argv[k - 1] != '-j']; quick = '--quick' in flags
jobs = int(sys.argv[sys.argv.index('-j') + 1]) if '-j' in sys.argv else os.cpu_count() or 2; L = []
if flags - {'--quick', '--again', '--long', '--matrix', '--list'} or '-h' in sys.argv: sys.exit(__doc__)
if wrong := [n for n in names if not os.path.exists(os.path.join(HERE, n + '.py'))]: sys.exit('no such test: ' + ' '.join(wrong))
for l in PLAN.strip('\n').split('\n'):
    star = l.startswith('  *'); name, start, mhz, *more = l[4:].split()
    if quick and not star or names and name not in names or (start != 'music' or name in ('newmusic', 'version')) and not os.environ.get('NDRIVE') or name == 'version' and not os.environ.get('OTHER_BUILD') or start == 'dark' and not os.environ.get('NTHEME'): continue
    if quick and '-n' in more: k = more.index('-n') + 1; more[k] = str(max(2, int(more[k]) // 3))
    L.append([name + '.py', '--start', start, '--mhz', mhz] + more)
if '--matrix' in flags:                                          # what the plan leaves out: every test on every kind of calculator, at a real one's speed
    for name in 'corner corner_again corner_inside corner_busy pointer panel screen keys plug cables copying drive pulled cancel slow control both switch moved browser memory games devices clock received anywhere anydrive editing tilink dialog connect quiet forward apps standby sleep battery stack reopen stress songchange skip resume seek exact'.split():
        if names and name not in names: continue
        for k, start in enumerate(('music', 'nd', 'ntnd', 'used', 'dark')):
            if start != 'music' and not os.environ.get('NDRIVE') or start == 'dark' and not os.environ.get('NTHEME') or name in ('drive', 'anydrive') and start not in ('nd', 'ntnd') or name in ('dialog', 'received', 'anywhere', 'editing', 'cancel', 'slow', 'control', 'both', 'switch', 'moved') and start == 'music': continue
            for pad in ('', 'synaptics') if name in ('corner', 'corner_again', 'corner_inside', 'panel', 'keys', 'pointer') and start in ('nd', 'ntnd') else ('',):
                a = [name + '.py', '--start', start, '--mhz', 'real', '--seed', str(500 + 10 * k + len(pad))]
                if name not in ('forward', 'apps', 'songchange', 'skip', 'resume', 'seek', 'exact', 'stack', 'pulled', 'cancel', 'slow', 'control', 'both', 'switch', 'moved', 'browser', 'memory', 'games', 'devices', 'clock', 'anydrive', 'editing', 'tilink'): a += ['--song', 'light']
                if name == 'stress': a += ['-n', '600']
                L.append(a + (['--pad', pad] if pad else []))
if '--long' in flags: L += [['stress.py', '--start', ('nd', 'ntnd', 'music')[k % 3], '--mhz', ('real', '150', 'real', '100')[k % 4], '-n', '3600', '--seed', str(2000 + k)] + (['--pad', 'synaptics'] if k % 5 == 4 else []) for k in range(24)]

if not shutil.which('mcopy') or not shutil.which('fsck.fat'): print('without mtools and dosfstools: no drive.py, switch.py and anydrive.py, and nothing about the USB drive in pulled.py, cancel.py, slow.py, control.py, both.py, editing.py, crowd.py and full.py'); L = [a for a in L if a[0] not in ('drive.py', 'switch.py', 'anydrive.py')]
import common                                                   # (after the arguments: it looks at none)
def digest(*files):
    h = hashlib.md5()
    for f in files:
        if f and os.path.exists(f):
            with open(f, 'rb') as g: h.update(g.read())
    return h.hexdigest()
E = os.environ.get; kit = [os.path.join(common.KIT, f) for f in ('fbctl', 'emu.py', 'mtp.py', 'newcalc.py')]; mine = lambda *n: [os.path.join(HERE, f) for f in n]
states = digest(*kit, common.TNS, common.NDRIVE, common.NTHEME, *mine('common.py', 'mkstates.py', 'mkmusic.py'))
def key(a):
    drive = mine('usbdrive.py'); game = os.path.join(HERE, 'game'); also = {'drive.py': drive, 'pulled.py': drive, 'crowd.py': drive, 'full.py': drive, 'cancel.py': drive, 'slow.py': drive, 'control.py': drive, 'both.py': drive, 'switch.py': drive, 'games.py': [os.path.join(game, f) for f in ('game.tns', 'usbgame.tns')], 'report.py': mine('replay.py'), 'screen.py': mine('walk.py'), 'anywhere.py': mine('walk.py'), 'anydrive.py': drive + mine('walk.py'), 'editing.py': drive, 'version.py': [os.path.join(E('OTHER_BUILD', ''), 'ntune.tns')], 'reopen.py': [os.path.join(E('OTHER_BUILD', ''), 'ntune.tns')]}
    return hashlib.md5((states + digest(*mine(a[0]), *also.get(a[0], [])) + ' '.join(a)).encode()).hexdigest()
store = os.path.join(common.WORK, 'passed.json'); lock = threading.Lock()
try:
    with open(store) as f: passed = json.load(f)
except Exception: passed = {}
def remember(k, what):
    with lock:
        passed[k] = what
        with open(store + '.new', 'w') as f: json.dump(passed, f, indent=0)
        os.replace(store + '.new', store)
todo = [a for a in L if '--again' in flags or key(a) not in passed]; before = len(L) - len(todo)
took = {}                                                       # how long each took last time, whatever has changed since
for v in passed.values():
    if isinstance(v, list): took[v[0]] = max(v[1], took.get(v[0], 0))
todo.sort(key=lambda a: -took.get(' '.join(a), 60))
if '--list' in flags: [print(' '.join(a)) for a in todo]; print(f'{len(todo)} to run, {before} passed before'); sys.exit(0)
alone = open(os.path.join(common.WORK, 'run_all.lock'), 'w')      # a second one would make the starting states anew under the first one's feet
try: fcntl.flock(alone, fcntl.LOCK_EX | fcntl.LOCK_NB)
except OSError: sys.exit('run_all.py is at work in ' + common.WORK + ' already')
def run(a):
    t = time.time(); r = subprocess.run([sys.executable, os.path.join(HERE, a[0])] + a[1:], capture_output=True, text=True); print(r.stdout + (r.stderr if r.returncode else ''), end='', flush=True)
    if not r.returncode: remember(key(a), [' '.join(a), round(time.time() - t)])
    return a, r.returncode
t0 = time.time(); base = digest(*kit, common.NDRIVE, *mine('mkstates.py', 'mkmusic.py'))
if passed.get('base') != base:                                  # what they start from is from another emulator or nDrive
    for s in ('base', 'nd', 'filled', 'heavy', 'calc'):
        for x in ('', '_syn'):
            for f in (os.path.join(common.WORK, s + x + '.snap'), os.path.join(common.WORK, s + x + '.snap.bench')):
                if os.path.exists(f): os.unlink(f)
    remember('base', base)
def state(k):                                                   # a starting state that is not from these files yet
    pad, s = k; r = subprocess.run([sys.executable, os.path.join(HERE, 'mkstates.py'), 'play_' + s], env={**os.environ, 'NTUNE_PAD': pad}, capture_output=True, text=True); print(pad, r.stdout[-300:] + (r.stderr[-900:] if r.returncode else ''), end='', flush=True)
    if not r.returncode: remember(f'state {s} {pad}', states)
    return r.returncode
need = sorted({('synaptics' if 'synaptics' in a else 'captivate', a[2]) for a in todo}); need = [k for k in need if '--again' in flags or passed.get(f'state {k[1]} {k[0]}') != states or not os.path.exists(os.path.join(common.WORK, f'light_{k[1]}' + ('_syn' if k[0] == 'synaptics' else '') + '.snap'))]
with ThreadPoolExecutor(jobs) as p: bad = any(p.map(state, need))
if bad: sys.exit('the starting states cannot be made')
with ThreadPoolExecutor(jobs) as p: bad = [a for a, r in p.map(run, todo) if r]
print(f'{len(todo) - len(bad)} of {len(todo)} tests passed in {(time.time() - t0) / 60:.0f} min' + (f', {before} more before with the same files' if before else '')); [print('  failed:', ' '.join(a)) for a in bad]; sys.exit(bool(bad))
