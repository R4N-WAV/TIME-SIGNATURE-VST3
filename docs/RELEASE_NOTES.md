# Ringo 1.0.0-beta.4 · release notes

Prerelease by 4 Audio, following 1.0.0-beta.3. Bundle name, vendor, category, class ID, the 25 parameters with their
ranges and defaults, the 64 factory presets and the reported 24 ms latency are unchanged. Installing over an earlier
build upgrades in place.

## What changed

| Area | beta.3 | beta.4 |
|---|---|---|
| Editor | Hovering or playing could show pieces of the panel at the wrong height: the paint copied the wrong rows of the picture | Every paint shows one complete frame at fixed coordinates. 1000 random partial repaints per scale at 100–200 % on Windows: no wrong pixel |
| Top bar and preset menu | Approximated the 4 UI KIT | Drawn from the kit's own layout and reference: whole-pixel strokes, frosted glass, kit icons, 75° stamps, kit scroll order |
| Pickers, settings, ⋯ menu | Windows popup menus for settings and ⋯ | One Ringo console style inside the plug-in, by mouse and by keyboard. An outside click only closes |
| Thickness | A fixed low band lift | Four independently controlled bands that hold the attack and bring up the body (+1.9 dB body against onset on an isolated 180 Hz hit) |
| Punch | +4.7 dB attack against tail at 100 % | +9.0 dB, level trimmed so it does not simply get louder |
| Clarity | +1.3 dB of highs against mids at 100 % | +4.0 dB, restrained when the highs are already loud |
| Colour | Odd harmonics only | Second and third harmonic together (H2 −22, H3 −23 dBc at 100 %), aliasing below −118 dBFS on the test tone, no loss in mono |
| Metronomes | Short 3 ms ticks, one could swallow the other | 24 ms clicks with about 11 dB more energy, separate pitches for input and output, both always sound |

## Your existing projects

A project or user preset saved with an earlier build keeps **the beta.3 sound**, sample for sample. The display says
BETA.3 SOUND. To use the new sound, open Settings (the gear) and choose *Sound: beta.4*; Revert goes back, and the other A/B slot
is not touched. New instances and factory presets use the new sound.

* beta.3 cannot read user presets saved by beta.4.
* If a host restores only parameter values and not Ringo's saved state, Ringo cannot tell that the project is older
  and uses the new sound.

## Still open

Listening approval, FL Studio, Cubase and PluginDoctor are pending. The installer is not digitally signed, so Windows
may show a SmartScreen notice. Latency stays at 24 ms: shorter settings were tested and changed which hits were
chosen in some dense patterns.

---

# Ringo 1.0.0-beta.3 · release notes

Prerelease of Ringo 1.0.0 by 4 Audio. It replaces 1.0.0-beta.1 (owner-tested, 28f3bc5) and 1.0.0-beta.2 (b29de8b,
packaging and vendor records). Bundle name, vendor, category, class ID, the 25 parameter IDs and ranges, the 64 factory
presets, host state and the 24 ms latency are unchanged. Installing over either earlier build upgrades in place.

## What sounds different, on purpose

Every item below is measured in `docs/beta3/probe-beta2-baseline.txt` (old) and `docs/beta3/probe-beta3.txt` (new),
48 kHz, 120 BPM, the tests/engine.cpp loop, final 8 s compared.

| Area | beta.1/beta.2 | beta.3 |
|---|---|---|
| Grouping | 7/8 Auto 2+2+3 and 3+2+2 rendered sample-identical once history filled | A linked accent contour per written pulse (downbeat, other group starts, weak pulses) makes grouping audible: Δ −11.5 dB (Tempo) and −12.7 dB (Bar); attack contrast strong vs weak pulses 4.3 dB |
| Regenerate | Seeds 7920 and 15839 at 25 % produced identical audio (no slot selected) | A ranked plan always replaces at least one eligible slot; Regenerate accepts only a seed whose plan differs. Seeds 7920/15839 now replace different weak slots |
| Evolve / Lock | Evolve could change nothing; Lock held the base seed | Evolve rotates the plan each output cycle when Variation > 0 (clicking it at 0 raises Variation to 25 %); Lock captures the sounding seed and unlocking continues the same plan |
| Swing | Odd/even pairing counted from the bar, so odd-length bars swung differently on alternate cycles | Pairs are relative to each group start, identical every cycle (7/8 +80 %: boundaries 0, 1.344, 2, 3.344, 4, 5.344, 6, 7) |
| Joins | 5 ms countdown overwritten on short cells; 1/32→32/32 8× produced no cut markers | Each join is planned once and faded into the boundary from the new source; very dense grids coalesce physical switches (≥1 ms) and report DENSE (12 000 switches, 49 152 logical cells in 12 s) |
| Gate | Restarted from a negative age at every cell | Raised-cosine edge at (4 % + 96 % · Gate) of the actual swung cell, exact unity at 100 %; measured duty 0.520 at 50 % |
| Character | Colour at 50 % gave H3 −60.3 dBc; bands were a light boost | Four independent mechanisms: Thickness (level-relaxed 38–175 Hz band), Clarity (attack-restrained presence above 3.8 kHz), Punch (attack vs body gain), Colour (8× oversampled odd residual with 4 ms/85 ms memory, H3 −37.7 dBc at 50 %). The 64-sample FIR round trip sits inside the existing 24 ms. Worst alias line on a 17 984 Hz −6 dBFS sine at Colour 100 %: −123.8 dBFS |
| Character enable | The first click on CHARACTER only selected the bank | CHAR IN is its own key; the bank keys never change sound |

Equal-length settings still null where they should: 4/4 Tempo vs Bar, 8/8 Tempo vs Bar, Chop on an identity mapping
without Gate or Variation. The display says SAME LENGTH rather than faking a difference.

**Chop compatibility.** The host lane stays continuous. Values decode exactly as before (floor(3.999·v): host
25 % → 1×, 50 % → 2×, 75 % → 4×, 100 % → 8×). The face now writes the canonical stops 0, 1/3, 2/3, 1 and shows 1×/2×/4×/8×;
opening an old project never rewrites a value.

**Recalled projects.** Old sessions load with their saved values. Because grouping, Gate, swing pairing and Character
are now real, an old 7/8 or Character setting will sound different from beta.1. Host state keeps the legacy 25-double
block and adds a versioned extension (A/B slots, preset identity and names, view, bank) that earlier builds ignore.

## Editor

New in-plugin signature picker, TEMPO/BAR rocker, CHAR IN key, live 4 UI KIT top bar on smoked glass, Browser sheet
with user presets and favourites, the kit control contract on every knob, host parameter menu on right-click, host
content scaling (1×/2× assets), dirty-region painting, and a re-rendered physical face (separate cap, lip, skirt
and pointer, printed scales and range labels, in-context dial frames). Labels sit above the controls in Archivo
Expanded print.

## Not verified in this build

No owner listening approval, FL Studio 25, Cubase or PluginDoctor run was possible in the build environment. Windows
behaviour is verified only by the CI runner (installer, file properties, factory records, custom host, editor
captures, official validator) — see the CI artifacts of the commit. The installer is not digitally signed.
