#!/bin/bash
# Removes the Drift plug-in installed by scripts/install-plugin.sh.
set -euo pipefail
rm -rf "$HOME/Library/Audio/Plug-Ins/VST3/Drift.vst3" "$HOME/Library/Audio/Plug-Ins/Components/Drift.component"
killall -9 AudioComponentRegistrar 2>/dev/null || true
echo "Removed Drift.vst3 and Drift.component from ~/Library/Audio/Plug-Ins."
