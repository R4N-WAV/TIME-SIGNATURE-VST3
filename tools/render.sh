#!/bin/bash
# Run from the repository root with the sibling kit and the tools in README.md.
set -euo pipefail
mkdir -p ../work/cache ../work/blender-config assets/studio
export XDG_CACHE_HOME="$(cd ../work/cache && pwd)"
export BLENDER_USER_CONFIG="$(cd ../work/blender-config && pwd)"
for variant in final dials; do
    blender --background --factory-startup --threads "${THREADS:-2}" --python-exit-code 1 --python tools/studio.py -- "$variant"
done
node tools/topbar.cjs
cp ../work/{Ringo.blend,face1.png,alternate.png,dials.png,BarLayout.h,bar[0-7].png} assets/studio/
cp ../work/Construction.png docs/
