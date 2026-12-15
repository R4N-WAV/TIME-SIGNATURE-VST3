"""Ringo 1.0.0-beta.3 face, rendered in Cycles under the 4 Studio rig L1.

Run from the repository root with a Python that imports bpy 4.3 (or Blender 4.3 itself):

    python tools/studio.py -- face  [scale] [samples]     # base, lit and char states, 1x and 2x
    python tools/studio.py -- dials [scale] [samples]     # 121 in-context frames per knob position
    python tools/studio.py -- preview

Geometry comes from tools/manifest.py, shared with the editor and tests/layout.py.
Knobs are invisible to the camera in the face states but still cast their shadow, so the
backing holds the exact contact shadow and each dial crop blends only over stationary plate.
All face text is printed ink in the render (kit rendering guide §7).
"""
from pathlib import Path
import sys, math, os
import numpy as np
from PIL import Image

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / 'tools'))
import manifest as MF

KIT = Path(os.environ.get('KIT', ROOT.parent / '4-UI-KIT')).resolve()
if not KIT.exists():
    KIT = Path('/home/user/r4n-wav/4-ui-kit')
sys.path.insert(0, str(KIT / 'tools/light_panel'))
import bpy
import blender_panel as L
from mathutils import Vector
from math import pi, sin, cos

args = sys.argv[sys.argv.index('--') + 1:] if '--' in sys.argv else sys.argv[1:]
MODE = args[0] if args else 'preview'
SCALE = int(args[1]) if len(args) > 1 else 2
SAMPLES = int(args[2]) if len(args) > 2 else 24
OUT = Path(os.environ.get('RINGO_WORK', ROOT.parent / 'work')).resolve()
OUT.mkdir(parents=True, exist_ok=True)

bpy.ops.wm.read_factory_settings(use_empty=True)
L.W_D, L.H_D = MF.W, MF.H
scene = bpy.context.scene
scene.unit_settings.system = 'METRIC'
scene.unit_settings.scale_length = .00025
scene.render.engine = 'CYCLES'
scene.cycles.device = 'CPU'
scene.cycles.sample_clamp_indirect = 1.1
scene.cycles.max_bounces = 3
scene.cycles.diffuse_bounces = 1
scene.cycles.glossy_bounces = 1
scene.cycles.transmission_bounces = 2
scene.cycles.use_denoising = False
scene.cycles.use_adaptive_sampling = True
scene.cycles.adaptive_threshold = .05
scene.cycles.seed = 4
scene.render.threads_mode = 'FIXED'
scene.render.threads = int(os.environ.get('THREADS', os.cpu_count() or 2))
scene.render.resolution_percentage = 100
scene.render.film_transparent = False
scene.view_settings.view_transform = 'Standard'
scene.view_settings.look = 'None'
scene.view_settings.exposure = 0
scene.render.image_settings.file_format = 'OPEN_EXR'
scene.render.image_settings.color_depth = '32'

rig = L.TOK['rig']; k = rig['key']
az, el = map(math.radians, [k['azimuthDeg'], k['elevationDeg']])
direction = cos(az) * cos(el), sin(az) * cos(el), sin(el)
sun = bpy.data.lights.new('L1 soft key', 'SUN')
sun.energy = k['diffuseGain'] * pi
sun.angle = 2 * k['angularRadiusRad']
sun.color = k['diffuseColour']

def obj(name, data, loc=(0, 0, 0)):
    o = bpy.data.objects.new(name, data)
    scene.collection.objects.link(o); o.location = loc
    return o

light = obj('Studio 45', sun)
light.rotation_euler = (0, pi / 2 - el, az); light.visible_glossy = False
L.world(scene, rig, direction)

def camera(name, loc, span):
    c = bpy.data.cameras.new(name)
    c.clip_end = 5000; c.type = 'ORTHO'; c.ortho_scale = span
    o = obj(name, c, loc)
    o.rotation_euler = (Vector((0, 0, 0)) - o.location).to_track_quat('-Z', 'Y').to_euler()
    return o

front = camera('Editor · orthographic', (0, 0, 1300), MF.W)
angle = camera('Construction · three quarter', (275, -820, 1210), 1300)
scene.camera = front

