#!/bin/sh
mkdir -p /tmp/bd
# one voice, each body in turn, with the starter tapes: loudness of each against its own
for v in GROUND KNOCK SNAP DUST DEEP BED LINE HAZE; do
  for b in own bell string metal wood tape; do
    printf "len 8\nreel starter\n0 set ENERGY 0.55\n0 body $v $b\n" > /tmp/bd/s.txt
    ./build/canyon-render /tmp/bd/s.txt /tmp/bd/${v}_$b.wav --solo $v --quiet > /dev/null
  done
done
python3 - <<'PY'
import numpy as np
from scipy.io import wavfile
for v in "GROUND KNOCK SNAP DUST DEEP BED LINE HAZE".split():
    row=[]; ref=None
    for b in "own bell string metal wood tape".split():
        sr,a=wavfile.read(f"/tmp/bd/{v}_{b}.wav"); a=a.astype(float)[int(sr*2):]
        r=20*np.log10(np.sqrt((a*a).mean())+1e-12)
        if ref is None: ref=r
        row.append(f"{b} {r-ref:+5.1f}")
    print(f"{v:7s}", "  ".join(row))
PY
