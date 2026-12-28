#!/usr/bin/env python3
"""library.py PROGRAM WORKDIR: folders, albums and artists of a few real files, some of them Japanese, also from nTune's saved list and from an older one"""
import os, re, shutil, subprocess, sys
prog, W = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2]); shutil.rmtree(W, ignore_errors=True); os.makedirs(W); root, saved = W + '/m', W + '/list.tns'
def song(path, src=(), **tags):
    p = f'{root}/{path}'; os.makedirs(os.path.dirname(p), exist_ok=True)
    subprocess.run(['ffmpeg', '-y', '-v', 'error', '-f', 'lavfi', '-i', 'anoisesrc=d=0.2:a=0.1'] + [x for k, v in tags.items() for x in ('-metadata', f'{k}={v}')] + (['-id3v2_version', '3'] if p.endswith('mp3') else []) + [p], check=True)
song('Music/A.flac', title='A', artist='Solo', album='Loose', album_artist='Solo'); song('Music/B/B.flac', title='B', artist='Solo', album='Loose', album_artist='Solo'); song('Music/C.flac', title='C', artist='Solo', album='Loose', album_artist='Solo')
song('jp/1.flac', title='x', artist='初音ミク', album='千本桜集', album_artist='初音ミク'); song('jp/2.mp3', title='y', artist='初音ミク', album='千本桜集', album_artist='初音ミク')
song('jp/3.flac', title='z', artist='初音ミク', album='夜明け前', album_artist='初音ミク'); song('jp/4.mp3', title='w', artist='東方幻想', album='夜明け前', album_artist='東方幻想')
song('q/1.flac', title='1', artist='Don’t', album='What?', album_artist="Don't"); song('q/2.flac', title='2', artist="Don't", album='What?', album_artist='Don’t')
def run(how): return sorted(subprocess.run([prog, how, root, saved], capture_output=True, text=True, encoding='latin1', check=True).stdout.split('\n')[:-1])
want = sorted(['ok 1', 'album Loose|Solo|3', 'album ????|????|2', 'album ????|????|1', 'album ????|????|1', "album What?|Don't|2", 'artist Solo|1|3', 'artist ????|2|3', 'artist ????|1|1', "artist Don't|1|2",
               'folder Music|2', 'folder Music/B|1', 'folder jp|4', 'folder q|2'])
bad = 0
def ok(what, got, exp):
    global bad
    if got != exp: bad += 1; print('FAILED,', what, *sorted(set(got) ^ set(exp)), got, sep='\n  ')
ok('read', run('full'), want); ok('from the list', run('recall'), want); ok('looked again', run('scan'), want)
new = open(saved, encoding='latin1').read()
def write(t):
    with open(saved, 'w', encoding='latin1') as f: f.write(t)
write('\n'.join(l if k == 0 else re.sub(r'(\t[0-9a-f]+){3}$', '', l) for k, l in enumerate(new.split('\n'))))          # as nTune 1.3.11 has written it
ok('an old list is not enough', run('recall')[-1:], ['ok 0']); ok('an old list', run('scan'), want); ok('then from the new one', run('recall'), want)
if os.path.exists(W + '/list.new.tns'): bad += 1; print('FAILED, a piece stays behind')
print('library: FAILED' if bad else 'library: all right'); sys.exit(bool(bad))
