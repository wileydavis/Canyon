#!/usr/bin/env bash
# EchoT8pe, the app - one line to build it:  ./build_app.sh      (then: open "build-app/EchoT8pe_artefacts/Release/EchoT8pe.app")
#   ./build_app.sh check            build, then run the app's own checks: its window opens for a few seconds, with no
#                                   sound card and no Grid, and it prints what it found (your session is not touched)
#   ./build_app.sh shot out.png     build, then draw the desk to a picture (Linux: needs a display; xvfb-run will do)
# The command-line Canyon and its tests are ./build.sh and ./build_tools.sh, as before.
set -euo pipefail
cd "$(dirname "$0")"

JUCE_TAG="8.0.4"

if [ "$(uname)" = "Darwin" ] && ! xcode-select -p >/dev/null 2>&1; then
  echo "Xcode command line tools missing: run  xcode-select --install"; exit 1
fi
if ! command -v cmake >/dev/null 2>&1; then
  if command -v brew >/dev/null 2>&1; then
    echo "Installing CMake via Homebrew..."; brew install cmake
  else
    echo "CMake missing and Homebrew not found. Install Homebrew (https://brew.sh) then re-run."; exit 1
  fi
fi
if [ ! -f JUCE/CMakeLists.txt ]; then
  echo "Cloning JUCE $JUCE_TAG..."
  git clone --depth 1 --branch "$JUCE_TAG" https://github.com/juce-framework/JUCE.git JUCE
fi

if [ "$(uname)" = "Darwin" ]; then
  cmake -B build-app -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_ARCHITECTURES=arm64
  JOBS="$(sysctl -n hw.ncpu)"
  APP="build-app/EchoT8pe_artefacts/Release/EchoT8pe.app"
  BIN="$APP/Contents/MacOS/EchoT8pe"
else
  cmake -B build-app -DCMAKE_BUILD_TYPE=Release
  JOBS="$(nproc)"
  APP="build-app/EchoT8pe_artefacts/Release/EchoT8pe"
  BIN="$APP"
fi
cmake --build build-app --config Release -j "$JOBS"

# The app was called Canyon until 0.7. What that build left here is taken away, so that the two are never both opened:
# each would answer the same Grid, and take the modules from the other.
if [ -d build-app/Canyon_artefacts ]; then
  rm -rf build-app/Canyon_artefacts
  echo
  echo "Removed the app under its old name (build-app/Canyon_artefacts)."
fi
if pgrep -x Canyon >/dev/null 2>&1; then
  echo "The app under its old name (Canyon) is still running: quit it before opening EchoT8pe."
fi

echo
echo "Built: $APP"
if [ "${1:-}" = "shot" ]; then
  "$BIN" --shot "${2:-echot8pe.png}"
elif [ "${1:-}" = "check" ]; then
  "$BIN" --check
elif [ "$(uname)" = "Darwin" ]; then
  echo "Run:   open \"$APP\""
fi
