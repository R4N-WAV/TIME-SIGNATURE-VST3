# Ringo · 4 Audio

Windows x64 VST3 rhythmic processor, **1.0.0-beta.4** (numeric 1.0.0.4). Ringo re-cuts a drum loop into a new
meter in real time: choose an output signature, hear where the downbeat moved, change the grouping by ear, audition
a new pattern and add Character. Reported latency is 24 ms. Musical acceptance and FL Studio testing by the owner
remain open; see [release notes](docs/RELEASE_NOTES.md) for what changed. Projects made with an earlier build keep the beta.3 sound until you
choose the new one in Settings.

## First listen (two actions)

1. Load Ringo on a drum loop in a 4/4, 120 BPM project. Init is neutral: the output is the input, delayed by 24 ms.
2. Click the **OUTPUT** display and pick **7/8**. The phrase now returns every **1.750 s**. Flip the **TEMPO / BAR**
   rocker to **BAR** and it returns every **2.000 s** instead (seven pulses squeezed into the input bar).
   The display line shows exactly that: `4/4 → 7/8 · 2+2+3 · 1.750 s · TEMPO`.
3. Open the output picker again and choose **3+2+2**: the secondary accents move. Click **REGENERATE** for a new
   pattern; the display says how many slots changed. Click **CHAR IN** (orange key) to hear Character from either bank.

## Controls

* **INPUT / OUTPUT displays** open an in-plugin picker: ten common signatures commit in one click, an editable
  `N/D` field takes any pair from 1/1 to 32/32 (nonbinary denominators such as 8/12 included), N±/D± steppers,
  Return applies and Escape cancels without writing anything. The input picker shows Host Sync; a manual input
  turns Sync off in the same edit. The output picker shows the beat cells, the resulting partition and ordered
  partition presets (7/8: AUTO 2+2+3, 3+2+2, 2+3+2). Toggle cells to stage a custom grouping, Return applies.
* **TEMPO / BAR** is the Fit parameter. Tempo keeps the written output pulse; Bar fits the output pulses into the
  input bar. When both give the same length the display says **SAME LENGTH**.
* **RHYTHM / CHARACTER** choose which four parameters the knobs edit. They never change the sound.
  **CHAR IN** switches Character processing on or off in one click from either bank.
* Knobs follow the 4 UI KIT control contract: 250 px drag for the full range on either axis (up or right
  increases), Shift for ×0.1, double-click or Ctrl+click to reset, wheel 1 % per notch (Shift 0.1 %), keyboard
  arrows/Page keys/Home, Return or a double-click on the value line in the display for typed entry, right-click for
  the host's parameter menu. Swing has a 6 px detent at the centre. **Chop** is a four-position selector
  (1×, 2×, 4×, 8×) on its original continuous host lane: host 25/50/75/100 % decode as 1×/2×/4×/8× exactly as in
  earlier builds, the face writes the canonical stops 0, 1/3, 2/3 and 1.
* **REGENERATE** picks a seed whose pattern really differs (and sets Variation to 25 % if it was zero).
  **EVOLVE** changes the pattern every output cycle while Variation is above zero (clicking it at zero raises
  Variation to 25 % in the same edit). **LOCK** holds the pattern that is sounding. **SYNC** follows the host meter.
* The display: **VIEW** Slice (real joins), Scope (output) or Compare (time-aligned input and output); MIX;
  a cycle ruler with group starts and live position; status flags such as DENSE, PRIMING, RAISE VARIATION, LOCKED.
* The top bar and Browser sheet follow the 4 UI KIT: presets ◀ ▶, preset window (search, All/Factory/User/★,
  categories, favourites, Save As, Rename, Delete, Show Folder; arrow keys audition without closing), Save, Revert,
  A/B, Copy/Paste, settings (print clicks offline, preset folder, and the sound version of an older project), ⋯ (import .ringo, reset, version) and BYPASS.
  User presets live in `Documents\4 Audio\Ringo\Presets`, favourites in `%APPDATA%\4 Audio\Ringo`.

## Build and test

On Debian 13 or Ubuntu 24.04, from a clean checkout:

```sh
sudo apt-get install ca-certificates curl unzip make g++ g++-mingw-w64-x86-64-posix nsis python3
bash tools/dependencies.sh
make -j2 test measure installer host
```

`make test` runs the original engine assertions (tests/engine.cpp), the beta.3 gates on the frozen sound (tests/beta3.cpp),
the beta.4 gates (tests/beta4.cpp) and the geometry manifest check. `make listening` writes a blind listening pack. `make probe` reproduces every measurement in the engineering data pack (old
numbers are in docs/beta3, beta.4 evidence in docs/beta4). The installer is `dist/Ringo-1.0.0-beta.4-win-x64-setup.exe`; it installs the
standard bundle `Common Files\VST3\Ringo.vst3` and upgrades earlier builds in place. GitHub Actions builds on Linux,
then installs on a Windows runner, checks file properties, runs `build/host.exe` against both the built and the
installed binary (factory records, state, automation, editor interaction and captures at 100/125/150/200 %),
runs Steinberg's official validator and uninstalls. Separate jobs compare real window pixels, reopen the editor, drive
every menu, damage saved state, render beta.3 projects through both builds and time the callback. Nothing is published.

The version lives only in `src/Version.h`. Vendor **4 Audio**, category **Fx|Tools**, name **Ringo** and the class
ID `34417564 52696E67 B12A41F3 AB5D1901` are unchanged.

## Artwork

The face is an orthographic Cycles render (Blender 4.3, kit rig L1, which passes the kit's light panel check) at
2× with 2× supersampling, delivered at 1× and 2×. All face text is printed in the render. Three states (base, lit
keys and lamps, Character print) and 121 in-context frames per knob position are composited by the editor; the
display, LCD digits and meters are live. Geometry has one source, `tools/manifest.py`, which generates
`src/Layout.h` and `assets/studio/face.json`. To re-render: place 4-UI-KIT at 9bc5cc3 beside the checkout and run
`BPY_PYTHON=<python with bpy 4.3 and numpy<2> bash tools/render.sh`; it finishes with `python3 tests/layout.py`,
the kit's F1–F9 face check on every state.
