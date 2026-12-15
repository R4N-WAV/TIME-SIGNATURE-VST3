# Ringo · 4 Audio

Windows x64 VST3 rhythmic processor, 1.0.0-beta.2 development build. The Windows binary has been exercised in a custom SDK host under Wine. The approved Concept 02 face was modeled in Blender and rendered in Cycles. Musical evaluation and FL Studio 25 testing remain open.

## 3D editor

The editor uses an orthographic Cycles render at 960 × 624. The shell, glass, keys, screws, raised caps, fluted grips and legends have their own geometry. The audio thread does no 3D rendering. The Windows editor selects among 121 rendered angles per knob. Changes between angles do not quantize the audio parameter. The waveform, LCD digits, lamp states and metering are live. Click Character to switch the four knobs and click again to enable processing.

The optional review ZIP includes the editable scene in Studio/Ringo.blend. Editor.png and Character.png are captures of the VST3. The angled docs/Construction.png shows the housing with its displays off. Open the scene and select either the Editor or Construction camera to inspect it. The project uses 4 pixels per mm. Material wear is light. The Japanese legends describe meter transformation, input/output, rhythm, metronome switching and tone adjustment.

## Installation and first listen

1. Close the DAW. Extract the evaluation ZIP. Copy the **Ringo.vst3** folder with its Contents folder intact to `C:\Program Files\Common Files\VST3\`.
2. In FL Studio 25, open Manage plugins and run Find installed plugins. Load Ringo as an effect on a drum loop aligned to the host tempo. Use a new test project first. The build is unsigned.
3. Start at Init. Select **Seven Steps** with the preset browser. Listen for a new downbeat every seven eighths. At 120 BPM it returns every 1.75 seconds. Select **Bar** under the arrow for a cycle of 2 seconds instead.
4. Toggle the two metronomes separately and together. Their downbeats should coincide without a level jump. The SET menu offers click printing when the host reports an offline render. Turn both clicks off for a real-time bounce.
5. Try **Crooked Pocket**, **Eleven After Midnight** and **Heavy Hands**. Compare near-silent tails, hard kicks, wide stereo loops and sustained bass. Save, reopen and bounce twice from the same transport position.

Comparison.wav contains an original synthesized drum test at 120 BPM rendered by the independent engine. At 0 seconds it is dry, at 4 seconds it changes to 7/8, and at 11 seconds it adds swing, subdivision, variation, shorter gates and Character. The clip ends at 18 seconds. The pattern and the Wine editor capture use different test signals.

## Controls

* Sync follows host meter when available. Host tempo always drives scheduling, with 120 BPM fallback. Choosing input manually turns Sync off. Denominator d means 4/d quarter notes per pulse, including d=12.
* Both signature menus offer 1–32. Set group starts on the output menu by checking the first beat of each group. For 2+2+3 in 7/8, start at 1, 3 and 5. The first beat is implicit. Auto restores the default. Click the arrow area to switch between Tempo and Bar.
* Rhythm controls Swing, Chop, Variation and Gate. Chop selects 1, 2, 4 or 8 slices per output pulse. Variation sets substitution probability. Gate shortens tails. Drag vertically, hold Shift for precise control, use the wheel, double-click to reset or use the arrow keys after clicking.
* Character switches the bank to Colour, Punch, Thickness and Clarity. Click Character again to enable or disable processing. Its small light shows the audio state. Returning to Rhythm keeps the sound. Character starts off.
* Regenerate changes the pattern seed and introduces 25% variation if it was zero. Lock prevents regeneration and holds the current evolution seed. Evolve varies the sequence each output bar. It doesn't freeze the incoming sound.
* Click the display to cycle Slice, Scope and Compare. Drag the Mix bar horizontally. Meters show recent signal peaks. The preset window supports Up, Down, Return and Escape. SAVE writes a local .ringo snapshot, SET opens one, UNDO restores the last preset. A/B and Copy/Paste are local to the open editor.
* Reported latency is 24 ms rounded to the nearest sample. Allow at least a bar of lead-in for repeatable comparisons. In a fresh start the engine can only reference audio received so far. A seek clears history. Reported host loops are unwrapped to preserve independent output cycles. A host that does not report its loop range can cause reinitialization on wrap.

## Build and test

The source for the plugin, installer and tests lives here. R4N-LAUNCHER distributes published builds. The development build adds the 4 Audio vendor to both VST3 class records and Windows file properties. It keeps the original plugin ID and Fx|Tools classification.

On Debian 13, run these commands from a clean checkout.

```sh
sudo apt-get install ca-certificates curl unzip make g++ g++-mingw-w64-x86-64-posix nsis
bash tools/dependencies.sh
make -j2 test measure installer host
```

The dependency script downloads pinned Steinberg SDK revisions into build/. The VST3 bundle is in build/package/ and the x64 installer is in dist/. GitHub Actions builds from this repository and tests the installer, file properties, plugin metadata, DSP, editor and uninstall on Windows. The Ringo-Windows-x64 artifact contains the installer after verification. This workflow does not publish releases.

For a local editor test with Wine and an active display, run `(cd build && wine host.exe > hostlog)` and check for PASS. To create the optional review ZIP, install FFmpeg and zip, then run `bash tools/package.sh`. The Windows host executable also runs directly beside the Ringo.vst3 binary on Windows. See [engineering notes](docs/Engineering.md) for the original evaluation results.

## Rebuilding the artwork

The checked-in assets in assets/studio suffice for a normal plugin build. To regenerate them, place [4-UI-KIT](https://github.com/R4N-WAV/4-UI-KIT) at commit `9bc5cc37a2886612ed10b9a6ea1c7f8dfdff5953` beside the checkout and use Blender 4.3.2 with Cycles, NumPy, SciPy and Pillow available to its Python interpreter, plus Node.js with Playwright and Chromium. Run `make studio` and then `make plugin host`. CHROME can specify a Chromium binary and THREADS controls Cycles CPU threads. The kit reference page supplies the toolbar states, mark, icons and measured control coordinates. Its font requests use the corresponding fonts bundled with four_ui. The native editor draws the active preset name.

Run `python tests/layout.py` for the kit F8 and F9 checks on interactive bounds. Run `blender -b assets/studio/Ringo.blend --python-exit-code 1 -P tests/studio.py` to verify the saved scene. Run the host in the build directory and redirect its standard output to hostlog. The package script expects a successful hostlog newer than the plugin plus both raw captures.
