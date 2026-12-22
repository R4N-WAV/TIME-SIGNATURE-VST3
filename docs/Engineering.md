# Ringo 1.0.0-beta.4 · engineering notes

Drum-first causal slice processor, native Steinberg SingleComponentEffect, Win32/GDI+ editor, MinGW build. This
document records the signal path, the reasons behind each beta.3 change and the evidence. Raw measurements:
`docs/beta3/`. Release notes: `docs/RELEASE_NOTES.md`.

## beta.4 at a glance

Sound revision 1 is the beta.4 Character and clicks; revision 0 is the beta.3 code, frozen in `src/Legacy.h`. Rhythm, latency
and routing are shared. The sections below describe the shared engine and revision 0; this one lists what revision 1
and the new editor add. Evidence and rulings: `docs/beta4/README.md`.

**Thickness** (`Body`): one-poles at 95, 400 and 3500 Hz split the linked signal into four bands that sum back to the
input exactly. Each has a 2 ms power, a 400 ms reference, a relative threshold with an 8 dB knee, its own attack and
release and a 160 ms recovery that returns part of the reduction as body. Above-knee slopes .55/.72/.56/.40 dB per dB.

**Punch and Clarity**: fast/slow contrast with a lower floor and up to +10/−2.8 dB, −5 dB trim; Clarity moves 1.6 dB out of
400–3500 Hz and adds up to 8 dB above it, less as the highs get louder, −2 dB trim.

**Colour**: 8x oversampled as before, drive to 8, plus an even term that follows only what left and right have in common,
so opposite channels never cancel in mono. An envelope-gated compensation returns up to 5 dB.

**All four together** return up to 3 dB, in proportion to the product of the four knobs.

**Clicks**: `gain · sin(2πft) · e^(−180t)` for 24 ms; input 990/1485 Hz, output 1320/1584/1760 Hz; two voices per clock,
no lockout between clocks, coincident voices at 1/√2.

**Switching revision** warms the incoming path for 200 ms and crossfades over 10 ms. The processor publishes what the editor
shows as one block through a sequence lock; the callback never allocates, locks or touches files.

**State**: the beta.3 format plus a tail `R4RV`, uint32 4, four codes (A current, A saved, B current, B saved). No
tail means revision 0; a damaged tail rejects the whole load. User presets are version 2, 209 bytes, with one revision byte.

**Editor** (`src/Editor.cpp`, `src/Surface.h`): face, bar, live display and overlays are composed into one DIB section of the
client's exact size and copied with BitBlt at identical source and destination coordinates. A paint region only clips
that copy. beta.3 cropped a top-down DIB in `StretchDIBits`, whose source origin is the bottom, so a partial repaint
showed other rows. Time-driven changes happen in one 33 ms timer, never while painting.

## Timeline

```
n  input sample (clock)      L = round(0.024 Fs)   published latency (1152 @ 48 kHz)
u = n − R  rhythm render      H = 64                Character FIR round trip, inside L
v = n − L  output sample      R = L − H             rhythmic render delay (1088 @ 48 kHz)

base[u]  = neutral ? input[u] : contour[u] · gated joined taps[u]
shaped[v] = Character(base[u])            (linear path delayed 64, odd residual added)
wet      = lerp(base[v], shaped[v], CharacterEnable)   5 ms raised-cosine ramps
core     = lerp(dry[v], wet, Mix);  clicks added;  soft knee above 0.95 only when processing
out      = lerp(core, dry[v], Bypass)
```

When nothing sound-changing is active the output is the delayed input sample for sample, including peaks above 0.95
(verified for Init, bypass, Mix 0 and Character with all knobs at zero on impulse, 0.99 transient, silence, 30 Hz,
1 kHz and 15 kHz). Anti-phase input stays exactly anti-phase with every stage at maximum, L=R stays mono, and a
left-only input never leaks right: every detector is linked (max |L|,|R|) and every nonlinearity is odd.

## Clock and boundaries (src/Engine.h, Grid)

`I = 4·InN/InD`, `O = 4·OutN/OutD`. Tempo uses an output bar of O quarters, Bar uses I, with OutN pulses either way.
One boundary function serves taps, gate, contour, markers and the editor. Swing offsets odd cells by 0.43·s counted
from the start of their own group; group starts never move. Boundaries are evaluated from absolute quarter positions
and rounded once per event (ties later), so a 44.1 kHz/127 BPM 7/8 bar lands at 0, 72921, 145843, 218764, 291685,
364606, 437528 and 1400 pulse markers over 200 bars stay within 0.496 samples of the analytical clock.

Source slots: `M = max(1, round(I·OutD/4·C))`, `K = OutN·C`, `src0 = floor(j·M/K + .5) mod M`. The tap for cell j
reads the latest occurrence of its source phase within a 12 ms lookahead (clamped so every read is already written).
History is indexed by a stamp every 32 samples, so tempo changes map past phases by their own tempo. Insufficient
history falls back to the latest complete source slot, then to aligned live input, and shows PRIMING.

