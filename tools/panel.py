"""Build Ringo's static face using the sibling kit's L1 height-field renderer."""
import sys
import numpy as np
from PIL import Image
sys.path.insert(0,'../4-UI-KIT/tools/light_panel')
import scene_lib as S
import light_panel as panel
sc=S.Scene((0,0,960,624),seed=44)
sc.alb[:]=S.hexc("d1cbbd")
sc.hgt[:]=S.PLATE_H
ink=S.hexc("222322")
white=S.hexc("e4ddcf")
panel.INK=(32,32,30)
def rect(x,y,w,h,r,c,z,b=1,rough=.62):
    sl,X,Y=sc.grid(x-2,y-2,x+w+2,y+h+2)
    d=S.sd_rrect(X,Y,x,y,w,h,r)
    m=sc.cov(d)
    a=np.clip(-d/b,0,1)
    sc.put(sl,m,h=sc.hgt[sl]+(z-sc.hgt[sl])*(2*a-a*a),alb=S.hexc(c),rough=rough)
def cap(x,y,w,h,c):
    rect(x-2,y-2,w+4,h+4,6,'191918',1)
    rect(x,y,w,h,4,c,7,2.8,.64)
def label(s,x,y,size,track=.06):
    return dict(text=s,x=x,y=y,size=size,font='assets/Expanded.ttf',track=track)
rect(44,76,872,232,10,'343435',3.12)
rect(128,92,704,152,6,'181716',1,3,.22)
for x in (88,872):
    rect(x-14,110,28,132,3,'211f1c',1,2)
    cap(x-20,256,40,32,'cac4b7')
for x in (132,316,500,684):
    cap(x,256,144,32,'454544')
for x in (216,552):
    rect(x-2,342,196,60,6,'282721',1,3)
    rect(x,344,152,56,3,'aeaa8b',1,.5,.28)
    cap(x+154,344,38,56,'c3bcad')
cap(776,332,140,32,'e65b27')
cap(776,376,140,32,'424241')
rect(44,436,872,1,0,'272622',3.02)
for x in (24,936):
    for y in (60,604):S.screw(sc,x,y,(x+y)%103)
for x in (192,384,576,768):
    panel.ticks(sc,x,516,44,sweep=275)
    sl,X,Y=sc.grid(x-42,474,x+42,558)
    r=np.hypot(X-x,Y-516)
    theta=np.arctan2(X-x,516-Y)
    edge=r-40+.6*np.sin(60*theta)
    t=np.clip(-edge/4,0,1)
    h=3+8*np.clip(-edge,0,1)+6*(2*t-t*t)
    h+=.48*np.sin(60*theta)*np.clip((r-32)/4,0,1)
    h+=.24*np.clip((31-r),0,1)
    sc.put(sl,sc.cov(edge),h=h,alb=S.hexc('262626'),rough=.63)
    sc.put(sl,sc.cov(r-32),alb=S.hexc('30302f'),rough=.56)
sc.ink(sc.text_mask([label('IN',88,96,12),label('OUT',872,96,12)]+
    [label(s,x+72,272,11.5) for x,s in zip((132,316,500,684),('REGENERATE','LOCK','EVOLVE','SYNC'))]+[label('CHARACTER',846,392,11.5)]),white)
sc.ink(sc.text_mask([label('RHYTHM',846,348,12),label('ringo',120,366,43,-.055),label('RHYTHM PROCESSOR',120,402,9.5)]),ink)
sc.hgt+=sc.rng.standard_normal(sc.hgt.shape,dtype=np.float32)*.017
im=S.render(sc,'../work/rig','../work',samples=12)
for k in (1,2):
    Image.fromarray(S.to_srgb8(im,4//k)).save('../work/face%d.png'%k)
