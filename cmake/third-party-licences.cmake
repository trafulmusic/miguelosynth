# Gathers in one text file the licences of the code and fonts that Miguelo Synth contains.
# Puts our own next to it: the notice with the terms of Traful, and the licence that it names.
# Usage: cmake -DBUILD_DIR=<build folder> -DOUTPUT=<file.txt> -P cmake/third-party-licences.cmake

cmake_minimum_required (VERSION 3.22)

function (read_source_folder project result)
    file (STRINGS "${BUILD_DIR}/CMakeCache.txt" entry REGEX "^${project}_SOURCE_DIR:")
    string (REGEX REPLACE "^[^=]+=" "" folder "${entry}")
    set (${result} "${folder}" PARENT_SCOPE)
endfunction()

function (add_licence component licence_file)
    file (READ "${licence_file}" text)
    file (APPEND "${OUTPUT}" "\n\n==== ${component} ====\n\n${text}")
endfunction()

read_source_folder (JUCE juce)
read_source_folder (clap-juce-extensions clap)
set (modules "${juce}/modules")
set (fonts "${CMAKE_CURRENT_LIST_DIR}/../assets/fonts")

file (WRITE "${OUTPUT}" "Miguelo Synth contains the components below. Each one is used under its own licence.

JUCE is copyright (c) Raw Material Software Limited. It offers two licences, and here it is used under the
GNU Affero General Public License, version 3: see \"LICENCE.txt\".

This software is based in part on the work of the Independent JPEG Group.

The half-band filters are designed as in the hiir library by Laurent de Soras. Three formulas for reading
Sylenth1 presets are those of AudioVSTToolbox by Per Ivar Nerseth.")

add_licence ("JUCE"                 "${juce}/LICENSE.md")
add_licence ("VST3 SDK"             "${modules}/juce_audio_processors_headless/format_types/VST3_SDK/LICENSE.txt")
add_licence ("Audio Unit SDK"       "${modules}/juce_audio_plugin_client/AU/AudioUnitSDK/LICENSE.txt")
add_licence ("LV2"                  "${modules}/juce_audio_processors_headless/format_types/LV2_SDK/lv2/COPYING")
add_licence ("CLAP"                 "${clap}/clap-libs/clap/LICENSE")
add_licence ("clap-helpers"         "${clap}/clap-libs/clap-helpers/LICENSE")
add_licence ("clap-juce-extensions" "${clap}/LICENSE.md")
file (STRINGS "${BUILD_DIR}/CMakeCache.txt" asio REGEX "^MIGUELO_ASIO:BOOL=(ON|1|TRUE)$")
if (asio)
    add_licence ("ASIO SDK"         "${modules}/juce_audio_devices/native/asio/LICENSE.txt")
endif()
file (STRINGS "${BUILD_DIR}/CMakeCache.txt" aax REGEX "^MIGUELO_BUILD_AAX:BOOL=(ON|1|TRUE)$")
if (aax)
    add_licence ("AAX SDK"          "${modules}/juce_audio_plugin_client/AAX/SDK/LICENSE.txt")
endif()
add_licence ("zlib"                 "${modules}/juce_core/zip/zlib/LICENSE")
add_licence ("HarfBuzz"             "${modules}/juce_graphics/fonts/harfbuzz/COPYING")
add_licence ("SheenBidi"            "${modules}/juce_graphics/unicode/sheenbidi/LICENSE")
add_licence ("LunaSVG"              "${modules}/juce_graphics/drawables/lunasvg/LICENSE")
add_licence ("PlutoVG"              "${modules}/juce_graphics/drawables/lunasvg/plutovg/LICENSE")
add_licence ("libpng"               "${modules}/juce_graphics/image_formats/pnglib/LICENSE")
add_licence ("libjpeg"              "${modules}/juce_graphics/image_formats/jpglib/README")
add_licence ("libwebp"              "${modules}/juce_graphics/image_formats/libwebp/COPYING")
add_licence ("FLAC"                 "${modules}/juce_audio_formats/codecs/flac/Flac Licence.txt")
add_licence ("libogg"               "${modules}/juce_audio_formats/codecs/ogg/COPYING")
add_licence ("libvorbis"            "${modules}/juce_audio_formats/codecs/vorbis/COPYING")
add_licence ("Opus"                 "${modules}/juce_audio_formats/codecs/opus/opus/COPYING")
add_licence ("opusfile"             "${modules}/juce_audio_formats/codecs/opus/opusfile/COPYING")
add_licence ("libopusenc"           "${modules}/juce_audio_formats/codecs/opus/libopusenc/COPYING")
add_licence ("Fredoka font"         "${fonts}/OFL-Fredoka.txt")
add_licence ("Lilita One font"      "${fonts}/OFL-LilitaOne.txt")

get_filename_component (folder "${OUTPUT}" DIRECTORY)
file (COPY "${CMAKE_CURRENT_LIST_DIR}/../COPYRIGHT.txt" "${CMAKE_CURRENT_LIST_DIR}/../LICENCE.txt" DESTINATION "${folder}")
