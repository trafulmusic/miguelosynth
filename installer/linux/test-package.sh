#!/usr/bin/env bash
# Installs the package in an empty home folder, starts the app and uninstalls everything again.
# Usage: installer/linux/test-package.sh <package.tar.gz>
set -euo pipefail

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

tar --extract --file "$1" --directory "$work"
package=$(echo "$work"/MigueloSynth-*)

export HOME="$work/home"
unset XDG_DATA_HOME
mkdir "$HOME"

"$package/install.sh"
diff --recursive "$package/VST3" "$HOME/.vst3"
diff --recursive "$package/CLAP" "$HOME/.clap"
diff --recursive "$package/LV2" "$HOME/.lv2"
test -s "$HOME/.local/share/applications/miguelo-synth.desktop"
test -s "$HOME/.local/share/icons/miguelo-synth.png"

# The app has no reason to quit by itself, so being stopped by the timeout (status 124) is what a healthy one does
status=0
xvfb-run --auto-servernum timeout 5 "$HOME/.local/bin/miguelo-synth" || status=$?
if [[ $status -ne 124 ]]; then
    echo "The app quit by itself with status $status" >&2
    exit 1
fi

"$package/uninstall.sh"
leftovers=$(find "$HOME" -name '*iguelo*')
if [[ -n $leftovers ]]; then
    printf 'Not removed:\n%s\n' "$leftovers" >&2
    exit 1
fi
