#!/bin/bash
# Installs the Drift plug-in for the current user (no administrator password needed):
#   ~/Library/Audio/Plug-Ins/VST3/Drift.vst3
#   ~/Library/Audio/Plug-Ins/Components/Drift.component
# Builds it first if it has not been built yet. Remove it again with scripts/uninstall-plugin.sh.
set -euo pipefail
cd "$(dirname "$0")/.."

out=plugin/build/Drift_artefacts/Release
if [ ! -d "$out/VST3/Drift.vst3" ] || [ ! -d "$out/AU/Drift.component" ]; then
  scripts/build-plugin.sh
fi

vst3_dir="$HOME/Library/Audio/Plug-Ins/VST3"
au_dir="$HOME/Library/Audio/Plug-Ins/Components"
mkdir -p "$vst3_dir" "$au_dir"

install_bundle() { # source, destination folder
  local name; name=$(basename "$1")
  rm -rf "$2/$name"
  cp -R "$1" "$2/"
  xattr -dr com.apple.quarantine "$2/$name" 2>/dev/null || true
  codesign --verify --deep --strict "$2/$name"
  echo "Installed $2/$name"
}
install_bundle "$out/VST3/Drift.vst3" "$vst3_dir"
install_bundle "$out/AU/Drift.component" "$au_dir"

# Make macOS notice the new Audio Unit, then check that it validates.
killall -9 AudioComponentRegistrar 2>/dev/null || true
echo
echo "Validating the Audio Unit (takes a few seconds)..."
if auval -v aumu Drif Drft >/tmp/drift-auval.log 2>&1; then
  echo "Audio Unit validation passed."
else
  echo "Audio Unit validation FAILED. See /tmp/drift-auval.log"
fi

cat <<'NEXT'

Next, in Ableton Live 12:
  1. Settings > Plug-Ins: turn on "Use VST3 Plug-In System Folders" (and "Use Audio Units v2"
     if you also want the Audio Unit), then press Rescan.
  2. Browser > Plug-Ins > VST3 > Drift: drag "Drift" onto a MIDI track.
  3. Open its window, then press "Start camera" or "Open browser tracker".
See README.md ("Plug-in for Ableton Live") for Push and MIDI-output setup.
NEXT
