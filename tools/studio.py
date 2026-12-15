"""Ringo mesh assets. Run from the repository with Blender 4.3 in background mode."""
from pathlib import Path
import bpy, sys, math
import numpy as np
from PIL import Image
from mathutils import Vector
from math import pi, sin, cos
out=Path('../work').resolve()
kit=Path('../4-UI-KIT').resolve()
sys.path.insert(0,str(kit/'tools/light_panel'))
import blender_panel as L
bpy.ops.wm.read_factory_settings(use_empty=True)
L.W_D,L.H_D=960,624
scene=bpy.context.scene
scene.unit_settings.system='METRIC'
scene.unit_settings.scale_length=.00025
scene.render.engine='CYCLES'
scene.cycles.device='CPU'
scene.cycles.sample_clamp_indirect=1.1
scene.cycles.max_bounces=2
scene.cycles.diffuse_bounces=1
scene.cycles.glossy_bounces=1
scene.cycles.use_denoising=False
scene.cycles.use_adaptive_sampling=True
scene.cycles.adaptive_threshold=.07
scene.render.resolution_percentage=100
scene.view_settings.view_transform='Standard'
scene.view_settings.look='None'
scene.render.image_settings.file_format='OPEN_EXR'
scene.render.image_settings.color_depth='32'
rig=L.TOK['rig']; k=rig['key']
az,el=map(math.radians,[k['azimuthDeg'],k['elevationDeg']])
direction=cos(az)*cos(el),sin(az)*cos(el),sin(el)
sun=bpy.data.lights.new('L1 soft key','SUN')
sun.energy=k['diffuseGain']*pi
sun.angle=2*k['angularRadiusRad']
sun.color=k['diffuseColour']
def obj(name,data,loc=(0,0,0)):
    o=bpy.data.objects.new(name,data)
    scene.collection.objects.link(o);o.location=loc
    return o
light=obj('Studio 45',sun)
light.rotation_euler=(0,pi/2-el,az);light.visible_glossy=False
L.world(scene,rig,direction)
def camera(name,loc,span):
    c=bpy.data.cameras.new(name)
    c.clip_end=5000;c.type='ORTHO';c.ortho_scale=span
    o=obj(name,c,loc)
    o.rotation_euler=(Vector((0,0,0))-o.location).to_track_quat('-Z','Y').to_euler()
    return o
front=camera('Editor · orthographic',(0,0,1300),960)
angle=camera('Construction · three quarter',(275,-820,1210),1300)
scene.camera=front
def surface(name,color,rough=.6,metal=0,grain=0):
    mat=L.material(name,color,rough,metal)
    if grain:
        nt=mat.node_tree
        n=nt.nodes.new('ShaderNodeTexNoise');n.inputs['Scale'].default_value=1.7
        nt.links.new(nt.nodes.new('ShaderNodeTexCoord').outputs['Object'],n.inputs['Vector'])
        b=nt.nodes.new('ShaderNodeBump');b.inputs['Distance'].default_value=grain;b.inputs['Strength'].default_value=.68
        nt.links.new(n.outputs['Fac'],b.inputs['Height'])
        nt.links.new(b.outputs['Normal'],nt.nodes['Principled BSDF'].inputs['Normal'])
    return mat
body=surface('Warm grey ABS · handled',(199,193,182),.64,0,.033)
dark=surface('Graphite insert',(46,45,46),.58,0,.027)
ink=surface('Screen ink',(25,25,26),.42)
chalk=surface('Bone ink',(225,215,199),.42)
orange=surface('Persimmon',(218,99,45),.58,0,.025)
dot=surface('Vermilion ink',(195,59,27),.42)
key=surface('Graphite elastomer',(56,55,55),.62,0,.026)
cream=surface('Putty keys',(193,182,164),.54,0,.02)
dial=surface('Fluted rubber',(52,50,48),.5,0,.025)
cap=surface('Turned black cap',(49,48,48),.54,.18,.019)
metal=surface('Steel',(138,132,122),.38,.75)
well=surface('Shadow gap',(20,20,21),.73)
glass=surface('Smoked screen',(39,30,22),.26,.12)
lcd=surface('Reflective LCD',(157,151,119),.4)
def mesh(name,v,f,mat):
    m=bpy.data.meshes.new(name);m.from_pydata(v,[],f);m.update()
    return L.add(obj(name,m),mat)
def shape(x,y,w,h,r):
    pts=[]
    for i,(dx,dy) in enumerate(((w-r,h-r),(r,h-r),(r,r),(w-r,r))):
        for a in np.linspace(i*pi/2,(i+1)*pi/2,10):
            pts.append(L.at(x+dx+r*cos(a),y+dy+r*sin(a)))
    return pts[::-1]
