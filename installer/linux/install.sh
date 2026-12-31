#!/bin/sh
# Installs Miguelo Synth for the current user, or for everybody with: sudo ./install.sh --system
# Installing again on top of an older version updates it.
set -eu

package=$(cd "$(dirname "$0")" && pwd)
# shellcheck source=installer/linux/common.sh
. "$package/common.sh"

put()
{
    mkdir -p "$(dirname "$2")"
    rm -rf "$2"
    cp -R "$1" "$2"
    chmod -R a+rX "$2" # the package may have been unpacked by somebody with a strict umask
    printf '  %s\n' "$2"
}

say "Miguelo is moving in:" "Miguelo se está mudando:"
put "$package/VST3/Miguelo Synth.vst3" "$vst3"
put "$package/CLAP/Miguelo Synth.clap" "$clap"
put "$package/LV2/Miguelo Synth.lv2" "$lv2"
put "$package/Standalone/Miguelo Synth" "$app"
put "$package/miguelo-synth.png" "$icon"

mkdir -p "$(dirname "$menu_entry")"
cat > "$menu_entry" <<ENTRY
[Desktop Entry]
Type=Application
Name=Miguelo Synth
GenericName=Synthesizer
GenericName[es]=Sintetizador
Comment=Virtual analogue synthesizer with a banana inside
Comment[es]=Sintetizador analógico virtual con una banana dentro
Exec="$app"
Icon=$icon
StartupWMClass=Miguelo Synth
Categories=AudioVideo;Audio;Midi;Music;
ENTRY
printf '  %s\n' "$menu_entry"

say "Ripe and ready! Let your music software rescan its plug-ins: Miguelo Synth is waiting there." \
    "¡Listo y en su punto! Haz que tu programa de música busque los plugins de nuevo: Miguelo Synth te espera ahí."
