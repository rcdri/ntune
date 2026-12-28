"""Somewhere in TI-OS, at random: its home screen, apps, menus, dialogs, page sorter, half-typed sums, the file browser, a folder that he makes there, renames, copies,
cuts, pastes or deletes, or is about to. For screen.py, anywhere.py and anydrive.py.
    w = Walk(e, R); w.go(3) -> the names of the steps"""
from common import go_home, asks_to_save
class Walk:
    def __init__(self, e, R):
        self.e, self.R = e, R
        self.steps = [self.home, self.app, self.app, self.scratch, self.browse, self.files, self.files, self.settings, self.menu, self.menu, self.chord, self.chord, self.typing, self.typing, self.typing, self.press, self.press, self.esc]
    def go(self, most):
        did = []
        for _ in range(self.R.randint(1, most)): f = self.R.choice(self.steps); did.append(f.__name__); self.e.cmd('echo # ' + f.__name__); f()
        return did
    def keys(self, *k): [(self.e.key(x, 80), self.e.wait(self.R.choice([60, 200]))) for x in k]
    def home(self): go_home(self.e)
    def app(self):
        e = self.e; go_home(e); e.key('1'); e.wait(1800)
        if asks_to_save(e.image()): e.key('tab'); e.wait(400); e.key('enter'); e.wait(2500)
        e.key(self.R.choice('1234567')); e.wait(5000)
    def scratch(self): go_home(self.e); self.e.key(self.R.choice('ab')); self.e.wait(2500)
    def browse(self): go_home(self.e); self.e.key('2'); self.e.wait(3000); self.keys(*self.R.choices(['down', 'up', 'right', 'left'], k=self.R.randint(0, 6)))
    def files(self):
        e, R = self.e, self.R; go_home(e); e.key('2'); e.wait(R.choice([1500, 3000])); e.key('up', 2500); e.wait(300)
        def name():
            """typed, and finished or not"""
            e.wait(R.choice([300, 900])); self.keys(*(R.choice('abcdefgh') for _ in range(R.randint(1, 6)))); e.wait(R.choice([0, 0, 1500, 4000])); k = R.choice(['enter'] * 4 + ['esc', None]); k and e.key(k); e.wait(R.choice([0, 200, 1000, 2500])); return k == 'enter'
        e.key('menu'); e.wait(700); e.key('1')
        if not name(): return                                   # what follows is done to the new folder: it is selected
        for _ in range(R.randint(0, 2)):
            k = R.choice(['rename', 'copy', 'cut', 'delete'])
            if k == 'rename': e.key('menu'); e.wait(700); e.key('2'); name(); continue
            if k == 'delete': self.keys(*['del', 'enter', 'left', 'enter'][:R.randint(1, 4)]); e.wait(R.choice([0, 1000])); return
            e.chord('ctrl', 'c' if k == 'copy' else 'x'); e.wait(R.choice([200, 1500, 4000]))
            if R.random() < 0.3: return
            self.keys(*['up'] * R.randint(0, 3)); e.chord('ctrl', 'v'); e.wait(R.choice([200, 1500])); return
    def settings(self): go_home(self.e); self.e.key('5'); self.e.wait(1200); self.keys(*self.R.choices(['down', 'enter', 'tab', '1', '2', '4'], k=self.R.randint(0, 2))); self.e.wait(1200)
    def menu(self): self.e.key('menu'); self.e.wait(800); self.keys(*self.R.choices(['down', 'right', 'enter', 'up', '1', '3', 'esc'], k=self.R.randint(0, 5))); self.e.wait(800)
    def chord(self): self.e.chord('ctrl', self.R.choice(['menu', 'up', 'down', 'i', 'doc', 'tab', 'left', 'right', 'g'])); self.e.wait(1200)
    def typing(self): self.keys(*self.R.choices('1 2 3 plus minus mult div pow pleft pright x y a b enter equ var comma dot del space'.split(), k=self.R.randint(2, 12))); self.e.wait(500)
    def press(self): self.e.move_to(self.R.randint(5, 315), self.R.randint(5, 235), tries=4); self.e.press(); self.e.wait(700)
    def esc(self): self.e.key('esc'); self.e.wait(500)
