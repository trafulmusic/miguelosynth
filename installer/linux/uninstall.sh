#!/bin/sh
# Removes what install.sh installed. Give it the same option, if any: sudo ./uninstall.sh --system
set -eu

# shellcheck source=installer/linux/common.sh
. "$(dirname "$0")/common.sh"

for item in "$vst3" "$clap" "$lv2" "$app" "$menu_entry" "$icon"; do
    rm -rf "$item"
done

say "Miguelo has packed his bags. Any presets of your own are still in ~/.local/share/Miguelo Synth." \
    "Miguelo hizo las maletas. Tus propios presets, si los hay, siguen en ~/.local/share/Miguelo Synth."