def surface(name, color, rough=.6, metal=0, grain=0, emit=None):
    mat = L.material(name, color, rough, metal, emit)
    if grain:
        nt = mat.node_tree
        n = nt.nodes.new('ShaderNodeTexNoise'); n.inputs['Scale'].default_value = 1.7
        nt.links.new(nt.nodes.new('ShaderNodeTexCoord').outputs['Object'], n.inputs['Vector'])
        b = nt.nodes.new('ShaderNodeBump'); b.inputs['Distance'].default_value = grain; b.inputs['Strength'].default_value = .68
        nt.links.new(n.outputs['Fac'], b.inputs['Height'])
        nt.links.new(b.outputs['Normal'], nt.nodes['Principled BSDF'].inputs['Normal'])
    return mat

body = surface('Warm grey ABS · handled', (199, 193, 182), .64, 0, .033)
dark = surface('Graphite insert', (46, 45, 46), .58, 0, .027)
ink = surface('Screen ink', (25, 25, 26), .42)
chalk = surface('Bone ink', (225, 215, 199), .42)
persimmon = surface('Persimmon key', (214, 96, 44), .52, 0, .022)
vermilion = surface('Vermilion ink', (195, 59, 27), .42)
key = surface('Graphite elastomer', (56, 55, 55), .62, 0, .026)
cream = surface('Putty keys', (193, 182, 164), .54, 0, .02)
grip = surface('Fluted rubber skirt', (50, 48, 46), .62, 0, .02)
skirt = surface('Satin skirt flange', (40, 39, 38), .44, 0, .012)
lip = surface('Brushed lip', (150, 144, 134), .34, .8)
cap = surface('Turned cap · satin', (44, 43, 43), .4, .12, .01)
metal = surface('Steel', (138, 132, 122), .38, .75)
well = surface('Shadow gap', (20, 20, 21), .73)
glass = surface('Smoked screen', (30, 24, 19), .42, 0)
lcd = surface('Reflective LCD', (157, 151, 119), .4)
lampOff = surface('Lamp lens · off', (74, 62, 44), .25)
lampOn = surface('Lamp lens · lit', (255, 179, 65), .25, 0, 0, emit=(1.0, .62, .18))

def mesh(name, v, f, mat):
    m = bpy.data.meshes.new(name); m.from_pydata(v, [], f); m.update()
    return L.add(obj(name, m), mat)

def shape(x, y, w, h, r):
    pts = []
    for i, (dx, dy) in enumerate(((w - r, h - r), (r, h - r), (r, r), (w - r, r))):
        for a in np.linspace(i * pi / 2, (i + 1) * pi / 2, 10):
            pts.append(L.at(x + dx + r * cos(a), y + dy + r * sin(a)))
    return pts[::-1]

def block(name, x, y, w, h, r, z0, z1, mat, b=0):
    pts = shape(x, y, w, h, min(r, w * .499, h * .499)); n = len(pts)
    v = [(px, py, z) for z in (z0, z1) for px, py in pts]
    f = [list(reversed(range(n))), list(range(n, 2 * n))] + [(i, (i + 1) % n, (i + 1) % n + n, i + n) for i in range(n)]
    o = mesh(name, v, f, mat)
    if b:
        mod = o.modifiers.new('Mould radius', 'BEVEL'); mod.width = b; mod.segments = 5; mod.limit_method = 'ANGLE'
        o.modifiers.new('Planar normals', 'WEIGHTED_NORMAL')
    return o

def cut(o, x, y, w, h, r):
    tool = block('Opening', x, y, w, h, r, -8, 12, well)
    mod = o.modifiers.new('Socket', 'BOOLEAN'); mod.operation = 'DIFFERENCE'; mod.object = tool
    bpy.context.view_layer.objects.active = o
    bpy.ops.object.modifier_apply(modifier=mod.name)
    bpy.data.objects.remove(tool, do_unlink=True)

def bevel(o, b):
    mod = o.modifiers.new('Edge break', 'BEVEL'); mod.width = b; mod.segments = 4
    o.modifiers.new('Planar normals', 'WEIGHTED_NORMAL')

def circle(name, x, y, r, z0, z1, mat, b=.3, verts=96):
    o = L.disc(x, y, r, z0, z1, mat, b, verts); o.name = name
    o.modifiers.new('Face normals', 'WEIGHTED_NORMAL')
    return o

def stroke(x, y, x2, y2, w, mat=ink, z=.024):
    dx, dy = x2 - x, y2 - y; d = math.hypot(dx, dy)
    a, b = -dy * w / (2 * d), dx * w / (2 * d)
    return mesh('Silkscreen rule', [(*L.at(u, v), z) for u, v in [(x + a, y + b), (x2 + a, y2 + b), (x2 - a, y2 - b), (x - a, y - b)]], [(0, 1, 2, 3)], mat)