def block(name,x,y,w,h,r,z0,z1,mat,b=0):
    pts=shape(x,y,w,h,min(r,w*.499,h*.499));n=len(pts)
    v=[(px,py,z) for z in (z0,z1) for px,py in pts]
    f=[list(reversed(range(n))),list(range(n,2*n))]+[(i,(i+1)%n,(i+1)%n+n,i+n) for i in range(n)]
    o=mesh(name,v,f,mat)
    if b:
        mod=o.modifiers.new('Mould radius','BEVEL');mod.width=b;mod.segments=5;mod.limit_method='ANGLE'
        o.modifiers.new('Planar normals','WEIGHTED_NORMAL')
    return o
def cut(o,x,y,w,h,r):
    tool=block('Opening',x,y,w,h,r,-8,12,well)
    mod=o.modifiers.new('Socket','BOOLEAN');mod.operation='DIFFERENCE';mod.object=tool
    bpy.context.view_layer.objects.active=o
    bpy.ops.object.modifier_apply(modifier=mod.name)
    bpy.data.objects.remove(tool,do_unlink=True)
def bevel(o,b):
    mod=o.modifiers.new('Edge break','BEVEL');mod.width=b;mod.segments=4
    o.modifiers.new('Planar normals','WEIGHTED_NORMAL')
def circle(name,x,y,r,z0,z1,mat,b=.3):
    o=L.disc(x,y,r,z0,z1,mat,b,64);o.name=name
    o.modifiers.new('Face normals','WEIGHTED_NORMAL')
    return o
def stroke(x,y,x2,y2,w,mat=ink,z=.024):
    dx,dy=x2-x,y2-y;d=math.hypot(dx,dy)
    a,b=-dy*w/(2*d),dx*w/(2*d)
    return mesh('Silkscreen rule',[(*L.at(u,v),z) for u,v in [(x+a,y+b),(x2+a,y2+b),(x2-a,y2-b),(x-a,y-b)]],[(0,1,2,3)],mat)
def font(path):
    f=bpy.data.fonts.load(str(Path(path).resolve()));f.pack();return f
regular=font('assets/Expanded.ttf')
black=font('assets/ArchivoBlack-Regular.ttf')
jp=font('assets/Legends.otf')
def label(s,x,y,width,height,mat=ink,z=0,face=regular,track=.1):
    cu=bpy.data.curves.new(s,'FONT');cu.body=s;cu.font=face;cu.size=24;cu.space_character=1+track
    cu.resolution_u=8;cu.extrude=.01
    o=L.add(obj(s,cu),mat)
    bpy.context.view_layer.update()
    a,b=np.array(o.bound_box).min(0),np.array(o.bound_box).max(0)
    sx,sy=width/(b[0]-a[0]),height/(b[1]-a[1])
    u,v=L.at(x,y);o.scale=(sx,sy,1);o.location=(u-(a[0]+b[0])*sx/2,v-(a[1]+b[1])*sy/2,z+.018)
    return o
def button(name,x,y,w,h,mat,z):
    block(name+' seat',x-2,y-2,w+4,h+4,5,z-.5,z+.45,well,.4)
    return block(name,x,y,w,h,4,z+.25,z+6,mat,2.6)
def knob(x,y,a):
    # An actual rotary assembly with 60 moulded ribs and a tapered skirt.
    rings=[(1,40,0),(2,44,.4),(7,43.6,1.1),(14,40,1.05),(16,38,.65),(17,36.8,0),(17.4,34,0)]
    n=360;v=[];f=[]
    for j,(z,r,amp) in enumerate(rings):
        for i in range(n):
            t=i*2*pi/n;rr=r+amp*cos(60*t)
            v.append((rr*cos(t),rr*sin(t),z))
            if j:
                b=(j-1)*n+i;c=(j-1)*n+(i+1)%n;f.append((b,c,c+n,b+n))
    f.append(list(range(len(v)-n,len(v))))
    o=mesh('60 rib grip',v,f,dial);o.location=(*L.at(x,y),0)
    for p in o.data.polygons[:-1]:p.use_smooth=True
    top=circle('Satin cap',x,y,34.6,17,18.4,cap,.65)
    pointer=block('Inlaid position index',x-2.15,y-32,4.3,24,2,18.32,18.94,chalk,.23)
    for child in [top,pointer]:
        child.parent=o;child.matrix_parent_inverse=o.matrix_basis.inverted()
    o.rotation_euler.z=-a
    return o
def render(c,name,w,h,samples,scale=1):
    scene.camera=c;scene.cycles.samples=samples
    scene.render.resolution_x=w*scale;scene.render.resolution_y=h*scale
    scene.render.filepath=str(out/(name+'.exr'))
    bpy.ops.render.render(write_still=True)
    img=bpy.data.images.load(scene.render.filepath)
    a=np.array(img.pixels[:],np.float32).reshape(h*scale,w*scale,4)[::-1,:,:3]
    if c==front:
        a*=(1-.075*(np.linspace(0,1,w*scale)[None,:]+np.linspace(0,1,h*scale)[:,None]))[:,:,None]
    if scale==2:
        Image.fromarray(L.tone_to_srgb8(a)).save(out/(name+'@2x.png'))
        a=a.reshape(h,2,w,2,3).mean(axis=(1,3))
    Image.fromarray(L.tone_to_srgb8(a)).save(out/(name+'.png'))
    bpy.data.images.remove(img)
