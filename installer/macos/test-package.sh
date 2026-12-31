#!/usr/bin/env bash
# Installs the package on this Mac, checks the signature of everything it brought and starts the app.
# Usage: installer/macos/test-package.sh <package.pkg>
set -euo pipefail

sudo installer -pkg "$1" -target /

plugins=/Library/Audio/Plug-Ins
app="/Applications/Miguelo Synth.app"
codesign --verify --strict --verbose \
         "$plugins/VST3/Miguelo Synth.vst3" \
         "$plugins/Components/Miguelo Synth.component" \
         "$plugins/CLAP/Miguelo Synth.clap" \
         "$plugins/LV2/Miguelo Synth.lv2/libMiguelo Synth.so" \
         "$app"

open "$app"
sleep 5
pkill -x "Miguelo Synth" || { echo "The app quit by itself" >&2; exit 1; }