def font(path):
    f = bpy.data.fonts.load(str((ROOT / path).resolve())); f.pack(); return f

f500 = font('assets/fonts/ArchivoExpanded-Medium.ttf')
f600 = font('assets/Expanded.ttf')
narrow = font('assets/fonts/ArchivoNarrow-SemiBold.ttf')
black = font('assets/ArchivoBlack-Regular.ttf')
jp = font('assets/Legends.otf')
printed = []

def label(s, x, y, size, mat=ink, z=0, face=f600, track=.12, anchor='c', group=None, maxw=None):
    """Print at the true font size. Wider than maxw steps down the width ladder (never squeezes)."""
    for f in ([face] if face not in (f600, f500) or not maxw else [face, narrow]):
        cu = bpy.data.curves.new(s, 'FONT'); cu.body = s; cu.font = f; cu.size = size / .72
        cu.space_character = 1 + track; cu.resolution_u = 10; cu.extrude = 0
        o = L.add(obj('Print · ' + s, cu), mat)
        bpy.context.view_layer.update()
        a, b = np.array(o.bound_box).min(0), np.array(o.bound_box).max(0)
        if maxw is None or (b[0] - a[0]) <= maxw or f is narrow:
            break
        bpy.data.objects.remove(o, do_unlink=True)
    if face is jp:
        # Blender reads this CFF subset at about a third of its em; scale uniformly to the real
        # glyph height (0.86 em), never anisotropically.
        k = .86 * size / max(1e-6, b[1] - a[1])
        o.scale = (k, k, 1)
        a, b = a * k, b * k
    u, v = L.at(x, y)
    cx = {'c': (a[0] + b[0]) / 2, 'l': a[0], 'r': b[0]}[anchor]
    o.location = (u - cx, v - (a[1] + b[1]) / 2, z + .005 * 4)
    if group is not None:
        group.append(o)
    fam = {id(f500): ('Archivo Expanded', 500), id(f600): ('Archivo Expanded', 600), id(narrow): ('Archivo Narrow', 600)}
    family, weight = fam.get(id(o.data.font), (None, None))
    printed.append(dict(text=s, x=x, y=y, size=size, width=float(b[0] - a[0]), family=family, weight=weight,
                        group='legend' if group is not None else 'fixed'))
    return o

def button(name, x, y, w, h, mat, z, pressed=False):
    block(name + ' seat', x - 2, y - 2, w + 4, h + 4, 5, z - .5, z + .45, well, .4)
    depth = 3.6 if pressed else 6
    return block(name, x, y, w, h, 4, z + .25, z + depth, mat, 2.4), z + depth

def lamp(x, y, on, z):
    circle('Lamp well', x, y, 3.4, z - .2, z + .25, well, .1, 32)
    circle('Lamp lens', x, y, 2.3, z, z + .7, lampOn if on else lampOff, .25, 32)

def knob(x, y, a):
    """Separately modelled skirt flange, 60-rib grip, brushed lip, satin cap and inlaid index."""
    parts = []
    parts.append(circle('Skirt flange', x, y, 46, 0, 2.6, skirt, 1.1, 128))
    rings = [(2.2, 42.2, 0), (3.0, 43.4, .35), (7, 43.0, .95), (14, 40.6, .9), (15.8, 39.2, .5), (16.6, 38.0, 0), (17.0, 36.6, 0)]
    n = 360; v = []; f = []
    for j, (z, r, amp) in enumerate(rings):
        for i in range(n):
            t = i * 2 * pi / n; rr = r + amp * cos(60 * t)
            v.append((rr * cos(t), rr * sin(t), z))
            if j:
                b = (j - 1) * n + i; c = (j - 1) * n + (i + 1) % n; f.append((b, c, c + n, b + n))
    f.append(list(range(len(v) - n, len(v))))
    g = mesh('60 rib grip', v, f, grip); g.location = (*L.at(x, y), 0)
    for p in g.data.polygons[:-1]:
        p.use_smooth = True
    parts.append(circle('Brushed lip', x, y, 36.4, 16.6, 18.0, lip, .45, 128))
    parts.append(circle('Satin cap', x, y, 34.2, 17.4, 18.9, cap, .7, 128))
    parts.append(block('Inlaid index', x - 2.1, y - 33.2, 4.2, 22, 2, 18.8, 19.25, chalk, .2))
    parts.append(block('Skirt index', x - 1.4, y - 45.6, 2.8, 4.6, 1, 2.5, 2.9, chalk, .1))
    for c in parts:
        c.parent = g; c.matrix_parent_inverse = g.matrix_basis.inverted()
    g.rotation_euler.z = -a
    return g, parts