mode=sys.argv[-1]
if mode=='dials':
    block('Backing',-110,-300,1280,1280,12,-12,0,body)
    cam=camera('Dial bank',(0,0,1000),1144)
    for i in range(121):
        knob(480+(i%11-5)*104,312+(i//11-5)*104,(i/120-.5)*4.8)
    render(cam,'dials',1144,1144,9,2)
else:
    block('Lower shell',2,36,956,586,20,-48,-6,body,4)
    chassis=block('Front housing',0,32,960,592,20,-7,0,body)
    for x in (216,540):cut(chassis,x-3,341,178,62,6)
    cut(chassis,134,104,692,132,6)
    bevel(chassis,3.3)
    fascia=block('Anthracite console',44,76,872,236,12,-5,1.5,dark)
    cut(fascia,134,104,692,132,6)
    for x in (84,876):cut(fascia,x-14,108,28,132,5)
    bevel(fascia,.95)
    # The glass sits in a moulded opening above the housing.
    block('Display glass',134,104,692,132,5,-5,-2.5,glass)
    label('拍子変換',98,60,63,12,face=jp)
    stroke(144,60,760,60,1)
    label('入力  /  出力',824,60,86,12,face=jp)
    stroke(32,428,928,428,1.2)
    stroke(64,588,896,588,1)
    label('メトロノーム切替',130,600,120,10,face=jp)
    label('音色調整',857,600,64,10,face=jp)
    for x in (26,934):
        for y in (62,598):
            circle('Recess',x,y,12,0,.36,well,.15)
            circle('Fastener',x,y,10.3,.32,2.25,metal,.88)
            a=(x+y)*.12
            for t in [a,a+pi/2]:
                stroke(x-5.8*cos(t),y-5.8*sin(t),x+5.8*cos(t),y+5.8*sin(t),2.7,well,2.28)
    for x,s in [(84,'IN'),(876,'OUT')]:
        label(s,x,94,15 if s=='IN' else 30,11.5,chalk,1.5)
        block('LED mask',x-14,108,28,132,5,0,.1,well)
        button('Click',x-21,256,42,40,cream,1.5)
        for x1,y1,x2,y2 in [(-10,286,-3,265),(-3,265,1,265),(1,265,9,286),(-10,286,9,286),(-3,284,7,264)]:
            stroke(x+x1,y1,x+x2,y2,1.65,ink,7.54)
    for x,s,w in zip((136,312,488,664),('REGENERATE','LOCK','EVOLVE','SYNC'),(108,47,68,47)):
        button(s,x,252,156,40,key,1.5)
        label(s,x+78,272,w,11.5,chalk,7.5)
    label('ringo',114,368,132,41,ink,0,black,-.055)
    circle('Vermilion dot',81,347,7.3,.032,.09,dot,0)
    label('リズム',79,401,55,11.5,face=jp)
    for x in (216,540):
        block('LCD seal',x-3,341,178,62,6,-7,-3,well)
        block('LCD glass',x,344,130,56,3,-3,-2.5,lcd)
        button('Selector',x+132,344,40,56,cream,-2.6)
        mesh('Down triangle',[(*L.at(x+i,j),3.44) for i,j in [(143,364),(152,380),(161,364)]],[(0,1,2)],ink)
    for a in [(424,367,504,367),(490,357,504,367),(490,377,504,367)]:stroke(*a,2)
    modeLabel=label('TEMPO',464,391,52,11)
    for y,s,col in [(328,'RHYTHM',orange),(376,'CHARACTER',key)]:
        button(s,768,y,148,38,col,0)
        label(s,842,y+19,76 if y==328 else 108,12,ink if y==328 else chalk,6)
    captions=[]
    for i,x in enumerate((220,392,564,736)):
        knob(x,496,(-.65,0,-.8,2.35)[i])
        for t in (-.82,0,.82):
            stroke(x+51*sin(t),496-51*cos(t),x+59*sin(t),496-59*cos(t),1.9)
        captions.append(label(('SWING','CHOP','VARIATION','GATE')[i],x,564,[66,53,109,53][i],12.5))
    scene.render.resolution_x=1920;scene.render.resolution_y=1248;scene.cycles.samples=16
    scene.render.filepath='//Ringo.exr'
    bpy.context.preferences.filepaths.save_version=0
    bpy.ops.wm.save_as_mainfile(filepath=str(out/'Ringo.blend'),compress=True)
    if mode=='angle':
        render(angle,'Construction',1296,852,24)
    elif mode=='preview':
        render(front,'draft',960,624,4)
    else:
        render(front,'face1',960,624,18,2)
        render(angle,'Construction',1296,852,24)
        for i,o in enumerate(captions):
            o.hide_render=True
            label(('COLOUR','PUNCH','THICKNESS','CLARITY')[i],220+i*172,564,[83,66,116,87][i],12.5)
        modeLabel.hide_render=True
        label('BAR',464,391,31,11)
        render(front,'alternate',960,624,10,2)
