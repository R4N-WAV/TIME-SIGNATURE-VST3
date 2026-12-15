# beta.3 evidence

| File | What it is |
|---|---|
| probe-beta2-baseline.txt / probe-beta3.txt | `tests/probe.cpp` on the beta.2 engine (identical to beta.1) and on beta.3: every data-pack reproduction case, Colour harmonics, alias line |
| acceptance-engine.txt | `tests/beta3.cpp`, 36 numeric gates (clock, swing, grouping, plans, identity, Character vectors, dense grid, gate duty) |
| engine-results.txt, measure-results.txt | original `tests/engine.cpp` assertions and block timing percentiles (Linux container under load) |
| face-check.txt, kit-checks.txt | kit F1–F9 on the three rendered states; kit reference checks and L1 light panel (C++ and Blender 4.3.0) |
| host-built.log, host-installed.log | `tests/host.cpp` on a GitHub windows-latest runner, against the built and the installed binary |
| validator.log | Steinberg validator (vst3sdk v3.7.12) on the bundle: 47 passed, 0 failed |
| captures/ | the running VST3 editor on Windows (CI): Rhythm, Character with CHAR IN, both pickers, Browser sheet, bypass, 125/150/200 % |
| bar-reference-vs-native.png | top: the kit reference bar (browser, flat plate); bottom: Ringo's native bar over its face, same state |

Captures come from CI run 49675831552 (commit d9e162d). They are real VST3 captures through the custom host, not FL Studio.
