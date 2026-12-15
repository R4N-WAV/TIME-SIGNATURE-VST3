"""Face geometry and kit face rules for Ringo.

  python3 tests/layout.py --manifest        generated files agree with tools/manifest.py (no kit needed)
  python3 tests/layout.py [render dir]      also the kit's full F1–F9 face check on every rendered state

The kit is read from ../4-UI-KIT or $KIT. Texts come from the render's own print record (print.json).
"""
import json, os, sys, subprocess, tempfile
from pathlib import Path
ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / 'tools'))
import manifest as MF

# 1. One source of geometry: the generated header and JSON must equal the manifest.
assert (ROOT / 'src/Layout.h').read_text() == MF.header(), 'src/Layout.h is stale: run python3 tools/manifest.py'
assert json.loads((ROOT / 'assets/studio/face.json').read_text()) == json.loads(json.dumps(MF.describe(), ensure_ascii=False)), \
    'assets/studio/face.json is stale'
for e in MF.ELEMENTS:
    x, y, w, h = e['box']
    assert x >= 0 and y >= MF.BAR and x + w <= MF.W and y + h <= MF.H, e['name']
print('manifest: Layout.h and face.json agree,', len(MF.ELEMENTS), 'elements')
if '--manifest' in sys.argv:
    sys.exit(0)

kit = Path(os.environ.get('KIT', ROOT.parent / '4-UI-KIT'))
renders = Path(sys.argv[1]) if len(sys.argv) > 1 else ROOT / 'assets/studio'
printed = json.loads((renders / 'print.json').read_text()) if (renders / 'print.json').exists() else \
    json.loads((ROOT / 'assets/studio/print.json').read_text())
ROLE = {(11.5, 600): 'controlLabel', (9.5, 500): 'rangeLabel'}
SWITCH = {'TEMPO', 'BAR', 'RHYTHM', 'CHARACTER', 'CHAR', 'IN', 'REGENERATE', 'LOCK', 'EVOLVE', 'SYNC'}
failed = False
for state in ('base', 'lit', 'char'):
    desc = MF.describe()
    desc.update(product='Ringo', inkMode='dark', wearLevel=1, renderPipeline='blender-4.3.0 Cycles (tools/studio.py)',
                lightPanel='PASS')
    texts = []
    for t in printed:
        if t.get('family') is None:
            continue    # wordmark and Japanese ornament: free product artwork, not functional print
        role = ROLE.get((t['size'], t['weight']), 'note')
        if role == 'controlLabel' and t['text'] in SWITCH:
            role = 'switchLabel'
        texts.append(dict(text=t['text'], role=role, family=t['family'], size=t['size'], weight=t['weight'], kind='print'))
    desc['texts'] = texts
    with tempfile.NamedTemporaryFile('w', suffix='.json', delete=False) as f:
        json.dump(desc, f, ensure_ascii=False)
    r = subprocess.run([sys.executable, str(kit / 'tools/face_check.py'), str(renders / f'face-{state}.png'), f.name],
                       capture_output=True, text=True)
    print(f'--- face-{state}.png')
    print(r.stdout.strip())
    failed |= r.returncode != 0
sys.exit(1 if failed else 0)
