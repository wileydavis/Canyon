#!/bin/sh
# render one score once per voice, soloed, and print the numbers for each
score=${1:-scores/first.txt}
for v in GROUND KNOCK SNAP DUST DEEP BED LINE HAZE; do
  ./build/canyon-render "$score" out/solo_$v.wav --solo $v --quiet
  python3 tools/analyze.py out/solo_$v.wav 2>/dev/null | sed -n '1,3p' | cut -c1-230
done
