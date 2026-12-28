#!/usr/bin/env python3
"""nDrive's own dialog (Ctrl+U) while music plays: it keeps TI-OS's event task as long as it is open. The music goes on, the corner opens the
panel as soon as it is closed, unless the arrow has left the corner by then; the display goes off and on underneath it; nDrive's options can be changed,
which makes it reconnect a port that nTune has; and nTune's own screens and panel do not let the keys through.
And a standby from nTune's screens just after a computer has copied something: "Document Received" comes when the calculator wakes. nTune's
screens come back all the same, over it, and the corner works. (An nDrive from before December 25, 2026 keeps TI-OS's event task with that
message, so that TI-OS cannot even say that it is awake: then they come back after it.)"""
from common import *
t = Test(__doc__, n=2, song='light'); R = t.R; ms = []; late = []
if t.start == 'music': sys.exit('there is no nDrive on this calculator')
with t.emu() as (e, s):
    root = s.get('root') + 720
    def nested(): return e.peek(root) >> 8 & 1
    def dialog(yes=True, what='Ctrl+U'):
        """open it, or close it"""
        if yes: e.chord('ctrl', 'u')
        else: e.key('enter')
        for _ in range(300):
            if nested() == yes and not s.byte('ui_active'): break
            e.wait(10)
        e.wait(400); return t.ok(nested() == yes, f'{what}: nDrive\'s dialog is {"not there" if yes else "still there"}', True)
    def playing(what): a = e.audio(); e.wait(1000); b = e.audio(); return t.ok(s.byte('state') == PLAYING and b['packets'] - a['packets'] >= 990 and b['gaps'] == 0, f'{what}: the music has stopped or has gaps: {b}', True)
    for n in range(t.n):
        e.cmd('plug none'); e.wait(1500); t.ok(open_ntune(e, s=s) and s.byte('ui_active'), 'nTune does not open', True); e.wait(1500); e.cmd('portoff'); e.wait(300); e.cmd('ls /'); m = Mtp(e); t.ok(m.open(), 'nDrive does not answer')
        t.ok(m.upload(m.ls(m.ls()['documents'][0])['Music'][0], f'late{n}.ogg', os.urandom(30000)) == 0x2001, 'a file cannot be copied'); e.cmd('msc unplug', 'msc off', 'unplug', 'plug none'); w = 100 * R.randint(1, 7); e.wait(w)
        e.switch_off(); e.wait(3000); t.ok(e.asleep(), f'{w} ms after the copy: Ctrl+On does not send it to sleep', True); e.wait(R.choice([5, 3600]) * 1000); e.key('on'); e.wait(2600); told = nested() and received(e.image()) and not s.byte('ui_active')
        if told:
            t.ok(not s.byte('os_asleep'), f'{w} ms after the copy: awake again, and nTune believes that it is asleep'); to_corner(e); e.finger([(0, 1000, 600), (120, 600, 950), (2300, 600, 950)]); e.wait(100)
            t.ok(s.byte('corner_fired'), f'{w} ms after the copy: awake again, and the time in the corner does not count', True); e.key('enter')
        t0 = e.now()
        most = 2000 if t.start in ('nd', 'ntnd') else 6000     # (the file browser is open underneath: TI-OS reads its folders again, seconds on a full calculator)
        while not s.byte('ui_active') and e.now() - t0 < 2 * most: e.wait(10)
        late.append(told); t.ok(e.now() - t0 < most, f"{w} ms after the copy: nTune's screens come back {e.now() - t0:.0f} ms after nDrive's message", True); e.wait(300)
        for _ in range(6):
            if not s.byte('ui_active'): break
            e.key('esc'); e.wait(500)
        e.wait(500)
        if nested(): dialog(False, 'after the standby')
        if received(e.image()): late[-1] = True; e.key('esc'); e.wait(700); t.ok(not received(e.image()), 'Esc does not close the message', True)
        go_home(e); to_corner(e); how, what = rest(e, s); t.ok(how == 'ok', f'after a standby with a message of nDrive: {how}, {what}', True); e.key('esc'); e.wait(700)
    e.cmd('plug audio'); e.wait(500); open_ntune(e, s=s); e.wait(800)
    if s.byte('state') != PLAYING: e.key('5'); e.wait(2000)
    leave(e, s); e.wait(500)
    for n in range(t.n):
        go_home(e); e.wait(300); to_corner(e); dialog(); playing('dialog open'); e.finger([(0, 1000, 600), (120, 600, 950), (2300, 600, 950)]); e.wait(200)
        t.ok(s.byte('corner_fired') and not s.byte('hud'), 'the time in the corner did not count'); e.key('enter'); t0 = e.now()
        while not s.byte('hud') and e.now() - t0 < 3000: e.wait(10)
        ms.append(e.now() - t0); t.ok(s.byte('hud') and ms[-1] < 1000, f'the dialog is closed, and the panel comes {ms[-1]:.0f} ms later', True); e.key('esc'); e.wait(700)
        to_corner(e); dialog(); e.finger([(0, 1000, 600), (120, 600, 950), (2300, 600, 950)]); e.move_to(R.randint(120, 300), R.randint(90, 230)); dialog(False, 'Enter'); e.wait(1500); t.ok(not s.byte('hud'), 'the arrow has left the corner, and the panel came')
        dialog(); e.switch_off(); e.wait(3000); off = not e.display_on(); e.key('on'); e.wait(2000); t.ok(e.display_on(), 'On does not wake it', True); playing('the display off and on')
        if nested(): dialog(False, 'after On')
        go_home(e); to_corner(e); how, what = rest(e, s); t.ok(how == 'ok', f'the display {"was off" if off else "stayed on"} under the dialog: {how}, {what}', True); e.key('esc'); e.wait(700)
        dialog(); e.key('tab'); e.wait(200); e.key('enter'); e.wait(900); t.ok(nested(), 'no options', True)            # Options: MTP device or USB drive? What should the computer see?
        for k in range(2): [e.key('tab') for _ in range(R.randint(0, 1))]; e.wait(200); e.key('enter'); e.wait(1200)
        for _ in range(60):                                     # (for the USB drive it looks at every file first: 11 s on a full calculator)
            if not nested(): break
            e.wait(500)
        e.wait(500)
        t.ok(not nested(), 'the options stay open'); playing('nDrive has reconnected'); to_corner(e); how, what = rest(e, s); t.ok(how == 'ok', f'after the options: {how}, {what}', True)
        e.chord('ctrl', 'u'); e.wait(500); t.ok(s.byte('ui_active') or not nested(), "nDrive's dialog came through the panel"); e.key('esc'); e.wait(900)
        go_home(e); t.ok(open_ntune(e, s=s) and s.byte('ui_active'), 'nTune does not open', True); e.wait(800); e.chord('ctrl', 'u'); e.wait(500); t.ok(s.byte('ui_active'), "nTune's screens have gone"); leave(e, s); e.wait(500)
        if nested(): dialog(False, 'after nTune')
    bad, k = e.heap(); t.ok(not bad, bad); playing('at the end')
t.done(f'the panel came {min(ms):.0f} to {max(ms):.0f} ms after the dialog had closed; {sum(late)} of {len(late)} times nDrive had something to say after the standby')