def ticks(x, y, kind, group):
    """Printed scale across the full sweep, outside the dial crop's feather."""
    r0, r1 = MF.TICK_R
    if kind == 'chop':
        stops = [i / 3 for i in range(4)]
        major = stops
    else:
        stops = [i / 10 for i in range(11)]
        major = [0, .5, 1] if kind == 'bipolar' else [0, 1]
    for t in stops:
        th = (t - .5) * MF.SWEEP
        big = any(abs(t - m) < 1e-9 for m in major)
        ra = r0 - (2 if big else 0)
        group.append(stroke(x + ra * sin(th), y - ra * cos(th), x + r1 * sin(th), y - r1 * cos(th), 1.8 if big else 1.1))

def legends(bank, group):
    names = MF.LABELS[bank]
    ranges = MF.LABELS[bank + 'Range']
    for i, x in enumerate(MF.KNOB_X):
        label(names[i], x, 441, 11.5, ink, 0, f600, .12, group=group, maxw=132)
        kind = ('bipolar', 'chop', 'unipolar', 'unipolar')[i] if bank == 'rhythm' else 'unipolar'
        ticks(x, MF.KNOB_Y, kind, group)
        for side, text in zip((-1, 1), ranges[i]):
            th = side * MF.SWEEP / 2
            label(text, x + MF.RANGE_R * sin(th), MF.KNOB_Y - MF.RANGE_R * cos(th) + 2, 9.5, ink, 0, f500, .06, group=group)
        if bank == 'rhythm' and i == 1:
            for t, s in ((1 / 3, '2×'), (2 / 3, '4×')):
                th = (t - .5) * MF.SWEEP
                label(s, x + MF.RANGE_R * sin(th), MF.KNOB_Y - MF.RANGE_R * cos(th), 9.5, ink, 0, f500, .06, group=group)

