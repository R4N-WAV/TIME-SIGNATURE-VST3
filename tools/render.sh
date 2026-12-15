#!/bin/bash
# Re-render Ringo's face states and dial frames (Blender 4.3 Cycles, rig L1), then refresh the
# generated geometry, bar layout and assets. Needs the kit at 9bc5cc3 beside the checkout (or KIT),
# a Python with bpy 4.3 and numpy<2 (BPY_PYTHON), and Node with Playwright for the bar layout.
set -euo pipefail
KIT=${KIT:-../4-UI-KIT}
PY=${BPY_PYTHON:-python3}
WORK=${RINGO_WORK:-../work/render}
mkdir -p "$WORK"
python3 tools/manifest.py
KIT=$KIT node tools/topbar.cjs
cp "$KIT"/generated/{TopBarTokens.h,PresetMenuTokens.h,ControlTokens.h} assets/studio/
cp "$KIT"/assets/brand/4_black.png assets/brand/
export KIT RINGO_WORK=$WORK
"$PY" tools/studio.py -- face 2 "${SAMPLES:-32}"
"$PY" tools/studio.py -- dials 2 "${SAMPLES:-32}"
cp "$WORK"/face-{base,lit,char}{,@2x}.png "$WORK"/dial[0-3]{,@2x}.png "$WORK"/print.json assets/studio/
cp "$WORK"/Ringo.blend assets/studio/
cp "$WORK"/Construction.png docs/
KIT=$KIT python3 tests/layout.py assets/studio