## Joins, gate and dense grids

Each boundary is planned once, W = min(5 ms, 0.4·shorter adjacent cell) ahead of it: the new source is chosen
(attack search, then waveform match on stationary material), and the old and new taps are crossfaded with a
raised cosine that completes exactly at the boundary, so the new attack is intact. Gate: end = (0.04 + 0.96 g)·T of
the actual swung cell, raised-cosine edge min(5 ms, 0.03 T, end/2), blended to exact unity over g = 0.97…1.
Cells shorter than 1 ms coalesce into ≥ 1 ms physical switches, integrate gate duty and report DENSE; logical cells
are counted arithmetically.

Attack search: normalised positive novelty over three linked bands, score = flux / (slow + 0.003), threshold 0.35,
local maximum, proximity weighting, walk back up to 1 ms to the foot. Correlation: ≤ 65 lags × 24 points, 17 × 12
below 10 ms cells, none below 3 ms.

## Grouping contour

Activated for a changed signature or an explicit mask. Per written pulse: weight 1 (downbeat), 0.85 (other group
starts), 0.17 (others); `A = (1−b)·w·exp(−t/0.42T) + b·wNext`, gain `−4 + 6A` dB plus one static per-pattern
equal-energy trim (|trim| ≤ 2 dB). Linked across channels, before Character. Neutral (same meter, Auto, no swing,
variation, chop or gate) stays exact.

Headroom note: on hot material the downbeat can rise about 4 dB above the input and meet the 0.95 soft knee. The
knee keeps the output bounded; it is not a limiter.

## Plan, Regenerate, Lock, Evolve

`makePlan` ranks eligible destination slots (all but the first downbeat; weak cells before group heads, one weak cell
reserved by seed modulo their count) and replaces exactly clamp(round(V·E), 1, E) of them with a non-identity source.
Regenerate tries up to eight +7919 steps and commits the first seed whose plan differs, with Variation, in one host
group edit. Evolve uses `(seed + 761·cycle) & 65535` when Variation > 0. Lock captures the sounding seed; unlock
solves for the cycle offset (761 is invertible mod 65536) so the plan continues unchanged.

## Character

Implements data pack §6.2–6.3 exactly; an isolated check reproduces every model vector within 0.01 dB:
Thickness +2.20/+3.40/+0.27/+0.06 dB at 30/90/1000/8000 Hz; Clarity +0.001/+0.004/+0.294/+2.807 dB; Punch +5.33 dB
(0–10 ms) and −0.49 dB (50–100 ms) on a 160 Hz decay; Colour H3 −51.68/−37.66/−29.16/−23.43 dBc at 25/50/75/100 %
on a −18 dBFS 1 kHz sine (beta.1: −71.20/−60.28/—/−47.46). Colour runs at 8× below 88.2 kHz, 4× to 176.4 kHz, 2× above,
with Kaiser-windowed 64M+1 tap filters (32 base samples each). Worst in-band line for a 17 984 Hz −6 dBFS sine at
Colour 100 %: −123.83 dBFS at 6336 Hz.

## Plugin layer (src/Plugin.cpp)

Host automation: discrete parameters apply at their sample offset; continuous lanes (Swing, Variation, Gate, Mix,
Colour, Punch, Thickness, Clarity) interpolate from the previous point, implicitly the previous block's value at
offset −1. All simultaneous signature fields apply before the grid is rebuilt. Editor writes reach the processor at
the next block unless the host queue carries the same parameter, which then wins (no double application). A zero-
frame flush applies every point. A contiguous project sample counter marks a tempo ramp, not a seek. Bar position is
requested; with Sync the source anchor follows the host's bar start. State: legacy magic + 25 doubles, then an
optional versioned extension (A/B slots, preset identity and names, view, bank); truncated, invalid and unknown data
are rejected without touching current values.

## Performance

`build/measure` (2000 blocks × 512 stereo frames, 48 kHz, this container under load from a parallel render):
worst normal case 13/8 at 8× with every Character stage at 100 %: median 505 µs, p99 681 µs, p99.9 880 µs per
10 667 µs block. Native Windows, FL Studio and ASIO timing remain to be measured on the owner's rig.

## Evidence and limits

beta.4: see `docs/beta4/README.md`. What follows is the beta.3 record.

Linux: `make test` (original engine assertions at 44.1–192 kHz, 36 beta.3 acceptance gates, manifest), ASan and
UBSan with leak detection on both suites, `make probe`. Windows: the CI workflow installs the NSIS package on a
GitHub windows-latest runner, checks the installed hash and file properties, runs the custom host against the built
and the installed binary, captures the editor at 100/125/150/200 % and runs Steinberg's validator. Wine could not
start in the build container (Wine 9.0 aborts during startup), so no local Win32 run exists. FL Studio, Cubase and
PluginDoctor were unavailable; owner listening is pending.
