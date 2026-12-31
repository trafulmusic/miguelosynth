#!/usr/bin/env bash
# Signs a finished build and packs it as an installer (.pkg) and as a plain .zip, both in <build folder>/dist.
# Usage: installer/macos/package.sh <build folder>
#
# These variables are optional. Without them the code gets an ad-hoc signature, which is all that Apple Silicon asks
# for, but Gatekeeper warns about the installer:
#   MACOS_APP_IDENTITY, MACOS_INSTALLER_IDENTITY       "Developer ID Application: ..." and "Developer ID Installer: ..."
#   MACOS_CERT_P12_BASE64, MACOS_CERT_PASSWORD         both certificates, if they are not in a keychain yet
#   NOTARY_APPLE_ID, NOTARY_TEAM_ID, NOTARY_PASSWORD   account for Apple's notary service
#
# macOS has bash 3.2, which exits with status 0 when "set -u" stops a script that has a trap: hence no "-u" here.
set -eo pipefail
# No extended attributes: codesign refuses some of them, and in the .zip they are hidden files that break the signatures.
export DITTONORSRC=1

root=$(cd "$(dirname "$0")/../.." && pwd)
build=$(cd "$1" && pwd)
artefacts="$build/MigueloSynth_artefacts"
version=$(sed -n 's/^CMAKE_PROJECT_VERSION:STATIC=//p' "$build/CMakeCache.txt")
name="MigueloSynth-$version-macOS"

work=$(mktemp -d)
package="$work/$name"
keychain="$work/signing.keychain-db"

clean_up()
{
    if [[ -e $keychain ]]; then security delete-keychain "$keychain"; fi
    rm -rf "$work"
}
trap clean_up EXIT

import_certificates()
{
    if [[ -z $MACOS_APP_IDENTITY || -z $MACOS_INSTALLER_IDENTITY ]]; then
        echo "The certificates also need MACOS_APP_IDENTITY and MACOS_INSTALLER_IDENTITY" >&2
        exit 1
    fi

    local password
    password=$(uuidgen)
    base64 --decode <<< "$MACOS_CERT_P12_BASE64" > "$work/certificates.p12"

    security create-keychain -p "$password" "$keychain"
    security set-keychain-settings "$keychain" # never locks itself
    security unlock-keychain -p "$password" "$keychain"
    security import "$work/certificates.p12" -k "$keychain" -P "$MACOS_CERT_PASSWORD" \
             -T /usr/bin/codesign -T /usr/bin/productsign
    security set-key-partition-list -S apple-tool:,apple: -s -k "$password" "$keychain" > /dev/null
    security list-keychains -d user | xargs security list-keychains -d user -s "$keychain"
}

sign()
{
    if [[ -n $MACOS_APP_IDENTITY ]]; then
        codesign --force --timestamp --options runtime --sign "$MACOS_APP_IDENTITY" "$@"
    else
        codesign --force --sign - "$@"
    fi
}

check_universal()
{
    local architecture
    for architecture in arm64 x86_64; do # one at a time: the lipo of Xcode 27 fails when it is asked for two
        lipo "$1" -verify_arch "$architecture" || { echo "Not a universal binary: $1" >&2; exit 1; }
    done
}

# Copies one bundle into the package and signs it. Further arguments go to codesign.
add_bundle()
{
    local bundle="$package/$1"
    ditto "$artefacts/Release/$1" "$bundle"
    check_universal "$bundle/Contents/MacOS/Miguelo Synth"
    mkdir -p "$bundle/Contents/Resources"
    cp "$package"/*.txt "$bundle/Contents/Resources" # the licences
    sign "${@:2}" "$bundle"
}

# An LV2 plugin is a plain folder, so only the library inside it can be signed.
add_lv2()
{
    local folder="$package/LV2/Miguelo Synth.lv2"
    ditto "$artefacts/Release/LV2/Miguelo Synth.lv2" "$folder"
    check_universal "$folder/libMiguelo Synth.so"
    cp "$package"/*.txt "$folder"
    sign "$folder/libMiguelo Synth.so"
}

# Further arguments go to pkgbuild.
build_component()
{
    local format=$1 destination=$2
    pkgbuild --root "$package/$format" --install-location "$destination" "${@:3}" \
             --identifier "com.miguelo.miguelosynth.$format" --version "$version" "$work/components/$format.pkg"
}

# By default Installer looks for a bundle with the same identifier anywhere on the disk and updates that one. All our
# formats share their identifier, so it could overwrite another format or the copy in somebody's build folder.
build_bundle_component()
{
    local format=$1 bundle=$2 destination=$3
    local properties="$work/$format.plist"

    cat > "$properties" <<PLIST
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<array>
    <dict>
        <key>RootRelativeBundlePath</key>
        <string>$bundle</string>
        <key>BundleHasStrictIdentifier</key>
        <true/>
        <key>BundleIsRelocatable</key>
        <false/>
        <key>BundleIsVersionChecked</key>
        <false/>
        <key>BundleOverwriteAction</key>
        <string>upgrade</string>
    </dict>
</array>
</plist>
PLIST
    build_component "$format" "$destination" --component-plist "$properties"
}

build_installer()
{
    cp -R "$root/installer/macos/resources" "$work/resources"
    # 150 points wide, with the pixels of a Retina display
    sips --resampleWidth 300 --setProperty dpiWidth 144 --setProperty dpiHeight 144 \
         "$root/assets/icons/icon.png" --out "$work/resources/background.png"

    productbuild --distribution "$root/installer/macos/distribution.xml" --resources "$work/resources" \
                 --package-path "$work/components" "$work/installer.pkg"

    if [[ -n $MACOS_INSTALLER_IDENTITY ]]; then
        productsign --timestamp --sign "$MACOS_INSTALLER_IDENTITY" "$work/installer.pkg" "$build/dist/$name.pkg"
    else
        mv "$work/installer.pkg" "$build/dist/$name.pkg"
    fi
}

notarise_installer()
{
    xcrun notarytool submit "$build/dist/$name.pkg" --wait \
          --apple-id "$NOTARY_APPLE_ID" --team-id "$NOTARY_TEAM_ID" --password "$NOTARY_PASSWORD"
    xcrun stapler staple "$build/dist/$name.pkg" # fails if Apple rejected the package
}

if [[ -n $MACOS_CERT_P12_BASE64 ]]; then import_certificates; fi

rm -rf "$build/dist"
mkdir -p "$build/dist" "$package" "$work/components"

cmake -DBUILD_DIR="$build" -DOUTPUT="$package/Third-party licences.txt" -P "$root/cmake/third-party-licences.cmake"

add_bundle "VST3/Miguelo Synth.vst3"
add_bundle "AU/Miguelo Synth.component"
add_bundle "CLAP/Miguelo Synth.clap"
add_bundle "Standalone/Miguelo Synth.app" \
           --entitlements "$artefacts/JuceLibraryCode/MigueloSynth_Standalone.entitlements"
add_lv2
ditto -c -k --keepParent "$package" "$build/dist/$name.zip"

build_bundle_component VST3 "Miguelo Synth.vst3" /Library/Audio/Plug-Ins/VST3
build_bundle_component AU "Miguelo Synth.component" /Library/Audio/Plug-Ins/Components
build_bundle_component CLAP "Miguelo Synth.clap" /Library/Audio/Plug-Ins/CLAP
build_bundle_component Standalone "Miguelo Synth.app" /Applications
build_component LV2 /Library/Audio/Plug-Ins/LV2
build_installer
if [[ -n $NOTARY_APPLE_ID ]]; then notarise_installer; fi
