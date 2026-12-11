#!/bin/sh
# Builds Canyon. On a Mac: needs only the Xcode command line tools (xcode-select --install).
set -e
cd "$(dirname "$0")"
mkdir -p build
CXX=${CXX:-c++}
FLAGS="-std=c++17 -O3 -DNDEBUG"
case "$(uname -s)" in
  Darwin) MIDI_DEF="-D__MACOSX_CORE__"; LIBS="-framework CoreAudio -framework AudioToolbox -framework CoreMIDI -framework CoreFoundation -lpthread" ;;
  Linux)  MIDI_DEF="-D__RTMIDI_DUMMY__"; LIBS="-lpthread -ldl -lm" ;;   # builds and renders; no live MIDI without ALSA
  *)      echo "unsupported system"; exit 1 ;;
esac
# the screen's page travels inside the program
{ printf 'static const char kScreenPage[] = R"CANYONPAGE('; cat app/screen.html; printf ')CANYONPAGE";\n'; } > build/ScreenPage.h
echo "compiling (about a minute the first time) ..."
$CXX $FLAGS -c engine/Tape.cpp -o build/Tape.o
$CXX $FLAGS -c engine/Engine.cpp -o build/Engine.o
$CXX $FLAGS $MIDI_DEF -w -c third_party/RtMidi.cpp -o build/RtMidi.o
$CXX $FLAGS $MIDI_DEF -c app/Main.cpp -o build/Main.o
$CXX build/Main.o build/Tape.o build/Engine.o build/RtMidi.o -o canyon $LIBS
echo "built ./canyon   (try: ./canyon --list)"