def build(state):
    """state: base | lit | char. Returns the four knob assemblies."""
    lit = state == 'lit'
    block('Lower shell', 2, 36, 956, 586, 20, -48, -6, body, 4)
    chassis = block('Front housing', 0, 0, 960, 624, 20, -7, 0, body)
    for x in (208, 532):
        cut(chassis, x - 3, 341, 194, 62, 6)
    cut(chassis, 409, 343, 110, 58, 7)
    cut(chassis, 134, 104, 692, 132, 6)
    bevel(chassis, 3.3)
    fascia = block('Anthracite console', 44, 80, 872, 232, 12, -5, 1.5, dark)
    cut(fascia, 134, 104, 692, 132, 6)
    for x in (84, 876):
        cut(fascia, x - 14, 108, 28, 132, 5)
    bevel(fascia, .95)
    block('Display glass', 134, 104, 692, 132, 5, -5, -2.5, glass)
    label('拍子変換', 98, 61, 16, ink, 0, jp, .1)
    stroke(144, 61, 760, 61, 1)
    label('入力  /  出力', 824, 61, 16, ink, 0, jp, .1)
    stroke(32, 424, 928, 424, 1.2)
    stroke(64, 590, 896, 590, 1)
    label('メトロノーム切替', 130, 602, 13, ink, 0, jp, .1)
    label('音色調整', 857, 602, 13, ink, 0, jp, .1)
    for x in (26, 934):
        for y in (62, 598):
            circle('Recess', x, y, 12, 0, .36, well, .15)
            circle('Fastener', x, y, 10.3, .32, 2.25, metal, .88)
            a = (x + y) * .12
            for t in [a, a + pi / 2]:
                stroke(x - 5.8 * cos(t), y - 5.8 * sin(t), x + 5.8 * cos(t), y + 5.8 * sin(t), 2.7, well, 2.28)
    for x, s in [(84, 'IN'), (876, 'OUT')]:
        label(s, x, 94, 11.5, chalk, 1.5, f600, .12)
        block('LED mask', x - 14, 108, 28, 132, 5, 0, .1, well)
        bx = x - 21
        k, top = button('Click', bx + 1, 253, 44, 42, cream, 1.5, lit)
        for x1, y1, x2, y2 in [(-10, 287, -3, 266), (-3, 266, 1, 266), (1, 266, 9, 287), (-10, 287, 9, 287), (-3, 285, 7, 265)]:
            stroke(x + x1, y1, x + x2, y2, 1.65, ink, top + .02)
        lamp(x + 14, 262, lit, top)
    for x, s in zip((136, 312, 488, 664), ('REGENERATE', 'LOCK', 'EVOLVE', 'SYNC')):
        k, top = button(s, x, 254, 156, 40, key, 1.5, lit)
        label(s, x + 74, 274, 11.5, chalk, top, f600, .12)
        lamp(x + 144, 263, lit, top)
    label('ringo', 116, 368, 46, ink, 0, black, -.04)
    circle('Vermilion dot', 83, 347, 7.3, .032, .09, vermilion, 0)
    label('リズム', 82, 403, 14, ink, 0, jp, .1)
    for x, s in ((208, 'INPUT'), (532, 'OUTPUT')):
        label(s, x + 94, 333, 11.5, ink, 0, f600, .12)
        block('LCD seal', x - 3, 341, 194, 62, 6, -7, -3, well)
        block('LCD glass', x, 344, 144, 56, 3, -3, -2.5, lcd)
        k, top = button('Selector', x + 148, 344, 40, 56, cream, -2.6)
        mesh('Down triangle', [(*L.at(x + i, j), top + .02) for i, j in [(159, 364), (168, 380), (177, 364)]], [(0, 1, 2)], ink)
    # Two-position rocker on the Fit parameter: TEMPO left, BAR right. The pressed half sits low.
    label('TEMPO', 439, 333, 11.5, ink, 0, f600, .12)
    label('BAR', 491, 333, 11.5, ink, 0, f600, .12)
    block('Rocker well', 412, 346, 104, 52, 6, -6, -2, well)
    for i, x in enumerate((414, 466)):
        down = (i == 1) == lit
        block('Rocker half', x, 349, 48, 46, 4, -2, 1.5 if down else 5.5, cream, 1.6)
        lamp(x + 24, 361, down, 1.5 if down else 5.5)
    stroke(428, 410, 494, 410, 1.4)
    mesh('Arrow head', [(*L.at(x, y), .03) for x, y in [(494, 406), (501, 410), (494, 414)]], [(0, 1, 2)], ink)
    # Edit-bank selectors and the dedicated Character enable key.
    for y, s, sel in ((328, 'RHYTHM', 'rhythm'), (376, 'CHARACTER', 'character')):
        k, top = button(s, 740, y, 104, 40, key, 0, lit)
        label(s, 798, y + 20, 11.5, chalk, top, f600, .12, maxw=80)
        lamp(752, y + 20, lit, top)
    k, top = button('Character in', 860, 328, 56, 88, persimmon, 0, lit)
    label('CHAR', 888, 382, 11.5, ink, top, f600, .12, maxw=48)
    label('IN', 888, 398, 11.5, ink, top, f600, .12)
    lamp(888, 344, lit, top)
    legends('character' if state == 'char' else 'rhythm', [])
    knobs = []
    for i, x in enumerate(MF.KNOB_X):
        knobs.append(knob(x, MF.KNOB_Y, 0))
    return knobs

def develop(path, w, h, scale):
    img = bpy.data.images.load(str(path))
    a = np.array(img.pixels[:], np.float32).reshape(img.size[1], img.size[0], 4)[::-1, :, :3]
    bpy.data.images.remove(img)
    return a

def falloff(a, x0, y0, W, H):
    """Panel fall-off: brightest at upper left, ~0.85x at lower right (rendering guide §2)."""
    h, w = a.shape[:2]
    xs = (x0 + (np.arange(w) + .5) * W / w) / MF.W
    ys = (y0 + (np.arange(h) + .5) * H / h) / MF.H
    return a * (1 - .075 * (xs[None, :] + ys[:, None]))[:, :, None]

