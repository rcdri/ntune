"""Makes the songs the tests play. mkmusic.py FOLDER (mkstates.py calls it)"""
import numpy as np, subprocess, os, shutil, sys, tempfile
from scipy.io import wavfile
from PIL import Image, ImageDraw
if len(sys.argv)!=2 or sys.argv[1].startswith('-'): sys.exit(__doc__)
DEST=os.path.abspath(sys.argv[1]); os.makedirs(DEST,exist_ok=True); TMP=tempfile.mkdtemp(); os.chdir(TMP)
rng=np.random.default_rng(7)
def cover(name,c1,c2,size=600):
    im=Image.new('RGB',(size,size)); d=ImageDraw.Draw(im)
    for y in range(size):
        t=y/size; d.line((0,y,size,y),fill=tuple(int(a*(1-t)+b*t) for a,b in zip(c1,c2)))
    for k in range(40):
        x,y,r=rng.integers(0,size,3); d.ellipse((x-r//6,y-r//6,x+r//6,y+r//6),outline=(255,255,255))
    im.save(name,quality=90)
cover('c1.jpg',(20,40,90),(200,90,60)); cover('c2.jpg',(10,90,60),(240,220,90))
def music(sr,sec,seed):
    r=np.random.default_rng(seed); n=sr*sec; t=np.arange(n)/sr; out=np.zeros((n,2))
    for bar in range(sec*2):
        a=bar*sr//2; b=min(n,a+sr//2); tt=t[a:b]-t[a]
        root=110*2**(r.integers(0,12)/12)
        for h in (1,1.25,1.5,2,3,4):
            ph=r.random(2)*6.28; env=np.exp(-tt*(2+h))
            for c in range(2): out[a:b,c]+=0.12/h*np.sin(2*np.pi*root*h*tt+ph[c])*env*2
        k=min(b-a,sr//12); out[a:a+k]+=(r.standard_normal((k,2))*0.25*np.exp(-np.arange(k)/k*6)[:,None])
    out+=r.standard_normal((n,2))*0.004
    return (np.clip(out,-1,1)*30000).astype(np.int16)
# an exact pattern: the sample index can be read back from what was heard
n=44100*90; i=np.arange(n,dtype=np.int64)
ref=np.stack([((i*73)%60000-30000),((i//64)%60000-30000)],1).astype(np.int16)
wavfile.write('exact.wav',44100,ref)
def enc(src,dst,*a,**meta):
    m=[]
    for k,v in meta.items(): m+=['-metadata',f'{k}={v}']
    subprocess.run(['ffmpeg','-y','-v','error','-i',src,*a,*m,dst],check=True)
for k,(sr,sec) in enumerate([(44100,60),(44100,60),(48000,60),(44100,60),(44100,60)]):
    wavfile.write(f'm{k}.wav',sr,music(sr,sec,k+1))
def enc_cover(src,cov,dst,*a,**meta):
    m=[]
    for k,v in meta.items(): m+=['-metadata',f'{k}={v}']
    subprocess.run(['ffmpeg','-y','-v','error','-i',src,'-i',cov,'-map','0:a','-map','1:v','-c:v','copy','-disposition:v','attached_pic',*a,*m,dst],check=True)
enc_cover('m0.wav','c1.jpg','a1.mp3','-c:a','libmp3lame','-b:a','320k','-id3v2_version','3',title='Harbour Lights',artist='Mareline',album='Low Tide',track='1')
enc_cover('m1.wav','c1.jpg','a2.flac','-c:a','flac',title='Slack Water',artist='Mareline',album='Low Tide',track='2')
enc('m2.wav','a3.opus','-c:a','libopus','-b:a','192k',title='Ebb and Flow',artist='Mareline',album='Low Tide',track='3')
enc('m3.wav','b1.ogg','-c:a','libvorbis','-q:a','6',title='Copper Wire',artist='The Longwave',album='Night Bus',track='1')
enc_cover('m4.wav','c2.jpg','b2.mp3','-c:a','libmp3lame','-b:a','192k','-id3v2_version','3',title='Last Stop',artist='The Longwave',album='Night Bus',track='2')
wavfile.write('mlong.wav',44100,np.concatenate([music(44100,60,100+k) for k in range(5)]))                 # five minutes, as real songs are
enc('mlong.wav','long.flac','-c:a','flac',title='Long Way',artist='The Longwave',album='Miles',track='1')
enc('mlong.wav','long.mp3','-c:a','libmp3lame','-b:a','320k',title='Longer Way',artist='The Longwave',album='Miles',track='2')
for f in os.listdir('.'):
    if not (f.startswith('m') and f.endswith('.wav')): shutil.move(f,os.path.join(DEST,f))
os.chdir(DEST); shutil.rmtree(TMP)
