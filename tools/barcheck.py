"""T02: Ringo's native bar (host.exe --bar) against the 4 UI KIT reference page (tools/topbar.cjs with FACE=1).

  python3 tools/barcheck.py <native captures> <reference renders> <output folder>

Checks every key's ink box (within one device pixel), the outline's stroke in whole device pixels and the contrast of
the bar's ink over the glass. Writes one sheet per scale: native, reference, amplified difference.
"""
import re, sys, pathlib
import numpy as np
from PIL import Image

native, reference, out = map(pathlib.Path, sys.argv[1:4])
out.mkdir(parents=True, exist_ok=True)
items = [(m[1], *map(int, m.groups()[1:])) for m in
         re.finditer(r'\{"(\w+)", (\d+), (\d+), (\d+), (\d+)\}', open('assets/studio/BarLayout.h').read())]
states = ['a', 'b', 'bypass', 'copied', 'hover-save', 'pressed-copy', 'edited']
load = lambda p: np.asarray(Image.open(p).convert('RGB')).astype(float) / 255
lum = lambda c: (np.where(c <= .04045, c / 12.92, ((c + .055) / 1.055) ** 2.4) * [.2126, .7152, .0722]).sum(-1)
bad = 0
for scale in (100, 125, 150, 175, 200):
    s, rows = scale / 100, []
    worst = edge = 0
    for state in states:
        a, b = load(native / f'bar-{state}-{scale}.bmp'), load(reference / f'{state}-{scale}.png')
        h, w = min(a.shape[0], b.shape[0]), min(a.shape[1], b.shape[1])
        a, b = a[:h, :w], b[:h, :w]
        d = np.abs(a - b).max(-1)
        worst = max(worst, d.mean())
        rows += [a, b, np.repeat(np.minimum(1, d * 2)[..., None], 3, -1), np.ones((6, w, 3))]
        for name, x, y, kw, kh in items:
            if name in ('separator', 'spacer', 'mark'):
                continue
            box = np.s_[int(y * s) - 2 if y else 0:int((y + kh) * s) + 3, int(x * s) - 2:int((x + kw) * s) + 3]
            faint = name == 'paste' and state != 'copied'
            def ink(im):
                g = im[box].mean(-1)
                ground = np.median(im[2:int(4 * s)].mean(-1))
                m = g < ground * (.8 if faint else .55)
                ys, xs = np.nonzero(m)
                return np.array([xs.min(), ys.min(), xs.max(), ys.max()]) if len(xs) else None
            p, q = ink(a), ink(b)
            if p is None or q is None:
                print(f'  {scale}% {state} {name}: no ink'); bad += 1; continue
            e = np.abs(p - q).max()
            edge = max(edge, e)
            if e > 1:
                print(f'  {scale}% {state} {name}: ink box {p} against {q}'); bad += 1
    a = load(native / f'bar-a-{scale}.bmp')
    _, x, y, kw, kh = next(i for i in items if i[0] == 'save')
    column = a[:, int((x + kw / 2 - 6) * s)].mean(-1)       # top edge, away from the icon
    top = column[int(round(y * s)) - 1:int(round(y * s)) + 4]
    stroke = int((top < .15).sum())
    want = max(1, int(s * 1 + .5)) if scale != 125 else 1
    clear = np.concatenate([a[:int(5 * s)].reshape(-1, 3), a[int(34 * s):int(38 * s)].reshape(-1, 3)])
    con = (lum(clear) + .05) / .05
    share = 100 * (con >= 4.5).mean()
    bad += stroke != want or share < 95
    print(f'{scale}%: largest ink-box difference {edge} px, top stroke {stroke} px (kit {want}), mean difference {worst*255:.2f}/255, '
          f'black on glass {np.percentile(con, 1):.1f}:1 at the first percentile, {share:.1f} % at or above 4.5:1')
    Image.fromarray((np.concatenate([r if r.shape[1] == w else r[:, :w] for r in rows]) * 255).astype('uint8')).save(out / f'bar-{scale}.png')
print('BAR FAILED' if bad else 'BAR PASS')
sys.exit(bool(bad))
