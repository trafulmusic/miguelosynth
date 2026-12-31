#!/usr/bin/env bash
# Packs a finished build as an installable .tar.gz and as a plain .zip, both in <build folder>/dist.
# Usage: installer/linux/package.sh <build folder>
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
build=$(cd "$1" && pwd)
artefacts="$build/MigueloSynth_artefacts/Release"
version=$(sed -n 's/^CMAKE_PROJECT_VERSION:STATIC=//p' "$build/CMakeCache.txt")
name="MigueloSynth-$version-Linux"

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
package="$work/$name"

mkdir -p "$package"/{VST3,CLAP,LV2,Standalone}
cp -R "$artefacts/VST3/Miguelo Synth.vst3" "$package/VST3"
cp "$artefacts/CLAP/Miguelo Synth.clap" "$package/CLAP"
cp -R "$artefacts/LV2/Miguelo Synth.lv2" "$package/LV2"
cp "$artefacts/Standalone/Miguelo Synth" "$package/Standalone"

strip --strip-unneeded \
    "$package/VST3/Miguelo Synth.vst3/Contents/x86_64-linux/Miguelo Synth.so" \
    "$package/CLAP/Miguelo Synth.clap" \
    "$package/LV2/Miguelo Synth.lv2/libMiguelo Synth.so" \
    "$package/Standalone/Miguelo Synth"

cmake -DBUILD_DIR="$build" -DOUTPUT="$package/Third-party licences.txt" -P "$root/cmake/third-party-licences.cmake"

rm -rf "$build/dist"
mkdir "$build/dist"
(cd "$work" && zip --quiet --recurse-paths "$build/dist/$name.zip" "$name")

cp "$root"/installer/linux/{install,uninstall,common}.sh "$root/installer/linux/README.txt" "$package"
cp "$root/assets/icons/icon.png" "$package/miguelo-synth.png"
tar --create --gzip --file "$build/dist/$name.tar.gz" --owner=0 --group=0 --directory "$work" "$name"
