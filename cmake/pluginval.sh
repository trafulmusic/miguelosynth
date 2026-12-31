#!/usr/bin/env bash
# Runs pluginval at its strictest level on every plugin given. Runs on Linux, macOS and Windows (Git Bash).
# Usage: cmake/pluginval.sh <plugin>...
#
# This is a beta because version 1.0.4 crashes now and then on Linux while it closes a plugin. It also runs Steinberg's
# own validator on VST3 plugins.
set -eo pipefail # no "-u": with a trap, the bash 3.2 of macOS would then exit with status 0

folder=$(mktemp -d)
trap 'rm -rf "$folder"' EXIT
launcher=()

case "$(uname -s)" in
    Linux)
        system=Linux
        checksum=2e23d311c8c2664457b11be8f6cf4ed29cfdc08765c71c43934a1ed3360f118f
        program=pluginval
        launcher=(xvfb-run --auto-servernum)
        ;;
    Darwin)
        system=macOS
        checksum=d13c260110e9a1d375e9130e79d20439dcdc9f7d0cfcad74a29197dd78d84ac3
        program=pluginval.app/Contents/MacOS/pluginval
        ;;
    *)
        system=Windows
        checksum=da158e918b60430c6a5223cd99cc2e746bda604e583258c400898caf4e95c523
        program=pluginval.exe
        ;;
esac

"$(dirname "$0")/fetch-tool.sh" \
    "https://github.com/Tracktion/pluginval/releases/download/v2.0.0-beta3/pluginval_$system.zip" "$checksum" "$folder"

for plugin in "$@"; do
    # The timeout is how long a test may stay silent, not how long the whole run may take
    options=(--strictness-level 10 --timeout-ms 300000)
    # These tests do not ask the plugin for its values but JUCE's host, which remembers them. For LV2 that is the value that it
    # sent to a switch or a list, not the step that the plugin chose. For Audio Units a late message can bring an old one back.
    case $plugin in
        *.lv2)       options+=(--disabled-tests "Discrete parameter state restoration") ;;
        *.component) options+=(--disabled-tests "Plugin state restoration,Discrete parameter state restoration") ;;
    esac
    "${launcher[@]}" "$folder/$program" validate "${options[@]}" "$plugin"
done