def shoot(name, scale, samples, border=None):
    """Render at scale×2 (2× supersampling per delivered dimension), deliver at scale and below."""
    scene.cycles.samples = samples
    s = 2 * scale
    scene.render.resolution_x = MF.W * s; scene.render.resolution_y = MF.H * s
    x0, y0, W, H = border or (0, 0, MF.W, MF.H)
    scene.render.use_border = border is not None
    scene.render.use_crop_to_border = border is not None
    if border:
        scene.render.border_min_x = x0 / MF.W; scene.render.border_max_x = (x0 + W) / MF.W
        scene.render.border_min_y = 1 - (y0 + H) / MF.H; scene.render.border_max_y = 1 - y0 / MF.H
    path = OUT / (name + '.exr')
    scene.render.filepath = str(path)
    bpy.ops.render.render(write_still=True)
    a = develop(path, W * s, H * s, s)
    a = a[:H * s, :W * s]
    a = falloff(a, x0, y0, W, H)
    out = {}
    for d in sorted({scale, 1}):
        f = s // d
        b = a.reshape(H * d, f, W * d, f, 3).mean(axis=(1, 3))
        out[d] = L.tone_to_srgb8(b)
    os.remove(path)
    return out

if MODE == 'preview':
    knobs = build('base')
    for g, parts in knobs:
        g.rotation_euler.z = -.9
    img = shoot('preview', 1, 8)
    Image.fromarray(img[1]).save(OUT / 'preview.png')
elif MODE == 'face':
    for state in ('base', 'lit', 'char'):
        for o in list(bpy.data.objects):
            if o.type != 'CAMERA' and o.type != 'LIGHT':
                bpy.data.objects.remove(o, do_unlink=True)
        knobs = build(state)
        for g, parts in knobs:
            for o in [g] + parts:
                o.visible_camera = False          # shadow and occlusion stay in the backing
                o.visible_glossy = False
        img = shoot('face-' + state, SCALE, SAMPLES)
        Image.fromarray(img[1]).save(OUT / ('face-%s.png' % state))
        if SCALE > 1:
            Image.fromarray(img[SCALE]).save(OUT / ('face-%s@%dx.png' % (state, SCALE)))
        if state == 'base':
            scene.render.use_border = False
            bpy.context.preferences.filepaths.save_version = 0
            bpy.ops.wm.save_as_mainfile(filepath=str(OUT / 'Ringo.blend'), compress=True)
            # Diagnostic three-quarter view (never shipped as an editor capture).
            for g, parts in knobs:
                for o in [g] + parts:
                    o.visible_camera = True
            scene.camera = angle
            scene.cycles.samples = 16
            scene.render.resolution_x, scene.render.resolution_y = 1296, 852
            scene.render.filepath = str(OUT / 'Construction.exr')
            bpy.ops.render.render(write_still=True)
            a = develop(OUT / 'Construction.exr', 1296, 852, 1)
            Image.fromarray(L.tone_to_srgb8(a)).save(OUT / 'Construction.png')
            os.remove(OUT / 'Construction.exr')
            scene.camera = front
    import json
    (OUT / 'print.json').write_text(json.dumps(printed, ensure_ascii=False, indent=1))
elif MODE == 'dials':
    knobs = build('base')
    T = MF.DIAL_TILE
    only = [int(a) for a in args[3].split(',')] if len(args) > 3 else range(4)
    keep = {'Front housing', 'Lower shell', 'L1 soft key', 'Studio 45'}
    for i in only:
        x = MF.KNOB_X[i]
        g, parts = knobs[i]
        # Only the plate and this knob reach the blended radius (≤ 54 px); everything else is excluded
        # from the render so each frame syncs a tiny scene. Lighting (sun + world) is unchanged.
        mine = {o.name for o in [g] + parts}
        for o in bpy.data.objects:
            if o.type not in ('CAMERA', 'LIGHT'):
                o.hide_render = not (o.name in mine or o.name.split('.')[0] in keep)
        atlas = {d: np.zeros((11 * T * d, 11 * T * d, 3), np.uint8) for d in sorted({1, SCALE})}
        for f in range(MF.FRAMES):
            g.rotation_euler.z = -((f / (MF.FRAMES - 1)) - .5) * MF.SWEEP
            img = shoot('dial', SCALE, SAMPLES, (x - T // 2, MF.KNOB_Y - T // 2, T, T))
            for d, a in img.items():
                atlas[d][(f // 11) * T * d:(f // 11 + 1) * T * d, (f % 11) * T * d:(f % 11 + 1) * T * d] = a
            print('knob', i, 'frame', f, flush=True)
        Image.fromarray(atlas[1]).save(OUT / ('dial%d.png' % i))
        if SCALE > 1:
            Image.fromarray(atlas[SCALE]).save(OUT / ('dial%d@%dx.png' % (i, SCALE)))
