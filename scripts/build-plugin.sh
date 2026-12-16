#!/bin/bash
# Builds the Drift plug-in (VST3 + Audio Unit) and runs its tests.
#
#   scripts/build-plugin.sh              build for this Mac's processor
#   UNIVERSAL=1 scripts/build-plugin.sh  build for both Apple silicon and Intel
#
# Needs Xcode (or its command line tools) and CMake 3.22+. JUCE is taken from
# /Applications/JUCE if it is there (override with JUCE_PATH=/path/to/JUCE);
# otherwise CMake downloads JUCE 8.0.8 from GitHub.
set -euo pipefail
cd "$(dirname "$0")/.."

command -v cmake >/dev/null || { echo "CMake is not installed. Install it with: brew install cmake"; exit 1; }
xcode-select -p >/dev/null 2>&1 || { echo "Apple's developer tools are not installed. Run: xcode-select --install"; exit 1; }

args=(-S plugin -B plugin/build -DCMAKE_BUILD_TYPE=Release)
command -v ninja >/dev/null && args+=(-G Ninja)
[ -n "${JUCE_PATH:-}" ] && args+=("-DDRIFT_JUCE_PATH=$JUCE_PATH")
[ "${UNIVERSAL:-0}" = "1" ] && args+=("-DCMAKE_OSX_ARCHITECTURES=arm64;x86_64")

cmake "${args[@]}"
cmake --build plugin/build --config Release

echo
echo "== Core tests =="
plugin/build/drift_tests | tail -1
echo
echo "== Loading the VST3 the way a DAW does =="
plugin/build/drift_host_test_artefacts/Release/drift_host_test plugin/build/Drift_artefacts/Release/VST3/Drift.vst3

echo
echo "Built:"
echo "  plugin/build/Drift_artefacts/Release/VST3/Drift.vst3"
echo "  plugin/build/Drift_artefacts/Release/AU/Drift.component"
echo "Install them with: scripts/install-plugin.sh"
