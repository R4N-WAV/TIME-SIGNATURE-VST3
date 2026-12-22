#!/usr/bin/env python3
"""T04: can a fixed latency below 24 ms keep the beta.3 choices and joins? (Data Pack §3)

Builds isolated engine variants from src/Engine.h, never touching the shipped source, and compares every case with 24 ms.
  cut        only the .024 constant changes
  decoupled  the musical target keeps the 24 ms allowance; each read and each context window is checked against the
             samples that exist, and a decision without full context is counted ("starved")
  python3 tests/latency.py [ms ...]
"""
import concurrent.futures as cf, pathlib, subprocess, sys
import numpy as np
root = pathlib.Path(__file__).resolve().parent.parent
out = root / "build" / "latency"
out.mkdir(parents=True, exist_ok=True)
src = (root / "src/Engine.h").read_text()


def sub(text, old, new):
    assert text.count(old) == 1, (text.count(old), old)
    return text.replace(old, new)


def variant(ms, kind):
    name = f"{kind}{ms}"
    d = out / name
    d.mkdir(exist_ok=True)
    s = sub(src, "lag = int(.024 * fs + .5);", f"lag = int(.001 * {ms} * fs + .5);")
    if kind == "decoupled":
        s = sub(s, "std::max(0., std::min(.012, reach)) * fs / spq;",
                "std::max(0., std::min(.012, reach + (int(.024 * fs + .5) - lag) / fs)) * fs / spq;")
        s = sub(s, "bool identity = old && r == b - old->delay;",
                "bool identity = old && r == b - old->delay;\n        if (!identity && r != b && r + radius + 2 * hop > clock) ++starved;")
        s = s.replace("namespace ringo {", "#define RINGO_STARVED\ninline long starved = 0;\nnamespace ringo {", 1)
    (d / "Engine.h").write_text(s)
    (d / "Legacy.h").write_text((root / "src/Legacy.h").read_text())
    mat = (root / "tests/material.h").read_text().replace("../src/Engine.h", "Engine.h")
    (d / "material.h").write_text(mat)
    exe, raw = d / "run", d / "out.f32"
    (d / "latency.cpp").write_text((root / "tests/latency.cpp").read_text())
    subprocess.run(["g++", "-std=c++20", "-O3", str(d / "latency.cpp"), "-I", str(d), "-o", str(exe)], check=True)
    log = subprocess.run([str(exe), str(raw), "wide"], check=True, capture_output=True, text=True).stdout.splitlines()
    return name, log, np.memmap(raw, "<f4", "r").reshape(len(log), -1)


grid = [int(a) for a in sys.argv[1:]] or [16, 18, 20, 22, 23]
jobs = [(24, "cut")] + [(m, k) for m in grid for k in ("cut", "decoupled")]
with cf.ThreadPoolExecutor(4) as pool:
    res = {n: (l, a) for n, l, a in pool.map(lambda j: variant(*j), jobs)}
names, ref = res["cut24"]
sets = ["A", "B", "C", "wide", "random"]
which = [n.split()[0] if n.split()[0] in ("A", "B", "C", "random") else "wide" for n in names]
print(f"{'variant':14}" + "".join(f"{s:>28}" for s in sets) + f"{'starved decisions':>20}")
print(f"{'':14}" + f"{'changed / samples % / peak':>28}" * 5)
examples = []
for name in res:
    log, a = res[name]
    row = f"{name:14}"
    for s in sets:
        k = [i for i, w in enumerate(which) if w == s]
        d = np.abs(a[k].astype(float) - ref[k])
        row += f"{int((d.max(1) > 0).sum()):>8}/{len(k)} {100 * (d > 0).mean():7.3f} {d.max():8.3g}"
    if name.startswith("decoupled"):
        k = [i for i in range(len(names)) if np.any(a[i] != ref[i])]
        examples += [f"  {name}: {names[i].split('|')[0]}" for i in k[:3]]
    print(row + f"{sum(int(l.split('|')[1]) for l in log):>16}")
print("first changed cases of the decoupled candidate:", *examples, sep="\n")
