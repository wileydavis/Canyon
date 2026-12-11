#!/bin/sh
# Builds the offline tools only (no audio or MIDI device needed).
set -e
cd "$(dirname "$0")"
mkdir -p build
CXX=${CXX:-c++}
FLAGS="-std=c++17 -O3 -Wall -Wextra"
$CXX $FLAGS -c engine/Tape.cpp -o build/Tape.o
$CXX $FLAGS -c engine/Engine.cpp -o build/Engine.o
$CXX $FLAGS tools/render.cpp build/Tape.o build/Engine.o -o build/canyon-render -lpthread
echo "built build/canyon-render"
$CXX $FLAGS tools/tests.cpp build/Tape.o build/Engine.o -o build/canyon-tests -lpthread
echo "built build/canyon-tests"
$CXX $FLAGS -Wno-unused-function tools/apptests.cpp build/Tape.o build/Engine.o -o build/canyon-apptests -lpthread -ldl -lm
echo "built build/canyon-apptests   (the recorder, sounds from a folder, the clocks)"
$CXX $FLAGS tools/gridbench.cpp build/Tape.o build/Engine.o -o build/canyon-gridbench -lpthread
echo "built build/canyon-gridbench   (for grid/tests: the real profiles' Lua against the real host)"
