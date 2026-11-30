#!/usr/bin/env python3
"""RecompStore 2.7: the PS5 home screen backdrop (sce_sys/pic0.dds, pic1.dds) from Ruben's picture,
tools/ps5-art/backdrop-27.jpg. The picture is scaled up to 4K and the wordmark in it is drawn
again from tools/ps5-art/wordmark.png so it stays sharp: the old lettering is filled in with the
colours round it, then the clean wordmark goes on top in the same place.
usage: python3 tools/make-ps5-backdrop-27.py   (needs Pillow, numpy, scipy and etcpak)
"""
import os, importlib.util
ROOT=os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
_spec=importlib.util.spec_from_file_location('art',os.path.join(ROOT,'tools','make-ps5-art.py'))
art=importlib.util.module_from_spec(_spec); _spec.loader.exec_module(art)
from PIL import Image, ImageFilter
import numpy as np
from scipy.ndimage import gaussian_filter, binary_dilation
src=Image.open(os.path.join(ROOT,'tools','ps5-art','backdrop-27.jpg')).convert('RGB')
S=np.asarray(src).astype(np.float64)
H0,W0=S.shape[:2]
wm=Image.open(os.path.join(ROOT,'tools','ps5-art','wordmark.png')).convert('RGBA')
wm=wm.crop(wm.getchannel('A').getbbox())
P=100
big=np.zeros((wm.height+2*P,wm.width+2*P,4)); big[P:-P,P:-P]=np.asarray(wm).astype(float)
big[...,:3]*=big[...,3:4]/255
def place(Wout,Hout,x,y,w):
    s=w/wm.width
    u0,v0=int(np.floor(x))-4,int(np.floor(y))-4
    u1,v1=int(np.ceil(x+w))+4,int(np.ceil(y+wm.height*s))+4
    box=((u0-x)/s+P,(v0-y)/s+P,(u1-x)/s+P,(v1-y)/s+P)
    out=np.zeros((Hout,Wout,4))
    for c in range(4):
        ch=Image.fromarray(big[...,c].astype(np.float32),'F').resize((u1-u0,v1-v0),Image.LANCZOS,box=box)
        out[v0:v1,u0:u1,c]=np.asarray(ch)
    return np.clip(out,0,255)
x,y,w=747.25,650.0,1081.5
m=place(W0,H0,x,y,w)[...,3]/255
M=binary_dilation(m>0.02,iterations=4).astype(float)
known=1-M
est=np.zeros_like(S); got=np.zeros(S.shape[:2])
for sig in (4,7,12,20,35):
    num=np.dstack([gaussian_filter(S[...,c]*known,sig) for c in range(3)])
    den=gaussian_filter(known,sig)
    ok=(den>0.08)&(got==0)
    est[ok]=(num/np.maximum(den,1e-6)[...,None])[ok]; got[ok]=1
# smooth the filled area a touch so the joins between scales don't show
sm=np.dstack([gaussian_filter(est[...,c],3) for c in range(3)])
est=np.where((M>0)[...,None],sm,est)
soft=gaussian_filter(M,1.5)[...,None]
bg=S*(1-soft)+est*soft
W,H=3840,2160; s4=W/W0
bg4=np.asarray(Image.fromarray(bg.round().clip(0,255).astype(np.uint8)).resize((W,H),Image.LANCZOS)).astype(float)
bg4+=np.random.default_rng(7).normal(0,0.9,bg4.shape)
t=place(W,H,x*s4,y*s4,w*s4)
a=t[...,3:4]/255
out=bg4*(1-a)+t[...,:3]
im=Image.fromarray(out.round().clip(0,255).astype(np.uint8)).convert('RGBA')
data=art.dds_bc7(im.tobytes(),W,H)
for n in ('pic0.dds','pic1.dds'):
    open(os.path.join(ROOT,'sce_sys',n),'wb').write(data)
print('wrote sce_sys/pic0.dds and pic1.dds')
# plain upscale for comparison

