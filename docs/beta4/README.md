# Ringo 1.0.0-beta.4 · evidence

Baseline: 1.0.0-beta.3, commit `2c9b544`. Shipped build: commit `c7442b4`, CI run [51015962568](https://github.com/R4N-WAV/TIME-SIGNATURE-VST3/actions/runs/51015962568).
Installer `Ringo-1.0.0-beta.4-win-x64-setup.exe`, SHA-256 `741aa5a29ebb7231efaa0be753d53d9183ebd98ea7d6cd85000060248db48ef3`; `Ringo.vst3` SHA-256 `97af47cfae735d313424df1eb039408a55f78a8a471f43f9b7f364e28d22b354`.
Windows numbers come from GitHub's windows-latest runner (Intel Xeon Platinum 8573C virtual machine), which is not a reference studio PC.
Logs are in `logs/`, captures in `captures/`.

## Requirements

| ID | Result |
|---|---|
| F01 one stable panel | Done. `StretchDIBits` was given a cropped part of a top-down picture; Windows counts those source rows from the bottom, so any partial repaint showed other rows. The lab program reproduces it (93 532 to 471 008 wrong pixels per case) and the new path shows none |
| F02 shared top bar | Done from kit tokens. Ink within 1 px of the kit's reference at 100 to 200 %, strokes equal |
| F03 menus | Done. The preset menu follows the kit's `menu.js`; the pickers, settings and ⋯ use the Ringo console, as the owner specified |
| F04 latency | Kept at 1152 samples = 24 ms at 48 kHz. Every shorter candidate changed which hits play |
| F05 Colour | Done |
| F06 Thickness | Done, four separate detectors and gains |
| F07 Punch, Clarity | Done |
| F08 metronomes | Done |

## Tests

| ID | Status | Evidence |
|---|---|---|
| T01 | Pass in the SDK host, **FL Studio pending** | `paint.log`, `reopen.log`, `present.log`: 1000 random partial paints at each of five scales, 0 wrong pixels, 0 blank or displaced frames; 50 reopens identical |
| T02 | Pass | `bar.log`, `captures/bar-*.png` (native, kit, difference). Black on glass 13:1 |
| T03 | Pass in the SDK host | `menus.log`, `captures/menu-*.png` at five scales by mouse and keyboard, on disposable files |
| T04 | Pass, 24 ms kept | `latency-16-23ms.txt`, `latency-random.txt`, `engine.log`: neutral, bypass and Mix 0 equal the delayed input at 44.1 to 192 kHz |
| T05 | Pass offline, **PluginDoctor pending** | `engine.log`, `character-study.txt` |
| T06 | Pass | `engine.log` |
| T07 | Pass measured, **listening pending** | `engine.log`, `character-study.txt` |
| T08 | Pass | `engine.log` |
| T09 | Pass | `state.log`, `compare.log`, `sanitizers.txt` |
| T10 | Editor closed: pass. Editor open: above the 25 % target on the runner. **Reference PC pending** | `bench.log` |
| T11 | Pass, **FL Studio scan, reopen and export pending** | `verify.log`, `validator.log` |
| T12 | **Owner pending** | `make listening` writes 42 blind groups, loudness matched within 0.00 LU, with unadjusted copies |

## Measurements

| Thickness at 100 % | |
|---|---|
| Body against onset, isolated 180 Hz burst | +1.908 dB (required 1.5) |
| Slope above the knee, four bands | .550 / .720 / .560 / .400 |
| Level change, all effects off otherwise | −1.87 dB |
| Peak gain reduction, 180 Hz bursts, four bands | 5.69 / 10.00 / 6.51 / 4.08 dB |

| Colour | 25 % | 50 % | 75 % | 100 % |
|---|---|---|---|---|
| H2, dBc | −52.74 | −37.15 | −28.14 | −22.23 |
| H3, dBc | −51.68 | −37.66 | −29.16 | −23.43 |
| H5, dBc | −89.51 | −67.48 | −54.08 | −44.94 |
| Fundamental, dB | −.085 | −.165 | +.060 | +.947 |

Spur on the specified tone −118.84 dBFS at 6336 Hz (target −115). Opposite channels stay opposite: mono sum −335 dB. A left-only
signal never reaches the right.

Punch attack against tail: +9.02 dB (beta.3 +4.70). Clarity 4–12 kHz against 400–3500 Hz: +3.96 dB (beta.3 +1.26).

| At 100 %, representative drums | Colour | Thickness | Punch | Clarity | All four |
|---|---|---|---|---|---|
| Level change, dB | −.51 | −1.87 | −.96 | −.86 | −1.26 |
| Samples above the .95 guard | 0 | 7 | 184 | 52 | 0 |

Clicks: scheduled onsets match to the sample, pulses 24000/12000 apart, cycle 84000 (Bar 96000). Weak click peaks .0962 → .2677 and
.0983 → .2707, energy +11.4 dB, silent after 24 ms, both clocks on a downbeat peak at .572.

| Callback at 48 kHz, worst case, p99.9 of the buffer time | beta.4 | beta.3 |
|---|---|---|
| 64 / 128 / 256 / 512 frames, editor closed | 14.7 / 13.6 / 13.4 / 12.2 % | 10.7 / 9.8 / 9.4 / 9.1 % |
| 64 frames, editor open at 100 / 150 / 200 % | **28.4 / 31.3 / 31.4 %** | 17.7 / 22.1 / 22.4 % |
| Eight worst-case instances in series, 256 frames | **102.0 %** (median 66.8 %) | 74.5 % |

The closed editor meets the 25 % target. With the editor open the rare worst blocks do not meet it on this shared machine, where the test
draws and renders on one thread; the median stays at 8 %. Ringo needs about 40 % more processor time than beta.3 with every effect on.
Memory 4.9 MB per instance (beta.3 4.8), no growth. No allocation, lock or file call in 3000 callbacks. A frame takes 1.8 / 2.5 / 3.1 ms
(p99 at most 3.8), with the preset menu open 11.8 / 16.9 / 22.7 ms (p99 at most 23.6), inside the 33 ms timer.

## Departures from the data pack

| Recommendation | What was done, and why | Consequence and check |
|---|---|---|
| Present with a full-frame `StretchDIBits` | A device-size section copied with `BitBlt`. Both are exact on Windows, but scaling with `HALFTONE` inside the paint depends on the clip on some systems (seen in Wine at 125/150 %) | Same intent, one frame at fixed coordinates; `present.log` compares all three paths |
| Shorten the delay if possible | 24 ms kept. Cutting search and look-ahead changes the chosen cuts from 23 ms down. A variant with separate buffers passes the listed cases at 22 and 23 ms but changes 3 of 600 random settings at 23 ms, 6 at 22 and 17 at 20 | No change in latency |
| 160-sample warm-up on a sound change | 200 ms, because the new path's 400 ms level reference is far from settled after 160 samples, so the crossfade would land on a different level | Largest step .0117 |
| Optional interaction compensation | Adopted, up to 3 dB. All four at full lost 4.26 dB, now 1.26 dB. After loudness matching it is the same signal, so the listening pack has it only as rendered | Guard count stays 0 |
| Optional correlation safeguard | Adopted, so the even harmonic cannot leak or cancel in mono | T05 |
| Optional delay on the compressor envelope | Not adopted: no measured gain | |
| Owner treatment for every dropdown, including the browser | Preset menu in kit style by the owner's later instruction | T03 |

Found on the way: on Windows, GDI+ sometimes loads the embedded IBM Plex Mono as another typeface, so a reopened editor could show
different letters. The editor now reads the outlines from the font file (`outlines.log`).

## Kit notes

★ and ✕ are drawn as shapes because the kit's two fonts do not contain them. The kit's proposed "Unsaved" row is not implemented; its
specification leaves that decision to the owner.

## Still to do by hand

1. FL Studio: open Five Alive on the Master at 139 BPM, stopped and playing; hover the console, sweep automation, cover and uncover the
   window, move it between monitors, change scale. Then save, reopen and export with the clicks on and off.
2. PluginDoctor: Linear, then Harmonic at −36 to −6 dBFS with CHAR IN on and only Colour raised.
3. Listen to `listening-pack` blind, on speakers, headphones and in mono. Open choices: how much Punch and Thickness at the defaults,
   and whether both clicks are easy to tell apart.
4. Cubase, a clean Windows 10 PC, and a monitor at 125 % or more.

## Repeat it

`make test`, `make measure`, `make study`, `make latency`, `make listening` on Linux. On Windows: `present.exe`, `outlines.exe`, `host.exe`
and `host.exe --paint | --reopen | --menus | --bar | --state | --bench`, `host.exe --compare Ringo.vst3 old.vst3`. The bar is compared with
`tools/barcheck.py`.
