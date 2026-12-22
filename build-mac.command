#!/bin/bash
# Builds the Audio Unit and VST3 on a Mac and installs them for the current user.
# Needs Xcode (or its command line tools) and CMake: https://cmake.org/download or "brew install cmake"
set -e
cd "$(dirname "$0")"
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --target DA2Mastering_All --parallel
PLUGINS="$HOME/Library/Audio/Plug-Ins"
OUT="build/DA2Mastering_artefacts/Release"
mkdir -p "$PLUGINS/Components" "$PLUGINS/VST3"
ditto "$OUT/AU/DA-2 Mastering DAC.component" "$PLUGINS/Components/DA-2 Mastering DAC.component"
ditto "$OUT/VST3/DA-2 Mastering DAC.vst3" "$PLUGINS/VST3/DA-2 Mastering DAC.vst3"
codesign --force --deep --sign - "$PLUGINS/Components/DA-2 Mastering DAC.component" "$PLUGINS/VST3/DA-2 Mastering DAC.vst3"
killall -9 AudioComponentRegistrar 2>/dev/null || true
echo "Installed. Restart your DAW and rescan plugins."
